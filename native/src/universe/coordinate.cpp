#include "universe/coordinate.hpp"

#include <limits>
#include <type_traits>

namespace latticewake::universe {
namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

void hash_byte(std::uint64_t& hash, std::uint8_t byte) noexcept {
  hash ^= byte;
  hash *= kFnvPrime;
}

template <typename T>
void hash_integer(std::uint64_t& hash, T value) noexcept {
  using Unsigned = std::make_unsigned_t<T>;
  const auto bits = static_cast<Unsigned>(value);
  for (std::size_t index = 0; index < sizeof(T); ++index) {
    hash_byte(hash, static_cast<std::uint8_t>(bits >> (index * 8U)));
  }
}

bool inactive_entries_are_zero(const AxisSchema& schema) noexcept {
  for (std::size_t axis = schema.dimension; axis < kAxisCapacity; ++axis) {
    if (schema.axis_ids[axis] != 0 || schema.bounds[axis] != AxisBounds{}) {
      return false;
    }
  }
  return true;
}

bool axis_schema_fields_equal(const AxisSchema& left,
                              const AxisSchema& right) noexcept {
  if (left.dimension != right.dimension || left.universe_id != right.universe_id ||
      left.world_id != right.world_id || left.topology_epoch != right.topology_epoch ||
      left.spatial_unit_id != right.spatial_unit_id ||
      left.reference_frame_id != right.reference_frame_id) {
    return false;
  }
  // Compare the complete fixed-capacity arrays, not just the active prefix.
  // Validation separately rejects dirty inactive entries, but comparing them
  // here keeps the identity operation total for untrusted records.
  return left.axis_ids == right.axis_ids && left.bounds == right.bounds;
}

bool coordinate_axes_less(const Coordinate& left, const Coordinate& right,
                          std::uint8_t dimension) noexcept {
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    if (left.axes[axis] != right.axes[axis]) {
      return left.axes[axis] < right.axes[axis];
    }
  }
  return false;
}

bool is_canonical_node(const Coordinate& coordinate) noexcept {
  return is_canonical_endpoint_progress(coordinate.edge_progress);
}

enum class AxialEdgeKind : std::uint8_t {
  Unit = 0,
  SameEndpoint,
  MultiAxis,
  NonUnit,
};

AxialEdgeKind classify_axial_edge(const AxisSchema& schema,
                                  const Coordinate& left,
                                  const Coordinate& right) noexcept {
  std::size_t changed = 0;
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    if (left.axes[axis] == right.axes[axis]) {
      continue;
    }
    ++changed;
    if (changed > 1) {
      return AxialEdgeKind::MultiAxis;
    }
    const auto left_value = left.axes[axis];
    const auto right_value = right.axes[axis];
    const bool adjacent =
        (left_value != std::numeric_limits<std::int64_t>::max() &&
         right_value == left_value + 1) ||
        (left_value != std::numeric_limits<std::int64_t>::min() &&
         right_value == left_value - 1);
    if (!adjacent) {
      return AxialEdgeKind::NonUnit;
    }
  }
  return changed == 1 ? AxialEdgeKind::Unit : AxialEdgeKind::SameEndpoint;
}

}  // namespace

std::uint64_t compute_schema_digest(const AxisSchema& schema) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, schema.dimension);
  hash_integer(hash, schema.universe_id);
  hash_integer(hash, schema.world_id);
  hash_integer(hash, schema.topology_epoch);
  hash_integer(hash, schema.spatial_unit_id);
  hash_integer(hash, schema.reference_frame_id);
  for (std::size_t axis = 0; axis < schema.dimension && axis < kAxisCapacity; ++axis) {
    hash_integer(hash, schema.axis_ids[axis]);
    hash_integer(hash, schema.bounds[axis].minimum);
    hash_integer(hash, schema.bounds[axis].maximum);
  }
  return hash == 0 ? 1 : hash;
}

bool axis_schema_compatible(const AxisSchema& expected,
                            const AxisSchema& actual) noexcept {
  // A digest mismatch is intentionally not a terminal result.  It is useful
  // as a fast path for the overwhelmingly common equal case, but the full
  // ordered fields remain authoritative so a stale/colliding digest cannot
  // make two schemas appear compatible.
  if (expected.schema_digest == actual.schema_digest &&
      expected.schema_digest != 0) {
    return axis_schema_fields_equal(expected, actual);
  }
  return axis_schema_fields_equal(expected, actual);
}

