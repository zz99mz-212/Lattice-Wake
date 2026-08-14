#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "gameplay/climate/climate_gameplay.hpp"

namespace {
using namespace latticewake::gameplay::climate;

int failures = 0;
struct TestReductionSlot final {
  ClimateGameplayState state{};
  ClimateGameplayWorkspace workspace{};
};
struct TestReduction final {
  ClimateGameplayReceipt receipt{};
  const ClimateGameplayState &state;
};

TestReduction reduce_test(const contract::ClimateManifest &manifest,
                          const ClimateGameplayRequest &request,
                          TestReductionSlot &slot) {
  const auto receipt = reduce_climate_gameplay(manifest, request, slot.state,
                                                slot.workspace);
  return {.receipt = receipt, .state = slot.state};
}

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

constexpr std::uint64_t unit(contract::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

contract::EffectDefinition effect(contract::WeatherEffectKind kind,
                                  contract::EffectTargetScope scope,
                                  std::uint64_t target, std::int64_t minimum,
                                  std::int64_t maximum) {
  contract::EffectUnit effect_unit = contract::EffectUnit::UniverseTickDelta;
  switch (kind) {
  case contract::WeatherEffectKind::TopologyRouteCost:
  case contract::WeatherEffectKind::FactionRoutePreference:
    effect_unit = contract::EffectUnit::RouteCostUnits;
    break;
  case contract::WeatherEffectKind::TraversalFriction:
    effect_unit = contract::EffectUnit::PermilleDelta;
    break;
  case contract::WeatherEffectKind::VisibilityRange:
    effect_unit = contract::EffectUnit::DistanceMilliunits;
    break;
  case contract::WeatherEffectKind::ResourceAvailability:
    effect_unit = contract::EffectUnit::ResourcePermilleDelta;
    break;
  case contract::WeatherEffectKind::CombatModifier:
    effect_unit = contract::EffectUnit::CombatPermilleDelta;
    break;
  case contract::WeatherEffectKind::AiObservationVisibility:
    effect_unit = contract::EffectUnit::ObservationDistanceMilliunits;
    break;
  case contract::WeatherEffectKind::FountainDemand:
    effect_unit = contract::EffectUnit::DemandPermilleDelta;
    break;
  case contract::WeatherEffectKind::SurvivalDrain:
    effect_unit = contract::EffectUnit::ResourceMilliunitsPerTick;
    break;
  default:
    break;
  }
  return {.kind = kind,
          .unit_id = unit(effect_unit),
          .minimum_value = minimum,
          .maximum_value = maximum,
          .disclosed_to_player = true,
          .target_scope = scope,
          .combination_law = contract::EffectCombinationLaw::AddChecked,
          .target_id = target,
          .aggregate_minimum_value = -10000,
          .aggregate_maximum_value = 10000};
}

void populate_type(contract::WeatherEventTypeDefinition &type, std::uint64_t id,
                   contract::WeatherFamily family, std::uint64_t forcing,
                   std::uint64_t route, std::uint64_t shelter,
                   std::uint64_t recovery) {
  type.event_type_id = id;
  type.family = family;
  type.severity = contract::HazardSeverity::Harmful;
  type.cause_forcing_id = forcing;
  type.minimum_warning_lead_ticks = 2;
  type.shelter_rule_id = id + 1;
  type.counterplay_rule_id = id + 2;
  type.recovery_route_rule_id = id + 3;
  type.zone_id = 20;
  type.required_route_rule_id = id + 4;
  type.required_route_target_kind = contract::TopologyTargetKind::Edge;
  type.required_route_target_id = route;
  type.shelter_target_kind = contract::TopologyTargetKind::Node;
  type.shelter_target_id = shelter;
  type.recovery_route_target_kind = contract::TopologyTargetKind::Edge;
  type.recovery_route_target_id = recovery;
  type.cue_count = 3;
  type.cues[0] = {.kind = contract::AccessibilityCueKind::Pattern, .cue_id = id + 10};
  type.cues[1] = {.kind = contract::AccessibilityCueKind::Text, .cue_id = id + 11};
  type.cues[2] = {.kind = contract::AccessibilityCueKind::Audio, .cue_id = id + 12};
}

void binding(contract::TopologyZoneBinding &out, contract::TopologyTargetKind kind,
             std::uint64_t target, std::uint64_t head, std::uint64_t rule,
             contract::TopologySafetyRole role) {
  out = {.target_kind = kind,
         .target_id = target,
         .target_head = head,
         .zone_id = 20,
         .safety_rule_id = rule,
         .safety_roles = static_cast<std::uint8_t>(role),
         .preserved_during_weather = true};
}

contract::ClimateManifest manifest() {
  contract::ClimateManifestSpec spec{
      .schema_version = contract::kClimateManifestSchemaVersionV2,
      .manifest_id = 1,
      .generation = 2,
      .universe_id = 3,
      .world_id = 4,
      .world_head = 5,
      .universe_law_head = 6,
      .celestial_solution_head = 7,
      .topology_head = 8,
      .material_head = 9,
      .field_head = 10,
      .weather_grammar_id = 11,
      .forecast_model_id = 12,
      .cpu_fallback_id = 13,
      .calendar = {.calendar_id = 14,
                   .mode = contract::SeasonalMode::Cyclic,
                   .epoch_universe_tick = 0,
                   .cycle_duration = {1000, 1},
                   .season_count = 1},
      .forcing_count = 2,
      .zone_count = 1,
      .event_type_count = 2,
      .topology_binding_count = 8,
      .resident_budget = {.maximum_active_regions = 16,
                          .maximum_active_fronts = 16,
                          .maximum_active_boundaries = 16,
                          .maximum_active_sources = 16,
                          .maximum_observers = 16,
                          .maximum_active_events = 4,
                          .maximum_event_duration_ticks = 100,
                          .maximum_topology_zone_bindings = 8},
  };
  spec.calendar.seasons[0] = {.season_id = 15, .start_phase_numerator = 0};
  for (std::size_t index = 0; index < spec.forcing_count; ++index) {
    spec.forcings[index] = {.forcing_id = 30 + index,
                            .kind = contract::ForcingKind::LocalWeatherSource,
                            .source_entity_id = 50 + index,
                            .driver_head = 60 + index,
                            .law_head = spec.universe_law_head,
                            .response_field_id = 70 + index,
                            .unit_id = 80 + index,
                            .minimum_value = -1,
                            .maximum_value = 1,
                            .seasonal_driver = index == 0};
  }
  spec.zones[0] = {.zone_id = 20,
                   .topology_region_id = 21,
                   .topology_head = spec.topology_head,
                   .active_axis_mask = UINT16_C(0x000f),
                   .environmental_media_mask = static_cast<std::uint32_t>(
                       contract::EnvironmentalMedium::Atmosphere),
                   .hazard_budget_units = 100};

  populate_type(spec.event_types[0], 100, contract::WeatherFamily::Precipitation,
                30, 1000, 2000, 1001);
  auto &glass = spec.event_types[0];
  glass.effect_count = 8;
  glass.effects[0] = effect(contract::WeatherEffectKind::TopologyRouteCost,
                            contract::EffectTargetScope::TopologyEdge, 3000, 0, 10);
  glass.effects[1] = effect(contract::WeatherEffectKind::TraversalFriction,
                            contract::EffectTargetScope::Zone, 20, 0, 100);
  glass.effects[2] = effect(contract::WeatherEffectKind::VisibilityRange,
                            contract::EffectTargetScope::Zone, 20, 1, 1000);
  glass.effects[3] = effect(contract::WeatherEffectKind::TrailLifetime,
                            contract::EffectTargetScope::ActorPopulation, 4000, -10, 10);
  glass.effects[4] = effect(contract::WeatherEffectKind::FountainDemand,
                            contract::EffectTargetScope::Resource, 5000, -10, 100);
  glass.effects[5] = effect(contract::WeatherEffectKind::BossWarningLead,
                            contract::EffectTargetScope::Boss, 6000, 0, 100);
  glass.effects[6] = effect(contract::WeatherEffectKind::QuestTiming,
                            contract::EffectTargetScope::Quest, 7000, -10, 10);
  glass.effects[7] = effect(contract::WeatherEffectKind::SurvivalDrain,
                            contract::EffectTargetScope::ActorPopulation, 4000, 0, 100);

  populate_type(spec.event_types[1], 200, contract::WeatherFamily::EchoBloom,
                31, 1010, 2010, 1011);
  auto &echo = spec.event_types[1];
  echo.effect_count = 3;
  echo.effects[0] = effect(contract::WeatherEffectKind::ResourceAvailability,
                           contract::EffectTargetScope::Resource, 5000, -100, 100);
  echo.effects[1] = effect(contract::WeatherEffectKind::CombatModifier,
                           contract::EffectTargetScope::ActorPopulation, 4000, -100, 100);
  echo.effects[2] = effect(contract::WeatherEffectKind::AiObservationVisibility,
                           contract::EffectTargetScope::Zone, 20, 1, 1000);

  // Table is ordered (Node, Edge, Resource) then target ID, as CLM-001B
  // requires. The resource binding supports FountainDemand/Availability.
  binding(spec.topology_bindings[0], contract::TopologyTargetKind::Node, 2000,
          spec.topology_head, glass.shelter_rule_id,
          contract::TopologySafetyRole::Shelter);
  binding(spec.topology_bindings[1], contract::TopologyTargetKind::Node, 2010,
          spec.topology_head, echo.shelter_rule_id,
          contract::TopologySafetyRole::Shelter);
  binding(spec.topology_bindings[2], contract::TopologyTargetKind::Edge, 1000,
          spec.topology_head, glass.required_route_rule_id,
          contract::TopologySafetyRole::RequiredRoute);
  binding(spec.topology_bindings[3], contract::TopologyTargetKind::Edge, 1001,
          spec.topology_head, glass.recovery_route_rule_id,
          contract::TopologySafetyRole::RecoveryRoute);
  binding(spec.topology_bindings[4], contract::TopologyTargetKind::Edge, 1010,
          spec.topology_head, echo.required_route_rule_id,
          contract::TopologySafetyRole::RequiredRoute);
  binding(spec.topology_bindings[5], contract::TopologyTargetKind::Edge, 1011,
          spec.topology_head, echo.recovery_route_rule_id,
          contract::TopologySafetyRole::RecoveryRoute);
  spec.topology_bindings[6] = {.target_kind = contract::TopologyTargetKind::Edge,
                               .target_id = 3000,
                               .target_head = spec.topology_head,
                               .zone_id = 20};
  spec.topology_bindings[7] = {.target_kind = contract::TopologyTargetKind::Resource,
                               .target_id = 5000,
                               .target_head = spec.material_head,
                               .zone_id = 20};
  const auto build = contract::make_climate_manifest(spec);
  if (build.status != contract::ManifestStatus::Valid)
    std::cerr << "fixture manifest status=" << static_cast<unsigned>(build.status) << '\n';
  expect(build.status == contract::ManifestStatus::Valid && build.manifest.has_value(),
         "operational v2 Glass Rain / Echo Dust climate manifest admits");
  return *build.manifest;
}

contract::ClimateApplicationContext context_for(const contract::ClimateManifest &value) {
  return {.universe_id = value.universe_id,
          .world_id = value.world_id,
          .world_head = value.world_head,
          .universe_law_head = value.universe_law_head,
          .celestial_solution_head = value.celestial_solution_head,
          .topology_head = value.topology_head,
          .material_head = value.material_head,
          .field_head = value.field_head};
}

contract::WeatherEvent event_for(const contract::ClimateManifest &value,
                                 std::uint64_t event_id, std::size_t type_index,
                                 std::uint64_t start, std::uint64_t end) {
  const auto &type = value.event_types[type_index];
  contract::WeatherEvent event{
      .event_id = event_id,
      .manifest_id = value.manifest_id,
      .manifest_generation = value.generation,
      .manifest_digest = value.canonical_digest,
      .universe_id = value.universe_id,
      .world_id = value.world_id,
      .world_head = value.world_head,
      .law_head = value.universe_law_head,
      .topology_head = value.topology_head,
      .event_type_id = type.event_type_id,
      .cause_forcing_id = type.cause_forcing_id,
      .season_id = 15,
      .zone_id = 20,
      .start_universe_tick = start,
      .end_universe_tick = end,
      .update_cadence_ticks = 1,
      .forecast = {.model_id = value.forecast_model_id,
                   .issued_universe_tick = start - 2,
                   .earliest_start_tick = start,
                   .latest_start_tick = start,
                   .confidence_basis_points = 9000},
      .effect_count = type.effect_count,
      .manifest_schema_version = value.schema_version};
  for (std::size_t index = 0; index < type.effect_count; ++index) {
    event.effects[index] = {.kind = type.effects[index].kind,
                            .unit_id = type.effects[index].unit_id,
                            .value = type.effects[index].minimum_value};
    if (event.effects[index].value == 0)
      event.effects[index].value = 1;
  }
  return event;
}

ClimateGameplayRequest request_for(const contract::ClimateManifest &value,
                                   std::uint64_t tick,
                                   std::span<const contract::WeatherEvent> events,
                                   const ClimateGameplayState *previous = nullptr,
                                   std::uint64_t generation = 1) {
  return {.state_id = 900,
          .generation = generation,
          .context = context_for(value),
          .previous = previous,
          .proposal = {.manifest_digest = value.canonical_digest,
                       .input_digest = 51,
                       .output_digest = 52 + generation,
                       .universe_tick = tick,
                       .deterministic_seed = 53,
                       .scalar_cpu_fallback_complete = true,
                       .emitted_events = events}};
}

void test_lifecycle_effects_and_observations() {
  static TestReductionSlot first_slot{};
  static TestReductionSlot second_slot{};
  static TestReductionSlot third_slot{};
  const auto climate = manifest();
  std::array<contract::WeatherEvent, 3> events{{
      event_for(climate, 10, 0, 90, 130),   // Glass Rain active
      event_for(climate, 20, 1, 110, 130),  // Echo Dust forecast/scheduled
      event_for(climate, 30, 0, 20, 80),    // Expired before admission
  }};
  const auto first = reduce_test(climate, request_for(climate, 100, events), first_slot);
  expect(first.receipt.status == ClimateGameplayStatus::Ready,
         "forecast/active/expired climate proposal admits atomically");
  expect(first.receipt.active_events == 1 && first.receipt.scheduled_events == 1 &&
             first.receipt.expired_events == 1 && first.state.event_count == 2,
         "Glass Rain active, Echo Dust forecasted, expired event omitted");
  expect(first.receipt.identity_entries_indexed == 2 &&
             first.receipt.identity_sort_comparisons <=
                 climate_gameplay_sort_comparison_upper_bound(
                     first.receipt.identity_entries_indexed) &&
             first.receipt.timeline_sort_comparisons <=
                 climate_gameplay_sort_comparison_upper_bound(
                     first.receipt.retained_events),
         "compact identity and timeline heapsorts stay within declared O(N log N) work bounds");
  expect(first.state.safety_count == 1 && first.state.safety[0].required_route.preserved_during_weather &&
             first.state.safety[0].shelter.preserved_during_weather &&
             first.state.safety[0].recovery_route.preserved_during_weather,
         "every active harmful event carries required route, shelter, recovery safety");
  const std::array<contract::WeatherEffectKind, 8> glass_kinds{{
      contract::WeatherEffectKind::TopologyRouteCost,
      contract::WeatherEffectKind::TraversalFriction,
      contract::WeatherEffectKind::VisibilityRange,
      contract::WeatherEffectKind::TrailLifetime,
      contract::WeatherEffectKind::FountainDemand,
      contract::WeatherEffectKind::BossWarningLead,
      contract::WeatherEffectKind::QuestTiming,
      contract::WeatherEffectKind::SurvivalDrain}};
  for (const auto kind : glass_kinds) {
    bool present = false;
    for (std::size_t index = 0; index < first.state.zone_effect_count; ++index)
      present = present || first.state.zone_effects[index].kind == kind;
    expect(present, "Glass Rain yields every declared route/friction/visibility/trail/fountain/boss/quest/survival consequence");
  }
  expect(find_zone_effect(first.state, 20, contract::WeatherEffectKind::TopologyRouteCost,
                          contract::EffectTargetScope::TopologyEdge, 3000,
                          unit(contract::EffectUnit::RouteCostUnits)) != nullptr &&
             find_zone_effect(first.state, 20, contract::WeatherEffectKind::CombatModifier,
                              contract::EffectTargetScope::ActorPopulation, 4000,
                              unit(contract::EffectUnit::CombatPermilleDelta)) == nullptr,
         "sparse zone effect lookup is exact before and after Echo Dust activation");
  const ClimateObserverRequest player{.kind = ClimateObserverKind::Player,
                                      .observer_id = 1,
                                      .zone_id = 20};
  const ClimateObserverRequest ai{.kind = ClimateObserverKind::Ai,
                                  .observer_id = 1,
                                  .zone_id = 20};
  expect(observe_climate_gameplay(first.state, player) ==
             observe_climate_gameplay(first.state, ai),
         "player and AI consume the same bounded climate observation");

  const std::array<contract::WeatherEvent, 0> no_events{};
  const auto second = reduce_test(
      climate, request_for(climate, 120, no_events, &first.state, 2), second_slot);
  expect(second.receipt.status == ClimateGameplayStatus::Ready &&
             second.receipt.active_events == 2 && second.state.safety_count == 2,
         "scheduled Echo Dust becomes active through the same reducer lifecycle");
  std::array<contract::WeatherEvent, 1> exact_reissue{{first.state.events[0].event}};
  static TestReductionSlot reissue_slot{};
  const auto reissued = reduce_test(
      climate, request_for(climate, 120, exact_reissue, &first.state, 2), reissue_slot);
  expect(reissued.receipt.status == ClimateGameplayStatus::Ready &&
             reissued.receipt.identity_entries_indexed == 3 &&
             reissued.state.event_count == 2 &&
             reissued.receipt.identity_sort_comparisons <=
                 climate_gameplay_sort_comparison_upper_bound(3),
         "cross-set exact reissue is deduplicated by compact identity sort");
  bool echo_combat = false;
  bool echo_observation = false;
  for (std::size_t index = 0; index < second.state.zone_effect_count; ++index) {
    echo_combat = echo_combat || second.state.zone_effects[index].kind ==
                                    contract::WeatherEffectKind::CombatModifier;
    echo_observation = echo_observation || second.state.zone_effects[index].kind ==
                                         contract::WeatherEffectKind::AiObservationVisibility;
  }
  expect(echo_combat && echo_observation,
         "Echo Dust carries combat and bounded-observation consequences");
  const auto third = reduce_test(
      climate, request_for(climate, 131, no_events, &second.state, 3), third_slot);
  expect(third.receipt.status == ClimateGameplayStatus::Ready &&
             third.state.event_count == 0 && third.state.zone_effect_count == 0,
         "expired events leave no gameplay residue");
}

void test_determinism_overlap_encoding_and_negative_controls() {
  static TestReductionSlot consumer_slot{};
  static TestReductionSlot prosumer_slot{};
  static TestReductionSlot transient_slot{};
  const auto climate = manifest();
  auto glass = event_for(climate, 10, 0, 90, 130);
  auto duplicate_target = glass;
  duplicate_target.event_id = 20;
  duplicate_target.start_universe_tick = 95;
  duplicate_target.forecast = {.model_id = climate.forecast_model_id,
                               .issued_universe_tick = 93,
                               .earliest_start_tick = 95,
                               .latest_start_tick = 95,
                               .confidence_basis_points = 9000};
  std::array events{glass, duplicate_target};
  const auto consumer = reduce_test(
      climate, request_for(climate, 100, events), consumer_slot);
  auto prosumer_request = request_for(climate, 100, events);
  prosumer_request.presentation = {.graphics_tier = 9,
                                   .particle_density_per_mille = 10000,
                                   .volumetric_density_per_mille = 10000,
                                   .device_profile_digest = UINT64_C(0xdeadbeef)};
  const auto prosumer = reduce_test(climate, prosumer_request, prosumer_slot);
  expect(consumer.receipt.status == ClimateGameplayStatus::Ready &&
             prosumer.receipt.status == ClimateGameplayStatus::Ready &&
             climate_gameplay_states_exactly_equal(consumer.state, prosumer.state),
         "graphics/device metadata cannot alter canonical climate mechanics");
  expect(consumer.receipt.overlap_events_skipped == glass.effect_count &&
             consumer.state.zone_effects[0].source_event_id == glass.event_id,
         "earlier climate event wins every overlapping target deterministically");
  std::array<std::byte, 65536> encoded{};
  const auto encoding = encode_climate_gameplay_le(consumer.state, encoded);
  expect(encoding.status == ClimateGameplayEncodingStatus::Encoded && encoding.size > 0 &&
             consumer.state.head.canonical_digest == consumer.receipt.output_digest,
         "little-endian canonical state encoding and full canonical head exist");

  auto stale = request_for(climate, 100, events);
  stale.context.topology_head += 1;
  const auto stale_result = reduce_test(climate, stale, transient_slot);
  expect(stale_result.receipt.status == ClimateGameplayStatus::InvalidContext &&
             stale_result.state.head.state_id == 0,
         "stale topology head rejects before climate consequence admission");
  auto wrong_proposal_head = request_for(climate, 100, events);
  wrong_proposal_head.proposal.manifest_digest += 1;
  expect(reduce_test(climate, wrong_proposal_head, transient_slot).receipt.status ==
             ClimateGameplayStatus::ProposalHeadMismatch,
         "wrong CLM-002 proposal head rejects without borrowing climate authority");
  auto cancelled = request_for(climate, 100, events);
  cancelled.cancel_after_examined_events = 0;
  const auto cancelled_result = reduce_test(climate, cancelled, transient_slot);
  expect(cancelled_result.receipt.status == ClimateGameplayStatus::Cancelled &&
             cancelled_result.state.head.state_id == 0,
         "deterministic cancellation cannot partially publish gameplay state");
  auto unknown_unit = glass;
  unknown_unit.effects[0].unit_id += 1;
  std::array bad_unit{unknown_unit};
  expect(reduce_test(climate, request_for(climate, 100, bad_unit), transient_slot).receipt.status ==
             ClimateGameplayStatus::InvalidWeatherEvent,
         "unknown effect unit cannot enter gameplay state");
  std::array duplicate_id{glass, glass};
  expect(reduce_test(climate, request_for(climate, 100, duplicate_id), transient_slot).receipt.status ==
             ClimateGameplayStatus::DuplicateEvent,
         "duplicate event identity fails before partial publication");
  auto overflow = glass;
  overflow.effects[0].value = INT64_MAX;
  std::array overflow_events{overflow};
  expect(reduce_test(climate, request_for(climate, 100, overflow_events), transient_slot).receipt.status ==
             ClimateGameplayStatus::InvalidWeatherEvent,
         "out-of-range arithmetic input rejects before fixed effect algebra");
  auto invalid_previous = consumer.state;
  invalid_previous.events[0].phase = ClimateEventPhase::Scheduled;
  const std::array<contract::WeatherEvent, 0> no_events{};
  const auto stale_previous = reduce_test(
      climate, request_for(climate, 120, no_events, &invalid_previous, 2), transient_slot);
  expect(stale_previous.receipt.status == ClimateGameplayStatus::StalePreviousHead &&
             stale_previous.state.head.state_id == 0,
         "wrong prior lifecycle head rejects with no partial candidate publication");
  auto conflicting_reissue = consumer.state.events[0].event;
  conflicting_reissue.effects[0].value += 1;
  std::array<contract::WeatherEvent, 1> conflicting_events{{conflicting_reissue}};
  const auto cross_set_conflict = reduce_test(
      climate, request_for(climate, 110, conflicting_events, &consumer.state, 2),
      transient_slot);
  expect(cross_set_conflict.receipt.status == ClimateGameplayStatus::DuplicateEvent &&
             cross_set_conflict.state.head.state_id == 0,
         "cross-set conflicting event identity rejects after O(N log N) identity indexing");
  expect(climate_gameplay_sort_comparison_upper_bound(
             kMaximumClimateGameplayMergeReferences) == 49152 &&
             climate_gameplay_sort_comparison_upper_bound(
                 kMaximumClimateGameplayMergeReferences) <
                 kMaximumClimateGameplayMergeReferences *
                     kMaximumClimateGameplayMergeReferences,
         "maximum compact merge reference bound is logarithmic rather than quadratic");
}

} // namespace

int main() {
  test_lifecycle_effects_and_observations();
  test_determinism_overlap_encoding_and_negative_controls();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
