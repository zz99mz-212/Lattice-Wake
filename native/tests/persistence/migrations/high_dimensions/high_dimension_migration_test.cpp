#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <span>
#include <string_view>
#include <vector>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"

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

namespace migration = latticewake::persistence::migrations::high_dimensions;
namespace high = latticewake::universe::progression::high_dimensions;

constexpr std::size_t kHeaderBytes = 513U;
constexpr std::size_t kRecordStart = kHeaderBytes - sizeof(std::uint64_t);
constexpr std::size_t kRecordBytes = 169U;
int failures = 0;

void expect(bool value, std::string_view message) {
  if (!value) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

void write_u16(std::vector<std::byte>& bytes, std::size_t offset, std::uint16_t value) {
  bytes[offset] = static_cast<std::byte>(value);
  bytes[offset + 1U] = static_cast<std::byte>(value >> 8U);
}
void repair_checksum(std::vector<std::byte>& bytes) {
  std::uint64_t digest = UINT64_C(14695981039346656037);
  for (std::size_t index = 0; index < bytes.size() - sizeof(std::uint64_t); ++index) {
    digest ^= std::to_integer<std::uint8_t>(bytes[index]);
    digest *= UINT64_C(1099511628211);
  }
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    bytes[bytes.size() - sizeof(std::uint64_t) + shift / 8U] =
        static_cast<std::byte>(digest >> shift);
  }
}

migration::ContractHeads heads(std::uint64_t base) {
  return {.universe_head = base + 1U, .topology_head = base + 2U,
          .law_head = base + 3U, .content_head = base + 4U};
}
migration::ContractHeads heads(const high::HighDimensionAuthorityHeads& value) {
  return {.universe_head = value.universe_head, .topology_head = value.topology_head,
          .law_head = value.law_head, .content_head = value.content_head};
}
const high::HighDimensionPolicy& policy_for(std::uint8_t dimension) {
  static const std::array<high::HighDimensionPolicy, high::kHighDimensionPolicyCount> policies =
      high::make_all_high_dimension_fixtures();
  return policies[dimension - 6U];
}
const high::HighDimensionAdmission& admission_for(std::uint8_t dimension) {
  static const std::array<high::HighDimensionAdmission, high::kHighDimensionPolicyCount> admissions = [] {
    std::array<high::HighDimensionAdmission, high::kHighDimensionPolicyCount> result{};
    for (std::size_t index = 0; index < result.size(); ++index) {
      (void)high::admit_high_dimension_policy(policy_for(static_cast<std::uint8_t>(index + 6U)), result[index]);
    }
    return result;
  }();
  return admissions[dimension - 6U];
}

migration::SessionRecord record(migration::SessionRecordKind kind, std::uint64_t id,
                                 const latticewake::universe::AxisSchema& schema) {
  migration::SessionRecord value{};
  value.kind = kind; value.identity = id;
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) value.axes[axis] = 0;
  value.axes[0] = id % 2U == 0U ? 1 : -1;
  value.state_identity = 100U + id; value.reference_identity = 200U + id;
  value.causal_head = 300U + id; value.resource_quantity = 400U + id;
  value.lore_pin = 500U + id; value.climate_pin = 600U + id;
  return value;
}

migration::SessionDocument d5_source() {
  const auto& policy = policy_for(6U);
  migration::SessionDocument source{};
  source.contract = {.coordinate_schema = policy.predecessor_schema, .heads = heads(100U)};
  source.records = {
      record(migration::SessionRecordKind::Actor, 1U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::Actor, 2U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::TopologyReference, 1U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::CombatState, 1U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::Inventory, 1U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::Resource, 1U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::CausalEvent, 1U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::LorePin, 1U, source.contract.coordinate_schema),
      record(migration::SessionRecordKind::ClimatePin, 1U, source.contract.coordinate_schema),
  };
  return source;
}

std::vector<std::byte> encode(const migration::SessionDocument& document) {
  std::vector<std::byte> output;
  expect(migration::encode_document(document, output) == migration::MigrationError::None,
         "fixture document encodes");
  return output;
}

migration::MigrationRequest request_for(const migration::SessionDocument& source,
                                        std::uint8_t successor_dimension) {
  return {.expected_source = source.contract, .policy = &policy_for(successor_dimension),
          .admission = &admission_for(successor_dimension)};
}

