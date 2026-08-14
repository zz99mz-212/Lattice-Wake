#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>

#include "universe/climate/climate_manifest.hpp"

namespace {

using namespace latticewake::universe::climate;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

ClimateManifestSpec cyclic_spec() {
  ClimateManifestSpec spec{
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
              .mode = SeasonalMode::Cyclic,
              .epoch_universe_tick = 100,
              .cycle_duration = {10, 3},
              .season_count = 2,
          },
      .forcing_count = 1,
      .zone_count = 1,
      .event_type_count = 1,
      .resident_budget =
          {
              .maximum_active_regions = 16,
              .maximum_active_fronts = 8,
              .maximum_active_boundaries = 32,
              .maximum_active_sources = 8,
              .maximum_observers = 16,
              .maximum_active_events = 4,
              .maximum_event_duration_ticks = 64,
          },
  };
  spec.calendar.seasons[0] = {.season_id = 11, .start_phase_numerator = 0};
  spec.calendar.seasons[1] = {.season_id = 12, .start_phase_numerator = 5};
  spec.forcings[0] = {
      .forcing_id = 100,
      .kind = ForcingKind::CelestialIllumination,
      .source_entity_id = 501,
      .driver_head = 502,
      .law_head = spec.universe_law_head,
      .response_field_id = 503,
      .unit_id = 504,
      .minimum_value = 0,
      .maximum_value = 1000,
      .seasonal_driver = true,
  };
  spec.zones[0] = {
      .zone_id = 200,
      .topology_region_id = 201,
      .topology_head = spec.topology_head,
      .active_axis_mask = UINT16_C(0x000f),
      .environmental_media_mask =
          static_cast<std::uint32_t>(EnvironmentalMedium::Atmosphere),
      .hazard_budget_units = 10000,
  };
  auto &type = spec.event_types[0];
  type.event_type_id = 300;
  type.family = WeatherFamily::Fog;
  type.severity = HazardSeverity::Harmful;
  type.cause_forcing_id = 100;
  type.minimum_warning_lead_ticks = 2;
  type.shelter_rule_id = 301;
  type.counterplay_rule_id = 302;
  type.recovery_route_rule_id = 303;
  type.effect_count = 2;
  type.effects[0] = {
      .kind = WeatherEffectKind::TraversalFriction,
      .unit_id = 401,
      .minimum_value = 0,
      .maximum_value = 100,
      .disclosed_to_player = true,
  };
  type.effects[1] = {
      .kind = WeatherEffectKind::VisibilityRange,
      .unit_id = 402,
      .minimum_value = 20,
      .maximum_value = 500,
      .disclosed_to_player = true,
  };
  type.cue_count = 3;
  type.cues[0] = {.kind = AccessibilityCueKind::Pattern, .cue_id = 601};
  type.cues[1] = {.kind = AccessibilityCueKind::Text, .cue_id = 602};
  type.cues[2] = {.kind = AccessibilityCueKind::Audio, .cue_id = 603};
  return spec;
}

