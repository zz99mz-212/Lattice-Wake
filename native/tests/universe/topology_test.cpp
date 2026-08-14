#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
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

AxisSchema schema_for(std::uint8_t dimension, std::int64_t minimum = -8,
                      std::int64_t maximum = 8,
                      std::uint64_t universe_id = 101) {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < dimension && axis < kAxisCapacity; ++axis) {
    ids[axis] = 1001 + axis;
    bounds[axis] = {minimum, maximum};
  }
  SchemaStatus status{};
  const auto schema = make_axis_schema(dimension, universe_id, 202, 3, 1, 1,
                                       ids, bounds, status);
  expect(status == SchemaStatus::Valid, "test schema is valid");
  return schema;
}

Coordinate coordinate_for(const AxisSchema& schema,
                          std::array<std::int64_t, kAxisCapacity> axes = {}) {
  CoordinateStatus status{};
  const auto coordinate = make_coordinate(schema, axes, status);
  expect(status == CoordinateStatus::Valid, "test coordinate is valid");
  return coordinate;
}

PlaneIdentity plane_for(const AxisSchema& schema, std::uint8_t first,
                        std::uint8_t second) {
  PlaneStatus status{};
  const auto catalog = make_plane_catalog(schema, status);
  expect(status == PlaneStatus::Valid, "test plane catalog is valid");
  for (std::size_t index = 0; index < catalog.count; ++index) {
    if (catalog.planes[index].axis_a == first &&
        catalog.planes[index].axis_b == second) {
      return catalog.planes[index];
    }
  }
  expect(false, "requested plane exists");
  return {};
}

SeamDefinition d4_seam(const AxisSchema& schema) {
  std::array<std::int64_t, kAxisCapacity> source_axes{};
  source_axes[1] = 1;
  auto transform = identity_transform(schema.dimension);
  transform.source_for_destination[1] = 3;
  transform.source_for_destination[3] = 1;
  transform.sign[1] = -1;
  transform.sign[3] = 1;
  transform.translation[1] = 1;

  return SeamDefinition{
      .id = 700,
      .inverse_id = 701,
      .source_surface = coordinate_for(schema, source_axes),
      .source_node_id = 2,
      .destination_node_id = 3,
      .plane = plane_for(schema, 1, 3),
      .transform = transform,
      .energy_cost = 7,
      .transit_ticks = 3,
      .cooldown_ticks = 11,
      .risk_basis_points = 1250,
      .arrival_noise_milliunits = 400,
      .occupancy_policy = OccupancyPolicy::Reject,
      .allowed_actor_mask = 1,
      .ai_affordance = AiAffordance::PreviewAndUse,
      .preview_schema_id = 1,
      .topology_head = 9001,
      .destination_head = 9002,
      .law_head = 8001,
      .preview_lifetime_ticks = 5,
  };
}

SeamDefinition inverse_of(const AxisSchema& schema,
                          const SeamDefinition& forward) {
  SeamDefinition inverse = forward;
  inverse.id = forward.inverse_id;
  inverse.inverse_id = forward.id;
  inverse.source_surface = coordinate_for(schema, [&] {
    std::array<std::int64_t, kAxisCapacity> axes{};
    axes[1] = 1;
    axes[3] = 1;
    return axes;
  }());
  inverse.source_node_id = forward.destination_node_id;
  inverse.destination_node_id = forward.source_node_id;
  expect(inverse_transform(schema, forward.plane, forward.transform,
                           inverse.transform) == SeamStatus::Valid,
         "test inverse transform exists");
  return inverse;
}

