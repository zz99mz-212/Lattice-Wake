#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <span>
#include <string_view>
#include <vector>

#include "persistence/migrations/d4_to_d5.hpp"
#include "universe/progression/d5_fixture.hpp"

namespace allocation_fault {
std::ptrdiff_t fail_after = -1;
}

void* operator new(std::size_t size) {
  if (allocation_fault::fail_after == 0) throw std::bad_alloc();
  if (allocation_fault::fail_after > 0) --allocation_fault::fail_after;
  if (void* pointer = std::malloc(size)) return pointer;
  throw std::bad_alloc();
}

void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

namespace {

namespace migration = latticewake::persistence::migrations;
namespace universe = latticewake::universe;
namespace progression = latticewake::universe::progression;

constexpr std::size_t kHeaderBytes = 449U;
constexpr std::size_t kRecordStart = kHeaderBytes - sizeof(std::uint64_t);
constexpr std::size_t kRecordBytes = 160U;
constexpr std::size_t kRecordIdentityOffset = 8U;
constexpr std::size_t kReceiptBytes = 2U * sizeof(std::uint32_t) + 6U * sizeof(std::uint64_t);
constexpr std::size_t kReceiptStart = kRecordStart - kReceiptBytes;
constexpr std::size_t kMandatoryAxisPolicyDigestOffset =
    kReceiptStart + 2U * sizeof(std::uint32_t) + 2U * sizeof(std::uint64_t);
constexpr std::size_t kMandatoryAxisEvidenceHeadOffset =
    kMandatoryAxisPolicyDigestOffset + sizeof(std::uint64_t);
constexpr std::size_t kReceiptDestinationDigestOffset =
    kMandatoryAxisEvidenceHeadOffset + 2U * sizeof(std::uint64_t);

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

void write_u16(std::vector<std::byte>& bytes, std::size_t offset, std::uint16_t value) {
  bytes[offset] = static_cast<std::byte>(value);
  bytes[offset + 1U] = static_cast<std::byte>(value >> 8U);
}

void write_u32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4U; ++index) {
    bytes[offset + index] = static_cast<std::byte>(value >> static_cast<unsigned>(index * 8U));
  }
}

void write_u64(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value) {
  for (std::size_t index = 0; index < 8U; ++index) {
    bytes[offset + index] = static_cast<std::byte>(value >> static_cast<unsigned>(index * 8U));
  }
}

void repair_checksum(std::vector<std::byte>& bytes) {
  std::uint64_t digest = 14695981039346656037ULL;
  for (std::size_t index = 0; index < bytes.size() - sizeof(std::uint64_t); ++index) {
    digest ^= std::to_integer<std::uint8_t>(bytes[index]);
    digest *= 1099511628211ULL;
  }
  write_u64(bytes, bytes.size() - sizeof(std::uint64_t), digest);
}

universe::AxisSchema schema(std::uint8_t dimension, std::uint64_t universe_id,
                            std::uint64_t topology_epoch) {
  std::array<std::uint64_t, universe::kAxisCapacity> axis_ids{};
  std::array<universe::AxisBounds, universe::kAxisCapacity> bounds{};
  for (std::size_t index = 0; index < dimension; ++index) {
    axis_ids[index] = 101U + static_cast<std::uint64_t>(index);
    bounds[index] = index == 4U ? universe::AxisBounds{-2, 2}
                                : universe::AxisBounds{-100, 100};
  }
  universe::SchemaStatus status = universe::SchemaStatus::Valid;
  const universe::AxisSchema result = universe::make_axis_schema(
      dimension, universe_id, 77U, topology_epoch, 1U, 2U, axis_ids, bounds, status);
  expect(status == universe::SchemaStatus::Valid, "fixture schema is legal");
  return result;
}

migration::SaveContract contract(std::uint8_t dimension, std::uint64_t universe_id,
                                 std::uint64_t topology_epoch, std::uint64_t universe_head) {
  return {
      .format_version = migration::kMigrationSaveFormatVersion,
      .coordinate_schema = schema(dimension, universe_id, topology_epoch),
      .heads = {.universe_head = universe_head, .topology_head = 22U,
                .law_head = 33U, .content_head = 44U},
  };
}

