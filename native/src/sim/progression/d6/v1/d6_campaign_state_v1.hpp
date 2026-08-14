#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/progression/d4_to_d5_cutover.hpp"
#include "sim/progression/d6/v1/d6_progression_adapter_v1.hpp"
#include "sim/progression/high_dimensions/high_dimension_session_authority.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define LATTICEWAKE_D6_INTERNAL_VISIBILITY __attribute__((visibility("hidden")))
#else
#define LATTICEWAKE_D6_INTERNAL_VISIBILITY
#endif

namespace latticewake::sim {
class Simulation;
struct D4ResumableClimateSetupImage;
}

namespace latticewake::sim::progression::d6::v1 {

// CAMPAIGN-D6-001 owns the live, in-memory D6 successor.  It is deliberately
// not a persistence or ABI image: a later owner must version and verify those
// boundaries before D6 may cross a process boundary.
constexpr std::uint32_t kD6CampaignStateVersion = 1U;
// D6-COLD-001 is a fixed, pointer-free canonical image.  It deliberately
// does not retain the (potentially larger) SAV-004 migration bytes: the
// versioned persistence/replay envelope transports those exact bytes in its
// own bounded chunk and supplies them only for synchronous cold validation.
constexpr std::uint32_t kD6CampaignPersistenceImageVersion = 1U;
// The currently admitted HighDimensionPolicy has one selected route and every
// route has at most kMaximumHighDimensionRouteSteps transitions. A legal
// traversal-consequence session therefore admits at most one SelectRoute plus
// one CommitTransition, one SettleTransition, and (when a cooldown outlives
// transit) one AdvanceToCooldown for each step: 1 + 3 * 8 = 25.
// This is a proof-bound fixed transcript, not a campaign/content ceiling.
// Any future policy with repeatable routes, optional loops, or more steps must
// introduce D6 persistence segment roots/continuations before activation; it
// may not silently truncate or overwrite this witness.
constexpr std::size_t kMaximumD6TranscriptEntries =
    1U + 3U * universe::progression::high_dimensions::
                 kMaximumHighDimensionRouteSteps;
static_assert(kMaximumD6TranscriptEntries == 25U);

enum class D5ToD6CutoverStatus : std::uint8_t {
  CutOver = 0U,
  AlreadyInD6,
  Cancelled,
  D5NotActive,
  D5ObjectiveIncomplete,
  InvalidProductionPolicy,
  ProposalRejected,
  ActivationRejected,
  HashUnavailable,
  AllocationFailure,
};

// Migration bytes are borrowed only for the synchronous cutover call.  The
// adapter independently decodes and validates them against the exact live D5
// session before any D6 candidate can be published.  The verifier remains an
// explicit external authority; this state never substitutes a local boolean
// for that trust boundary.
struct D5ToD6CutoverRequest final {
  const persistence::migrations::high_dimensions::MigrationResult* migration =
      nullptr;
  high_dimensions::HighDimensionAttestationVerifier verifier = nullptr;
  void* verifier_context = nullptr;
  // Simulation, not an external caller, fills this shared immutable D4
  // startup image when the predecessor anchor has climate enabled.  The D6
  // core stores only the owner; it never needs the persistence type.
  std::shared_ptr<const ::latticewake::sim::D4ResumableClimateSetupImage>
      predecessor_climate_setup{};
  bool cancellation_requested = false;
  std::uint64_t cancel_after_work_units = 0U;
  std::uint16_t worker_count_hint = 1U;
};

struct D6TranscriptEntry final {
  high_dimensions::HighDimensionIntent intent{};
  std::uint64_t canonical_hash = 0U;
};

struct D6Transcript final {
  std::uint32_t version = kD6CampaignStateVersion;
  std::size_t entry_count = 0U;
  std::array<D6TranscriptEntry, kMaximumD6TranscriptEntries> entries{};
  std::uint64_t final_canonical_hash = 0U;
};

// This is a durable-state image, not a caller-issued activation capability.
// `predecessor_campaign_hash` binds the image to the exact D5 authority that
// must be reconstructed first.  `session` is included in full so a cold
// loader compares every canonical field after replaying the bounded D6
// transcript; it never imports private HighDimensionSessionAuthority bytes.
struct D6CampaignPersistenceImage final {
  std::uint32_t version = kD6CampaignPersistenceImageVersion;
  std::uint64_t predecessor_campaign_hash = 0U;
  std::uint64_t predecessor_d5_image_digest = 0U;
  std::uint64_t proposal_digest = 0U;
  persistence::migrations::high_dimensions::MigrationReceipt migration{};
  high_dimensions::HighDimensionSessionImage session{};
  D6Transcript transcript{};
  std::uint64_t canonical_hash = 0U;
};

// This is the owned immutable bridge from a live D5 -> D6 handoff to the
// downstream D6 persistence writer.  It is intentionally not a second live
// D5 authority: `predecessor_campaign` is the frozen, pointer-free campaign
// image produced by the predecessor at the atomic cutover boundary, while the
// SAV-004 documents are opaque immutable bytes.  A shared immutable owner
// keeps the potentially multi-megabyte bounded documents out of Simulation's
// fixed hot state and makes candidate/commit assignment cheap.
//
// The limits are the already-admitted SAV-004 limits.  Any future migration
// format that needs larger documents must version this bridge and its package
// wire format together; it may not grow an unbounded resident allocation.
struct D6CampaignPersistenceMaterialV1 final {
  CampaignStateImage predecessor_campaign{};
  // Present exactly when predecessor_campaign's D4 anchor has climate
  // enabled. This is pointer-free data behind an immutable owner, required to
  // recreate the D5 save's startup environment during later D6 export.
  std::shared_ptr<const ::latticewake::sim::D4ResumableClimateSetupImage>
      predecessor_climate_setup{};
  persistence::migrations::high_dimensions::MigrationResult migration{};
};

struct D6CampaignColdImportRequest final {
  // These bytes are borrowed for this synchronous import only.  The image
  // contains their digest-bound receipt but no raw migration allocation.
  const persistence::migrations::high_dimensions::MigrationResult* migration =
      nullptr;
  high_dimensions::HighDimensionAttestationVerifier verifier = nullptr;
  void* verifier_context = nullptr;
  // The cold-import composition owner supplies this only for a climate-enabled
  // D5 anchor. It is retained by the candidate exactly as on a live cutover.
  std::shared_ptr<const ::latticewake::sim::D4ResumableClimateSetupImage>
      predecessor_climate_setup{};
  bool cancellation_requested = false;
  std::uint64_t cancel_after_work_units = 0U;
  std::uint16_t worker_count_hint = 1U;
};

enum class D6CampaignImportStatus : std::uint8_t {
  Imported = 0U,
  Cancelled,
  UnsupportedVersion,
  InvalidImage,
  InvalidMigration,
  ActivationRejected,
  TranscriptRejected,
  HashMismatch,
  AllocationFailure,
};

// This is the truthful D6 runtime surface: dimensional traversal plus its
// canonical energy debit, cooldown deadline, and transit-arrival timing. It
// does not advertise combat, damage, threat resolution, physics, rendering,
// audio, save, or replay operations that the activated authority does not
// perform.
struct D6CampaignSnapshot final {
  CampaignPhase phase = CampaignPhase::D4;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t predecessor_campaign_hash = 0U;
  std::uint64_t predecessor_d5_image_digest = 0U;
  std::uint64_t proposal_digest = 0U;
  high_dimensions::HighDimensionSnapshot topology{};
};

class D6CampaignState final {
 public:
  [[nodiscard]] bool active() const noexcept { return active_; }
  [[nodiscard]] std::uint64_t canonical_hash() const noexcept {
    return canonical_hash_;
  }
  [[nodiscard]] D6CampaignSnapshot snapshot() const noexcept;
  [[nodiscard]] std::array<high_dimensions::HighDimensionRoutePreview,
                           high_dimensions::kHighDimensionSessionRoutePreviewCount>
  route_previews() const noexcept { return authority_.route_previews(); }
  [[nodiscard]] high_dimensions::HighDimensionTransitionPreview
  transition_preview() const noexcept { return authority_.transition_preview(); }
  [[nodiscard]] universe::progression::high_dimensions::HighDimensionProjectionContract
  projection_contract() const noexcept { return authority_.projection_contract(); }
  [[nodiscard]] bool export_transcript(D6Transcript& output) const noexcept;
  [[nodiscard]] bool export_persistence_image(
      D6CampaignPersistenceImage& output) const noexcept;
  // Exposes only a shared immutable owner to the downstream persistence
  // consumer.  The caller cannot mutate the retained predecessor or SAV-004
  // source/successor bytes through this contract.
  [[nodiscard]] bool export_persistence_material(
      std::shared_ptr<const D6CampaignPersistenceMaterialV1>& output) const
      noexcept;
  [[nodiscard]] LATTICEWAKE_D6_INTERNAL_VISIBILITY
  high_dimensions::HighDimensionIntentReceipt submit(
      const high_dimensions::HighDimensionIntent& intent) noexcept;

