#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "physics/climate/climate_evolution.hpp"

namespace {

using namespace latticewake::physics::climate;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

contract::ClimateManifestSpec manifest_spec() {
  contract::ClimateManifestSpec spec{
      .manifest_id = 41,
      .generation = 3,
      .universe_id = 101,
      .world_id = 202,
      .world_head = 303,
      .universe_law_head = 404,
      .celestial_solution_head = 505,
      .topology_head = 606,
      .material_head = 707,
      .field_head = 808,
      .weather_grammar_id = 909,
      .forecast_model_id = 1001,
      .cpu_fallback_id = 1102,
      .calendar =
          {
              .calendar_id = 71,
              .mode = contract::SeasonalMode::Cyclic,
              .epoch_universe_tick = 100,
              .cycle_duration = {20, 1},
              .season_count = 2,
          },
      .forcing_count = 2,
      .zone_count = 1,
      .event_type_count = 2,
      .resident_budget =
          {
              .maximum_active_regions = 4,
              .maximum_active_fronts = 4,
              .maximum_active_boundaries = 4,
              .maximum_active_sources = 4,
              .maximum_observers = 4,
              .maximum_active_events = 4,
              .maximum_event_duration_ticks = 32,
          },
  };
  spec.calendar.seasons[0] = {.season_id = 11, .start_phase_numerator = 0};
  spec.calendar.seasons[1] = {.season_id = 12, .start_phase_numerator = 10};
  spec.forcings[0] = {
      .forcing_id = 100,
      .kind = contract::ForcingKind::CelestialIllumination,
      .source_entity_id = 501,
      .driver_head = 502,
      .law_head = spec.universe_law_head,
      .response_field_id = 503,
      .unit_id = 504,
      .minimum_value = 1,
      .maximum_value = 1,
      .seasonal_driver = true,
  };
  spec.forcings[1] = {
      .forcing_id = 200,
      .kind = contract::ForcingKind::EngineeredHabitat,
      .source_entity_id = 601,
      .driver_head = 602,
      .law_head = spec.universe_law_head,
      .response_field_id = 603,
      .unit_id = 604,
      .minimum_value = -20,
      .maximum_value = 20,
      .seasonal_driver = false,
      .controller_entity_id = 701,
      .energy_source_id = 702,
      .failure_mode_id = 703,
      .faction_owner_id = 704,
  };
  spec.zones[0] = {
      .zone_id = 300,
      .topology_region_id = 301,
      .topology_head = spec.topology_head,
      .active_axis_mask = UINT16_C(0x000f),
      .environmental_media_mask = static_cast<std::uint32_t>(
          contract::EnvironmentalMedium::EngineeredHabitat),
      .hazard_budget_units = 100,
  };
  auto fill_type = [](contract::WeatherEventTypeDefinition &type,
                      std::uint64_t id, std::uint64_t forcing,
                      contract::HazardSeverity severity,
                      std::uint64_t warning) {
    type.event_type_id = id;
    type.family = forcing == 200
                      ? contract::WeatherFamily::EngineeredFountainWeather
                      : contract::WeatherFamily::Wind;
    type.severity = severity;
    type.cause_forcing_id = forcing;
    type.minimum_warning_lead_ticks = warning;
    type.shelter_rule_id = id + 1;
    type.counterplay_rule_id = id + 2;
    type.recovery_route_rule_id = id + 3;
    type.effect_count = 2;
    type.effects[0] = {
        .kind = contract::WeatherEffectKind::TraversalFriction,
        .unit_id = 801,
        .minimum_value = 0,
        .maximum_value = 20,
        .disclosed_to_player = true,
    };
    type.effects[1] = {
        .kind = contract::WeatherEffectKind::VisibilityRange,
        .unit_id = 802,
        .minimum_value = 20,
        .maximum_value = 100,
        .disclosed_to_player = true,
    };
    type.cue_count = 3;
    type.cues[0] = {.kind = contract::AccessibilityCueKind::Text,
                    .cue_id = 901};
    type.cues[1] = {.kind = contract::AccessibilityCueKind::Direction,
                    .cue_id = 902};
    type.cues[2] = {.kind = contract::AccessibilityCueKind::Haptic,
                    .cue_id = 903};
  };
  fill_type(spec.event_types[0], 1000, 100, contract::HazardSeverity::Harmful,
            2);
  fill_type(spec.event_types[1], 2000, 200, contract::HazardSeverity::Lethal,
            3);
  return spec;
}

contract::ClimateManifest manifest() {
  auto build = contract::make_climate_manifest(manifest_spec());
  if (build.status != contract::ManifestStatus::Valid) {
    std::cerr << "fixture manifest status="
              << static_cast<unsigned>(build.status) << '\n';
  }
  expect(build.status == contract::ManifestStatus::Valid &&
             build.manifest.has_value(),
         "fixture manifest admits through CLM-001");
  return *build.manifest;
}

contract::ClimateManifestSpec operational_v2_manifest_spec() {
  auto spec = manifest_spec();
  spec.schema_version = contract::kClimateManifestSchemaVersionV2;
  spec.resident_budget.maximum_topology_zone_bindings = 6;

  for (std::size_t index = 0; index < spec.event_type_count; ++index) {
    auto &type = spec.event_types[index];
    type.zone_id = spec.zones[0].zone_id;
    type.required_route_rule_id = type.event_type_id + 4;
    type.required_route_target_kind = contract::TopologyTargetKind::Edge;
    type.required_route_target_id = 8000 + index;
    type.shelter_target_kind = contract::TopologyTargetKind::Node;
    type.shelter_target_id = 7000 + index;
    type.recovery_route_target_kind = contract::TopologyTargetKind::Edge;
    type.recovery_route_target_id = 8100 + index;

    type.effects[0].unit_id =
        static_cast<std::uint64_t>(contract::EffectUnit::PermilleDelta);
    type.effects[0].target_scope = contract::EffectTargetScope::Zone;
    type.effects[0].combination_law =
        contract::EffectCombinationLaw::AddChecked;
    type.effects[0].target_id = type.zone_id;
    type.effects[0].aggregate_minimum_value = 0;
    type.effects[0].aggregate_maximum_value = 80;

    type.effects[1].unit_id =
        static_cast<std::uint64_t>(contract::EffectUnit::DistanceMilliunits);
    type.effects[1].target_scope = contract::EffectTargetScope::Zone;
    type.effects[1].combination_law = contract::EffectCombinationLaw::Minimum;
    type.effects[1].target_id = type.zone_id;
    type.effects[1].aggregate_minimum_value = 0;
    type.effects[1].aggregate_maximum_value = 100;
  }

  spec.topology_binding_count = 6;
  for (std::size_t index = 0; index < spec.event_type_count; ++index) {
    const auto &type = spec.event_types[index];
    spec.topology_bindings[index] = {
        .target_kind = contract::TopologyTargetKind::Node,
        .target_id = type.shelter_target_id,
        .target_head = spec.topology_head,
        .zone_id = type.zone_id,
        .safety_rule_id = type.shelter_rule_id,
        .safety_roles =
            static_cast<std::uint8_t>(contract::TopologySafetyRole::Shelter),
        .preserved_during_weather = true,
    };
    spec.topology_bindings[2 + index] = {
        .target_kind = contract::TopologyTargetKind::Edge,
        .target_id = type.required_route_target_id,
        .target_head = spec.topology_head,
        .zone_id = type.zone_id,
        .safety_rule_id = type.required_route_rule_id,
        .safety_roles = static_cast<std::uint8_t>(
            contract::TopologySafetyRole::RequiredRoute),
        .preserved_during_weather = true,
    };
    spec.topology_bindings[4 + index] = {
        .target_kind = contract::TopologyTargetKind::Edge,
        .target_id = type.recovery_route_target_id,
        .target_head = spec.topology_head,
        .zone_id = type.zone_id,
        .safety_rule_id = type.recovery_route_rule_id,
        .safety_roles = static_cast<std::uint8_t>(
            contract::TopologySafetyRole::RecoveryRoute),
        .preserved_during_weather = true,
    };
  }
  return spec;
}

contract::ClimateManifest operational_v2_manifest() {
  auto build = contract::make_climate_manifest(operational_v2_manifest_spec());
  if (build.status != contract::ManifestStatus::Valid) {
    std::cerr << "v2 fixture manifest status="
              << static_cast<unsigned>(build.status) << '\n';
  }
  expect(build.status == contract::ManifestStatus::Valid &&
             build.manifest.has_value(),
         "operational v2 fixture admits through CLM-001B");
  return *build.manifest;
}

contract::ClimateApplicationContext
context_for(const contract::ClimateManifest &value) {
  return {
      .universe_id = value.universe_id,
      .world_id = value.world_id,
      .world_head = value.world_head,
      .universe_law_head = value.universe_law_head,
      .celestial_solution_head = value.celestial_solution_head,
      .topology_head = value.topology_head,
      .material_head = value.material_head,
      .field_head = value.field_head,
  };
}

struct Fixture final {
  std::array<ActiveRegion, 4> regions{{
      {.region_id = 10,
       .zone_id = 300,
       .topology_region_id = 301,
       .field_units = 4,
       .uncertainty_units = 2,
       .event_trigger_magnitude = 6},
      {.region_id = 20,
       .zone_id = 300,
       .topology_region_id = 301,
       .field_units = 1,
       .uncertainty_units = 1,
       .event_trigger_magnitude = 8},
      {.region_id = 30,
       .zone_id = 300,
       .topology_region_id = 301,
       .field_units = -1,
       .uncertainty_units = 0,
       .event_trigger_magnitude = 8},
      {.region_id = 40,
       .zone_id = 300,
       .topology_region_id = 301,
       .refinement_parent_id = 9,
       .refinement_level = 1,
       .field_units = 0,
       .uncertainty_units = 3,
       .event_trigger_magnitude = 8},
  }};
  std::array<FrontFlux, 2> fronts{{
      {.region_id = 10, .front_id = 8001, .signed_flux_units = -2},
      {.region_id = 20, .front_id = 8001, .signed_flux_units = 2},
  }};
  std::array<BoundaryFlux, 1> boundaries{{
      {.region_id = 20, .boundary_id = 8101, .signed_flux_units = 1},
  }};
  std::array<WeatherSource, 1> sources{{
      {.region_id = 10,
       .source_id = 8201,
       .forcing_id = 200,
       .source_units = 5,
       .engineered_failure_active = true,
       .controller_entity_id = 701,
       .energy_source_id = 702,
       .failure_mode_id = 703},
  }};

