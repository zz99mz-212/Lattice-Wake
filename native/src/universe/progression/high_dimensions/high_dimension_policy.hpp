#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "universe/coordinate.hpp"
#include "universe/seams/seam.hpp"

namespace latticewake::universe::progression::high_dimensions {

constexpr std::uint32_t kHighDimensionPolicyVersion = 1U;
constexpr std::uint32_t kHighDimensionAdmissionVersion = 1U;
constexpr std::size_t kHighDimensionPolicyCount = 7U;
constexpr std::size_t kMaximumHighDimensionNodes = 16U;
constexpr std::size_t kMaximumHighDimensionTransitions = 24U;
constexpr std::size_t kHighDimensionRouteCount = 2U;
constexpr std::size_t kMaximumHighDimensionRouteSteps = 8U;
constexpr std::size_t kMaximumHighDimensionCanonicalBytes = 16U * 1024U;
constexpr std::uint32_t kMaximumHighDimensionResidentBytes = 64U * 1024U;

struct HighDimensionAuthorityHeads final {
  std::uint64_t universe_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;

  friend constexpr bool
  operator==(const HighDimensionAuthorityHeads &,
             const HighDimensionAuthorityHeads &) = default;
};

// Each value describes how a literal spatial axis changes play. These are not
// semantic coordinates: time, threat, faction, and history remain laws or
// state evaluated over the spatial topology.
enum class AxisGameplayMeaning : std::uint8_t {
  OrderedCompositionOffset = 6,
  AxialCutsetBypassOffset = 7,
  DisjointPlaneCoordinationOffset = 8,
  PinnedFoldChainOffset = 9,
  EnergyTimeChainOffset = 10,
  HostileCutsetCounterrouteOffset = 11,
  FinalUniverseClosureOffset = 12,
};

enum class EscalationMechanic : std::uint8_t {
  OrderedSeamComposition = 6,
  ChangingAxialCutset = 7,
  DisjointPlanePairs = 8,
  PinnedThreeFoldRoute = 9,
  FourTransitionTradeoff = 10,
  HostileDualCutsets = 11,
  AllAxesFinalObjective = 12,
};

[[nodiscard]] constexpr std::string_view
axis_gameplay_meaning(AxisGameplayMeaning meaning) noexcept {
  switch (meaning) {
  case AxisGameplayMeaning::OrderedCompositionOffset:
    return "literal lattice-cell offset separating non-commuting seam orders";
  case AxisGameplayMeaning::AxialCutsetBypassOffset:
    return "literal lattice-cell offset around a changing axial cutset";
  case AxisGameplayMeaning::DisjointPlaneCoordinationOffset:
    return "literal lattice-cell offset coupling routes through disjoint plane "
           "pairs";
  case AxisGameplayMeaning::PinnedFoldChainOffset:
    return "literal lattice-cell offset required by a pinned three-fold route";
  case AxisGameplayMeaning::EnergyTimeChainOffset:
    return "literal lattice-cell offset closing a four-transition energy/time "
           "route";
  case AxisGameplayMeaning::HostileCutsetCounterrouteOffset:
    return "literal lattice-cell offset exposing a counter-route around "
           "hostile cutsets";
  case AxisGameplayMeaning::FinalUniverseClosureOffset:
    return "literal lattice-cell offset closing the final all-axis objective "
           "family";
  }
  return {};
}

struct OperationalAxisContract final {
  std::uint8_t dimension = 0;
  std::uint8_t axis_index = 0;
  std::uint64_t axis_id = 0;
  AxisGameplayMeaning meaning = AxisGameplayMeaning::OrderedCompositionOffset;
  // Coordinates are signed integer lattice cells. spatial_unit_id identifies
  // that unit generation; reference_frame_id identifies the ordered orthogonal
  // basis in which bounds and signs have meaning.
  std::uint64_t spatial_unit_id = 0;
  std::uint64_t reference_frame_id = 0;
  AxisBounds bounds{};
  std::int64_t spawn_coordinate = 0;
  std::int64_t objective_coordinate = 0;
  std::uint16_t required_route_axis_mask = 0;
  std::uint32_t active_coordinate_bytes_per_node = 0;
  std::uint32_t reserved_coordinate_bytes_per_node = 0;

  friend constexpr bool operator==(const OperationalAxisContract &,
                                   const OperationalAxisContract &) = default;
};

enum class HighTransitionKind : std::uint8_t {
  OrdinaryEdge = 1,
  PlaneSeam = 2,
};

struct HighDimensionNode final {
  std::uint64_t id = 0;
  Coordinate coordinate{};

