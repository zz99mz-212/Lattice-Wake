#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/progression/d4_to_d5_cutover.hpp"
#include "sim/progression/high_dimensions/high_dimension_session_authority.hpp"
#include "universe/progression/high_dimensions/high_dimension_policy.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

namespace latticewake::sim::progression::d6::v1 {

// D6-PROP-001 is an evidence-only handoff seam.  It does not own live
// Simulation state, persistence bytes, a render view, or a second campaign
// authority.  The root integration owner must consume the sealed value at the
// existing Simulation command boundary and publish one canonical successor.
constexpr std::uint32_t kD6ProgressionProposalVersion = 2U;
constexpr std::uint32_t kD6ProgressionReceiptVersion = 1U;
constexpr std::uint8_t kD5Dimension = 5U;
constexpr std::uint8_t kD6Dimension = 6U;
constexpr std::size_t kMaximumD6ProgressionProposalBytes = 2U * 1024U;

struct D6D5CompletionReceiptV1 final {
  std::uint32_t version = kD6ProgressionReceiptVersion;
  std::uint8_t predecessor_dimension = kD5Dimension;
  std::uint64_t policy_digest = 0;
  std::uint64_t session_image_digest = 0;
  std::uint64_t canonical_head = 0;
  std::uint64_t committed_tick = 0;
  std::uint64_t actor_identity = 0;
  std::uint64_t completion_event_identity = 0;
  std::uint32_t completion_event_version = 0;

  friend constexpr bool operator==(const D6D5CompletionReceiptV1 &,
                                   const D6D5CompletionReceiptV1 &) = default;
};

using D6SubstrateReceiptV1 =
    high_dimensions::HighDimensionSubstrateEvidence;

// This value is intentionally pointer-free.  It is a sealed proposal and
// receipt for the D5 -> D6 handoff, not an activation token.  In particular,
// it cannot itself mutate D5, import a save, or make a high-dimensional
// policy authoritative.
struct D6ProgressionProposalV1 final {
  std::uint32_t version = kD6ProgressionProposalVersion;
  std::uint8_t predecessor_dimension = kD5Dimension;
  std::uint8_t successor_dimension = kD6Dimension;
  std::uint64_t actor_identity = 0;
  D5SessionStateImage predecessor_state{};
  D6D5CompletionReceiptV1 predecessor_completion{};
  // Ready for the existing high-dimension session seam, but still subject to
  // its required external verifier. This adapter never treats this digest as
  // an authentication signature or mints the verifier's authority fields.
  high_dimensions::HighDimensionExternalAttestation
      predecessor_external_attestation{};
  persistence::migrations::high_dimensions::MigrationReceipt migration{};
  std::uint64_t successor_policy_digest = 0;
  std::uint64_t successor_policy_evidence_head = 0;
  std::uint64_t successor_schema_digest = 0;
  std::uint64_t successor_start_node_id = 0;
  std::uint64_t successor_objective_node_id = 0;
  D6SubstrateReceiptV1 substrate{};
  // This is a deterministic divergence witness, never an authentication
  // signature.  The source D5 authority and the policy/content authorities
  // remain the trust boundary.
  std::uint64_t proposal_digest = 0;

};

struct D6ProgressionRequestV1 final {
  // The source pointer is borrowed for the duration of seal_d5_to_d6().  No
  // pointer escapes into D6ProgressionProposalV1.
  const D5SessionAuthority *d5_authority = nullptr;
  // Borrowed immutable D5 campaign root.  It is mandatory for this boundary:
  // seal_d5_to_d6 imports it into a private campaign authority, which reruns
  // the D4 anchor/hash and native false->true completion replay checks before
  // copying any D5 provenance into the sealed proposal.  No pointer escapes.
  const CampaignStateImage *completed_campaign = nullptr;
  const universe::progression::MandatoryAxisPolicy *d5_policy = nullptr;
  const universe::progression::MandatoryAxisAdmission *d5_admission = nullptr;
  const persistence::migrations::high_dimensions::MigrationResult *migration =
      nullptr;
  const universe::progression::high_dimensions::HighDimensionPolicy *d6_policy =
      nullptr;
  const universe::progression::high_dimensions::HighDimensionAdmission
      *d6_admission = nullptr;
  const universe::worldgen::high_dimensions::v1::HighDimensionWorldManifestV1
      *substrate_manifest = nullptr;
  universe::worldgen::high_dimensions::v1::ChunkRequestV1 chunk_request{};
  std::uint64_t actor_identity = 0;
  const std::atomic_bool *cancel_requested = nullptr;
  // Zero means no deterministic work boundary.  Nonzero boundaries are for
  // cancellation/latency tests and are never canonical gameplay state.
  std::uint64_t cancel_after_work_units = 0;
  std::uint16_t worker_count_hint = 1U;
};

static_assert(sizeof(D6ProgressionProposalV1) <=
              kMaximumD6ProgressionProposalBytes);

enum class D6ProgressionStatus : std::uint8_t {
  Sealed = 0,
  Cancelled,
  InvalidRequest,
  D5NotActive,
  D5ObjectiveIncomplete,
  InvalidD5Policy,
  InvalidD5Completion,
  D5ActorMismatch,
  PredecessorSchemaMismatch,
  InvalidMigration,
  InvalidD6Policy,
  InvalidSubstrateManifest,
  InvalidChunkRequest,
  InvalidChunk,
  WorkBudgetExceeded,
  ArithmeticOverflow,
  AllocationFailure,
};

// Canonical field order is fixed and little-endian.  This hash is a
// divergence witness only; it does not authenticate a caller-issued image.
[[nodiscard]] std::uint64_t compute_d6_progression_proposal_digest(
    const D6ProgressionProposalV1 &proposal) noexcept;

// Validates all borrowed source/policy/migration/substrate inputs into local
// candidates before changing output.  Every non-Sealed result leaves output
// byte-for-byte unchanged, including cancellation and allocation failures.
[[nodiscard]] D6ProgressionStatus seal_d5_to_d6(
    const D6ProgressionRequestV1 &request,
    D6ProgressionProposalV1 &output) noexcept;

}  // namespace latticewake::sim::progression::d6::v1