EffectDefinition operational_effect(WeatherEffectKind kind) {
  EffectDefinition effect{
      .kind = kind,
      .unit_id = static_cast<std::uint64_t>(EffectUnit::UniverseTickDelta),
      .minimum_value = -2,
      .maximum_value = 2,
      .disclosed_to_player = true,
      .target_scope = EffectTargetScope::ActorPopulation,
      .combination_law = EffectCombinationLaw::AddChecked,
      .target_id = 500,
      .aggregate_minimum_value = -8,
      .aggregate_maximum_value = 8,
  };
  switch (kind) {
  case WeatherEffectKind::TopologyRouteCost:
    effect.unit_id = static_cast<std::uint64_t>(EffectUnit::RouteCostUnits);
    effect.minimum_value = 1;
    effect.target_scope = EffectTargetScope::TopologyEdge;
    effect.target_id = 800;
    effect.aggregate_minimum_value = 0;
    break;
  case WeatherEffectKind::TrailLifetime:
    break;
  case WeatherEffectKind::FountainDemand:
    effect.unit_id =
        static_cast<std::uint64_t>(EffectUnit::DemandPermilleDelta);
    effect.target_scope = EffectTargetScope::Resource;
    effect.target_id = 600;
    break;
  case WeatherEffectKind::BossWarningLead:
    effect.minimum_value = 1;
    effect.target_scope = EffectTargetScope::Boss;
    effect.target_id = 700;
    effect.aggregate_minimum_value = 0;
    break;
  case WeatherEffectKind::FactionRoutePreference:
    effect.unit_id = static_cast<std::uint64_t>(EffectUnit::RouteCostUnits);
    effect.target_scope = EffectTargetScope::Faction;
    effect.target_id = 800;
    break;
  case WeatherEffectKind::QuestTiming:
    effect.target_scope = EffectTargetScope::Quest;
    effect.target_id = 900;
    break;
  case WeatherEffectKind::SurvivalDrain:
    effect.unit_id =
        static_cast<std::uint64_t>(EffectUnit::ResourceMilliunitsPerTick);
    effect.minimum_value = 0;
    effect.target_scope = EffectTargetScope::ActorPopulation;
    effect.aggregate_minimum_value = 0;
    break;
  case WeatherEffectKind::PopulationMigrationPressure:
    effect.unit_id = static_cast<std::uint64_t>(EffectUnit::PressureUnits);
    effect.target_scope = EffectTargetScope::Faction;
    effect.target_id = 800;
    break;
  default:
    break;
  }
  return effect;
}

ClimateManifestSpec operational_v2_spec() {
  auto spec = cyclic_spec();
  spec.schema_version = kClimateManifestSchemaVersionV2;
  spec.resident_budget.maximum_topology_zone_bindings = 8;
  auto &type = spec.event_types[0];
  type.zone_id = 200;
  type.required_route_rule_id = 304;
  type.required_route_target_kind = TopologyTargetKind::Edge;
  type.required_route_target_id = 800;
  type.shelter_target_kind = TopologyTargetKind::Node;
  type.shelter_target_id = 700;
  type.recovery_route_target_kind = TopologyTargetKind::Edge;
  type.recovery_route_target_id = 801;
  type.effects[0] = operational_effect(WeatherEffectKind::TopologyRouteCost);
  type.effects[1] = {
      .kind = WeatherEffectKind::VisibilityRange,
      .unit_id = static_cast<std::uint64_t>(EffectUnit::DistanceMilliunits),
      .minimum_value = 20,
      .maximum_value = 500,
      .disclosed_to_player = true,
      .target_scope = EffectTargetScope::Zone,
      .combination_law = EffectCombinationLaw::Minimum,
      .target_id = 200,
      .aggregate_minimum_value = 0,
      .aggregate_maximum_value = 1000,
  };
  spec.topology_binding_count = 5;
  spec.topology_bindings[0] = {
      .target_kind = TopologyTargetKind::Node,
      .target_id = 700,
      .target_head = spec.topology_head,
      .zone_id = 200,
      .safety_rule_id = 301,
      .safety_roles = static_cast<std::uint8_t>(TopologySafetyRole::Shelter),
      .preserved_during_weather = true,
  };
  spec.topology_bindings[1] = {
      .target_kind = TopologyTargetKind::Edge,
      .target_id = 800,
      .target_head = spec.topology_head,
      .zone_id = 200,
      .safety_rule_id = 304,
      .safety_roles =
          static_cast<std::uint8_t>(TopologySafetyRole::RequiredRoute),
      .preserved_during_weather = true,
  };
  spec.topology_bindings[2] = {
      .target_kind = TopologyTargetKind::Edge,
      .target_id = 801,
      .target_head = spec.topology_head,
      .zone_id = 200,
      .safety_rule_id = 303,
      .safety_roles =
          static_cast<std::uint8_t>(TopologySafetyRole::RecoveryRoute),
      .preserved_during_weather = true,
  };
  spec.topology_bindings[3] = {
      .target_kind = TopologyTargetKind::Seam,
      .target_id = 900,
      .target_head = spec.topology_head,
      .zone_id = 200,
  };
  spec.topology_bindings[4] = {
      .target_kind = TopologyTargetKind::Resource,
      .target_id = 600,
      .target_head = spec.material_head,
      .zone_id = 200,
  };
  return spec;
}

