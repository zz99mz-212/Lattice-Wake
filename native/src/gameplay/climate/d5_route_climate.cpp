#include "gameplay/climate/d5_route_climate.hpp"

#include <limits>

namespace latticewake::gameplay::climate::d5_route {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint8_t kBothRoutes = UINT8_C(0x03);
constexpr std::uint8_t kAllModificationKinds = UINT8_C(0x3f);

class Digest final {
public:
  void u8(std::uint8_t value) noexcept {
    value_ ^= value;
    value_ *= kFnvPrime;
  }
  void boolean(bool value) noexcept { u8(value ? 1U : 0U); }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void i64(std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }
  [[nodiscard]] std::uint64_t value() const noexcept { return value_; }

private:
  std::uint64_t value_ = kFnvOffset;
};

void digest_metrics(Digest &digest,
                    const progression::RouteMetrics &value) noexcept {
  digest.u64(value.energy_cost);
  digest.u64(value.transit_ticks);
  digest.u64(value.cooldown_ticks);
  digest.u32(value.maximum_risk_basis_points);
  digest.u32(value.ordinary_steps);
  digest.u32(value.added_axis_steps);
}

void digest_modification(Digest &digest,
                         const D5RouteClimateModification &value) noexcept {
  digest.i64(value.energy_cost_units_delta);
  digest.i64(value.transit_ticks_delta);
  digest.i64(value.risk_basis_points_delta);
  digest.i64(value.visibility_distance_milliunits_delta);
  digest.i64(value.observation_distance_milliunits_delta);
  digest.i64(value.boss_warning_lead_ticks_delta);
}

std::uint64_t
authority_digest(const D5RouteClimateAuthority &authority) noexcept {
  Digest digest;
  digest.u32(authority.version);
  digest.u64(authority.policy_head);
  digest.u64(authority.campaign_head);
  digest.u64(authority.universe_head);
  digest.u64(authority.topology_head);
  digest.u64(authority.law_head);
  digest.u64(authority.universe_id);
  digest.u64(authority.world_id);
  digest.u64(authority.feasibility.deadline_transit_ticks);
  digest.u64(authority.feasibility.constrained_energy_budget);
  digest.u32(authority.feasibility.constrained_risk_budget_basis_points);
  for (std::size_t route = 0; route < kD5RouteCount; ++route) {
    digest.u64(authority.route_ids[route]);
    digest.u8(static_cast<std::uint8_t>(authority.tactics[route]));
    digest_metrics(digest, authority.base_metrics[route]);
    digest.u8(authority.target_counts[route]);
    for (std::size_t target = 0; target < authority.target_counts[route];
         ++target) {
      digest.u8(
          static_cast<std::uint8_t>(authority.targets[route][target].scope));
      digest.u64(authority.targets[route][target].target_id);
    }
  }
  return digest.value();
}

bool product_matches(const progression::MandatoryAxisPolicy &policy,
                     const progression::D5ProductContract &product) noexcept {
  if (product.version != 1U ||
      product.axis_meaning !=
          progression::D5AxisGameplayMeaning::CounterfoldPursuitPhase ||
      product.topology_authority !=
          progression::D5CutoverTopologyAuthority::MandatoryAxisPolicy ||
      product.axis_index != policy.added_axis_index ||
      product.axis_id != policy.added_axis_id ||
      product.ingress_coordinate != policy.added_axis_spawn_coordinate ||
      product.maximum_legal_step != 1 ||
      product.content_head != policy.heads.content_head) {
    return false;
  }
  const std::array expected_tactics{
      progression::D5RouteTactic::DeadlineBreach,
      progression::D5RouteTactic::GuardedApproach};
  for (std::size_t route = 0; route < kD5RouteCount; ++route) {
    if (product.routes[route].route_id != policy.routes[route].route_id ||
        product.routes[route].tactic != expected_tactics[route] ||
        product.routes[route].metrics !=
            policy.routes[route].expected_metrics) {
      return false;
    }
  }
  return true;
}

const climate_contract::WeatherEventTypeDefinition *
find_event_type(const climate_contract::ClimateManifest &manifest,
                std::uint64_t event_type_id) noexcept {
  for (std::size_t index = 0; index < manifest.event_type_count; ++index) {
    if (manifest.event_types[index].event_type_id == event_type_id)
      return &manifest.event_types[index];
  }
  return nullptr;
}

bool checked_add(std::int64_t left, std::int64_t right,
                 std::int64_t &output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right)) {
    return false;
  }
  output = left + right;
  return true;
}