  friend constexpr bool operator==(const HighDimensionNode &,
                                   const HighDimensionNode &) = default;
};

struct HighDimensionTransition final {
  std::uint64_t id = 0;
  HighTransitionKind kind = HighTransitionKind::OrdinaryEdge;
  std::uint64_t from_node_id = 0;
  std::uint64_t to_node_id = 0;
  std::uint8_t plane_axis_a = 0;
  std::uint8_t plane_axis_b = 0;
  std::uint8_t cutset_id = 0;
  OccupancyPolicy occupancy_policy = OccupancyPolicy::Reject;
  AiAffordance ai_affordance = AiAffordance::Forbidden;
  std::uint64_t allowed_actor_mask = 0;
  std::uint64_t preview_schema_id = 0;
  std::uint64_t preview_lifetime_ticks = 0;
  std::uint64_t energy_cost = 0;
  std::uint64_t transit_ticks = 0;
  std::uint64_t cooldown_ticks = 0;
  std::uint32_t risk_basis_points = 0;

  friend constexpr bool operator==(const HighDimensionTransition &,
                                   const HighDimensionTransition &) = default;
};

struct HighDimensionRouteMetrics final {
  std::uint64_t energy_cost = 0;
  std::uint64_t transit_ticks = 0;
  std::uint64_t cooldown_ticks = 0;
  std::uint32_t maximum_risk_basis_points = 0;
  std::uint8_t fold_count = 0;
  std::uint8_t added_axis_steps = 0;
  std::uint16_t touched_axis_mask = 0;
  std::uint8_t distinct_cutset_count = 0;

  friend constexpr bool operator==(const HighDimensionRouteMetrics &,
                                   const HighDimensionRouteMetrics &) = default;
};

struct HighDimensionRoute final {
  std::uint64_t route_id = 0;
  std::uint8_t step_count = 0;
  std::array<std::uint64_t, kMaximumHighDimensionRouteSteps> transition_ids{};
  HighDimensionRouteMetrics expected_metrics{};

  friend constexpr bool operator==(const HighDimensionRoute &,
                                   const HighDimensionRoute &) = default;
};

struct HighDimensionFeasibility final {
  // Exactly one route must meet the deadline and exactly the other route must
  // satisfy both energy and risk limits.
  std::uint64_t deadline_transit_ticks = 0;
  std::uint64_t constrained_energy_budget = 0;
  std::uint32_t constrained_risk_budget_basis_points = 0;

  friend constexpr bool operator==(const HighDimensionFeasibility &,
                                   const HighDimensionFeasibility &) = default;
};

enum HighProjectionDisclosure : std::uint64_t {
  HighProjectionCoordinateLabels = UINT64_C(1) << 0U,
  HighProjectionHiddenAxisContours = UINT64_C(1) << 1U,
  HighProjectionRouteRibbons = UINT64_C(1) << 2U,
  HighProjectionPlaneSequence = UINT64_C(1) << 3U,
  HighProjectionCostTimeThreat = UINT64_C(1) << 4U,
  HighProjectionCounterplayWindow = UINT64_C(1) << 5U,
  HighProjectionLowFidelityTable = UINT64_C(1) << 6U,
};

enum class ProjectionCounterplay : std::uint8_t {
  InspectThenCommit = 1,
  ReplanAgainstCutset,
  ComparePairedThreats,
  PinIntermediateCoordinates,
  BudgetEnergyAndArrival,
  RevealCounterroute,
  BoundedAllAxisSummary,
};

struct HighDimensionProjectionContract final {
  std::uint32_t version = 1U;
  std::uint64_t schema_id = 0;
  std::array<std::uint8_t, 3> view_axes{};
  std::array<std::int8_t, 3> view_signs{};
  std::uint16_t hidden_axis_mask = 0;
  std::uint8_t required_route_previews = 0;
  std::uint8_t maximum_simultaneous_choices = 0;
  ProjectionCounterplay counterplay = ProjectionCounterplay::InspectThenCommit;
  std::uint64_t counterplay_window_ticks = 0;
  std::uint64_t disclosure_flags = 0;

  friend constexpr bool
  operator==(const HighDimensionProjectionContract &,
             const HighDimensionProjectionContract &) = default;
};

// Logical active storage is canonical and excludes compiler padding. It is
// linear in resident records and route steps, never in the bounds hypervolume.
struct HighDimensionStorageContract final {
  std::uint32_t resident_coordinate_bytes = 0;
  std::uint32_t reserved_coordinate_bytes = 0;
  std::uint32_t resident_topology_bytes = 0;
  std::uint32_t resident_route_bytes = 0;
  std::uint32_t maximum_resident_bytes = 0;
  std::uint32_t maximum_canonical_policy_bytes = 0;
  std::uint16_t plane_count = 0;
  std::uint16_t resident_node_count = 0;
  std::uint16_t resident_transition_count = 0;

