#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "universe/coordinate.hpp"
#include "universe/seams/seam.hpp"
#include "universe/topology/sparse_topology.hpp"

namespace latticewake::universe::progression {

// DIM-005A is deliberately a small resident-world admission contract.  These
// are per-policy bounds, not campaign or universe population caps.  A streamed
// world admits another independently bounded policy rather than allocating a
// dense D-dimensional volume.
constexpr std::uint32_t kMandatoryAxisPolicyVersion = 1U;
constexpr std::uint32_t kMandatoryAxisAdmissionVersion = 1U;
constexpr std::size_t kMaximumPolicyNodes = 16U;
constexpr std::size_t kMaximumPolicyEdges = 24U;
constexpr std::size_t kMaximumPolicySeams = 8U;
constexpr std::size_t kMandatoryRouteCount = 2U;
constexpr std::size_t kMaximumRouteSteps = 8U;
constexpr std::size_t kMaximumCanonicalPolicyBytes = 16U * 1024U;

struct AuthorityHeads final {
  std::uint64_t universe_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;

  friend constexpr bool operator==(const AuthorityHeads&,
                                   const AuthorityHeads&) = default;
};

enum class RouteStepKind : std::uint8_t {
  OrdinaryEdge = 1,
  Seam = 2,
};

struct RouteStep final {
  RouteStepKind kind = RouteStepKind::OrdinaryEdge;
  std::uint64_t transition_id = 0;
  std::uint64_t from_node_id = 0;
  std::uint64_t to_node_id = 0;

  friend constexpr bool operator==(const RouteStep&, const RouteStep&) = default;
};

struct RouteMetrics final {
  std::uint64_t energy_cost = 0;
  std::uint64_t transit_ticks = 0;
  std::uint64_t cooldown_ticks = 0;
  std::uint32_t maximum_risk_basis_points = 0;
  std::uint16_t ordinary_steps = 0;
  std::uint16_t added_axis_steps = 0;

  friend constexpr bool operator==(const RouteMetrics&, const RouteMetrics&) = default;
};

struct RouteWitness final {
  std::uint64_t route_id = 0;
  std::uint8_t step_count = 0;
  std::array<RouteStep, kMaximumRouteSteps> steps{};
  // These values are assertions. Admission recomputes them from the admitted
  // topology and seams and rejects any authored mismatch.
  RouteMetrics expected_metrics{};

  friend constexpr bool operator==(const RouteWitness&,
                                   const RouteWitness&) = default;
};

struct FeasibilityContract final {
  // Exactly one route must meet the deadline. Exactly the other route must
  // meet both conservative energy and risk limits.
  std::uint64_t deadline_transit_ticks = 0;
  std::uint64_t constrained_energy_budget = 0;
  std::uint32_t constrained_risk_budget_basis_points = 0;

  friend constexpr bool operator==(const FeasibilityContract&,
                                   const FeasibilityContract&) = default;
};

enum ProjectionDisclosure : std::uint64_t {
  ProjectionCoordinateLabels = UINT64_C(1) << 0U,
  ProjectionHiddenAxisContours = UINT64_C(1) << 1U,
  ProjectionRouteRibbons = UINT64_C(1) << 2U,
  ProjectionPlaneIdentity = UINT64_C(1) << 3U,
  ProjectionCostAndThreat = UINT64_C(1) << 4U,
};

struct ProjectionContract final {
  std::uint32_t version = 1U;
  std::uint64_t schema_id = 0;
  std::array<std::uint8_t, 3> view_axes{};
  std::array<std::int8_t, 3> view_signs{};
  std::uint16_t hidden_axis_mask = 0;
  std::uint8_t required_route_previews = 0;
  std::uint64_t disclosure_flags = 0;

  friend constexpr bool operator==(const ProjectionContract&,
                                   const ProjectionContract&) = default;
};

// This records logical active storage separately from the already-reserved
// twelve-axis payload. No compiler object layout is part of this contract.
struct StorageContract final {
  std::uint32_t active_coordinate_axis_bytes = 0;
  std::uint32_t reserved_coordinate_axis_bytes = 0;
  std::uint16_t plane_count = 0;
  std::uint16_t resident_node_count = 0;
  std::uint16_t resident_edge_count = 0;
  std::uint16_t resident_seam_count = 0;
  std::uint32_t maximum_canonical_policy_bytes = 0;

  friend constexpr bool operator==(const StorageContract&,
                                   const StorageContract&) = default;
};

struct MandatoryAxisPolicy final {
  std::uint32_t version = kMandatoryAxisPolicyVersion;
  AxisSchema predecessor_schema{};
  AxisSchema successor_schema{};
  AuthorityHeads heads{};

