#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "universe/climate/climate_manifest.hpp"
#include "universe/progression/d5_fixture.hpp"

// D5-BG-003 is a pure tactical consumer.  The mandatory-axis policy remains
// topology authority and the admitted climate manifest/events remain weather
// authority.  This seam emits previews and commit receipts only; it has no
// canonical state, topology, seam, clock, renderer, AI, or device write path.
namespace latticewake::gameplay::climate::d5_route {

namespace climate_contract = latticewake::universe::climate;
namespace progression = latticewake::universe::progression;

constexpr std::uint32_t kD5RouteClimateContractVersion = 1U;
constexpr std::size_t kD5RouteCount = progression::kMandatoryRouteCount;
constexpr std::size_t kMaximumInheritedRouteClimateEvents = 4U;
constexpr std::size_t kMaximumRouteClimateEffects = 8U;
constexpr std::size_t kMaximumRouteClimateScratchBytes = 128U * 1024U;

enum class D5RouteClimateTactic : std::uint8_t {
  DeadlineBreach = 1,
  GuardedApproach,
};

enum class D5RouteClimateObserver : std::uint8_t { Player = 1, Ai };

enum class D5RouteClimateFidelity : std::uint8_t {
  Safe = 1,
  Consumer,
  Prosumer,
};

struct D5RouteClimateTarget final {
  climate_contract::EffectTargetScope scope =
      static_cast<climate_contract::EffectTargetScope>(0);
  std::uint64_t target_id = 0;

  friend constexpr bool operator==(const D5RouteClimateTarget &,
                                   const D5RouteClimateTarget &) = default;
};

// Cold-path receipt distilled from a fully revalidated DIM-005A admission and
// its D5 product contract.  Hot-path route previews consume this compact,
// immutable receipt instead of rescanning or copying topology.
struct D5RouteClimateAuthority final {
  std::uint32_t version = 0;
  std::uint64_t policy_head = 0;
  std::uint64_t campaign_head = 0;
  std::uint64_t universe_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  progression::FeasibilityContract feasibility{};
  std::array<std::uint64_t, kD5RouteCount> route_ids{};
  std::array<D5RouteClimateTactic, kD5RouteCount> tactics{};
  std::array<progression::RouteMetrics, kD5RouteCount> base_metrics{};
  std::array<std::uint8_t, kD5RouteCount> target_counts{};
  std::array<std::array<D5RouteClimateTarget, progression::kMaximumRouteSteps>,
             kD5RouteCount>
      targets{};
  std::uint64_t authority_digest = 0;
};

enum class D5RouteClimateAuthorityStatus : std::uint8_t {
  Admitted = 0,
  InvalidCampaignHead,
  InvalidPolicyAdmission,
  InvalidProductContract,
  CapacityExceeded,
};

// O(policy admission) cold path. Failure clears `output` atomically.
[[nodiscard]] D5RouteClimateAuthorityStatus admit_d5_route_climate_authority(
    const progression::MandatoryAxisPolicy &policy,
    const progression::MandatoryAxisAdmission &admission,
    const progression::D5ProductContract &product, std::uint64_t campaign_head,
    D5RouteClimateAuthority &output) noexcept;

[[nodiscard]] bool d5_route_climate_authority_matches(
    const D5RouteClimateAuthority &authority) noexcept;

struct D5RouteClimateExecution final {
  bool scalar_cpu_complete = true;
  bool gpu_candidate_available = false;
  std::uint8_t logical_partition_count = 1U;
  D5RouteClimateFidelity fidelity = D5RouteClimateFidelity::Safe;
};

struct D5RouteClimateRequest final {
  std::uint64_t policy_head = 0;
  std::uint64_t campaign_head = 0;
  std::uint64_t climate_head = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t maximum_forecast_age_ticks = 0;
  climate_contract::ClimateApplicationContext climate_context{};
  const climate_contract::WeatherEvent *active_event = nullptr;
  const climate_contract::WeatherEvent *scheduled_event = nullptr;
  std::span<const climate_contract::WeatherEvent> inherited_active_events{};
  // Checked before each effect. UINT64_MAX disables cancellation.
  std::uint64_t cancel_after_examined_effects = UINT64_MAX;
  D5RouteClimateExecution execution{};
};

// Signed, unit-normalized deltas disclosed identically to player and AI.
// TraversalFriction is converted from permille to exact integral tick delta
// against each route's base metric using checked arithmetic.
struct D5RouteClimateModification final {
  std::int64_t energy_cost_units_delta = 0;
  std::int64_t transit_ticks_delta = 0;
  std::int64_t risk_basis_points_delta = 0;
  std::int64_t visibility_distance_milliunits_delta = 0;
  std::int64_t observation_distance_milliunits_delta = 0;
  std::int64_t boss_warning_lead_ticks_delta = 0;

  friend constexpr bool
  operator==(const D5RouteClimateModification &,
             const D5RouteClimateModification &) = default;
};

struct D5RouteClimateOption final {
  std::uint64_t route_id = 0;
  D5RouteClimateTactic tactic = D5RouteClimateTactic::DeadlineBreach;
  progression::RouteMetrics base_metrics{};
  progression::RouteMetrics weather_metrics{};
  progression::RouteMetrics effective_metrics{};
  D5RouteClimateModification modification{};
  bool changed_by_active_weather = false;
  bool feasible_without_recovery = false;
  bool feasible = false;
  bool recovery_applied = false;
  std::uint64_t recovery_rule_id = 0;

