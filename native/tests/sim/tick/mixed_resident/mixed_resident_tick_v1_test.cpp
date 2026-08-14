#include "sim/tick/mixed_resident/mixed_resident_tick_v1.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace resident = latticewake::sim::state::mixed_resident;
namespace tick = latticewake::sim::tick::mixed_resident;

namespace {
void expect(bool condition, const char* message) {
  if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

resident::MixedResidentStateV1 make_state() {
  resident::MixedResidentStateV1 state{};
  state.heads = {.configuration_head = 11U, .content_catalog_head = 12U,
      .faction_catalog_head = 13U, .doctrine_catalog_head = 14U,
      .embodiment_catalog_head = 15U, .status_catalog_head = 16U};
  state.universe_id = 17U; state.world_id = 18U; state.axis_schema_digest = 19U;
  state.state_tick = 40U; state.dimension = resident::kMixedResidentDimensionV1;
  state.active_lane_count = resident::kMixedResidentActiveCountV1;
  for (std::size_t lane = 0U; lane < 7U; ++lane) {
    auto& value = state.lanes[lane];
    value.stable_identity = 100U + lane; value.faction_binding_identity = 200U + lane;
    value.content_binding_head = state.heads.content_catalog_head;
    value.faction_binding_head = state.heads.faction_catalog_head;
    value.doctrine_binding_head = state.heads.doctrine_catalog_head;
    value.embodiment_binding_head = state.heads.embodiment_catalog_head;
    value.issuer_sequence = lane; value.issuer_sequence_head = 300U + lane;
    value.coordinate.coordinate_head = 400U + lane; value.coordinate.reference_frame_id = 500U;
    value.coordinate.axes[0] = static_cast<std::int64_t>(lane);
    value.health_status = {.current_health = lane == 0U ? 80U : 100U, .maximum_health = 100U,
        .status_head = state.heads.status_catalog_head};
    value.role = static_cast<resident::ResidentRoleV1>(lane);
    value.team = lane == 0U ? resident::ResidentTeamV1::Wayfarer : lane == 1U ? resident::ResidentTeamV1::Allied :
        lane < 5U ? resident::ResidentTeamV1::Hostile : resident::ResidentTeamV1::Boss;
    value.lane = static_cast<std::uint8_t>(lane);
  }
  for (std::size_t lane = 5U; lane < 7U; ++lane)
    state.lanes[lane].boss = {.parent_identity = 900U, .phase_head = 901U,
        .phase_generation = 1U, .component_ordinal = static_cast<std::uint8_t>(lane - 5U), .active = 1U};
  resident::seal_mixed_resident_state_v1(state);
  return state;
}

tick::MixedResidentTickRequestV1 make_request(const resident::MixedResidentStateV1& state,
                                              const resident::MixedResidentValidationReceiptV1& receipt) {
  tick::MixedResidentTickRequestV1 request{};
  request.state = &state; request.state_receipt = &receipt;
  request.authority.state_context = {.expected_heads = state.heads, .universe_id = state.universe_id,
      .world_id = state.world_id, .axis_schema_digest = state.axis_schema_digest};
  request.authority.configuration_head = state.heads.configuration_head;
  request.authority.law_head = 21U; request.authority.content_head = state.heads.content_catalog_head;
  request.authority.doctrine_head = state.heads.doctrine_catalog_head; request.authority.law_identity = 22U;
  for (std::size_t lane = 0U; lane < 7U; ++lane) {
    request.pins[lane] = {.content_identity = 1000U + lane, .doctrine_identity = 2000U + lane,
        .content_head = state.heads.content_catalog_head, .doctrine_head = state.heads.doctrine_catalog_head,
        .lane = static_cast<std::uint8_t>(lane)};
    request.fallbacks[lane] = {.content_identity = 1000U + lane, .doctrine_identity = 2000U + lane,
        .deterministic_fallback_identity = 3000U + lane, .lane = static_cast<std::uint8_t>(lane),
        .worker_hint = static_cast<std::uint8_t>(7U - lane),
        .intent = lane == 0U ? tick::MixedResidentIntentV1::WayfarerCommand :
          lane == 1U ? tick::MixedResidentIntentV1::AlliedSupport :
          lane == 2U ? tick::MixedResidentIntentV1::HostilePressure :
          lane == 3U ? tick::MixedResidentIntentV1::ChampionCounter :
          lane == 4U ? tick::MixedResidentIntentV1::EchoMorph : tick::MixedResidentIntentV1::BossTelegraph};
  }
  request.wayfarer_command = {.issuer_sequence = state.lanes[0].issuer_sequence + 1U,
      .content_identity = request.pins[0].content_identity, .doctrine_identity = request.pins[0].doctrine_identity,
      .axis_delta = {1, 0, 0, 0}, .kind = tick::MixedResidentWayfarerCommandKindV1::Step};
  request.tick = state.state_tick + 1U; request.deadline_tick = request.tick;
  request.work_ceiling = tick::kMixedResidentTickMinimumWorkV1;
  return request;
}

resident::MixedResidentValidationReceiptV1 receipt_for(const resident::MixedResidentStateV1& state) {
  return resident::validate_mixed_resident_state_v1(state,
      {.expected_heads = state.heads, .universe_id = state.universe_id,
       .world_id = state.world_id, .axis_schema_digest = state.axis_schema_digest},
      resident::kMixedResidentValidationWorkCeilingV1);
}

void test_roles_d4_and_boss_sequence() {
  auto state = make_state(); auto receipt = receipt_for(state); auto request = make_request(state, receipt);
  tick::MixedResidentTickProposalV1 first{};
  expect(tick::propose_mixed_resident_tick_v1(request, first) == tick::MixedResidentTickStatusV1::Ready &&
      tick::validate_mixed_resident_tick_proposal_v1(first) == tick::MixedResidentTickStatusV1::Ready &&
      first.next_state.lanes[0].coordinate.axes[0] == 1 && first.next_state.lanes[1].coordinate.axes[1] == 0 &&
      first.next_state.lanes[2].coordinate.axes[0] == 1 && first.next_state.lanes[3].coordinate.axes[2] == 0 &&
      first.next_state.lanes[4].coordinate.axes[3] == 0 && first.witnesses[0].health_after == 81U &&
      first.witnesses[2].contact == 1U && first.witnesses[5].admitted_intent == tick::MixedResidentIntentV1::BossTelegraph &&
      first.witnesses[5].boss_phase_after == 2U && first.witnesses[7].event_digest == 0U,
      "seven roles use bounded D4 behavior, telegraph the boss, and preserve reserved lane seven");
  auto second_receipt = receipt_for(first.next_state); auto second_request = make_request(first.next_state, second_receipt);
  tick::MixedResidentTickProposalV1 second{};
  expect(tick::propose_mixed_resident_tick_v1(second_request, second) == tick::MixedResidentTickStatusV1::Ready &&
      second.witnesses[5].admitted_intent == tick::MixedResidentIntentV1::BossCommit &&
      second.next_state.lanes[5].boss.retired == 1U && second.next_state.lanes[6].boss.retired == 1U &&
      second.next_state.lanes[5].health_status.current_health == 0U &&
      second.next_state.lanes[6].health_status.status_mask == resident::kStatusRetiredBitV1,
      "both boss components commit then retire without erasing their witnesses");
}

void test_wayfarer_strike_is_canonical_contact_combat() {
  auto state = make_state();
  auto receipt = receipt_for(state);
  auto request = make_request(state, receipt);
  request.wayfarer_command.axis_delta = {};
  request.wayfarer_command.kind = tick::MixedResidentWayfarerCommandKindV1::Strike;
  tick::MixedResidentTickProposalV1 first{};
  expect(tick::propose_mixed_resident_tick_v1(request, first) ==
             tick::MixedResidentTickStatusV1::Ready &&
         first.next_state.lanes[2].health_status.current_health == 88U &&
         first.witnesses[2].health_before == 100U &&
         first.witnesses[2].health_after == 88U &&
         first.next_state.lanes[3].health_status.current_health == 100U,
         "Q strikes exactly the first contacted living opponent in canonical lane order");

  auto replay = first;
  replay.receipt.canonical_digest = 0U;
  expect(tick::propose_mixed_resident_tick_v1(request, replay) ==
             tick::MixedResidentTickStatusV1::Ready &&
         replay.receipt.canonical_digest == first.receipt.canonical_digest &&
         replay.next_state.canonical_digest == first.next_state.canonical_digest,
         "the contacted strike target and damage are deterministic replay state");

  auto distant = make_state();
  for (std::size_t lane = 2U; lane < 7U; ++lane)
    distant.lanes[lane].coordinate.axes = {100, 100, 100, 100};
  resident::seal_mixed_resident_state_v1(distant);
  auto distant_receipt = receipt_for(distant);
  auto distant_request = make_request(distant, distant_receipt);
  distant_request.wayfarer_command.axis_delta = {};
  distant_request.wayfarer_command.kind = tick::MixedResidentWayfarerCommandKindV1::Strike;
  tick::MixedResidentTickProposalV1 missed{};
  expect(tick::propose_mixed_resident_tick_v1(distant_request, missed) ==
             tick::MixedResidentTickStatusV1::Ready &&
         missed.next_state.lanes[2].health_status.current_health == 100U &&
         missed.next_state.lanes[3].health_status.current_health == 100U &&
         missed.next_state.lanes[4].health_status.current_health == 100U,
         "Q cannot damage an opponent outside the exact four-axis contact rule");
}

void test_admission_and_atomic_negative_controls() {
  auto state = make_state(); auto receipt = receipt_for(state); auto request = make_request(state, receipt);
  tick::MixedResidentTickProposalV1 output{}; output.receipt.canonical_digest = 77U;
  const auto before = output.receipt.canonical_digest;
  auto forged_state = state; ++forged_state.canonical_digest; request.state = &forged_state;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::StaleOrForgedState &&
      output.receipt.canonical_digest == before, "forged state rejects atomically");
  request.state = &state;
  auto forged = receipt; ++forged.canonical_digest; request.state_receipt = &forged;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::StaleOrForgedReceipt &&
      output.receipt.canonical_digest == before, "forged receipt rejects atomically");
  request.state_receipt = &receipt; ++request.authority.content_head;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::StaleAuthorityHeads &&
      output.receipt.canonical_digest == before, "stale content head rejects atomically");
  request = make_request(state, receipt); request.pins[4].doctrine_identity++;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::IdentityOrDoctrineMismatch,
      "doctrine pin mismatch rejects");
  request = make_request(state, receipt); request.fallbacks[2].intent = tick::MixedResidentIntentV1::EchoMorph;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::IllegalFallbackIntent,
      "role-incompatible fallback rejects");
  request = make_request(state, receipt); request.fallbacks[6].lane = 7U;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::ReservedLaneUsed,
      "reserved lane input rejects");
  request = make_request(state, receipt); request.cancellation_requested = 1U;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::Cancelled &&
      output.receipt.canonical_digest == before, "cancellation leaves all proposal output untouched");
  request = make_request(state, receipt); request.deadline_tick = request.tick - 1U;
  expect(tick::propose_mixed_resident_tick_v1(request, output) == tick::MixedResidentTickStatusV1::DeadlineExceeded &&
      output.receipt.canonical_digest == before, "expired logical deadline rejects before any state work");
}