  [[nodiscard]] SparseClimatePage page() const {
    return {.regions = regions,
            .fronts = fronts,
            .boundaries = boundaries,
            .sources = sources};
  }
};

struct Buffers final {
  std::array<RegionCandidate, 4> region_scratch{};
  std::array<contract::WeatherEvent, 4> event_scratch{};
  std::array<RegionCandidate, 4> published_regions{};
  std::array<contract::WeatherEvent, 4> published_events{};

  [[nodiscard]] EvolutionBuffers view() {
    return {.region_scratch = region_scratch,
            .event_scratch = event_scratch,
            .published_regions = published_regions,
            .published_events = published_events};
  }
};

EvolutionRequest request_for(const contract::ClimateManifest &value,
                             std::uint32_t workers = 1) {
  return {
      .context = context_for(value),
      .universe_tick = 105,
      .canonical_seed = UINT64_C(0x123456789abcdef0),
      .deadline_universe_tick = 106,
      .expected_boundary_flux_units = 1,
      .worker_count = workers,
      .cancellation_poll_work_units = 1,
  };
}

void test_scalar_reference_and_event_admission() {
  const auto climate_manifest = manifest();
  Fixture fixture;
  Buffers buffers;
  const auto receipt = evolve_sparse_climate_scalar(
      climate_manifest, fixture.page(), request_for(climate_manifest),
      buffers.view());
  if (receipt.status != EvolutionStatus::Ready) {
    std::cerr << "scalar receipt status="
              << static_cast<unsigned>(receipt.status)
              << " event=" << static_cast<unsigned>(receipt.event_status)
              << '\n';
  }
  expect(receipt.status == EvolutionStatus::Ready,
         "scalar sparse evolution admits");
  expect(receipt.scalar_cpu_fallback_complete,
         "receipt identifies complete scalar CPU fallback");
  expect(receipt.initial_total_units == 4 && receipt.final_total_units == 14 &&
             receipt.seasonal_total_units == 4 &&
             receipt.boundary_total_units == 1 &&
             receipt.source_total_units == 5,
         "exact conservation receipt includes season, boundary, and source");
  expect(receipt.operations.regions_examined == 4 &&
             receipt.operations.fronts_examined == 2 &&
             receipt.operations.front_identity_entries_examined == 2 &&
             receipt.operations.boundaries_examined == 1 &&
             receipt.operations.sources_examined == 1,
         "operation count is linear in sparse resident collections");
  expect(receipt.published_region_count == 4 &&
             receipt.published_event_count == 1,
         "bounded candidates and one triggered event publish atomically");
  expect(buffers.published_regions[0].field_units == 8 &&
             buffers.published_regions[1].field_units == 5 &&
             buffers.published_regions[3].refinement_parent_id == 9 &&
             buffers.published_regions[3].refinement_level == 1,
         "front endpoints and engineered source evolve exact integer fields");

  const auto &event = buffers.published_events[0];
  expect(event.event_type_id == 2000 && event.cause_forcing_id == 200,
         "engineered failure selects only its pinned weather grammar forcing");
  expect(event.start_universe_tick >= event.forecast.issued_universe_tick + 3 &&
             event.forecast.earliest_start_tick <= event.start_universe_tick &&
             event.start_universe_tick <= event.forecast.latest_start_tick,
         "lethal engineered weather has its declared warning lead and window");
  expect(
      contract::validate_weather_event_batch(
          climate_manifest, context_for(climate_manifest),
          std::span<const contract::WeatherEvent>(
              buffers.published_events.data(), receipt.published_event_count))
              .status == contract::WeatherEventStatus::Valid,
      "every proposed event passes the CLM-001 authority validator");
  auto invalid_event = event;
  invalid_event.effects[0].value = 21;
  expect(contract::validate_weather_event(
             climate_manifest, context_for(climate_manifest), invalid_event) ==
             contract::WeatherEventStatus::InvalidEffects,
         "invalid proposed effects cannot bypass the CLM-001 admission gate");
  expect(receipt.output_digest != 0 && receipt.checkpoint_digest != 0,
         "success returns deterministic output and checkpoint digests");
  expect(receipt.input_digest == UINT64_C(953771678558522654) &&
             receipt.output_digest == UINT64_C(2207840916053490584),
         "source-local canonical input/output hashes match the v1 vector");
}

void test_worker_count_and_order_parity() {
  const auto climate_manifest = manifest();
  Fixture fixture;
  std::array<std::uint64_t, 3> hashes{};
  const std::array<std::uint32_t, 3> workers{{1, 2, 4}};
  for (std::size_t index = 0; index < workers.size(); ++index) {
    Buffers buffers;
    const auto receipt = evolve_sparse_climate_scalar(
        climate_manifest, fixture.page(),
        request_for(climate_manifest, workers[index]), buffers.view());
    if (receipt.status != EvolutionStatus::Ready) {
      std::cerr << "parity receipt status="
                << static_cast<unsigned>(receipt.status)
                << " event=" << static_cast<unsigned>(receipt.event_status)
                << '\n';
    }
    expect(receipt.status == EvolutionStatus::Ready,
           "each supported logical worker count admits");
    hashes[index] = receipt.output_digest;
    std::uint64_t partition_total = 0;
    for (const auto count : receipt.operations.partition_region_counts) {
      partition_total += count;
    }
    expect(partition_total == fixture.regions.size(),
           "partition receipt covers every region exactly once");
  }
  expect(hashes[0] == hashes[1] && hashes[1] == hashes[2],
         "1/2/4 logical partitions have exact output parity");

  std::swap(fixture.regions[0], fixture.regions[1]);
  Buffers buffers;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(),
                                      request_for(climate_manifest),
                                      buffers.view())
                 .status == EvolutionStatus::RegionsNotStrictlyOrdered,
         "input order drift rejects instead of changing reduction order");
}

