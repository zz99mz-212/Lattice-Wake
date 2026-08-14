#include "universe/plane_catalog.hpp"

namespace latticewake::universe {

PlaneCatalog make_plane_catalog(const AxisSchema& schema, PlaneStatus& status) noexcept {
  PlaneCatalog catalog;
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    status = PlaneStatus::InvalidSchema;
    return catalog;
  }

  catalog.universe_id = schema.universe_id;
  catalog.schema_digest = schema.schema_digest;
  catalog.dimension = schema.dimension;
  for (std::uint8_t axis_a = 0; axis_a < schema.dimension; ++axis_a) {
    for (std::uint8_t axis_b = static_cast<std::uint8_t>(axis_a + 1U);
         axis_b < schema.dimension; ++axis_b) {
      const auto index = catalog.count++;
      catalog.planes[index] = PlaneIdentity{
          .universe_id = schema.universe_id,
          .schema_digest = schema.schema_digest,
          .dimension = schema.dimension,
          .axis_a = axis_a,
          .axis_b = axis_b,
          .axis_a_id = schema.axis_ids[axis_a],
          .axis_b_id = schema.axis_ids[axis_b],
          .catalog_index = static_cast<std::uint8_t>(index),
      };
    }
  }
  status = validate_plane_catalog(schema, catalog);
  return status == PlaneStatus::Valid ? catalog : PlaneCatalog{};
}

PlaneStatus validate_plane(const AxisSchema& schema, const PlaneIdentity& plane) noexcept {
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    return PlaneStatus::InvalidSchema;
  }
  if (plane.universe_id != schema.universe_id) {
    return PlaneStatus::ForeignUniverse;
  }
  if (plane.schema_digest != schema.schema_digest) {
    return PlaneStatus::SchemaMismatch;
  }
  if (plane.dimension != schema.dimension) {
    return PlaneStatus::DimensionMismatch;
  }
  if (plane.axis_a == plane.axis_b) {
    return PlaneStatus::SameAxis;
  }
  if (plane.axis_a > plane.axis_b) {
    return PlaneStatus::ReorderedAxes;
  }
  if (plane.axis_a >= schema.dimension || plane.axis_b >= schema.dimension) {
    return PlaneStatus::AxisOutOfRange;
  }
  if (plane.axis_a_id != schema.axis_ids[plane.axis_a] ||
      plane.axis_b_id != schema.axis_ids[plane.axis_b]) {
    return PlaneStatus::AxisIdentityMismatch;
  }

  std::size_t expected_index = 0;
  for (std::uint8_t prior = 0; prior < plane.axis_a; ++prior) {
    expected_index += static_cast<std::size_t>(schema.dimension - prior - 1U);
  }
  expected_index += static_cast<std::size_t>(plane.axis_b - plane.axis_a - 1U);
  if (plane.catalog_index != expected_index) {
    return PlaneStatus::CatalogIndexMismatch;
  }
  return PlaneStatus::Valid;
}

PlaneStatus validate_plane_catalog(const AxisSchema& schema,
                                   const PlaneCatalog& catalog) noexcept {
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    return PlaneStatus::InvalidSchema;
  }
  if (catalog.universe_id != schema.universe_id) {
    return PlaneStatus::ForeignUniverse;
  }
  if (catalog.schema_digest != schema.schema_digest) {
    return PlaneStatus::SchemaMismatch;
  }
  if (catalog.dimension != schema.dimension) {
    return PlaneStatus::DimensionMismatch;
  }
  if (catalog.count != plane_count_for(schema.dimension)) {
    return PlaneStatus::CountMismatch;
  }

  std::size_t expected = 0;
  for (std::uint8_t axis_a = 0; axis_a < schema.dimension; ++axis_a) {
    for (std::uint8_t axis_b = static_cast<std::uint8_t>(axis_a + 1U);
         axis_b < schema.dimension; ++axis_b, ++expected) {
      const PlaneIdentity canonical{
          .universe_id = schema.universe_id,
          .schema_digest = schema.schema_digest,
          .dimension = schema.dimension,
          .axis_a = axis_a,
          .axis_b = axis_b,
          .axis_a_id = schema.axis_ids[axis_a],
          .axis_b_id = schema.axis_ids[axis_b],
          .catalog_index = static_cast<std::uint8_t>(expected),
      };
      if (catalog.planes[expected] != canonical) {
        return PlaneStatus::SequenceMismatch;
      }
    }
  }
  for (std::size_t index = catalog.count; index < kMaximumPlaneCount; ++index) {
    if (catalog.planes[index] != PlaneIdentity{}) {
      return PlaneStatus::DirtyUnusedPlane;
    }
  }
  return PlaneStatus::Valid;
}

static_assert(plane_count_for(12) == kMaximumPlaneCount,
              "D12 must contain exactly 66 coordinate planes");

}  // namespace latticewake::universe