migration::CanonicalRecord record(migration::RecordKind kind, std::uint64_t identity,
                                  std::int64_t axis0, std::int64_t axis3,
                                  std::uint64_t state) {
  migration::CanonicalRecord result{};
  result.kind = kind;
  result.identity = identity;
  result.axes[0] = axis0;
  result.axes[1] = -3;
  result.axes[2] = 4;
  result.axes[3] = axis3;
  result.state_identity = state;
  result.reference_identity = identity + 1000U;
  result.causal_head = identity + 2000U;
  result.resource_quantity = identity + 3000U;
  return result;
}

const progression::MandatoryAxisPolicy& certified_policy();
migration::ContractHeads contract_heads(const progression::AuthorityHeads& heads);

migration::SaveDocument source_document() {
  migration::SaveDocument source{};
  const auto& mandatory_policy = certified_policy();
  source.contract = {
      .format_version = migration::kMigrationSaveFormatVersion,
      .coordinate_schema = mandatory_policy.predecessor_schema,
      .heads = contract_heads(mandatory_policy.heads),
  };
  source.records = {
      record(migration::RecordKind::Entity, 1U, -2, 3, 101U),
      record(migration::RecordKind::Entity, 2U, 3, -3, 102U),
      record(migration::RecordKind::TopologyReference, 1U, 1, 2, 201U),
      record(migration::RecordKind::Inventory, 1U, 0, 0, 301U),
      record(migration::RecordKind::Cooldown, 1U, 0, 1, 401U),
      record(migration::RecordKind::Wound, 1U, 0, 2, 501U),
      record(migration::RecordKind::CausalEvent, 1U, 0, 3, 601U),
      record(migration::RecordKind::Resource, 1U, 0, 4, 701U),
  };
  return source;
}

const progression::MandatoryAxisPolicy& certified_policy() {
  static const progression::MandatoryAxisPolicy policy =
      progression::make_d5_mandatory_axis_fixture();
  return policy;
}

const progression::MandatoryAxisAdmission& certified_admission() {
  static const progression::MandatoryAxisAdmission admission = [] {
    progression::MandatoryAxisAdmission value{};
    (void)progression::admit_mandatory_axis_policy(certified_policy(), value);
    return value;
  }();
  return admission;
}

migration::ContractHeads contract_heads(
    const progression::AuthorityHeads& heads) {
  return {
      .universe_head = heads.universe_head,
      .topology_head = heads.topology_head,
      .law_head = heads.law_head,
      .content_head = heads.content_head,
  };
}

migration::MigrationRequest request_for(const migration::SaveDocument& source) {
  const auto& mandatory_policy = certified_policy();
  migration::MigrationRequest request{};
  request.expected_source = source.contract;
  request.policy = {
      .policy_version = 7U,
      .policy_id = 9001U,
      .decision_id = 9002U,
      .destination = {
          .format_version = migration::kMigrationSaveFormatVersion,
          .coordinate_schema = mandatory_policy.successor_schema,
          .heads = contract_heads(mandatory_policy.heads),
      },
      .x5_spawn_coordinate = mandatory_policy.added_axis_spawn_coordinate,
      .mandatory_axis_policy = &mandatory_policy,
      .mandatory_axis_admission = &certified_admission(),
  };
  return request;
}

std::vector<std::byte> encoded_source(const migration::SaveDocument& source) {
  std::vector<std::byte> encoded;
  expect(migration::encode_document(source, encoded) == migration::MigrationError::None,
         "D4 source encodes");
  return encoded;
}

