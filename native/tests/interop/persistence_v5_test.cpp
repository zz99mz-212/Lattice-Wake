#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <thread>
#include <vector>

#include "arena/persistence_v5.h"
#include "persistence/artifact.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/climate/climate_manifest.hpp"

namespace {

namespace climate = latticewake::universe::climate;
using latticewake::persistence::ArtifactError;
using latticewake::persistence::Replay;
using latticewake::persistence::ResumableClimateSetup;
using latticewake::persistence::ResumableSave;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

constexpr std::uint64_t unit(climate::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

/* This deliberately small valid contract makes the save carry an active
 * weather event while the default D4 bootstrap carries its canonical
 * champion/ghost/enemy/boss/fountain encounter image. */
climate::ClimateManifest climate_manifest() {
  climate::ClimateManifestSpec spec{
      .schema_version = climate::kClimateManifestSchemaVersionV2,
      .manifest_id = 1, .generation = 1, .universe_id = 101, .world_id = 202,
      .world_head = 1, .universe_law_head = 1, .celestial_solution_head = 1,
      .topology_head = 1, .material_head = 1, .field_head = 1,
      .weather_grammar_id = 1, .forecast_model_id = 1, .cpu_fallback_id = 1,
      .calendar = {.calendar_id = 1, .mode = climate::SeasonalMode::Cyclic,
                   .epoch_universe_tick = 0, .cycle_duration = {100, 1},
                   .season_count = 1},
      .forcing_count = 1, .zone_count = 1, .event_type_count = 1,
      .topology_binding_count = 3,
      .resident_budget = {.maximum_active_regions = 1,
                          .maximum_active_fronts = 1,
                          .maximum_active_boundaries = 1,
                          .maximum_active_sources = 1,
                          .maximum_observers = 1,
                          .maximum_active_events = 1,
                          .maximum_event_duration_ticks = 10,
                          .maximum_topology_zone_bindings = 3}};
  spec.calendar.seasons[0] = {.season_id = 1, .start_phase_numerator = 0};
  spec.forcings[0] = {.forcing_id = 2,
                      .kind = climate::ForcingKind::LocalWeatherSource,
                      .source_entity_id = 3, .driver_head = 1, .law_head = 1,
                      .response_field_id = 4, .unit_id = 5,
                      .minimum_value = -10, .maximum_value = 10,
                      .seasonal_driver = true};
  spec.zones[0] = {.zone_id = 20, .topology_region_id = 30, .topology_head = 1,
                   .active_axis_mask = UINT16_C(0x000f),
                   .environmental_media_mask = static_cast<std::uint32_t>(
                       climate::EnvironmentalMedium::Atmosphere),
                   .hazard_budget_units = 10};
  auto& type = spec.event_types[0];
  type = {.event_type_id = 3, .family = climate::WeatherFamily::Precipitation,
          .severity = climate::HazardSeverity::Harmful, .cause_forcing_id = 2,
          .minimum_warning_lead_ticks = 2, .shelter_rule_id = 4,
          .counterplay_rule_id = 5, .recovery_route_rule_id = 6,
          .effect_count = 1, .cue_count = 3, .zone_id = 20,
          .required_route_rule_id = 7,
          .required_route_target_kind = climate::TopologyTargetKind::Edge,
          .required_route_target_id = 10,
          .shelter_target_kind = climate::TopologyTargetKind::Node,
          .shelter_target_id = 1,
          .recovery_route_target_kind = climate::TopologyTargetKind::Edge,
          .recovery_route_target_id = 11};
  type.effects[0] = {.kind = climate::WeatherEffectKind::TopologyRouteCost,
                     .unit_id = unit(climate::EffectUnit::RouteCostUnits),
                     .minimum_value = 1, .maximum_value = 1,
                     .disclosed_to_player = true,
                     .target_scope = climate::EffectTargetScope::TopologyEdge,
                     .combination_law = climate::EffectCombinationLaw::AddChecked,
                     .target_id = 10, .aggregate_minimum_value = 0,
                     .aggregate_maximum_value = 10};
  type.cues[0] = {.kind = climate::AccessibilityCueKind::Pattern, .cue_id = 1};
  type.cues[1] = {.kind = climate::AccessibilityCueKind::Text, .cue_id = 2};
  type.cues[2] = {.kind = climate::AccessibilityCueKind::Audio, .cue_id = 3};
  spec.topology_bindings[0] = {.target_kind = climate::TopologyTargetKind::Node,
                               .target_id = 1, .target_head = 1, .zone_id = 20,
                               .safety_rule_id = 4,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::Shelter),
                               .preserved_during_weather = true};
  spec.topology_bindings[1] = {.target_kind = climate::TopologyTargetKind::Edge,
                               .target_id = 10, .target_head = 1, .zone_id = 20,
                               .safety_rule_id = 7,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::RequiredRoute),
                               .preserved_during_weather = true};
  spec.topology_bindings[2] = {.target_kind = climate::TopologyTargetKind::Edge,
                               .target_id = 11, .target_head = 1, .zone_id = 20,
                               .safety_rule_id = 6,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::RecoveryRoute),
                               .preserved_during_weather = true};
  const auto built = climate::make_climate_manifest(spec);
  expect(built.status == climate::ManifestStatus::Valid && built.manifest.has_value(),
         "climate fixture is valid");
  if (!built.manifest.has_value()) std::abort();
  return *built.manifest;
}

