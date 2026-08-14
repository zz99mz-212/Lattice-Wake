#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"

#include <algorithm>
#include <bit>
#include <initializer_list>

namespace latticewake::universe::progression::high_dimensions {
namespace {

constexpr std::uint64_t kAxisIdentityBase = UINT64_C(0x4844415849530000);
constexpr std::uint64_t kUniverseIdentityBase = UINT64_C(0x4844554e49560000);
constexpr std::uint64_t kWorldIdentityBase = UINT64_C(0x4844574f524c0000);
constexpr std::uint64_t kSpatialUnitId = UINT64_C(0x4c41545449434531);
constexpr std::uint64_t kReferenceFrameId = UINT64_C(0x4f5254484f313244);

struct Operation final {
  std::uint8_t axis_a = 0;
  std::uint8_t axis_b = 0;
  std::int8_t delta_a = 0;
  std::int8_t delta_b = 0;
  std::uint8_t cutset_id = 0;
};

struct OperationList final {
  std::uint8_t count = 0;
  std::array<Operation, kMaximumHighDimensionRouteSteps> operations{};
};

[[nodiscard]] AxisBounds bounds_for_axis(std::uint8_t axis) noexcept {
  const auto extent = static_cast<std::int64_t>(16 + axis);
  return {-extent, extent};
}

[[nodiscard]] AxisSchema fixture_schema(std::uint8_t dimension,
                                        bool &valid) noexcept {
  std::array<std::uint64_t, kAxisCapacity> axis_ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::uint8_t axis = 0; axis < dimension; ++axis) {
    axis_ids[axis] = kAxisIdentityBase + axis + 1U;
    bounds[axis] = bounds_for_axis(axis);
  }
  SchemaStatus status{};
  const auto schema =
      make_axis_schema(dimension, kUniverseIdentityBase + dimension,
                       kWorldIdentityBase + dimension, 1U, kSpatialUnitId,
                       kReferenceFrameId, axis_ids, bounds, status);
  valid = valid && status == SchemaStatus::Valid;
  return schema;
}

[[nodiscard]] Coordinate
fixture_coordinate(const AxisSchema &schema,
                   const std::array<std::int64_t, kAxisCapacity> &axes,
                   bool &valid) noexcept {
  CoordinateStatus status{};
  const auto result = make_coordinate(schema, axes, status);
  valid = valid && status == CoordinateStatus::Valid;
  return result;
}

[[nodiscard]] OperationList route_operations(std::uint8_t dimension,
                                             std::size_t route) noexcept {
  OperationList list{};
  const auto added = static_cast<std::uint8_t>(dimension - 1U);
  const auto set = [&list](std::initializer_list<Operation> operations) {
    list.count = static_cast<std::uint8_t>(operations.size());
    std::copy(operations.begin(), operations.end(), list.operations.begin());
  };
  switch (dimension) {
  case 6U:
    if (route == 0U) {
      set({{0U, added, 1, 1, 0U},
           {1U, added, 1, 1, 0U},
           {0U, added, -1, -1, 0U},
           {1U, added, -1, 0, 0U}});
    } else {
      set({{1U, added, 2, 1, 0U},
           {0U, added, 2, -1, 0U},
           {1U, added, -2, 1, 0U},
           {0U, added, -2, 0, 0U}});
    }
    break;
  case 7U:
    if (route == 0U) {
      set({{0U, added, 1, 1, 1U}, {0U, added, -1, 0, 2U}});
    } else {
      set({{1U, added, 1, 1, 2U}, {1U, added, -1, 0, 1U}});
    }
    break;
  case 8U:
    if (route == 0U) {
      set({{0U, added, 1, 1, 0U},
           {1U, 2U, 1, 1, 0U},
           {0U, 1U, -1, -1, 0U},
           {2U, added, -1, 0, 0U}});
    } else {
      set({{3U, added, 1, 1, 0U},
           {4U, 5U, 1, 1, 0U},
           {3U, 4U, -1, -1, 0U},
           {5U, added, -1, 0, 0U}});
    }
    break;
  case 9U:
    if (route == 0U) {
      set({{0U, added, 1, 1, 0U}, {0U, 1U, -1, 1, 0U}, {1U, added, -1, 0, 0U}});
    } else {
      set({{2U, added, 1, 1, 0U}, {2U, 3U, -1, 1, 0U}, {3U, added, -1, 0, 0U}});
    }
    break;
  case 10U:
    if (route == 0U) {
      set({{0U, added, 1, 1, 0U},
           {1U, 2U, 1, 1, 0U},
           {0U, 1U, -1, -1, 0U},
           {2U, added, -1, 0, 0U}});
    } else {
      set({{3U, added, 1, 1, 0U},
           {4U, 5U, 1, 1, 0U},
           {3U, 4U, -1, -1, 0U},
           {5U, added, -1, 0, 0U}});
    }
    break;
  case 11U:
    if (route == 0U) {
      set({{0U, added, 1, 1, 1U},
           {1U, 2U, 1, 1, 2U},
           {0U, 1U, -1, -1, 1U},
           {2U, added, -1, 0, 2U}});
    } else {
      set({{3U, added, 1, 1, 2U},
           {4U, 5U, 1, 1, 1U},
           {3U, 4U, -1, -1, 2U},
           {5U, added, -1, 0, 1U}});
    }
    break;
  case 12U:
    if (route == 0U) {
      set({{0U, 1U, 1, 1, 0U},
           {2U, 3U, 1, 1, 0U},
           {4U, 5U, 1, 1, 0U},
           {6U, added, 1, 1, 0U},
           {0U, 1U, -1, -1, 0U},
           {2U, 3U, -1, -1, 0U},
           {4U, 5U, -1, -1, 0U},
           {6U, added, -1, 0, 0U}});
    } else {
      set({{7U, 8U, 1, 1, 0U},
           {9U, 10U, 1, 1, 0U},
           {7U, added, 0, 1, 0U},
           {7U, 8U, -1, -1, 0U},
           {9U, 10U, -1, -1, 0U}});
    }
    break;
  default:
    break;
  }
  return list;
}

[[nodiscard]] std::uint64_t node_base(std::uint8_t dimension) noexcept {
  return UINT64_C(0x4800000000000000) |
         (static_cast<std::uint64_t>(dimension) << 48U);
}

[[nodiscard]] std::uint64_t transition_base(std::uint8_t dimension) noexcept {
  return UINT64_C(0x4900000000000000) |
         (static_cast<std::uint64_t>(dimension) << 48U);
}

void add_route(HighDimensionPolicy &policy, std::size_t route_index,
               const OperationList &operations, bool &valid) noexcept {
  const auto nodes_base = node_base(policy.successor_schema.dimension);
  const auto transitions_base =
      transition_base(policy.successor_schema.dimension);
  const auto objective_id = nodes_base + 900U;
  std::array<std::int64_t, kAxisCapacity> axes{};
  std::uint64_t current_node = policy.start_node_id;
  auto &route = policy.routes[route_index];
  route.route_id = transitions_base + 500U + route_index;
  route.step_count = operations.count;
  std::uint16_t cutset_mask = 0U;
  for (std::size_t step = 0; step < operations.count; ++step) {
    const auto &operation = operations.operations[step];
    axes[operation.axis_a] += operation.delta_a;
    axes[operation.axis_b] += operation.delta_b;
    const bool final_step = step + 1U == operations.count;
    const auto destination_node =
        final_step ? objective_id
                   : nodes_base + 100U * (route_index + 1U) + step + 1U;
    if (!final_step) {
      policy.nodes[policy.node_count++] = {
          destination_node,
          fixture_coordinate(policy.successor_schema, axes, valid),
      };
    }
    const auto transition_id =
        transitions_base + 100U * (route_index + 1U) + step + 1U;
    policy.transitions[policy.transition_count++] = {
        .id = transition_id,
        .kind = HighTransitionKind::PlaneSeam,
        .from_node_id = current_node,
        .to_node_id = destination_node,
        .plane_axis_a = operation.axis_a,
        .plane_axis_b = operation.axis_b,
        .cutset_id = operation.cutset_id,
        .occupancy_policy = OccupancyPolicy::Reject,
        .ai_affordance = AiAffordance::PreviewAndUse,
        .allowed_actor_mask = UINT64_C(0x0000000000000003),
        .preview_schema_id =
            UINT64_C(0x4f00000000000000) | policy.successor_schema.dimension,
        .preview_lifetime_ticks = 8U,
        .energy_cost = route_index == 0U ? 10U : 3U,
        .transit_ticks = route_index == 0U ? 1U : 3U,
        .cooldown_ticks = route_index == 0U ? 2U : 1U,
        .risk_basis_points = route_index == 0U ? 7000U : 1500U,
    };
    route.transition_ids[step] = transition_id;
    route.expected_metrics.energy_cost += route_index == 0U ? 10U : 3U;
    route.expected_metrics.transit_ticks += route_index == 0U ? 1U : 3U;
    route.expected_metrics.cooldown_ticks += route_index == 0U ? 2U : 1U;
    route.expected_metrics.maximum_risk_basis_points =
        route_index == 0U ? 7000U : 1500U;
    ++route.expected_metrics.fold_count;
    route.expected_metrics.touched_axis_mask = static_cast<std::uint16_t>(
        route.expected_metrics.touched_axis_mask |
        (UINT16_C(1) << operation.axis_a) | (UINT16_C(1) << operation.axis_b));
    if (operation.axis_a == policy.added_axis.axis_index) {
      if (operation.delta_a != 0)
        ++route.expected_metrics.added_axis_steps;
    } else if (operation.axis_b == policy.added_axis.axis_index &&
               operation.delta_b != 0) {
      ++route.expected_metrics.added_axis_steps;
    }
    if (operation.cutset_id > 0U) {
      cutset_mask = static_cast<std::uint16_t>(
          cutset_mask | (UINT16_C(1) << (operation.cutset_id - 1U)));
    }
    current_node = destination_node;
  }
  route.expected_metrics.distinct_cutset_count =
      static_cast<std::uint8_t>(std::popcount(cutset_mask));
  std::array<std::int64_t, kAxisCapacity> objective_axes{};
  objective_axes[policy.added_axis.axis_index] =
      policy.added_axis.objective_coordinate;
  valid = valid && axes == objective_axes;
}

} // namespace

