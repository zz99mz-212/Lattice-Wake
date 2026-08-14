#pragma once

#include <cstddef>
#include <cstdint>

#include "sim/checkpoint/canonical_state.hpp"
#include "universe/progression/mandatory_axis_policy.hpp"

namespace latticewake::sim::progression {

// Campaign card 1 has one completion event. These identities are simulation
// contract constants, not caller-selected policy inputs.
constexpr std::uint32_t kD4ObjectiveFactsVersion = 2U;
constexpr std::uint32_t kD4CompletionAttestationVersion = 3U;
constexpr std::uint32_t kD4CompletionEventVersion = 1U;
constexpr std::uint64_t kD4CompletionEventIdentity =
    UINT64_C(0x5000000000000100);

struct D4ObjectiveFacts final {
  std::uint32_t version = kD4ObjectiveFactsVersion;
  bool objective_complete = false;
  std::uint64_t completion_event_identity = 0;
  std::uint32_t completion_event_version = 0;
  std::uint64_t committed_tick = 0;
  std::uint64_t observed_state_digest = 0;
  std::uint64_t observed_canonical_hash = 0;
  std::uint64_t source_document_digest = 0;
};

struct D4CompletionAttestation final {
  std::uint32_t version = kD4CompletionAttestationVersion;
  std::uint64_t session_id = 0;
  std::uint64_t committed_tick = 0;
  std::uint64_t d4_state_digest = 0;
  std::uint64_t d4_canonical_hash = 0;
  std::uint64_t d4_schema_digest = 0;
  std::uint64_t source_document_digest = 0;
  std::uint64_t completion_event_identity = 0;
  std::uint32_t completion_event_version = 0;
  std::uint64_t completion_facts_digest = 0;
  std::uint64_t objective_id = 0;
  std::uint64_t objective_head = 0;
  std::uint32_t objective_guard_count = 0;
  std::uint32_t boss_strike_count = 0;
  // Deterministic divergence witness, not a cryptographic signature.
  std::uint64_t attestation_digest = 0;

  friend constexpr bool operator==(const D4CompletionAttestation &,
                                   const D4CompletionAttestation &) = default;
};

// Internal fixed-tick evidence. Simulation constructs this from its private
// next D4 state after all objective/combat work succeeds; it is not a command
// or an external facts authority.
struct D4CompletionTrigger final {
  std::uint64_t committed_tick = 0;
  std::uint64_t objective_id = 0;
  std::uint64_t objective_head = 0;
  std::uint32_t objective_guard_count = 0;
  std::uint32_t boss_strike_count = 0;
  std::size_t combat_event_count = 0;
  bool guarded_strike_resolved = false;
  bool player_active = false;
};

enum class D4CompletionEventStatus : std::uint8_t {
  Incomplete = 0,
  Emitted,
  AlreadyEmitted,
  InvalidExistingEvent,
};

struct D4CompletionIssueRequest final {
  std::uint64_t expected_canonical_hash = 0;
  bool cancellation_requested = false;
};

enum class TrustedD4CompletionIssueStatus : std::uint8_t {
  Issued = 0,
  Incomplete,
  Cancelled,
  StaleCanonicalHash,
  CanonicalExportUnavailable,
  InvalidCanonicalEvent,
};

enum class D4CompletionIssueStatus : std::uint8_t {
  Validated = 0,
  InvalidBaseState,
  ObjectiveIncomplete,
  InvalidObjectiveFacts,
  ObjectiveStateMismatch,
};

enum class D4CompletionValidationStatus : std::uint8_t {
  Valid = 0,
  InvalidBaseState,
  UnsupportedVersion,
  StateMismatch,
  Tampered,
};

[[nodiscard]] std::uint64_t compute_d4_completion_attestation_digest(
    const D4CompletionAttestation &attestation) noexcept;

[[nodiscard]] std::uint64_t compute_d4_completion_facts_digest(
    const checkpoint::D4CompletionImage &completion) noexcept;

[[nodiscard]] bool valid_d4_completion_image(
    const checkpoint::D4CompletionImage &completion,
    std::uint64_t maximum_tick) noexcept;

[[nodiscard]] D4CompletionEventStatus derive_d4_completion_event(
    const checkpoint::D4CompletionImage &current,
    const D4CompletionTrigger &trigger,
    checkpoint::D4CompletionImage &output) noexcept;

// Domain-separates the one-shot completion event into the canonical hash.
[[nodiscard]] std::uint64_t bind_d4_completion_to_hash(
    std::uint64_t d4_hash,
    const checkpoint::D4CompletionImage &completion) noexcept;

// Compatibility verifier for existing consumers. This is deliberately not an
// issuer: `output` is an already-issued attestation supplied by the caller and
// is never modified. Only Simulation may construct a completion attestation,
// after exporting its own canonical state.
[[nodiscard]] D4CompletionIssueStatus
validate_d4_completion_facts(const checkpoint::CanonicalBaseState &state,
                             const D4ObjectiveFacts &facts,
                             const D4CompletionAttestation &attestation) noexcept;

[[nodiscard]] D4CompletionValidationStatus validate_d4_completion_attestation(
    const checkpoint::CanonicalBaseState &state,
    const D4CompletionAttestation &attestation) noexcept;

enum D4SchemaMismatch : std::uint32_t {
  D4SchemaMismatchNone = 0U,
  D4SchemaMismatchDimension = UINT32_C(1) << 0U,
  D4SchemaMismatchUniverse = UINT32_C(1) << 1U,
  D4SchemaMismatchWorld = UINT32_C(1) << 2U,
  D4SchemaMismatchTopologyEpoch = UINT32_C(1) << 3U,
  D4SchemaMismatchDigest = UINT32_C(1) << 4U,
};

enum class D4SchemaBridgeStatus : std::uint8_t {
  Exact = 0,
  InvalidBaseState,
  InvalidPolicy,
  AdaptationRequired,
};

struct D4SchemaBridgeAssessment final {
  D4SchemaBridgeStatus status = D4SchemaBridgeStatus::InvalidBaseState;
  std::uint32_t mismatch_mask = D4SchemaMismatchNone;
  std::uint64_t source_schema_digest = 0;
  std::uint64_t required_schema_digest = 0;
};

// This seam admits exact schema identity only. A future non-identity adapter
// must be separately versioned and prove coordinate/state preservation; an
// integer digest or a migration receipt alone is not such a proof.
[[nodiscard]] D4SchemaBridgeAssessment assess_d4_schema_bridge(
    const checkpoint::CanonicalBaseState &state,
    const universe::progression::MandatoryAxisPolicy &policy) noexcept;

} // namespace latticewake::sim::progression
