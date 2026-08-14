#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "physics/climate/climate_evolution.hpp"
#include "universe/climate/climate_manifest.hpp"

// CLM-003A is deliberately a pure reducer.  It turns an already-admitted
// CLM-002 CPU proposal into a compact, canonical gameplay consequence view;
// it never evolves weather, samples an RNG, changes topology, or publishes to
// the simulation by itself.  Simulation admission remains the sole writer.
namespace latticewake::gameplay::climate {

namespace contract = latticewake::universe::climate;
namespace evolution = latticewake::physics::climate;

constexpr std::uint32_t kClimateGameplayContractVersion = 1;
constexpr std::uint64_t kClimateGameplaySeedDomain =
    UINT64_C(0x434c4d2d30303341); // "CLM-003A", not a shared PRNG stream.
constexpr std::size_t kMaximumClimateGameplayEvents =
    contract::kResidentEventHardLimit;
// Manifest grammar is bounded: each declared weather type has at most twelve
// effects.  This is a sparse metadata bound, never a world-volume or device
// tier limit.
constexpr std::size_t kMaximumClimateGameplayZoneEffects =
    contract::kMaximumWeatherEventTypes * contract::kMaximumEffectsPerEvent;
constexpr std::size_t kMaximumClimateGameplayMergeReferences =
    kMaximumClimateGameplayEvents * 2U;

enum class ClimateEventPhase : std::uint8_t { Scheduled = 1, Active };

struct ClimateGameplaySeed final {
  std::uint64_t domain = kClimateGameplaySeedDomain;
  std::uint64_t seed = 0;
  std::uint64_t proposal_output_digest = 0;

  friend constexpr bool operator==(const ClimateGameplaySeed &,
                                   const ClimateGameplaySeed &) = default;
};

struct ClimateGameplayHead final {
  std::uint64_t state_id = 0;
  std::uint64_t generation = 0;
  std::uint64_t manifest_digest = 0;
  std::uint64_t proposal_output_digest = 0;
  std::uint64_t canonical_digest = 0;

  friend constexpr bool operator==(const ClimateGameplayHead &,
                                   const ClimateGameplayHead &) = default;
};

// The event is stored verbatim so that a replay can revalidate it against the
// manifest rather than trusting a derived presentation approximation.
struct ClimateGameplayEvent final {
  contract::WeatherEvent event{};
  std::uint64_t event_digest = 0;
  ClimateEventPhase phase = ClimateEventPhase::Scheduled;

  friend bool operator==(const ClimateGameplayEvent &,
                         const ClimateGameplayEvent &) noexcept;
};

struct ClimateTopologySafety final {
  std::uint64_t event_id = 0;
  std::uint64_t zone_id = 0;
  std::uint64_t topology_head = 0;
  contract::TopologyZoneBinding required_route{};
  contract::TopologyZoneBinding shelter{};
  contract::TopologyZoneBinding recovery_route{};

  friend constexpr bool operator==(const ClimateTopologySafety &,
                                   const ClimateTopologySafety &) = default;
};

// An aggregate is keyed by the manifest's operational target.  Event order is
// (start tick, event id).  If two active events address the same key, the
// earlier event wins; later events cannot silently compound an overlap.
struct ClimateZoneEffect final {
  std::uint64_t zone_id = 0;
  contract::WeatherEffectKind kind = contract::WeatherEffectKind::PresentationDensity;
  std::uint64_t unit_id = 0;
  contract::EffectTargetScope target_scope =
      static_cast<contract::EffectTargetScope>(0);
  std::uint64_t target_id = 0;
  std::int64_t value = 0;
  std::uint64_t source_event_id = 0;

