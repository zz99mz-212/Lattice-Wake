#include <cstdint>
#include <cstring>
#include <iostream>
#include <string_view>

#include "interop/d6_intents_v1.hpp"

namespace {

namespace abi = latticewake::interop::d6::intents::v1;
namespace high = latticewake::sim::progression::high_dimensions;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

arena_d6_intent_v1 valid_intent(arena_d6_intent_kind_v1 kind) {
  return {.struct_size = sizeof(arena_d6_intent_v1),
          .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
          .kind = kind,
          .reserved_must_be_zero = 0U,
          .route_id = UINT64_C(0x6001),
          .transition_id = UINT64_C(0x6002),
          .authority_head = UINT64_C(0x6003),
          .target_tick = UINT64_C(0x6004)};
}

void maps_every_legal_kind_without_second_guessing_authority() {
  struct Case final {
    arena_d6_intent_kind_v1 source;
    high::HighDimensionIntentKind expected;
  };
  constexpr Case cases[] = {
      {ARENA_D6_INTENT_SELECT_ROUTE_V1, high::HighDimensionIntentKind::SelectRoute},
      {ARENA_D6_INTENT_COMMIT_TRANSITION_V1, high::HighDimensionIntentKind::CommitTransition},
      {ARENA_D6_INTENT_SETTLE_TRANSITION_V1, high::HighDimensionIntentKind::SettleTransition},
      {ARENA_D6_INTENT_ADVANCE_TO_COOLDOWN_V1, high::HighDimensionIntentKind::AdvanceToCooldown},
  };
  for (const auto entry : cases) {
    const auto source = valid_intent(entry.source);
    high::HighDimensionIntent output{};
    expect(abi::import_intent(source, output) == ARENA_RESULT_OK &&
               output.kind == entry.expected && output.route_id == source.route_id &&
               output.transition_id == source.transition_id &&
               output.authority_head == source.authority_head &&
               output.target_tick == source.target_tick,
           "each declared public intent kind maps exactly once");
  }

  auto sparse = valid_intent(ARENA_D6_INTENT_SETTLE_TRANSITION_V1);
  sparse.route_id = 0U;
  sparse.authority_head = 0U;
  high::HighDimensionIntent output{};
  expect(abi::import_intent(sparse, output) == ARENA_RESULT_OK,
         "mapper leaves field-level D6 legality to the canonical authority");
}

void rejects_malformed_requests_atomically() {
  const auto valid = valid_intent(ARENA_D6_INTENT_SELECT_ROUTE_V1);
  high::HighDimensionIntent preserved{.kind = high::HighDimensionIntentKind::SettleTransition,
                                      .route_id = 7U,
                                      .transition_id = 8U,
                                      .authority_head = 9U,
                                      .target_tick = 10U};
  const auto before = preserved;

  auto unsupported = valid;
  unsupported.abi_version++;
  expect(abi::import_intent(unsupported, preserved) == ARENA_RESULT_UNSUPPORTED_ABI_VERSION &&
             std::memcmp(&preserved, &before, sizeof(before)) == 0,
         "unsupported ABI preserves destination");
  auto wrong_size = valid;
  wrong_size.struct_size--;
  expect(abi::import_intent(wrong_size, preserved) == ARENA_RESULT_INVALID_STRUCT_SIZE &&
             std::memcmp(&preserved, &before, sizeof(before)) == 0,
         "wrong size preserves destination");
  auto reserved = valid;
  reserved.reserved_must_be_zero = 1U;
  expect(abi::import_intent(reserved, preserved) == ARENA_RESULT_INVALID_ARGUMENT &&
             std::memcmp(&preserved, &before, sizeof(before)) == 0,
         "nonzero reserved field preserves destination");
  auto unknown = valid;
  unknown.kind = UINT32_C(99);
  expect(abi::import_intent(unknown, preserved) == ARENA_RESULT_INVALID_ENUM &&
             std::memcmp(&preserved, &before, sizeof(before)) == 0,
         "unknown intent kind preserves destination");
}

void maps_every_authority_receipt_atomically() {
  struct Case final {
    high::HighDimensionIntentStatus source;
    arena_d6_intent_status_v1 expected;
  };
  constexpr Case cases[] = {
      {high::HighDimensionIntentStatus::Committed, ARENA_D6_INTENT_COMMITTED_V1},
      {high::HighDimensionIntentStatus::NotActive, ARENA_D6_INTENT_NOT_ACTIVE_V1},
      {high::HighDimensionIntentStatus::ObjectiveComplete, ARENA_D6_INTENT_OBJECTIVE_COMPLETE_V1},
      {high::HighDimensionIntentStatus::StaleAuthority, ARENA_D6_INTENT_STALE_AUTHORITY_V1},
      {high::HighDimensionIntentStatus::IllegalRoute, ARENA_D6_INTENT_ILLEGAL_ROUTE_V1},
      {high::HighDimensionIntentStatus::IllegalTransition, ARENA_D6_INTENT_ILLEGAL_TRANSITION_V1},
      {high::HighDimensionIntentStatus::IllegalTransit, ARENA_D6_INTENT_ILLEGAL_TRANSIT_V1},
      {high::HighDimensionIntentStatus::TransitNotDue, ARENA_D6_INTENT_TRANSIT_NOT_DUE_V1},
      {high::HighDimensionIntentStatus::ArithmeticOverflow, ARENA_D6_INTENT_ARITHMETIC_OVERFLOW_V1},
      {high::HighDimensionIntentStatus::InsufficientEnergy, ARENA_D6_INTENT_INSUFFICIENT_ENERGY_V1},
      {high::HighDimensionIntentStatus::CooldownActive, ARENA_D6_INTENT_COOLDOWN_ACTIVE_V1},
      {high::HighDimensionIntentStatus::IllegalAdvance, ARENA_D6_INTENT_ILLEGAL_ADVANCE_V1},
  };
  for (const auto entry : cases) {
    const high::HighDimensionIntentReceipt source{.status = entry.source,
                                                   .canonical_head = UINT64_C(77),
                                                   .committed_tick = UINT64_C(88)};
    arena_d6_intent_receipt_v1 output{};
    expect(abi::export_receipt(source, output) == ARENA_RESULT_OK &&
               output.struct_size == sizeof(output) &&
               output.abi_version == ARENA_D6_INTENT_ABI_VERSION_V1 &&
               output.status == entry.expected &&
               output.committed ==
                   (entry.expected == ARENA_D6_INTENT_COMMITTED_V1 ? UINT32_C(1) : UINT32_C(0)) &&
               output.canonical_head == source.canonical_head &&
               output.committed_tick == source.committed_tick,
           "each canonical receipt status maps exactly once");
  }

  arena_d6_intent_receipt_v1 preserved{};
  std::memset(&preserved, 0xa5, sizeof(preserved));
  const auto before = preserved;
  const high::HighDimensionIntentReceipt hostile{
      .status = static_cast<high::HighDimensionIntentStatus>(99U),
      .canonical_head = 1U,
      .committed_tick = 2U};
  expect(abi::export_receipt(hostile, preserved) == ARENA_RESULT_INTERNAL_FAILURE &&
             std::memcmp(&preserved, &before, sizeof(before)) == 0,
         "unknown private status cannot partially publish a receipt");
}

}  // namespace

int main() {
  maps_every_legal_kind_without_second_guessing_authority();
  rejects_malformed_requests_atomically();
  maps_every_authority_receipt_atomically();
  if (failures != 0) {
    std::cerr << failures << " D6 intent mapper test(s) failed\n";
    return 1;
  }
  std::cout << "D6 intent mapper tests passed\n";
  return 0;
}
