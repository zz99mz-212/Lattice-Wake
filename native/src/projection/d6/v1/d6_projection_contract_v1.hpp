#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sim/progression/d6/v1/d6_campaign_state_v1.hpp"

namespace latticewake::projection::d6::v1 {

// D6-PROJ-READ-001 is a copied readability contract.  It cannot submit an
// intent, retain a simulation pointer, or mint an activation capability.  Its
// only canonical inputs are value copies made by the D6 campaign owner.
constexpr std::uint32_t kD6ProjectionContractVersionV1 = 1U;
constexpr std::size_t kD6ProjectionAxisCountV1 = 6U;
constexpr std::size_t kD6ProjectionRoutePageCapacityV1 =
    sim::progression::high_dimensions::kHighDimensionSessionRoutePreviewCount;
constexpr std::uint16_t kD6ProjectionAllAxisMaskV1 =
    (UINT16_C(1) << kD6ProjectionAxisCountV1) - UINT16_C(1);

// This is a display working-page allocation, not a world, route, or content
// limit.  A later ABI can expose continuation pages while preserving this
// deterministic, pointer-free first page and its resource budget.
constexpr std::uint16_t kD6ProjectionMinimumWorkUnitsV1 =
    static_cast<std::uint16_t>(kD6ProjectionAxisCountV1 +
                               kD6ProjectionRoutePageCapacityV1 + 2U);
constexpr std::uint16_t kD6ProjectionMaximumWorkUnitsV1 = 64U;

enum class D6ProjectionStatusV1 : std::uint8_t {
  ProposalPublished = 0U,
  Published,
  Cancelled,
  InvalidRequest,
  MissingTrustedAdmission,
  InvalidTrustedAdmission,
  NotActiveD6,
  StaleCampaignHash,
  StaleAuthorityHead,
  InvalidAxisDisclosure,
  InvalidRouteFacts,
  InvalidTransitionFacts,
  BudgetExceeded,
  ArithmeticOverflow,
};

enum class D6AxisSemanticV1 : std::uint8_t {
  X1TraversalSpine = 1U,
  X2LateralBypass = 2U,
  X3Elevation = 3U,
  X4FoldDepth = 4U,
  X5CounterfoldPursuitPhase = 5U,
  X6OrderedSeamComposition = 6U,
};

// IDs deliberately name presentational meanings, not artwork or localized
// strings.  Each event keeps independent text, shape/pattern, audio, and
// haptic identities so a missing channel cannot erase a warning.
enum class D6TextCueV1 : std::uint16_t {
  None = 0U,
  DimensionSix = 1U,
  X1TraversalSpine = 2U,
  X2LateralBypass = 3U,
  X3Elevation = 4U,
  X4FoldDepth = 5U,
  X5CounterfoldPursuitPhase = 6U,
  X6OrderedSeamComposition = 7U,
  RouteAvailable = 8U,
  RouteSelected = 9U,
  PlanePreview = 10U,
  ArrivalPreview = 11U,
  TransitPending = 12U,
};

enum class D6ShapePatternCueV1 : std::uint16_t {
  None = 0U,
  SixAxisLattice = 1U,
  SpineLine = 2U,
  BypassChevron = 3U,
  ElevationRung = 4U,
  FoldDepthContour = 5U,
  CounterfoldRibbon = 6U,
  OrderedSeamBraid = 7U,
  RouteRibbon = 8U,
  SelectedRouteMarker = 9U,
  PlanePair = 10U,
  ArrivalGate = 11U,
  TransitPulse = 12U,
};

enum class D6AudioCueV1 : std::uint16_t {
  None = 0U,
  DimensionEntered = 1U,
  AxisX1 = 2U,
  AxisX2 = 3U,
  AxisX3 = 4U,
  AxisX4 = 5U,
  AxisX5 = 6U,
  AxisX6 = 7U,
  RouteAvailable = 8U,
  RouteSelected = 9U,
  PlanePreview = 10U,
  ArrivalPreview = 11U,
  TransitPending = 12U,
};

enum class D6HapticCueV1 : std::uint16_t {
  None = 0U,
  DimensionEntered = 1U,
  AxisX1 = 2U,
  AxisX2 = 3U,
  AxisX3 = 4U,
  AxisX4 = 5U,
  AxisX5 = 6U,
  AxisX6 = 7U,
  RouteAvailable = 8U,
  RouteSelected = 9U,
  PlanePreview = 10U,
  ArrivalPreview = 11U,
  TransitPending = 12U,
};

struct D6AccessibleCueIdentityV1 final {
  D6TextCueV1 text = D6TextCueV1::None;
  D6ShapePatternCueV1 shape_pattern = D6ShapePatternCueV1::None;
  D6AudioCueV1 audio = D6AudioCueV1::None;
  D6HapticCueV1 haptic = D6HapticCueV1::None;

  friend constexpr bool operator==(const D6AccessibleCueIdentityV1&,
                                   const D6AccessibleCueIdentityV1&) = default;
};

enum class D6CameraComfortModeV1 : std::uint8_t {
  Anchored = 1U,
  ReducedMotion = 2U,
  AudioFirst = 3U,
};

struct D6CameraComfortV1 final {
  D6CameraComfortModeV1 mode = D6CameraComfortModeV1::Anchored;
  // A presentation view only: never a simulation transform.
  std::array<std::uint8_t, 3U> visible_axes = {0U, 1U, 2U};
  bool lock_horizon = true;
  bool suppress_nonessential_motion = false;
  bool require_textual_plane_summary = true;
  bool require_audio_haptic_mirror = true;

