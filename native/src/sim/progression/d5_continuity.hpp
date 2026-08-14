#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sim/checkpoint/canonical_state.hpp"
#include "sim/progression/d4_completion_attestation.hpp"

namespace latticewake::sim::progression {

// D5-CONT-001 is a source-local continuity witness.  It has no publication,
// persistence, ABI, or live-D5 mutation authority.  A later campaign owner
// may consume a validated value, but cannot use it to rewrite the D4 anchor.
constexpr std::uint32_t kD5ContinuityVersion = 1U;
constexpr std::size_t kD5ContinuityFactionCapacity = 8U;

enum class D5ContinuityActorCondition : std::uint8_t {
  Dormant = 0,
  Active,
  Defeated,
};

// D4 has no canonical faction-allegiance field.  These records therefore use
// only already-admitted encounter role content IDs and deliberately preserve
// an unresolved relation rather than inventing a post-boss allegiance.
enum class D5FactionRelation : std::uint8_t { Unresolved = 0U };

struct D5FactionContinuity final {
  std::uint64_t content_id = 0;
  std::uint64_t source_content_head = 0;
  D5FactionRelation relation = D5FactionRelation::Unresolved;

  friend constexpr bool operator==(const D5FactionContinuity &,
                                   const D5FactionContinuity &) = default;
};

struct D5BossAftermath final {
  std::uint64_t boss_content_id = 0;
  std::uint64_t objective_id = 0;
  std::uint64_t objective_head = 0;
  std::uint64_t completion_facts_digest = 0;
  std::uint64_t completion_tick = 0;
  std::uint32_t objective_guard_count = 0;
  std::uint32_t boss_strike_count = 0;
  // Always false: no unrecorded aftermath decision is inferred at cutover.
  bool aftermath_choice_recorded = false;

  friend constexpr bool operator==(const D5BossAftermath &,
                                   const D5BossAftermath &) = default;
};

struct D5ClimatePredecessor final {
  // D5 begins with a new climate authority. The D4 climate predecessor is
  // retained as an inactive, immutable provenance reference only.
  bool active = false;
  std::uint64_t manifest_digest = 0;
  std::uint64_t predecessor_digest = 0;
  std::uint64_t source_generation = 0;
  std::size_t source_event_count = 0;

  friend constexpr bool operator==(const D5ClimatePredecessor &,
                                   const D5ClimatePredecessor &) = default;
};

struct D5ContinuityState final {
  std::uint32_t version = kD5ContinuityVersion;
  std::uint64_t d4_anchor_digest = 0;
  std::uint64_t d4_canonical_hash = 0;
  std::uint64_t completion_attestation_digest = 0;
  std::uint64_t content_generation = 0;
  checkpoint::ActorRosterImage roster{};
  std::array<D5ContinuityActorCondition, actors::kMaximumActors>
      actor_conditions{};
  // Full source-bound combat references preserve scars and defeat evidence.
  checkpoint::CombatLedgerImage combat{};
  // Full causal predecessor ledger prevents a later consumer from orphaning
  // the transition from its D4 causes.
  physics::CausalEventLedger causal{};
  std::uint64_t causal_predecessor_head = 0;
  D5BossAftermath boss_aftermath{};
  std::array<D5FactionContinuity, kD5ContinuityFactionCapacity> factions{};
  std::size_t faction_count = 0;
  D5ClimatePredecessor climate_predecessor{};
  std::uint64_t continuity_digest = 0;
};

static_assert(sizeof(D5ContinuityState) <= 256U * 1024U,
              "D5-CONT-001 must remain a bounded source-local witness");

enum class D5ContinuityStatus : std::uint8_t {
  Derived = 0,
  InvalidAnchor,
  InvalidCompletion,
  InvalidRoster,
  InvalidCombat,
  InvalidCausality,
  InvalidEncounter,
  InvalidState,
};

// Fixed little-endian canonical field order.  This is a divergence witness,
// not an authentication signature or persistence wire format.
[[nodiscard]] std::uint64_t compute_d5_continuity_digest(
    const D5ContinuityState &state) noexcept;

// Revalidates the exact source binding.  It compares inherited values to the
// supplied D4 anchor rather than trusting a re-digested continuity image.
[[nodiscard]] D5ContinuityStatus validate_d5_continuity_state(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &state) noexcept;

// `output` is changed only on Derived.  Derivation and validation are O(A +
// history + combat + causal + factions), use fixed stack data, and retain no
// pointers into the D4 anchor.
[[nodiscard]] D5ContinuityStatus derive_d5_continuity(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    D5ContinuityState &output) noexcept;

} // namespace latticewake::sim::progression
