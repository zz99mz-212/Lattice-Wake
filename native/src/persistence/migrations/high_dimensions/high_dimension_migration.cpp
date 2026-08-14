#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"

#include <limits>
#include <new>

namespace latticewake::persistence::migrations::high_dimensions {
namespace {

constexpr std::array<std::byte, 4> kMagic = {std::byte{'L'}, std::byte{'W'},
                                               std::byte{'H'}, std::byte{'D'}};
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::size_t kSchemaBytes =
    1U + 5U * 8U + universe::kAxisCapacity * 8U +
    universe::kAxisCapacity * 16U + 8U;
constexpr std::size_t kReceiptBytes = 2U * 4U + 2U + 2U * 8U +
                                      2U * 4U * 8U + 4U * 8U;
constexpr std::size_t kHeaderWithoutChecksumBytes =
    4U + 2U + 4U + 4U + kSchemaBytes + 4U * 8U + kReceiptBytes;
constexpr std::size_t kHeaderBytes = kHeaderWithoutChecksumBytes + 8U;
constexpr std::size_t kRecordBytes =
    1U + 8U + universe::kAxisCapacity * 8U + 2U * 8U + 6U * 8U;
constexpr std::size_t kReceiptDestinationDigestOffset =
    kHeaderWithoutChecksumBytes - sizeof(std::uint64_t);
static_assert(kSchemaBytes == 337U);
static_assert(kReceiptBytes == 122U);
static_assert(kHeaderBytes == 513U);
static_assert(kRecordBytes == 169U);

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
  std::uint64_t result = kFnvOffset;
  for (const std::byte byte : bytes) hash_byte(result, byte);
  return result;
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
void append_i64(std::vector<std::byte>& output, std::int64_t value) {
  append_u64(output, static_cast<std::uint64_t>(value));
}
[[nodiscard]] std::uint8_t read_u8(const std::byte*& cursor) noexcept {
  return std::to_integer<std::uint8_t>(*cursor++);
}
[[nodiscard]] std::uint16_t read_u16(const std::byte*& cursor) noexcept {
  const auto value = static_cast<std::uint16_t>(read_u8(cursor));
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
[[nodiscard]] std::int64_t read_i64(const std::byte*& cursor) noexcept {
  return static_cast<std::int64_t>(read_u64(cursor));
}

void append_schema(std::vector<std::byte>& output, const universe::AxisSchema& schema) {
  append_u8(output, schema.dimension);
  append_u64(output, schema.universe_id); append_u64(output, schema.world_id);
  append_u64(output, schema.topology_epoch); append_u64(output, schema.spatial_unit_id);
  append_u64(output, schema.reference_frame_id);
  for (const auto id : schema.axis_ids) append_u64(output, id);
  for (const auto bound : schema.bounds) { append_i64(output, bound.minimum); append_i64(output, bound.maximum); }
  append_u64(output, schema.schema_digest);
}
void read_schema(const std::byte*& cursor, universe::AxisSchema& schema) noexcept {
  schema.dimension = read_u8(cursor);
  schema.universe_id = read_u64(cursor); schema.world_id = read_u64(cursor);
  schema.topology_epoch = read_u64(cursor); schema.spatial_unit_id = read_u64(cursor);
  schema.reference_frame_id = read_u64(cursor);
  for (auto& id : schema.axis_ids) id = read_u64(cursor);
  for (auto& bound : schema.bounds) { bound.minimum = read_i64(cursor); bound.maximum = read_i64(cursor); }
  schema.schema_digest = read_u64(cursor);
}
void append_heads(std::vector<std::byte>& output, const ContractHeads& heads) {
  append_u64(output, heads.universe_head); append_u64(output, heads.topology_head);
  append_u64(output, heads.law_head); append_u64(output, heads.content_head);
}
void read_heads(const std::byte*& cursor, ContractHeads& heads) noexcept {
  heads.universe_head = read_u64(cursor); heads.topology_head = read_u64(cursor);
  heads.law_head = read_u64(cursor); heads.content_head = read_u64(cursor);
}
void append_receipt(std::vector<std::byte>& output, const MigrationReceipt& receipt) {
  append_u32(output, receipt.tool_version); append_u32(output, receipt.policy_version);
  append_u8(output, receipt.predecessor_dimension); append_u8(output, receipt.successor_dimension);
  append_u64(output, receipt.predecessor_schema_digest); append_u64(output, receipt.successor_schema_digest);
  append_heads(output, receipt.predecessor_heads); append_heads(output, receipt.successor_heads);
  append_u64(output, receipt.policy_digest); append_u64(output, receipt.policy_evidence_head);
  append_u64(output, receipt.source_digest); append_u64(output, receipt.destination_digest);
}
void read_receipt(const std::byte*& cursor, MigrationReceipt& receipt) noexcept {
  receipt.tool_version = read_u32(cursor); receipt.policy_version = read_u32(cursor);
  receipt.predecessor_dimension = read_u8(cursor); receipt.successor_dimension = read_u8(cursor);
  receipt.predecessor_schema_digest = read_u64(cursor); receipt.successor_schema_digest = read_u64(cursor);
  read_heads(cursor, receipt.predecessor_heads); read_heads(cursor, receipt.successor_heads);
  receipt.policy_digest = read_u64(cursor); receipt.policy_evidence_head = read_u64(cursor);
  receipt.source_digest = read_u64(cursor); receipt.destination_digest = read_u64(cursor);
}
void append_record(std::vector<std::byte>& output, const SessionRecord& record) {
  append_u8(output, static_cast<std::uint8_t>(record.kind)); append_u64(output, record.identity);
  for (const auto axis : record.axes) append_i64(output, axis);
  append_u64(output, record.edge_progress.edge_id); append_u64(output, record.edge_progress.units);
  append_u64(output, record.state_identity); append_u64(output, record.reference_identity);
  append_u64(output, record.causal_head); append_u64(output, record.resource_quantity);
  append_u64(output, record.lore_pin); append_u64(output, record.climate_pin);
}
void read_record(const std::byte*& cursor, SessionRecord& record) noexcept {
  record.kind = static_cast<SessionRecordKind>(read_u8(cursor)); record.identity = read_u64(cursor);
  for (auto& axis : record.axes) axis = read_i64(cursor);
  record.edge_progress = {.edge_id = read_u64(cursor), .units = read_u64(cursor)};
  record.state_identity = read_u64(cursor); record.reference_identity = read_u64(cursor);
  record.causal_head = read_u64(cursor); record.resource_quantity = read_u64(cursor);
  record.lore_pin = read_u64(cursor); record.climate_pin = read_u64(cursor);
}

[[nodiscard]] constexpr bool heads_valid(const ContractHeads& heads) noexcept {
  return heads.universe_head != 0U && heads.topology_head != 0U &&
         heads.law_head != 0U && heads.content_head != 0U;
}
[[nodiscard]] constexpr ContractHeads as_heads(
    const universe::progression::high_dimensions::HighDimensionAuthorityHeads& heads) noexcept {
  return {.universe_head = heads.universe_head, .topology_head = heads.topology_head,
          .law_head = heads.law_head, .content_head = heads.content_head};
}
[[nodiscard]] constexpr bool receipt_zero(const MigrationReceipt& receipt) noexcept {
  return receipt == MigrationReceipt{};
}
[[nodiscard]] constexpr bool valid_kind(SessionRecordKind kind) noexcept {
  return kind >= SessionRecordKind::Actor && kind <= SessionRecordKind::ClimatePin;
}
[[nodiscard]] bool record_less(const SessionRecord& left, const SessionRecord& right) noexcept {
  return left.kind != right.kind ? left.kind < right.kind : left.identity < right.identity;
}
[[nodiscard]] MigrationError validate_contract(const SessionContract& contract) noexcept {
  if (contract.format_version != kHighDimensionMigrationFormatVersion || !heads_valid(contract.heads)) return MigrationError::InvalidContract;
  switch (universe::validate_axis_schema(contract.coordinate_schema)) {
    case universe::SchemaStatus::Valid: return MigrationError::None;
    case universe::SchemaStatus::DirtyUnusedAxis: return MigrationError::DirtyUnusedAxis;
    default: return MigrationError::InvalidCoordinateSchema;
  }
}
[[nodiscard]] MigrationError validate_record(const SessionContract& contract,
                                             const SessionRecord& record) noexcept {
  if (!valid_kind(record.kind)) return MigrationError::UnknownRecordKind;
  if (record.identity == 0U) return MigrationError::InvalidCoordinate;
  universe::Coordinate coordinate{.dimension = contract.coordinate_schema.dimension,
                                  .schema_digest = contract.coordinate_schema.schema_digest,
                                  .universe_id = contract.coordinate_schema.universe_id,
                                  .world_id = contract.coordinate_schema.world_id,
                                  .topology_epoch = contract.coordinate_schema.topology_epoch,
                                  .axes = record.axes,
                                  .edge_progress = record.edge_progress};
  switch (universe::validate_coordinate(contract.coordinate_schema, coordinate)) {
    case universe::CoordinateStatus::Valid: return MigrationError::None;
    case universe::CoordinateStatus::DirtyUnusedAxis: return MigrationError::DirtyUnusedAxis;
    default: return MigrationError::InvalidCoordinate;
  }
}
[[nodiscard]] MigrationError validate_receipt_shape(const SessionDocument& document,
                                                     bool require_destination_digest) noexcept {
  const auto dimension = document.contract.coordinate_schema.dimension;
  const auto& receipt = document.receipt;
  if (dimension == 5U) return receipt_zero(receipt) ? MigrationError::None : MigrationError::InvalidReceipt;
  if (dimension < 6U || dimension > universe::kMaximumDimension || receipt_zero(receipt) ||
      receipt.tool_version != kHighDimensionMigrationToolVersion || receipt.policy_version == 0U ||
      receipt.predecessor_dimension + 1U != receipt.successor_dimension ||
      receipt.predecessor_dimension < 5U || receipt.successor_dimension != dimension ||
      receipt.successor_schema_digest != document.contract.coordinate_schema.schema_digest ||
      receipt.successor_heads != document.contract.heads || receipt.predecessor_schema_digest == 0U ||
      !heads_valid(receipt.predecessor_heads) || !heads_valid(receipt.successor_heads) ||
      receipt.policy_digest == 0U || receipt.policy_evidence_head == 0U || receipt.source_digest == 0U ||
      (require_destination_digest && receipt.destination_digest == 0U)) {
    return MigrationError::InvalidReceipt;
  }
  return MigrationError::None;
}
[[nodiscard]] MigrationError validate_document(const SessionDocument& document,
                                                bool require_destination_digest) noexcept {
  const auto contract = validate_contract(document.contract);
  if (contract != MigrationError::None) return contract;
  if (document.records.size() > kMaximumHighDimensionMigrationRecords) return MigrationError::LimitExceeded;
  for (std::size_t index = 0; index < document.records.size(); ++index) {
    const auto record = validate_record(document.contract, document.records[index]);
    if (record != MigrationError::None) return record;
    if (index != 0U) {
      const auto& previous = document.records[index - 1U];
      const auto& current = document.records[index];
      if (previous.kind == current.kind && previous.identity == current.identity) return MigrationError::DuplicateIdentity;
      if (!record_less(previous, current)) return MigrationError::UnstableRecordOrder;
    }
  }
  return validate_receipt_shape(document, require_destination_digest);
}
[[nodiscard]] bool source_receipt_matches_bytes(const SessionDocument& source,
                                                 std::span<const std::byte> bytes) noexcept {
  return source.contract.coordinate_schema.dimension == 5U ||
         source.receipt.destination_digest == document_digest(bytes);
}
[[nodiscard]] bool request_policy_valid(
    const universe::progression::high_dimensions::HighDimensionPolicy& policy,
    const universe::progression::high_dimensions::HighDimensionAdmission& admission) noexcept {
  using namespace universe::progression::high_dimensions;
  return high_dimension_admission_matches(admission, policy) &&
         admission.dimension == policy.successor_schema.dimension &&
         admission.policy_digest == policy.policy_digest &&
         admission.evidence_head != 0U;
}

}  // namespace

std::uint64_t document_digest(std::span<const std::byte> bytes) noexcept {
  if (bytes.size() < kHeaderBytes) return 0U;
  std::uint64_t result = kFnvOffset;
  const auto trailer = bytes.size() - sizeof(std::uint64_t);
  for (std::size_t index = 0; index < trailer; ++index) {
    const bool is_destination_digest = index >= kReceiptDestinationDigestOffset &&
                                       index < kReceiptDestinationDigestOffset + sizeof(std::uint64_t);
    hash_byte(result, is_destination_digest ? std::byte{} : bytes[index]);
  }
  return result;
}

MigrationError encode_document(const SessionDocument& document, std::vector<std::byte>& encoded) {
  const auto valid = validate_document(document, false);
  if (valid != MigrationError::None) return valid;
  std::size_t payload = 0;
  std::size_t total = 0;
  if (!checked_multiply(document.records.size(), kRecordBytes, payload) ||
      !checked_add(kHeaderBytes, payload, total)) return MigrationError::Overflow;
  if (total > kMaximumHighDimensionMigrationBytes) return MigrationError::LimitExceeded;
  try {
    std::vector<std::byte> candidate;
    candidate.reserve(total);
    candidate.insert(candidate.end(), kMagic.begin(), kMagic.end());
    append_u16(candidate, kHighDimensionMigrationFormatVersion);
    append_u32(candidate, kHighDimensionMigrationLittleEndianMarker);
    append_u32(candidate, static_cast<std::uint32_t>(document.records.size()));
    append_schema(candidate, document.contract.coordinate_schema);
    append_heads(candidate, document.contract.heads);
    append_receipt(candidate, document.receipt);
    for (const auto& record : document.records) append_record(candidate, record);
    append_u64(candidate, wire_digest(candidate));
    if (candidate.size() != total) return MigrationError::Overflow;
    encoded = std::move(candidate);
    return MigrationError::None;
  } catch (const std::bad_alloc&) {
    return MigrationError::AllocationFailure;
  }
}

MigrationError decode_document(std::span<const std::byte> encoded, SessionDocument& decoded) {
  if (encoded.size() > kMaximumHighDimensionMigrationBytes) return MigrationError::LimitExceeded;
  if (encoded.size() < kHeaderBytes) return MigrationError::Truncated;
  const std::byte* cursor = encoded.data();
  for (const auto expected : kMagic) if (*cursor++ != expected) return MigrationError::WrongMagic;
  if (read_u16(cursor) != kHighDimensionMigrationFormatVersion) return MigrationError::UnsupportedVersion;
  if (read_u32(cursor) != kHighDimensionMigrationLittleEndianMarker) return MigrationError::IncompatibleEndian;
  const auto count = read_u32(cursor);
  if (count > kMaximumHighDimensionMigrationRecords) return MigrationError::LimitExceeded;
  std::size_t payload = 0;
  std::size_t expected = 0;
  if (!checked_multiply(count, kRecordBytes, payload) || !checked_add(kHeaderBytes, payload, expected)) return MigrationError::Overflow;
  if (encoded.size() != expected) return encoded.size() < expected ? MigrationError::Truncated : MigrationError::InvalidContract;
  const auto stored_digest = [&encoded] {
    const std::byte* value = encoded.data() + encoded.size() - sizeof(std::uint64_t);
    return read_u64(value);
  }();
  if (stored_digest != wire_digest(encoded.first(encoded.size() - sizeof(std::uint64_t)))) return MigrationError::CorruptChecksum;
  SessionDocument candidate{};
  candidate.contract.format_version = kHighDimensionMigrationFormatVersion;
  read_schema(cursor, candidate.contract.coordinate_schema);
  read_heads(cursor, candidate.contract.heads);
  read_receipt(cursor, candidate.receipt);
  try {
    candidate.records.resize(count);
  } catch (const std::bad_alloc&) {
    return MigrationError::AllocationFailure;
  }
  for (auto& record : candidate.records) read_record(cursor, record);
  if (cursor != encoded.data() + encoded.size() - sizeof(std::uint64_t)) return MigrationError::InvalidContract;
  const auto valid = validate_document(candidate, true);
  if (valid != MigrationError::None) return valid;
  if (!receipt_zero(candidate.receipt) && candidate.receipt.destination_digest != document_digest(encoded)) return MigrationError::InvalidReceipt;
  decoded = std::move(candidate);
  return MigrationError::None;
}

MigrationError validate_document_against_policy(
    const SessionDocument& document,
    const universe::progression::high_dimensions::HighDimensionPolicy& policy,
    const universe::progression::high_dimensions::HighDimensionAdmission& admission) noexcept {
  const auto valid = validate_document(document, true);
  if (valid != MigrationError::None) return valid;
  if (!request_policy_valid(policy, admission)) return MigrationError::InvalidPolicyAdmission;
  const auto destination_heads = as_heads(policy.heads);
  const auto& receipt = document.receipt;
  if (document.contract.coordinate_schema != policy.successor_schema ||
      document.contract.heads != destination_heads ||
      receipt.predecessor_dimension != policy.predecessor_schema.dimension ||
      receipt.successor_dimension != policy.successor_schema.dimension ||
      receipt.predecessor_schema_digest != policy.predecessor_schema.schema_digest ||
      receipt.successor_schema_digest != policy.successor_schema.schema_digest ||
      receipt.successor_heads != destination_heads ||
      receipt.policy_version != policy.version || receipt.policy_digest != admission.policy_digest ||
      receipt.policy_evidence_head != admission.evidence_head) return MigrationError::InvalidPolicyPair;
  const auto added_axis = policy.added_axis.axis_index;
  for (const auto& record : document.records) {
    if (record.axes[added_axis] != policy.added_axis.spawn_coordinate) return MigrationError::WrongAddedAxis;
  }
  return MigrationError::None;
}

MigrationError migrate_one_dimension(std::span<const std::byte> source_bytes,
                                     const MigrationRequest& request,
                                     MigrationResult& result) {
  if (request.cancelled) return MigrationError::Cancelled;
  SessionDocument source{};
  const auto decoded = decode_document(source_bytes, source);
  if (decoded != MigrationError::None) return decoded;
  if (!source_receipt_matches_bytes(source, source_bytes)) return MigrationError::InvalidReceipt;
  if (source.contract != request.expected_source) return MigrationError::StaleSourceContract;
  if (request.policy == nullptr || request.admission == nullptr) return MigrationError::InvalidContract;
  const auto& policy = *request.policy;
  const auto& admission = *request.admission;
  if (!request_policy_valid(policy, admission)) return MigrationError::InvalidPolicyAdmission;
  if (source.contract.coordinate_schema.dimension + 1U != policy.successor_schema.dimension ||
      source.contract.coordinate_schema.dimension < 5U ||
      source.contract.coordinate_schema.dimension > 11U) return MigrationError::BackwardOrSkippedDimension;
  if (source.contract.coordinate_schema != policy.predecessor_schema) return MigrationError::UnsupportedTransition;
  const SessionContract destination{.format_version = kHighDimensionMigrationFormatVersion,
                                    .coordinate_schema = policy.successor_schema,
                                    .heads = as_heads(policy.heads)};
  if (policy.predecessor_schema.dimension + 1U != policy.successor_schema.dimension ||
      destination.coordinate_schema.dimension < 6U || destination.coordinate_schema.dimension > 12U) return MigrationError::UnsupportedTransition;
  if (request.cancelled) return MigrationError::Cancelled;
  try {
    SessionDocument successor = source;
    successor.contract = destination;
    const auto added_axis = policy.added_axis.axis_index;
    for (auto& record : successor.records) record.axes[added_axis] = policy.added_axis.spawn_coordinate;
    successor.receipt = {.tool_version = kHighDimensionMigrationToolVersion,
                         .policy_version = policy.version,
                         .predecessor_dimension = policy.predecessor_schema.dimension,
                         .successor_dimension = policy.successor_schema.dimension,
                         .predecessor_schema_digest = policy.predecessor_schema.schema_digest,
                         .successor_schema_digest = policy.successor_schema.schema_digest,
                         .predecessor_heads = source.contract.heads,
                         .successor_heads = destination.heads,
                         .policy_digest = admission.policy_digest,
                         .policy_evidence_head = admission.evidence_head,
                         .source_digest = document_digest(source_bytes)};
    std::vector<std::byte> provisional;
    const auto encoded = encode_document(successor, provisional);
    if (encoded != MigrationError::None) return encoded;
    successor.receipt.destination_digest = document_digest(provisional);
    std::vector<std::byte> final_bytes;
    const auto reencoded = encode_document(successor, final_bytes);
    if (reencoded != MigrationError::None) return reencoded;
    SessionDocument cold{};
    const auto cold_decode = decode_document(final_bytes, cold);
    if (cold_decode != MigrationError::None) return cold_decode;
    const auto cold_policy = validate_document_against_policy(cold, policy, admission);
    if (cold_policy != MigrationError::None) return cold_policy;
    MigrationResult candidate{};
    candidate.original_bytes.assign(source_bytes.begin(), source_bytes.end());
    candidate.successor_bytes = std::move(final_bytes);
    candidate.receipt = successor.receipt;
    result = std::move(candidate);
    return MigrationError::None;
  } catch (const std::bad_alloc&) {
    return MigrationError::AllocationFailure;
  }
}

}  // namespace latticewake::persistence::migrations::high_dimensions