ClimateApplicationContext context_for(const ClimateManifest &manifest) {
  return {
      .universe_id = manifest.universe_id,
      .world_id = manifest.world_id,
      .world_head = manifest.world_head,
      .universe_law_head = manifest.universe_law_head,
      .celestial_solution_head = manifest.celestial_solution_head,
      .topology_head = manifest.topology_head,
      .material_head = manifest.material_head,
      .field_head = manifest.field_head,
  };
}

WeatherEvent event_for(const ClimateManifest &manifest) {
  WeatherEvent event{
      .event_id = 700,
      .manifest_id = manifest.manifest_id,
      .manifest_generation = manifest.generation,
      .manifest_digest = manifest.canonical_digest,
      .universe_id = manifest.universe_id,
      .world_id = manifest.world_id,
      .world_head = manifest.world_head,
      .law_head = manifest.universe_law_head,
      .topology_head = manifest.topology_head,
      .event_type_id = 300,
      .cause_forcing_id = 100,
      .season_id = 12,
      .zone_id = 200,
      .start_universe_tick = 102,
      .end_universe_tick = 112,
      .update_cadence_ticks = 2,
      .forecast =
          {
              .model_id = manifest.forecast_model_id,
              .issued_universe_tick = 100,
              .earliest_start_tick = 101,
              .latest_start_tick = 103,
              .confidence_basis_points = 7500,
          },
      .effect_count = 2,
  };
  event.effects[0] = {
      .kind = WeatherEffectKind::TraversalFriction,
      .unit_id = 401,
      .value = 35,
  };
  event.effects[1] = {
      .kind = WeatherEffectKind::VisibilityRange,
      .unit_id = 402,
      .value = 120,
  };
  return event;
}

WeatherEvent operational_event_for(const ClimateManifest &manifest) {
  auto event = event_for(manifest);
  event.effects[0] = {
      .kind = WeatherEffectKind::TopologyRouteCost,
      .unit_id = static_cast<std::uint64_t>(EffectUnit::RouteCostUnits),
      .value = 1,
  };
  event.effects[1] = {
      .kind = WeatherEffectKind::VisibilityRange,
      .unit_id = static_cast<std::uint64_t>(EffectUnit::DistanceMilliunits),
      .value = 120,
  };
  event.manifest_schema_version = kClimateManifestSchemaVersionV2;
  return event;
}

ClimateManifest build_valid(ClimateManifestSpec spec = cyclic_spec()) {
  auto result = make_climate_manifest(spec);
  expect(result.status == ManifestStatus::Valid && result.manifest.has_value(),
         "test manifest admits");
  return *result.manifest;
}

void test_immutable_exact_manifest_and_rational_phase() {
  static_assert(!std::is_copy_assignable_v<ClimateManifest>);
  static_assert(!std::is_move_assignable_v<ClimateManifest>);
  static_assert(sizeof(ClimateManifest) <= kMaximumCanonicalManifestBytes);

  const auto manifest = build_valid();
  expect(season_phase_at(manifest, 100) ==
             SeasonPhase{SeasonPhaseStatus::Cyclic, 11, 0, 10, 12, 5},
         "cycle starts at the exact Universe tick epoch");
  expect(season_phase_at(manifest, 101).season_id == 11 &&
             season_phase_at(manifest, 101).phase_numerator == 3,
         "rational 10/3 cycle advances by exact modular arithmetic");
  expect(season_phase_at(manifest, 102).season_id == 12 &&
             season_phase_at(manifest, 102).phase_numerator == 6,
         "rational phase crosses a seasonal boundary deterministically");
  expect(season_phase_at(manifest, 104).season_id == 11 &&
             season_phase_at(manifest, 104).phase_numerator == 2,
         "rational phase wraps without floating point");
  expect(season_phase_at(manifest, 99).season_id == 12 &&
             season_phase_at(manifest, 99).phase_numerator == 7,
         "ticks before the epoch use exact reverse modular phase");
  expect(season_phase_at(manifest, 102) == season_phase_at(manifest, 102),
         "same canonical Universe tick always returns the same phase");

  const auto duplicate = build_valid();
  expect(manifests_exactly_equal(manifest, duplicate) &&
             manifest.canonical_digest == duplicate.canonical_digest,
         "complete canonical manifest identity is stable");
  auto changed_spec = cyclic_spec();
  changed_spec.field_head += 1;
  const auto changed = build_valid(changed_spec);
  expect(!manifests_exactly_equal(manifest, changed) &&
             manifest.canonical_digest != changed.canonical_digest,
         "a changed pinned head changes exact manifest identity");

  const auto bytes = encode_manifest_canonical(manifest);
  expect(bytes.size != 0 && bytes.size <= kMaximumCanonicalManifestBytes,
         "manifest has a bounded canonical save/replay encoding");
  // Source-local golden vectors lock the little-endian encoding and digest.
  expect(bytes.size == 518, "manifest canonical byte count matches v1 vector");
  expect(manifest.canonical_digest == UINT64_C(4767232197461309204),
         "manifest canonical digest matches v1 vector");
}

