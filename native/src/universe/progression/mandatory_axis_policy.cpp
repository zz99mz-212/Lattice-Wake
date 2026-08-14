#include "universe/progression/mandatory_axis_policy.hpp"

#include <algorithm>
#include <limits>

#include "universe/plane_catalog.hpp"
#include "universe/topology/seam_registry.hpp"

namespace latticewake::universe::progression {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kEvidenceDomain = UINT64_C(0x44494d3030354131);
constexpr std::uint64_t kRequiredProjectionFlags =
    ProjectionCoordinateLabels | ProjectionHiddenAxisContours |
    ProjectionRouteRibbons | ProjectionPlaneIdentity |
    ProjectionCostAndThreat;
constexpr std::size_t kMaximumGraphArcs =
    2U * kMaximumPolicyEdges + kMaximumPolicySeams;

class ByteWriter final {
 public:
  explicit ByteWriter(CanonicalPolicyBytes& output) noexcept : output_(output) {}

  void u8(std::uint8_t value) noexcept {
    if (output_.size == output_.bytes.size()) {
      valid_ = false;
      return;
    }
    output_.bytes[output_.size++] = static_cast<std::byte>(value);
  }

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
  CanonicalPolicyBytes& output_;
  bool valid_ = true;
};

void axis_schema(ByteWriter& writer, const AxisSchema& value) noexcept {
  writer.u8(value.dimension);
  writer.u64(value.universe_id);
  writer.u64(value.world_id);
  writer.u64(value.topology_epoch);
  writer.u64(value.spatial_unit_id);
  writer.u64(value.reference_frame_id);
  for (const auto axis_id : value.axis_ids) writer.u64(axis_id);
  for (const auto bounds : value.bounds) {
    writer.i64(bounds.minimum);
    writer.i64(bounds.maximum);
  }
  writer.u64(value.schema_digest);
}

void coordinate(ByteWriter& writer, const Coordinate& value) noexcept {
  writer.u8(value.dimension);
  writer.u64(value.schema_digest);
  writer.u64(value.universe_id);
  writer.u64(value.world_id);
  writer.u64(value.topology_epoch);
  for (const auto axis : value.axes) writer.i64(axis);
  writer.u64(value.edge_progress.edge_id);
  writer.u64(value.edge_progress.units);
}

void plane(ByteWriter& writer, const PlaneIdentity& value) noexcept {
  writer.u64(value.universe_id);
  writer.u64(value.schema_digest);
  writer.u8(value.dimension);
  writer.u8(value.axis_a);
  writer.u8(value.axis_b);
  writer.u64(value.axis_a_id);
  writer.u64(value.axis_b_id);
  writer.u8(value.catalog_index);
}

void transform(ByteWriter& writer,
               const SignedPermutationTransform& value) noexcept {
  for (const auto source : value.source_for_destination) writer.u8(source);
  for (const auto sign : value.sign) writer.u8(static_cast<std::uint8_t>(sign));
  for (const auto translation : value.translation) writer.i64(translation);
}

void seam(ByteWriter& writer, const SeamDefinition& value) noexcept {
  writer.u64(value.id);
  writer.u64(value.inverse_id);
  writer.u64(value.one_way_law_id);
  coordinate(writer, value.source_surface);
  writer.u64(value.source_node_id);
  writer.u64(value.destination_node_id);
  plane(writer, value.plane);
  transform(writer, value.transform);
  writer.u64(value.energy_cost);
  writer.u64(value.transit_ticks);
  writer.u64(value.cooldown_ticks);
  writer.u32(value.risk_basis_points);
  writer.u32(value.arrival_noise_milliunits);
  writer.u8(static_cast<std::uint8_t>(value.occupancy_policy));
  writer.u64(value.allowed_actor_mask);
  writer.u8(static_cast<std::uint8_t>(value.ai_affordance));
  writer.u64(value.preview_schema_id);
  writer.u64(value.topology_head);
  writer.u64(value.destination_head);
  writer.u64(value.law_head);
  writer.u64(value.preview_lifetime_ticks);
}

void route_metrics(ByteWriter& writer, const RouteMetrics& value) noexcept {
  writer.u64(value.energy_cost);
  writer.u64(value.transit_ticks);
  writer.u64(value.cooldown_ticks);
  writer.u32(value.maximum_risk_basis_points);
  writer.u16(value.ordinary_steps);
  writer.u16(value.added_axis_steps);
}

[[nodiscard]] bool authority_heads_valid(const AuthorityHeads& heads) noexcept {
  return heads.universe_head != 0U && heads.topology_head != 0U &&
         heads.law_head != 0U && heads.content_head != 0U;
}

[[nodiscard]] bool predecessor_prefix_preserved(
    const MandatoryAxisPolicy& policy) noexcept {
  const auto& predecessor = policy.predecessor_schema;
  const auto& successor = policy.successor_schema;
  if (predecessor.dimension != 4U || successor.dimension != 5U ||
      predecessor.universe_id == successor.universe_id ||
      predecessor.spatial_unit_id != successor.spatial_unit_id ||
      predecessor.reference_frame_id != successor.reference_frame_id) {
    return false;
  }
  for (std::size_t axis = 0; axis < 4U; ++axis) {
    if (predecessor.axis_ids[axis] != successor.axis_ids[axis] ||
        predecessor.bounds[axis] != successor.bounds[axis]) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool seam_is_zero(const SeamDefinition& value) noexcept {
  const SeamDefinition empty{};
  return value.id == empty.id && value.inverse_id == empty.inverse_id &&
         value.one_way_law_id == empty.one_way_law_id &&
         value.source_surface == empty.source_surface &&
         value.source_node_id == empty.source_node_id &&
         value.destination_node_id == empty.destination_node_id &&
         value.plane == empty.plane && value.transform == empty.transform &&
         value.energy_cost == empty.energy_cost &&
         value.transit_ticks == empty.transit_ticks &&
         value.cooldown_ticks == empty.cooldown_ticks &&
         value.risk_basis_points == empty.risk_basis_points &&
         value.arrival_noise_milliunits == empty.arrival_noise_milliunits &&
         value.occupancy_policy == empty.occupancy_policy &&
         value.allowed_actor_mask == empty.allowed_actor_mask &&
         value.ai_affordance == empty.ai_affordance &&
         value.preview_schema_id == empty.preview_schema_id &&
         value.topology_head == empty.topology_head &&
         value.destination_head == empty.destination_head &&
         value.law_head == empty.law_head &&
         value.preview_lifetime_ticks == empty.preview_lifetime_ticks;
}

[[nodiscard]] bool inactive_records_are_zero(
    const MandatoryAxisPolicy& policy) noexcept {
  for (std::size_t index = policy.node_count; index < policy.nodes.size(); ++index) {
    if (!(policy.nodes[index] == TopologyNode{})) return false;
  }
  for (std::size_t index = policy.edge_count; index < policy.edges.size(); ++index) {
    if (!(policy.edges[index] == OrdinaryEdge{})) return false;
  }
  for (std::size_t index = policy.seam_count; index < policy.seams.size(); ++index) {
    if (!seam_is_zero(policy.seams[index])) return false;
  }
  for (const auto& route : policy.routes) {
    for (std::size_t index = route.step_count; index < route.steps.size(); ++index) {
      if (!(route.steps[index] == RouteStep{})) return false;
    }
  }
  return true;
}

[[nodiscard]] bool records_are_strictly_ordered(
    const MandatoryAxisPolicy& policy) noexcept {
  for (std::size_t index = 1; index < policy.node_count; ++index) {
    if (policy.nodes[index - 1U].id >= policy.nodes[index].id) return false;
  }
  for (std::size_t index = 1; index < policy.edge_count; ++index) {
    if (policy.edges[index - 1U].id >= policy.edges[index].id) return false;
  }
  for (std::size_t index = 1; index < policy.seam_count; ++index) {
    if (policy.seams[index - 1U].id >= policy.seams[index].id) return false;
  }
  return policy.routes[0].route_id < policy.routes[1].route_id;
}

template <std::size_t Capacity>
class IdIndex final {
 public:
  static_assert(Capacity != 0U && (Capacity & (Capacity - 1U)) == 0U);

  [[nodiscard]] bool insert(std::uint64_t id, std::uint8_t index) noexcept {
    if (id == 0U) return false;
    std::size_t bucket = hash(id);
    for (std::size_t probe = 0; probe < Capacity; ++probe) {
      if (ids_[bucket] == 0U) {
        ids_[bucket] = id;
        indexes_[bucket] = static_cast<std::uint8_t>(index + 1U);
        return true;
      }
      if (ids_[bucket] == id) return false;
      bucket = (bucket + 1U) & (Capacity - 1U);
    }
    return false;
  }

  [[nodiscard]] std::size_t find(std::uint64_t id) const noexcept {
    std::size_t bucket = hash(id);
    for (std::size_t probe = 0; probe < Capacity; ++probe) {
      if (ids_[bucket] == 0U) return kNotFound;
      if (ids_[bucket] == id) {
        return static_cast<std::size_t>(indexes_[bucket] - 1U);
      }
      bucket = (bucket + 1U) & (Capacity - 1U);
    }
    return kNotFound;
  }

  static constexpr std::size_t kNotFound = static_cast<std::size_t>(-1);

 private:
  [[nodiscard]] static std::size_t hash(std::uint64_t value) noexcept {
    value ^= value >> 30U;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27U;
    value *= UINT64_C(0x94d049bb133111eb);
    value ^= value >> 31U;
    return static_cast<std::size_t>(value) & (Capacity - 1U);
  }

  std::array<std::uint64_t, Capacity> ids_{};
  std::array<std::uint8_t, Capacity> indexes_{};
};

struct ProofGraph final {
  IdIndex<32U> nodes{};
  IdIndex<64U> edges{};
  IdIndex<16U> seams{};
  std::array<std::uint8_t, kMaximumPolicyNodes> adjacency_count{};
  std::array<std::array<std::uint8_t, kMaximumGraphArcs>,
             kMaximumPolicyNodes>
      adjacency{};
};

[[nodiscard]] bool append_arc(ProofGraph& graph, std::size_t from,
                              std::size_t to) noexcept {
  if (from >= kMaximumPolicyNodes || to >= kMaximumPolicyNodes ||
      graph.adjacency_count[from] == kMaximumGraphArcs) {
    return false;
  }
  graph.adjacency[from][graph.adjacency_count[from]++] =
      static_cast<std::uint8_t>(to);
  return true;
}

[[nodiscard]] bool build_proof_graph(const MandatoryAxisPolicy& policy,
                                     ProofGraph& graph) noexcept {
  for (std::size_t index = 0; index < policy.node_count; ++index) {
    if (!graph.nodes.insert(policy.nodes[index].id,
                            static_cast<std::uint8_t>(index))) {
      return false;
    }
  }
  for (std::size_t index = 0; index < policy.edge_count; ++index) {
    const auto& edge = policy.edges[index];
    if (!graph.edges.insert(edge.id, static_cast<std::uint8_t>(index))) return false;
    const auto left = graph.nodes.find(edge.endpoint_a);
    const auto right = graph.nodes.find(edge.endpoint_b);
    if (left == IdIndex<32U>::kNotFound || right == IdIndex<32U>::kNotFound ||
        !append_arc(graph, left, right) || !append_arc(graph, right, left)) {
      return false;
    }
  }
  for (std::size_t index = 0; index < policy.seam_count; ++index) {
    const auto& value = policy.seams[index];
    if (!graph.seams.insert(value.id, static_cast<std::uint8_t>(index))) return false;
    const auto from = graph.nodes.find(value.source_node_id);
    const auto to = graph.nodes.find(value.destination_node_id);
    if (from == IdIndex<32U>::kNotFound || to == IdIndex<32U>::kNotFound ||
        !append_arc(graph, from, to)) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool reachable(const MandatoryAxisPolicy& policy,
                             const ProofGraph& graph,
                             bool fixed_added_axis_slice) noexcept {
  const auto source = graph.nodes.find(policy.start_node_id);
  const auto destination = graph.nodes.find(policy.objective_node_id);
  if (source == IdIndex<32U>::kNotFound ||
      destination == IdIndex<32U>::kNotFound) {
    return false;
  }
  const auto admitted = [&](std::size_t index) noexcept {
    return !fixed_added_axis_slice ||
           policy.nodes[index].coordinate.axes[policy.added_axis_index] ==
               policy.added_axis_spawn_coordinate;
  };
  if (!admitted(source) || !admitted(destination)) return false;

  std::array<bool, kMaximumPolicyNodes> visited{};
  std::array<std::uint8_t, kMaximumPolicyNodes> queue{};
  std::size_t read = 0;
  std::size_t write = 0;
  visited[source] = true;
  queue[write++] = static_cast<std::uint8_t>(source);
  while (read < write) {
    const auto current = static_cast<std::size_t>(queue[read++]);
    if (current == destination) return true;
    for (std::size_t position = 0; position < graph.adjacency_count[current];
         ++position) {
      const auto next = static_cast<std::size_t>(graph.adjacency[current][position]);
      if (!visited[next] && admitted(next)) {
        visited[next] = true;
        queue[write++] = static_cast<std::uint8_t>(next);
      }
    }
  }
  return false;
}

[[nodiscard]] bool checked_add(std::uint64_t left, std::uint64_t right,
                               std::uint64_t& output) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  output = left + right;
  return true;
}

[[nodiscard]] MandatoryAxisStatus evaluate_route(
    const MandatoryAxisPolicy& policy, const ProofGraph& graph,
    const SeamRegistry& registry, const RouteWitness& route,
    RouteMetrics& metrics) noexcept {
  if (route.route_id == 0U || route.step_count == 0U ||
      route.step_count > route.steps.size()) {
    return MandatoryAxisStatus::InvalidRoute;
  }
  auto current = policy.start_node_id;
  RouteMetrics candidate{};
  for (std::size_t position = 0; position < route.step_count; ++position) {
    const auto& step = route.steps[position];
    if (step.transition_id == 0U || step.from_node_id != current ||
        step.to_node_id == 0U) {
      return MandatoryAxisStatus::InvalidRoute;
    }
    const auto from_index = graph.nodes.find(step.from_node_id);
    const auto to_index = graph.nodes.find(step.to_node_id);
    if (from_index == IdIndex<32U>::kNotFound ||
        to_index == IdIndex<32U>::kNotFound) {
      return MandatoryAxisStatus::InvalidRoute;
    }
    const auto& from = policy.nodes[from_index].coordinate;
    const auto& to = policy.nodes[to_index].coordinate;

    if (step.kind == RouteStepKind::OrdinaryEdge) {
      const auto edge_index = graph.edges.find(step.transition_id);
      if (edge_index == IdIndex<64U>::kNotFound) {
        return MandatoryAxisStatus::InvalidRoute;
      }
      const auto& edge = policy.edges[edge_index];
      const bool endpoints_match =
          (edge.endpoint_a == step.from_node_id &&
           edge.endpoint_b == step.to_node_id) ||
          (edge.endpoint_b == step.from_node_id &&
           edge.endpoint_a == step.to_node_id);
      if (!endpoints_match) return MandatoryAxisStatus::InvalidRoute;
      ++candidate.ordinary_steps;
      if (from.axes[policy.added_axis_index] !=
          to.axes[policy.added_axis_index]) {
        ++candidate.added_axis_steps;
      }
    } else if (step.kind == RouteStepKind::Seam) {
      const auto seam_index = graph.seams.find(step.transition_id);
      const auto* admitted_seam = registry.find(step.transition_id);
      if (seam_index == IdIndex<16U>::kNotFound || admitted_seam == nullptr ||
          admitted_seam->source_node_id != step.from_node_id ||
          admitted_seam->destination_node_id != step.to_node_id ||
          registry.validate_reference(step.transition_id) !=
              SeamRegistryStatus::Valid) {
        return MandatoryAxisStatus::InvalidRoute;
      }
      std::uint64_t sum = 0;
      if (!checked_add(candidate.energy_cost, admitted_seam->energy_cost, sum)) {
        return MandatoryAxisStatus::InvalidRoute;
      }
      candidate.energy_cost = sum;
      if (!checked_add(candidate.transit_ticks, admitted_seam->transit_ticks,
                       sum)) {
        return MandatoryAxisStatus::InvalidRoute;
      }
      candidate.transit_ticks = sum;
      if (!checked_add(candidate.cooldown_ticks, admitted_seam->cooldown_ticks,
                       sum)) {
        return MandatoryAxisStatus::InvalidRoute;
      }
      candidate.cooldown_ticks = sum;
      candidate.maximum_risk_basis_points =
          std::max(candidate.maximum_risk_basis_points,
                   admitted_seam->risk_basis_points);
      const bool added_plane =
          admitted_seam->plane.axis_a == policy.added_axis_index ||
          admitted_seam->plane.axis_b == policy.added_axis_index;
      if (added_plane &&
          from.axes[policy.added_axis_index] !=
              to.axes[policy.added_axis_index]) {
        ++candidate.added_axis_steps;
      }
    } else {
      return MandatoryAxisStatus::InvalidRoute;
    }
    current = step.to_node_id;
  }
  if (current != policy.objective_node_id) {
    return MandatoryAxisStatus::InvalidRoute;
  }
  if (candidate.added_axis_steps == 0U) {
    return MandatoryAxisStatus::RouteDoesNotUseAddedAxis;
  }
  if (!(candidate == route.expected_metrics)) {
    return MandatoryAxisStatus::RouteMetricsMismatch;
  }
  metrics = candidate;
  return MandatoryAxisStatus::Valid;
}

[[nodiscard]] bool routes_are_strategically_distinct(
    const std::array<RouteMetrics, kMandatoryRouteCount>& routes) noexcept {
  const auto& first = routes[0];
  const auto& second = routes[1];
  const bool first_fast_costly =
      first.transit_ticks < second.transit_ticks &&
      (first.energy_cost > second.energy_cost ||
       first.maximum_risk_basis_points > second.maximum_risk_basis_points);
  const bool second_fast_costly =
      second.transit_ticks < first.transit_ticks &&
      (second.energy_cost > first.energy_cost ||
       second.maximum_risk_basis_points > first.maximum_risk_basis_points);
  return first_fast_costly || second_fast_costly;
}

[[nodiscard]] bool feasibility_is_distinct(
    const FeasibilityContract& contract,
    const std::array<RouteMetrics, kMandatoryRouteCount>& routes) noexcept {
  if (contract.deadline_transit_ticks == 0U ||
      contract.constrained_energy_budget == 0U ||
      contract.constrained_risk_budget_basis_points == 0U) {
    return false;
  }
  std::size_t deadline_count = 0;
  std::size_t constrained_count = 0;
  std::size_t deadline_route = 0;
  std::size_t constrained_route = 0;
  for (std::size_t index = 0; index < routes.size(); ++index) {
    if (routes[index].transit_ticks <= contract.deadline_transit_ticks) {
      ++deadline_count;
      deadline_route = index;
    }
    if (routes[index].energy_cost <= contract.constrained_energy_budget &&
        routes[index].maximum_risk_basis_points <=
            contract.constrained_risk_budget_basis_points) {
      ++constrained_count;
      constrained_route = index;
    }
  }
  return deadline_count == 1U && constrained_count == 1U &&
         deadline_route != constrained_route;
}

[[nodiscard]] bool objective_forms_d4_quotient_collision(
    const MandatoryAxisPolicy& policy, const ProofGraph& graph) noexcept {
  const auto source = graph.nodes.find(policy.start_node_id);
  const auto destination = graph.nodes.find(policy.objective_node_id);
  if (source == IdIndex<32U>::kNotFound ||
      destination == IdIndex<32U>::kNotFound || source == destination) {
    return false;
  }
  const auto& start = policy.nodes[source].coordinate;
  const auto& objective = policy.nodes[destination].coordinate;
  if (start.axes[policy.added_axis_index] !=
          policy.added_axis_spawn_coordinate ||
      objective.axes[policy.added_axis_index] ==
          policy.added_axis_spawn_coordinate) {
    return false;
  }
  for (std::size_t axis = 0; axis < policy.predecessor_schema.dimension; ++axis) {
    if (start.axes[axis] != objective.axes[axis]) return false;
  }
  return true;
}

[[nodiscard]] bool projection_valid(const MandatoryAxisPolicy& policy) noexcept {
  const auto& projection = policy.projection;
  if (projection.version != 1U || projection.schema_id == 0U ||
      projection.required_route_previews != kMandatoryRouteCount ||
      (projection.disclosure_flags & kRequiredProjectionFlags) !=
          kRequiredProjectionFlags) {
    return false;
  }
  std::uint16_t visible_mask = 0;
  for (std::size_t index = 0; index < projection.view_axes.size(); ++index) {
    const auto axis = projection.view_axes[index];
    if (axis >= policy.successor_schema.dimension ||
        (projection.view_signs[index] != 1 &&
         projection.view_signs[index] != -1) ||
        (visible_mask & (UINT16_C(1) << axis)) != 0U) {
      return false;
    }
    visible_mask = static_cast<std::uint16_t>(visible_mask |
                                              (UINT16_C(1) << axis));
  }
  const auto active_mask = static_cast<std::uint16_t>(
      (UINT16_C(1) << policy.successor_schema.dimension) - 1U);
  const auto expected_hidden =
      static_cast<std::uint16_t>(active_mask & ~visible_mask);
  return projection.hidden_axis_mask == expected_hidden &&
         (expected_hidden & (UINT16_C(1) << policy.added_axis_index)) != 0U;
}

[[nodiscard]] bool storage_valid(const MandatoryAxisPolicy& policy) noexcept {
  const auto& storage = policy.storage;
  return storage.active_coordinate_axis_bytes ==
             static_cast<std::uint32_t>(policy.successor_schema.dimension) *
                 sizeof(std::int64_t) &&
         storage.reserved_coordinate_axis_bytes ==
             static_cast<std::uint32_t>(kAxisCapacity) * sizeof(std::int64_t) &&
         storage.plane_count == plane_count_for(policy.successor_schema.dimension) &&
         storage.resident_node_count == policy.node_count &&
         storage.resident_edge_count == policy.edge_count &&
         storage.resident_seam_count == policy.seam_count &&
         storage.maximum_canonical_policy_bytes != 0U &&
         storage.maximum_canonical_policy_bytes <= kMaximumCanonicalPolicyBytes;
}

void fnv_byte(std::uint64_t& hash, std::byte value) noexcept {
  hash ^= std::to_integer<std::uint8_t>(value);
  hash *= kFnvPrime;
}

void fnv_u64(std::uint64_t& hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    fnv_byte(hash, static_cast<std::byte>(value >> shift));
  }
}

[[nodiscard]] std::uint64_t digest_bytes(
    const CanonicalPolicyBytes& bytes) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (std::size_t index = 0; index < bytes.size; ++index) {
    fnv_byte(hash, bytes.bytes[index]);
  }
  return hash == 0U ? 1U : hash;
}

[[nodiscard]] std::uint64_t evidence_head(
    const MandatoryAxisPolicy& policy, const CanonicalPolicyBytes& bytes,
    const std::array<RouteMetrics, kMandatoryRouteCount>& metrics) noexcept {
  std::uint64_t hash = kFnvOffset;
  fnv_u64(hash, kEvidenceDomain);
  fnv_u64(hash, policy.policy_digest);
  fnv_u64(hash, policy.heads.universe_head);
  fnv_u64(hash, policy.heads.topology_head);
  fnv_u64(hash, policy.heads.law_head);
  fnv_u64(hash, policy.heads.content_head);
  fnv_u64(hash, static_cast<std::uint64_t>(bytes.size));
  for (const auto& route : metrics) {
    fnv_u64(hash, route.energy_cost);
    fnv_u64(hash, route.transit_ticks);
    fnv_u64(hash, route.cooldown_ticks);
    fnv_u64(hash, route.maximum_risk_basis_points);
    fnv_u64(hash, route.ordinary_steps);
    fnv_u64(hash, route.added_axis_steps);
  }
  return hash == 0U ? 1U : hash;
}

}  // namespace

bool encode_mandatory_axis_policy(const MandatoryAxisPolicy& policy,
                                  CanonicalPolicyBytes& output) noexcept {
  if (policy.node_count > policy.nodes.size() ||
      policy.edge_count > policy.edges.size() ||
      policy.seam_count > policy.seams.size()) {
    return false;
  }
  for (const auto& route : policy.routes) {
    if (route.step_count > route.steps.size()) return false;
  }

  CanonicalPolicyBytes candidate{};
  ByteWriter writer(candidate);
  writer.u32(policy.version);
  axis_schema(writer, policy.predecessor_schema);
  axis_schema(writer, policy.successor_schema);
  writer.u64(policy.heads.universe_head);
  writer.u64(policy.heads.topology_head);
  writer.u64(policy.heads.law_head);
  writer.u64(policy.heads.content_head);
  writer.u8(policy.added_axis_index);
  writer.u64(policy.added_axis_id);
  writer.i64(policy.added_axis_bounds.minimum);
  writer.i64(policy.added_axis_bounds.maximum);
  writer.i64(policy.added_axis_spawn_coordinate);
  writer.u64(policy.start_node_id);
  writer.u64(policy.objective_node_id);
  writer.u64(policy.completion_event_identity);
  writer.u32(policy.completion_event_version);

  writer.u8(policy.node_count);
  for (std::size_t index = 0; index < policy.node_count; ++index) {
    writer.u64(policy.nodes[index].id);
    coordinate(writer, policy.nodes[index].coordinate);
  }
  writer.u8(policy.edge_count);
  for (std::size_t index = 0; index < policy.edge_count; ++index) {
    writer.u64(policy.edges[index].id);
    writer.u64(policy.edges[index].endpoint_a);
    writer.u64(policy.edges[index].endpoint_b);
  }
  writer.u8(policy.seam_count);
  for (std::size_t index = 0; index < policy.seam_count; ++index) {
    seam(writer, policy.seams[index]);
  }
  writer.u8(static_cast<std::uint8_t>(policy.routes.size()));
  for (const auto& route : policy.routes) {
    writer.u64(route.route_id);
    writer.u8(route.step_count);
    for (std::size_t index = 0; index < route.step_count; ++index) {
      writer.u8(static_cast<std::uint8_t>(route.steps[index].kind));
      writer.u64(route.steps[index].transition_id);
      writer.u64(route.steps[index].from_node_id);
      writer.u64(route.steps[index].to_node_id);
    }
    route_metrics(writer, route.expected_metrics);
  }
  writer.u64(policy.feasibility.deadline_transit_ticks);
  writer.u64(policy.feasibility.constrained_energy_budget);
  writer.u32(policy.feasibility.constrained_risk_budget_basis_points);
  writer.u32(policy.projection.version);
  writer.u64(policy.projection.schema_id);
  for (const auto axis : policy.projection.view_axes) writer.u8(axis);
  for (const auto sign : policy.projection.view_signs) {
    writer.u8(static_cast<std::uint8_t>(sign));
  }
  writer.u16(policy.projection.hidden_axis_mask);
  writer.u8(policy.projection.required_route_previews);
  writer.u64(policy.projection.disclosure_flags);
  writer.u32(policy.storage.active_coordinate_axis_bytes);
  writer.u32(policy.storage.reserved_coordinate_axis_bytes);
  writer.u16(policy.storage.plane_count);
  writer.u16(policy.storage.resident_node_count);
  writer.u16(policy.storage.resident_edge_count);
  writer.u16(policy.storage.resident_seam_count);
  writer.u32(policy.storage.maximum_canonical_policy_bytes);
  writer.u64(0U);  // masked cached policy_digest

  if (!writer.valid() ||
      candidate.size > policy.storage.maximum_canonical_policy_bytes) {
    return false;
  }
  output = candidate;
  return true;
}

std::uint64_t compute_mandatory_axis_policy_digest(
    const MandatoryAxisPolicy& policy) noexcept {
  CanonicalPolicyBytes bytes{};
  return encode_mandatory_axis_policy(policy, bytes) ? digest_bytes(bytes) : 0U;
}

bool mandatory_axis_policy_equal(const MandatoryAxisPolicy& left,
                                 const MandatoryAxisPolicy& right) noexcept {
  CanonicalPolicyBytes left_bytes{};
  CanonicalPolicyBytes right_bytes{};
  return encode_mandatory_axis_policy(left, left_bytes) &&
         encode_mandatory_axis_policy(right, right_bytes) &&
         left_bytes == right_bytes;
}

MandatoryAxisStatus admit_mandatory_axis_policy(
    const MandatoryAxisPolicy& policy,
    MandatoryAxisAdmission& output) noexcept {
  if (policy.version != kMandatoryAxisPolicyVersion) {
    return MandatoryAxisStatus::UnsupportedVersion;
  }
  if (validate_axis_schema(policy.predecessor_schema) != SchemaStatus::Valid) {
    return MandatoryAxisStatus::InvalidPredecessorSchema;
  }
  if (validate_axis_schema(policy.successor_schema) != SchemaStatus::Valid) {
    return MandatoryAxisStatus::InvalidSuccessorSchema;
  }
  if (policy.predecessor_schema.dimension != 4U ||
      policy.successor_schema.dimension != 5U) {
    return MandatoryAxisStatus::UnsupportedTransition;
  }
  if (!predecessor_prefix_preserved(policy)) {
    return MandatoryAxisStatus::PrefixNotPreserved;
  }
  if (!authority_heads_valid(policy.heads)) {
    return MandatoryAxisStatus::InvalidAuthorityHeads;
  }
  if (policy.added_axis_index != 4U || policy.added_axis_id == 0U ||
      policy.successor_schema.axis_ids[policy.added_axis_index] !=
          policy.added_axis_id ||
      policy.successor_schema.bounds[policy.added_axis_index] !=
          policy.added_axis_bounds) {
    return MandatoryAxisStatus::InvalidAddedAxis;
  }
  if (policy.added_axis_spawn_coordinate < policy.added_axis_bounds.minimum ||
      policy.added_axis_spawn_coordinate > policy.added_axis_bounds.maximum) {
    return MandatoryAxisStatus::InvalidSpawnCoordinate;
  }
  if (policy.start_node_id == 0U || policy.objective_node_id == 0U ||
      policy.start_node_id == policy.objective_node_id ||
      policy.completion_event_identity == 0U ||
      policy.completion_event_version == 0U) {
    return MandatoryAxisStatus::MissingIdentity;
  }
  if (policy.node_count == 0U || policy.node_count > policy.nodes.size() ||
      policy.edge_count > policy.edges.size() ||
      policy.seam_count == 0U || policy.seam_count > policy.seams.size()) {
    return MandatoryAxisStatus::CapacityExceeded;
  }
  if (!inactive_records_are_zero(policy)) {
    return MandatoryAxisStatus::DirtyInactiveRecord;
  }
  if (!records_are_strictly_ordered(policy)) {
    return MandatoryAxisStatus::UnstableRecordOrder;
  }
  if (!projection_valid(policy)) {
    return MandatoryAxisStatus::InvalidProjectionContract;
  }
  if (!storage_valid(policy)) {
    return MandatoryAxisStatus::InvalidStorageContract;
  }

  SparseTopology topology(policy.successor_schema);
  for (std::size_t index = 0; index < policy.node_count; ++index) {
    if (topology.add_node(policy.nodes[index]) != TopologyStatus::Valid) {
      return MandatoryAxisStatus::TopologyRejected;
    }
  }
  for (std::size_t index = 0; index < policy.edge_count; ++index) {
    if (topology.add_ordinary_edge(policy.edges[index]) !=
        TopologyStatus::Valid) {
      return MandatoryAxisStatus::TopologyRejected;
    }
  }

  SeamRegistry registry(topology);
  std::array<bool, kMaximumPolicySeams> admitted{};
  for (std::size_t index = 0; index < policy.seam_count; ++index) {
    if (admitted[index]) continue;
    const auto& value = policy.seams[index];
    if (value.topology_head != policy.heads.topology_head ||
        value.destination_head != policy.heads.universe_head ||
        value.law_head != policy.heads.law_head ||
        value.preview_schema_id != policy.projection.schema_id) {
      return MandatoryAxisStatus::SeamRejected;
    }
    if (value.inverse_id == 0U) {
      if (registry.admit_one_way(value) != SeamRegistryStatus::Valid) {
        return MandatoryAxisStatus::SeamRejected;
      }
      admitted[index] = true;
      continue;
    }
    std::size_t inverse_index = policy.seam_count;
    for (std::size_t candidate = 0; candidate < policy.seam_count; ++candidate) {
      if (policy.seams[candidate].id == value.inverse_id) {
        inverse_index = candidate;
        break;
      }
    }
    if (inverse_index == policy.seam_count || admitted[inverse_index]) {
      return MandatoryAxisStatus::SeamRejected;
    }
    const auto& inverse = policy.seams[inverse_index];
    if (inverse.topology_head != policy.heads.topology_head ||
        inverse.destination_head != policy.heads.universe_head ||
        inverse.law_head != policy.heads.law_head ||
        inverse.preview_schema_id != policy.projection.schema_id ||
        registry.admit_reciprocal_pair(value, inverse) !=
            SeamRegistryStatus::Valid) {
      return MandatoryAxisStatus::SeamRejected;
    }
    admitted[index] = true;
    admitted[inverse_index] = true;
  }

  ProofGraph graph{};
  if (!build_proof_graph(policy, graph)) {
    return MandatoryAxisStatus::TopologyRejected;
  }
  std::array<RouteMetrics, kMandatoryRouteCount> metrics{};
  for (std::size_t index = 0; index < policy.routes.size(); ++index) {
    const auto status = evaluate_route(policy, graph, registry,
                                       policy.routes[index], metrics[index]);
    if (status != MandatoryAxisStatus::Valid) return status;
  }
  if (policy.routes[0].route_id == policy.routes[1].route_id ||
      !routes_are_strategically_distinct(metrics)) {
    return MandatoryAxisStatus::RoutesNotStrategicallyDistinct;
  }
  if (!feasibility_is_distinct(policy.feasibility, metrics)) {
    return MandatoryAxisStatus::FeasibilityContractMismatch;
  }
  if (!reachable(policy, graph, false)) {
    return MandatoryAxisStatus::ObjectiveNotReachable;
  }
  if (reachable(policy, graph, true)) {
    return MandatoryAxisStatus::FixedSliceStillReachable;
  }
  if (!objective_forms_d4_quotient_collision(policy, graph)) {
    return MandatoryAxisStatus::QuotientDoesNotCollide;
  }

  CanonicalPolicyBytes canonical{};
  if (!encode_mandatory_axis_policy(policy, canonical)) {
    return MandatoryAxisStatus::CanonicalEncodingOverflow;
  }
  const auto digest = digest_bytes(canonical);
  if (policy.policy_digest == 0U || policy.policy_digest != digest) {
    return MandatoryAxisStatus::PolicyDigestMismatch;
  }

  MandatoryAxisAdmission candidate{};
  candidate.version = kMandatoryAxisAdmissionVersion;
  candidate.status = MandatoryAxisStatus::Valid;
  candidate.policy_digest = digest;
  candidate.evidence_head = evidence_head(policy, canonical, metrics);
  candidate.heads = policy.heads;
  candidate.predecessor_schema_digest = policy.predecessor_schema.schema_digest;
  candidate.successor_schema_digest = policy.successor_schema.schema_digest;
  candidate.added_axis_index = policy.added_axis_index;
  candidate.added_axis_id = policy.added_axis_id;
  candidate.route_metrics = metrics;
  candidate.objective_reachable = true;
  candidate.fixed_slice_unreachable = true;
  candidate.quotient_collision = true;
  candidate.canonical_policy = canonical;
  output = candidate;
  return MandatoryAxisStatus::Valid;
}

bool mandatory_axis_admission_matches(
    const MandatoryAxisAdmission& admission,
    const MandatoryAxisPolicy& policy) noexcept {
  MandatoryAxisAdmission candidate{};
  return admit_mandatory_axis_policy(policy, candidate) ==
             MandatoryAxisStatus::Valid &&
         candidate == admission;
}

}  // namespace latticewake::universe::progression
