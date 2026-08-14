#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>

#include "sim/checkpoint/canonical_state.hpp"
#include "sim/tick/simulation.hpp"

namespace {
namespace contract = latticewake::universe::climate;
using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;

int failures = 0;
void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

constexpr std::uint64_t unit(contract::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

contract::ClimateManifest climate_manifest(std::uint32_t maximum_events = 1) {
  contract::ClimateManifestSpec spec{
      .schema_version = contract::kClimateManifestSchemaVersionV2,
      .manifest_id = 1,
      .generation = 1,
      .universe_id = 101,
      .world_id = 202,
      .world_head = 1,
      .universe_law_head = 1,
      .celestial_solution_head = 1,
      .topology_head = 1,
      .material_head = 1,
      .field_head = 1,
      .weather_grammar_id = 1,
      .forecast_model_id = 1,
      .cpu_fallback_id = 1,
      .calendar = {.calendar_id = 1,
                   .mode = contract::SeasonalMode::Cyclic,
                   .epoch_universe_tick = 0,
                   .cycle_duration = {100, 1},
                   .season_count = 1},
      .forcing_count = 1,
      .zone_count = 1,
      .event_type_count = 1,
      .topology_binding_count = 3,
      .resident_budget = {.maximum_active_regions = 1,
                          .maximum_active_fronts = 1,
                          .maximum_active_boundaries = 1,
                          .maximum_active_sources = 1,
                          .maximum_observers = 1,
                          .maximum_active_events = maximum_events,
                          .maximum_event_duration_ticks = 10,
                          .maximum_topology_zone_bindings = 3}};
  spec.calendar.seasons[0] = {.season_id = 1, .start_phase_numerator = 0};
  spec.forcings[0] = {.forcing_id = 2,
                      .kind = contract::ForcingKind::LocalWeatherSource,
                      .source_entity_id = 3,
                      .driver_head = 1,
                      .law_head = 1,
                      .response_field_id = 4,
                      .unit_id = 5,
                      .minimum_value = -10,
                      .maximum_value = 10,
                      .seasonal_driver = true};
  spec.zones[0] = {.zone_id = 20,
                   .topology_region_id = 30,
                   .topology_head = 1,
                   .active_axis_mask = UINT16_C(0x000f),
                   .environmental_media_mask = static_cast<std::uint32_t>(
                       contract::EnvironmentalMedium::Atmosphere),
                   .hazard_budget_units = 10};
  auto &type = spec.event_types[0];
  type = {.event_type_id = 3,
          .family = contract::WeatherFamily::Precipitation,
          .severity = contract::HazardSeverity::Harmful,
          .cause_forcing_id = 2,
          .minimum_warning_lead_ticks = 2,
          .shelter_rule_id = 4,
          .counterplay_rule_id = 5,
          .recovery_route_rule_id = 6,
          .effect_count = 1,
          .cue_count = 3,
          .zone_id = 20,
          .required_route_rule_id = 7,
          .required_route_target_kind = contract::TopologyTargetKind::Edge,
          .required_route_target_id = 10,
          .shelter_target_kind = contract::TopologyTargetKind::Node,
          .shelter_target_id = 1,
          .recovery_route_target_kind = contract::TopologyTargetKind::Edge,
          .recovery_route_target_id = 11};
  type.effects[0] = {.kind = contract::WeatherEffectKind::TopologyRouteCost,
                     .unit_id = unit(contract::EffectUnit::RouteCostUnits),
                     .minimum_value = 1,
                     .maximum_value = 1,
                     .disclosed_to_player = true,
                     .target_scope = contract::EffectTargetScope::TopologyEdge,
                     .combination_law = contract::EffectCombinationLaw::AddChecked,
                     .target_id = 10,
                     .aggregate_minimum_value = 0,
                     .aggregate_maximum_value = 10};
  type.cues[0] = {.kind = contract::AccessibilityCueKind::Pattern, .cue_id = 1};
  type.cues[1] = {.kind = contract::AccessibilityCueKind::Text, .cue_id = 2};
  type.cues[2] = {.kind = contract::AccessibilityCueKind::Audio, .cue_id = 3};
  spec.topology_bindings[0] = {.target_kind = contract::TopologyTargetKind::Node,
                               .target_id = 1,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 4,
                               .safety_roles = static_cast<std::uint8_t>(
                                   contract::TopologySafetyRole::Shelter),
                               .preserved_during_weather = true};
  spec.topology_bindings[1] = {.target_kind = contract::TopologyTargetKind::Edge,
                               .target_id = 10,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 7,
                               .safety_roles = static_cast<std::uint8_t>(
                                   contract::TopologySafetyRole::RequiredRoute),
                               .preserved_during_weather = true};
  spec.topology_bindings[2] = {.target_kind = contract::TopologyTargetKind::Edge,
                               .target_id = 11,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 6,
                               .safety_roles = static_cast<std::uint8_t>(
                                   contract::TopologySafetyRole::RecoveryRoute),
                               .preserved_during_weather = true};
  const auto build = contract::make_climate_manifest(spec);
  expect(build.status == contract::ManifestStatus::Valid && build.manifest.has_value(),
         "D4-compatible route-cost climate manifest admits");
  return *build.manifest;
}

contract::WeatherEvent route_cost_event(const contract::ClimateManifest &manifest) {
  return {.event_id = 1,
          .manifest_id = manifest.manifest_id,
          .manifest_generation = manifest.generation,
          .manifest_digest = manifest.canonical_digest,
          .universe_id = manifest.universe_id,
          .world_id = manifest.world_id,
          .world_head = manifest.world_head,
          .law_head = manifest.universe_law_head,
          .topology_head = manifest.topology_head,
          .event_type_id = 3,
          .cause_forcing_id = 2,
          .season_id = 1,
          .zone_id = 20,
          .start_universe_tick = 3,
          .end_universe_tick = 5,
          .update_cadence_ticks = 1,
          .forecast = {.model_id = manifest.forecast_model_id,
                       .issued_universe_tick = 1,
                       .earliest_start_tick = 3,
                       .latest_start_tick = 3,
                       .confidence_basis_points = 9000},
          .effect_count = 1,
          .effects = {{{.kind = contract::WeatherEffectKind::TopologyRouteCost,
                        .unit_id = unit(contract::EffectUnit::RouteCostUnits),
                        .value = 1}}},
          .manifest_schema_version = manifest.schema_version};
}

SimulationConfig config(const contract::ClimateManifest &manifest,
                        std::span<const contract::WeatherEvent> events) {
  return {.session_id = 77,
          .master_seed = 9,
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion,
          .climate_setup = {.manifest = &manifest,
                            .proposal = {.manifest_digest = manifest.canonical_digest,
                                         .input_digest = 6,
                                         .output_digest = 7,
                                         .universe_tick = 1,
                                         .deterministic_seed = 8,
                                         .scalar_cpu_fallback_complete = true,
                                         .emitted_events = events}}};
}

Command command_for(std::uint64_t tick, std::uint64_t sequence,
                    ActionKind kind) {
  return {.session_id = 77,
          .target_tick = tick,
          .issuer_id = 0,
          .issuer_sequence = sequence,
          .kind = kind,
          .actor_id = 0,
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion};
}

void test_climate_reduction_changes_d4_route_and_round_trips() {
  const auto manifest = climate_manifest();
  const std::array events = {route_cost_event(manifest)};
  auto weather = std::make_unique<Simulation>(config(manifest, events));
  auto clear = std::make_unique<Simulation>(SimulationConfig{.session_id = 77, .master_seed = 9, .ruleset_generation = 1,
                    .content_compatibility_generation = 1,
                    .tick_pipeline_version = latticewake::sim::kTickPipelineVersion});
  expect(weather->advance_one_tick({}).committed && clear->advance_one_tick({}).committed &&
             weather->canonical_hash() != clear->canonical_hash(),
         "admitted climate proposal is canonical even before its scheduled effect activates");
  expect(weather->advance_one_tick({}).committed && weather->advance_one_tick({}).committed,
         "scheduled route-cost event becomes active through fixed tick reduction");
  const std::array move = {command_for(4, 1, ActionKind::MovePositiveAxis0)};
  expect(weather->advance_one_tick(move).committed,
         "active climate retains the required D4 route while charging its declared cost");
  latticewake::sim::checkpoint::CanonicalBaseState state;
  expect(weather->export_base_state(state) && state.d4.transit[0].energy == 9 &&
             state.d4.climate.enabled && state.d4.climate.event_count == 1,
         "route-cost consequence is canonical base state, not presentation metadata");
  auto restored = std::make_unique<Simulation>(config(manifest, events));
  expect(restored->import_base_state(state) ==
             latticewake::sim::checkpoint::BaseStateImportStatus::Imported &&
             restored->canonical_hash() == weather->canonical_hash(),
         "climate base state cold-loads at the identical canonical head");
  expect(weather->advance_one_tick({}).committed && restored->advance_one_tick({}).committed &&
             weather->canonical_hash() == restored->canonical_hash(),
         "climate save continuation preserves effect expiry and canonical hash");
  const std::array return_move = {command_for(6, 2, ActionKind::MoveNegativeAxis0)};
  expect(weather->advance_one_tick(return_move).committed && weather->export_base_state(state) &&
             state.d4.transit[0].energy == 9 &&
             state.d4.climate.enabled && state.d4.climate.event_count == 0,
         "expired climate effect no longer charges the route");
}

void test_unsaveable_climate_setup_rejects_atomically() {
  const auto manifest = climate_manifest(5);
  std::array<contract::WeatherEvent, 5> events{};
  for (std::size_t index = 0; index < events.size(); ++index) {
    events[index] = route_cost_event(manifest);
    events[index].event_id = static_cast<std::uint64_t>(index + 1U);
  }
  auto climate = std::make_unique<Simulation>(config(manifest, events));
  const auto before = climate->snapshot();
  const auto receipt = climate->advance_one_tick({});
  expect(!receipt.committed &&
             receipt.d4_rejection == latticewake::sim::integration::D4Rejection::SetupUnavailable &&
             climate->snapshot().canonical_hash == before.canonical_hash &&
             climate->snapshot().tick == before.tick,
         "five-event D4 climate setup rejects before it can publish an unsaveable state");
}

} // namespace

int main() {
  test_climate_reduction_changes_d4_route_and_round_trips();
  test_unsaveable_climate_setup_rejects_atomically();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