void test_v2_event_propagation_and_worker_parity() {
  const auto climate_manifest = operational_v2_manifest();
  Fixture fixture;
  std::array<std::uint64_t, 3> hashes{};
  const std::array<std::uint32_t, 3> workers{{1, 2, 4}};
  for (std::size_t index = 0; index < workers.size(); ++index) {
    Buffers buffers;
    const auto receipt = evolve_sparse_climate_scalar(
        climate_manifest, fixture.page(),
        request_for(climate_manifest, workers[index]), buffers.view());
    expect(receipt.status == EvolutionStatus::Ready &&
               receipt.event_status == contract::WeatherEventStatus::Valid &&
               receipt.published_event_count == 1,
           "v2 sparse evolution publishes an admitted event");
    const auto &event = buffers.published_events[0];
    const auto &type = climate_manifest.event_types[1];
    expect(event.manifest_schema_version == climate_manifest.schema_version &&
               event.zone_id == type.zone_id &&
               event.effects[0].kind == type.effects[0].kind &&
               event.effects[0].unit_id == type.effects[0].unit_id &&
               event.effects[1].kind == type.effects[1].kind &&
               event.effects[1].unit_id == type.effects[1].unit_id,
           "solver event pins v2 schema, sparse zone, and typed effects");
    const auto *required = contract::find_topology_zone_binding(
        climate_manifest, type.required_route_target_kind,
        type.required_route_target_id);
    const auto *shelter = contract::find_topology_zone_binding(
        climate_manifest, type.shelter_target_kind, type.shelter_target_id);
    const auto *recovery = contract::find_topology_zone_binding(
        climate_manifest, type.recovery_route_target_kind,
        type.recovery_route_target_id);
    expect(required != nullptr && required->zone_id == event.zone_id &&
               required->target_head == event.topology_head &&
               required->preserved_during_weather && shelter != nullptr &&
               shelter->zone_id == event.zone_id &&
               shelter->preserved_during_weather && recovery != nullptr &&
               recovery->zone_id == event.zone_id &&
               recovery->preserved_during_weather &&
               type.effects[0].target_scope ==
                   contract::EffectTargetScope::Zone &&
               type.effects[0].combination_law ==
                   contract::EffectCombinationLaw::AddChecked &&
               type.effects[1].combination_law ==
                   contract::EffectCombinationLaw::Minimum,
           "event identity preserves manifest-pinned safety and effect laws");
    hashes[index] = receipt.output_digest;
  }
  expect(hashes[0] != 0 && hashes[0] == hashes[1] && hashes[1] == hashes[2],
         "v2 output has exact 1/2/4 logical-worker parity");

  Buffers buffers;
  const auto receipt = evolve_sparse_climate_scalar(
      climate_manifest, fixture.page(), request_for(climate_manifest),
      buffers.view());
  expect(receipt.status == EvolutionStatus::Ready &&
             receipt.published_event_count == 1,
         "v2 reference output is available for schema negative control");
  auto wrong_version = buffers.published_events[0];
  wrong_version.manifest_schema_version =
      contract::kClimateManifestSchemaVersionV1;
  expect(contract::validate_weather_event(
             climate_manifest, context_for(climate_manifest), wrong_version) ==
             contract::WeatherEventStatus::ForeignManifest,
         "wrong-version solver output fails closed at event admission");
  auto stale_event_head = buffers.published_events[0];
  stale_event_head.topology_head += 1;
  expect(contract::validate_weather_event(
             climate_manifest, context_for(climate_manifest),
             stale_event_head) == contract::WeatherEventStatus::StaleTopology,
         "stale solver event topology head fails closed at admission");

  SpirvClimateModuleMetadata metadata{};
  metadata.manifest_schema_version = contract::kClimateManifestSchemaVersionV1;
  expect(validate_spirv_climate_candidate(climate_manifest, metadata, 77, 4) ==
             SpirvCandidateStatus::UnsupportedContract,
         "v1 accelerator metadata cannot claim v2 manifest compatibility");
  metadata.manifest_schema_version = climate_manifest.schema_version;
  metadata.module_present = true;
  metadata.module_digest = 1;
  metadata.interface_digest = 2;
  metadata.scalar_reference_digest = 77;
  metadata.parity_evidence_digest = 3;
  metadata.measurement_digest = 4;
  metadata.compile_warmup_ns = 5;
  metadata.upload_sync_readback_p95_ns = 6;
  metadata.total_path_p95_ns = 7;
  metadata.peak_device_bytes = 8;
  metadata.local_size_x = 64;
  metadata.maximum_regions = 4;
  metadata.portable_integer_kernel = true;
  metadata.bounds_checked = true;
  metadata.device_loss_fallback_tested = true;
  expect(validate_spirv_climate_candidate(climate_manifest, metadata, 77, 4) ==
             SpirvCandidateStatus::MetadataAdmissible,
         "complete explicitly-v2 metadata can enter later certification");
}

