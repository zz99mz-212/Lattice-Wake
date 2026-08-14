#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "universe/coordinate.hpp"

namespace latticewake::universe {

constexpr std::size_t kMaximumPlaneCount = 66;

[[nodiscard]] constexpr std::size_t plane_count_for(std::uint8_t dimension) noexcept {
  return dimension >= kMinimumDimension && dimension <= kMaximumDimension
             ? static_cast<std::size_t>(dimension) * (dimension - 1U) / 2U
             : 0U;
}

struct PlaneIdentity {
  std::uint64_t universe_id = 0;
  std::uint64_t schema_digest = 0;
  std::uint8_t dimension = 0;
  std::uint8_t axis_a = 0;
  std::uint8_t axis_b = 0;
  std::uint64_t axis_a_id = 0;
  std::uint64_t axis_b_id = 0;
  std::uint8_t catalog_index = 0;

  friend constexpr bool operator==(const PlaneIdentity&, const PlaneIdentity&) = default;
};

struct PlaneCatalog {
  std::uint64_t universe_id = 0;
  std::uint64_t schema_digest = 0;
  std::uint8_t dimension = 0;
  std::size_t count = 0;
  std::array<PlaneIdentity, kMaximumPlaneCount> planes{};
};

enum class PlaneStatus : std::uint8_t {
  Valid = 0,
  InvalidSchema,
  ForeignUniverse,
  SchemaMismatch,
  DimensionMismatch,
  SameAxis,
  ReorderedAxes,
  AxisOutOfRange,
  AxisIdentityMismatch,
  CatalogIndexMismatch,
  CountMismatch,
  SequenceMismatch,
  DirtyUnusedPlane,
};

[[nodiscard]] PlaneCatalog make_plane_catalog(const AxisSchema& schema,
                                              PlaneStatus& status) noexcept;
[[nodiscard]] PlaneStatus validate_plane(const AxisSchema& schema,
                                         const PlaneIdentity& plane) noexcept;
[[nodiscard]] PlaneStatus validate_plane_catalog(const AxisSchema& schema,
                                                 const PlaneCatalog& catalog) noexcept;

}  // namespace latticewake::universe
