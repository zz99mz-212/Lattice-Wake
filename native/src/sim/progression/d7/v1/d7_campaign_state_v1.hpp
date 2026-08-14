#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "sim/progression/d7/v1/d7_progression_adapter_v1.hpp"

namespace latticewake::sim {
class Simulation;
}
#if defined(LATTICEWAKE_D7_TEST_ONLY)
namespace latticewake::tests::d7::v1 {
struct D7CampaignTestAccessV1;
}
#endif

namespace latticewake::sim::progression::d7::v1 {

constexpr std::uint32_t kD7CampaignStateVersionV1 = 1U;
constexpr std::uint32_t kD7CampaignPersistenceImageVersionV1 = 1U;
// Current production policy: two selections (initial plus forced reroute) and
// two commit/settle pairs.  A wider/repeatable policy needs segmented replay.
constexpr std::size_t kMaximumD7TranscriptEntriesV1 = 6U;

enum class D7IntentStatusV1 : std::uint8_t {
  Committed = 0U,
  NotActive,
  ObjectiveComplete,
  StaleAuthority,
  RerouteRequired,
  IllegalRoute,
  CutsetClosed,
  IllegalTransition,
  IllegalTransit,
  TransitNotDue,
  TranscriptCapacityExceeded,
  InternalFailure,
};

struct D7IntentV1 final {
  high_dimensions::HighDimensionIntentKind kind =
      high_dimensions::HighDimensionIntentKind::SelectRoute;
  std::uint64_t route_id = 0U;
  std::uint64_t transition_id = 0U;
  std::uint64_t authority_head = 0U;
  std::uint64_t target_tick = 0U;

  friend constexpr bool operator==(const D7IntentV1&, const D7IntentV1&) =
      default;
};

struct D7IntentReceiptV1 final {
  D7IntentStatusV1 status = D7IntentStatusV1::NotActive;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t committed_tick = 0U;
};

struct D7CutsetStateV1 final {
  std::uint32_t version = kD7CutsetPolicyVersionV1;
  std::uint64_t epoch = 0U;
  std::uint8_t closed_cutset_id = 0U;
  std::uint8_t pending_cutset_id = 0U;
  bool reroute_required = false;
  std::uint8_t reroute_count = 0U;
  std::uint64_t challenged_route_id = 0U;