 private:
  friend class ::latticewake::sim::Simulation;
  // Candidate construction, policy admission, proposal sealing, external
  // verification, and D6 activation all finish before this object changes.
  // Only Simulation's already-private raw primitive can invoke the commit.
  [[nodiscard]] LATTICEWAKE_D6_INTERNAL_VISIBILITY D5ToD6CutoverStatus cut_over(
      const D4ToD5CampaignCutover& predecessor,
      const D5ToD6CutoverRequest& request) noexcept;
  // Only Simulation's cold-import composition may call this raw reconstruction
  // primitive. It receives a pre-admitted climate image from that owner; a
  // public caller could otherwise bypass the complete source/target climate
  // re-admission performed at the Simulation boundary.
  [[nodiscard]] LATTICEWAKE_D6_INTERNAL_VISIBILITY D6CampaignImportStatus
  import_persistence_image(
      const D4ToD5CampaignCutover& predecessor,
      const D6CampaignPersistenceImage& image,
      const D6CampaignColdImportRequest& request) noexcept;
  [[nodiscard]] static std::uint64_t compute_hash(
      std::uint64_t predecessor_campaign_hash,
      const D5SessionStateImage& predecessor_state,
      const D6ProgressionProposalV1& proposal,
      const high_dimensions::HighDimensionSessionAuthority& authority,
      const std::array<D6TranscriptEntry, kMaximumD6TranscriptEntries>&
          transcript,
      std::size_t transcript_count) noexcept;

