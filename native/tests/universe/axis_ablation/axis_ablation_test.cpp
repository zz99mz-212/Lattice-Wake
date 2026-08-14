#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "universe/coordinate.hpp"
#include "universe/plane_catalog.hpp"
#include "universe/seams/seam.hpp"
#include "universe/topology/seam_registry.hpp"
#include "universe/topology/sparse_topology.hpp"

namespace {

using namespace latticewake::universe;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

AxisSchema schema_for(std::uint8_t dimension) {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    ids[axis] = 1000 + axis;
    bounds[axis] = {-4, 4};
  }
  SchemaStatus status{};
  auto schema = make_axis_schema(dimension, 77, 88, 1, 1, 1, ids, bounds,
                                 status);
  expect(status == SchemaStatus::Valid, "ablation schema admits");
  return schema;
}

Coordinate coordinate_for(const AxisSchema& schema,
                          const std::array<std::int64_t, kAxisCapacity>& axes) {
  CoordinateStatus status{};
  const auto result = make_coordinate(schema, axes, status);
  expect(status == CoordinateStatus::Valid, "ablation coordinate admits");
  return result;
}

PlaneIdentity plane_for(const AxisSchema& schema, std::uint8_t axis_a,
                        std::uint8_t axis_b) {
  PlaneStatus status{};
  const auto catalog = make_plane_catalog(schema, status);
  expect(status == PlaneStatus::Valid, "ablation plane catalog admits");
  for (std::size_t index = 0; index < catalog.count; ++index) {
    if (catalog.planes[index].axis_a == axis_a &&
        catalog.planes[index].axis_b == axis_b) {
      return catalog.planes[index];
    }
  }
  expect(false, "ablation plane exists");
  return {};
}

struct TierFixture {
  AxisSchema schema{};
  SparseTopology topology;
  SeamRegistry seams;
  SeamDefinition forward{};
  SeamDefinition inverse{};
  Coordinate objective{};

  explicit TierFixture(std::uint8_t dimension)
      : schema(schema_for(dimension)), topology(schema), seams(topology) {
    const auto new_axis = static_cast<std::uint8_t>(dimension - 1U);
    std::array<std::int64_t, kAxisCapacity> fountain_axes{};
    auto surface_axes = fountain_axes;
    surface_axes[1] = 1;
    auto objective_axes = surface_axes;
    objective_axes[new_axis] = 1;
    const auto fountain = coordinate_for(schema, fountain_axes);
    const auto surface = coordinate_for(schema, surface_axes);
    objective = coordinate_for(schema, objective_axes);
    (void)topology.add_node({1, fountain});
    (void)topology.add_node({2, surface});
    (void)topology.add_node({3, objective});
    (void)topology.add_ordinary_edge({10, 1, 2});

    auto transform = identity_transform(dimension);
    transform.source_for_destination[1] = new_axis;
    transform.source_for_destination[new_axis] = 1;
    transform.sign[1] = -1;
    transform.sign[new_axis] = 1;
    transform.translation[1] = 1;
    forward = SeamDefinition{
        .id = static_cast<std::uint64_t>(100 + dimension * 2U),
        .inverse_id = static_cast<std::uint64_t>(101 + dimension * 2U),
        .source_surface = surface,
        .source_node_id = 2,
        .destination_node_id = 3,
        .plane = plane_for(schema, 1, new_axis),
        .transform = transform,
        .energy_cost = dimension,
        .transit_ticks = 1,
        .cooldown_ticks = 1,
        .occupancy_policy = OccupancyPolicy::Reject,
        .allowed_actor_mask = 1,
        .ai_affordance = AiAffordance::PreviewAndUse,
        .preview_schema_id = 1,
        .topology_head = 1,
        .destination_head = 2,
        .law_head = 3,
        .preview_lifetime_ticks = 2,
    };
    inverse = forward;
    inverse.id = forward.inverse_id;
    inverse.inverse_id = forward.id;
    inverse.source_surface = objective;
    inverse.source_node_id = 3;
    inverse.destination_node_id = 2;
    (void)inverse_transform(schema, forward.plane, forward.transform,
                            inverse.transform);
    expect(seams.admit_reciprocal_pair(forward, inverse) ==
               SeamRegistryStatus::Valid,
           "tier seam pair admits");
  }
};

