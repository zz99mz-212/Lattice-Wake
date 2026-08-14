#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

#include <cstdlib>
#include <iostream>

namespace mixed = latticewake::sim::state::mixed_resident;

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

mixed::MixedResidentStateV1 make_state() {
  mixed::MixedResidentStateV1 state{};
  state.heads = {.configuration_head = 1,
                 .content_catalog_head = 2,
                 .faction_catalog_head = 3,
                 .doctrine_catalog_head = 4,
                 .embodiment_catalog_head = 5,
                 .status_catalog_head = 6};
  state.universe_id = 10;
  state.world_id = 11;
  state.axis_schema_digest = 12;
  state.state_tick = 60;
  state.dimension = mixed::kMixedResidentDimensionV1;
  state.active_lane_count = mixed::kMixedResidentActiveCountV1;
  for (std::size_t index = 0; index < mixed::kMixedResidentActiveCountV1; ++index) {
    auto& lane = state.lanes[index];
    lane.stable_identity = 100 + index;
    lane.faction_binding_identity = 200 + index;
    lane.content_binding_head = state.heads.content_catalog_head;
    lane.faction_binding_head = state.heads.faction_catalog_head;
    lane.doctrine_binding_head = state.heads.doctrine_catalog_head;
    lane.embodiment_binding_head = state.heads.embodiment_catalog_head;
    lane.issuer_sequence = static_cast<std::uint64_t>(index);
    lane.issuer_sequence_head = 300 + index;
    lane.coordinate.coordinate_head = 400 + index;
    lane.coordinate.reference_frame_id = 500;
    lane.coordinate.axes[0] = static_cast<std::int64_t>(index);
    lane.health_status = {.current_health = 100, .maximum_health = 100,
                          .status_head = state.heads.status_catalog_head};
    lane.role = static_cast<mixed::ResidentRoleV1>(index);
    lane.team = index == 0 ? mixed::ResidentTeamV1::Wayfarer
              : index == 1 ? mixed::ResidentTeamV1::Allied
              : index < 5 ? mixed::ResidentTeamV1::Hostile
                          : mixed::ResidentTeamV1::Boss;
    lane.lane = static_cast<std::uint8_t>(index);
  }
  for (std::size_t index = 5; index < 7; ++index) {
    auto& lane = state.lanes[index];
    lane.boss = {.parent_identity = 999, .phase_head = 1000, .phase_generation = 1,
                 .component_ordinal = static_cast<std::uint8_t>(index - 5), .active = 1};
  }
  mixed::seal_mixed_resident_state_v1(state);
  return state;
}

mixed::MixedResidentImportContextV1 context_for(const mixed::MixedResidentStateV1& state) {
  return {.expected_heads = state.heads,
          .universe_id = state.universe_id,
          .world_id = state.world_id,
          .axis_schema_digest = state.axis_schema_digest};
}

void reseal(mixed::MixedResidentStateV1& state) {
  mixed::seal_mixed_resident_state_v1(state);
}

void test_valid_copy_commit_and_budgets() {
  const auto state = make_state();
  const auto context = context_for(state);
  const auto receipt = mixed::validate_mixed_resident_state_v1(
      state, context, mixed::kMixedResidentValidationWorkCeilingV1);
  mixed::MixedResidentImportResultV1 output{};
  const mixed::MixedResidentImportRequestV1 request{
      .source = &state, .context = context,
      .work_ceiling = mixed::kMixedResidentValidationWorkCeilingV1};
  expect(mixed::validate_mixed_resident_state_v1(state, context) == mixed::MixedResidentStateStatusV1::Ready &&
             receipt.status == mixed::MixedResidentStateStatusV1::Ready &&
             receipt.work_units == 96 &&
             mixed::import_mixed_resident_state_v1(request, output) == mixed::MixedResidentStateStatusV1::Ready &&
             output.state.canonical_digest == state.canonical_digest &&
             output.receipt.canonical_digest == receipt.canonical_digest,
         "valid exact seven-lane D4 state imports by copy-commit only");
  static_assert(sizeof(mixed::MixedResidentStateV1) <= mixed::kMixedResidentMaximumCanonicalBytesV1);
  expect(state.active_lane_count == 7 && mixed::kMixedResidentCapacityV1 == 8 &&
             state.canonical_size <= mixed::kMixedResidentMaximumCanonicalBytesV1,
         "fixed resident capacity and canonical byte ceiling stay literal");
}

