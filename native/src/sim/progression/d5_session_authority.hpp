#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "persistence/migrations/d4_to_d5.hpp"
#include "sim/checkpoint/canonical_state.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "universe/progression/mandatory_axis_policy.hpp"
#include "universe/seams/seam.hpp"

namespace latticewake::sim::progression {

constexpr std::uint32_t kD5SessionVersion = 1U;
constexpr std::uint32_t kD5SessionStateImageVersion = 1U;
constexpr std::size_t kD5RoutePreviewCount =
    universe::progression::kMandatoryRouteCount;

// A presentation consumer must confirm that it can disclose the route and
// hidden-axis material which the admitted D5 policy declares mandatory.  This
// is a capability check, not a render frame and it cannot alter D5 state.
struct D5ProjectionAcceptance final {
  std::uint32_t version = 1U;
  std::uint64_t schema_id = 0;
  std::uint16_t hidden_axis_mask = 0;
  std::uint8_t route_preview_capacity = 0;
  std::uint64_t disclosure_flags = 0;
};

enum class D5BootstrapStatus : std::uint8_t {
  Bootstrapped = 0,
  AlreadyBootstrapped,
  InvalidD4State,
  InvalidCompletionAttestation,
  StaleCompletionAttestation,
  SchemaBridgeUnavailable,
  InvalidMigration,
  InvalidMandatoryAxisProof,
  ProjectionUnavailable,
  AllocationFailure,
};

enum class D5IntentKind : std::uint8_t {
  SelectRoute = 1,
  TraverseOrdinaryEdge,
  CommitSeam,
  SettleTransit,
};

enum class D5IntentStatus : std::uint8_t {
  Committed = 0,
  NotInD5,
  ObjectiveComplete,
  StalePreview,
  IllegalRoute,
  IllegalStep,
  IllegalTransit,
  TransitNotDue,
  ArithmeticOverflow,
};

struct D5RoutePreview final {
  bool ready = false;
  std::uint64_t route_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t start_node_id = 0;
  std::uint64_t objective_node_id = 0;
  universe::progression::RouteMetrics metrics{};
  std::uint8_t required_hidden_axis = 0;
};

struct D5SeamPreview final {
  bool ready = false;
  std::uint64_t route_id = 0;
  std::uint64_t authority_head = 0;
  universe::TransitPlan plan{};
};

struct D5Intent final {
  D5IntentKind kind = D5IntentKind::SelectRoute;
  std::uint64_t route_id = 0;
  std::uint64_t transition_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t target_tick = 0;
};

struct D5Snapshot final {
  bool active = false;
  bool objective_complete = false;
  std::uint64_t tick = 0;
  std::uint64_t canonical_head = 0;
  std::uint64_t node_id = 0;
  std::array<std::int64_t, 5> axes{};
  std::uint64_t energy = 0;
  std::uint64_t selected_route_id = 0;
  std::uint8_t next_route_step = 0;
  universe::ActorTransitState::Phase transit_phase =
      universe::ActorTransitState::Phase::AtNode;
};

// Product cutover carries the actual D4 player record into D5. It is copied
// during bootstrap; this path never mints a replacement champion identity or
// an arbitrary energy reserve.
struct D5InheritedActor final {
  actors::ActorId d4_actor_id{};
  actors::ActorView actor{};
  universe::Coordinate d4_position{};
};

struct D5IntentReceipt final {
  D5IntentStatus status = D5IntentStatus::NotInD5;
  std::uint64_t canonical_head = 0;
  std::uint64_t committed_tick = 0;
};

// Fixed-size, pointer-free session image. The admitted policy remains external
// content authority and is revalidated on import; this image stores only the
// canonical session delta needed for deterministic restart/replay recovery.
struct D5SessionStateImage final {
  std::uint32_t version = kD5SessionStateImageVersion;
  bool active = false;
  bool objective_complete = false;
  std::uint64_t d4_state_digest = 0;
  std::uint64_t migration_destination_digest = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t canonical_head = 0;
  std::uint64_t tick = 0;
  universe::ActorTransitState actor{};
  std::uint64_t selected_route_id = 0;
  std::uint8_t next_route_step = 0;
  std::uint64_t image_digest = 0;
};

enum class D5StateImportStatus : std::uint8_t {
  Imported = 0,
  AlreadyActive,
  UnsupportedVersion,
  DigestMismatch,
  PolicyMismatch,
  ProjectionUnavailable,
  InvalidState,
};

[[nodiscard]] std::uint64_t compute_d5_session_state_image_digest(
    const D5SessionStateImage &image) noexcept;

class D5SessionAuthority final {
public:
  D5SessionAuthority() noexcept = default;