void test_success_and_cold_reproduction() {
  const migration::SaveDocument source = source_document();
  const std::vector<std::byte> source_bytes = encoded_source(source);
  const migration::MigrationRequest request = request_for(source);
  migration::MigrationResult result{};
  const migration::MigrationError migrated = migration::migrate_d4_to_d5(source_bytes, request, result);
  expect(migrated == migration::MigrationError::None,
         "injective D4 to D5 migration succeeds");
  expect(result.original_bytes == source_bytes && source_bytes == encoded_source(source),
         "migration preserves immutable original bytes");
  expect(result.receipt.source_digest == migration::document_digest(source_bytes),
         "receipt records full source digest");
  expect(result.receipt.destination_digest == migration::document_digest(result.successor_bytes),
         "receipt records reproducible full successor digest");
  expect(result.receipt.mandatory_axis_policy_digest ==
             request.policy.mandatory_axis_policy->policy_digest &&
             result.receipt.mandatory_axis_evidence_head ==
                 request.policy.mandatory_axis_admission->evidence_head,
         "receipt retains the exact DIM-005 policy digest and evidence head");
  migration::SaveDocument successor;
  expect(migration::decode_document(result.successor_bytes, successor) == migration::MigrationError::None,
         "cold successor document decodes");
  expect(successor.contract == request.policy.destination && successor.receipt == result.receipt,
         "cold successor pins destination heads and receipt");
  expect(migration::validate_d5_document_against_policy(
             successor, *request.policy.mandatory_axis_policy,
             *request.policy.mandatory_axis_admission) == migration::MigrationError::None,
         "cold successor becomes live-admissible only against its full DIM-005 certificate");
  migration::SaveDocument altered_x5 = successor;
  altered_x5.records[0].axes[4] =
      request.policy.mandatory_axis_policy->added_axis_spawn_coordinate + 1;
  altered_x5.receipt.destination_digest = 0U;
  std::vector<std::byte> altered_x5_bytes;
  expect(migration::encode_document(altered_x5, altered_x5_bytes) ==
             migration::MigrationError::None,
         "in-bounds altered x5 document can be structurally re-encoded");
  altered_x5.receipt.destination_digest =
      migration::document_digest(altered_x5_bytes);
  expect(migration::encode_document(altered_x5, altered_x5_bytes) ==
             migration::MigrationError::None,
         "altered x5 document can carry repaired semantic and wire digests");
  migration::SaveDocument altered_x5_cold;
  expect(migration::decode_document(altered_x5_bytes, altered_x5_cold) ==
             migration::MigrationError::None &&
             migration::validate_d5_document_against_policy(
                 altered_x5_cold, *request.policy.mandatory_axis_policy,
                 *request.policy.mandatory_axis_admission) ==
                 migration::MigrationError::InvalidMandatoryAxisProof,
         "valid-in-bounds x5 changes fail live admission after checksum and semantic repair");
  std::vector<std::byte> cold_bytes;
  expect(migration::encode_document(successor, cold_bytes) == migration::MigrationError::None &&
             cold_bytes == result.successor_bytes,
         "cold successor byte and hash reproduction is exact");
  expect(successor.records.size() == source.records.size(), "all canonical records survive");
  for (std::size_t index = 0; index < source.records.size(); ++index) {
    const auto& before = source.records[index];
    const auto& after = successor.records[index];
    expect(before.kind == after.kind && before.identity == after.identity &&
               before.state_identity == after.state_identity &&
               before.reference_identity == after.reference_identity &&
               before.causal_head == after.causal_head &&
               before.resource_quantity == after.resource_quantity &&
               before.edge_progress == after.edge_progress,
           "identity, state, events, references, and resources are preserved");
    for (std::size_t axis = 0; axis < 4U; ++axis) {
      expect(before.axes[axis] == after.axes[axis], "D4 coordinate axis is byte-preserved");
    }
    expect(after.axes[4] == request.policy.x5_spawn_coordinate,
           "manifest policy alone initializes x5");
  }
  migration::MigrationResult repeated{};
  expect(migration::migrate_d4_to_d5(source_bytes, request, repeated) == migration::MigrationError::None &&
             repeated.successor_bytes == result.successor_bytes && repeated.receipt == result.receipt,
         "same source and policy reproduce deterministic successor bytes");
  expect(migration::migrate_d4_to_d5(result.successor_bytes, request, repeated) ==
             migration::MigrationError::AlreadyMigrated,
         "D5 retry fails closed instead of producing a second migration");

  progression::MandatoryAxisAdmission forged_evidence =
      *request.policy.mandatory_axis_admission;
  ++forged_evidence.evidence_head;
  migration::MigrationRequest alternate_evidence = request;
  alternate_evidence.policy.mandatory_axis_admission = &forged_evidence;
  migration::MigrationResult alternate{};
  expect(migration::migrate_d4_to_d5(source_bytes, alternate_evidence, alternate) ==
             migration::MigrationError::InvalidMandatoryAxisProof,
         "a forged nonzero DIM-005 evidence head cannot migrate");
}