  friend constexpr bool operator==(const D5RouteClimateOption &,
                                   const D5RouteClimateOption &) = default;
};

struct D5RouteClimateEventDisclosure final {
  std::uint64_t event_id = 0;
  std::uint64_t event_digest = 0;
  std::uint64_t season_id = 0;
  std::uint64_t zone_id = 0;
  std::uint64_t start_universe_tick = 0;
  std::uint64_t end_universe_tick = 0;
  std::uint64_t forecast_issued_universe_tick = 0;
  std::uint64_t forecast_age_ticks = 0;
  std::uint32_t forecast_confidence_basis_points = 0;
  climate_contract::HazardSeverity severity =
      climate_contract::HazardSeverity::Advisory;
  std::uint8_t affected_route_mask = 0;
  std::uint8_t effect_count = 0;
  std::array<D5RouteClimateModification, kD5RouteCount> route_modifications{};

  friend constexpr bool
  operator==(const D5RouteClimateEventDisclosure &,
             const D5RouteClimateEventDisclosure &) = default;
};

struct D5RouteClimatePins final {
  std::uint64_t policy_head = 0;
  std::uint64_t campaign_head = 0;
  std::uint64_t climate_head = 0;
  std::uint64_t climate_generation = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t maximum_forecast_age_ticks = 0;
  std::uint64_t forecast_model_id = 0;

  friend constexpr bool operator==(const D5RouteClimatePins &,
                                   const D5RouteClimatePins &) = default;
};

struct D5RouteClimateFacts final {
  D5RouteClimatePins pins{};
  climate_contract::SeasonPhase season{};
  D5RouteClimateEventDisclosure active{};
  D5RouteClimateEventDisclosure scheduled{};
  std::size_t inherited_event_count = 0;
  std::array<std::uint64_t, kMaximumInheritedRouteClimateEvents>
      inherited_event_ids{};
  std::array<std::uint64_t, kMaximumInheritedRouteClimateEvents>
      inherited_event_digests{};
  std::array<D5RouteClimateOption, kD5RouteCount> options{};
  std::uint64_t facts_digest = 0;

  friend constexpr bool operator==(const D5RouteClimateFacts &,
                                   const D5RouteClimateFacts &) = default;
};

struct D5RouteClimateProposal final {
  std::uint32_t version = 0;
  D5RouteClimateFacts facts{};
  std::uint64_t proposal_digest = 0;

  friend constexpr bool operator==(const D5RouteClimateProposal &,
                                   const D5RouteClimateProposal &) = default;
};

enum class D5RouteClimateStatus : std::uint8_t {
  Ready = 0,
  InvalidAuthority,
  StalePolicyHead,
  StaleCampaignHead,
  UnsupportedManifest,
  StaleClimateHead,
  InvalidClimateContext,
  InvalidUniverseTick,
  InvalidExecution,
  MissingEvent,
  CapacityExceeded,
  InvalidWeatherEvent,
  DuplicateEvent,
  ActivePhaseMismatch,
  ScheduledPhaseMismatch,
  InheritedPhaseMismatch,
  ForecastFromFuture,
  StaleForecast,
  UnforecastLethalEvent,
  UnsupportedRouteEffect,
  ArithmeticOverflow,
  ActiveWeatherDoesNotChangeBothRoutes,
  ScheduledWeatherDoesNotAffectRoute,
  TacticsNotDistinct,
  BothRoutesInfeasible,
  Cancelled,
  StalePreview,
};

struct D5RouteClimateReceipt final {
  D5RouteClimateStatus status = D5RouteClimateStatus::InvalidAuthority;
  climate_contract::WeatherEventStatus weather_status =
      climate_contract::WeatherEventStatus::Valid;
  std::size_t examined_events = 0;
  std::size_t examined_effects = 0;
  std::size_t applied_route_effects = 0;
  std::uint8_t logical_partition_count = 0;
  bool scalar_cpu_complete = false;
  bool recovery_applied = false;
  std::uint64_t proposal_digest = 0;
};

// O(2 + E), E<=8, no heap allocation. Failure clears `output`; callers may
// publish only a Ready proposal. Execution/fidelity fields cannot alter facts.
[[nodiscard]] D5RouteClimateReceipt
preview_d5_route_climate(const D5RouteClimateAuthority &authority,
                         const climate_contract::ClimateManifest &manifest,
                         const D5RouteClimateRequest &request,
                         D5RouteClimateProposal &output) noexcept;

// Recomputes from current immutable inputs and requires exact proposal bytes,
// including policy/campaign/climate heads, Universe tick, and forecast ages.
// It emits a receipt only and never mutates canonical state.
[[nodiscard]] D5RouteClimateReceipt revalidate_d5_route_climate_commit(
    const D5RouteClimateAuthority &authority,
    const climate_contract::ClimateManifest &manifest,
    const D5RouteClimateRequest &request,
    const D5RouteClimateProposal &preview) noexcept;

// Observer kind deliberately does not branch. Both consumers receive the
// exact same bounded facts and neither receives an authority or mutation API.
[[nodiscard]] D5RouteClimateFacts
observe_d5_route_climate(const D5RouteClimateProposal &proposal,
                         D5RouteClimateObserver observer) noexcept;

static_assert(sizeof(D5RouteClimateProposal) <
              kMaximumRouteClimateScratchBytes);

} // namespace latticewake::gameplay::climate::d5_route
