#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sim/progression/d5_continuity.hpp"

namespace latticewake::sim::progression {

// D5-CONSEQUENCE-001 is the small durable successor delta.  The D4 anchor
// remains the complete historical authority; D5ContinuityState is a transient
// witness re-derived from it.  This image carries only consequences that the
// D5 campaign must remember after the D4 history has been verified again.
constexpr std::uint32_t kD5ConsequenceStateVersion = 1U;
constexpr std::uint32_t kD5ConsequenceAdmissionVersion = 1U;
constexpr std::uint8_t kD5ConsequenceDimension = 5U;
constexpr std::size_t kD5ConsequenceIdentityCapacity = 16U;
constexpr std::size_t kD5ConsequenceFactionCapacity = 8U;
constexpr std::size_t kD5ConsequenceScarCapacity = 8U;

enum class D5AftermathChoice : std::uint8_t {
  Unresolved = 0,
  BindWitness = 1,
  SealWake = 2,
};

enum class D5RosterAftermath : std::uint8_t {
  Unresolved = 0,
  WitnessBound,
  WakeSealed,
};

enum class D5FactionAftermath : std::uint8_t {
  Unresolved = 0,
  Concord,
  Censure,
};

enum class D5WorldScarAftermath : std::uint8_t {
  Unresolved = 0,
  ConcordMarker,
  SealMarker,
};

enum class D5RouteCondition : std::uint8_t {
  LockedPendingAftermath = 0,
  ConcordRouteAvailable,
  VeilRouteAvailable,
};

// The catalog/worldgen owner supplies this only after it has admitted the
// immutable overlay.  This module verifies its pins and never treats a raw
// catalog pointer or a UI choice as admission authority.
struct D5ConsequenceAdmission final {
  std::uint32_t version = kD5ConsequenceAdmissionVersion;
  std::uint8_t target_dimension = kD5ConsequenceDimension;
  std::uint64_t continuity_digest = 0;
  std::uint64_t admitted_overlay_digest = 0;
  std::uint64_t parent_d4_anchor_digest = 0;
  std::uint64_t canonical_head = 0;

  friend constexpr bool operator==(const D5ConsequenceAdmission &,
                                   const D5ConsequenceAdmission &) = default;
};

struct D5ConsequenceRosterEntry final {
  actors::StableActorIdentity identity{};
  D5ContinuityActorCondition inherited_condition =
      D5ContinuityActorCondition::Dormant;
  D5RosterAftermath aftermath = D5RosterAftermath::Unresolved;

  friend constexpr bool operator==(const D5ConsequenceRosterEntry &,
                                   const D5ConsequenceRosterEntry &) = default;
};

struct D5ConsequenceFactionDelta final {
  std::uint64_t content_id = 0;
  std::uint64_t source_content_head = 0;
  D5FactionAftermath aftermath = D5FactionAftermath::Unresolved;
  std::int16_t stewardship_delta = 0;

  friend constexpr bool operator==(const D5ConsequenceFactionDelta &,
                                   const D5ConsequenceFactionDelta &) = default;
};

// A source event is retained exactly, then receives a narrow D5 scar meaning.
// It does not replace or shorten the D4 causal ledger.
struct D5CausalScar final {
  physics::CausalEvent predecessor{};
  D5WorldScarAftermath aftermath = D5WorldScarAftermath::Unresolved;

  friend constexpr bool operator==(const D5CausalScar &,
                                   const D5CausalScar &) = default;
};

struct D5ConsequenceState final {
  std::uint32_t version = kD5ConsequenceStateVersion;
  std::uint8_t dimension = kD5ConsequenceDimension;
  std::uint64_t continuity_digest = 0;
  std::uint64_t admitted_overlay_digest = 0;
  std::uint64_t parent_d4_anchor_digest = 0;
  std::uint64_t canonical_head = 0;
  D5AftermathChoice choice = D5AftermathChoice::Unresolved;
  D5RouteCondition route_condition = D5RouteCondition::LockedPendingAftermath;
  // Both lawful outcomes retain a recovery route.  This field is explicit so
  // an importer cannot "repair" an authored consequence by inference.
  bool recovery_route_available = false;
  std::array<D5ConsequenceRosterEntry, kD5ConsequenceIdentityCapacity> roster{};
  std::size_t roster_count = 0;
  std::array<D5ConsequenceFactionDelta, kD5ConsequenceFactionCapacity> factions{};
  std::size_t faction_count = 0;
  std::array<D5CausalScar, kD5ConsequenceScarCapacity> scars{};
  std::size_t scar_count = 0;
  std::uint64_t state_digest = 0;

  friend constexpr bool operator==(const D5ConsequenceState &,
                                   const D5ConsequenceState &) = default;
};

static_assert(sizeof(D5ConsequenceState) <= 8U * 1024U,
              "D5-CONSEQUENCE-001 durable delta exceeds its 8 KiB budget");

enum class D5ConsequenceStatus : std::uint8_t {
  Derived = 0,
  Selected,
  Imported,
  InvalidAnchor,
  InvalidContinuity,
  InvalidAdmission,
  InvalidState,
  StaleHead,
  MissingChoice,
  UnknownChoice,
  DuplicateChoice,
  ConfrontationRequired,
  AllocationFailure,
};

struct D5AftermathSelection final {
  D5AftermathChoice choice = D5AftermathChoice::Unresolved;
  std::uint8_t target_dimension = 0;
  std::uint64_t expected_continuity_digest = 0;
  std::uint64_t expected_admitted_overlay_digest = 0;
  std::uint64_t expected_parent_d4_anchor_digest = 0;
  std::uint64_t expected_canonical_head = 0;
};

// Fixed little-endian field order.  The digest is a deterministic divergence
// witness, not an authentication signature or a persistence wire format.
[[nodiscard]] std::uint64_t compute_d5_consequence_state_digest(
    const D5ConsequenceState &state) noexcept;

// Verifies a state against the complete D4 authority and a freshly-derived
// continuity witness.  Outputs are left unchanged on every failure.
[[nodiscard]] D5ConsequenceStatus validate_d5_consequence_state(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &continuity,
    const D5ConsequenceAdmission &admission,
    const D5ConsequenceState &state) noexcept;

[[nodiscard]] D5ConsequenceStatus derive_d5_consequence_state(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &continuity,
    const D5ConsequenceAdmission &admission,
    D5ConsequenceState &output) noexcept;

// The only choice transition.  It requires the exact preview/admission pins
// and rejects inferred, stale, repeated, or unknown decisions atomically.
[[nodiscard]] D5ConsequenceStatus choose_d5_aftermath(
    const D5ConsequenceState &current,
    const D5AftermathSelection &selection,
    D5ConsequenceState &output) noexcept;

// Import is deliberately source-bound: callers cannot import a compact delta
// without supplying the anchor, continuity witness, and admission that prove
// what it means.  It is a copy only after full revalidation.
[[nodiscard]] D5ConsequenceStatus import_d5_consequence_state(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &continuity,
    const D5ConsequenceAdmission &admission,
    const D5ConsequenceState &image,
    D5ConsequenceState &output) noexcept;

} // namespace latticewake::sim::progression
