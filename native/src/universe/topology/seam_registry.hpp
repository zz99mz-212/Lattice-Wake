#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "universe/seams/seam.hpp"
#include "universe/topology/sparse_topology.hpp"

namespace latticewake::universe {

// Resident seam budget for the vertical-slice topology chunk.  This is not a
// universe cap; chunk admission fails closed and another bounded registry must
// be streamed before more records become authoritative.
constexpr std::size_t kMaximumResidentSeams = 16;

enum class SeamRegistryStatus : std::uint8_t {
  Valid = 0,
  CapacityExceeded,
  DuplicateIdentity,
  InvalidSeam,
  MissingEndpoint,
  SourceNodeMismatch,
  DestinationNodeMismatch,
  InverseIdentityMismatch,
  InverseEndpointMismatch,
  InverseTransformMismatch,
  MissingInverse,
};

class SeamRegistry final {
 public:
  explicit SeamRegistry(const SparseTopology& topology) noexcept
      : topology_(&topology) {}

  [[nodiscard]] SeamRegistryStatus admit_reciprocal_pair(
      const SeamDefinition& forward, const SeamDefinition& inverse) noexcept;
  [[nodiscard]] SeamRegistryStatus admit_one_way(
      const SeamDefinition& seam) noexcept;
  [[nodiscard]] const SeamDefinition* find(std::uint64_t seam_id) const noexcept;
  [[nodiscard]] SeamRegistryStatus validate_reference(
      std::uint64_t seam_id) const noexcept;
  [[nodiscard]] std::size_t size() const noexcept { return size_; }

 private:
  [[nodiscard]] SeamRegistryStatus validate_endpoints(
      const SeamDefinition& seam) const noexcept;
  [[nodiscard]] SeamRegistryStatus append(const SeamDefinition& seam) noexcept;

  const SparseTopology* topology_ = nullptr;
  std::size_t size_ = 0;
  std::array<SeamDefinition, kMaximumResidentSeams> seams_{};
};

}  // namespace latticewake::universe