SchemaStatus validate_axis_schema(const AxisSchema& schema) noexcept {
  if (schema.dimension < kMinimumDimension || schema.dimension > kMaximumDimension) {
    return SchemaStatus::DimensionOutOfRange;
  }
  if (schema.universe_id == 0 || schema.world_id == 0 || schema.topology_epoch == 0 ||
      schema.spatial_unit_id == 0 || schema.reference_frame_id == 0) {
    return SchemaStatus::MissingIdentity;
  }
  if (!inactive_entries_are_zero(schema)) {
    return SchemaStatus::DirtyUnusedAxis;
  }
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    if (schema.axis_ids[axis] == 0) {
      return SchemaStatus::MissingIdentity;
    }
    if (schema.bounds[axis].minimum > schema.bounds[axis].maximum) {
      return SchemaStatus::InvalidBounds;
    }
    for (std::size_t prior = 0; prior < axis; ++prior) {
      if (schema.axis_ids[prior] == schema.axis_ids[axis]) {
        return SchemaStatus::DuplicateAxis;
      }
    }
  }
  if (schema.schema_digest == 0 || schema.schema_digest != compute_schema_digest(schema)) {
    return SchemaStatus::DigestMismatch;
  }
  return SchemaStatus::Valid;
}

AxisSchema make_axis_schema(
    std::uint8_t dimension, std::uint64_t universe_id, std::uint64_t world_id,
    std::uint64_t topology_epoch, std::uint64_t spatial_unit_id,
    std::uint64_t reference_frame_id,
    const std::array<std::uint64_t, kAxisCapacity>& axis_ids,
    const std::array<AxisBounds, kAxisCapacity>& bounds,
    SchemaStatus& status) noexcept {
  AxisSchema candidate{
      .dimension = dimension,
      .universe_id = universe_id,
      .world_id = world_id,
      .topology_epoch = topology_epoch,
      .spatial_unit_id = spatial_unit_id,
      .reference_frame_id = reference_frame_id,
      .axis_ids = axis_ids,
      .bounds = bounds,
  };
  if (dimension >= kMinimumDimension && dimension <= kMaximumDimension) {
    candidate.schema_digest = compute_schema_digest(candidate);
  }
  status = validate_axis_schema(candidate);
  return status == SchemaStatus::Valid ? candidate : AxisSchema{};
}

CoordinateStatus validate_coordinate(const AxisSchema& schema,
                                     const Coordinate& coordinate) noexcept {
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    return CoordinateStatus::InvalidSchema;
  }
  if (coordinate.dimension != schema.dimension) {
    return CoordinateStatus::DimensionMismatch;
  }
  if (coordinate.universe_id != schema.universe_id) {
    return CoordinateStatus::ForeignUniverse;
  }
  if (coordinate.world_id != schema.world_id) {
    return CoordinateStatus::ForeignWorld;
  }
  if (coordinate.topology_epoch != schema.topology_epoch) {
    return CoordinateStatus::StaleTopology;
  }
  if (coordinate.schema_digest != schema.schema_digest) {
    return CoordinateStatus::SchemaMismatch;
  }
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    if (coordinate.axes[axis] < schema.bounds[axis].minimum ||
        coordinate.axes[axis] > schema.bounds[axis].maximum) {
      return CoordinateStatus::OutOfBounds;
    }
  }
  for (std::size_t axis = schema.dimension; axis < kAxisCapacity; ++axis) {
    if (coordinate.axes[axis] != 0) {
      return CoordinateStatus::DirtyUnusedAxis;
    }
  }
  if (!is_valid_edge_progress(coordinate.edge_progress)) {
    return CoordinateStatus::InvalidEdgeProgress;
  }
  return CoordinateStatus::Valid;
}

CoordinateStatus validate_coordinate(const AxisSchema& expected_schema,
                                     const Coordinate& coordinate,
                                     const AxisSchema& coordinate_schema) noexcept {
  if (validate_axis_schema(expected_schema) != SchemaStatus::Valid ||
      validate_axis_schema(coordinate_schema) != SchemaStatus::Valid) {
    return CoordinateStatus::InvalidSchema;
  }
  if (!axis_schema_compatible(expected_schema, coordinate_schema)) {
    return CoordinateStatus::SchemaMismatch;
  }
  return validate_coordinate(expected_schema, coordinate);
}