void test_v2_stale_binding_and_atomic_head_failures() {
  auto stale_binding = operational_v2_manifest_spec();
  stale_binding.topology_bindings[0].target_head += 1;
  expect(contract::make_climate_manifest(stale_binding).status ==
             contract::ManifestStatus::BindingHeadMismatch,
         "v2 stale topology binding rejects before solver admission");

  const auto climate_manifest = operational_v2_manifest();
  Fixture fixture;
  Buffers buffers;
  for (auto &candidate : buffers.published_regions)
    candidate.region_id = UINT64_C(0xfeed);
  for (auto &event : buffers.published_events)
    event.event_id = UINT64_C(0xbeef);
  auto request = request_for(climate_manifest);
  request.context.topology_head += 1;
  const auto stale_head = evolve_sparse_climate_scalar(
      climate_manifest, fixture.page(), request, buffers.view());
  expect(stale_head.status == EvolutionStatus::InvalidClimateContext &&
             stale_head.published_region_count == 0 &&
             stale_head.published_event_count == 0 &&
             buffers.published_regions[0].region_id == UINT64_C(0xfeed) &&
             buffers.published_events[0].event_id == UINT64_C(0xbeef),
         "v2 stale topology head fails atomically without publication");

  auto missing_zone_grammar = operational_v2_manifest_spec();
  missing_zone_grammar.zone_count = 2;
  missing_zone_grammar.zones[1] = missing_zone_grammar.zones[0];
  missing_zone_grammar.zones[1].zone_id = 301;
  missing_zone_grammar.zones[1].topology_region_id = 302;
  for (std::size_t index = 0; index < missing_zone_grammar.event_type_count;
       ++index) {
    missing_zone_grammar.event_types[index].zone_id = 301;
    for (std::size_t effect_index = 0;
         effect_index < missing_zone_grammar.event_types[index].effect_count;
         ++effect_index) {
      missing_zone_grammar.event_types[index].effects[effect_index].target_id =
          301;
    }
  }
  for (std::size_t index = 0;
       index < missing_zone_grammar.topology_binding_count; ++index) {
    missing_zone_grammar.topology_bindings[index].zone_id = 301;
  }
  const auto missing_build =
      contract::make_climate_manifest(missing_zone_grammar);
  expect(missing_build.status == contract::ManifestStatus::Valid &&
             missing_build.manifest.has_value(),
         "v2 fixture with grammar bound only to another zone admits");
  if (missing_build.manifest.has_value()) {
    const auto missing = evolve_sparse_climate_scalar(
        *missing_build.manifest, fixture.page(),
        request_for(*missing_build.manifest), buffers.view());
    expect(
        missing.status == EvolutionStatus::MissingWeatherGrammar &&
            missing.published_region_count == 0 &&
            missing.published_event_count == 0 &&
            buffers.published_regions[0].region_id == UINT64_C(0xfeed) &&
            buffers.published_events[0].event_id == UINT64_C(0xbeef),
        "v2 solver never borrows another zone's grammar and fails atomically");
  }
}