  std::uint8_t added_axis_index = 0;
  std::uint64_t added_axis_id = 0;
  AxisBounds added_axis_bounds{};
  std::int64_t added_axis_spawn_coordinate = 0;

  std::uint64_t start_node_id = 0;
  std::uint64_t objective_node_id = 0;
  std::uint64_t completion_event_identity = 0;
  std::uint32_t completion_event_version = 0;

  std::uint8_t node_count = 0;
  std::array<TopologyNode, kMaximumPolicyNodes> nodes{};
  std::uint8_t edge_count = 0;
  std::array<OrdinaryEdge, kMaximumPolicyEdges> edges{};
  std::uint8_t seam_count = 0;
  std::array<SeamDefinition, kMaximumPolicySeams> seams{};

  std::array<RouteWitness, kMandatoryRouteCount> routes{};
  FeasibilityContract feasibility{};
  ProjectionContract projection{};
  StorageContract storage{};

  // Cached identity aid. Canonical encoding treats this field as zero and
  // full canonical-byte equality remains authoritative on a digest match.
  std::uint64_t policy_digest = 0;
};

struct CanonicalPolicyBytes final {
  std::size_t size = 0;
  std::array<std::byte, kMaximumCanonicalPolicyBytes> bytes{};

  friend constexpr bool operator==(const CanonicalPolicyBytes&,
                                   const CanonicalPolicyBytes&) = default;
};

enum class MandatoryAxisStatus : std::uint8_t {
  Valid = 0,
  UnsupportedVersion,
  InvalidPredecessorSchema,
  InvalidSuccessorSchema,
  UnsupportedTransition,
  PrefixNotPreserved,
  InvalidAuthorityHeads,
  InvalidAddedAxis,
  InvalidSpawnCoordinate,
  MissingIdentity,
  CapacityExceeded,
  DirtyInactiveRecord,
  UnstableRecordOrder,
  TopologyRejected,
  SeamRejected,
  InvalidRoute,
  RouteDoesNotUseAddedAxis,
  RouteMetricsMismatch,
  RoutesNotStrategicallyDistinct,
  FeasibilityContractMismatch,
  ObjectiveNotReachable,
  FixedSliceStillReachable,
  QuotientDoesNotCollide,
  InvalidProjectionContract,
  InvalidStorageContract,
  CanonicalEncodingOverflow,
  PolicyDigestMismatch,
};

struct MandatoryAxisAdmission final {
  std::uint32_t version = 0;
  MandatoryAxisStatus status = MandatoryAxisStatus::UnsupportedVersion;
  std::uint64_t policy_digest = 0;
  std::uint64_t evidence_head = 0;
  AuthorityHeads heads{};
  std::uint64_t predecessor_schema_digest = 0;
  std::uint64_t successor_schema_digest = 0;
  std::uint8_t added_axis_index = 0;
  std::uint64_t added_axis_id = 0;
  std::array<RouteMetrics, kMandatoryRouteCount> route_metrics{};
  bool objective_reachable = false;
  bool fixed_slice_unreachable = false;
  bool quotient_collision = false;
  CanonicalPolicyBytes canonical_policy{};

  friend constexpr bool operator==(const MandatoryAxisAdmission&,
                                   const MandatoryAxisAdmission&) = default;
};

// Canonical little-endian encoding is fixed-capacity and allocation-free.
// The cached policy_digest is masked to zero so callers can compute it without
// a self-reference. Invalid counts or buffer exhaustion return false.
[[nodiscard]] bool encode_mandatory_axis_policy(
    const MandatoryAxisPolicy& policy, CanonicalPolicyBytes& output) noexcept;
[[nodiscard]] std::uint64_t compute_mandatory_axis_policy_digest(
    const MandatoryAxisPolicy& policy) noexcept;
[[nodiscard]] bool mandatory_axis_policy_equal(
    const MandatoryAxisPolicy& left,
    const MandatoryAxisPolicy& right) noexcept;

// Builds and validates real SparseTopology and SeamRegistry candidates from
// the policy before emitting an admission. Failure leaves output unchanged.
[[nodiscard]] MandatoryAxisStatus admit_mandatory_axis_policy(
    const MandatoryAxisPolicy& policy,
    MandatoryAxisAdmission& output) noexcept;

// Migration and cold-load consumers use this instead of trusting an integer
// evidence head. It recomputes canonical policy bytes and the full admission
// receipt and compares every field.
[[nodiscard]] bool mandatory_axis_admission_matches(
    const MandatoryAxisAdmission& admission,
    const MandatoryAxisPolicy& policy) noexcept;

}  // namespace latticewake::universe::progression