bool checked_add_to(std::int64_t &target, std::int64_t value) noexcept {
  std::int64_t candidate = 0;
  if (!checked_add(target, value, candidate))
    return false;
  target = candidate;
  return true;
}

bool checked_apply_delta(std::uint64_t base, std::int64_t delta,
                         std::uint64_t &output) noexcept {
  if (delta >= 0) {
    const auto magnitude = static_cast<std::uint64_t>(delta);
    if (base > std::numeric_limits<std::uint64_t>::max() - magnitude)
      return false;
    output = base + magnitude;
    return true;
  }
  if (delta == std::numeric_limits<std::int64_t>::min())
    return false;
  const auto magnitude = static_cast<std::uint64_t>(-delta);
  if (base < magnitude)
    return false;
  output = base - magnitude;
  return true;
}

bool checked_apply_delta(std::uint32_t base, std::int64_t delta,
                         std::uint32_t &output) noexcept {
  std::uint64_t wide = 0;
  if (!checked_apply_delta(static_cast<std::uint64_t>(base), delta, wide) ||
      wide > std::numeric_limits<std::uint32_t>::max()) {
    return false;
  }
  output = static_cast<std::uint32_t>(wide);
  return true;
}

bool permille_ticks_delta(std::uint64_t ticks, std::int64_t permille,
                          std::int64_t &output) noexcept {
  if (permille == std::numeric_limits<std::int64_t>::min())
    return false;
  const bool negative = permille < 0;
  const auto magnitude =
      static_cast<std::uint64_t>(negative ? -permille : permille);
  const auto whole = ticks / 1000U;
  const auto remainder = ticks % 1000U;
  const auto limit =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  if (magnitude != 0U && whole > limit / magnitude)
    return false;
  std::uint64_t scaled = whole * magnitude;
  if (magnitude != 0U &&
      remainder > std::numeric_limits<std::uint64_t>::max() / magnitude) {
    return false;
  }
  const auto fractional = (remainder * magnitude) / 1000U;
  if (scaled > limit - fractional)
    return false;
  scaled += fractional;
  output = negative ? -static_cast<std::int64_t>(scaled)
                    : static_cast<std::int64_t>(scaled);
  return true;
}

std::uint64_t expected_unit(climate_contract::WeatherEffectKind kind) noexcept {
  using EffectKind = climate_contract::WeatherEffectKind;
  using Unit = climate_contract::EffectUnit;
  switch (kind) {
  case EffectKind::TopologyRouteCost:
    return static_cast<std::uint64_t>(Unit::RouteCostUnits);
  case EffectKind::TraversalFriction:
    return static_cast<std::uint64_t>(Unit::PermilleDelta);
  case EffectKind::PortalRisk:
    return static_cast<std::uint64_t>(Unit::RiskBasisPoints);
  case EffectKind::VisibilityRange:
    return static_cast<std::uint64_t>(Unit::DistanceMilliunits);
  case EffectKind::AiObservationVisibility:
    return static_cast<std::uint64_t>(Unit::ObservationDistanceMilliunits);
  case EffectKind::BossWarningLead:
    return static_cast<std::uint64_t>(Unit::UniverseTickDelta);
  default:
    return 0;
  }
}

std::uint8_t
modification_kind_bit(climate_contract::WeatherEffectKind kind) noexcept {
  using EffectKind = climate_contract::WeatherEffectKind;
  switch (kind) {
  case EffectKind::TopologyRouteCost:
    return UINT8_C(1) << 0U;
  case EffectKind::TraversalFriction:
    return UINT8_C(1) << 1U;
  case EffectKind::PortalRisk:
    return UINT8_C(1) << 2U;
  case EffectKind::VisibilityRange:
    return UINT8_C(1) << 3U;
  case EffectKind::AiObservationVisibility:
    return UINT8_C(1) << 4U;
  case EffectKind::BossWarningLead:
    return UINT8_C(1) << 5U;
  default:
    return 0U;
  }
}

std::uint8_t
route_mask_for(const D5RouteClimateAuthority &authority,
               const climate_contract::WeatherEvent &event,
               const climate_contract::EffectDefinition &definition) noexcept {
  if (definition.target_scope == climate_contract::EffectTargetScope::Zone)
    return definition.target_id == event.zone_id ? kBothRoutes : 0U;
  if (definition.target_scope == climate_contract::EffectTargetScope::Boss &&
      definition.kind == climate_contract::WeatherEffectKind::BossWarningLead &&
      definition.target_id != 0U) {
    return kBothRoutes;
  }
  if (definition.target_scope !=
          climate_contract::EffectTargetScope::TopologyEdge &&
      definition.target_scope !=
          climate_contract::EffectTargetScope::TopologySeam) {
    return 0U;
  }
  std::uint8_t mask = 0U;
  for (std::size_t route = 0; route < kD5RouteCount; ++route) {
    for (std::size_t target = 0; target < authority.target_counts[route];
         ++target) {
      if (authority.targets[route][target].scope == definition.target_scope &&
          authority.targets[route][target].target_id == definition.target_id) {
        mask |= static_cast<std::uint8_t>(UINT8_C(1) << route);
        break;
      }
    }
  }
  return mask;
}