void test_coordinates_d4_through_d12() {
  static_assert(kAxisCapacity == 12);
  static_assert(sizeof(Coordinate{}.axes) == 12 * sizeof(std::int64_t));
  static_assert(sizeof(Coordinate) <= 160);
  static_assert(sizeof(PlaneCatalog) <= 8192);
  // The D4 vertical-slice resident topology stays within a named 32 KiB
  // canonical working-set budget, far below the broad simulation envelope.
  static_assert(sizeof(SparseTopology) <= 32768);
  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    const auto schema = schema_for(dimension);
    std::array<std::int64_t, kAxisCapacity> values{};
    for (std::size_t axis = 0; axis < dimension; ++axis) {
      values[axis] = static_cast<std::int64_t>(axis) - 4;
    }
    CoordinateStatus status{};
    const auto coordinate = make_coordinate(schema, values, status);
    expect(status == CoordinateStatus::Valid && coordinate.axes == values,
           "D4-D12 integer coordinate round trips");
    expect(coordinate.dimension == dimension &&
               coordinate.schema_digest == schema.schema_digest &&
               coordinate.universe_id == schema.universe_id &&
               coordinate.world_id == schema.world_id &&
               coordinate.topology_epoch == schema.topology_epoch,
           "coordinate pins all schema and world identities");

    values[dimension - 1] = 9;
    (void)make_coordinate(schema, values, status);
    expect(status == CoordinateStatus::OutOfBounds,
           "coordinate outside a finite closed axis bound rejects");
    values[dimension - 1] = 0;
    if (dimension < kAxisCapacity) {
      values[dimension] = 1;
      (void)make_coordinate(schema, values, status);
      expect(status == CoordinateStatus::DirtyUnusedAxis,
             "unused coordinate axes must be zero");
    }
  }

  for (const auto invalid_dimension : {std::uint8_t{3}, std::uint8_t{13}}) {
    std::array<std::uint64_t, kAxisCapacity> ids{};
    std::array<AxisBounds, kAxisCapacity> bounds{};
    SchemaStatus status{};
    (void)make_axis_schema(invalid_dimension, 1, 1, 1, 1, 1, ids, bounds, status);
    expect(status == SchemaStatus::DimensionOutOfRange,
           "D outside 4 through 12 rejects");
  }

  auto reordered = schema_for(4);
  std::swap(reordered.axis_ids[0], reordered.axis_ids[1]);
  expect(validate_axis_schema(reordered) == SchemaStatus::DigestMismatch,
         "reordered axes invalidate the pinned schema digest");
  auto dirty = schema_for(4);
  dirty.axis_ids[4] = 99;
  expect(validate_axis_schema(dirty) == SchemaStatus::DirtyUnusedAxis,
         "schema cannot hide an inactive axis");

  const auto schema = schema_for(4);
  std::array<std::int64_t, kAxisCapacity> lower_axes{};
  auto upper_axes = lower_axes;
  upper_axes[0] = 1;
  const auto lower = coordinate_for(schema, lower_axes);
  const auto upper = coordinate_for(schema, upper_axes);
  EdgePositionStatus edge_status{};
  const auto interior = make_edge_position(
      schema, 55, upper, lower,
      EdgeProgress{55, kEdgeProgressScale / 2U}, edge_status);
  expect(edge_status == EdgePositionStatus::Valid &&
             interior.axes == lower.axes && interior.edge_progress.edge_id == 55 &&
             interior.edge_progress.units == kEdgeProgressScale / 2U,
         "interior edge progress is exact and canonicalized from lower endpoint");
  const auto at_lower = make_edge_position(schema, 55, upper, lower,
      EdgeProgress{55, 0}, edge_status);
  expect(edge_status == EdgePositionStatus::Valid && at_lower == lower,
         "zero edge progress canonicalizes to node state");
  const auto at_upper = make_edge_position(schema, 55, lower, upper,
      EdgeProgress{55, kEdgeProgressScale}, edge_status);
  expect(edge_status == EdgePositionStatus::Valid && at_upper == upper,
         "full edge progress canonicalizes to the opposite node state");
  (void)make_edge_position(schema, 55, lower, upper,
      EdgeProgress{56, kEdgeProgressScale / 2U}, edge_status);
  expect(edge_status == EdgePositionStatus::EdgeIdentityMismatch,
         "edge progress bound to another edge rejects");

  auto colliding_schema = schema;
  std::swap(colliding_schema.axis_ids[0], colliding_schema.axis_ids[1]);
  colliding_schema.schema_digest = schema.schema_digest;
  expect(!axis_schema_compatible(schema, colliding_schema) &&
             validate_coordinate(schema, lower, colliding_schema) !=
                 CoordinateStatus::Valid,
         "equal digest cannot bypass full ordered schema/context identity");
}