void test_atomic_cancellation_and_context_rejection() {
  const auto climate_manifest = manifest();
  Fixture fixture;
  Buffers buffers;
  for (auto &candidate : buffers.published_regions) {
    candidate.region_id = UINT64_C(0xfeed);
  }
  for (auto &event : buffers.published_events) {
    event.event_id = UINT64_C(0xbeef);
  }
  auto request = request_for(climate_manifest, 4);
  request.cancel_after_work_units = 3;
  const auto cancelled = evolve_sparse_climate_scalar(
      climate_manifest, fixture.page(), request, buffers.view());
  expect(cancelled.status == EvolutionStatus::Cancelled &&
             cancelled.published_region_count == 0 &&
             cancelled.published_event_count == 0 &&
             cancelled.output_digest == 0,
         "bounded checkpoint cancellation publishes no partial batch");
  expect(buffers.published_regions[0].region_id == UINT64_C(0xfeed) &&
             buffers.published_events[0].event_id == UINT64_C(0xbeef),
         "cancelled output buffers remain untouched");

  auto aliased = buffers.view();
  aliased.published_regions = aliased.region_scratch;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(),
                                      request_for(climate_manifest), aliased)
                 .status == EvolutionStatus::AliasedBuffers,
         "scratch and publication ownership may not alias");

  request = request_for(climate_manifest);
  request.context.world_head += 1;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::InvalidClimateContext,
         "stale manifest/world heads reject before evolution");
  request = request_for(climate_manifest);
  request.universe_tick = 107;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::DeadlineExpired,
         "canonical Universe-tick deadline rejects without a wall clock");
}