bool add_effect(D5RouteClimateModification &target,
                climate_contract::WeatherEffectKind kind, std::int64_t value,
                std::uint64_t base_transit_ticks) noexcept {
  using EffectKind = climate_contract::WeatherEffectKind;
  switch (kind) {
  case EffectKind::TopologyRouteCost:
    return checked_add_to(target.energy_cost_units_delta, value);
  case EffectKind::TraversalFriction: {
    std::int64_t tick_delta = 0;
    return permille_ticks_delta(base_transit_ticks, value, tick_delta) &&
           checked_add_to(target.transit_ticks_delta, tick_delta);
  }
  case EffectKind::PortalRisk:
    return checked_add_to(target.risk_basis_points_delta, value);
  case EffectKind::VisibilityRange:
    return checked_add_to(target.visibility_distance_milliunits_delta, value);
  case EffectKind::AiObservationVisibility:
    return checked_add_to(target.observation_distance_milliunits_delta, value);
  case EffectKind::BossWarningLead:
    return checked_add_to(target.boss_warning_lead_ticks_delta, value);
  default:
    return false;
  }
}

bool event_is_lethal(
    const climate_contract::WeatherEventTypeDefinition &type) noexcept {
  return type.severity == climate_contract::HazardSeverity::Lethal;
}

bool forecast_is_current(
    const climate_contract::WeatherEvent &event,
    const climate_contract::WeatherEventTypeDefinition &type,
    const D5RouteClimateRequest &request,
    D5RouteClimateStatus &status) noexcept {
  if (event.forecast.issued_universe_tick > request.universe_tick) {
    status = D5RouteClimateStatus::ForecastFromFuture;
    return false;
  }
  if (request.universe_tick - event.forecast.issued_universe_tick >
      request.maximum_forecast_age_ticks) {
    status = D5RouteClimateStatus::StaleForecast;
    return false;
  }
  if (event_is_lethal(type) &&
      event.forecast.issued_universe_tick >= event.start_universe_tick) {
    status = D5RouteClimateStatus::UnforecastLethalEvent;
    return false;
  }
  return true;
}

bool route_feasible(const progression::FeasibilityContract &contract,
                    D5RouteClimateTactic tactic,
                    const progression::RouteMetrics &metrics) noexcept {
  if (tactic == D5RouteClimateTactic::DeadlineBreach)
    return metrics.transit_ticks <= contract.deadline_transit_ticks;
  return metrics.energy_cost <= contract.constrained_energy_budget &&
         metrics.maximum_risk_basis_points <=
             contract.constrained_risk_budget_basis_points;
}

bool apply_metric_modification(const progression::RouteMetrics &base,
                               const D5RouteClimateModification &modification,
                               progression::RouteMetrics &output) noexcept {
  output = base;
  return checked_apply_delta(base.energy_cost,
                             modification.energy_cost_units_delta,
                             output.energy_cost) &&
         checked_apply_delta(base.transit_ticks,
                             modification.transit_ticks_delta,
                             output.transit_ticks) &&
         checked_apply_delta(base.maximum_risk_basis_points,
                             modification.risk_basis_points_delta,
                             output.maximum_risk_basis_points);
}

bool target_matches_route(const D5RouteClimateAuthority &authority,
                          std::size_t route,
                          climate_contract::TopologyTargetKind kind,
                          std::uint64_t target_id) noexcept {
  climate_contract::EffectTargetScope scope =
      static_cast<climate_contract::EffectTargetScope>(0);
  if (kind == climate_contract::TopologyTargetKind::Edge)
    scope = climate_contract::EffectTargetScope::TopologyEdge;
  else if (kind == climate_contract::TopologyTargetKind::Seam)
    scope = climate_contract::EffectTargetScope::TopologySeam;
  else
    return false;
  for (std::size_t index = 0; index < authority.target_counts[route]; ++index) {
    if (authority.targets[route][index].scope == scope &&
        authority.targets[route][index].target_id == target_id) {
      return true;
    }
  }
  return false;
}

