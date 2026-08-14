#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "universe/coordinate.hpp"

namespace latticewake::universe {

// This is the admitted resident budget for the first vertical slice, not a
// universe-wide population cap.  Streaming/chunk admission must construct a
// separate working set and fails closed when this budget is exhausted.  Cost
// scales with admitted records, never with coordinate bounds or k^D.
constexpr std::size_t kMaximumResidentNodes = 64;
constexpr std::size_t kMaximumResidentEdges = 128;
constexpr std::size_t kMaximumAxialNeighbors = 2 * kAxisCapacity;
constexpr std::size_t kNodeIndexCapacity = 128;

struct TopologyNode {
  std::uint64_t id = 0;
  Coordinate coordinate{};

  friend constexpr bool operator==(const TopologyNode&, const TopologyNode&) = default;
};

struct OrdinaryEdge {
  std::uint64_t id = 0;
  std::uint64_t endpoint_a = 0;
  std::uint64_t endpoint_b = 0;

  friend constexpr bool operator==(const OrdinaryEdge&, const OrdinaryEdge&) = default;
};

enum class TopologyStatus : std::uint8_t {
  Valid = 0,
  InvalidSchema,
  InvalidCoordinate,
  MissingIdentity,
  NodeCapacityExceeded,
  EdgeCapacityExceeded,
  DuplicateNodeId,
  DuplicateCoordinate,
  DuplicateEdgeId,
  DuplicateEdge,
  MissingEndpoint,
  SelfEdge,
  MultiAxisEdge,
  NonUnitEdge,
  NeighborCapacityExceeded,
};

struct Neighbor {
  std::uint64_t node_id = 0;
  std::uint64_t edge_id = 0;
  std::uint8_t axis = 0;
  std::int8_t sign = 0;

  friend constexpr bool operator==(const Neighbor&, const Neighbor&) = default;
};

struct NeighborList {
  std::size_t count = 0;
  std::array<Neighbor, kMaximumAxialNeighbors> entries{};
};

struct ReachabilityResult {
  bool reachable = false;
  std::size_t visited_nodes = 0;
  std::size_t examined_adjacencies = 0;
};

class SparseTopology final {
 public:
  explicit SparseTopology(AxisSchema schema) noexcept : schema_(schema) {}

  [[nodiscard]] const AxisSchema& schema() const noexcept { return schema_; }
  [[nodiscard]] std::size_t node_count() const noexcept { return node_count_; }
  [[nodiscard]] std::size_t edge_count() const noexcept { return edge_count_; }
  [[nodiscard]] const TopologyNode* find_node(std::uint64_t node_id) const noexcept;
  [[nodiscard]] const TopologyNode* find_node(const Coordinate& coordinate) const noexcept;
  [[nodiscard]] TopologyStatus add_node(const TopologyNode& node) noexcept;
  [[nodiscard]] TopologyStatus add_ordinary_edge(const OrdinaryEdge& edge) noexcept;
  [[nodiscard]] NeighborList neighbors(std::uint64_t node_id,
                                       TopologyStatus& status) const noexcept;
  [[nodiscard]] bool reachable(std::uint64_t source_node_id,
                               std::uint64_t destination_node_id) const noexcept;
  [[nodiscard]] ReachabilityResult reachable_with_metrics(
      std::uint64_t source_node_id,
      std::uint64_t destination_node_id) const noexcept;

 private:
  struct CompactNeighbor {
    std::uint8_t target_node_index = 0;
    std::uint8_t edge_index = 0;
    std::uint8_t axis = 0;
    std::int8_t sign = 0;
  };
  struct CompactNeighborList {
    std::uint8_t count = 0;
    std::array<CompactNeighbor, kMaximumAxialNeighbors> entries{};
  };

  [[nodiscard]] std::size_t node_index(std::uint64_t node_id) const noexcept;
  [[nodiscard]] std::size_t coordinate_index(const Coordinate& coordinate) const noexcept;
  [[nodiscard]] bool insert_node_indexes(std::size_t node_index) noexcept;

  AxisSchema schema_{};
  std::size_t node_count_ = 0;
  std::size_t edge_count_ = 0;
  std::array<TopologyNode, kMaximumResidentNodes> nodes_{};
  std::array<OrdinaryEdge, kMaximumResidentEdges> edges_{};
  // Open-addressed tables contain node_index + 1; zero is empty. Hashes are
  // explicitly deterministic and table iteration is never observable.
  std::array<std::uint8_t, kNodeIndexCapacity> id_index_{};
  std::array<std::uint8_t, kNodeIndexCapacity> coordinate_index_{};
  std::array<CompactNeighborList, kMaximumResidentNodes> adjacency_{};
};

[[nodiscard]] TopologyStatus validate_ordinary_adjacency(const AxisSchema& schema,
                                                         const Coordinate& left,
                                                         const Coordinate& right,
                                                         std::uint8_t& axis,
                                                         std::int8_t& sign) noexcept;

}  // namespace latticewake::universe