  bool active_ = false;
  std::uint64_t predecessor_campaign_hash_ = 0U;
  // The complete immutable campaign image replaces a duplicate mutable D5
  // session.  It contains the D5 state only as frozen predecessor evidence
  // and provides the exact root required to encode a later D6 package.
  std::shared_ptr<const D6CampaignPersistenceMaterialV1> persistence_material_{};
  D6ProgressionProposalV1 proposal_{};
  high_dimensions::HighDimensionSessionAuthority authority_{};
  std::array<D6TranscriptEntry, kMaximumD6TranscriptEntries> transcript_{};
  std::size_t transcript_count_ = 0U;
  std::uint64_t canonical_hash_ = 0U;
};

// Raw D6 proposal/import seams are deliberately inaccessible through
// `Simulation` in production.  This narrowly named test adapter is the only
// source-level escape hatch retained for hostile and allocation controls that
// must exercise the underlying authority directly.  It is not an ABI or a
// gameplay composition surface; production code must use product_trust.
namespace test_access {
struct SimulationD6RawAccessV1 final {
  [[nodiscard]] static D5ToD6CutoverStatus cut_over(
      ::latticewake::sim::Simulation& simulation,
      const D5ToD6CutoverRequest& request) noexcept;
  [[nodiscard]] static D6CampaignImportStatus import_state(
      ::latticewake::sim::Simulation& simulation,
      const CampaignStateImage& predecessor,
      const D6CampaignPersistenceImage& image,
      const D6CampaignColdImportRequest& request) noexcept;
};
}  // namespace test_access

static_assert(sizeof(D6CampaignState) <= 24U * 1024U,
              "D6 campaign authority must remain a bounded in-memory state");
static_assert(sizeof(D6CampaignPersistenceImage) <= 32U * 1024U,
              "D6 persistence image must remain bounded independently of saves");

}  // namespace latticewake::sim::progression::d6::v1

#undef LATTICEWAKE_D6_INTERNAL_VISIBILITY