void test_complete_plane_catalogs() {
  const std::array<std::size_t, 9> counts = {6, 10, 15, 21, 28, 36, 45, 55, 66};
  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    const auto schema = schema_for(dimension);
    PlaneStatus status{};
    auto catalog = make_plane_catalog(schema, status);
    expect(status == PlaneStatus::Valid &&
               catalog.count == counts[dimension - 4],
           "plane catalog has the complete D(D-1)/2 inventory");
    std::size_t expected = 0;
    for (std::uint8_t first = 0; first < dimension; ++first) {
      for (std::uint8_t second = first + 1; second < dimension; ++second) {
        const auto& plane = catalog.planes[expected];
        expect(plane.axis_a == first && plane.axis_b == second &&
                   plane.catalog_index == expected,
               "plane catalog order and identity are stable");
        ++expected;
      }
    }

    auto malformed = catalog.planes[0];
    malformed.axis_b = malformed.axis_a;
    expect(validate_plane(schema, malformed) == PlaneStatus::SameAxis,
           "same-axis plane rejects");
    malformed = catalog.planes[0];
    std::swap(malformed.axis_a, malformed.axis_b);
    std::swap(malformed.axis_a_id, malformed.axis_b_id);
    expect(validate_plane(schema, malformed) == PlaneStatus::ReorderedAxes,
           "reordered plane rejects");
    malformed = catalog.planes[0];
    ++malformed.universe_id;
    expect(validate_plane(schema, malformed) == PlaneStatus::ForeignUniverse,
           "foreign-universe plane rejects");
    malformed = catalog.planes[0];
    ++malformed.schema_digest;
    expect(validate_plane(schema, malformed) == PlaneStatus::SchemaMismatch,
           "stale-schema plane rejects");
    --catalog.count;
    expect(validate_plane_catalog(schema, catalog) == PlaneStatus::CountMismatch,
           "missing catalog plane rejects");
  }
}

void test_sparse_ordinary_topology() {
  const auto schema = schema_for(4);
  SparseTopology topology(schema);
  std::array<std::int64_t, kAxisCapacity> origin_axes{};
  auto positive_x1 = origin_axes;
  positive_x1[0] = 1;
  auto negative_x2 = origin_axes;
  negative_x2[1] = -1;
  auto diagonal = positive_x1;
  diagonal[1] = 1;
  auto disconnected_a = origin_axes;
  disconnected_a[2] = 3;
  auto disconnected_b = disconnected_a;
  disconnected_b[2] = 4;

  expect(topology.add_node({1, coordinate_for(schema, origin_axes)}) == TopologyStatus::Valid &&
             topology.add_node({2, coordinate_for(schema, positive_x1)}) == TopologyStatus::Valid &&
             topology.add_node({3, coordinate_for(schema, negative_x2)}) == TopologyStatus::Valid &&
             topology.add_node({4, coordinate_for(schema, diagonal)}) == TopologyStatus::Valid &&
             topology.add_node({5, coordinate_for(schema, disconnected_a)}) == TopologyStatus::Valid &&
             topology.add_node({6, coordinate_for(schema, disconnected_b)}) == TopologyStatus::Valid,
         "only explicitly admitted sparse nodes become resident");
  expect(topology.add_ordinary_edge({10, 1, 2}) == TopologyStatus::Valid &&
             topology.add_ordinary_edge({11, 1, 3}) == TopologyStatus::Valid,
         "one-axis unit edges admit");
  expect(topology.add_ordinary_edge({12, 1, 4}) == TopologyStatus::MultiAxisEdge,
         "multi-axis ordinary edge rejects");
  expect(topology.add_ordinary_edge({13, 1, 99}) == TopologyStatus::MissingEndpoint,
         "coordinate bounds do not imply a resident node");
  expect(topology.add_ordinary_edge({14, 5, 6}) == TopologyStatus::Valid,
         "disconnected component edge admits independently");

  TopologyStatus status{};
  const auto forward = topology.neighbors(1, status);
  expect(status == TopologyStatus::Valid && forward.count == 2 &&
             forward.entries[0] == Neighbor{2, 10, 0, 1} &&
             forward.entries[1] == Neighbor{3, 11, 1, -1},
         "neighbor discovery is deterministic by axis/sign");
  const auto reverse = topology.neighbors(2, status);
  expect(status == TopologyStatus::Valid && reverse.count == 1 &&
             reverse.entries[0].node_id == 1 && reverse.entries[0].sign == -1,
         "ordinary adjacency is reciprocal");
  expect(topology.reachable(2, 3) && !topology.reachable(1, 4),
         "reachability consumes only admitted sparse edges");
  const auto local_probe = topology.reachable_with_metrics(1, 6);
  expect(!local_probe.reachable && local_probe.visited_nodes == 3 &&
             local_probe.examined_adjacencies == 4,
         "reachability examines only visited-node adjacency, not disconnected/global edges");
  expect(topology.node_count() == 6 && topology.edge_count() == 3,
         "rejected additions leave sparse topology unchanged");

  SparseTopology bounded(schema);
  for (std::size_t index = 0; index < kMaximumResidentNodes; ++index) {
    std::array<std::int64_t, kAxisCapacity> axes{};
    axes[0] = static_cast<std::int64_t>(index % 9U) - 4;
    axes[1] = static_cast<std::int64_t>((index / 9U) % 8U) - 4;
    expect(bounded.add_node({100 + index, coordinate_for(schema, axes)}) ==
               TopologyStatus::Valid,
           "vertical-slice resident node budget admits exactly its capacity");
  }
  std::array<std::int64_t, kAxisCapacity> overflow_axes{};
  overflow_axes[2] = 1;
  expect(bounded.add_node({999, coordinate_for(schema, overflow_axes)}) ==
                 TopologyStatus::NodeCapacityExceeded &&
             bounded.node_count() == kMaximumResidentNodes,
         "resident budget exhaustion fails closed without becoming universe cap");
}