void digest_disclosure(Digest &digest,
                       const D5RouteClimateEventDisclosure &value) noexcept {
  digest.u64(value.event_id);
  digest.u64(value.event_digest);
  digest.u64(value.season_id);
  digest.u64(value.zone_id);
  digest.u64(value.start_universe_tick);
  digest.u64(value.end_universe_tick);
  digest.u64(value.forecast_issued_universe_tick);
  digest.u64(value.forecast_age_ticks);
  digest.u32(value.forecast_confidence_basis_points);
  digest.u8(static_cast<std::uint8_t>(value.severity));
  digest.u8(value.affected_route_mask);
  digest.u8(value.effect_count);
  for (const auto &modification : value.route_modifications)
    digest_modification(digest, modification);
}

std::uint64_t facts_digest(const D5RouteClimateFacts &facts) noexcept {
  Digest digest;
  digest.u64(facts.pins.policy_head);
  digest.u64(facts.pins.campaign_head);
  digest.u64(facts.pins.climate_head);
  digest.u64(facts.pins.climate_generation);
  digest.u64(facts.pins.universe_tick);
  digest.u64(facts.pins.maximum_forecast_age_ticks);
  digest.u64(facts.pins.forecast_model_id);
  digest.u8(static_cast<std::uint8_t>(facts.season.status));
  digest.u64(facts.season.season_id);
  digest.u64(facts.season.phase_numerator);
  digest.u64(facts.season.phase_denominator);
  digest.u64(facts.season.next_season_id);
  digest.u64(facts.season.next_transition_phase_numerator);
  digest_disclosure(digest, facts.active);
  digest_disclosure(digest, facts.scheduled);
  digest.u64(static_cast<std::uint64_t>(facts.inherited_event_count));
  for (std::size_t index = 0; index < facts.inherited_event_count; ++index) {
    digest.u64(facts.inherited_event_ids[index]);
    digest.u64(facts.inherited_event_digests[index]);
  }
  for (const auto &option : facts.options) {
    digest.u64(option.route_id);
    digest.u8(static_cast<std::uint8_t>(option.tactic));
    digest_metrics(digest, option.base_metrics);
    digest_metrics(digest, option.weather_metrics);
    digest_metrics(digest, option.effective_metrics);
    digest_modification(digest, option.modification);
    digest.boolean(option.changed_by_active_weather);
    digest.boolean(option.feasible_without_recovery);
    digest.boolean(option.feasible);
    digest.boolean(option.recovery_applied);
    digest.u64(option.recovery_rule_id);
  }
  return digest.value();
}

std::uint64_t proposal_digest(const D5RouteClimateProposal &proposal) noexcept {
  Digest digest;
  digest.u32(proposal.version);
  digest.u64(proposal.facts.facts_digest);
  return digest.value();
}

struct EventApplication final {
  D5RouteClimateEventDisclosure disclosure{};
  std::uint8_t modification_kinds = 0;
};

bool apply_event(
    const D5RouteClimateAuthority &authority,
    const climate_contract::ClimateManifest &manifest,
    const D5RouteClimateRequest &request,
    const climate_contract::WeatherEvent &event,
    std::array<D5RouteClimateModification, kD5RouteCount> *aggregate,
    D5RouteClimateReceipt &receipt, EventApplication &result) noexcept {
  const auto *type = find_event_type(manifest, event.event_type_id);
  if (type == nullptr)
    return false;
  result.disclosure = {
      .event_id = event.event_id,
      .event_digest = climate_contract::compute_weather_event_digest(event),
      .season_id = event.season_id,
      .zone_id = event.zone_id,
      .start_universe_tick = event.start_universe_tick,
      .end_universe_tick = event.end_universe_tick,
      .forecast_issued_universe_tick = event.forecast.issued_universe_tick,
      .forecast_age_ticks =
          request.universe_tick - event.forecast.issued_universe_tick,
      .forecast_confidence_basis_points =
          event.forecast.confidence_basis_points,
      .severity = type->severity,
      .effect_count = static_cast<std::uint8_t>(event.effect_count),
  };
  for (std::size_t effect = 0; effect < event.effect_count; ++effect) {
    if (receipt.examined_effects >= request.cancel_after_examined_effects) {
      receipt.status = D5RouteClimateStatus::Cancelled;
      return false;
    }
    ++receipt.examined_effects;
    const auto &definition = type->effects[effect];
    const auto &value = event.effects[effect];
    const auto unit = expected_unit(definition.kind);
    if (unit == 0U || value.unit_id != unit || definition.unit_id != unit ||
        !definition.disclosed_to_player ||
        definition.combination_law !=
            climate_contract::EffectCombinationLaw::AddChecked) {
      receipt.status = D5RouteClimateStatus::UnsupportedRouteEffect;
      return false;
    }
    const auto route_mask = route_mask_for(authority, event, definition);
    if (route_mask == 0U) {
      receipt.status = D5RouteClimateStatus::UnsupportedRouteEffect;
      return false;
    }
    result.modification_kinds |= modification_kind_bit(definition.kind);
    for (std::size_t route = 0; route < kD5RouteCount; ++route) {
      if ((route_mask & static_cast<std::uint8_t>(UINT8_C(1) << route)) == 0U)
        continue;
      if (!add_effect(result.disclosure.route_modifications[route],
                      definition.kind, value.value,
                      authority.base_metrics[route].transit_ticks)) {
        receipt.status = D5RouteClimateStatus::ArithmeticOverflow;
        return false;
      }
      if (aggregate != nullptr &&
          !add_effect((*aggregate)[route], definition.kind, value.value,
                      authority.base_metrics[route].transit_ticks)) {
        receipt.status = D5RouteClimateStatus::ArithmeticOverflow;
        return false;
      }
      ++receipt.applied_route_effects;
    }
    if (value.value != 0)
      result.disclosure.affected_route_mask |= route_mask;
  }
  return true;
}

} // namespace

