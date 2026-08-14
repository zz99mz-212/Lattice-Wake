#include "persistence/migrations/d4_to_d5.hpp"

#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>

namespace latticewake::persistence::migrations {
namespace {

constexpr std::array<std::byte, 4> kMagic = {std::byte{'L'}, std::byte{'W'},
                                               std::byte{'M'}, std::byte{'S'}};
constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
constexpr std::size_t kSchemaBytes = 1U + 5U * 8U +
                                     universe::kAxisCapacity * 8U +
                                     universe::kAxisCapacity * 16U + 8U;
constexpr std::size_t kHeaderWithoutChecksumBytes =
    4U + 2U + 4U + 2U + 4U + kSchemaBytes + 4U * 8U + 2U * 4U + 6U * 8U;
constexpr std::size_t kHeaderBytes = kHeaderWithoutChecksumBytes + 8U;
constexpr std::size_t kRecordBytes = 8U + 8U + universe::kAxisCapacity * 8U +
                                     2U * 8U + 4U * 8U;
constexpr std::size_t kReceiptDestinationDigestOffset =
    kHeaderWithoutChecksumBytes - sizeof(std::uint64_t);
static_assert(kHeaderBytes == 449U);
static_assert(kRecordBytes == 160U);

[[nodiscard]] constexpr bool checked_add(std::size_t left, std::size_t right,
                                         std::size_t& output) noexcept {
  if (left > std::numeric_limits<std::size_t>::max() - right) return false;
  output = left + right;
  return true;
}

[[nodiscard]] constexpr bool checked_multiply(std::size_t left, std::size_t right,
                                              std::size_t& output) noexcept {
  if (left != 0U && right > std::numeric_limits<std::size_t>::max() / left) return false;
  output = left * right;
  return true;
}

void hash_byte(std::uint64_t& hash, std::byte byte) noexcept {
  hash ^= std::to_integer<std::uint8_t>(byte);
  hash *= kFnvPrime;
}

[[nodiscard]] std::uint64_t wire_digest(std::span<const std::byte> bytes) noexcept {
  std::uint64_t digest = kFnvOffsetBasis;
  for (const std::byte value : bytes) hash_byte(digest, value);
  return digest;
}

void append_u8(std::vector<std::byte>& output, std::uint8_t value) {
  output.push_back(static_cast<std::byte>(value));
}

void append_u16(std::vector<std::byte>& output, std::uint16_t value) {
  append_u8(output, static_cast<std::uint8_t>(value));
  append_u8(output, static_cast<std::uint8_t>(value >> 8U));
}

void append_u32(std::vector<std::byte>& output, std::uint32_t value) {
  for (unsigned shift = 0; shift < 32U; shift += 8U) append_u8(output, static_cast<std::uint8_t>(value >> shift));
}

void append_u64(std::vector<std::byte>& output, std::uint64_t value) {
  for (unsigned shift = 0; shift < 64U; shift += 8U) append_u8(output, static_cast<std::uint8_t>(value >> shift));
}

[[nodiscard]] std::uint8_t read_u8(const std::byte*& cursor) noexcept {
  return std::to_integer<std::uint8_t>(*cursor++);
}

[[nodiscard]] std::uint16_t read_u16(const std::byte*& cursor) noexcept {
  const std::uint16_t value = static_cast<std::uint16_t>(read_u8(cursor));
  return static_cast<std::uint16_t>(value | (static_cast<std::uint16_t>(read_u8(cursor)) << 8U));
}

[[nodiscard]] std::uint32_t read_u32(const std::byte*& cursor) noexcept {
  std::uint32_t value = 0;
  for (unsigned shift = 0; shift < 32U; shift += 8U) value |= static_cast<std::uint32_t>(read_u8(cursor)) << shift;
  return value;
}

[[nodiscard]] std::uint64_t read_u64(const std::byte*& cursor) noexcept {
  std::uint64_t value = 0;
  for (unsigned shift = 0; shift < 64U; shift += 8U) value |= static_cast<std::uint64_t>(read_u8(cursor)) << shift;
  return value;
}

[[nodiscard]] constexpr bool receipt_is_zero(const MigrationReceipt& receipt) noexcept {
  return receipt == MigrationReceipt{};
}

[[nodiscard]] constexpr bool valid_record_kind(RecordKind kind) noexcept {
  return kind >= RecordKind::Entity && kind <= RecordKind::Resource;
}

[[nodiscard]] constexpr bool heads_valid(const ContractHeads& heads) noexcept {
  return heads.universe_head != 0U && heads.topology_head != 0U &&
         heads.law_head != 0U && heads.content_head != 0U;
}

[[nodiscard]] constexpr ContractHeads as_contract_heads(
    const universe::progression::AuthorityHeads& heads) noexcept {
  return {
      .universe_head = heads.universe_head,
      .topology_head = heads.topology_head,
      .law_head = heads.law_head,
      .content_head = heads.content_head,
  };
}

[[nodiscard]] MigrationError schema_error(const universe::AxisSchema& schema) noexcept {
  switch (universe::validate_axis_schema(schema)) {
    case universe::SchemaStatus::Valid: return MigrationError::None;
    case universe::SchemaStatus::DirtyUnusedAxis: return MigrationError::DirtyUnusedAxis;
    default: return MigrationError::InvalidCoordinateSchema;
  }
}

[[nodiscard]] MigrationError validate_contract(const SaveContract& contract) noexcept {
  if (contract.format_version != kMigrationSaveFormatVersion || !heads_valid(contract.heads)) {
    return MigrationError::InvalidContract;
  }
  return schema_error(contract.coordinate_schema);
}

[[nodiscard]] bool record_less(const CanonicalRecord& left,
                               const CanonicalRecord& right) noexcept {
  if (left.kind != right.kind) return left.kind < right.kind;
  return left.identity < right.identity;
}

[[nodiscard]] MigrationError validate_record(const SaveContract& contract,
                                             const CanonicalRecord& record) noexcept {
  if (!valid_record_kind(record.kind)) return MigrationError::UnknownRecordKind;
  if (record.identity == 0U) return MigrationError::InvalidCoordinate;
  universe::Coordinate coordinate{};
  coordinate.dimension = contract.coordinate_schema.dimension;
  coordinate.schema_digest = contract.coordinate_schema.schema_digest;
  coordinate.universe_id = contract.coordinate_schema.universe_id;
  coordinate.world_id = contract.coordinate_schema.world_id;
  coordinate.topology_epoch = contract.coordinate_schema.topology_epoch;
  coordinate.axes = record.axes;
  coordinate.edge_progress = record.edge_progress;
  switch (universe::validate_coordinate(contract.coordinate_schema, coordinate)) {
    case universe::CoordinateStatus::Valid: return MigrationError::None;
    case universe::CoordinateStatus::DirtyUnusedAxis: return MigrationError::DirtyUnusedAxis;
    default: return MigrationError::InvalidCoordinate;
  }
}

[[nodiscard]] MigrationError validate_document(const SaveDocument& document) noexcept {
  const MigrationError contract_result = validate_contract(document.contract);
  if (contract_result != MigrationError::None) return contract_result;
  if (document.records.size() > kMaximumMigrationRecords) return MigrationError::LimitExceeded;
  for (std::size_t index = 0; index < document.records.size(); ++index) {
    const MigrationError record_result = validate_record(document.contract, document.records[index]);
    if (record_result != MigrationError::None) return record_result;
    if (index != 0U) {
      const CanonicalRecord& previous = document.records[index - 1U];
      const CanonicalRecord& current = document.records[index];
      if (previous.kind == current.kind && previous.identity == current.identity) return MigrationError::DuplicateIdentity;
      if (!record_less(previous, current)) return MigrationError::UnstableRecordOrder;
    }
  }
  return MigrationError::None;
}

void append_schema(std::vector<std::byte>& output, const universe::AxisSchema& schema) {
  append_u8(output, schema.dimension);
  append_u64(output, schema.universe_id);
  append_u64(output, schema.world_id);
  append_u64(output, schema.topology_epoch);
  append_u64(output, schema.spatial_unit_id);
  append_u64(output, schema.reference_frame_id);
  for (const std::uint64_t axis_id : schema.axis_ids) append_u64(output, axis_id);
  for (const universe::AxisBounds bound : schema.bounds) {
    append_u64(output, static_cast<std::uint64_t>(bound.minimum));
    append_u64(output, static_cast<std::uint64_t>(bound.maximum));
  }
  append_u64(output, schema.schema_digest);
}

[[nodiscard]] universe::AxisSchema read_schema(const std::byte*& cursor) noexcept {
  universe::AxisSchema schema{};
  schema.dimension = read_u8(cursor);
  schema.universe_id = read_u64(cursor);
  schema.world_id = read_u64(cursor);
  schema.topology_epoch = read_u64(cursor);
  schema.spatial_unit_id = read_u64(cursor);
  schema.reference_frame_id = read_u64(cursor);
  for (std::uint64_t& axis_id : schema.axis_ids) axis_id = read_u64(cursor);
  for (universe::AxisBounds& bound : schema.bounds) {
    bound.minimum = static_cast<std::int64_t>(read_u64(cursor));
    bound.maximum = static_cast<std::int64_t>(read_u64(cursor));
  }
  schema.schema_digest = read_u64(cursor);
  return schema;
}

void append_record(std::vector<std::byte>& output, const CanonicalRecord& record) {
  append_u8(output, static_cast<std::uint8_t>(record.kind));
  for (std::size_t index = 0; index < 7U; ++index) append_u8(output, 0U);
  append_u64(output, record.identity);
  for (const std::int64_t axis : record.axes) append_u64(output, static_cast<std::uint64_t>(axis));
  append_u64(output, record.edge_progress.edge_id);
  append_u64(output, record.edge_progress.units);
  append_u64(output, record.state_identity);
  append_u64(output, record.reference_identity);
  append_u64(output, record.causal_head);
  append_u64(output, record.resource_quantity);
}

[[nodiscard]] MigrationError read_record(const std::byte*& cursor,
                                         CanonicalRecord& record) noexcept {
  record.kind = static_cast<RecordKind>(read_u8(cursor));
  for (std::size_t index = 0; index < 7U; ++index) {
    if (read_u8(cursor) != 0U) return MigrationError::InvalidContract;
  }
  record.identity = read_u64(cursor);
  for (std::int64_t& axis : record.axes) axis = static_cast<std::int64_t>(read_u64(cursor));
  record.edge_progress.edge_id = read_u64(cursor);
  record.edge_progress.units = read_u64(cursor);
  record.state_identity = read_u64(cursor);
  record.reference_identity = read_u64(cursor);
  record.causal_head = read_u64(cursor);
  record.resource_quantity = read_u64(cursor);
  return MigrationError::None;
}

[[nodiscard]] MigrationError encode_document_unchecked(const SaveDocument& source,
                                                        std::vector<std::byte>& output) {
  std::size_t record_bytes = 0;
  std::size_t total_bytes = 0;
  if (!checked_multiply(source.records.size(), kRecordBytes, record_bytes) ||
      !checked_add(kHeaderBytes, record_bytes, total_bytes)) return MigrationError::Overflow;
  if (total_bytes > kMaximumMigrationOutputBytes) return MigrationError::LimitExceeded;
  std::vector<std::byte> candidate;
  candidate.reserve(total_bytes);
  candidate.insert(candidate.end(), kMagic.begin(), kMagic.end());
  append_u16(candidate, source.contract.format_version);
  append_u32(candidate, kMigrationLittleEndianMarker);
  append_u8(candidate, source.contract.coordinate_schema.dimension);
  append_u8(candidate, 0U);
  append_u32(candidate, static_cast<std::uint32_t>(source.records.size()));
  append_schema(candidate, source.contract.coordinate_schema);
  append_u64(candidate, source.contract.heads.universe_head);
  append_u64(candidate, source.contract.heads.topology_head);
  append_u64(candidate, source.contract.heads.law_head);
  append_u64(candidate, source.contract.heads.content_head);
  append_u32(candidate, source.receipt.tool_version);
  append_u32(candidate, source.receipt.policy_version);
  append_u64(candidate, source.receipt.policy_id);
  append_u64(candidate, source.receipt.decision_id);
  append_u64(candidate, source.receipt.mandatory_axis_policy_digest);
  append_u64(candidate, source.receipt.mandatory_axis_evidence_head);
  append_u64(candidate, source.receipt.source_digest);
  append_u64(candidate, source.receipt.destination_digest);
  for (const CanonicalRecord& record : source.records) append_record(candidate, record);
  const std::uint64_t digest = wire_digest(candidate);
  append_u64(candidate, digest);
  output = std::move(candidate);
  return MigrationError::None;
}

[[nodiscard]] MigrationError validate_request(const SaveDocument& source,
                                              const MigrationRequest& request) noexcept {
  const MigrationError expected_result = validate_contract(request.expected_source);
  if (expected_result != MigrationError::None) return expected_result;
  const MigrationError destination_result = validate_contract(request.policy.destination);
  if (destination_result != MigrationError::None) return destination_result;
  const std::uint8_t source_dimension = source.contract.coordinate_schema.dimension;
  if (source_dimension == 5U) return MigrationError::AlreadyMigrated;
  if (!(source.contract == request.expected_source)) return MigrationError::StaleSourceHead;
  if (source_dimension < 4U || source_dimension > 5U) return MigrationError::BackwardOrSkippedDimension;
  if (source_dimension != 4U || request.policy.destination.coordinate_schema.dimension != 5U) {
    return MigrationError::UnsupportedTransition;
  }
  if (request.policy.policy_version == 0U || request.policy.policy_id == 0U ||
      request.policy.decision_id == 0U ||
      request.policy.mandatory_axis_policy == nullptr ||
      request.policy.mandatory_axis_admission == nullptr) {
    return MigrationError::InvalidContract;
  }
  if (request.policy.lossy || request.policy.semantic_reinterpretation) {
    return request.policy.player_confirmed ? MigrationError::LossyMigrationUnsupported
                                           : MigrationError::ConsentRequired;
  }
  const auto& mandatory_policy = *request.policy.mandatory_axis_policy;
  const auto& mandatory_admission = *request.policy.mandatory_axis_admission;
  if (!universe::progression::mandatory_axis_admission_matches(
          mandatory_admission, mandatory_policy)) {
    return MigrationError::InvalidMandatoryAxisProof;
  }
  if (mandatory_policy.predecessor_schema != source.contract.coordinate_schema ||
      mandatory_policy.successor_schema != request.policy.destination.coordinate_schema ||
      as_contract_heads(mandatory_policy.heads) != source.contract.heads ||
      as_contract_heads(mandatory_policy.heads) != request.policy.destination.heads ||
      mandatory_policy.added_axis_index != 4U ||
      mandatory_policy.added_axis_id !=
          request.policy.destination.coordinate_schema.axis_ids[4] ||
      mandatory_policy.added_axis_bounds !=
          request.policy.destination.coordinate_schema.bounds[4] ||
      mandatory_policy.added_axis_spawn_coordinate !=
          request.policy.x5_spawn_coordinate ||
      mandatory_admission.policy_digest != mandatory_policy.policy_digest ||
      mandatory_admission.evidence_head == 0U) {
    return MigrationError::InvalidMandatoryAxisProof;
  }
  return MigrationError::None;
}

}  // namespace

std::uint64_t document_digest(std::span<const std::byte> bytes) noexcept {
  std::uint64_t digest = kFnvOffsetBasis;
  const std::size_t semantic_bytes = bytes.size() >= sizeof(std::uint64_t)
      ? bytes.size() - sizeof(std::uint64_t) : bytes.size();
  for (std::size_t index = 0; index < semantic_bytes; ++index) {
    const bool destination_digest_byte =
        index >= kReceiptDestinationDigestOffset &&
        index < kReceiptDestinationDigestOffset + sizeof(std::uint64_t);
    hash_byte(digest, destination_digest_byte ? std::byte{0} : bytes[index]);
  }
  return digest;
}

MigrationError validate_d5_document_against_policy(
    const SaveDocument& document,
    const universe::progression::MandatoryAxisPolicy& mandatory_axis_policy,
    const universe::progression::MandatoryAxisAdmission& mandatory_axis_admission) noexcept {
  if (validate_document(document) != MigrationError::None ||
      document.contract.coordinate_schema.dimension != 5U ||
      document.receipt.tool_version != kD4ToD5ToolVersion ||
      !universe::progression::mandatory_axis_admission_matches(
          mandatory_axis_admission, mandatory_axis_policy) ||
      mandatory_axis_policy.successor_schema != document.contract.coordinate_schema ||
      as_contract_heads(mandatory_axis_policy.heads) != document.contract.heads ||
      mandatory_axis_admission.policy_digest != mandatory_axis_policy.policy_digest ||
      document.receipt.mandatory_axis_policy_digest !=
          mandatory_axis_policy.policy_digest ||
      document.receipt.mandatory_axis_evidence_head !=
          mandatory_axis_admission.evidence_head) {
    return MigrationError::InvalidMandatoryAxisProof;
  }
  for (const CanonicalRecord& record : document.records) {
    if (record.axes[mandatory_axis_policy.added_axis_index] !=
        mandatory_axis_policy.added_axis_spawn_coordinate) {
      return MigrationError::InvalidMandatoryAxisProof;
    }
  }
  return MigrationError::None;
}

MigrationError encode_document(const SaveDocument& source, std::vector<std::byte>& encoded) {
  const MigrationError valid = validate_document(source);
  if (valid != MigrationError::None) return valid;
  try {
    return encode_document_unchecked(source, encoded);
  } catch (const std::bad_alloc&) {
    return MigrationError::AllocationFailure;
  } catch (const std::length_error&) {
    return MigrationError::AllocationFailure;
  }
}

MigrationError decode_document(std::span<const std::byte> encoded, SaveDocument& decoded) {
  if (encoded.size() > kMaximumMigrationSourceBytes) return MigrationError::LimitExceeded;
  if (encoded.size() < kHeaderBytes) return MigrationError::Truncated;
  const std::byte* cursor = encoded.data();
  for (const std::byte magic_byte : kMagic) if (*cursor++ != magic_byte) return MigrationError::WrongMagic;
  const std::uint16_t format_version = read_u16(cursor);
  if (format_version != kMigrationSaveFormatVersion) return MigrationError::UnsupportedVersion;
  if (read_u32(cursor) != kMigrationLittleEndianMarker) return MigrationError::IncompatibleEndian;
  const std::uint8_t declared_dimension = read_u8(cursor);
  if (read_u8(cursor) != 0U) return MigrationError::InvalidContract;
  const std::uint32_t record_count = read_u32(cursor);
  if (record_count > kMaximumMigrationRecords) return MigrationError::LimitExceeded;
  std::size_t records_bytes = 0;
  std::size_t required_bytes = 0;
  if (!checked_multiply(record_count, kRecordBytes, records_bytes) ||
      !checked_add(kHeaderBytes, records_bytes, required_bytes)) return MigrationError::Overflow;
  if (required_bytes != encoded.size()) return MigrationError::Truncated;
  SaveDocument candidate;
  candidate.contract.format_version = format_version;
  candidate.contract.coordinate_schema = read_schema(cursor);
  if (candidate.contract.coordinate_schema.dimension != declared_dimension) return MigrationError::InvalidContract;
  candidate.contract.heads.universe_head = read_u64(cursor);
  candidate.contract.heads.topology_head = read_u64(cursor);
  candidate.contract.heads.law_head = read_u64(cursor);
  candidate.contract.heads.content_head = read_u64(cursor);
  candidate.receipt.tool_version = read_u32(cursor);
  candidate.receipt.policy_version = read_u32(cursor);
  candidate.receipt.policy_id = read_u64(cursor);
  candidate.receipt.decision_id = read_u64(cursor);
  candidate.receipt.mandatory_axis_policy_digest = read_u64(cursor);
  candidate.receipt.mandatory_axis_evidence_head = read_u64(cursor);
  candidate.receipt.source_digest = read_u64(cursor);
  candidate.receipt.destination_digest = read_u64(cursor);
  try {
    candidate.records.reserve(record_count);
    for (std::uint32_t index = 0; index < record_count; ++index) {
      CanonicalRecord record;
      const MigrationError record_result = read_record(cursor, record);
      if (record_result != MigrationError::None) return record_result;
      candidate.records.push_back(record);
    }
  } catch (const std::bad_alloc&) {
    return MigrationError::AllocationFailure;
  } catch (const std::length_error&) {
    return MigrationError::AllocationFailure;
  }
  const std::uint64_t stored_digest = read_u64(cursor);
  if (cursor != encoded.data() + encoded.size()) return MigrationError::Truncated;
  if (stored_digest != wire_digest(encoded.first(encoded.size() - sizeof(std::uint64_t)))) {
    return MigrationError::CorruptChecksum;
  }
  const MigrationError valid = validate_document(candidate);
  if (valid != MigrationError::None) return valid;
  if (candidate.contract.coordinate_schema.dimension == 4U && !receipt_is_zero(candidate.receipt)) {
    return MigrationError::InvalidContract;
  }
  if (candidate.contract.coordinate_schema.dimension == 5U &&
      (candidate.receipt.tool_version != kD4ToD5ToolVersion || candidate.receipt.policy_version == 0U ||
       candidate.receipt.policy_id == 0U || candidate.receipt.decision_id == 0U ||
       candidate.receipt.mandatory_axis_policy_digest == 0U ||
       candidate.receipt.mandatory_axis_evidence_head == 0U ||
       candidate.receipt.source_digest == 0U || candidate.receipt.destination_digest == 0U)) {
    return MigrationError::InvalidContract;
  }
  if (candidate.contract.coordinate_schema.dimension == 5U &&
      candidate.receipt.destination_digest != document_digest(encoded)) {
    return MigrationError::InvalidContract;
  }
  decoded = std::move(candidate);
  return MigrationError::None;
}

MigrationError migrate_d4_to_d5(std::span<const std::byte> source_bytes,
                                const MigrationRequest& request,
                                MigrationResult& result) {
  SaveDocument source;
  const MigrationError decoded = decode_document(source_bytes, source);
  if (decoded != MigrationError::None) return decoded;
  const MigrationError request_result = validate_request(source, request);
  if (request_result != MigrationError::None) return request_result;
  try {
    SaveDocument successor;
    successor.contract = request.policy.destination;
    successor.records = source.records;
    for (CanonicalRecord& record : successor.records) {
      // No D4 field is reinterpreted: the old prefix is copied verbatim and
      // exactly one new active coordinate receives the manifest spawn value.
      record.axes[4] = request.policy.x5_spawn_coordinate;
    }
    successor.receipt = {
        .tool_version = kD4ToD5ToolVersion,
        .policy_version = request.policy.policy_version,
        .policy_id = request.policy.policy_id,
        .decision_id = request.policy.decision_id,
        .mandatory_axis_policy_digest =
            request.policy.mandatory_axis_policy->policy_digest,
        .mandatory_axis_evidence_head =
            request.policy.mandatory_axis_admission->evidence_head,
        .source_digest = document_digest(source_bytes),
        .destination_digest = 0U,
    };
    std::vector<std::byte> successor_bytes;
    MigrationError encoded = encode_document(successor, successor_bytes);
    if (encoded != MigrationError::None) return encoded;
    // The destination field is masked by document_digest, so this is the
    // full semantic successor digest and remains stable after re-encoding.
    successor.receipt.destination_digest = document_digest(successor_bytes);
    encoded = encode_document(successor, successor_bytes);
    if (encoded != MigrationError::None) return encoded;
    MigrationResult candidate;
    candidate.original_bytes.assign(source_bytes.begin(), source_bytes.end());
    candidate.successor_bytes = std::move(successor_bytes);
    candidate.receipt = successor.receipt;
    result = std::move(candidate);
    return MigrationError::None;
  } catch (const std::bad_alloc&) {
    return MigrationError::AllocationFailure;
  } catch (const std::length_error&) {
    return MigrationError::AllocationFailure;
  }
}

}  // namespace latticewake::persistence::migrations
