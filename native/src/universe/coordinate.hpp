#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace latticewake::universe {

constexpr std::uint8_t kMinimumDimension = 4;
constexpr std::uint8_t kMaximumDimension = 12;
constexpr std::size_t kAxisCapacity = kMaximumDimension;

struct AxisBounds {
  std::int64_t minimum = 0;
  std::int64_t maximum = 0;

  friend constexpr bool operator==(const AxisBounds&, const AxisBounds&) = default;
};

enum class SchemaStatus : std::uint8_t {
  Valid = 0,
  DimensionOutOfRange,
  MissingIdentity,
  InvalidBounds,
  DuplicateAxis,
  DirtyUnusedAxis,
  DigestMismatch,
};

// A schema defines literal ordered spatial axes.  Gameplay concepts such as
// time, difficulty, faction, and history deliberately have no representation
// here.  IDs for the spatial unit and reference frame make coordinate ranges
// meaningful without introducing floating-point canonical state.
struct AxisSchema {
  std::uint8_t dimension = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t topology_epoch = 0;
  std::uint64_t spatial_unit_id = 0;
  std::uint64_t reference_frame_id = 0;
  std::array<std::uint64_t, kAxisCapacity> axis_ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  std::uint64_t schema_digest = 0;

  friend constexpr bool operator==(const AxisSchema&, const AxisSchema&) = default;
};

[[nodiscard]] std::uint64_t compute_schema_digest(const AxisSchema& schema) noexcept;
[[nodiscard]] SchemaStatus validate_axis_schema(const AxisSchema& schema) noexcept;

// Schema digests are an indexing/early-rejection aid, not the identity
// contract.  This comparison walks the complete ordered schema and all of its
// context (including inactive entries) and deliberately ignores only the
// cached digest field.  It is therefore safe for callers that receive a
// schema from an untrusted save/replay record with a stale digest.
[[nodiscard]] bool axis_schema_compatible(const AxisSchema& expected,
                                          const AxisSchema& actual) noexcept;

// Returns a zero-initialized invalid schema on rejection and writes a stable
// reason.  All inactive array entries must be zero so byte-independent callers
// cannot smuggle state into dimensions that do not exist.
[[nodiscard]] AxisSchema make_axis_schema(
    std::uint8_t dimension, std::uint64_t universe_id, std::uint64_t world_id,
    std::uint64_t topology_epoch, std::uint64_t spatial_unit_id,
    std::uint64_t reference_frame_id,
    const std::array<std::uint64_t, kAxisCapacity>& axis_ids,
    const std::array<AxisBounds, kAxisCapacity>& bounds,
    SchemaStatus& status) noexcept;

// Q32.32 gives an exact, bounded binary fraction while retaining a fixed
// 160-byte maximum coordinate footprint (including the 12 signed int64 axes).
constexpr std::uint64_t kEdgeProgressScale = UINT64_C(1) << 32U;

struct Coordinate {
  std::uint8_t dimension = 0;
  std::uint64_t schema_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t topology_epoch = 0;
  std::array<std::int64_t, kAxisCapacity> axes{};

  // Interior positions are represented as the canonical lower endpoint's
  // integer D-vector plus a fixed-point fraction on one admitted edge.  A
  // node/endpoint is always {edge_id = 0, units = 0}; an interior position
  // requires a non-zero edge ID and 0 < units < kEdgeProgressScale.  Keeping
  // this in the coordinate makes progress part of canonical simulation state,
  // rather than a renderer interpolation or wall-clock value.
  struct EdgeProgress {
    std::uint64_t edge_id = 0;
    std::uint64_t units = 0;

    friend constexpr bool operator==(const EdgeProgress&, const EdgeProgress&) = default;
  } edge_progress{};

  friend constexpr bool operator==(const Coordinate&, const Coordinate&) = default;
};

// Named alias for API consumers that do not need to qualify the state through
// Coordinate.  The nested spelling remains the storage-authoritative form.
using EdgeProgress = Coordinate::EdgeProgress;

[[nodiscard]] constexpr bool is_valid_edge_progress(
    const Coordinate::EdgeProgress& progress) noexcept {
  return progress.edge_id == 0
             ? progress.units == 0
             : progress.units > 0 && progress.units < kEdgeProgressScale;
}

[[nodiscard]] constexpr bool is_canonical_endpoint_progress(
    const Coordinate::EdgeProgress& progress) noexcept {
  return progress.edge_id == 0 && progress.units == 0;
}

enum class CoordinateStatus : std::uint8_t {
  Valid = 0,
  InvalidSchema,
  DimensionMismatch,
  ForeignUniverse,
  ForeignWorld,
  StaleTopology,
  SchemaMismatch,
  OutOfBounds,
  DirtyUnusedAxis,
  InvalidEdgeProgress,
};

[[nodiscard]] CoordinateStatus validate_coordinate(const AxisSchema& schema,
                                                   const Coordinate& coordinate) noexcept;

// Full-schema overload for persistence/replay and migration boundaries.  The
// second schema is the schema that authored the coordinate.  The digest is
// checked first when available, but equal digests never bypass the complete
// ordered-schema comparison.
[[nodiscard]] CoordinateStatus validate_coordinate(
    const AxisSchema& expected_schema, const Coordinate& coordinate,
    const AxisSchema& coordinate_schema) noexcept;

// Returns an invalid zero coordinate when validation fails.
[[nodiscard]] Coordinate make_coordinate(
    const AxisSchema& schema,
    const std::array<std::int64_t, kAxisCapacity>& axes,
    CoordinateStatus& status) noexcept;

// Builds an interior coordinate from an edge's two integer node endpoints.
// Endpoint order is immaterial: canonical progress is always measured from
// the lexicographically lower endpoint to the higher endpoint.  Requests at
// either endpoint are canonicalized to a node coordinate with zero progress.
enum class EdgePositionStatus : std::uint8_t {
  Valid = 0,
  InvalidSchema,
  MissingEdgeIdentity,
  InvalidEndpoint,
  EndpointHasProgress,
  EndpointSchemaMismatch,
  NonAxialEdge,
  NonUnitEdge,
  EdgeIdentityMismatch,
  InvalidProgress,
};

[[nodiscard]] EdgePositionStatus canonicalize_edge_position(
    const AxisSchema& schema, std::uint64_t edge_id,
    const Coordinate& endpoint_a, const Coordinate& endpoint_b,
    const Coordinate::EdgeProgress& requested_progress,
    Coordinate& canonical_position) noexcept;

[[nodiscard]] Coordinate make_edge_position(
    const AxisSchema& schema, std::uint64_t edge_id,
    const Coordinate& endpoint_a, const Coordinate& endpoint_b,
    const Coordinate::EdgeProgress& requested_progress,
    EdgePositionStatus& status) noexcept;

[[nodiscard]] bool coordinate_less(const Coordinate& left,
                                   const Coordinate& right) noexcept;

}  // namespace latticewake::universe