void test_injective_and_order_controls() {
  migration::SaveDocument first = source_document();
  migration::SaveDocument second = first;
  second.records[0].resource_quantity++;
  const std::vector<std::byte> first_bytes = encoded_source(first);
  const std::vector<std::byte> second_bytes = encoded_source(second);
  migration::MigrationResult first_result{};
  migration::MigrationResult second_result{};
  expect(migration::migrate_d4_to_d5(first_bytes, request_for(first), first_result) == migration::MigrationError::None &&
             migration::migrate_d4_to_d5(second_bytes, request_for(second), second_result) == migration::MigrationError::None &&
             first_result.successor_bytes != second_result.successor_bytes,
         "distinct D4 records cannot collapse into one D5 successor");
  migration::SaveDocument duplicate = first;
  duplicate.records[1].identity = duplicate.records[0].identity;
  std::vector<std::byte> ignored;
  expect(migration::encode_document(duplicate, ignored) == migration::MigrationError::DuplicateIdentity,
         "duplicate canonical identity rejects");
  migration::SaveDocument unordered = first;
  std::swap(unordered.records[0], unordered.records[1]);
  expect(migration::encode_document(unordered, ignored) == migration::MigrationError::UnstableRecordOrder,
         "non-canonical source ordering rejects rather than sorting silently");
}