bool execute_route_to_objective(const TierFixture& fixture,
                                const SeamRegistry& seam_registry) {
  if (!fixture.topology.reachable(1, 2)) {
    return false;
  }
  const auto* seam = seam_registry.find(fixture.forward.id);
  if (seam == nullptr || seam_registry.validate_reference(seam->id) !=
                             SeamRegistryStatus::Valid) {
    return false;
  }
  ActorTransitState actor{
      .actor_id = 42,
      .actor_class = 0,
      .position = seam->source_surface,
      .node_id = seam->source_node_id,
      .energy = 100,
      .state_head = 1,
  };
  const TransitRequest request{
      .observation_tick = 10,
      .topology_head = seam->topology_head,
      .destination_head = seam->destination_head,
      .law_head = seam->law_head,
      .actor_state_head = actor.state_head,
  };
  const auto preview = preview_transit(fixture.schema, *seam, actor, request);
  if (preview.status != TransitStatus::Ready ||
      commit_transit(fixture.schema, *seam, preview, request.observation_tick,
                     actor) != TransitStatus::Ready ||
      actor.phase != ActorTransitState::Phase::InTransit ||
      actor.node_id != 0) {
    return false;
  }
  std::array actors = {actor};
  const auto settlement = settle_due_transits(
      fixture.schema, preview.arrival_tick, actors);
  return settlement.status == SettlementStatus::Settled &&
         settlement.arrived == 1 &&
         actors[0].phase == ActorTransitState::Phase::AtNode &&
         actors[0].node_id == seam->destination_node_id &&
         actors[0].position == fixture.objective;
}

void prove_each_added_axis_changes_reachability() {
  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    const TierFixture fixture(dimension);
    expect(execute_route_to_objective(fixture, fixture.seams),
           "full tier executes preview, commit, transit, and objective arrival");
    const SeamRegistry ablated_registry(fixture.topology);
    expect(!execute_route_to_objective(fixture, ablated_registry) &&
               !fixture.topology.reachable(1, 3),
           "ablating the new-axis seam prevents the mandatory objective lifecycle");
    const auto new_axis = static_cast<std::size_t>(dimension - 1U);
    expect(fixture.objective.axes[new_axis] == 1,
           "mandatory objective has a nonzero coordinate on the added axis");

    if (dimension == kMinimumDimension) {
      std::array<std::uint64_t, kAxisCapacity> ids{};
      std::array<AxisBounds, kAxisCapacity> bounds{};
      SchemaStatus status{};
      (void)make_axis_schema(3, 77, 88, 1, 1, 1, ids, bounds, status);
      expect(status == SchemaStatus::DimensionOutOfRange,
             "D4 x4 removal cannot preserve a valid dimensional universe");
    } else {
      const auto lower_schema = schema_for(static_cast<std::uint8_t>(dimension - 1U));
      auto lower_axes = fixture.objective.axes;
      CoordinateStatus status{};
      (void)make_coordinate(lower_schema, lower_axes, status);
      expect(status == CoordinateStatus::DirtyUnusedAxis,
             "lower-dimensional schema cannot encode the new-axis objective");
      lower_axes[new_axis] = 0;
      const auto projected = make_coordinate(lower_schema, lower_axes, status);
      expect(status == CoordinateStatus::Valid &&
                 projected.axes[new_axis] == 0,
             "lower-tier fallback is explicit and loses the objective branch");
    }
  }
}

}  // namespace

int main() {
  prove_each_added_axis_changes_reachability();
  if (failures != 0) {
    std::cerr << failures << " axis-ablation test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "D4-D12 axis-ablation tests passed\n";
  return EXIT_SUCCESS;
}