void test_seam_transform_and_failures() {
  const auto schema = schema_for(4);
  const auto seam = d4_seam(schema);
  expect(validate_seam(schema, seam) == SeamStatus::Valid,
         "exact D4 fold seam validates");

  Coordinate destination;
  expect(apply_transform(schema, seam.transform, seam.source_surface, destination) ==
                 SeamStatus::Valid &&
             destination.axes[1] == 1 && destination.axes[3] == 1,
         "seam maps (0,1,0,0) exactly to (0,1,0,1)");
  SignedPermutationTransform inverse;
  Coordinate round_trip;
  expect(inverse_transform(schema, seam.plane, seam.transform, inverse) ==
                 SeamStatus::Valid &&
             apply_transform(schema, inverse, destination, round_trip) == SeamStatus::Valid &&
             round_trip == seam.source_surface,
         "seam inverse round trips exactly");

  auto bad = seam;
  bad.transform.sign[1] = 0;
  expect(validate_seam(schema, bad) == SeamStatus::InvalidSign,
         "invalid transform sign rejects");
  bad = seam;
  bad.transform.source_for_destination[1] = 0;
  expect(validate_seam(schema, bad) == SeamStatus::NonPermutation,
         "non-injective transform rejects");
  bad = seam;
  bad.plane.schema_digest++;
  expect(validate_seam(schema, bad) == SeamStatus::InvalidPlane,
         "stale seam plane rejects");
  bad = seam;
  bad.inverse_id = 0;
  expect(validate_seam(schema, bad) == SeamStatus::InvalidInverseDeclaration,
         "standard seam without inverse or one-way law rejects");

  auto overflow_schema = schema_for(4, std::numeric_limits<std::int64_t>::min(),
                                    std::numeric_limits<std::int64_t>::max());
  auto overflow = identity_transform(4);
  overflow.source_for_destination[1] = 3;
  overflow.source_for_destination[3] = 1;
  overflow.sign[1] = -1;
  overflow.sign[3] = 1;
  std::array<std::int64_t, kAxisCapacity> minimum{};
  minimum[3] = std::numeric_limits<std::int64_t>::min();
  Coordinate ignored;
  expect(apply_transform(overflow_schema, overflow,
                         coordinate_for(overflow_schema, minimum), ignored) ==
             SeamStatus::ArithmeticOverflow,
         "negation overflow fails closed");
}