  friend constexpr bool operator==(const D7CutsetStateV1&,
                                   const D7CutsetStateV1&) = default;
};

struct D7TranscriptEntryV1 final {
  D7IntentV1 intent{};
  std::uint64_t canonical_hash = 0U;
};

struct D7TranscriptV1 final {
  std::uint32_t version = kD7CampaignStateVersionV1;
  std::uint32_t entry_count = 0U;
  std::array<D7TranscriptEntryV1, kMaximumD7TranscriptEntriesV1> entries{};
  std::uint64_t final_canonical_hash = 0U;
};

struct D7RoutePreviewV1 final {
  high_dimensions::HighDimensionRoutePreview route{};
  std::uint8_t cutset_id = 0U;
  bool cutset_closed = false;
  bool reroute_required = false;
};

struct D7TransitionPreviewV1 final {
  high_dimensions::HighDimensionTransitionPreview transition{};
  bool cutset_closed = false;
  bool reroute_required = false;
};

struct D7CampaignSnapshotV1 final {
  bool active = false;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t predecessor_d6_canonical_hash = 0U;
  high_dimensions::HighDimensionSnapshot topology{};
  D7CutsetStateV1 cutsets{};
  std::uint32_t transcript_entry_count = 0U;
};

struct D7CampaignPersistenceImageV1 final {
  std::uint32_t version = kD7CampaignPersistenceImageVersionV1;
  std::uint64_t predecessor_d6_canonical_hash = 0U;
  std::uint64_t predecessor_d6_session_image_digest = 0U;
  std::uint64_t predecessor_d6_proposal_digest = 0U;
  persistence::migrations::high_dimensions::MigrationReceipt
      predecessor_d6_migration{};
  std::array<std::byte, 32U> predecessor_d6_wire_sha256{};
  std::uint64_t proposal_digest = 0U;
  persistence::migrations::high_dimensions::MigrationReceipt migration{};
  high_dimensions::HighDimensionSessionImage session{};
  D7CutsetStateV1 cutsets{};
  D7TranscriptV1 transcript{};
  std::uint64_t canonical_hash = 0U;
};

struct D7CampaignPersistenceMaterialV1 final {
  std::vector<std::byte> predecessor_d6_wire{};
  persistence::migrations::high_dimensions::MigrationResult migration{};
};

enum class D7CutoverStatusV1 : std::uint8_t {
  CutOver = 0U,
  AlreadyActive,
  Cancelled,
  InvalidProposal,
  InvalidPredecessorWire,
  InvalidMigration,
  ActivationRejected,
  AllocationFailure,
};

enum class D7ImportStatusV1 : std::uint8_t {
  Imported = 0U,
  Cancelled,
  UnsupportedVersion,
  InvalidImage,
  ActivationRejected,
  TranscriptRejected,
  HashMismatch,
  AllocationFailure,
};

class D7CampaignStateV1 final {
 public:
  [[nodiscard]] bool active() const noexcept { return active_; }
  [[nodiscard]] std::uint64_t canonical_hash() const noexcept {
    return canonical_hash_;
  }
  [[nodiscard]] D7CampaignSnapshotV1 snapshot() const noexcept;
  [[nodiscard]] std::array<D7RoutePreviewV1, 2U> route_previews() const
      noexcept;
  [[nodiscard]] D7TransitionPreviewV1 transition_preview() const noexcept;
  [[nodiscard]] D7IntentReceiptV1 submit(const D7IntentV1& intent) noexcept;
  [[nodiscard]] bool export_persistence_image(
      D7CampaignPersistenceImageV1& output) const noexcept;
  [[nodiscard]] bool export_persistence_material(
      std::shared_ptr<const D7CampaignPersistenceMaterialV1>& output) const
      noexcept;

 private:
  friend class ::latticewake::sim::Simulation;
#if defined(LATTICEWAKE_D7_TEST_ONLY)
  // The implementation and focused test compile together under this macro.
  // No production archive or product consumer may define it.
  friend struct ::latticewake::tests::d7::v1::D7CampaignTestAccessV1;
#endif

  [[nodiscard]] D7CutoverStatusV1 cut_over(
      const D7ProgressionBundleV1& bundle,
      bool cancellation_requested = false) noexcept;
  [[nodiscard]] D7ImportStatusV1 import_persistence_image(
      const D7ProgressionBundleV1& bundle,
      const D7CampaignPersistenceImageV1& image,
      bool cancellation_requested = false) noexcept;
  [[nodiscard]] std::uint64_t compute_hash() const noexcept;
  [[nodiscard]] const universe::progression::high_dimensions::
      HighDimensionTransition* policy_transition(std::uint64_t id) const
      noexcept;
  [[nodiscard]] D7IntentReceiptV1 reject(D7IntentStatusV1 status) const
      noexcept;
  [[nodiscard]] D7IntentReceiptV1 submit_in_place(
      const D7IntentV1& intent) noexcept;

  bool active_ = false;
  std::uint64_t predecessor_d6_canonical_hash_ = 0U;
  std::array<std::byte, 32U> predecessor_d6_wire_sha256_{};
  D7ProgressionProposalV1 proposal_{};
  std::shared_ptr<const D7ProductionPolicyV1> production_{};
  high_dimensions::HighDimensionSessionAuthority authority_{};
  D7CutsetStateV1 cutsets_{};
  std::array<D7TranscriptEntryV1, kMaximumD7TranscriptEntriesV1> transcript_{};
  std::uint32_t transcript_count_ = 0U;
  std::shared_ptr<const D7CampaignPersistenceMaterialV1> material_{};
  std::uint64_t canonical_hash_ = 0U;
};

static_assert(sizeof(D7CampaignPersistenceImageV1) <= 16U * 1024U);
static_assert(sizeof(D7CampaignStateV1) <= 32U * 1024U);

}  // namespace latticewake::sim::progression::d7::v1
