#include "universe/progression/high_dimensions/high_dimension_policy.hpp"

#include <algorithm>
#include <bit>
#include <limits>

namespace latticewake::universe::progression::high_dimensions {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kEvidenceDomain = UINT64_C(0x4849474844494d31);
constexpr std::uint64_t kRequiredProjectionFlags =
    HighProjectionCoordinateLabels | HighProjectionHiddenAxisContours |
    HighProjectionRouteRibbons | HighProjectionPlaneSequence |
    HighProjectionCostTimeThreat | HighProjectionCounterplayWindow |
    HighProjectionLowFidelityTable;
constexpr std::uint32_t kLogicalNodeIdentityBytes = 8U;
constexpr std::uint32_t kLogicalTransitionBytes = 82U;
constexpr std::uint32_t kLogicalRouteFixedBytes = 42U;

class ByteWriter final {
public:
  explicit ByteWriter(HighDimensionCanonicalBytes &output) noexcept
      : output_(output) {}

  void u8(std::uint8_t value) noexcept {
    if (output_.size >= output_.bytes.size()) {
      valid_ = false;
      return;
    }
    output_.bytes[output_.size++] = static_cast<std::byte>(value);
  }
  void i8(std::int8_t value) noexcept { u8(static_cast<std::uint8_t>(value)); }
  void u16(std::uint16_t value) noexcept {
    for (unsigned shift = 0; shift < 16U; shift += 8U) {
      u8(static_cast<std::uint8_t>(value >> shift));
    }
  }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
      u8(static_cast<std::uint8_t>(value >> shift));
    }
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U) {
      u8(static_cast<std::uint8_t>(value >> shift));
    }
  }
  void i64(std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }
  [[nodiscard]] bool valid() const noexcept { return valid_; }

private:
  HighDimensionCanonicalBytes &output_;
  bool valid_ = true;
};

void axis_schema(ByteWriter &writer, const AxisSchema &value) noexcept {
  writer.u8(value.dimension);
  writer.u64(value.universe_id);
  writer.u64(value.world_id);
  writer.u64(value.topology_epoch);
  writer.u64(value.spatial_unit_id);
  writer.u64(value.reference_frame_id);
  for (const auto id : value.axis_ids)
    writer.u64(id);
  for (const auto bounds : value.bounds) {
    writer.i64(bounds.minimum);
    writer.i64(bounds.maximum);
  }
  writer.u64(value.schema_digest);
}

void coordinate(ByteWriter &writer, const Coordinate &value) noexcept {
  writer.u8(value.dimension);
  writer.u64(value.schema_digest);
  writer.u64(value.universe_id);
  writer.u64(value.world_id);
  writer.u64(value.topology_epoch);
  for (const auto axis : value.axes)
    writer.i64(axis);
  writer.u64(value.edge_progress.edge_id);
  writer.u64(value.edge_progress.units);
}

void route_metrics(ByteWriter &writer,
                   const HighDimensionRouteMetrics &value) noexcept {
  writer.u64(value.energy_cost);
  writer.u64(value.transit_ticks);
  writer.u64(value.cooldown_ticks);
  writer.u32(value.maximum_risk_basis_points);
  writer.u8(value.fold_count);
  writer.u8(value.added_axis_steps);
  writer.u16(value.touched_axis_mask);
  writer.u8(value.distinct_cutset_count);
}

[[nodiscard]] bool is_zero(const HighDimensionNode &value) noexcept {
  return value == HighDimensionNode{};
}

[[nodiscard]] bool is_zero(const HighDimensionTransition &value) noexcept {
  return value == HighDimensionTransition{};
}

[[nodiscard]] bool is_zero(std::uint64_t value) noexcept { return value == 0U; }

[[nodiscard]] bool
heads_valid(const HighDimensionAuthorityHeads &heads) noexcept {
  return heads.universe_head != 0U && heads.topology_head != 0U &&
         heads.law_head != 0U && heads.content_head != 0U;
}

[[nodiscard]] bool checked_add(std::uint64_t value,
                               std::uint64_t &total) noexcept {
  if (value > std::numeric_limits<std::uint64_t>::max() - total)
    return false;
  total += value;
  return true;
}

[[nodiscard]] std::uint16_t active_axis_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT16_C(1) << dimension) - 1U);
}

[[nodiscard]] std::uint16_t
expected_hidden_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>(active_axis_mask(dimension) &
                                    ~UINT16_C(0x0007));
}

[[nodiscard]] std::size_t find_node_index(const HighDimensionPolicy &policy,
                                          std::uint64_t id) noexcept {
  std::size_t first = 0U;
  std::size_t last = policy.node_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (policy.nodes[middle].id < id) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < policy.node_count && policy.nodes[first].id == id
             ? first
             : kMaximumHighDimensionNodes;
}