void test_aseasonal_and_lawful_forcing() {
  auto spec = cyclic_spec();
  spec.calendar.mode = SeasonalMode::Aseasonal;
  spec.calendar.epoch_universe_tick = 0;
  spec.calendar.cycle_duration = {0, 1};
  spec.calendar.season_count = 0;
  spec.calendar.seasons = {};
  spec.forcings[0].seasonal_driver = false;
  auto result = make_climate_manifest(spec);
  expect(result.status == ManifestStatus::Valid && result.manifest.has_value(),
         "world may explicitly admit an aseasonal calendar");
  const auto phase = season_phase_at(*result.manifest,
                                     std::numeric_limits<std::uint64_t>::max());
  expect(phase.status == SeasonPhaseStatus::Aseasonal && phase.season_id == 0,
         "aseasonal world never gains a decorative season at any tick");
  auto event = event_for(*result.manifest);
  event.season_id = 0;
  expect(
      validate_weather_event(*result.manifest, context_for(*result.manifest),
                             event) == WeatherEventStatus::Valid,
      "aseasonal world may still admit lawful weather without a fake season");

  auto aliased = spec;
  aliased.calendar.epoch_universe_tick = 1;
  expect(make_climate_manifest(aliased).status ==
             ManifestStatus::InvalidCalendar,
         "aseasonal calendar rejects a behaviorally meaningless epoch alias");

  spec.forcings[0].seasonal_driver = true;
  expect(make_climate_manifest(spec).status ==
             ManifestStatus::AseasonalHasSeasonalForcing,
         "aseasonal world rejects a hidden seasonal driver");

  auto invalid = cyclic_spec();
  invalid.forcings[0].seasonal_driver = false;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::MissingSeasonalForcing,
         "cyclic calendar requires a lawful forcing driver");
  invalid = cyclic_spec();
  invalid.forcings[0].law_head += 1;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::ClimateLawOverride,
         "forcing cannot override the pinned Universe law");
  invalid = cyclic_spec();
  invalid.forcings[0].kind = static_cast<ForcingKind>(0);
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidForcingKind,
         "unknown forcing kinds reject");

  invalid = cyclic_spec();
  invalid.forcings[0].kind = ForcingKind::EngineeredHabitat;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidForcing,
         "engineered forcing requires controller, energy, failure, and owner");
  invalid.forcings[0].controller_entity_id = 901;
  invalid.forcings[0].energy_source_id = 902;
  invalid.forcings[0].failure_mode_id = 903;
  invalid.forcings[0].faction_owner_id = 904;
  expect(make_climate_manifest(invalid).status == ManifestStatus::Valid,
         "complete engineered habitat forcing admits");
}