void test_budget_conservation_and_failure_negative_controls() {
  const auto climate_manifest = manifest();
  Fixture fixture;
  Buffers buffers;
  auto request = request_for(climate_manifest);
  request.expected_boundary_flux_units = 2;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::BoundaryResidualMismatch,
         "declared boundary residual mismatch rejects");

  request = request_for(climate_manifest);
  fixture.fronts[1].signed_flux_units = 3;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::FrontConservationFailure,
         "nonconserving internal front rejects");
  fixture.fronts[1].signed_flux_units = 2;

  fixture.fronts[1].front_id = 8002;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::FrontConservationFailure,
         "global zero sum cannot hide mismatched unpaired front identities");
  fixture.fronts[1].front_id = 8001;

  fixture.sources[0].failure_mode_id += 1;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::InvalidEngineeredFailure,
         "unadmitted engineered habitat failure metadata rejects");
  fixture.sources[0].failure_mode_id -= 1;

  fixture.regions[3].refinement_parent_id = 10;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::InvalidRefinement,
         "coarse parent and detailed child cannot become duplicate active "
         "authority");
  fixture.regions[3].refinement_parent_id = 9;

  fixture.regions[0].field_units = 99;
  expect(evolve_sparse_climate_scalar(climate_manifest, fixture.page(), request,
                                      buffers.view())
                 .status == EvolutionStatus::HazardBudgetExceeded,
         "candidate exceeding its zone hazard budget rejects");

  Fixture overbudget;
  std::array<ActiveRegion, 5> too_many{};
  for (std::size_t index = 0; index < too_many.size(); ++index) {
    too_many[index] = overbudget.regions[index < 4 ? index : 3];
    too_many[index].region_id = 10 + index * 10;
    too_many[index].refinement_level = 0;
    too_many[index].refinement_parent_id = 0;
  }
  auto page = overbudget.page();
  page.regions = too_many;
  expect(evolve_sparse_climate_scalar(climate_manifest, page, request,
                                      buffers.view())
                 .status == EvolutionStatus::CapacityExceeded,
         "resident overbudget rejects before sparse work");

  auto incomplete_spec = manifest_spec();
  incomplete_spec.event_type_count = 1;
  incomplete_spec.event_types[1] = {};
  auto incomplete_build = contract::make_climate_manifest(incomplete_spec);
  expect(incomplete_build.status == contract::ManifestStatus::Valid &&
             incomplete_build.manifest.has_value(),
         "fixture without engineered weather grammar remains a valid CLM-001 "
         "manifest");
  Fixture hidden_fixture;
  Buffers hidden_buffers;
  expect(
      evolve_sparse_climate_scalar(
          *incomplete_build.manifest, hidden_fixture.page(),
          request_for(*incomplete_build.manifest), hidden_buffers.view())
              .status == EvolutionStatus::MissingWeatherGrammar,
      "triggered hazard without a forecast grammar rejects instead of hiding");
}