void test_preview_and_atomic_commit() {
  const auto schema = schema_for(4);
  const auto seam = d4_seam(schema);
  ActorTransitState actor{
      .actor_id = 42,
      .actor_class = 0,
      .position = seam.source_surface,
      .node_id = seam.source_node_id,
      .energy = 20,
      .state_head = 5,
  };
  const TransitRequest request{
      .observation_tick = 100,
      .topology_head = seam.topology_head,
      .destination_head = seam.destination_head,
      .law_head = seam.law_head,
      .actor_state_head = actor.state_head,
  };
  const auto before = actor;
  const auto preview = preview_transit(schema, seam, actor, request);
  expect(preview.status == TransitStatus::Ready && actor == before,
         "preview is pure and cannot reserve, spend, or start cooldown");
  expect(preview.remaining_energy == 13 && preview.departure_tick == 100 &&
             preview.arrival_tick == 103 && preview.expires_at_tick == 105,
         "preview exposes deterministic cost and timing");

  expect(cancel_before_commit(preview, actor) ==
                 PreviewCancellationStatus::Cancelled && actor == before,
         "explicit pre-commit cancellation publishes no partial transit");
  expect(commit_transit(schema, seam, preview, 100, actor) == TransitStatus::Ready &&
             actor.phase == ActorTransitState::Phase::InTransit &&
             actor.position == seam.source_surface && actor.node_id == 0 &&
             actor.pending_destination == preview.destination && actor.energy == 13 &&
             actor.cooldown_until_tick == 111 && actor.state_head == 6,
         "commit publishes explicit departure/in-transit state atomically");
  std::array actors = {actor};
  const auto early = settle_due_transits(schema, 102, actors);
  expect(early.status == SettlementStatus::NoDueTransit &&
             actors[0].phase == ActorTransitState::Phase::InTransit,
         "actor cannot occupy either endpoint before arrival");
  const auto arrived = settle_due_transits(schema, 103, actors);
  expect(arrived.status == SettlementStatus::Settled && arrived.arrived == 1 &&
             actors[0].phase == ActorTransitState::Phase::AtNode &&
             actors[0].node_id == seam.destination_node_id &&
             actors[0].position == preview.destination,
         "arrival is a distinct ordered lifecycle event");

  auto stale_actor = before;
  stale_actor.state_head = 6;
  const auto stale_before = stale_actor;
  expect(commit_transit(schema, seam, preview, 100, stale_actor) ==
                 TransitStatus::ActorHeadMismatch &&
             stale_actor == stale_before,
         "stale actor head rejects without mutation");
  stale_actor = before;
  expect(commit_transit(schema, seam, preview, 106, stale_actor) ==
                 TransitStatus::PreviewExpired &&
             stale_actor == before,
         "expired preview rejects without mutation");

  auto changed_seam = seam;
  ++changed_seam.destination_head;
  stale_actor = before;
  expect(commit_transit(schema, changed_seam, preview, 100, stale_actor) ==
                 TransitStatus::PlanMismatch &&
             stale_actor == before,
         "plan for a different destination head rejects without mutation");
  auto mismatched_plan = preview;
  ++mismatched_plan.remaining_energy;
  stale_actor = before;
  expect(commit_transit(schema, seam, mismatched_plan, 100, stale_actor) ==
                 TransitStatus::PlanMismatch &&
             stale_actor == before,
         "tampered plan rejects without mutation");

  for (const auto mismatch : {TransitStatus::SourceHeadMismatch,
                              TransitStatus::DestinationHeadMismatch,
                              TransitStatus::LawHeadMismatch,
                              TransitStatus::ActorHeadMismatch}) {
    auto bad_request = request;
    if (mismatch == TransitStatus::SourceHeadMismatch) {
      ++bad_request.topology_head;
    } else if (mismatch == TransitStatus::DestinationHeadMismatch) {
      ++bad_request.destination_head;
    } else if (mismatch == TransitStatus::LawHeadMismatch) {
      ++bad_request.law_head;
    } else {
      ++bad_request.actor_state_head;
    }
    expect(preview_transit(schema, seam, before, bad_request).status == mismatch,
           "mismatched preview head fails closed");
  }
}