void test_context_heads_and_sparse_budgets() {
  const auto manifest = build_valid();
  auto context = context_for(manifest);
  expect(validate_climate_context(manifest, context) == ContextStatus::Valid,
         "all current world and law heads admit");
  context.universe_id += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::ForeignUniverse,
         "foreign Universe rejects");
  context = context_for(manifest);
  context.world_id += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::ForeignWorld,
         "foreign world rejects");
  context = context_for(manifest);
  context.world_head += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::StaleWorldHead,
         "stale world head rejects");
  context = context_for(manifest);
  context.universe_law_head += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::LawHeadMismatch,
         "foreign law head rejects");
  context = context_for(manifest);
  context.topology_head += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::StaleTopology,
         "stale topology head rejects");
  context = context_for(manifest);
  context.celestial_solution_head += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::StaleCelestialSolution,
         "stale celestial solution head rejects");
  context = context_for(manifest);
  context.material_head += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::StaleMaterial,
         "stale material head rejects");
  context = context_for(manifest);
  context.field_head += 1;
  expect(validate_climate_context(manifest, context) ==
             ContextStatus::StaleField,
         "stale field head rejects");

  auto invalid = cyclic_spec();
  invalid.resident_budget.maximum_active_regions = kResidentRegionHardLimit + 1;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidResidentBudget,
         "resident region budget has a fixed hard bound");
  invalid = cyclic_spec();
  invalid.zones[0].active_axis_mask = UINT16_C(0x1000);
  expect(make_climate_manifest(invalid).status == ManifestStatus::InvalidZone,
         "zone cannot smuggle a thirteenth coordinate axis");
  invalid = cyclic_spec();
  invalid.zone_count = 0;
  invalid.zones[0] = {};
  auto sparse = make_climate_manifest(invalid);
  expect(sparse.status == ManifestStatus::Valid && sparse.manifest.has_value(),
         "manifest cost follows emitted zones rather than coordinate volume");
  expect(encode_manifest_canonical(*sparse.manifest).size <
             encode_manifest_canonical(manifest).size,
         "omitting a sparse zone reduces canonical storage");
}

void test_typed_event_forecast_and_negative_controls() {
  const auto manifest = build_valid();
  const auto context = context_for(manifest);
  const auto event = event_for(manifest);
  expect(validate_weather_event(manifest, context, event) ==
             WeatherEventStatus::Valid,
         "typed bounded weather event and uncertainty window admit");
  const auto encoding = encode_weather_event_canonical(event);
  expect(encoding.size == 206,
         "weather event canonical byte count matches v1 vector");
  expect(compute_weather_event_digest(event) == UINT64_C(2955057549221291766),
         "weather event save/replay digest matches v1 vector");

  auto invalid_event = event;
  invalid_event.manifest_generation += 1;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::ForeignManifest,
         "event from another manifest generation rejects");
  invalid_event = event;
  invalid_event.world_head += 1;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::StaleWorldHead,
         "weather cannot cross a stale world head");
  invalid_event = event;
  invalid_event.law_head += 1;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::LawHeadMismatch,
         "weather cannot override the Universe law");
  invalid_event = event;
  invalid_event.topology_head += 1;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::StaleTopology,
         "weather event bound to a stale topology head rejects");
  invalid_event = event;
  invalid_event.event_type_id = 999;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::UnknownEventType,
         "unknown weather event type rejects");
  invalid_event = event;
  invalid_event.cause_forcing_id = 999;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::UnknownForcing,
         "unknown event forcing rejects");
  invalid_event = event;
  invalid_event.season_id = 11;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::SeasonMismatch,
         "event season must match exact phase at canonical start tick");
  invalid_event = event;
  invalid_event.forecast.confidence_basis_points = 0;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::InvalidForecast,
         "forecast uncertainty must state bounded confidence");
  invalid_event = event;
  invalid_event.forecast.issued_universe_tick = 101;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::InsufficientWarning,
         "unforecast harmful transition rejects");
  invalid_event = event;
  invalid_event.end_universe_tick = std::numeric_limits<std::uint64_t>::max();
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::UnboundedEvent,
         "unbounded weather event rejects");
  invalid_event = event;
  invalid_event.effects[0].value = 101;
  expect(validate_weather_event(manifest, context, invalid_event) ==
             WeatherEventStatus::InvalidEffects,
         "effect outside its typed validity bound rejects");

  auto invalid_spec = cyclic_spec();
  invalid_spec.event_types[0].effects[0].disclosed_to_player = false;
  expect(make_climate_manifest(invalid_spec).status ==
             ManifestStatus::InvalidEffect,
         "hidden mechanical gameplay effect rejects");
  invalid_spec = cyclic_spec();
  invalid_spec.event_types[0].effect_count = 1;
  invalid_spec.event_types[0].effects = {};
  invalid_spec.event_types[0].effects[0] = {
      .kind = WeatherEffectKind::PresentationDensity,
      .unit_id = 401,
      .minimum_value = 0,
      .maximum_value = 100,
  };
  expect(make_climate_manifest(invalid_spec).status ==
             ManifestStatus::CosmeticOnlyEvent,
         "decorative sky-only weather authority rejects");
  invalid_spec = cyclic_spec();
  invalid_spec.event_types[0].cue_count = 1;
  invalid_spec.event_types[0].cues = {};
  invalid_spec.event_types[0].cues[0] = {
      .kind = AccessibilityCueKind::Color,
      .cue_id = 601,
  };
  expect(make_climate_manifest(invalid_spec).status ==
             ManifestStatus::MissingAccessibilityEquivalent,
         "color-only weather warning rejects");
  invalid_spec = cyclic_spec();
  invalid_spec.event_types[0].cues[0].kind =
      static_cast<AccessibilityCueKind>(0);
  expect(make_climate_manifest(invalid_spec).status ==
             ManifestStatus::MissingAccessibilityEquivalent,
         "unknown accessibility cue kind rejects");
  invalid_spec = cyclic_spec();
  invalid_spec.forcings[1].forcing_id = 999;
  expect(make_climate_manifest(invalid_spec).status ==
             ManifestStatus::DirtyUnusedEntry,
         "unused fixed-capacity entry cannot hide canonical state");
}