void test_scheduler_plan_and_accelerator_evidence_gates() {
  const auto climate_manifest = manifest();
  Fixture fixture;
  ClimateJobRequest job{
      .job_id = 5001,
      .submission_sequence = 1,
      .deadline_universe_tick = 106,
      .input_digest = UINT64_C(0x1234),
      .worker_count = 4,
      .cancellation_poll_work_units = 2,
      .candidate_count = 1,
      .scalar_fallback = {latticewake::hpc::ExecutorId::ScalarCpu, 1},
  };
  job.candidates[0] = job.scalar_fallback;
  const auto plan =
      make_climate_job_plan(climate_manifest, fixture.page(), job);
  expect(
      plan.status == ClimateJobStatus::Ready &&
          plan.descriptor.workload ==
              latticewake::hpc::WorkloadKind::PhysicsCandidate &&
          plan.descriptor.output_admission ==
              latticewake::hpc::OutputAdmission::ValidatedCanonicalCandidate &&
          plan.maximum_operation_count == 60,
      "bounded climate workload maps onto the common scheduler contract");
  expect(plan.descriptor.resources.get(
             latticewake::hpc::ResourceKind::NativeThreads) == 4 &&
             plan.descriptor.resources.get(
                 latticewake::hpc::ResourceKind::ScratchBytes) > 0,
         "job plan declares worker and memory ownership before admission");

  latticewake::hpc::LatticeScheduler scheduler(plan.descriptor.resources);
  const latticewake::hpc::ExecutorDescriptor scalar_executor{
      .ref = {latticewake::hpc::ExecutorId::ScalarCpu, 1},
      .backend = latticewake::hpc::Backend::ScalarCpu,
      .implementation_digest = 11,
      .module_or_binary_digest = 12,
      .maximum_workers = 1,
      .capability_present = true,
      .certified = true,
  };
  expect(scheduler.register_executor(scalar_executor) ==
                 latticewake::hpc::Error::None &&
             scheduler.describe(plan.descriptor) ==
                 latticewake::hpc::Error::None &&
             scheduler.admit(job.job_id, 105) ==
                 latticewake::hpc::Error::None &&
             scheduler.prepare(job.job_id) == latticewake::hpc::Error::None &&
             scheduler.commit(job.job_id) == latticewake::hpc::Error::None,
         "common scheduler admits the bounded scalar climate job");
  const auto start = scheduler.start_next(105);
  expect(start.error == latticewake::hpc::Error::None &&
             start.token.executor == job.scalar_fallback &&
             start.token.worker_count == 1,
         "common scheduler retains scalar correctness as selected fallback");
  const latticewake::hpc::TerminalReport terminal{
      .status = latticewake::hpc::TerminalStatus::Succeeded,
      .output_digest = UINT64_C(0x9988),
      .actual_peak = plan.descriptor.resources,
      .output_validated = true,
      .parity_verified = true,
  };
  expect(scheduler.settle(job.job_id, &start.token, terminal) ==
             latticewake::hpc::Error::None,
         "validated climate proposal settles through scheduler receipt");

  job.scalar_fallback = {latticewake::hpc::ExecutorId::SpirvCompute, 1};
  expect(make_climate_job_plan(climate_manifest, fixture.page(), job).status ==
             ClimateJobStatus::MissingCpuFallback,
         "GPU-only job request rejects");

  SpirvClimateModuleMetadata metadata{};
  expect(validate_spirv_climate_candidate(climate_manifest, metadata, 77, 4) ==
             SpirvCandidateStatus::MissingModule,
         "capability without an actual module rejects");
  metadata.module_present = true;
  metadata.module_digest = 1;
  metadata.interface_digest = 2;
  metadata.local_size_x = 64;
  metadata.maximum_regions = 4;
  expect(validate_spirv_climate_candidate(climate_manifest, metadata, 77, 4) ==
             SpirvCandidateStatus::CapabilityOnly,
         "module metadata without bounded portable integer behavior rejects");
  metadata.portable_integer_kernel = true;
  metadata.bounds_checked = true;
  metadata.scalar_reference_digest = 76;
  metadata.parity_evidence_digest = 3;
  expect(validate_spirv_climate_candidate(climate_manifest, metadata, 77, 4) ==
             SpirvCandidateStatus::MissingParity,
         "wrong scalar parity receipt rejects");
  metadata.scalar_reference_digest = 77;
  expect(
      validate_spirv_climate_candidate(climate_manifest, metadata, 77, 4) ==
          SpirvCandidateStatus::MissingMeasurement,
      "parity without total-path measurement and device-loss fallback rejects");
  metadata.measurement_digest = 4;
  metadata.compile_warmup_ns = 5;
  metadata.upload_sync_readback_p95_ns = 6;
  metadata.total_path_p95_ns = 7;
  metadata.peak_device_bytes = 8;
  metadata.device_loss_fallback_tested = true;
  expect(validate_spirv_climate_candidate(climate_manifest, metadata, 77, 4) ==
             SpirvCandidateStatus::MetadataAdmissible,
         "complete metadata can enter later scheduler certification only");
}