void test_sequential_d5_to_d12_and_axis_ablations() {
  migration::SessionDocument current = d5_source();
  std::vector<std::byte> current_bytes = encode(current);
  for (std::uint8_t successor_dimension = 6U; successor_dimension <= 12U; ++successor_dimension) {
    const auto source_before = current;
    migration::MigrationResult result{};
    const auto status = migration::migrate_one_dimension(
        current_bytes, request_for(current, successor_dimension), result);
    expect(status == migration::MigrationError::None, "each sequential D -> D+1 migration succeeds");
    expect(result.original_bytes == current_bytes &&
               result.receipt.source_digest == migration::document_digest(current_bytes) &&
               result.receipt.destination_digest == migration::document_digest(result.successor_bytes),
           "atomic result retains exact source and reproducible receipt digests");
    expect(result.receipt.predecessor_dimension == successor_dimension - 1U &&
               result.receipt.successor_dimension == successor_dimension &&
               result.receipt.predecessor_schema_digest == source_before.contract.coordinate_schema.schema_digest &&
               result.receipt.successor_schema_digest == policy_for(successor_dimension).successor_schema.schema_digest &&
               result.receipt.predecessor_heads == source_before.contract.heads &&
               result.receipt.successor_heads == heads(policy_for(successor_dimension).heads) &&
               result.receipt.policy_digest == admission_for(successor_dimension).policy_digest &&
               result.receipt.policy_evidence_head == admission_for(successor_dimension).evidence_head,
           "receipt pins exact predecessor/successor schemas, heads, and policy certificate");
    migration::SessionDocument successor{};
    expect(migration::decode_document(result.successor_bytes, successor) == migration::MigrationError::None &&
               migration::validate_document_against_policy(successor, policy_for(successor_dimension),
                                                           admission_for(successor_dimension)) == migration::MigrationError::None,
           "every successor cold-validates only against its exact high-dimension admission");
    const auto added_axis = static_cast<std::size_t>(successor_dimension - 1U);
    expect(successor.records.size() == source_before.records.size(), "bounded record count is preserved");
    for (std::size_t index = 0; index < successor.records.size(); ++index) {
      const auto& before = source_before.records[index];
      const auto& after = successor.records[index];
      expect(before.kind == after.kind && before.identity == after.identity &&
                 before.edge_progress == after.edge_progress && before.state_identity == after.state_identity &&
                 before.reference_identity == after.reference_identity && before.causal_head == after.causal_head &&
                 before.resource_quantity == after.resource_quantity && before.lore_pin == after.lore_pin &&
                 before.climate_pin == after.climate_pin,
             "state, resource, lore, climate, and causal pins are byte-preserved");
      for (std::size_t axis = 0; axis < added_axis; ++axis) {
        expect(before.axes[axis] == after.axes[axis], "all prior axes are preserved");
      }
      expect(after.axes[added_axis] == policy_for(successor_dimension).added_axis.spawn_coordinate,
             "only the newly admitted axis is injected from policy spawn");
    }
    migration::SessionDocument ablated = successor;
    ablated.records.front().axes[added_axis] = policy_for(successor_dimension).added_axis.objective_coordinate;
    ablated.receipt.destination_digest = 0U;
    std::vector<std::byte> ablated_bytes = encode(ablated);
    ablated.receipt.destination_digest = migration::document_digest(ablated_bytes);
    ablated_bytes = encode(ablated);
    migration::SessionDocument cold_ablated{};
    expect(migration::decode_document(ablated_bytes, cold_ablated) == migration::MigrationError::None &&
               migration::validate_document_against_policy(cold_ablated, policy_for(successor_dimension),
                                                           admission_for(successor_dimension)) == migration::MigrationError::WrongAddedAxis,
           "each D6-D12 added-axis ablation fails exact cold policy validation");
    current = std::move(successor);
    current_bytes = std::move(result.successor_bytes);
  }
}