void test_bounded_linear_batch_validation() {
  const auto manifest = build_valid();
  const auto context = context_for(manifest);
  std::array<WeatherEvent, 2> events{event_for(manifest), event_for(manifest)};
  events[1].event_id = 701;
  const auto valid = validate_weather_event_batch(manifest, context, events);
  expect(valid.status == WeatherEventStatus::Valid &&
             valid.examined_events == 2 && valid.examined_effects == 4,
         "batch work is linear in emitted events and bounded effect entries");
  std::swap(events[0], events[1]);
  const auto unsorted = validate_weather_event_batch(manifest, context, events);
  expect(unsorted.status == WeatherEventStatus::EventsNotStrictlyOrdered &&
             unsorted.examined_events == 2,
         "noncanonical event order rejects at the first offending entry");

  std::array<WeatherEvent, 5> over_budget{};
  const auto bounded =
      validate_weather_event_batch(manifest, context, over_budget);
  expect(bounded.status == WeatherEventStatus::CapacityExceeded &&
             bounded.examined_events == 0 && bounded.examined_effects == 0,
         "over-budget batch rejects before scanning emitted entries");
}

void test_v2_operational_bindings_and_exact_identity() {
  const auto spec = operational_v2_spec();
  const auto build = make_climate_manifest(spec);
  expect(build.status == ManifestStatus::Valid && build.manifest.has_value(),
         "v2 operational manifest admits explicitly");
  if (!build.manifest.has_value())
    return;
  const auto &manifest = *build.manifest;
  const auto bytes = encode_manifest_canonical(manifest);
  expect(bytes.size > encode_manifest_canonical(build_valid()).size &&
             bytes.size <= kMaximumCanonicalManifestBytes,
         "v2 canonical bytes include bounded operational metadata");
  expect(manifest.schema_version == kClimateManifestSchemaVersionV2,
         "v2 identity remains explicit after admission");
  const auto *shelter =
      find_topology_zone_binding(manifest, TopologyTargetKind::Node, 700);
  expect(shelter != nullptr && shelter->zone_id == 200 &&
             shelter->target_head == manifest.topology_head,
         "binary sparse lookup resolves a topology-pinned shelter");
  const auto *seam =
      find_topology_zone_binding(manifest, TopologyTargetKind::Seam, 900);
  expect(seam != nullptr && seam->target_head == manifest.topology_head,
         "seam-to-zone binding pins the topology head");
  const auto *resource =
      find_topology_zone_binding(manifest, TopologyTargetKind::Resource, 600);
  expect(resource != nullptr && resource->target_head == manifest.material_head,
         "resource-to-zone binding pins the material head");
  expect(find_topology_zone_binding(manifest, TopologyTargetKind::Seam, 999) ==
             nullptr,
         "unknown topology identity has no inferred zone binding");

  const auto duplicate = make_climate_manifest(spec);
  expect(duplicate.manifest.has_value() &&
             manifests_exactly_equal(manifest, *duplicate.manifest),
         "v2 full canonical identity reproduces exactly");
  auto changed = spec;
  changed.topology_bindings[4].target_id += 1;
  const auto changed_build = make_climate_manifest(changed);
  expect(changed_build.manifest.has_value() &&
             !manifests_exactly_equal(manifest, *changed_build.manifest),
         "a changed operational target changes manifest identity");

  const auto event = operational_event_for(manifest);
  expect(validate_weather_event(manifest, context_for(manifest), event) ==
             WeatherEventStatus::Valid,
         "v2 weather event pins and validates its manifest schema");
  const auto event_bytes = encode_weather_event_canonical(event);
  expect(bytes.size == 800 &&
             manifest.canonical_digest == UINT64_C(1478011299419020605),
         "v2 manifest little-endian canonical vector is pinned");
  expect(event_bytes.size == 210 && compute_weather_event_digest(event) ==
                                        UINT64_C(8281333302579158468),
         "v2 event little-endian canonical vector is pinned");
  auto wrong_schema_event = event;
  wrong_schema_event.manifest_schema_version = kClimateManifestSchemaVersionV1;
  expect(validate_weather_event(manifest, context_for(manifest),
                                wrong_schema_event) ==
             WeatherEventStatus::ForeignManifest,
         "event from a different manifest schema rejects");

  std::int64_t combined = 777;
  const auto &route = manifest.event_types[0].effects[0];
  expect(combine_effect_value(manifest.schema_version, route, 2, 1, combined) ==
                 EffectCombinationStatus::Combined &&
             combined == 3,
         "checked additive effect algebra produces the exact integer result");
  combined = 777;
  expect(
      combine_effect_value(manifest.schema_version, route, 2, -1, combined) ==
              EffectCombinationStatus::IncomingOutOfRange &&
          combined == 777,
      "failed combination leaves destination unchanged");
  expect(combine_effect_value(kClimateManifestSchemaVersionV1, route, 2, 1,
                              combined) ==
             EffectCombinationStatus::UnsupportedSchema,
         "v1 never infers v2 operational combination semantics");

  const auto &visibility = manifest.event_types[0].effects[1];
  combined = 777;
  expect(combine_effect_value(manifest.schema_version, visibility, 300, 120,
                              combined) == EffectCombinationStatus::Combined &&
             combined == 120,
         "minimum law combines overlapping visibility deterministically");

  auto overflow = route;
  overflow.minimum_value = 1;
  overflow.maximum_value = 10000;
  overflow.aggregate_minimum_value = 0;
  overflow.aggregate_maximum_value = std::numeric_limits<std::int64_t>::max();
  combined = 777;
  expect(combine_effect_value(kClimateManifestSchemaVersionV2, overflow,
                              std::numeric_limits<std::int64_t>::max(), 1,
                              combined) ==
                 EffectCombinationStatus::ArithmeticOverflow &&
             combined == 777,
         "checked addition rejects signed overflow atomically");
}