void test_identity_lanes_and_catalog_negative_controls() {
  const auto valid = make_state();
  const auto context = context_for(valid);
  auto duplicate = valid;
  duplicate.lanes[1].stable_identity = duplicate.lanes[0].stable_identity;
  reseal(duplicate);
  expect(mixed::validate_mixed_resident_state_v1(duplicate, context) ==
             mixed::MixedResidentStateStatusV1::DuplicateIdentity,
         "duplicate resident identity rejects");
  auto shared_faction = valid;
  shared_faction.lanes[1].faction_binding_identity = shared_faction.lanes[0].faction_binding_identity;
  reseal(shared_faction);
  expect(mixed::validate_mixed_resident_state_v1(shared_faction, context) ==
             mixed::MixedResidentStateStatusV1::SharedFactionBindingIdentity,
         "shared faction-binding identity cannot launder a resident association");
  auto wrong_role = valid;
  wrong_role.lanes[3].role = mixed::ResidentRoleV1::Echo;
  reseal(wrong_role);
  expect(mixed::validate_mixed_resident_state_v1(wrong_role, context) ==
             mixed::MixedResidentStateStatusV1::InvalidRoleLane,
         "fixed role-to-lane mapping rejects caller renumbering");
  auto stale_context = context;
  ++stale_context.expected_heads.content_catalog_head;
  expect(mixed::validate_mixed_resident_state_v1(valid, stale_context) ==
             mixed::MixedResidentStateStatusV1::CatalogHeadMismatch,
         "catalog/config head mismatch rejects before import");
  auto digest_tamper = valid;
  ++digest_tamper.canonical_digest;
  expect(mixed::validate_mixed_resident_state_v1(digest_tamper, context) ==
             mixed::MixedResidentStateStatusV1::NonCanonicalDigest,
         "noncanonical digest rejects");
}

void test_boss_and_reserved_lane_negative_controls() {
  const auto valid = make_state();
  const auto context = context_for(valid);
  auto laundered = valid;
  laundered.lanes[4].boss = {.parent_identity = 999, .phase_head = 1000,
                              .phase_generation = 1, .active = 1};
  reseal(laundered);
  expect(mixed::validate_mixed_resident_state_v1(laundered, context) ==
             mixed::MixedResidentStateStatusV1::BossLaundering,
         "ordinary roles cannot acquire a boss parent witness");
  auto mismatched_boss = valid;
  mismatched_boss.lanes[6].boss.parent_identity++;
  reseal(mismatched_boss);
  expect(mixed::validate_mixed_resident_state_v1(mismatched_boss, context) ==
             mixed::MixedResidentStateStatusV1::BossLaundering,
         "boss components must retain one parent/phase witness");
  auto hidden_issuer = valid;
  hidden_issuer.lanes[7].issuer_sequence = 1;
  reseal(hidden_issuer);
  expect(mixed::validate_mixed_resident_state_v1(hidden_issuer, context) ==
             mixed::MixedResidentStateStatusV1::HiddenIssuerLane,
         "reserved lane seven cannot hide an issuer sequence");
  auto inactive_payload = valid;
  inactive_payload.lanes[7].content_binding_head = valid.heads.content_catalog_head;
  reseal(inactive_payload);
  expect(mixed::validate_mixed_resident_state_v1(inactive_payload, context) ==
             mixed::MixedResidentStateStatusV1::HiddenIssuerLane,
         "inactive lane cannot carry ignored nonzero payload data");
  auto retired = valid;
  retired.lanes[5].boss.active = 0;
  retired.lanes[5].boss.retired = 1;
  retired.lanes[5].health_status.current_health = 0;
  retired.lanes[5].health_status.status_mask = mixed::kStatusRetiredBitV1;
  reseal(retired);
  expect(mixed::validate_mixed_resident_state_v1(retired, context) ==
             mixed::MixedResidentStateStatusV1::Ready,
         "retired boss component remains explicit and non-active");
}

void test_cancellation_output_unchanged_and_work_ceiling() {
  const auto state = make_state();
  const auto context = context_for(state);
  mixed::MixedResidentImportResultV1 output{};
  output.state.canonical_digest = 44;
  output.receipt.canonical_digest = 55;
  const auto before = output;
  const mixed::MixedResidentImportRequestV1 cancelled{
      .source = &state, .context = context, .work_ceiling = 96, .cancellation_requested = 1};
  expect(mixed::import_mixed_resident_state_v1(cancelled, output) == mixed::MixedResidentStateStatusV1::Cancelled &&
             output.state.canonical_digest == before.state.canonical_digest &&
             output.receipt.canonical_digest == before.receipt.canonical_digest,
         "cancelled import leaves output untouched");
  expect(mixed::validate_mixed_resident_state_v1(state, context, 95).status ==
             mixed::MixedResidentStateStatusV1::WorkCeilingExceeded,
         "too-small explicit work ceiling rejects");
}

}  // namespace

int main() {
  test_valid_copy_commit_and_budgets();
  test_identity_lanes_and_catalog_negative_controls();
  test_boss_and_reserved_lane_negative_controls();
  test_cancellation_output_unchanged_and_work_ceiling();
  return 0;
}