climate::WeatherEvent climate_event(const climate::ClimateManifest& manifest) {
  return {.event_id = 1, .manifest_id = manifest.manifest_id,
          .manifest_generation = manifest.generation,
          .manifest_digest = manifest.canonical_digest,
          .universe_id = manifest.universe_id, .world_id = manifest.world_id,
          .world_head = manifest.world_head, .law_head = manifest.universe_law_head,
          .topology_head = manifest.topology_head, .event_type_id = 3,
          .cause_forcing_id = 2, .season_id = 1, .zone_id = 20,
          .start_universe_tick = 3, .end_universe_tick = 5,
          .update_cadence_ticks = 1,
          .forecast = {.model_id = manifest.forecast_model_id,
                       .issued_universe_tick = 1, .earliest_start_tick = 3,
                       .latest_start_tick = 3, .confidence_basis_points = 9000},
          .effect_count = 1,
          .effects = {{{.kind = climate::WeatherEffectKind::TopologyRouteCost,
                        .unit_id = unit(climate::EffectUnit::RouteCostUnits),
                        .value = 1}}},
          .manifest_schema_version = manifest.schema_version};
}

SimulationConfig config(const climate::ClimateManifest& manifest,
                        std::span<const climate::WeatherEvent> events) {
  return {.session_id = 91, .master_seed = 0x123456789abcdef0ULL,
          .ruleset_generation = 1, .content_compatibility_generation = 1,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion,
          .climate_setup = {.manifest = &manifest,
                            .proposal = {.manifest_digest = manifest.canonical_digest,
                                         .input_digest = 6, .output_digest = 7,
                                         .universe_tick = 1, .deterministic_seed = 8,
                                         .scalar_cpu_fallback_complete = true,
                                         .emitted_events = events}}};
}