  friend constexpr bool
  operator==(const HighDimensionStorageContract &,
             const HighDimensionStorageContract &) = default;
};

struct HighDimensionPolicy final {
  std::uint32_t version = kHighDimensionPolicyVersion;
  AxisSchema predecessor_schema{};
  AxisSchema successor_schema{};
  HighDimensionAuthorityHeads heads{};
  EscalationMechanic mechanic = EscalationMechanic::OrderedSeamComposition;
  OperationalAxisContract added_axis{};
  std::uint64_t start_node_id = 0;
  std::uint64_t objective_node_id = 0;
  std::uint64_t completion_event_identity = 0;
  std::uint32_t completion_event_version = 0;
  std::uint8_t node_count = 0;
  std::array<HighDimensionNode, kMaximumHighDimensionNodes> nodes{};
  std::uint8_t transition_count = 0;
  std::array<HighDimensionTransition, kMaximumHighDimensionTransitions>
      transitions{};
  std::array<HighDimensionRoute, kHighDimensionRouteCount> routes{};
  HighDimensionFeasibility feasibility{};
  HighDimensionProjectionContract projection{};
  HighDimensionStorageContract storage{};
  // Canonical encoding masks this field to zero.
  std::uint64_t policy_digest = 0;
};

struct HighDimensionCanonicalBytes final {
  std::size_t size = 0;
  std::array<std::byte, kMaximumHighDimensionCanonicalBytes> bytes{};

  friend constexpr bool
  operator==(const HighDimensionCanonicalBytes &,
             const HighDimensionCanonicalBytes &) = default;
};

enum class HighDimensionStatus : std::uint8_t {
  Valid = 0,
  UnsupportedVersion,
  UnsupportedDimension,
  InvalidPredecessorSchema,
  InvalidSuccessorSchema,
  PrefixNotPreserved,
  InvalidAuthorityHeads,
  InvalidAxisContract,
  MissingIdentity,
  CapacityExceeded,
  DirtyInactiveRecord,
  UnstableRecordOrder,
  InvalidNode,
  InvalidTransition,
  ArithmeticOverflow,
  InvalidRoute,
  RouteDoesNotUseAddedAxis,
  RouteMetricsMismatch,
  RoutesNotStrategicallyDistinct,
  FeasibilityMismatch,
  ObjectiveNotReachable,
  AblationDidNotFail,
  QuotientDoesNotCollide,
  InvalidMechanicProof,
  InvalidProjectionContract,
  InvalidStorageContract,
  CanonicalEncodingOverflow,
  PolicyDigestMismatch,
};

struct HighDimensionAdmission final {
  std::uint32_t version = 0;
  HighDimensionStatus status = HighDimensionStatus::UnsupportedVersion;
  std::uint8_t dimension = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t evidence_head = 0;
  HighDimensionAuthorityHeads heads{};
  std::array<HighDimensionRouteMetrics, kHighDimensionRouteCount>
      route_metrics{};
  bool objective_reachable = false;
  bool fixed_slice_unreachable = false;
  bool quotient_collision = false;
  std::uint16_t visited_nodes = 0;
  std::uint16_t examined_transitions = 0;
  std::uint32_t resident_bytes = 0;
  HighDimensionCanonicalBytes canonical_policy{};

  friend constexpr bool operator==(const HighDimensionAdmission &,
                                   const HighDimensionAdmission &) = default;
};

[[nodiscard]] bool
encode_high_dimension_policy(const HighDimensionPolicy &policy,
                             HighDimensionCanonicalBytes &output) noexcept;
[[nodiscard]] std::uint64_t compute_high_dimension_policy_digest(
    const HighDimensionPolicy &policy) noexcept;
[[nodiscard]] bool
high_dimension_policy_equal(const HighDimensionPolicy &left,
                            const HighDimensionPolicy &right) noexcept;
[[nodiscard]] HighDimensionStatus
admit_high_dimension_policy(const HighDimensionPolicy &policy,
                            HighDimensionAdmission &output) noexcept;
[[nodiscard]] bool
high_dimension_admission_matches(const HighDimensionAdmission &admission,
                                 const HighDimensionPolicy &policy) noexcept;

} // namespace latticewake::universe::progression::high_dimensions
