#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

#include "gameplay/climate/d5_route_climate.hpp"

namespace {
using namespace latticewake::gameplay::climate::d5_route;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

constexpr std::uint64_t unit(climate_contract::EffectUnit value) noexcept {
  return static_cast<std::uint64_t>(value);
}

progression::D5ProductContract
product_for(const progression::MandatoryAxisPolicy &policy) {
  progression::D5ProductContract product{};
  product.axis_index = policy.added_axis_index;
  product.axis_id = policy.added_axis_id;
  product.ingress_coordinate = policy.added_axis_spawn_coordinate;
  product.first_objective_coordinate = 1;
  product.maximum_legal_step = 1;
  product.content_head = policy.heads.content_head;
  product.routes[0] = {
      .route_id = policy.routes[0].route_id,
      .tactic = progression::D5RouteTactic::DeadlineBreach,
      .metrics = policy.routes[0].expected_metrics,
  };
  product.routes[1] = {
      .route_id = policy.routes[1].route_id,
      .tactic = progression::D5RouteTactic::GuardedApproach,
      .metrics = policy.routes[1].expected_metrics,
  };
  return product;
}

D5RouteClimateAuthority authority_fixture() {
  const auto policy = progression::make_d5_mandatory_axis_fixture();
  progression::MandatoryAxisAdmission admission{};
  expect(progression::admit_mandatory_axis_policy(policy, admission) ==
             progression::MandatoryAxisStatus::Valid,
         "D5 mandatory-axis policy admits before route-climate consumption");
  D5RouteClimateAuthority authority{};
  expect(
      admit_d5_route_climate_authority(policy, admission, product_for(policy),
                                       9001U, authority) ==
          D5RouteClimateAuthorityStatus::Admitted,
      "cold-path route-climate authority receipt revalidates policy admission");
  return authority;
}

climate_contract::EffectDefinition
effect(climate_contract::WeatherEffectKind kind,
       climate_contract::EffectTargetScope scope, std::uint64_t target,
       std::int64_t minimum, std::int64_t maximum) {
  climate_contract::EffectUnit effect_unit =
      climate_contract::EffectUnit::UniverseTickDelta;
  switch (kind) {
  case climate_contract::WeatherEffectKind::TopologyRouteCost:
    effect_unit = climate_contract::EffectUnit::RouteCostUnits;
    break;
  case climate_contract::WeatherEffectKind::TraversalFriction:
    effect_unit = climate_contract::EffectUnit::PermilleDelta;
    break;
  case climate_contract::WeatherEffectKind::VisibilityRange:
    effect_unit = climate_contract::EffectUnit::DistanceMilliunits;
    break;
  case climate_contract::WeatherEffectKind::AiObservationVisibility:
    effect_unit = climate_contract::EffectUnit::ObservationDistanceMilliunits;
    break;
  case climate_contract::WeatherEffectKind::PortalRisk:
    effect_unit = climate_contract::EffectUnit::RiskBasisPoints;
    break;
  case climate_contract::WeatherEffectKind::BossWarningLead:
    effect_unit = climate_contract::EffectUnit::UniverseTickDelta;
    break;
  default:
    break;
  }
  std::int64_t aggregate_minimum = minimum < 0 ? minimum * 4 : minimum;
  std::int64_t aggregate_maximum = maximum;
  if (maximum <= std::numeric_limits<std::int64_t>::max() / 4) {
    aggregate_maximum = maximum * 4;
  }
  return {
      .kind = kind,
      .unit_id = unit(effect_unit),
      .minimum_value = minimum,
      .maximum_value = maximum,
      .disclosed_to_player = true,
      .target_scope = scope,
      .combination_law = climate_contract::EffectCombinationLaw::AddChecked,
      .target_id = target,
      .aggregate_minimum_value = aggregate_minimum,
      .aggregate_maximum_value = aggregate_maximum,
  };
}

void set_type_common(climate_contract::WeatherEventTypeDefinition &type,
                     std::uint64_t type_id, std::uint64_t forcing_id,
                     bool lethal, bool recovery_on_safe_route) {
  type.event_type_id = type_id;
  type.family = type_id == 100U ? climate_contract::WeatherFamily::SpectralStorm
                                : climate_contract::WeatherFamily::Fog;
  type.severity = lethal ? climate_contract::HazardSeverity::Lethal
                         : climate_contract::HazardSeverity::Harmful;
  type.cause_forcing_id = forcing_id;
  type.minimum_warning_lead_ticks = lethal ? 1U : 2U;
  type.shelter_rule_id = 1001U;
  type.counterplay_rule_id = 1002U;
  type.recovery_route_rule_id = 1003U;
  type.zone_id = 20U;
  type.required_route_rule_id = 1004U;
  type.required_route_target_kind = climate_contract::TopologyTargetKind::Edge;
  type.required_route_target_id =
      progression::D5FixtureIdentity::kFastOrdinaryEdge;
  type.shelter_target_kind = climate_contract::TopologyTargetKind::Node;
  type.shelter_target_id = progression::D5FixtureIdentity::kStartNode;
  type.recovery_route_target_kind = climate_contract::TopologyTargetKind::Edge;
  type.recovery_route_target_id =
      recovery_on_safe_route ? progression::D5FixtureIdentity::kSafeOrdinaryEdge
                             : 999U;
  type.cue_count = 3U;
  type.cues[0] = {.kind = climate_contract::AccessibilityCueKind::Pattern,
                  .cue_id = type_id + 10U};
  type.cues[1] = {.kind = climate_contract::AccessibilityCueKind::Text,
                  .cue_id = type_id + 11U};
  type.cues[2] = {.kind = climate_contract::AccessibilityCueKind::Audio,
                  .cue_id = type_id + 12U};
}

void set_binding(climate_contract::TopologyZoneBinding &binding,
                 climate_contract::TopologyTargetKind kind,
                 std::uint64_t target, std::uint64_t topology_head,
                 std::uint64_t rule, std::uint8_t roles,
                 bool preserved = true) {
  binding = {
      .target_kind = kind,
      .target_id = target,
      .target_head = topology_head,
      .zone_id = 20U,
      .safety_rule_id = rule,
      .safety_roles = roles,
      .preserved_during_weather = preserved,
  };
}

climate_contract::ClimateManifest
manifest_for(const D5RouteClimateAuthority &authority, bool lethal = false,
             bool recovery_on_safe_route = true, bool overflow_costs = false) {
  climate_contract::ClimateManifestSpec spec{
      .schema_version = climate_contract::kClimateManifestSchemaVersionV2,
      .manifest_id = 71U,
      .generation = 3U,
      .universe_id = authority.universe_id,
      .world_id = authority.world_id,
      .world_head = 72U,
      .universe_law_head = authority.law_head,
      .celestial_solution_head = 73U,
      .topology_head = authority.topology_head,
      .material_head = 74U,
      .field_head = 75U,
      .weather_grammar_id = 76U,
      .forecast_model_id = 77U,
      .cpu_fallback_id = 78U,
      .calendar = {.calendar_id = 79U,
                   .mode = climate_contract::SeasonalMode::Cyclic,
                   .epoch_universe_tick = 0U,
                   .cycle_duration = {200U, 1U},
                   .season_count = 2U},
      .forcing_count = 1U,
      .zone_count = 1U,
      .event_type_count = 2U,
      .topology_binding_count = 5U,
      .resident_budget = {.maximum_active_regions = 8U,
                          .maximum_active_fronts = 8U,
                          .maximum_active_boundaries = 8U,
                          .maximum_active_sources = 8U,
                          .maximum_observers = 8U,
                          .maximum_active_events = overflow_costs ? 1U : 4U,
                          .maximum_event_duration_ticks = 100U,
                          .maximum_topology_zone_bindings = 5U},
  };
  spec.calendar.seasons[0] = {.season_id = 80U, .start_phase_numerator = 0U};
  spec.calendar.seasons[1] = {.season_id = 81U, .start_phase_numerator = 100U};
  spec.forcings[0] = {.forcing_id = 90U,
                      .kind = climate_contract::ForcingKind::LocalWeatherSource,
                      .source_entity_id = 91U,
                      .driver_head = 92U,
                      .law_head = authority.law_head,
                      .response_field_id = 93U,
                      .unit_id = 94U,
                      .minimum_value = -1,
                      .maximum_value = 1,
                      .seasonal_driver = true};
  spec.zones[0] = {
      .zone_id = 20U,
      .topology_region_id = 21U,
      .topology_head = authority.topology_head,
      .active_axis_mask = UINT16_C(0x001f),
      .environmental_media_mask = static_cast<std::uint32_t>(
          climate_contract::EnvironmentalMedium::VolatileField),
      .hazard_budget_units = 100U,
  };

  set_type_common(spec.event_types[0], 100U, 90U, lethal,
                  recovery_on_safe_route);
  auto &active = spec.event_types[0];
  active.effect_count = overflow_costs ? 7U : 6U;
  std::size_t index = 0U;
  const auto cost_max =
      overflow_costs ? std::numeric_limits<std::int64_t>::max() : INT64_C(1);
  active.effects[index++] =
      effect(climate_contract::WeatherEffectKind::TopologyRouteCost,
             climate_contract::EffectTargetScope::TopologyEdge,
             progression::D5FixtureIdentity::kSafeOrdinaryEdge, 1, cost_max);
  if (overflow_costs) {
    active.effects[index++] =
        effect(climate_contract::WeatherEffectKind::TopologyRouteCost,
               climate_contract::EffectTargetScope::TopologySeam,
               progression::D5FixtureIdentity::kSafeSeam, 1, cost_max);
  }
  active.effects[index++] =
      effect(climate_contract::WeatherEffectKind::TraversalFriction,
             climate_contract::EffectTargetScope::Zone, 20U, 1000, 1000);
  active.effects[index++] =
      effect(climate_contract::WeatherEffectKind::VisibilityRange,
             climate_contract::EffectTargetScope::Zone, 20U, 100, 100);
  active.effects[index++] =
      effect(climate_contract::WeatherEffectKind::AiObservationVisibility,
             climate_contract::EffectTargetScope::Zone, 20U, 100, 100);
  active.effects[index++] =
      effect(climate_contract::WeatherEffectKind::PortalRisk,
             climate_contract::EffectTargetScope::TopologySeam,
             progression::D5FixtureIdentity::kSafeSeam, 100, 100);
  active.effects[index++] =
      effect(climate_contract::WeatherEffectKind::BossWarningLead,
             climate_contract::EffectTargetScope::Boss, 500U, 2, 2);

  set_type_common(spec.event_types[1], 200U, 90U, false,
                  recovery_on_safe_route);
  auto &scheduled = spec.event_types[1];
  scheduled.effect_count = 1U;
  scheduled.effects[0] =
      effect(climate_contract::WeatherEffectKind::TopologyRouteCost,
             climate_contract::EffectTargetScope::TopologyEdge,
             progression::D5FixtureIdentity::kFastOrdinaryEdge, 1, 1);

  const auto shelter_role =
      static_cast<std::uint8_t>(climate_contract::TopologySafetyRole::Shelter);
  const auto required_role = static_cast<std::uint8_t>(
      climate_contract::TopologySafetyRole::RequiredRoute);
  const auto recovery_role = static_cast<std::uint8_t>(
      climate_contract::TopologySafetyRole::RecoveryRoute);
  set_binding(spec.topology_bindings[0],
              climate_contract::TopologyTargetKind::Node,
              progression::D5FixtureIdentity::kStartNode,
              authority.topology_head, 1001U, shelter_role);
  set_binding(spec.topology_bindings[1],
              climate_contract::TopologyTargetKind::Edge,
              progression::D5FixtureIdentity::kFastOrdinaryEdge,
              authority.topology_head, 1004U, required_role);
  set_binding(
      spec.topology_bindings[2], climate_contract::TopologyTargetKind::Edge,
      progression::D5FixtureIdentity::kSafeOrdinaryEdge,
      authority.topology_head, recovery_on_safe_route ? 1003U : 0U,
      recovery_on_safe_route ? recovery_role : 0U, recovery_on_safe_route);
  set_binding(
      spec.topology_bindings[3], climate_contract::TopologyTargetKind::Edge,
      999U, authority.topology_head, recovery_on_safe_route ? 0U : 1003U,
      recovery_on_safe_route ? 0U : recovery_role, !recovery_on_safe_route);
  set_binding(spec.topology_bindings[4],
              climate_contract::TopologyTargetKind::Seam,
              progression::D5FixtureIdentity::kSafeSeam,
              authority.topology_head, 0U, 0U, false);

  const auto build = climate_contract::make_climate_manifest(spec);
  if (build.status != climate_contract::ManifestStatus::Valid)
    std::cerr << "fixture manifest status="
              << static_cast<unsigned>(build.status) << '\n';
  expect(build.status == climate_contract::ManifestStatus::Valid &&
             build.manifest.has_value(),
         "D5 route climate v2 manifest admits");
  return *build.manifest;
}

climate_contract::ClimateApplicationContext
context_for(const climate_contract::ClimateManifest &manifest) {
  return {.universe_id = manifest.universe_id,
          .world_id = manifest.world_id,
          .world_head = manifest.world_head,
          .universe_law_head = manifest.universe_law_head,
          .celestial_solution_head = manifest.celestial_solution_head,
          .topology_head = manifest.topology_head,
          .material_head = manifest.material_head,
          .field_head = manifest.field_head};
}

climate_contract::WeatherEvent
event_for(const climate_contract::ClimateManifest &manifest,
          std::size_t type_index, std::uint64_t event_id, std::uint64_t start,
          std::uint64_t end, bool issue_at_start = false,
          bool maximum_values = false) {
  const auto &type = manifest.event_types[type_index];
  climate_contract::WeatherEvent event{
      .event_id = event_id,
      .manifest_id = manifest.manifest_id,
      .manifest_generation = manifest.generation,
      .manifest_digest = manifest.canonical_digest,
      .universe_id = manifest.universe_id,
      .world_id = manifest.world_id,
      .world_head = manifest.world_head,
      .law_head = manifest.universe_law_head,
      .topology_head = manifest.topology_head,
      .event_type_id = type.event_type_id,
      .cause_forcing_id = type.cause_forcing_id,
      .season_id = start < 100U ? 80U : 81U,
      .zone_id = type.zone_id,
      .start_universe_tick = start,
      .end_universe_tick = end,
      .update_cadence_ticks = 1U,
      .forecast = {.model_id = manifest.forecast_model_id,
                   .issued_universe_tick =
                       issue_at_start ? start
                                      : (start > 100U ? 100U : start - 2U),
                   .earliest_start_tick = start,
                   .latest_start_tick = start,
                   .confidence_basis_points = 9000U},
      .effect_count = type.effect_count,
      .manifest_schema_version = manifest.schema_version,
  };
  for (std::size_t effect_index = 0; effect_index < type.effect_count;
       ++effect_index) {
    const auto &definition = type.effects[effect_index];
    event.effects[effect_index] = {
        .kind = definition.kind,
        .unit_id = definition.unit_id,
        .value = maximum_values ? definition.maximum_value
                                : definition.minimum_value,
    };
  }
  return event;
}

D5RouteClimateRequest
request_for(const D5RouteClimateAuthority &authority,
            const climate_contract::ClimateManifest &manifest,
            const climate_contract::WeatherEvent &active,
            const climate_contract::WeatherEvent &scheduled) {
  return {
      .policy_head = authority.policy_head,
      .campaign_head = authority.campaign_head,
      .climate_head = manifest.canonical_digest,
      .universe_tick = 100U,
      .maximum_forecast_age_ticks = 20U,
      .climate_context = context_for(manifest),
      .active_event = &active,
      .scheduled_event = &scheduled,
  };
}

void test_preview_commit_observation_and_execution_parity() {
  const auto authority = authority_fixture();
  const auto manifest = manifest_for(authority);
  const auto active = event_for(manifest, 0U, 1000U, 90U, 130U);
  const auto scheduled = event_for(manifest, 1U, 2000U, 110U, 130U);
  auto request = request_for(authority, manifest, active, scheduled);

  D5RouteClimateProposal scalar{};
  const auto scalar_receipt =
      preview_d5_route_climate(authority, manifest, request, scalar);
  expect(scalar_receipt.status == D5RouteClimateStatus::Ready,
         "scalar CPU route-climate preview succeeds");
  expect(scalar.facts.season.season_id == 81U &&
             scalar.facts.active.event_id == active.event_id &&
             scalar.facts.scheduled.event_id == scheduled.event_id,
         "season and event phases derive only from canonical Universe tick");
  expect(scalar.facts.options[0].changed_by_active_weather &&
             scalar.facts.options[1].changed_by_active_weather &&
             scalar.facts.options[0].weather_metrics !=
                 scalar.facts.options[1].weather_metrics,
         "active weather changes both distinct D5 tactical routes");
  expect(!scalar.facts.options[0].feasible_without_recovery &&
             !scalar.facts.options[1].feasible_without_recovery &&
             scalar.facts.options[1].recovery_applied &&
             scalar.facts.options[1].feasible,
         "visible deterministic safe-route recovery prevents double "
         "infeasibility");
  expect(
      scalar.facts.options[1].modification.energy_cost_units_delta == 1 &&
          scalar.facts.options[1].modification.transit_ticks_delta == 4 &&
          scalar.facts.options[1].modification.risk_basis_points_delta == 100 &&
          scalar.facts.options[1]
                  .modification.visibility_distance_milliunits_delta == 100 &&
          scalar.facts.options[1]
                  .modification.observation_distance_milliunits_delta == 100 &&
          scalar.facts.options[1].modification.boss_warning_lead_ticks_delta ==
              2,
      "all six typed route-climate modification units are disclosed");
  expect(observe_d5_route_climate(scalar, D5RouteClimateObserver::Player) ==
             observe_d5_route_climate(scalar, D5RouteClimateObserver::Ai),
         "player and AI receive exactly the same bounded climate facts");
  expect(
      revalidate_d5_route_climate_commit(authority, manifest, request, scalar)
              .status == D5RouteClimateStatus::Ready,
      "unchanged pinned preview revalidates at commit");

  for (const auto partitions : std::array<std::uint8_t, 3>{1U, 2U, 4U}) {
    auto variant_request = request;
    variant_request.execution.logical_partition_count = partitions;
    variant_request.execution.gpu_candidate_available = partitions == 4U;
    variant_request.execution.fidelity =
        partitions == 1U   ? D5RouteClimateFidelity::Safe
        : partitions == 2U ? D5RouteClimateFidelity::Consumer
                           : D5RouteClimateFidelity::Prosumer;
    D5RouteClimateProposal variant{};
    const auto receipt =
        preview_d5_route_climate(authority, manifest, variant_request, variant);
    expect(receipt.status == D5RouteClimateStatus::Ready && variant == scalar,
           "logical 1/2/4 partitions, GPU metadata, and fidelity preserve "
           "exact CPU facts");
  }
}

void test_heads_forecasts_authority_and_atomic_failure() {
  const auto authority = authority_fixture();
  const auto manifest = manifest_for(authority);
  const auto active = event_for(manifest, 0U, 1000U, 90U, 130U);
  const auto scheduled = event_for(manifest, 1U, 2000U, 110U, 130U);
  const auto base = request_for(authority, manifest, active, scheduled);

  const auto reject = [&](D5RouteClimateRequest request,
                          D5RouteClimateStatus expected,
                          std::string_view message) {
    D5RouteClimateProposal output{};
    output.version = 99U;
    const auto receipt =
        preview_d5_route_climate(authority, manifest, request, output);
    expect(receipt.status == expected && output == D5RouteClimateProposal{},
           message);
  };
  auto request = base;
  ++request.policy_head;
  reject(request, D5RouteClimateStatus::StalePolicyHead,
         "stale policy head rejects without partial output");
  request = base;
  ++request.campaign_head;
  reject(request, D5RouteClimateStatus::StaleCampaignHead,
         "stale campaign head rejects without partial output");
  request = base;
  ++request.climate_head;
  reject(request, D5RouteClimateStatus::StaleClimateHead,
         "stale climate head rejects without partial output");
  request = base;
  request.maximum_forecast_age_ticks = 1U;
  reject(request, D5RouteClimateStatus::StaleForecast,
         "forecast age is pinned in Universe ticks");
  auto future_scheduled = scheduled;
  future_scheduled.forecast.issued_universe_tick = 108U;
  request = base;
  request.scheduled_event = &future_scheduled;
  reject(
      request, D5RouteClimateStatus::ForecastFromFuture,
      "a future-issued forecast cannot leak wall-clock or hidden future state");
  request = base;
  request.cancel_after_examined_effects = 0U;
  reject(request, D5RouteClimateStatus::Cancelled,
         "cancellation publishes no partial tactical proposal");
  request = base;
  request.execution.scalar_cpu_complete = false;
  request.execution.gpu_candidate_available = true;
  reject(request, D5RouteClimateStatus::InvalidExecution,
         "GPU-only route weather rejects without a scalar CPU result");

  auto mutated_authority = authority;
  ++mutated_authority.targets[0][0].target_id;
  D5RouteClimateProposal output{};
  expect(preview_d5_route_climate(mutated_authority, manifest, base, output)
                     .status == D5RouteClimateStatus::InvalidAuthority &&
             output == D5RouteClimateProposal{},
         "tampered topology target invalidates compact authority receipt");

  D5RouteClimateProposal preview{};
  expect(preview_d5_route_climate(authority, manifest, base, preview).status ==
             D5RouteClimateStatus::Ready,
         "baseline preview exists for commit negative control");
  ++preview.facts.options[0].effective_metrics.energy_cost;
  expect(revalidate_d5_route_climate_commit(authority, manifest, base, preview)
                 .status == D5RouteClimateStatus::StalePreview,
         "commit rejects tampered or stale preview facts");
}

void test_lethal_recovery_capacity_and_overflow_controls() {
  const auto authority = authority_fixture();

  {
    const auto manifest = manifest_for(authority, true);
    const auto active = event_for(manifest, 0U, 1000U, 90U, 130U, true);
    const auto scheduled = event_for(manifest, 1U, 2000U, 110U, 130U);
    auto request = request_for(authority, manifest, active, scheduled);
    D5RouteClimateProposal output{};
    expect(
        preview_d5_route_climate(authority, manifest, request, output).status ==
                D5RouteClimateStatus::InvalidWeatherEvent &&
            output == D5RouteClimateProposal{},
        "unforecast lethal weather rejects atomically during event admission "
        "revalidation");
  }
  {
    const auto manifest = manifest_for(authority, false, false);
    const auto active = event_for(manifest, 0U, 1000U, 90U, 130U);
    const auto scheduled = event_for(manifest, 1U, 2000U, 110U, 130U);
    auto request = request_for(authority, manifest, active, scheduled);
    D5RouteClimateProposal output{};
    expect(
        preview_d5_route_climate(authority, manifest, request, output).status ==
                D5RouteClimateStatus::BothRoutesInfeasible &&
            output == D5RouteClimateProposal{},
        "both infeasible routes reject when no visible matching recovery "
        "exists");
  }
  {
    const auto manifest = manifest_for(authority, false, true, true);
    const auto active = event_for(manifest, 0U, 1000U, 90U, 130U, false, true);
    const auto scheduled = event_for(manifest, 1U, 2000U, 110U, 130U);
    auto request = request_for(authority, manifest, active, scheduled);
    D5RouteClimateProposal output{};
    expect(
        preview_d5_route_climate(authority, manifest, request, output).status ==
                D5RouteClimateStatus::ArithmeticOverflow &&
            output == D5RouteClimateProposal{},
        "checked typed modification accumulation rejects overflow");
  }
  {
    const auto manifest = manifest_for(authority);
    const auto active = event_for(manifest, 0U, 1000U, 90U, 130U);
    const auto scheduled = event_for(manifest, 1U, 2000U, 110U, 130U);
    std::array<climate_contract::WeatherEvent, 5U> inherited{};
    auto request = request_for(authority, manifest, active, scheduled);
    request.inherited_active_events = inherited;
    D5RouteClimateProposal output{};
    expect(
        preview_d5_route_climate(authority, manifest, request, output).status ==
                D5RouteClimateStatus::CapacityExceeded &&
            output == D5RouteClimateProposal{},
        "more than four inherited climate events rejects before scanning");
  }
}

} // namespace

int main() {
  test_preview_commit_observation_and_execution_parity();
  test_heads_forecasts_authority_and_atomic_failure();
  test_lethal_recovery_capacity_and_overflow_controls();
  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "d5 route climate tests passed\n";
  return EXIT_SUCCESS;
}