std::shared_ptr<const ResumableClimateSetup> setup_image(
    const climate::ClimateManifest& manifest,
    std::span<const climate::WeatherEvent> events) {
  auto image = std::make_shared<ResumableClimateSetup>();
  image->manifest = {.schema_version = manifest.schema_version,
                     .manifest_id = manifest.manifest_id,
                     .generation = manifest.generation,
                     .universe_id = manifest.universe_id, .world_id = manifest.world_id,
                     .world_head = manifest.world_head,
                     .universe_law_head = manifest.universe_law_head,
                     .celestial_solution_head = manifest.celestial_solution_head,
                     .topology_head = manifest.topology_head,
                     .material_head = manifest.material_head, .field_head = manifest.field_head,
                     .weather_grammar_id = manifest.weather_grammar_id,
                     .forecast_model_id = manifest.forecast_model_id,
                     .cpu_fallback_id = manifest.cpu_fallback_id, .calendar = manifest.calendar,
                     .forcing_count = manifest.forcing_count, .forcings = manifest.forcings,
                     .zone_count = manifest.zone_count, .zones = manifest.zones,
                     .event_type_count = manifest.event_type_count, .event_types = manifest.event_types,
                     .topology_binding_count = manifest.topology_binding_count,
                     .topology_bindings = manifest.topology_bindings,
                     .resident_budget = manifest.resident_budget};
  image->manifest_digest = manifest.canonical_digest;
  image->input_digest = 6; image->output_digest = 7; image->universe_tick = 1;
  image->deterministic_seed = 8; image->scalar_cpu_fallback_complete = true;
  image->emitted_event_count = events.size();
  for (std::size_t index = 0; index < events.size(); ++index)
    image->emitted_events[index] = events[index];
  return image;
}

void test_resumable_encounter_climate_continuation() {
  const auto manifest = climate_manifest();
  const std::array events = {climate_event(manifest)};
  Simulation source(config(manifest, events));
  expect(source.advance_one_tick({}).committed && source.advance_one_tick({}).committed &&
             source.advance_one_tick({}).committed,
         "source reaches active climate tick with canonical encounter");
  ResumableSave save{};
  save.climate_setup = setup_image(manifest, events);
  expect(source.export_base_state(save.base_state) && save.base_state.d4.climate.enabled &&
             save.base_state.d4.encounter.encounter_id != 0,
         "save contains climate and encounter canonical state");
  std::vector<std::byte> encoded;
  expect(latticewake::persistence::encode_resumable_save(save, encoded) == ArtifactError::None,
         "encode climate encounter save");

  arena_persistence_session_v5 session = 0;
  expect(arena_persistence_create_from_resumable_v5(
             reinterpret_cast<const std::uint8_t*>(encoded.data()),
             static_cast<std::uint32_t>(encoded.size()), &session) ==
                 ARENA_PERSISTENCE_RESULT_OK_V5,
         "v5 cold-validates copied resumable artifact");
  const std::vector<std::byte> original = encoded;
  encoded[0] ^= std::byte{0xff};
  std::uint32_t required = 0;
  expect(arena_persistence_copy_resumable_bytes_v5(session, nullptr, 0, &required) ==
                 ARENA_PERSISTENCE_RESULT_BUFFER_TOO_SMALL_V5 &&
             required == original.size(),
         "v5 exact save byte negotiation leaves output untouched");
  std::vector<std::uint8_t> copied(required, 0xa5U);
  expect(arena_persistence_copy_resumable_bytes_v5(session, copied.data(),
                                                    required, &required) ==
                 ARENA_PERSISTENCE_RESULT_OK_V5 &&
             std::memcmp(copied.data(), original.data(), copied.size()) == 0,
         "v5 copied input is independent of later caller mutation");
  arena_persistence_restore_receipt_v5 receipt{};
  expect(arena_persistence_copy_restore_receipt_v5(session, &receipt, sizeof(receipt),
                                                    &required) ==
                 ARENA_PERSISTENCE_RESULT_OK_V5 && receipt.restored == 1 &&
             receipt.tick == source.tick() && receipt.canonical_hash == source.canonical_hash(),
         "v5 restore receipt pins cold-validated canonical head");

  ResumableSave decoded{};
  expect(latticewake::persistence::decode_resumable_save(
             std::span(reinterpret_cast<const std::byte*>(copied.data()), copied.size()), decoded) ==
                 ArtifactError::None,
         "v5 output decodes independently");
  Simulation cold(config(manifest, events));
  expect(latticewake::persistence::import_resumable_save(decoded, cold) == ArtifactError::None,
         "v5-produced climate encounter artifact imports cold");
  const auto next_source = source.advance_one_tick({});
  const auto next_cold = cold.advance_one_tick({});
  expect(next_source.committed && next_cold.committed &&
             next_source.canonical_hash == next_cold.canonical_hash,
         "climate encounter cold continuation remains exact");

  std::atomic<int> thread_failures{0};
  std::array<std::thread, 4> readers;
  for (auto& reader : readers) {
    reader = std::thread([&] {
      std::vector<std::uint8_t> local(original.size());
      std::uint32_t local_required = 0;
      if (arena_persistence_copy_resumable_bytes_v5(
              session, local.data(), static_cast<std::uint32_t>(local.size()),
              &local_required) != ARENA_PERSISTENCE_RESULT_OK_V5 ||
          local_required != original.size() ||
          std::memcmp(local.data(), original.data(), local.size()) != 0) {
        ++thread_failures;
      }
    });
  }
  for (auto& reader : readers) reader.join();
  expect(thread_failures == 0, "v5 callers serialize safely across threads");

  union AlignedOverlap final {
    std::array<std::uint8_t, 16> bytes;
    arena_persistence_session_v5 handle;
  } overlap{};
  expect(arena_persistence_create_from_resumable_v5(
             overlap.bytes.data(), static_cast<std::uint32_t>(overlap.bytes.size()),
             &overlap.handle) ==
                 ARENA_PERSISTENCE_RESULT_OUTPUT_OVERLAP_V5,
         "v5 create rejects input/output overlap before decode");
  std::uint32_t overlap_required = 0;
  expect(arena_persistence_copy_resumable_bytes_v5(
             session, reinterpret_cast<std::uint8_t*>(&overlap_required),
             sizeof(overlap_required), &overlap_required) ==
                 ARENA_PERSISTENCE_RESULT_OUTPUT_OVERLAP_V5,
         "v5 export rejects required-count and byte-buffer overlap");
  expect(arena_persistence_destroy_v5(session) == ARENA_PERSISTENCE_RESULT_OK_V5 &&
             arena_persistence_copy_resumable_bytes_v5(session, nullptr, 0, &required) ==
                 ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5,
         "v5 destroyed generation is stale and fails closed");
}