  friend constexpr bool operator==(const ClimateZoneEffect &,
                                   const ClimateZoneEffect &) = default;
};

struct ClimateGameplayState final {
  std::uint32_t contract_version = kClimateGameplayContractVersion;
  std::uint64_t universe_tick = 0;
  contract::ClimateApplicationContext context{};
  ClimateGameplaySeed seed{};
  ClimateGameplayHead head{};
  std::size_t event_count = 0;
  std::array<ClimateGameplayEvent, kMaximumClimateGameplayEvents> events{};
  std::size_t safety_count = 0;
  std::array<ClimateTopologySafety, kMaximumClimateGameplayEvents> safety{};
  std::size_t zone_effect_count = 0;
  std::array<ClimateZoneEffect, kMaximumClimateGameplayZoneEffects>
      zone_effects{};
};

// Immutable CLM-002 proposal metadata.  The reducer accepts only the scalar
// CPU-authoritative result; worker/device/presentation metadata has no path
// into canonical gameplay state.
struct ClimateGameplayProposal final {
  std::uint32_t evolution_contract_version =
      evolution::kClimateEvolutionContractVersion;
  std::uint64_t manifest_digest = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_digest = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t deterministic_seed = 0;
  bool scalar_cpu_fallback_complete = false;
  std::span<const contract::WeatherEvent> emitted_events{};
};

// Rendering/device preferences are intentionally consumer-only.  They are
// accepted so callers can prove the value is irrelevant, but they are neither
// read nor encoded by the reducer.  Safe/Consumer/Prosumer must share rules.
struct ClimatePresentationMetadata final {
  std::uint32_t graphics_tier = 0;
  std::uint32_t particle_density_per_mille = 0;
  std::uint32_t volumetric_density_per_mille = 0;
  std::uint64_t device_profile_digest = 0;
};

struct ClimateGameplayRequest final {
  std::uint64_t state_id = 0;
  std::uint64_t generation = 0;
  contract::ClimateApplicationContext context{};
  const ClimateGameplayState *previous = nullptr;
  ClimateGameplayProposal proposal{};
  // Deterministic candidate cancellation checkpoint, counted across previous
  // then proposal sparse events. UINT64_MAX disables cancellation. A cancelled
  // reduction returns no candidate state and leaves all authorities untouched.
  std::uint64_t cancel_after_examined_events = UINT64_MAX;
  ClimatePresentationMetadata presentation{};
};

enum class ClimateGameplayStatus : std::uint8_t {
  Ready = 0,
  UnsupportedManifest,
  InvalidContext,
  MissingIdentity,
  StalePreviousHead,
  InvalidProposal,
  ProposalNotCpuAuthoritative,
  ProposalHeadMismatch,
  ProposalTickMismatch,
  Cancelled,
  CapacityExceeded,
  EventsNotStrictlyOrdered,
  DuplicateEvent,
  InvalidWeatherEvent,
  UnknownUnit,
  ArithmeticOverflow,
  InvalidTopologySafety,
  InvalidPreviousState,
  CandidateCapacityExceeded,
};

struct ClimateGameplayReceipt final {
  ClimateGameplayStatus status = ClimateGameplayStatus::MissingIdentity;
  contract::WeatherEventStatus weather_status =
      contract::WeatherEventStatus::Valid;
  std::uint64_t input_digest = 0;
  std::uint64_t output_digest = 0;
  std::size_t examined_previous_events = 0;
  std::size_t examined_proposal_events = 0;
  std::size_t retained_events = 0;
  std::size_t active_events = 0;
  std::size_t scheduled_events = 0;
  std::size_t expired_events = 0;
  std::size_t overlap_events_skipped = 0;
  std::size_t safety_entries = 0;
  std::size_t zone_effects = 0;
  std::size_t identity_entries_indexed = 0;
  std::size_t identity_sort_comparisons = 0;
  std::size_t timeline_sort_comparisons = 0;
};

// Persistent caller-owned sparse merge references. Full weather events remain
// in the immutable proposal or prior state; the reducer only sorts compact
// references. This keeps fixed-tick transient storage sublinear in event byte
// size while retaining the manifest resident-event bound.
struct ClimateGameplayTimelineReference final {
  std::uint16_t index = 0;
  bool proposal_event = false;
};

struct ClimateGameplayWorkspace final {
  std::array<ClimateGameplayTimelineReference, kMaximumClimateGameplayEvents>
      timeline{};
  std::array<ClimateGameplayTimelineReference,
             kMaximumClimateGameplayMergeReferences>
      identity_index{};
};

// O((R + E) log(R + E) + E*K), where R is the previous sparse timeline, E is
// the proposal event count, and K<=12 is the manifest-bound effect count. It
// has no heap allocation and never mutates previous or proposal storage.
// `candidate_state` is reset on every failure; callers may publish it only
// when the returned receipt is Ready.
[[nodiscard]] ClimateGameplayReceipt reduce_climate_gameplay(
    const contract::ClimateManifest &manifest,
    const ClimateGameplayRequest &request, ClimateGameplayState &candidate_state,
    ClimateGameplayWorkspace &workspace) noexcept;

// Conservative deterministic comparison ceiling for each iterative heapsort.
// It provides a focused work-budget assertion, not a device-time claim.
[[nodiscard]] constexpr std::size_t
climate_gameplay_sort_comparison_upper_bound(std::size_t entries) noexcept {
  std::size_t levels = 0;
  for (std::size_t cursor = entries; cursor > 1; cursor >>= 1U)
    ++levels;
  return entries * (levels + 1U) * 2U;
}

// O(log N) lookup over canonical (zone, kind, scope, target, unit) ordering.
[[nodiscard]] const ClimateZoneEffect *find_zone_effect(
    const ClimateGameplayState &state, std::uint64_t zone_id,
    contract::WeatherEffectKind kind, contract::EffectTargetScope target_scope,
    std::uint64_t target_id, std::uint64_t unit_id) noexcept;

enum class ClimateObserverKind : std::uint8_t { Player = 1, Ai = 2 };

struct ClimateObserverRequest final {
  ClimateObserverKind kind = ClimateObserverKind::Player;
  std::uint64_t observer_id = 0;
  std::uint64_t zone_id = 0;
};

struct ClimateObservation final {
  std::uint64_t universe_tick = 0;
  std::uint64_t zone_id = 0;
  std::size_t active_event_count = 0;
  std::size_t scheduled_event_count = 0;
  std::array<std::uint64_t, kMaximumClimateGameplayEvents> active_event_ids{};
  std::array<std::uint64_t, kMaximumClimateGameplayEvents> scheduled_event_ids{};
  std::size_t effect_count = 0;
  std::array<ClimateZoneEffect, kMaximumClimateGameplayZoneEffects> effects{};