[[nodiscard]] std::size_t
find_transition_index(const HighDimensionPolicy &policy,
                      std::uint64_t id) noexcept {
  std::size_t first = 0U;
  std::size_t last = policy.transition_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (policy.transitions[middle].id < id) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < policy.transition_count && policy.transitions[first].id == id
             ? first
             : kMaximumHighDimensionTransitions;
}

struct SparseAdjacency final {
  static constexpr std::uint8_t kNoTransition =
      std::numeric_limits<std::uint8_t>::max();
  std::array<std::uint8_t, kMaximumHighDimensionNodes> first{};
  std::array<std::uint8_t, kMaximumHighDimensionTransitions> next{};
};

[[nodiscard]] bool build_adjacency(const HighDimensionPolicy &policy,
                                   SparseAdjacency &adjacency) noexcept {
  adjacency.first.fill(SparseAdjacency::kNoTransition);
  adjacency.next.fill(SparseAdjacency::kNoTransition);
  for (std::size_t index = 0; index < policy.transition_count; ++index) {
    const auto source =
        find_node_index(policy, policy.transitions[index].from_node_id);
    if (source == kMaximumHighDimensionNodes)
      return false;
    adjacency.next[index] = adjacency.first[source];
    adjacency.first[source] = static_cast<std::uint8_t>(index);
  }
  return true;
}

struct Reachability final {
  bool reachable = false;
  std::uint16_t visited = 0;
  std::uint16_t examined = 0;
};

[[nodiscard]] Reachability reachable(const HighDimensionPolicy &policy,
                                     const SparseAdjacency &adjacency,
                                     bool fixed_slice_only) noexcept {
  Reachability result{};
  const auto start = find_node_index(policy, policy.start_node_id);
  const auto objective = find_node_index(policy, policy.objective_node_id);
  if (start == kMaximumHighDimensionNodes ||
      objective == kMaximumHighDimensionNodes) {
    return result;
  }
  const auto added = policy.added_axis.axis_index;
  std::array<bool, kMaximumHighDimensionNodes> seen{};
  std::array<std::uint8_t, kMaximumHighDimensionNodes> queue{};
  std::size_t head = 0U;
  std::size_t tail = 0U;
  seen[start] = true;
  queue[tail++] = static_cast<std::uint8_t>(start);
  while (head < tail) {
    const auto node_index = queue[head++];
    ++result.visited;
    if (node_index == objective) {
      result.reachable = true;
      return result;
    }
    for (auto transition_index = adjacency.first[node_index];
         transition_index != SparseAdjacency::kNoTransition;
         transition_index = adjacency.next[transition_index]) {
      const auto &transition = policy.transitions[transition_index];
      ++result.examined;
      const auto destination = find_node_index(policy, transition.to_node_id);
      if (destination == kMaximumHighDimensionNodes)
        continue;
      if (fixed_slice_only &&
          (policy.nodes[node_index].coordinate.axes[added] !=
               policy.added_axis.spawn_coordinate ||
           policy.nodes[destination].coordinate.axes[added] !=
               policy.added_axis.spawn_coordinate)) {
        continue;
      }
      if (!seen[destination]) {
        seen[destination] = true;
        queue[tail++] = static_cast<std::uint8_t>(destination);
      }
    }
  }
  return result;
}