HighDimensionPolicy
make_high_dimension_fixture(std::uint8_t dimension) noexcept {
  if (dimension < 6U || dimension > kMaximumDimension)
    return {};
  bool valid = true;
  HighDimensionPolicy policy{};
  policy.predecessor_schema =
      fixture_schema(static_cast<std::uint8_t>(dimension - 1U), valid);
  policy.successor_schema = fixture_schema(dimension, valid);
  const auto identity_suffix = static_cast<std::uint64_t>(dimension);
  policy.heads = {
      .universe_head = UINT64_C(0x4a00000000000000) | identity_suffix,
      .topology_head = UINT64_C(0x4b00000000000000) | identity_suffix,
      .law_head = UINT64_C(0x4c00000000000000) | identity_suffix,
      .content_head = UINT64_C(0x4d00000000000000) | identity_suffix,
  };
  policy.mechanic = static_cast<EscalationMechanic>(dimension);
  const auto added = static_cast<std::uint8_t>(dimension - 1U);
  policy.added_axis = {
      .dimension = dimension,
      .axis_index = added,
      .axis_id = policy.successor_schema.axis_ids[added],
      .meaning = static_cast<AxisGameplayMeaning>(dimension),
      .spatial_unit_id = kSpatialUnitId,
      .reference_frame_id = kReferenceFrameId,
      .bounds = policy.successor_schema.bounds[added],
      .spawn_coordinate = 0,
      .objective_coordinate = 1,
      .required_route_axis_mask =
          dimension == 12U
              ? static_cast<std::uint16_t>((UINT16_C(1) << dimension) - 1U)
              : static_cast<std::uint16_t>(UINT16_C(1) << added),
      .active_coordinate_bytes_per_node =
          static_cast<std::uint32_t>(dimension) * 8U,
      .reserved_coordinate_bytes_per_node =
          static_cast<std::uint32_t>(kAxisCapacity) * 8U,
  };
  const auto nodes_base = node_base(dimension);
  policy.start_node_id = nodes_base + 1U;
  policy.objective_node_id = nodes_base + 900U;
  policy.completion_event_identity =
      UINT64_C(0x4e00000000000000) | identity_suffix;
  policy.completion_event_version = 1U;
  std::array<std::int64_t, kAxisCapacity> start_axes{};
  policy.nodes[policy.node_count++] = {
      policy.start_node_id,
      fixture_coordinate(policy.successor_schema, start_axes, valid),
  };
  add_route(policy, 0U, route_operations(dimension, 0U), valid);
  add_route(policy, 1U, route_operations(dimension, 1U), valid);
  std::array<std::int64_t, kAxisCapacity> objective_axes{};
  objective_axes[added] = policy.added_axis.objective_coordinate;
  policy.nodes[policy.node_count++] = {
      policy.objective_node_id,
      fixture_coordinate(policy.successor_schema, objective_axes, valid),
  };
  policy.feasibility = {
      .deadline_transit_ticks = policy.routes[0].expected_metrics.transit_ticks,
      .constrained_energy_budget =
          policy.routes[1].expected_metrics.energy_cost,
      .constrained_risk_budget_basis_points =
          policy.routes[1].expected_metrics.maximum_risk_basis_points,
  };
  policy.projection = {
      .version = 1U,
      .schema_id = UINT64_C(0x4f00000000000000) | identity_suffix,
      .view_axes = {0U, 1U, 2U},
      .view_signs = {1, 1, 1},
      .hidden_axis_mask = static_cast<std::uint16_t>(
          ((UINT16_C(1) << dimension) - UINT16_C(1)) &
          static_cast<std::uint16_t>(~UINT16_C(0x0007))),
      .required_route_previews = kHighDimensionRouteCount,
      .maximum_simultaneous_choices = kHighDimensionRouteCount,
      .counterplay = static_cast<ProjectionCounterplay>(dimension - 5U),
      .counterplay_window_ticks = 12U + dimension,
      .disclosure_flags =
          HighProjectionCoordinateLabels | HighProjectionHiddenAxisContours |
          HighProjectionRouteRibbons | HighProjectionPlaneSequence |
          HighProjectionCostTimeThreat | HighProjectionCounterplayWindow |
          HighProjectionLowFidelityTable,
  };
  const auto route_steps =
      static_cast<std::uint32_t>(policy.routes[0].step_count) +
      static_cast<std::uint32_t>(policy.routes[1].step_count);
  policy.storage = {
      .resident_coordinate_bytes =
          static_cast<std::uint32_t>(policy.node_count) * dimension * 8U,
      .reserved_coordinate_bytes =
          static_cast<std::uint32_t>(policy.node_count) *
          static_cast<std::uint32_t>(kAxisCapacity) * 8U,
      .resident_topology_bytes =
          static_cast<std::uint32_t>(policy.node_count) * 8U +
          static_cast<std::uint32_t>(policy.transition_count) * 82U,
      .resident_route_bytes =
          static_cast<std::uint32_t>(kHighDimensionRouteCount) * 42U +
          route_steps * 8U,
      .maximum_resident_bytes = kMaximumHighDimensionResidentBytes,
      .maximum_canonical_policy_bytes = kMaximumHighDimensionCanonicalBytes,
      .plane_count =
          static_cast<std::uint16_t>(dimension * (dimension - 1U) / 2U),
      .resident_node_count = policy.node_count,
      .resident_transition_count = policy.transition_count,
  };
  if (!valid)
    return {};
  policy.policy_digest = compute_high_dimension_policy_digest(policy);
  return policy.policy_digest == 0U ? HighDimensionPolicy{} : policy;
}

std::array<HighDimensionPolicy, kHighDimensionPolicyCount>
make_all_high_dimension_fixtures() noexcept {
  std::array<HighDimensionPolicy, kHighDimensionPolicyCount> fixtures{};
  for (std::size_t index = 0; index < fixtures.size(); ++index) {
    fixtures[index] =
        make_high_dimension_fixture(static_cast<std::uint8_t>(index + 6U));
  }
  return fixtures;
}

} // namespace latticewake::universe::progression::high_dimensions