void test_adversarial_wire_rejections() {
  const migration::SaveDocument source = source_document();
  const migration::MigrationRequest request = request_for(source);
  const std::vector<std::byte> good = encoded_source(source);
  migration::MigrationResult untouched{};
  untouched.original_bytes = {std::byte{0xa5}};
  untouched.successor_bytes = {std::byte{0x5a}};
  const migration::MigrationResult sentinel = untouched;

  std::vector<std::byte> corrupt = good;
  corrupt[kRecordStart] ^= std::byte{1};
  expect(migration::migrate_d4_to_d5(corrupt, request, untouched) == migration::MigrationError::CorruptChecksum &&
             untouched.original_bytes == sentinel.original_bytes && untouched.successor_bytes == sentinel.successor_bytes,
         "corruption rejects atomically before output publication");

  std::vector<std::byte> unknown = good;
  unknown[kRecordStart] = std::byte{99};
  repair_checksum(unknown);
  expect(migration::migrate_d4_to_d5(unknown, request, untouched) == migration::MigrationError::UnknownRecordKind,
         "unknown canonical record kind rejects");

  std::vector<std::byte> dirty_unused = good;
  const std::size_t schema_axis5_offset = 16U + 1U + 5U * 8U + 5U * 8U;
  write_u64(dirty_unused, schema_axis5_offset, 999U);
  repair_checksum(dirty_unused);
  expect(migration::migrate_d4_to_d5(dirty_unused, request, untouched) == migration::MigrationError::DirtyUnusedAxis,
         "dirty unused source schema axis rejects");

  std::vector<std::byte> duplicate = good;
  write_u64(duplicate, kRecordStart + kRecordBytes + kRecordIdentityOffset, 1U);
  repair_checksum(duplicate);
  expect(migration::migrate_d4_to_d5(duplicate, request, untouched) == migration::MigrationError::DuplicateIdentity,
         "wire duplicate identity rejects");

  std::vector<std::byte> unstable = good;
  std::swap_ranges(unstable.begin() + static_cast<std::ptrdiff_t>(kRecordStart),
                   unstable.begin() + static_cast<std::ptrdiff_t>(kRecordStart + kRecordBytes),
                   unstable.begin() + static_cast<std::ptrdiff_t>(kRecordStart + kRecordBytes));
  repair_checksum(unstable);
  expect(migration::migrate_d4_to_d5(unstable, request, untouched) == migration::MigrationError::UnstableRecordOrder,
         "wire record reorder rejects instead of changing canonical order");

  std::vector<std::byte> overflow_count = good;
  write_u32(overflow_count, 12U, std::numeric_limits<std::uint32_t>::max());
  repair_checksum(overflow_count);
  expect(migration::migrate_d4_to_d5(overflow_count, request, untouched) == migration::MigrationError::LimitExceeded,
         "overflowing record-count request rejects before allocation");

  std::vector<std::byte> unsupported_version = good;
  write_u16(unsupported_version, 4U, 4U);
  repair_checksum(unsupported_version);
  expect(migration::migrate_d4_to_d5(unsupported_version, request, untouched) == migration::MigrationError::UnsupportedVersion,
         "unknown source format version rejects");

  migration::MigrationResult migrated{};
  expect(migration::migrate_d4_to_d5(good, request, migrated) == migration::MigrationError::None,
         "fixture migrates before cold evidence-head validation");
  std::vector<std::byte> missing_evidence = migrated.successor_bytes;
  write_u64(missing_evidence, kMandatoryAxisEvidenceHeadOffset, 0U);
  repair_checksum(missing_evidence);
  migration::SaveDocument ignored;
  expect(migration::decode_document(missing_evidence, ignored) == migration::MigrationError::InvalidContract,
         "cold D5 load rejects a missing DIM-005 evidence head");

  std::vector<std::byte> forged_evidence = migrated.successor_bytes;
  write_u64(forged_evidence, kMandatoryAxisEvidenceHeadOffset,
            migrated.receipt.mandatory_axis_evidence_head + 1U);
  write_u64(forged_evidence, kReceiptDestinationDigestOffset,
            migration::document_digest(forged_evidence));
  repair_checksum(forged_evidence);
  expect(migration::decode_document(forged_evidence, ignored) == migration::MigrationError::None &&
             migration::validate_d5_document_against_policy(
                 ignored, *request.policy.mandatory_axis_policy,
                 *request.policy.mandatory_axis_admission) ==
                 migration::MigrationError::InvalidMandatoryAxisProof,
         "cold decode remains structural while forged nonzero evidence fails live policy admission");

  std::vector<std::byte> missing_policy_digest = migrated.successor_bytes;
  write_u64(missing_policy_digest, kMandatoryAxisPolicyDigestOffset, 0U);
  repair_checksum(missing_policy_digest);
  expect(migration::decode_document(missing_policy_digest, ignored) ==
             migration::MigrationError::InvalidContract,
         "cold D5 load rejects a missing DIM-005 policy digest");
}