void test_v2_operational_negative_controls() {
  auto invalid = operational_v2_spec();
  invalid.event_types[0].effects[0].unit_id = UINT64_C(9999);
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidEffectUnit,
         "v2 rejects an unknown or kind-incompatible unit");

  invalid = operational_v2_spec();
  invalid.event_types[0].effects[0].target_scope =
      static_cast<EffectTargetScope>(0);
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidEffectTarget,
         "v2 rejects an unknown target scope");

  invalid = operational_v2_spec();
  invalid.event_types[0].effects[0].combination_law =
      static_cast<EffectCombinationLaw>(0);
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidCombinationLaw,
         "v2 rejects an unknown reduction law");

  invalid = operational_v2_spec();
  invalid.event_types[0].effects[0].aggregate_maximum_value = 3;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidAggregateBounds,
         "v2 rejects a declared aggregate range that cannot hold its budget");

  invalid = operational_v2_spec();
  invalid.event_types[0].effects[0].maximum_value =
      std::numeric_limits<std::int64_t>::max();
  invalid.event_types[0].effects[0].aggregate_maximum_value =
      std::numeric_limits<std::int64_t>::max();
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidAggregateBounds,
         "admission rejects aggregate multiplication overflow");

  invalid = operational_v2_spec();
  auto &invalid_risk = invalid.event_types[0].effects[0];
  invalid_risk.kind = WeatherEffectKind::PortalRisk;
  invalid_risk.unit_id =
      static_cast<std::uint64_t>(EffectUnit::RiskBasisPoints);
  invalid_risk.target_scope = EffectTargetScope::TopologySeam;
  invalid_risk.target_id = 900;
  invalid_risk.minimum_value = 0;
  invalid_risk.maximum_value = 10001;
  invalid_risk.aggregate_minimum_value = 0;
  invalid_risk.aggregate_maximum_value = 50000;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidAggregateBounds,
         "effect range rejects portal risk above basis-point bounds");

  invalid = operational_v2_spec();
  invalid.event_types[0].effects[0].target_id = 999;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::MissingTopologyBinding,
         "topology-targeted effect cannot infer an absent binding");

  invalid = operational_v2_spec();
  invalid.topology_bindings[1].target_head += 1;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::BindingHeadMismatch,
         "stale topology binding head rejects");

  invalid = operational_v2_spec();
  invalid.topology_bindings[4].target_head = invalid.topology_head;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::BindingHeadMismatch,
         "resource binding cannot substitute a topology head for material");

  invalid = operational_v2_spec();
  invalid.event_types[0].required_route_rule_id = 0;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::MissingSafetyMetadata,
         "event requires explicit required-route safety metadata");

  invalid = operational_v2_spec();
  invalid.topology_bindings[0].safety_roles = 0;
  invalid.topology_bindings[0].safety_rule_id = 0;
  invalid.topology_bindings[0].preserved_during_weather = false;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::MissingSafetyMetadata,
         "event requires a bound shelter with the declared rule");

  invalid = operational_v2_spec();
  invalid.topology_bindings[2].preserved_during_weather = false;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidTopologyBinding,
         "required recovery topology cannot be removed by weather");

  invalid = operational_v2_spec();
  invalid.resident_budget.maximum_topology_zone_bindings = 2;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidResidentBudget,
         "v2 binding count cannot exceed its sparse resident budget");

  invalid = operational_v2_spec();
  std::swap(invalid.topology_bindings[0], invalid.topology_bindings[1]);
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::EntriesNotStrictlyOrdered,
         "noncanonical topology binding order rejects");

  invalid = cyclic_spec();
  invalid.event_types[0].zone_id = 200;
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::InvalidEventType,
         "v1 rejects silently smuggled v2 metadata");

  invalid = operational_v2_spec();
  invalid.topology_binding_count = 0;
  invalid.topology_bindings = {};
  expect(make_climate_manifest(invalid).status ==
             ManifestStatus::MissingSafetyMetadata,
         "v2 cannot admit weather without topology safety bindings");
}

