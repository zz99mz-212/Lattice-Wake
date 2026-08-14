#include "universe/topology/sparse_topology.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::universe {
namespace {

constexpr std::size_t kNotFound = static_cast<std::size_t>(-1);

std::uint64_t mix(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= 0xbf58476d1ce4e5b9ULL;
  value ^= value >> 27U;
  value *= 0x94d049bb133111ebULL;
  return value ^ (value >> 31U);
}

std::size_t id_bucket(std::uint64_t id) noexcept {
  return static_cast<std::size_t>(mix(id) & (kNodeIndexCapacity - 1U));
}

std::size_t coordinate_bucket(const Coordinate& coordinate) noexcept {
  std::uint64_t hash = mix(coordinate.universe_id) ^ mix(coordinate.world_id) ^
                       mix(coordinate.topology_epoch) ^ mix(coordinate.schema_digest) ^
                       mix(coordinate.dimension);
  for (std::size_t axis = 0; axis < coordinate.dimension; ++axis) {
    hash ^= mix(static_cast<std::uint64_t>(coordinate.axes[axis]) + axis);
  }
  return static_cast<std::size_t>(hash & (kNodeIndexCapacity - 1U));
}

template <typename List, typename Entry>
void insert_neighbor_sorted(List& list, const Entry& neighbor) noexcept {
  std::size_t position = list.count;
  while (position > 0) {
    const auto& prior = list.entries[position - 1];
    if (prior.axis < neighbor.axis ||
        (prior.axis == neighbor.axis && prior.sign < neighbor.sign) ||
        (prior.axis == neighbor.axis && prior.sign == neighbor.sign &&
         prior.target_node_index < neighbor.target_node_index)) {
      break;
    }
    list.entries[position] = prior;
    --position;
  }
  list.entries[position] = neighbor;
  ++list.count;
}

}  // namespace

TopologyStatus validate_ordinary_adjacency(const AxisSchema& schema,
                                           const Coordinate& left,
                                           const Coordinate& right,
                                           std::uint8_t& axis,
                                           std::int8_t& sign) noexcept {
  if (validate_coordinate(schema, left) != CoordinateStatus::Valid ||
      validate_coordinate(schema, right) != CoordinateStatus::Valid) {
    return TopologyStatus::InvalidCoordinate;
  }
  std::size_t changed = 0;
  for (std::size_t index = 0; index < schema.dimension; ++index) {
    if (left.axes[index] == right.axes[index]) {
      continue;
    }
    ++changed;
    if (changed > 1) {
      return TopologyStatus::MultiAxisEdge;
    }
    if (left.axes[index] != std::numeric_limits<std::int64_t>::max() &&
        right.axes[index] == left.axes[index] + 1) {
      sign = 1;
    } else if (left.axes[index] != std::numeric_limits<std::int64_t>::min() &&
               right.axes[index] == left.axes[index] - 1) {
      sign = -1;
    } else {
      return TopologyStatus::NonUnitEdge;
    }
    axis = static_cast<std::uint8_t>(index);
  }
  return changed == 1 ? TopologyStatus::Valid : TopologyStatus::NonUnitEdge;
}

const TopologyNode* SparseTopology::find_node(std::uint64_t node_id) const noexcept {
  const auto index = node_index(node_id);
  return index == kNotFound ? nullptr : &nodes_[index];
}

const TopologyNode* SparseTopology::find_node(const Coordinate& coordinate) const noexcept {
  const auto index = coordinate_index(coordinate);
  return index == kNotFound ? nullptr : &nodes_[index];
}

std::size_t SparseTopology::node_index(std::uint64_t node_id) const noexcept {
  auto bucket = id_bucket(node_id);
  for (std::size_t probe = 0; probe < id_index_.size(); ++probe) {
    const auto encoded = id_index_[bucket];
    if (encoded == 0) {
      return kNotFound;
    }
    const auto index = static_cast<std::size_t>(encoded - 1U);
    if (nodes_[index].id == node_id) {
      return index;
    }
    bucket = (bucket + 1U) & (id_index_.size() - 1U);
  }
  return kNotFound;
}

std::size_t SparseTopology::coordinate_index(const Coordinate& coordinate) const noexcept {
  auto bucket = coordinate_bucket(coordinate);
  for (std::size_t probe = 0; probe < coordinate_index_.size(); ++probe) {
    const auto encoded = coordinate_index_[bucket];
    if (encoded == 0) {
      return kNotFound;
    }
    const auto index = static_cast<std::size_t>(encoded - 1U);
    if (nodes_[index].coordinate == coordinate) {
      return index;
    }
    bucket = (bucket + 1U) & (coordinate_index_.size() - 1U);
  }
  return kNotFound;
}

bool SparseTopology::insert_node_indexes(std::size_t index) noexcept {
  auto id_slot = id_bucket(nodes_[index].id);
  while (id_index_[id_slot] != 0) {
    id_slot = (id_slot + 1U) & (id_index_.size() - 1U);
  }
  auto coordinate_slot = coordinate_bucket(nodes_[index].coordinate);
  while (coordinate_index_[coordinate_slot] != 0) {
    coordinate_slot = (coordinate_slot + 1U) & (coordinate_index_.size() - 1U);
  }
  id_index_[id_slot] = static_cast<std::uint8_t>(index + 1U);
  coordinate_index_[coordinate_slot] = static_cast<std::uint8_t>(index + 1U);
  return true;
}