  friend constexpr bool operator==(const ClimateObservation &,
                                   const ClimateObservation &) = default;
};

// Both player and AI receive this same bounded, disclosed observation.  The
// observer kind never widens the result, preventing AI weather omniscience.
[[nodiscard]] ClimateObservation observe_climate_gameplay(
    const ClimateGameplayState &state, const ClimateObserverRequest &request)
    noexcept;

enum class ClimateGameplayEncodingStatus : std::uint8_t {
  Encoded = 0,
  InsufficientBuffer,
  InvalidState,
};

struct ClimateGameplayEncodingReceipt final {
  ClimateGameplayEncodingStatus status = ClimateGameplayEncodingStatus::InvalidState;
  std::size_t size = 0;
};

// Canonical little-endian serialization into caller-owned storage.  This is a
// transport/replay primitive, not a save authority.
[[nodiscard]] ClimateGameplayEncodingReceipt encode_climate_gameplay_le(
    const ClimateGameplayState &state, std::span<std::byte> destination) noexcept;

// Digest equality is never sufficient: this compares every canonical field,
// including weather events, safety bindings, and sparse effect state.
[[nodiscard]] bool climate_gameplay_states_exactly_equal(
    const ClimateGameplayState &left,
    const ClimateGameplayState &right) noexcept;

} // namespace latticewake::gameplay::climate