Coordinate make_coordinate(const AxisSchema& schema,
                           const std::array<std::int64_t, kAxisCapacity>& axes,
                           CoordinateStatus& status) noexcept {
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    status = CoordinateStatus::InvalidSchema;
    return {};
  }
  Coordinate candidate{
      .dimension = schema.dimension,
      .schema_digest = schema.schema_digest,
      .universe_id = schema.universe_id,
      .world_id = schema.world_id,
      .topology_epoch = schema.topology_epoch,
      .axes = axes,
  };
  status = validate_coordinate(schema, candidate);
  return status == CoordinateStatus::Valid ? candidate : Coordinate{};
}

EdgePositionStatus canonicalize_edge_position(
    const AxisSchema& schema, std::uint64_t edge_id,
    const Coordinate& endpoint_a, const Coordinate& endpoint_b,
    const Coordinate::EdgeProgress& requested_progress,
    Coordinate& canonical_position) noexcept {
  canonical_position = {};
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    return EdgePositionStatus::InvalidSchema;
  }
  if (edge_id == 0) {
    return EdgePositionStatus::MissingEdgeIdentity;
  }
  if (requested_progress.edge_id != edge_id) {
    return EdgePositionStatus::EdgeIdentityMismatch;
  }
  // The endpoint values 0 and SCALE are accepted as input requests so the
  // function can collapse either endpoint to its node representation.  An
  // interior value must be strictly between them.
  if (requested_progress.units > kEdgeProgressScale) {
    return EdgePositionStatus::InvalidProgress;
  }
  if (validate_coordinate(schema, endpoint_a) != CoordinateStatus::Valid ||
      validate_coordinate(schema, endpoint_b) != CoordinateStatus::Valid) {
    return EdgePositionStatus::InvalidEndpoint;
  }
  if (!is_canonical_node(endpoint_a) || !is_canonical_node(endpoint_b)) {
    return EdgePositionStatus::EndpointHasProgress;
  }
  switch (classify_axial_edge(schema, endpoint_a, endpoint_b)) {
    case AxialEdgeKind::Unit:
      break;
    case AxialEdgeKind::SameEndpoint:
    case AxialEdgeKind::NonUnit:
      return EdgePositionStatus::NonUnitEdge;
    case AxialEdgeKind::MultiAxis:
      return EdgePositionStatus::NonAxialEdge;
  }

  const bool a_is_lower = coordinate_axes_less(endpoint_a, endpoint_b,
                                                schema.dimension);
  const Coordinate& lower = a_is_lower ? endpoint_a : endpoint_b;
  const Coordinate& upper = a_is_lower ? endpoint_b : endpoint_a;
  if (requested_progress.units == 0) {
    canonical_position = lower;
  } else if (requested_progress.units == kEdgeProgressScale) {
    canonical_position = upper;
  } else {
    canonical_position = lower;
    canonical_position.edge_progress = requested_progress;
  }
  const auto coordinate_status = validate_coordinate(schema, canonical_position);
  return coordinate_status == CoordinateStatus::Valid
             ? EdgePositionStatus::Valid
             : EdgePositionStatus::InvalidEndpoint;
}

Coordinate make_edge_position(
    const AxisSchema& schema, std::uint64_t edge_id,
    const Coordinate& endpoint_a, const Coordinate& endpoint_b,
    const Coordinate::EdgeProgress& requested_progress,
    EdgePositionStatus& status) noexcept {
  Coordinate result;
  status = canonicalize_edge_position(schema, edge_id, endpoint_a, endpoint_b,
                                      requested_progress, result);
  return status == EdgePositionStatus::Valid ? result : Coordinate{};
}

bool coordinate_less(const Coordinate& left, const Coordinate& right) noexcept {
  if (left.universe_id != right.universe_id) {
    return left.universe_id < right.universe_id;
  }
  if (left.world_id != right.world_id) {
    return left.world_id < right.world_id;
  }
  if (left.topology_epoch != right.topology_epoch) {
    return left.topology_epoch < right.topology_epoch;
  }
  if (left.schema_digest != right.schema_digest) {
    return left.schema_digest < right.schema_digest;
  }
  if (left.dimension != right.dimension) {
    return left.dimension < right.dimension;
  }
  if (left.axes != right.axes) {
    return left.axes < right.axes;
  }
  if (left.edge_progress.edge_id != right.edge_progress.edge_id) {
    return left.edge_progress.edge_id < right.edge_progress.edge_id;
  }
  return left.edge_progress.units < right.edge_progress.units;
}

static_assert(sizeof(Coordinate::axes) == sizeof(std::int64_t) * kAxisCapacity,
              "canonical coordinates have fixed D12 storage");
static_assert(sizeof(Coordinate) <= 160,
              "canonical coordinates remain bounded for sparse actor state");

}  // namespace latticewake::universe