  // Validates all variable-size migration material before assembling a fixed
  // candidate.  `d4_state`, attestation, and migration result are input-only;
  // a rejection or caller cancellation therefore leaves their bytes exact.
  [[nodiscard]] D5BootstrapStatus
  bootstrap(const checkpoint::CanonicalBaseState &d4_state,
            const D4CompletionAttestation &completion,
            const persistence::migrations::MigrationResult &migration,
            const universe::progression::MandatoryAxisPolicy &policy,
            const universe::progression::MandatoryAxisAdmission &admission,
            const D5ProjectionAcceptance &projection) noexcept;

  [[nodiscard]] D5BootstrapStatus
  bootstrap_inherited(const checkpoint::CanonicalBaseState &d4_state,
                      const D4CompletionAttestation &completion,
                      const persistence::migrations::MigrationResult &migration,
                      const universe::progression::MandatoryAxisPolicy &policy,
                      const universe::progression::MandatoryAxisAdmission &admission,
                      const D5ProjectionAcceptance &projection,
                      const D5InheritedActor &inherited) noexcept;

  // Explicit no-reservation cancellation for the pre-cutover handoff.  It
  // deliberately has no non-const authority state and only accepts a receipt
  // structurally bound to the supplied D4 snapshot.
  [[nodiscard]] static bool
  cancel_before_bootstrap(const checkpoint::CanonicalBaseState &d4_state,
                          const D4CompletionAttestation &completion) noexcept;

  [[nodiscard]] bool d5_active() const noexcept { return active_; }
  [[nodiscard]] D5Snapshot snapshot() const noexcept;
  [[nodiscard]] std::array<D5RoutePreview, kD5RoutePreviewCount>
  route_previews() const noexcept;
  [[nodiscard]] D5SeamPreview
  preview_seam(std::uint64_t route_id) const noexcept;
  [[nodiscard]] D5IntentReceipt submit(const D5Intent &intent) noexcept;
  [[nodiscard]] bool export_state(D5SessionStateImage &output) const noexcept;
  [[nodiscard]] D5StateImportStatus
  import_state(const D5SessionStateImage &image,
               const universe::progression::MandatoryAxisPolicy &policy,
               const universe::progression::MandatoryAxisAdmission &admission,
               const D5ProjectionAcceptance &projection) noexcept;

private:
  [[nodiscard]] D5IntentReceipt reject(D5IntentStatus status) const noexcept;
  [[nodiscard]] const universe::progression::RouteWitness *
  find_route(std::uint64_t route_id) const noexcept;
  [[nodiscard]] const universe::TopologyNode *
  find_node(std::uint64_t node_id) const noexcept;
  [[nodiscard]] const universe::SeamDefinition *
  find_seam(std::uint64_t seam_id) const noexcept;
  [[nodiscard]] universe::ActorTransitState actor_state() const noexcept;
  void adopt_actor_state(const universe::ActorTransitState &actor) noexcept;
  void advance_head() noexcept;

  bool active_ = false;
  bool objective_complete_ = false;
  universe::progression::MandatoryAxisPolicy policy_{};
  std::uint64_t d4_state_digest_ = 0;
  std::uint64_t migration_destination_digest_ = 0;
  std::uint64_t canonical_head_ = 0;
  std::uint64_t actor_id_ = 1U;
  std::uint8_t actor_class_ = 0U;
  std::uint64_t tick_ = 0;
  std::uint64_t node_id_ = 0;
  std::array<std::int64_t, 5> axes_{};
  std::uint64_t energy_ = 0;
  std::uint64_t cooldown_until_tick_ = 0;
  std::uint64_t actor_state_head_ = 1;
  std::uint64_t selected_route_id_ = 0;
  std::uint8_t next_route_step_ = 0;
  universe::ActorTransitState::Phase phase_ =
      universe::ActorTransitState::Phase::AtNode;
  std::uint64_t active_seam_id_ = 0;
  universe::Coordinate transit_origin_{};
  std::uint64_t origin_node_id_ = 0;
  universe::Coordinate pending_destination_{};
  std::uint64_t pending_destination_node_id_ = 0;
  std::uint64_t departure_tick_ = 0;
  std::uint64_t arrival_tick_ = 0;
  universe::OccupancyPolicy pending_occupancy_policy_ =
      universe::OccupancyPolicy::Reject;
};

} // namespace latticewake::sim::progression