void test_negative_controls() {
  const auto source = d5_source();
  const auto source_bytes = encode(source);
  migration::MigrationResult sentinel{};
  sentinel.original_bytes = {std::byte{0xa5}}; sentinel.successor_bytes = {std::byte{0x5a}};
  const auto saved = sentinel;
  auto corrupt = source_bytes; corrupt[kRecordStart] ^= std::byte{1};
  expect(migration::migrate_one_dimension(corrupt, request_for(source, 6U), sentinel) == migration::MigrationError::CorruptChecksum &&
             sentinel.original_bytes == saved.original_bytes && sentinel.successor_bytes == saved.successor_bytes,
         "corrupt source rejects before any result publication");
  auto unknown = source_bytes; unknown[kRecordStart] = std::byte{99}; repair_checksum(unknown);
  expect(migration::migrate_one_dimension(unknown, request_for(source, 6U), sentinel) == migration::MigrationError::UnknownRecordKind,
         "unknown record kind fails closed");
  auto wrong_version = source_bytes; write_u16(wrong_version, 4U, 2U); repair_checksum(wrong_version);
  expect(migration::migrate_one_dimension(wrong_version, request_for(source, 6U), sentinel) == migration::MigrationError::UnsupportedVersion,
         "unknown wire version fails closed");
  auto unordered = source_bytes;
  std::swap_ranges(unordered.begin() + static_cast<std::ptrdiff_t>(kRecordStart),
                   unordered.begin() + static_cast<std::ptrdiff_t>(kRecordStart + kRecordBytes),
                   unordered.begin() + static_cast<std::ptrdiff_t>(kRecordStart + kRecordBytes));
  repair_checksum(unordered);
  expect(migration::migrate_one_dimension(unordered, request_for(source, 6U), sentinel) == migration::MigrationError::UnstableRecordOrder,
         "wire record order is never silently normalized");
  auto stale = request_for(source, 6U); ++stale.expected_source.heads.content_head;
  expect(migration::migrate_one_dimension(source_bytes, stale, sentinel) == migration::MigrationError::StaleSourceContract,
         "cross-paired source heads reject");
  auto skip = request_for(source, 7U);
  expect(migration::migrate_one_dimension(source_bytes, skip, sentinel) == migration::MigrationError::BackwardOrSkippedDimension,
         "D5 -> D7 skip rejects");
  auto cancelled = request_for(source, 6U); cancelled.cancelled = true;
  expect(migration::migrate_one_dimension(source_bytes, cancelled, sentinel) == migration::MigrationError::Cancelled &&
             sentinel.original_bytes == saved.original_bytes && sentinel.successor_bytes == saved.successor_bytes,
         "cancellation is explicit and atomic");
  high::HighDimensionAdmission cross_paired = admission_for(6U);
  ++cross_paired.evidence_head;
  auto forged = request_for(source, 6U); forged.admission = &cross_paired;
  expect(migration::migrate_one_dimension(source_bytes, forged, sentinel) == migration::MigrationError::InvalidPolicyAdmission,
         "policy/admission cross-pair rejects");
  high::HighDimensionPolicy wrong_head = policy_for(6U);
  ++wrong_head.heads.content_head;
  auto wrong_policy_head = request_for(source, 6U); wrong_policy_head.policy = &wrong_head;
  expect(migration::migrate_one_dimension(source_bytes, wrong_policy_head, sentinel) == migration::MigrationError::InvalidPolicyAdmission,
         "policy head mutation rejects against its admission");
  migration::MigrationResult d6{};
  expect(migration::migrate_one_dimension(source_bytes, request_for(source, 6U), d6) == migration::MigrationError::None,
         "D6 fixture prepares backward check");
  migration::SessionDocument d6_document{};
  expect(migration::decode_document(d6.successor_bytes, d6_document) == migration::MigrationError::None,
         "D6 fixture decodes");
  expect(migration::validate_document_against_policy(d6_document, policy_for(7U), admission_for(7U)) ==
             migration::MigrationError::InvalidPolicyPair,
         "a valid but wrong high-dimension policy cannot admit a D6 document");
  expect(migration::migrate_one_dimension(d6.successor_bytes, request_for(d6_document, 6U), sentinel) == migration::MigrationError::BackwardOrSkippedDimension,
         "backward D6 -> D6 request rejects");
}

void test_allocation_atomicity() {
  const auto source = d5_source();
  const auto source_bytes = encode(source);
  bool succeeded = false;
  for (std::ptrdiff_t failure = 0; failure < 256; ++failure) {
    migration::MigrationResult output{};
    output.original_bytes = {std::byte{0xa5}}; output.successor_bytes = {std::byte{0x5a}};
    const auto sentinel = output;
    allocation_fault::fail_after = failure;
    const auto status = migration::migrate_one_dimension(source_bytes, request_for(source, 6U), output);
    allocation_fault::fail_after = -1;
    if (status == migration::MigrationError::None) { succeeded = true; break; }
    expect(status == migration::MigrationError::AllocationFailure && output.original_bytes == sentinel.original_bytes &&
               output.successor_bytes == sentinel.successor_bytes,
           "every allocation failure leaves output untouched");
  }
  expect(succeeded, "migration succeeds once allocation is available");
}

}  // namespace

int main() {
  test_sequential_d5_to_d12_and_axis_ablations();
  test_negative_controls();
  test_allocation_atomicity();
  return failures == 0 ? 0 : 1;
}