  friend constexpr bool operator==(const D6CameraComfortV1&,
                                   const D6CameraComfortV1&) = default;
};

struct D6AxisDisclosureV1 final {
  std::uint8_t axis_index = 0U;
  D6AxisSemanticV1 semantic = D6AxisSemanticV1::X1TraversalSpine;
  bool hidden_in_3d = false;
  std::int64_t coordinate = 0;
  D6AccessibleCueIdentityV1 cue{};

  friend constexpr bool operator==(const D6AxisDisclosureV1&,
                                   const D6AxisDisclosureV1&) = default;
};

struct D6RouteDisclosureV1 final {
  bool ready = false;
  bool selected = false;
  std::uint64_t route_id = 0U;
  std::uint64_t authority_head = 0U;
  std::uint16_t required_axis_mask = 0U;
  // All values are copied facts from HighDimensionRoutePreview.metrics.
  std::uint64_t energy_cost = 0U;
  std::uint64_t transit_ticks = 0U;
  std::uint64_t cooldown_ticks = 0U;
  std::uint32_t maximum_risk_basis_points = 0U;
  D6AccessibleCueIdentityV1 cue{};

  friend constexpr bool operator==(const D6RouteDisclosureV1&,
                                   const D6RouteDisclosureV1&) = default;
};

struct D6SelectedPlaneDisclosureV1 final {
  bool ready = false;
  std::uint64_t route_id = 0U;
  std::uint64_t transition_id = 0U;
  std::uint64_t authority_head = 0U;
  std::uint16_t affected_axis_mask = 0U;
  std::uint64_t from_node_id = 0U;
  std::uint64_t to_node_id = 0U;
  std::uint64_t energy_cost = 0U;
  std::uint64_t arrival_tick = 0U;
  std::uint64_t cooldown_ticks = 0U;
  std::uint32_t risk_basis_points = 0U;
  D6AccessibleCueIdentityV1 cue{};

  friend constexpr bool operator==(const D6SelectedPlaneDisclosureV1&,
                                   const D6SelectedPlaneDisclosureV1&) = default;
};

// The D6 authority owner creates this from one coherent copied observation.
// It is deliberately values-only: a proposal is inspectable but has no intent
// boundary and can never become canonical state.
struct D6ProjectionFactsV1 final {
  sim::progression::d6::v1::D6CampaignSnapshot campaign{};
  std::array<sim::progression::high_dimensions::HighDimensionRoutePreview,
             kD6ProjectionRoutePageCapacityV1>
      route_page{};
  sim::progression::high_dimensions::HighDimensionTransitionPreview
      selected_transition{};
  std::uint64_t source_generation = 0U;
};

// There is intentionally no issuer in this module.  A dedicated, non-public
// trust owner may define this opaque type in a later versioned integration;
// until then *every* production publication attempt fails closed.
class D6ProjectionTrustedAdmissionV1;

struct D6ProjectionRequestV1 final {
  std::uint32_t version = kD6ProjectionContractVersionV1;
  std::uint64_t expected_campaign_hash = 0U;
  std::uint64_t expected_authority_head = 0U;
  std::uint16_t disclosed_axis_mask = kD6ProjectionAllAxisMaskV1;
  std::uint16_t work_budget = kD6ProjectionMinimumWorkUnitsV1;
  D6CameraComfortV1 camera{};
  bool cancellation_requested = false;
};

struct D6ProjectionSnapshotV1 final {
  std::uint32_t version = kD6ProjectionContractVersionV1;
  std::uint32_t structure_size = 0U;
  bool proposal_only = true;
  std::uint64_t source_generation = 0U;
  std::uint64_t campaign_hash = 0U;
  std::uint64_t authority_head = 0U;
  std::uint64_t tick = 0U;
  std::uint64_t selected_route_id = 0U;
  std::uint8_t next_route_step = 0U;
  bool transit_pending = false;
  D6CameraComfortV1 camera{};
  std::array<D6AxisDisclosureV1, kD6ProjectionAxisCountV1> axes{};
  std::array<D6RouteDisclosureV1, kD6ProjectionRoutePageCapacityV1> routes{};
  D6SelectedPlaneDisclosureV1 selected_plane{};
  D6AccessibleCueIdentityV1 dimension_cue{};

  friend constexpr bool operator==(const D6ProjectionSnapshotV1&,
                                   const D6ProjectionSnapshotV1&) = default;
};

// Tooling and future low-fidelity UI may build a semantic proposal with no
// admission.  The result is visibly marked proposal-only and is not a native
// render frame, ScenePacket, or gameplay authority.
[[nodiscard]] D6ProjectionStatusV1 build_d6_projection_proposal_v1(
    D6ProjectionFactsV1 facts, const D6ProjectionRequestV1& request,
    D6ProjectionSnapshotV1& output) noexcept;

// Production-facing publication is fail-closed until a dedicated trusted
// admission owner exists.  It never upgrades a caller-minted fact copy.
[[nodiscard]] D6ProjectionStatusV1 publish_d6_projection_v1(
    const D6ProjectionFactsV1& facts, const D6ProjectionRequestV1& request,
    const D6ProjectionTrustedAdmissionV1* admission,
    D6ProjectionSnapshotV1& output) noexcept;

static_assert(sizeof(D6ProjectionSnapshotV1) <= 8U * 1024U,
              "D6 readability proposal must remain a bounded working page");

}  // namespace latticewake::projection::d6::v1