[[nodiscard]] bool
transition_geometry_valid(const HighDimensionPolicy &policy,
                          const HighDimensionTransition &transition) noexcept {
  const auto from_index = find_node_index(policy, transition.from_node_id);
  const auto to_index = find_node_index(policy, transition.to_node_id);
  if (transition.id == 0U || from_index == kMaximumHighDimensionNodes ||
      to_index == kMaximumHighDimensionNodes || from_index == to_index ||
      transition.transit_ticks == 0U || transition.risk_basis_points > 10000U) {
    return false;
  }
  const auto &from = policy.nodes[from_index].coordinate;
  const auto &to = policy.nodes[to_index].coordinate;
  std::uint8_t changed_count = 0U;
  std::uint8_t changed_axis = 0U;
  for (std::uint8_t axis = 0; axis < policy.successor_schema.dimension;
       ++axis) {
    if (from.axes[axis] != to.axes[axis]) {
      ++changed_count;
      changed_axis = axis;
    }
  }
  if (transition.kind == HighTransitionKind::OrdinaryEdge) {
    if (transition.plane_axis_a != 0U || transition.plane_axis_b != 0U ||
        transition.cutset_id != 0U || changed_count != 1U) {
      return false;
    }
    const auto left = from.axes[changed_axis];
    const auto right = to.axes[changed_axis];
    return (left < right && right - left == 1) ||
           (right < left && left - right == 1);
  }
  if (transition.kind != HighTransitionKind::PlaneSeam || changed_count == 0U ||
      transition.plane_axis_a >= transition.plane_axis_b ||
      transition.plane_axis_b >= policy.successor_schema.dimension ||
      static_cast<std::uint8_t>(transition.occupancy_policy) <
          static_cast<std::uint8_t>(OccupancyPolicy::Reject) ||
      static_cast<std::uint8_t>(transition.occupancy_policy) >
          static_cast<std::uint8_t>(OccupancyPolicy::Collide) ||
      transition.ai_affordance != AiAffordance::PreviewAndUse ||
      transition.allowed_actor_mask == 0U ||
      transition.preview_schema_id != policy.projection.schema_id ||
      transition.preview_lifetime_ticks == 0U ||
      transition.preview_lifetime_ticks >
          policy.projection.counterplay_window_ticks) {
    return false;
  }
  for (std::uint8_t axis = 0; axis < policy.successor_schema.dimension;
       ++axis) {
    if (from.axes[axis] != to.axes[axis] && axis != transition.plane_axis_a &&
        axis != transition.plane_axis_b) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool route_metrics(const HighDimensionPolicy &policy,
                                 const HighDimensionRoute &route,
                                 HighDimensionRouteMetrics &metrics) noexcept {
  if (route.route_id == 0U || route.step_count == 0U ||
      route.step_count > kMaximumHighDimensionRouteSteps) {
    return false;
  }
  std::uint64_t current = policy.start_node_id;
  std::uint16_t cutset_mask = 0U;
  for (std::size_t step = 0; step < route.step_count; ++step) {
    const auto index =
        find_transition_index(policy, route.transition_ids[step]);
    if (index == kMaximumHighDimensionTransitions)
      return false;
    const auto &transition = policy.transitions[index];
    if (transition.from_node_id != current ||
        !checked_add(transition.energy_cost, metrics.energy_cost) ||
        !checked_add(transition.transit_ticks, metrics.transit_ticks) ||
        !checked_add(transition.cooldown_ticks, metrics.cooldown_ticks)) {
      return false;
    }
    metrics.maximum_risk_basis_points = std::max(
        metrics.maximum_risk_basis_points, transition.risk_basis_points);
    if (transition.kind == HighTransitionKind::PlaneSeam) {
      ++metrics.fold_count;
      metrics.touched_axis_mask = static_cast<std::uint16_t>(
          metrics.touched_axis_mask | (UINT16_C(1) << transition.plane_axis_a) |
          (UINT16_C(1) << transition.plane_axis_b));
      const auto from = find_node_index(policy, transition.from_node_id);
      const auto to = find_node_index(policy, transition.to_node_id);
      if (policy.nodes[from].coordinate.axes[policy.added_axis.axis_index] !=
          policy.nodes[to].coordinate.axes[policy.added_axis.axis_index]) {
        ++metrics.added_axis_steps;
      }
    }
    if (transition.cutset_id > 0U && transition.cutset_id <= 16U) {
      cutset_mask = static_cast<std::uint16_t>(
          cutset_mask | (UINT16_C(1) << (transition.cutset_id - 1U)));
    }
    current = transition.to_node_id;
  }
  if (current != policy.objective_node_id)
    return false;
  for (std::size_t step = route.step_count;
       step < kMaximumHighDimensionRouteSteps; ++step) {
    if (!is_zero(route.transition_ids[step]))
      return false;
  }
  metrics.distinct_cutset_count =
      static_cast<std::uint8_t>(std::popcount(cutset_mask));
  return true;
}

[[nodiscard]] bool
disjoint_first_planes(const HighDimensionPolicy &policy,
                      const HighDimensionRoute &route) noexcept {
  if (route.step_count < 2U)
    return false;
  const auto first = find_transition_index(policy, route.transition_ids[0]);
  const auto second = find_transition_index(policy, route.transition_ids[1]);
  if (first == kMaximumHighDimensionTransitions ||
      second == kMaximumHighDimensionTransitions) {
    return false;
  }
  const auto &a = policy.transitions[first];
  const auto &b = policy.transitions[second];
  return a.kind == HighTransitionKind::PlaneSeam &&
         b.kind == HighTransitionKind::PlaneSeam &&
         a.plane_axis_a != b.plane_axis_a && a.plane_axis_a != b.plane_axis_b &&
         a.plane_axis_b != b.plane_axis_a && a.plane_axis_b != b.plane_axis_b;
}

[[nodiscard]] bool mechanic_proof_valid(
    const HighDimensionPolicy &policy,
    const std::array<HighDimensionRouteMetrics, kHighDimensionRouteCount>
        &metrics) noexcept {
  const auto dimension = policy.successor_schema.dimension;
  if (static_cast<std::uint8_t>(policy.mechanic) != dimension ||
      static_cast<std::uint8_t>(policy.added_axis.meaning) != dimension) {
    return false;
  }
  const auto touched = static_cast<std::uint16_t>(metrics[0].touched_axis_mask |
                                                  metrics[1].touched_axis_mask);
  if ((touched & policy.added_axis.required_route_axis_mask) !=
      policy.added_axis.required_route_axis_mask) {
    return false;
  }
  switch (policy.mechanic) {
  case EscalationMechanic::OrderedSeamComposition: {
    if (policy.routes[0].step_count < 2U || policy.routes[1].step_count < 2U) {
      return false;
    }
    const auto a0 =
        find_transition_index(policy, policy.routes[0].transition_ids[0]);
    const auto a1 =
        find_transition_index(policy, policy.routes[0].transition_ids[1]);
    const auto b0 =
        find_transition_index(policy, policy.routes[1].transition_ids[0]);
    const auto b1 =
        find_transition_index(policy, policy.routes[1].transition_ids[1]);
    if (a0 == kMaximumHighDimensionTransitions ||
        a1 == kMaximumHighDimensionTransitions ||
        b0 == kMaximumHighDimensionTransitions ||
        b1 == kMaximumHighDimensionTransitions) {
      return false;
    }
    const auto &first_a = policy.transitions[a0];
    const auto &second_a = policy.transitions[a1];
    const auto &first_b = policy.transitions[b0];
    const auto &second_b = policy.transitions[b1];
    const bool reverse_order = first_a.plane_axis_a == second_b.plane_axis_a &&
                               first_a.plane_axis_b == second_b.plane_axis_b &&
                               second_a.plane_axis_a == first_b.plane_axis_a &&
                               second_a.plane_axis_b == first_b.plane_axis_b;
    const auto midpoint_a = find_node_index(policy, second_a.to_node_id);
    const auto midpoint_b = find_node_index(policy, second_b.to_node_id);
    return reverse_order && midpoint_a != kMaximumHighDimensionNodes &&
           midpoint_b != kMaximumHighDimensionNodes &&
           policy.nodes[midpoint_a].coordinate !=
               policy.nodes[midpoint_b].coordinate;
  }
  case EscalationMechanic::ChangingAxialCutset:
    return metrics[0].distinct_cutset_count >= 1U &&
           metrics[1].distinct_cutset_count >= 1U;
  case EscalationMechanic::DisjointPlanePairs:
    return disjoint_first_planes(policy, policy.routes[0]) &&
           disjoint_first_planes(policy, policy.routes[1]);
  case EscalationMechanic::PinnedThreeFoldRoute:
    return metrics[0].fold_count >= 3U && metrics[1].fold_count >= 3U;
  case EscalationMechanic::FourTransitionTradeoff:
    return metrics[0].fold_count >= 4U && metrics[1].fold_count >= 4U;
  case EscalationMechanic::HostileDualCutsets:
    return metrics[0].distinct_cutset_count >= 2U &&
           metrics[1].distinct_cutset_count >= 2U;
  case EscalationMechanic::AllAxesFinalObjective:
    return (touched & active_axis_mask(dimension)) ==
           active_axis_mask(dimension);
  }
  return false;
}

[[nodiscard]] ProjectionCounterplay
expected_counterplay(std::uint8_t dimension) noexcept {
  return static_cast<ProjectionCounterplay>(dimension - 5U);
}

[[nodiscard]] bool
projection_valid(const HighDimensionPolicy &policy) noexcept {
  const auto &projection = policy.projection;
  return projection.version == 1U && projection.schema_id != 0U &&
         projection.view_axes == std::array<std::uint8_t, 3>{0U, 1U, 2U} &&
         projection.view_signs == std::array<std::int8_t, 3>{1, 1, 1} &&
         projection.hidden_axis_mask ==
             expected_hidden_mask(policy.successor_schema.dimension) &&
         projection.required_route_previews == kHighDimensionRouteCount &&
         projection.maximum_simultaneous_choices == kHighDimensionRouteCount &&
         projection.counterplay ==
             expected_counterplay(policy.successor_schema.dimension) &&
         projection.counterplay_window_ticks > 0U &&
         (projection.disclosure_flags & kRequiredProjectionFlags) ==
             kRequiredProjectionFlags;
}

[[nodiscard]] std::uint32_t
route_step_count(const HighDimensionPolicy &policy) noexcept {
  return static_cast<std::uint32_t>(policy.routes[0].step_count) +
         static_cast<std::uint32_t>(policy.routes[1].step_count);
}

[[nodiscard]] std::uint32_t
logical_resident_bytes(const HighDimensionPolicy &policy) noexcept {
  return policy.storage.resident_coordinate_bytes +
         policy.storage.resident_topology_bytes +
         policy.storage.resident_route_bytes;
}

[[nodiscard]] bool storage_valid(const HighDimensionPolicy &policy) noexcept {
  const auto dimension = policy.successor_schema.dimension;
  const auto coordinates = static_cast<std::uint32_t>(policy.node_count) *
                           static_cast<std::uint32_t>(dimension) * 8U;
  const auto reserved = static_cast<std::uint32_t>(policy.node_count) *
                        static_cast<std::uint32_t>(kAxisCapacity) * 8U;
  const auto topology = static_cast<std::uint32_t>(policy.node_count) *
                            kLogicalNodeIdentityBytes +
                        static_cast<std::uint32_t>(policy.transition_count) *
                            kLogicalTransitionBytes;
  const auto routes = static_cast<std::uint32_t>(kHighDimensionRouteCount) *
                          kLogicalRouteFixedBytes +
                      route_step_count(policy) * 8U;
  const auto plane_count =
      static_cast<std::uint16_t>(dimension * (dimension - 1U) / 2U);
  const auto &storage = policy.storage;
  return storage.resident_coordinate_bytes == coordinates &&
         storage.reserved_coordinate_bytes == reserved &&
         storage.resident_topology_bytes == topology &&
         storage.resident_route_bytes == routes &&
         storage.maximum_resident_bytes == kMaximumHighDimensionResidentBytes &&
         logical_resident_bytes(policy) <= storage.maximum_resident_bytes &&
         storage.maximum_canonical_policy_bytes ==
             kMaximumHighDimensionCanonicalBytes &&
         storage.plane_count == plane_count &&
         storage.resident_node_count == policy.node_count &&
         storage.resident_transition_count == policy.transition_count;
}

[[nodiscard]] std::uint64_t
hash_bytes(const HighDimensionCanonicalBytes &bytes) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (std::size_t index = 0; index < bytes.size; ++index) {
    hash ^= static_cast<std::uint8_t>(bytes.bytes[index]);
    hash *= kFnvPrime;
  }
  return hash;
}

[[nodiscard]] std::uint64_t
evidence_head(const HighDimensionPolicy &policy) noexcept {
  std::uint64_t hash = kFnvOffset;
  const std::array<std::uint64_t, 7> values{
      kEvidenceDomain,
      policy.policy_digest,
      policy.heads.universe_head,
      policy.heads.topology_head,
      policy.heads.law_head,
      policy.heads.content_head,
      policy.successor_schema.dimension,
  };
  for (const auto value : values) {
    for (unsigned shift = 0; shift < 64U; shift += 8U) {
      hash ^= static_cast<std::uint8_t>(value >> shift);
      hash *= kFnvPrime;
    }
  }
  return hash;
}

} // namespace