D5RouteClimateAuthorityStatus admit_d5_route_climate_authority(
    const progression::MandatoryAxisPolicy &policy,
    const progression::MandatoryAxisAdmission &admission,
    const progression::D5ProductContract &product, std::uint64_t campaign_head,
    D5RouteClimateAuthority &output) noexcept {
  output = {};
  if (campaign_head == 0U)
    return D5RouteClimateAuthorityStatus::InvalidCampaignHead;
  if (!progression::mandatory_axis_admission_matches(admission, policy))
    return D5RouteClimateAuthorityStatus::InvalidPolicyAdmission;
  if (!product_matches(policy, product))
    return D5RouteClimateAuthorityStatus::InvalidProductContract;

  D5RouteClimateAuthority candidate{
      .version = kD5RouteClimateContractVersion,
      .policy_head = policy.policy_digest,
      .campaign_head = campaign_head,
      .universe_head = policy.heads.universe_head,
      .topology_head = policy.heads.topology_head,
      .law_head = policy.heads.law_head,
      .universe_id = policy.successor_schema.universe_id,
      .world_id = policy.successor_schema.world_id,
      .feasibility = policy.feasibility,
  };
  for (std::size_t route = 0; route < kD5RouteCount; ++route) {
    const auto &witness = policy.routes[route];
    if (witness.step_count == 0U ||
        witness.step_count > progression::kMaximumRouteSteps)
      return D5RouteClimateAuthorityStatus::CapacityExceeded;
    candidate.route_ids[route] = witness.route_id;
    candidate.tactics[route] = route == 0U
                                   ? D5RouteClimateTactic::DeadlineBreach
                                   : D5RouteClimateTactic::GuardedApproach;
    candidate.base_metrics[route] = witness.expected_metrics;
    candidate.target_counts[route] = witness.step_count;
    for (std::size_t step = 0; step < witness.step_count; ++step) {
      candidate.targets[route][step] = {
          .scope = witness.steps[step].kind ==
                           progression::RouteStepKind::OrdinaryEdge
                       ? climate_contract::EffectTargetScope::TopologyEdge
                       : climate_contract::EffectTargetScope::TopologySeam,
          .target_id = witness.steps[step].transition_id,
      };
    }
  }
  candidate.authority_digest = authority_digest(candidate);
  if (candidate.authority_digest == 0U)
    return D5RouteClimateAuthorityStatus::InvalidPolicyAdmission;
  output = candidate;
  return D5RouteClimateAuthorityStatus::Admitted;
}

bool d5_route_climate_authority_matches(
    const D5RouteClimateAuthority &authority) noexcept {
  if (authority.version != kD5RouteClimateContractVersion ||
      authority.policy_head == 0U || authority.campaign_head == 0U ||
      authority.universe_head == 0U || authority.topology_head == 0U ||
      authority.law_head == 0U || authority.universe_id == 0U ||
      authority.world_id == 0U || authority.authority_digest == 0U ||
      authority.route_ids[0] == 0U || authority.route_ids[1] == 0U ||
      authority.route_ids[0] == authority.route_ids[1] ||
      authority.tactics[0] != D5RouteClimateTactic::DeadlineBreach ||
      authority.tactics[1] != D5RouteClimateTactic::GuardedApproach) {
    return false;
  }
  for (std::size_t route = 0; route < kD5RouteCount; ++route) {
    if (authority.target_counts[route] == 0U ||
        authority.target_counts[route] > progression::kMaximumRouteSteps)
      return false;
  }
  return authority.authority_digest == authority_digest(authority);
}

