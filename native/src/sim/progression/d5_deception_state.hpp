#pragma once

#include <array>
#include <cstdint>

#include "sim/progression/d5_consequence_state.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define LATTICEWAKE_D5_DECEPTION_INTERNAL_VISIBILITY \
  __attribute__((visibility("hidden")))
#else
#define LATTICEWAKE_D5_DECEPTION_INTERNAL_VISIBILITY
#endif

namespace latticewake::sim::progression {

// D5-DECEPTION-001 is the campaign-owned, bounded epistemic bridge between
// the inherited D4 harm and the player's D5 aftermath choice.  It never
// replaces the D4 causal ledger: every claim and revelation is pinned to one
// retained causal event, two admitted faction identities, and one harmed
// actor copied from D5-CONSEQUENCE-001.
constexpr std::uint32_t kD5DeceptionStateVersion = 1U;
constexpr std::uint8_t kD5DeceptionDimension = 5U;
constexpr std::size_t kD5EvidenceRecordCount = 2U;

enum class D5RevelationPhase : std::uint8_t {
  AwaitingConfrontation = 0,
  Confronted = 1,
};

enum class D5DeceptionMode : std::uint8_t {
  ConcealDownstreamVictims = 1,
};

enum class D5EvidenceKind : std::uint8_t {
  SanitizedFactionClaim = 1,
  HarmedPartyCausalTrace = 2,
};

enum D5KnowledgeField : std::uint32_t {
  kD5KnowledgeActor = 1U << 0U,
  kD5KnowledgeOutcome = 1U << 1U,
  kD5KnowledgeDownstreamEffects = 1U << 2U,
  kD5KnowledgeVictims = 1U << 3U,
  kD5KnowledgeProvenance = 1U << 4U,
};

struct D5EvidenceRecord final {
  std::uint64_t evidence_id = 0;
  std::uint64_t truth_event_id = 0;
  std::uint64_t source_faction_content_id = 0;
  D5EvidenceKind kind = D5EvidenceKind::SanitizedFactionClaim;
  std::uint32_t disclosed_fields = 0;
  std::uint32_t concealed_fields = 0;
  std::uint16_t confidence_basis_points = 0;
  std::uint64_t available_tick = 0;
  std::uint64_t causal_chain_head = 0;

  friend constexpr bool operator==(const D5EvidenceRecord &,
                                   const D5EvidenceRecord &) = default;
};

struct D5DeceptionState final {
  std::uint32_t version = kD5DeceptionStateVersion;
  std::uint8_t dimension = kD5DeceptionDimension;
  D5RevelationPhase phase = D5RevelationPhase::AwaitingConfrontation;
  D5DeceptionMode mode = D5DeceptionMode::ConcealDownstreamVictims;
  std::uint64_t continuity_digest = 0;
  std::uint64_t admitted_overlay_digest = 0;
  std::uint64_t parent_d4_anchor_digest = 0;
  std::uint64_t consequence_head = 0;
  std::uint64_t deceiver_faction_content_id = 0;
  std::uint64_t harmed_faction_content_id = 0;
  actors::StableActorIdentity harmed_actor{};
  std::uint64_t truth_event_id = 0;
  std::uint64_t confrontation_event_id = 0;
  std::uint16_t player_belief_confidence_basis_points = 0;
  std::uint16_t deceiver_belief_confidence_basis_points = 0;
  std::uint16_t harmed_belief_confidence_basis_points = 0;
  std::array<D5EvidenceRecord, kD5EvidenceRecordCount> evidence{};
  std::uint8_t available_evidence_count = 0;
  std::uint64_t evidence_chain_head = 0;
  std::uint64_t state_digest = 0;

  friend constexpr bool operator==(const D5DeceptionState &,
                                   const D5DeceptionState &) = default;
};

static_assert(sizeof(D5DeceptionState) <= 1024U,
              "D5-DECEPTION-001 exceeds its 1 KiB durable budget");

enum class D5DeceptionStatus : std::uint8_t {
  Derived = 0,
  Confronted,
  Imported,
  InvalidConsequence,
  InvalidState,
  StaleHead,
  DuplicateConfrontation,
};

struct D5ConfrontationRequest final {
  std::uint64_t expected_campaign_hash = 0;
  std::uint64_t expected_evidence_chain_head = 0;
};

[[nodiscard]] LATTICEWAKE_D5_DECEPTION_INTERNAL_VISIBILITY std::uint64_t compute_d5_deception_state_digest(
    const D5DeceptionState &state) noexcept;

[[nodiscard]] LATTICEWAKE_D5_DECEPTION_INTERNAL_VISIBILITY D5DeceptionStatus derive_d5_deception_state(
    const D5ConsequenceState &consequence,
    D5DeceptionState &output) noexcept;

[[nodiscard]] LATTICEWAKE_D5_DECEPTION_INTERNAL_VISIBILITY D5DeceptionStatus validate_d5_deception_state(
    const D5ConsequenceState &consequence,
    const D5DeceptionState &state) noexcept;

[[nodiscard]] LATTICEWAKE_D5_DECEPTION_INTERNAL_VISIBILITY D5DeceptionStatus confront_d5_deception(
    const D5ConsequenceState &consequence,
    const D5DeceptionState &current,
    const D5ConfrontationRequest &request,
    D5DeceptionState &output) noexcept;

} // namespace latticewake::sim::progression