void test_replay_bytes() {
  Replay replay{};
  replay.configuration = {.session_id = 91, .master_seed = 0x123456789abcdef0ULL,
                          .ruleset_generation = 1, .content_compatibility_generation = 1,
                          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion};
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_replay(replay, bytes) == ArtifactError::None,
         "encode empty verified replay");
  arena_persistence_session_v5 session = 0;
  expect(arena_persistence_create_from_replay_v5(
             reinterpret_cast<const std::uint8_t*>(bytes.data()),
             static_cast<std::uint32_t>(bytes.size()), &session) ==
                 ARENA_PERSISTENCE_RESULT_OK_V5,
         "v5 cold-validates replay");
  std::uint32_t required = 0;
  expect(arena_persistence_copy_resumable_bytes_v5(session, nullptr, 0, &required) ==
                 ARENA_PERSISTENCE_RESULT_WRONG_ARTIFACT_KIND_V5 &&
             arena_persistence_copy_replay_bytes_v5(session, nullptr, 0, &required) ==
                 ARENA_PERSISTENCE_RESULT_BUFFER_TOO_SMALL_V5 && required == bytes.size(),
         "v5 distinguishes replay from resumable bytes");
  expect(arena_persistence_destroy_v5(session) == ARENA_PERSISTENCE_RESULT_OK_V5,
         "v5 destroys replay session");
}

}  // namespace

int main() {
  test_resumable_encounter_climate_continuation();
  test_replay_bytes();
  return failures == 0 ? 0 : 1;
}