void test_registry_and_occupancy_lifecycle() {
  const auto schema = schema_for(4);
  const auto forward = d4_seam(schema);
  const auto inverse = inverse_of(schema, forward);
  SparseTopology topology(schema);
  expect(topology.add_node({forward.source_node_id, forward.source_surface}) ==
                 TopologyStatus::Valid &&
             topology.add_node({forward.destination_node_id, inverse.source_surface}) ==
                 TopologyStatus::Valid,
         "seam registry fixture endpoints are resident");
  SeamRegistry registry(topology);
  auto wrong_inverse = inverse;
  wrong_inverse.id = 999999;
  expect(registry.admit_reciprocal_pair(forward, wrong_inverse) ==
                 SeamRegistryStatus::InverseIdentityMismatch &&
             registry.size() == 0,
         "nonexistent/mismatched inverse identity rejects atomically");
  expect(registry.admit_reciprocal_pair(forward, inverse) ==
                 SeamRegistryStatus::Valid &&
             registry.size() == 2 &&
             registry.validate_reference(forward.id) == SeamRegistryStatus::Valid,
         "topology registry admits reciprocal endpoint-resolved seam records");
  auto foreign_endpoint = forward;
  foreign_endpoint.id = 800;
  foreign_endpoint.inverse_id = 801;
  auto foreign_inverse = inverse;
  foreign_inverse.id = 801;
  foreign_inverse.inverse_id = 800;
  foreign_endpoint.destination_node_id = 99;
  foreign_inverse.source_node_id = 99;
  expect(registry.admit_reciprocal_pair(foreign_endpoint, foreign_inverse) ==
             SeamRegistryStatus::MissingEndpoint,
         "seam endpoints must belong to the topology working set");

  auto reject_seam = forward;
  reject_seam.occupancy_policy = OccupancyPolicy::Reject;
  const TransitRequest request{100, forward.topology_head, forward.destination_head,
                               forward.law_head, 5};
  ActorTransitState high{
      .actor_id = 9,
      .actor_class = 0,
      .position = forward.source_surface,
      .node_id = forward.source_node_id,
      .energy = 20,
      .state_head = 5,
  };
  auto low = high;
  low.actor_id = 3;
  const auto high_plan = preview_transit(schema, reject_seam, high, request);
  const auto low_plan = preview_transit(schema, reject_seam, low, request);
  expect(commit_transit(schema, reject_seam, high_plan, 100, high) ==
                 TransitStatus::Ready &&
             commit_transit(schema, reject_seam, low_plan, 100, low) ==
                 TransitStatus::Ready,
         "two arrivals commit departure independently");
  std::array contenders = {high, low};
  const auto rejected = settle_due_transits(schema, 103, contenders);
  expect(rejected.status == SettlementStatus::Settled && rejected.arrived == 1 &&
             rejected.rejected_to_origin == 1 &&
             contenders[1].node_id == forward.destination_node_id &&
             contenders[0].node_id == forward.source_node_id,
         "Reject policy uses stable actor-ID order independent of input order");

  auto queue_high = high_plan.source_state;
  auto queue_low = low_plan.source_state;
  auto queue_seam = forward;
  queue_seam.occupancy_policy = OccupancyPolicy::Queue;
  const auto queue_high_plan = preview_transit(schema, queue_seam, queue_high, request);
  const auto queue_low_plan = preview_transit(schema, queue_seam, queue_low, request);
  (void)commit_transit(schema, queue_seam, queue_high_plan, 100, queue_high);
  (void)commit_transit(schema, queue_seam, queue_low_plan, 100, queue_low);
  std::array queued_actors = {queue_high, queue_low};
  const auto queued = settle_due_transits(schema, 103, queued_actors);
  expect(queued.arrived == 1 && queued.queued == 1 &&
             queued_actors[1].phase == ActorTransitState::Phase::AtNode &&
             queued_actors[0].phase == ActorTransitState::Phase::Queued,
         "Queue policy admits the lowest stable ID and retains the other transit");

  ActorTransitState occupant{
      .actor_id = 9,
      .actor_class = 0,
      .position = inverse.source_surface,
      .node_id = forward.destination_node_id,
      .energy = 20,
      .state_head = 1,
  };
  auto displacer = low_plan.source_state;
  auto displace_seam = forward;
  displace_seam.occupancy_policy = OccupancyPolicy::Displace;
  const auto displace_plan = preview_transit(schema, displace_seam, displacer, request);
  (void)commit_transit(schema, displace_seam, displace_plan, 100, displacer);
  std::array displacement = {occupant, displacer};
  const auto displaced = settle_due_transits(schema, 103, displacement);
  expect(displaced.arrived == 1 && displaced.displaced == 1 &&
             displacement[0].phase == ActorTransitState::Phase::Displaced &&
             displacement[1].node_id == forward.destination_node_id,
         "Displace policy deterministically favors the lower stable actor ID");

  auto collide_high = high_plan.source_state;
  auto collide_low = low_plan.source_state;
  auto collide_seam = forward;
  collide_seam.occupancy_policy = OccupancyPolicy::Collide;
  const auto collide_high_plan = preview_transit(schema, collide_seam, collide_high, request);
  const auto collide_low_plan = preview_transit(schema, collide_seam, collide_low, request);
  (void)commit_transit(schema, collide_seam, collide_high_plan, 100, collide_high);
  (void)commit_transit(schema, collide_seam, collide_low_plan, 100, collide_low);
  std::array collision = {collide_high, collide_low};
  const auto collided = settle_due_transits(schema, 103, collision);
  expect(collided.arrived == 2 &&
             collision[0].node_id == forward.destination_node_id &&
             collision[1].node_id == forward.destination_node_id,
         "Collide policy explicitly admits shared endpoint occupancy");
}