void test_overflow_boss_laundering_and_determinism() {
  auto overflow_state = make_state(); overflow_state.lanes[0].issuer_sequence = std::numeric_limits<std::uint64_t>::max();
  resident::seal_mixed_resident_state_v1(overflow_state); auto overflow_receipt = receipt_for(overflow_state);
  auto overflow_request = make_request(overflow_state, overflow_receipt);
  overflow_request.wayfarer_command.issuer_sequence = 0U;
  tick::MixedResidentTickProposalV1 output{};
  expect(tick::propose_mixed_resident_tick_v1(overflow_request, output) == tick::MixedResidentTickStatusV1::ArithmeticOverflow,
      "issuer overflow rejects before proposal publication");
  auto laundered = make_state(); laundered.lanes[5].boss.phase_generation = 3U; laundered.lanes[6].boss.phase_generation = 3U;
  resident::seal_mixed_resident_state_v1(laundered); auto laundering_receipt = receipt_for(laundered);
  auto laundering_request = make_request(laundered, laundering_receipt);
  expect(tick::propose_mixed_resident_tick_v1(laundering_request, output) == tick::MixedResidentTickStatusV1::BossPhaseLaundering,
      "an active boss cannot launder an unrecognized phase generation");
  auto state = make_state(); auto receipt = receipt_for(state); auto left = make_request(state, receipt); auto right = left;
  const auto f0 = right.fallbacks[0]; right.fallbacks[0] = right.fallbacks[6]; right.fallbacks[6] = f0;
  for (auto& fallback : right.fallbacks) fallback.worker_hint ^= 0x7fU;
  tick::MixedResidentTickProposalV1 one{}; tick::MixedResidentTickProposalV1 two{};
  expect(tick::propose_mixed_resident_tick_v1(left, one) == tick::MixedResidentTickStatusV1::Ready &&
      tick::propose_mixed_resident_tick_v1(right, two) == tick::MixedResidentTickStatusV1::Ready &&
      one.receipt.canonical_digest == two.receipt.canonical_digest &&
      one.next_state.canonical_digest == two.next_state.canonical_digest,
      "fallback arrival order and worker hints cannot affect replay hashes");
}
}  // namespace

int main() {
  test_roles_d4_and_boss_sequence();
  test_wayfarer_strike_is_canonical_contact_combat();
  test_admission_and_atomic_negative_controls();
  test_overflow_boss_laundering_and_determinism();
  return 0;
}