void test_policy_and_head_rejections() {
  const migration::SaveDocument source = source_document();
  const std::vector<std::byte> bytes = encoded_source(source);
  migration::MigrationResult result{};
  migration::MigrationRequest stale = request_for(source);
  stale.expected_source.heads.content_head++;
  expect(migration::migrate_d4_to_d5(bytes, stale, result) == migration::MigrationError::StaleSourceHead,
         "stale source content head rejects");
  migration::MigrationRequest noninjective = request_for(source);
  noninjective.policy.destination.coordinate_schema.universe_id =
      source.contract.coordinate_schema.universe_id;
  noninjective.policy.destination.coordinate_schema.schema_digest =
      universe::compute_schema_digest(noninjective.policy.destination.coordinate_schema);
  expect(migration::migrate_d4_to_d5(bytes, noninjective, result) ==
             migration::MigrationError::InvalidMandatoryAxisProof,
         "destination schema cannot diverge from the certified D5 policy");
  migration::MigrationRequest wrong_topology = request_for(source);
  ++wrong_topology.policy.destination.heads.topology_head;
  expect(migration::migrate_d4_to_d5(bytes, wrong_topology, result) ==
             migration::MigrationError::InvalidMandatoryAxisProof,
         "another topology head cannot reuse the D5 certificate");
  migration::MigrationRequest wrong_content = request_for(source);
  ++wrong_content.policy.destination.heads.content_head;
  expect(migration::migrate_d4_to_d5(bytes, wrong_content, result) ==
             migration::MigrationError::InvalidMandatoryAxisProof,
         "another content head cannot reuse the D5 certificate");
  progression::MandatoryAxisAdmission cross_paired = certified_admission();
  ++cross_paired.evidence_head;
  migration::MigrationRequest cross_pair = request_for(source);
  cross_pair.policy.mandatory_axis_admission = &cross_paired;
  expect(migration::migrate_d4_to_d5(bytes, cross_pair, result) ==
             migration::MigrationError::InvalidMandatoryAxisProof,
         "a policy and admission from different certificates cannot be cross-paired");
  migration::MigrationRequest missing_policy = request_for(source);
  missing_policy.policy.mandatory_axis_policy = nullptr;
  expect(migration::migrate_d4_to_d5(bytes, missing_policy, result) ==
             migration::MigrationError::InvalidContract,
         "migration rejects an absent mandatory-axis policy");
  progression::MandatoryAxisPolicy invalid_policy = certified_policy();
  ++invalid_policy.completion_event_identity;
  migration::MigrationRequest invalid_certificate = request_for(source);
  invalid_certificate.policy.mandatory_axis_policy = &invalid_policy;
  expect(migration::migrate_d4_to_d5(bytes, invalid_certificate, result) ==
             migration::MigrationError::InvalidMandatoryAxisProof,
         "migration rejects an invalid mandatory-axis policy even with a nonzero receipt");
  migration::MigrationRequest lossy = request_for(source);
  lossy.policy.lossy = true;
  expect(migration::migrate_d4_to_d5(bytes, lossy, result) == migration::MigrationError::ConsentRequired,
         "lossy migration without player consent rejects");
  lossy.policy.player_confirmed = true;
  expect(migration::migrate_d4_to_d5(bytes, lossy, result) == migration::MigrationError::LossyMigrationUnsupported,
         "confirmed lossy migration remains unsupported rather than silently losing state");
  migration::MigrationRequest skipped = request_for(source);
  skipped.policy.destination = contract(6U, 3001U, 3U, 13U);
  expect(migration::migrate_d4_to_d5(bytes, skipped, result) == migration::MigrationError::UnsupportedTransition,
         "D4 to D6 skip rejects");
  migration::SaveDocument later = source_document();
  later.contract = contract(6U, 3001U, 3U, 13U);
  const std::vector<std::byte> later_bytes = encoded_source(later);
  migration::MigrationRequest backward = request_for(source);
  backward.expected_source = later.contract;
  expect(migration::migrate_d4_to_d5(later_bytes, backward, result) ==
             migration::MigrationError::BackwardOrSkippedDimension,
         "later-dimension source cannot migrate backward into D5");
}

void test_allocation_failure_is_atomic() {
  const migration::SaveDocument source = source_document();
  const std::vector<std::byte> bytes = encoded_source(source);
  const migration::MigrationRequest request = request_for(source);
  bool eventually_succeeds = false;
  for (std::ptrdiff_t failure_index = 0; failure_index < 192; ++failure_index) {
    migration::MigrationResult output{};
    output.original_bytes = {std::byte{0xa5}};
    output.successor_bytes = {std::byte{0x5a}};
    const migration::MigrationResult sentinel = output;
    allocation_fault::fail_after = failure_index;
    const migration::MigrationError status = migration::migrate_d4_to_d5(bytes, request, output);
    allocation_fault::fail_after = -1;
    if (status == migration::MigrationError::None) {
      eventually_succeeds = true;
      break;
    }
    expect(status == migration::MigrationError::AllocationFailure &&
               output.original_bytes == sentinel.original_bytes && output.successor_bytes == sentinel.successor_bytes,
           "allocation failure leaves migration output atomic");
  }
  expect(eventually_succeeds, "migration eventually succeeds after allocation fault sweep");
}

}  // namespace

int main() {
  test_success_and_cold_reproduction();
  test_injective_and_order_controls();
  test_adversarial_wire_rejections();
  test_policy_and_head_rejections();
  test_allocation_failure_is_atomic();
  return failures == 0 ? 0 : 1;
}