void test_v2_required_semantic_families() {
  constexpr std::array required = {
      WeatherEffectKind::TopologyRouteCost,
      WeatherEffectKind::TrailLifetime,
      WeatherEffectKind::FountainDemand,
      WeatherEffectKind::BossWarningLead,
      WeatherEffectKind::FactionRoutePreference,
      WeatherEffectKind::QuestTiming,
      WeatherEffectKind::SurvivalDrain,
      WeatherEffectKind::PopulationMigrationPressure,
  };
  for (const auto kind : required) {
    auto spec = operational_v2_spec();
    auto &type = spec.event_types[0];
    type.effect_count = 1;
    type.effects = {};
    type.effects[0] = operational_effect(kind);
    const auto build = make_climate_manifest(spec);
    expect(build.status == ManifestStatus::Valid && build.manifest.has_value(),
           "every required v2 gameplay semantic has a typed operational form");
  }
}

} // namespace

int main() {
  test_immutable_exact_manifest_and_rational_phase();
  test_aseasonal_and_lawful_forcing();
  test_context_heads_and_sparse_budgets();
  test_typed_event_forecast_and_negative_controls();
  test_bounded_linear_batch_validation();
  test_v2_operational_bindings_and_exact_identity();
  test_v2_operational_negative_controls();
  test_v2_required_semantic_families();
  if (failures != 0) {
    std::cerr << failures << " climate contract test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "climate manifest contract tests passed\n";
  return EXIT_SUCCESS;
}