TopologyStatus SparseTopology::add_node(const TopologyNode& node) noexcept {
  if (validate_axis_schema(schema_) != SchemaStatus::Valid) {
    return TopologyStatus::InvalidSchema;
  }
  if (node.id == 0) {
    return TopologyStatus::MissingIdentity;
  }
  if (validate_coordinate(schema_, node.coordinate) != CoordinateStatus::Valid) {
    return TopologyStatus::InvalidCoordinate;
  }
  if (!is_canonical_endpoint_progress(node.coordinate.edge_progress)) {
    return TopologyStatus::InvalidCoordinate;
  }
  if (find_node(node.id) != nullptr) {
    return TopologyStatus::DuplicateNodeId;
  }
  if (find_node(node.coordinate) != nullptr) {
    return TopologyStatus::DuplicateCoordinate;
  }
  if (node_count_ == nodes_.size()) {
    return TopologyStatus::NodeCapacityExceeded;
  }
  nodes_[node_count_] = node;
  (void)insert_node_indexes(node_count_);
  ++node_count_;
  return TopologyStatus::Valid;
}

TopologyStatus SparseTopology::add_ordinary_edge(const OrdinaryEdge& edge) noexcept {
  if (edge.id == 0 || edge.endpoint_a == 0 || edge.endpoint_b == 0) {
    return TopologyStatus::MissingIdentity;
  }
  if (edge.endpoint_a == edge.endpoint_b) {
    return TopologyStatus::SelfEdge;
  }
  for (std::size_t index = 0; index < edge_count_; ++index) {
    if (edges_[index].id == edge.id) {
      return TopologyStatus::DuplicateEdgeId;
    }
    if ((edges_[index].endpoint_a == edge.endpoint_a &&
         edges_[index].endpoint_b == edge.endpoint_b) ||
        (edges_[index].endpoint_a == edge.endpoint_b &&
         edges_[index].endpoint_b == edge.endpoint_a)) {
      return TopologyStatus::DuplicateEdge;
    }
  }
  const auto left_index = node_index(edge.endpoint_a);
  const auto right_index = node_index(edge.endpoint_b);
  if (left_index == kNotFound || right_index == kNotFound) {
    return TopologyStatus::MissingEndpoint;
  }
  std::uint8_t axis = 0;
  std::int8_t sign = 0;
  const auto status = validate_ordinary_adjacency(schema_, nodes_[left_index].coordinate,
                                                   nodes_[right_index].coordinate, axis, sign);
  if (status != TopologyStatus::Valid) {
    return status;
  }
  if (edge_count_ == edges_.size()) {
    return TopologyStatus::EdgeCapacityExceeded;
  }
  if (static_cast<std::size_t>(adjacency_[left_index].count) ==
          adjacency_[left_index].entries.size() ||
      static_cast<std::size_t>(adjacency_[right_index].count) ==
          adjacency_[right_index].entries.size()) {
    return TopologyStatus::NeighborCapacityExceeded;
  }
  edges_[edge_count_++] = edge;
  const auto edge_index = static_cast<std::uint8_t>(edge_count_ - 1U);
  insert_neighbor_sorted(adjacency_[left_index],
                         CompactNeighbor{static_cast<std::uint8_t>(right_index),
                                         edge_index, axis, sign});
  insert_neighbor_sorted(adjacency_[right_index],
                         CompactNeighbor{static_cast<std::uint8_t>(left_index),
                                         edge_index, axis,
                                         static_cast<std::int8_t>(-sign)});
  return TopologyStatus::Valid;
}

NeighborList SparseTopology::neighbors(std::uint64_t node_id,
                                       TopologyStatus& status) const noexcept {
  NeighborList result;
  const auto index = node_index(node_id);
  if (index == kNotFound) {
    status = TopologyStatus::MissingEndpoint;
    return result;
  }
  const auto& compact = adjacency_[index];
  result.count = compact.count;
  for (std::size_t position = 0; position < result.count; ++position) {
    const auto& entry = compact.entries[position];
    result.entries[position] = Neighbor{
        nodes_[entry.target_node_index].id,
        edges_[entry.edge_index].id,
        entry.axis,
        entry.sign,
    };
  }
  status = TopologyStatus::Valid;
  return result;
}

bool SparseTopology::reachable(std::uint64_t source_node_id,
                               std::uint64_t destination_node_id) const noexcept {
  return reachable_with_metrics(source_node_id, destination_node_id).reachable;
}

ReachabilityResult SparseTopology::reachable_with_metrics(
    std::uint64_t source_node_id,
    std::uint64_t destination_node_id) const noexcept {
  ReachabilityResult result;
  const auto source = node_index(source_node_id);
  const auto destination = node_index(destination_node_id);
  if (source == kNotFound || destination == kNotFound) {
    return result;
  }
  std::array<bool, kMaximumResidentNodes> visited{};
  std::array<std::size_t, kMaximumResidentNodes> queue{};
  std::size_t read = 0;
  std::size_t write = 0;
  visited[source] = true;
  queue[write++] = source;
  while (read < write) {
    const auto current = queue[read++];
    ++result.visited_nodes;
    if (current == destination) {
      result.reachable = true;
      return result;
    }
    const auto& local = adjacency_[current];
    for (std::size_t position = 0; position < local.count; ++position) {
      ++result.examined_adjacencies;
      const auto next = static_cast<std::size_t>(
          local.entries[position].target_node_index);
      if (!visited[next]) {
        visited[next] = true;
        queue[write++] = next;
      }
    }
  }
  return result;
}

}  // namespace latticewake::universe