void test_wall_clock_absent_and_replay_hash_stable() {
  const auto climate_manifest = manifest();
  Fixture fixture;
  Buffers first;
  Buffers second;
  const auto request = request_for(climate_manifest, 2);
  const auto first_receipt = evolve_sparse_climate_scalar(
      climate_manifest, fixture.page(), request, first.view());
  const auto second_receipt = evolve_sparse_climate_scalar(
      climate_manifest, fixture.page(), request, second.view());
  expect(first_receipt.output_digest == second_receipt.output_digest &&
             first_receipt.input_digest == second_receipt.input_digest,
         "pinned manifest, heads, seed, and Universe tick reproduce exactly");
  auto later = request;
  later.universe_tick += 1;
  later.deadline_universe_tick += 1;
  Buffers third;
  const auto later_receipt = evolve_sparse_climate_scalar(
      climate_manifest, fixture.page(), later, third.view());
  expect(later_receipt.input_digest != first_receipt.input_digest,
         "canonical Universe tick, never wall clock, changes the grammar key");
}

} // namespace

int main() {
  test_scalar_reference_and_event_admission();
  test_worker_count_and_order_parity();
  test_v2_event_propagation_and_worker_parity();
  test_v2_stale_binding_and_atomic_head_failures();
  test_atomic_cancellation_and_context_rejection();
  test_budget_conservation_and_failure_negative_controls();
  test_scheduler_plan_and_accelerator_evidence_gates();
  test_wall_clock_absent_and_replay_hash_stable();
  if (failures != 0) {
    std::cerr << failures << " climate evolution test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "climate evolution tests passed\n";
  return EXIT_SUCCESS;
}