void test_x4_route_and_ablation() {
  const auto schema = schema_for(4);
  const auto seam = d4_seam(schema);
  std::array<std::int64_t, kAxisCapacity> fountain_axes{};
  const auto fountain = coordinate_for(schema, fountain_axes);
  Coordinate objective;
  expect(apply_transform(schema, seam.transform, seam.source_surface, objective) ==
             SeamStatus::Valid,
         "objective coordinate resolves");

  SparseTopology topology(schema);
  expect(topology.add_node({1, fountain}) == TopologyStatus::Valid &&
             topology.add_node({2, seam.source_surface}) == TopologyStatus::Valid &&
             topology.add_node({3, objective}) == TopologyStatus::Valid &&
             topology.add_ordinary_edge({10, 1, 2}) == TopologyStatus::Valid,
         "fountain, seam surface, and x4 objective are resident");
  expect(topology.reachable(1, 2) && !topology.reachable(1, 3),
         "ordinary D4 topology reaches seam but cannot fake its transition");

  ActorTransitState actor{
      .actor_id = 42,
      .actor_class = 0,
      .position = seam.source_surface,
      .node_id = seam.source_node_id,
      .energy = 20,
      .state_head = 5,
  };
  const TransitRequest request{100, seam.topology_head, seam.destination_head,
                               seam.law_head, actor.state_head};
  const auto plan = preview_transit(schema, seam, actor, request);
  expect(plan.status == TransitStatus::Ready && plan.destination == objective &&
             objective.axes[3] == 1,
         "admitted seam makes the x4=1 objective branch reachable");

  bool objective_survives_x4_ablation = true;
  if (objective.axes[3] != fountain.axes[3]) {
    objective_survives_x4_ablation = false;
  }
  expect(!objective_survives_x4_ablation,
         "ablating x4 removes the mandatory objective rather than decorating it");
}

}  // namespace

int main() {
  test_coordinates_d4_through_d12();
  test_complete_plane_catalogs();
  test_sparse_ordinary_topology();
  test_seam_transform_and_failures();
  test_preview_and_atomic_commit();
  test_registry_and_occupancy_lifecycle();
  test_x4_route_and_ablation();
  if (failures != 0) {
    std::cerr << failures << " universe topology test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "universe topology tests passed\n";
  return EXIT_SUCCESS;
}
