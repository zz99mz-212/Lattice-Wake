#pragma once

#include <cstdint>

#include "sim/checkpoint/canonical_state.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "sim/progression/d5_consequence_state.hpp"
#include "sim/progression/d5_deception_state.hpp"
#include "sim/progression/d5_session_authority.hpp"
#include "sim/progression/d5_completion_provenance_v1.hpp"
#include "universe/progression/d5_fixture.hpp"

namespace latticewake::sim::progression {

// The campaign phase is owned by the native simulation, rather than by a UI
// scene or a second opaque handle.  D4's image remains immutable evidence
// after a successful transition; D5 is only its successor state machine.
enum class CampaignPhase : std::uint8_t { D4 = 4U, D5 = 5U, D6 = 6U };

enum class D4ToD5CutoverStatus : std::uint8_t {
  CutOver = 0,
  AlreadyInD5,
  Cancelled,
  StaleCanonicalHash,
  CanonicalExportUnavailable,
  InvalidCompletion,
  InvalidPolicy,
  InvalidWorldgenLink,
  InvalidInheritedPlayer,
  MigrationFailed,
  SessionRejected,
  AllocationFailure,
};

// CAMPAIGN-STATE-001 is the fixed, pointer-free authority image used by the
// persistence boundary.  It deliberately retains the D4 anchor and every
// identity that makes D5 a successor rather than an independently authored
// session.  The worldgen payload itself is not topology authority after
// cutover; its admitted receipt link is the durable compatibility witness.
constexpr std::uint32_t kCampaignStateImageVersionV1 = 1U;
constexpr std::uint32_t kCampaignStateImageVersionV2 = 2U;
constexpr std::uint32_t kCampaignStateImageVersionV3 = 3U;
constexpr std::uint32_t kCampaignStateImageVersion = 4U;

struct CampaignStateImage final {
  std::uint32_t version = kCampaignStateImageVersion;
  CampaignPhase phase = CampaignPhase::D4;
  checkpoint::CanonicalBaseState d4_anchor{};
  D4CompletionAttestation completion{};
  universe::progression::MandatoryAxisPolicy policy{};
  universe::progression::D5ProductWorldgenLink worldgen_link{};
  persistence::migrations::MigrationReceipt migration_receipt{};
  D5SessionStateImage d5{};
  // A completed V2 D5 image carries exactly one native-issued provenance
  // record.  Its fixed predecessor witness lets a cold importer replay the
  // false->true completion edge instead of trusting a re-digested final
  // image.  V1 images remain admissible only while incomplete and therefore
  // retain this value in its all-empty form.
  D5CompletionProvenanceV1 completion_provenance{};
  // V3 binds the freshly re-derived D4 continuity witness to one explicit D5
  // aftermath choice. Older images have no encoded value and import only as
  // the exact unresolved state reconstructed from their immutable D4 anchor.
  D5ConsequenceState consequence{};
  // V4 adds an explicit claim -> confrontation evidence transition.  It is
  // separate from the aftermath outcome so import/replay cannot infer that
  // the player learned the concealed harm merely because a route was chosen.
  D5DeceptionState deception{};
  std::uint64_t campaign_hash = 0;
};

enum class CampaignStateImportStatus : std::uint8_t {
  Imported = 0,
  AlreadyInD5,
  UnsupportedVersion,
  InvalidPhase,
  InvalidAnchor,
  InvalidCompletion,
  InvalidPolicy,
  InvalidWorldgenLink,
  InvalidMigration,
  InvalidSession,
  InvalidConsequence,
  InvalidDeception,
  InvalidCompletionProvenance,
  HashMismatch,
  AllocationFailure,
};

// REPLAY-D4D5-002 is an internal, pointer-free cutover witness.  It transports
// only the already-admitted successor delta; cold replay supplies the D4
// anchor by replaying commands into a private Simulation and verifies the
// exact canonical head before this image can be adopted.  It is consequently
// not a caller-issued cutover capability and contains no worldgen pointers,
// render data, or presentation state.
constexpr std::uint32_t kD5ReplayCutoverImageVersion = 1U;

struct D5ReplayCutoverImage final {
  std::uint32_t version = kD5ReplayCutoverImageVersion;
  std::uint64_t expected_d4_canonical_hash = 0;
  // d4_anchor is deliberately empty on the wire.  It is reconstructed only
  // from the immediately preceding admitted D4 replay commands.
  CampaignStateImage campaign{};
};

enum class D5ReplayCutoverStatus : std::uint8_t {
  Applied = 0,
  AlreadyInD5,
  UnsupportedVersion,
  StaleD4Head,
  InvalidCutover,
  AllocationFailure,
};

// The caller supplies only immutable WORLDGEN-001 evidence and the projection
// capability acknowledgement.  The D4 base state, completion receipt,
// successor policy, migration source and D5 actor image are all assembled by
// the campaign authority itself.
struct D5CutoverRequest final {
  std::uint64_t expected_d4_canonical_hash = 0;
  bool cancellation_requested = false;
  const universe::worldgen::WorldCandidate *world_candidate = nullptr;
  const universe::worldgen::WorldAdmission *world_admission = nullptr;
  D5ProjectionAcceptance projection{};
};

struct D5CampaignSnapshot final {
  CampaignPhase phase = CampaignPhase::D4;
  std::uint64_t campaign_hash = 0;
  std::uint64_t d4_anchor_digest = 0;
  std::uint64_t d4_completion_digest = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t d5_completion_provenance_digest = 0;
  std::uint64_t d5_completion_issuance_sequence = 0;
  std::uint64_t d5_consequence_digest = 0;
  std::uint64_t d5_consequence_head = 0;
  std::uint64_t d5_deception_digest = 0;
  std::uint64_t d5_evidence_chain_head = 0;
  D5RevelationPhase d5_revelation_phase =
      D5RevelationPhase::AwaitingConfrontation;
  D5AftermathChoice d5_aftermath_choice = D5AftermathChoice::Unresolved;
  D5RouteCondition d5_route_condition =
      D5RouteCondition::LockedPendingAftermath;
  bool d5_recovery_route_available = false;
  universe::progression::D5ProductWorldgenLink worldgen_link{};
  D5Snapshot d5{};
};

// Fixed-size campaign holder.  It intentionally has no allocator-owned
// topology or dense D5 volume.  Migration bytes are temporary construction
// scratch; the durable D4 anchor and the D5 session image are value members.
class D4ToD5CampaignCutover final {
public:
  [[nodiscard]] CampaignPhase phase() const noexcept { return phase_; }
  [[nodiscard]] std::uint64_t campaign_hash() const noexcept {
    return campaign_hash_;
  }
  [[nodiscard]] const D5SessionAuthority &d5_session() const noexcept {
    return d5_session_;
  }
  // Read-only internal evidence.  This never exposes a route to issue,
  // replace, or mutate the completion record outside the campaign commit.
  [[nodiscard]] const D5CompletionProvenanceV1 *
  completion_provenance() const noexcept {
    return completion_provenance_.issued ? &completion_provenance_ : nullptr;
  }
  [[nodiscard]] const checkpoint::CanonicalBaseState *d4_anchor() const noexcept {
    return phase_ == CampaignPhase::D5 ? &d4_anchor_ : nullptr;
  }
  [[nodiscard]] const D5ConsequenceState *consequence_state() const noexcept {
    return phase_ == CampaignPhase::D5 ? &consequence_ : nullptr;
  }
  [[nodiscard]] const D5DeceptionState *deception_state() const noexcept {
    return phase_ == CampaignPhase::D5 ? &deception_ : nullptr;
  }
  [[nodiscard]] D5CampaignSnapshot snapshot() const noexcept;
  [[nodiscard]] std::array<D5RoutePreview, kD5RoutePreviewCount>
  route_previews() const noexcept;
  [[nodiscard]] D5SeamPreview preview_seam(std::uint64_t route_id) const noexcept;
  [[nodiscard]] D5ConsequenceStatus choose_aftermath(
      D5AftermathChoice choice, std::uint64_t expected_campaign_hash,
      std::uint64_t expected_consequence_head) noexcept;
  [[nodiscard]] LATTICEWAKE_D5_DECEPTION_INTERNAL_VISIBILITY D5DeceptionStatus confront_deception(
      std::uint64_t expected_campaign_hash,
      std::uint64_t expected_evidence_chain_head) noexcept;
  [[nodiscard]] bool export_state(CampaignStateImage &output) const noexcept;
  [[nodiscard]] CampaignStateImportStatus
  import_state(const CampaignStateImage &image) noexcept;
  [[nodiscard]] D5IntentReceipt submit(const D5Intent &intent) noexcept;

  // All fallible work builds local candidates.  A non-CutOver result leaves
  // every campaign byte unchanged, including the D4 anchor and campaign hash.
  [[nodiscard]] D4ToD5CutoverStatus
  cut_over(const checkpoint::CanonicalBaseState &d4_state,
           const D4CompletionAttestation &completion,
           const D5CutoverRequest &request) noexcept;

private:
  CampaignPhase phase_ = CampaignPhase::D4;
  checkpoint::CanonicalBaseState d4_anchor_{};
  D4CompletionAttestation completion_{};
  universe::progression::MandatoryAxisPolicy policy_{};
  universe::progression::D5ProductWorldgenLink worldgen_link_{};
  persistence::migrations::MigrationReceipt migration_receipt_{};
  D5SessionAuthority d5_session_{};
  std::uint32_t state_image_version_ = kCampaignStateImageVersion;
  D5CompletionProvenanceV1 completion_provenance_{};
  D5ConsequenceState consequence_{};
  D5DeceptionState deception_{};
  std::uint64_t campaign_hash_ = 0;
};

} // namespace latticewake::sim::progression