bool encode_high_dimension_policy(
    const HighDimensionPolicy &policy,
    HighDimensionCanonicalBytes &output) noexcept {
  if (policy.node_count > kMaximumHighDimensionNodes ||
      policy.transition_count > kMaximumHighDimensionTransitions) {
    return false;
  }
  HighDimensionCanonicalBytes candidate{};
  ByteWriter writer(candidate);
  writer.u32(policy.version);
  axis_schema(writer, policy.predecessor_schema);
  axis_schema(writer, policy.successor_schema);
  writer.u64(policy.heads.universe_head);
  writer.u64(policy.heads.topology_head);
  writer.u64(policy.heads.law_head);
  writer.u64(policy.heads.content_head);
  writer.u8(static_cast<std::uint8_t>(policy.mechanic));
  writer.u8(policy.added_axis.dimension);
  writer.u8(policy.added_axis.axis_index);
  writer.u64(policy.added_axis.axis_id);
  writer.u8(static_cast<std::uint8_t>(policy.added_axis.meaning));
  writer.u64(policy.added_axis.spatial_unit_id);
  writer.u64(policy.added_axis.reference_frame_id);
  writer.i64(policy.added_axis.bounds.minimum);
  writer.i64(policy.added_axis.bounds.maximum);
  writer.i64(policy.added_axis.spawn_coordinate);
  writer.i64(policy.added_axis.objective_coordinate);
  writer.u16(policy.added_axis.required_route_axis_mask);
  writer.u32(policy.added_axis.active_coordinate_bytes_per_node);
  writer.u32(policy.added_axis.reserved_coordinate_bytes_per_node);
  writer.u64(policy.start_node_id);
  writer.u64(policy.objective_node_id);
  writer.u64(policy.completion_event_identity);
  writer.u32(policy.completion_event_version);
  writer.u8(policy.node_count);
  for (const auto &node : policy.nodes) {
    writer.u64(node.id);
    coordinate(writer, node.coordinate);
  }
  writer.u8(policy.transition_count);
  for (const auto &transition : policy.transitions) {
    writer.u64(transition.id);
    writer.u8(static_cast<std::uint8_t>(transition.kind));
    writer.u64(transition.from_node_id);
    writer.u64(transition.to_node_id);
    writer.u8(transition.plane_axis_a);
    writer.u8(transition.plane_axis_b);
    writer.u8(transition.cutset_id);
    writer.u8(static_cast<std::uint8_t>(transition.occupancy_policy));
    writer.u8(static_cast<std::uint8_t>(transition.ai_affordance));
    writer.u64(transition.allowed_actor_mask);
    writer.u64(transition.preview_schema_id);
    writer.u64(transition.preview_lifetime_ticks);
    writer.u64(transition.energy_cost);
    writer.u64(transition.transit_ticks);
    writer.u64(transition.cooldown_ticks);
    writer.u32(transition.risk_basis_points);
  }
  for (const auto &route : policy.routes) {
    writer.u64(route.route_id);
    writer.u8(route.step_count);
    for (const auto transition_id : route.transition_ids)
      writer.u64(transition_id);
    route_metrics(writer, route.expected_metrics);
  }
  writer.u64(policy.feasibility.deadline_transit_ticks);
  writer.u64(policy.feasibility.constrained_energy_budget);
  writer.u32(policy.feasibility.constrained_risk_budget_basis_points);
  writer.u32(policy.projection.version);
  writer.u64(policy.projection.schema_id);
  for (const auto axis : policy.projection.view_axes)
    writer.u8(axis);
  for (const auto sign : policy.projection.view_signs)
    writer.i8(sign);
  writer.u16(policy.projection.hidden_axis_mask);
  writer.u8(policy.projection.required_route_previews);
  writer.u8(policy.projection.maximum_simultaneous_choices);
  writer.u8(static_cast<std::uint8_t>(policy.projection.counterplay));
  writer.u64(policy.projection.counterplay_window_ticks);
  writer.u64(policy.projection.disclosure_flags);
  writer.u32(policy.storage.resident_coordinate_bytes);
  writer.u32(policy.storage.reserved_coordinate_bytes);
  writer.u32(policy.storage.resident_topology_bytes);
  writer.u32(policy.storage.resident_route_bytes);
  writer.u32(policy.storage.maximum_resident_bytes);
  writer.u32(policy.storage.maximum_canonical_policy_bytes);
  writer.u16(policy.storage.plane_count);
  writer.u16(policy.storage.resident_node_count);
  writer.u16(policy.storage.resident_transition_count);
  writer.u64(0U);
  if (!writer.valid())
    return false;
  output = candidate;
  return true;
}