D5RouteClimateReceipt
preview_d5_route_climate(const D5RouteClimateAuthority &authority,
                         const climate_contract::ClimateManifest &manifest,
                         const D5RouteClimateRequest &request,
                         D5RouteClimateProposal &output) noexcept {
  output = {};
  D5RouteClimateReceipt receipt{};
  const auto fail = [&output, &receipt](D5RouteClimateStatus status) noexcept {
    output = {};
    receipt.status = status;
    receipt.proposal_digest = 0U;
  };
  if (!d5_route_climate_authority_matches(authority)) {
    fail(D5RouteClimateStatus::InvalidAuthority);
    return receipt;
  }
  if (request.policy_head != authority.policy_head) {
    fail(D5RouteClimateStatus::StalePolicyHead);
    return receipt;
  }
  if (request.campaign_head != authority.campaign_head) {
    fail(D5RouteClimateStatus::StaleCampaignHead);
    return receipt;
  }
  if (manifest.schema_version !=
      climate_contract::kClimateManifestSchemaVersionV2) {
    fail(D5RouteClimateStatus::UnsupportedManifest);
    return receipt;
  }
  if (request.climate_head != manifest.canonical_digest) {
    fail(D5RouteClimateStatus::StaleClimateHead);
    return receipt;
  }
  if (manifest.universe_id != authority.universe_id ||
      manifest.world_id != authority.world_id ||
      manifest.topology_head != authority.topology_head ||
      manifest.universe_law_head != authority.law_head ||
      climate_contract::validate_climate_context(manifest,
                                                 request.climate_context) !=
          climate_contract::ContextStatus::Valid) {
    fail(D5RouteClimateStatus::InvalidClimateContext);
    return receipt;
  }
  if (request.universe_tick == std::numeric_limits<std::uint64_t>::max()) {
    fail(D5RouteClimateStatus::InvalidUniverseTick);
    return receipt;
  }
  if (!request.execution.scalar_cpu_complete ||
      (request.execution.logical_partition_count != 1U &&
       request.execution.logical_partition_count != 2U &&
       request.execution.logical_partition_count != 4U) ||
      (request.execution.fidelity != D5RouteClimateFidelity::Safe &&
       request.execution.fidelity != D5RouteClimateFidelity::Consumer &&
       request.execution.fidelity != D5RouteClimateFidelity::Prosumer)) {
    fail(D5RouteClimateStatus::InvalidExecution);
    return receipt;
  }
  receipt.logical_partition_count = request.execution.logical_partition_count;
  receipt.scalar_cpu_complete = true;
  if (request.active_event == nullptr || request.scheduled_event == nullptr) {
    fail(D5RouteClimateStatus::MissingEvent);
    return receipt;
  }
  if (request.inherited_active_events.size() >
      kMaximumInheritedRouteClimateEvents) {
    fail(D5RouteClimateStatus::CapacityExceeded);
    return receipt;
  }

  if (request.active_event->effect_count > kMaximumRouteClimateEffects ||
      request.scheduled_event->effect_count > kMaximumRouteClimateEffects ||
      request.inherited_active_events.size() + 1U >
          manifest.resident_budget.maximum_active_events) {
    fail(D5RouteClimateStatus::CapacityExceeded);
    return receipt;
  }
  std::size_t total_effects = request.active_event->effect_count;
  if (total_effects >
      kMaximumRouteClimateEffects - request.scheduled_event->effect_count) {
    fail(D5RouteClimateStatus::CapacityExceeded);
    return receipt;
  }
  total_effects += request.scheduled_event->effect_count;
  for (const auto &event : request.inherited_active_events) {
    if (event.effect_count > kMaximumRouteClimateEffects) {
      fail(D5RouteClimateStatus::CapacityExceeded);
      return receipt;
    }
    if (total_effects > kMaximumRouteClimateEffects - event.effect_count) {
      fail(D5RouteClimateStatus::CapacityExceeded);
      return receipt;
    }
    total_effects += event.effect_count;
  }

  const auto validate_event = [&](const climate_contract::WeatherEvent &event,
                                  D5RouteClimateStatus phase_status,
                                  bool active) noexcept -> bool {
    ++receipt.examined_events;
    receipt.weather_status = climate_contract::validate_weather_event(
        manifest, request.climate_context, event);
    if (receipt.weather_status != climate_contract::WeatherEventStatus::Valid) {
      receipt.status = D5RouteClimateStatus::InvalidWeatherEvent;
      return false;
    }
    const bool phase_matches =
        active ? event.start_universe_tick <= request.universe_tick &&
                     request.universe_tick < event.end_universe_tick
               : request.universe_tick < event.start_universe_tick;
    if (!phase_matches) {
      receipt.status = phase_status;
      return false;
    }
    const auto *type = find_event_type(manifest, event.event_type_id);
    if (type == nullptr ||
        !forecast_is_current(event, *type, request, receipt.status)) {
      if (type == nullptr)
        receipt.status = D5RouteClimateStatus::InvalidWeatherEvent;
      return false;
    }
    return true;
  };

  if (request.active_event->event_id == request.scheduled_event->event_id) {
    fail(D5RouteClimateStatus::DuplicateEvent);
    return receipt;
  }
  if (!validate_event(*request.active_event,
                      D5RouteClimateStatus::ActivePhaseMismatch, true) ||
      !validate_event(*request.scheduled_event,
                      D5RouteClimateStatus::ScheduledPhaseMismatch, false)) {
    const auto status = receipt.status;
    fail(status);
    return receipt;
  }
  std::uint64_t previous_inherited_id = 0U;
  for (const auto &event : request.inherited_active_events) {
    if (event.event_id == request.active_event->event_id ||
        event.event_id == request.scheduled_event->event_id ||
        (previous_inherited_id != 0U &&
         event.event_id <= previous_inherited_id)) {
      fail(D5RouteClimateStatus::DuplicateEvent);
      return receipt;
    }
    previous_inherited_id = event.event_id;
    if (!validate_event(event, D5RouteClimateStatus::InheritedPhaseMismatch,
                        true)) {
      const auto status = receipt.status;
      fail(status);
      return receipt;
    }
  }

  D5RouteClimateProposal candidate{};
  candidate.version = kD5RouteClimateContractVersion;
  candidate.facts.pins = {
      .policy_head = authority.policy_head,
      .campaign_head = authority.campaign_head,
      .climate_head = manifest.canonical_digest,
      .climate_generation = manifest.generation,
      .universe_tick = request.universe_tick,
      .maximum_forecast_age_ticks = request.maximum_forecast_age_ticks,
      .forecast_model_id = manifest.forecast_model_id,
  };
  candidate.facts.season =
      climate_contract::season_phase_at(manifest, request.universe_tick);

  std::array<D5RouteClimateModification, kD5RouteCount> active_modifications{};
  EventApplication active_application{};
  if (!apply_event(authority, manifest, request, *request.active_event,
                   &active_modifications, receipt, active_application)) {
    const auto status = receipt.status == D5RouteClimateStatus::InvalidAuthority
                            ? D5RouteClimateStatus::InvalidWeatherEvent
                            : receipt.status;
    fail(status);
    return receipt;
  }
  candidate.facts.active = active_application.disclosure;
  std::uint8_t active_kinds = active_application.modification_kinds;

  EventApplication scheduled_application{};
  if (!apply_event(authority, manifest, request, *request.scheduled_event,
                   nullptr, receipt, scheduled_application)) {
    const auto status = receipt.status == D5RouteClimateStatus::InvalidAuthority
                            ? D5RouteClimateStatus::InvalidWeatherEvent
                            : receipt.status;
    fail(status);
    return receipt;
  }
  candidate.facts.scheduled = scheduled_application.disclosure;
  if (candidate.facts.scheduled.affected_route_mask == 0U) {
    fail(D5RouteClimateStatus::ScheduledWeatherDoesNotAffectRoute);
    return receipt;
  }

  candidate.facts.inherited_event_count =
      request.inherited_active_events.size();
  std::size_t inherited_index = 0;
  for (const auto &event : request.inherited_active_events) {
    EventApplication inherited_application{};
    if (!apply_event(authority, manifest, request, event, &active_modifications,
                     receipt, inherited_application)) {
      const auto status =
          receipt.status == D5RouteClimateStatus::InvalidAuthority
              ? D5RouteClimateStatus::InvalidWeatherEvent
              : receipt.status;
      fail(status);
      return receipt;
    }
    active_kinds |= inherited_application.modification_kinds;
    candidate.facts.inherited_event_ids[inherited_index] = event.event_id;
    candidate.facts.inherited_event_digests[inherited_index] =
        climate_contract::compute_weather_event_digest(event);
    ++inherited_index;
  }
  if (active_kinds != kAllModificationKinds) {
    fail(D5RouteClimateStatus::UnsupportedRouteEffect);
    return receipt;
  }

  bool any_feasible = false;
  for (std::size_t route = 0; route < kD5RouteCount; ++route) {
    auto &option = candidate.facts.options[route];
    option.route_id = authority.route_ids[route];
    option.tactic = authority.tactics[route];
    option.base_metrics = authority.base_metrics[route];
    option.modification = active_modifications[route];
    if (!apply_metric_modification(option.base_metrics, option.modification,
                                   option.weather_metrics)) {
      fail(D5RouteClimateStatus::ArithmeticOverflow);
      return receipt;
    }
    option.effective_metrics = option.weather_metrics;
    option.changed_by_active_weather =
        option.weather_metrics != option.base_metrics;
    option.feasible_without_recovery = route_feasible(
        authority.feasibility, option.tactic, option.weather_metrics);
    option.feasible = option.feasible_without_recovery;
    any_feasible = any_feasible || option.feasible;
  }
  if (!candidate.facts.options[0].changed_by_active_weather ||
      !candidate.facts.options[1].changed_by_active_weather ||
      candidate.facts.active.affected_route_mask != kBothRoutes) {
    fail(D5RouteClimateStatus::ActiveWeatherDoesNotChangeBothRoutes);
    return receipt;
  }

  if (!any_feasible) {
    const auto try_recovery =
        [&](const climate_contract::WeatherEvent &event) noexcept -> bool {
      const auto *type = find_event_type(manifest, event.event_type_id);
      if (type == nullptr || type->recovery_route_rule_id == 0U)
        return false;
      for (std::size_t route = 0; route < kD5RouteCount; ++route) {
        if (!target_matches_route(authority, route,
                                  type->recovery_route_target_kind,
                                  type->recovery_route_target_id) ||
            !route_feasible(authority.feasibility, authority.tactics[route],
                            authority.base_metrics[route])) {
          continue;
        }
        auto &option = candidate.facts.options[route];
        option.effective_metrics = option.base_metrics;
        option.feasible = true;
        option.recovery_applied = true;
        option.recovery_rule_id = type->recovery_route_rule_id;
        receipt.recovery_applied = true;
        return true;
      }
      return false;
    };
    bool recovered = try_recovery(*request.active_event);
    for (const auto &event : request.inherited_active_events) {
      if (!recovered)
        recovered = try_recovery(event);
    }
    if (!recovered) {
      fail(D5RouteClimateStatus::BothRoutesInfeasible);
      return receipt;
    }
  }

  const auto &left = candidate.facts.options[0];
  const auto &right = candidate.facts.options[1];
  if (left.route_id == right.route_id || left.tactic == right.tactic ||
      (left.effective_metrics == right.effective_metrics &&
       left.modification == right.modification)) {
    fail(D5RouteClimateStatus::TacticsNotDistinct);
    return receipt;
  }
  candidate.facts.facts_digest = facts_digest(candidate.facts);
  candidate.proposal_digest = proposal_digest(candidate);
  if (candidate.facts.facts_digest == 0U || candidate.proposal_digest == 0U) {
    fail(D5RouteClimateStatus::ArithmeticOverflow);
    return receipt;
  }
  output = candidate;
  receipt.status = D5RouteClimateStatus::Ready;
  receipt.proposal_digest = candidate.proposal_digest;
  return receipt;
}

D5RouteClimateReceipt revalidate_d5_route_climate_commit(
    const D5RouteClimateAuthority &authority,
    const climate_contract::ClimateManifest &manifest,
    const D5RouteClimateRequest &request,
    const D5RouteClimateProposal &preview) noexcept {
  D5RouteClimateProposal candidate{};
  auto receipt =
      preview_d5_route_climate(authority, manifest, request, candidate);
  if (receipt.status != D5RouteClimateStatus::Ready)
    return receipt;
  if (preview.version != kD5RouteClimateContractVersion ||
      preview.facts.facts_digest != facts_digest(preview.facts) ||
      preview.proposal_digest != proposal_digest(preview) ||
      preview != candidate) {
    receipt.status = D5RouteClimateStatus::StalePreview;
    receipt.proposal_digest = 0U;
  }
  return receipt;
}

D5RouteClimateFacts
observe_d5_route_climate(const D5RouteClimateProposal &proposal,
                         D5RouteClimateObserver observer) noexcept {
  (void)observer;
  return proposal.facts;
}

} // namespace latticewake::gameplay::climate::d5_route