std::uint64_t compute_high_dimension_policy_digest(
    const HighDimensionPolicy &policy) noexcept {
  HighDimensionCanonicalBytes bytes{};
  return encode_high_dimension_policy(policy, bytes) ? hash_bytes(bytes) : 0U;
}

bool high_dimension_policy_equal(const HighDimensionPolicy &left,
                                 const HighDimensionPolicy &right) noexcept {
  HighDimensionCanonicalBytes left_bytes{};
  HighDimensionCanonicalBytes right_bytes{};
  return encode_high_dimension_policy(left, left_bytes) &&
         encode_high_dimension_policy(right, right_bytes) &&
         left_bytes == right_bytes;
}

HighDimensionStatus
admit_high_dimension_policy(const HighDimensionPolicy &policy,
                            HighDimensionAdmission &output) noexcept {
  if (policy.version != kHighDimensionPolicyVersion) {
    return HighDimensionStatus::UnsupportedVersion;
  }
  const auto dimension = policy.successor_schema.dimension;
  if (dimension < 6U || dimension > kMaximumDimension ||
      policy.predecessor_schema.dimension + 1U != dimension) {
    return HighDimensionStatus::UnsupportedDimension;
  }
  if (validate_axis_schema(policy.predecessor_schema) != SchemaStatus::Valid) {
    return HighDimensionStatus::InvalidPredecessorSchema;
  }
  if (validate_axis_schema(policy.successor_schema) != SchemaStatus::Valid) {
    return HighDimensionStatus::InvalidSuccessorSchema;
  }
  if (policy.predecessor_schema.universe_id ==
          policy.successor_schema.universe_id ||
      policy.predecessor_schema.spatial_unit_id !=
          policy.successor_schema.spatial_unit_id ||
      policy.predecessor_schema.reference_frame_id !=
          policy.successor_schema.reference_frame_id) {
    return HighDimensionStatus::PrefixNotPreserved;
  }
  for (std::size_t axis = 0; axis < policy.predecessor_schema.dimension;
       ++axis) {
    if (policy.predecessor_schema.axis_ids[axis] !=
            policy.successor_schema.axis_ids[axis] ||
        policy.predecessor_schema.bounds[axis] !=
            policy.successor_schema.bounds[axis]) {
      return HighDimensionStatus::PrefixNotPreserved;
    }
  }
  if (!heads_valid(policy.heads)) {
    return HighDimensionStatus::InvalidAuthorityHeads;
  }
  const auto added_index = static_cast<std::uint8_t>(dimension - 1U);
  if (policy.added_axis.dimension != dimension ||
      policy.added_axis.axis_index != added_index ||
      policy.added_axis.axis_id !=
          policy.successor_schema.axis_ids[added_index] ||
      policy.added_axis.spatial_unit_id !=
          policy.successor_schema.spatial_unit_id ||
      policy.added_axis.reference_frame_id !=
          policy.successor_schema.reference_frame_id ||
      policy.added_axis.bounds != policy.successor_schema.bounds[added_index] ||
      policy.added_axis.spawn_coordinate < policy.added_axis.bounds.minimum ||
      policy.added_axis.spawn_coordinate > policy.added_axis.bounds.maximum ||
      policy.added_axis.objective_coordinate <
          policy.added_axis.bounds.minimum ||
      policy.added_axis.objective_coordinate >
          policy.added_axis.bounds.maximum ||
      policy.added_axis.objective_coordinate ==
          policy.added_axis.spawn_coordinate ||
      policy.added_axis.required_route_axis_mask == 0U ||
      (policy.added_axis.required_route_axis_mask &
       ~active_axis_mask(dimension)) != 0U ||
      policy.added_axis.active_coordinate_bytes_per_node !=
          static_cast<std::uint32_t>(dimension) * 8U ||
      policy.added_axis.reserved_coordinate_bytes_per_node !=
          static_cast<std::uint32_t>(kAxisCapacity) * 8U ||
      axis_gameplay_meaning(policy.added_axis.meaning).empty()) {
    return HighDimensionStatus::InvalidAxisContract;
  }
  if (policy.start_node_id == 0U || policy.objective_node_id == 0U ||
      policy.start_node_id == policy.objective_node_id ||
      policy.completion_event_identity == 0U ||
      policy.completion_event_version == 0U) {
    return HighDimensionStatus::MissingIdentity;
  }
  if (policy.node_count == 0U ||
      policy.node_count > kMaximumHighDimensionNodes ||
      policy.transition_count == 0U ||
      policy.transition_count > kMaximumHighDimensionTransitions) {
    return HighDimensionStatus::CapacityExceeded;
  }
  for (std::size_t index = policy.node_count;
       index < kMaximumHighDimensionNodes; ++index) {
    if (!is_zero(policy.nodes[index])) {
      return HighDimensionStatus::DirtyInactiveRecord;
    }
  }
  for (std::size_t index = policy.transition_count;
       index < kMaximumHighDimensionTransitions; ++index) {
    if (!is_zero(policy.transitions[index])) {
      return HighDimensionStatus::DirtyInactiveRecord;
    }
  }
  for (std::size_t index = 0; index < policy.node_count; ++index) {
    if (policy.nodes[index].id == 0U ||
        validate_coordinate(policy.successor_schema,
                            policy.nodes[index].coordinate) !=
            CoordinateStatus::Valid) {
      return HighDimensionStatus::InvalidNode;
    }
    if (index > 0U && policy.nodes[index - 1U].id >= policy.nodes[index].id) {
      return HighDimensionStatus::UnstableRecordOrder;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      if (policy.nodes[prior].coordinate == policy.nodes[index].coordinate) {
        return HighDimensionStatus::InvalidNode;
      }
    }
  }
  if (find_node_index(policy, policy.start_node_id) ==
          kMaximumHighDimensionNodes ||
      find_node_index(policy, policy.objective_node_id) ==
          kMaximumHighDimensionNodes) {
    return HighDimensionStatus::InvalidNode;
  }
  for (std::size_t index = 0; index < policy.transition_count; ++index) {
    if (index > 0U &&
        policy.transitions[index - 1U].id >= policy.transitions[index].id) {
      return HighDimensionStatus::UnstableRecordOrder;
    }
    if (!transition_geometry_valid(policy, policy.transitions[index])) {
      return HighDimensionStatus::InvalidTransition;
    }
  }
  if (policy.routes[0].route_id == 0U ||
      policy.routes[0].route_id >= policy.routes[1].route_id) {
    return HighDimensionStatus::UnstableRecordOrder;
  }
  std::array<HighDimensionRouteMetrics, kHighDimensionRouteCount> metrics{};
  for (std::size_t route = 0; route < kHighDimensionRouteCount; ++route) {
    if (!route_metrics(policy, policy.routes[route], metrics[route])) {
      // Overflow and malformed paths both fail closed; distinguish a saturated
      // expected total to make overflow diagnostics stable.
      if (policy.routes[route].expected_metrics.energy_cost ==
              std::numeric_limits<std::uint64_t>::max() ||
          policy.routes[route].expected_metrics.transit_ticks ==
              std::numeric_limits<std::uint64_t>::max() ||
          policy.routes[route].expected_metrics.cooldown_ticks ==
              std::numeric_limits<std::uint64_t>::max()) {
        return HighDimensionStatus::ArithmeticOverflow;
      }
      return HighDimensionStatus::InvalidRoute;
    }
    if (metrics[route].added_axis_steps == 0U) {
      return HighDimensionStatus::RouteDoesNotUseAddedAxis;
    }
    if (metrics[route] != policy.routes[route].expected_metrics) {
      return HighDimensionStatus::RouteMetricsMismatch;
    }
  }
  if (metrics[0] == metrics[1]) {
    return HighDimensionStatus::RoutesNotStrategicallyDistinct;
  }
  const std::array<bool, kHighDimensionRouteCount> meets_deadline{
      metrics[0].transit_ticks <= policy.feasibility.deadline_transit_ticks,
      metrics[1].transit_ticks <= policy.feasibility.deadline_transit_ticks,
  };
  const std::array<bool, kHighDimensionRouteCount> meets_constraints{
      metrics[0].energy_cost <= policy.feasibility.constrained_energy_budget &&
          metrics[0].maximum_risk_basis_points <=
              policy.feasibility.constrained_risk_budget_basis_points,
      metrics[1].energy_cost <= policy.feasibility.constrained_energy_budget &&
          metrics[1].maximum_risk_basis_points <=
              policy.feasibility.constrained_risk_budget_basis_points,
  };
  if (meets_deadline[0] == meets_deadline[1] ||
      meets_constraints[0] == meets_constraints[1] ||
      meets_deadline[0] == meets_constraints[0]) {
    return HighDimensionStatus::FeasibilityMismatch;
  }
  SparseAdjacency adjacency{};
  if (!build_adjacency(policy, adjacency)) {
    return HighDimensionStatus::InvalidTransition;
  }
  const auto full = reachable(policy, adjacency, false);
  if (!full.reachable)
    return HighDimensionStatus::ObjectiveNotReachable;
  const auto fixed = reachable(policy, adjacency, true);
  if (fixed.reachable)
    return HighDimensionStatus::AblationDidNotFail;
  const auto start = find_node_index(policy, policy.start_node_id);
  const auto objective = find_node_index(policy, policy.objective_node_id);
  bool quotient_collision = true;
  for (std::size_t axis = 0; axis < policy.predecessor_schema.dimension;
       ++axis) {
    quotient_collision =
        quotient_collision && policy.nodes[start].coordinate.axes[axis] ==
                                  policy.nodes[objective].coordinate.axes[axis];
  }
  if (!quotient_collision)
    return HighDimensionStatus::QuotientDoesNotCollide;
  if (!mechanic_proof_valid(policy, metrics)) {
    return HighDimensionStatus::InvalidMechanicProof;
  }
  if (!projection_valid(policy)) {
    return HighDimensionStatus::InvalidProjectionContract;
  }
  if (!storage_valid(policy)) {
    return HighDimensionStatus::InvalidStorageContract;
  }
  HighDimensionCanonicalBytes bytes{};
  if (!encode_high_dimension_policy(policy, bytes)) {
    return HighDimensionStatus::CanonicalEncodingOverflow;
  }
  const auto digest = hash_bytes(bytes);
  if (digest == 0U || digest != policy.policy_digest) {
    return HighDimensionStatus::PolicyDigestMismatch;
  }
  HighDimensionAdmission candidate{};
  candidate.version = kHighDimensionAdmissionVersion;
  candidate.status = HighDimensionStatus::Valid;
  candidate.dimension = dimension;
  candidate.policy_digest = digest;
  candidate.evidence_head = evidence_head(policy);
  candidate.heads = policy.heads;
  candidate.route_metrics = metrics;
  candidate.objective_reachable = true;
  candidate.fixed_slice_unreachable = true;
  candidate.quotient_collision = true;
  candidate.visited_nodes = full.visited;
  candidate.examined_transitions = full.examined;
  candidate.resident_bytes = logical_resident_bytes(policy);
  candidate.canonical_policy = bytes;
  output = candidate;
  return HighDimensionStatus::Valid;
}

bool high_dimension_admission_matches(
    const HighDimensionAdmission &admission,
    const HighDimensionPolicy &policy) noexcept {
  HighDimensionAdmission recomputed{};
  return admit_high_dimension_policy(policy, recomputed) ==
             HighDimensionStatus::Valid &&
         recomputed == admission;
}

} // namespace latticewake::universe::progression::high_dimensions
