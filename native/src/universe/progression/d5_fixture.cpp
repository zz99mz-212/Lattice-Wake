#include "universe/progression/d5_fixture.hpp"

#include <array>
#include <cstddef>

#include "universe/plane_catalog.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace latticewake::universe::progression {
namespace {

constexpr std::uint64_t kD4UniverseId = 7004U;
constexpr std::uint64_t kD5UniverseId = 7005U;
constexpr std::uint64_t kD4WorldId = 8004U;
constexpr std::uint64_t kD5WorldId = 8005U;
constexpr std::uint64_t kSpatialUnitId = 1U;
constexpr std::uint64_t kReferenceFrameId = 2U;
constexpr std::uint64_t kProjectionSchemaId = 5001U;

constexpr std::uint64_t kLiveD4UniverseId = 101U;
constexpr std::uint64_t kLiveD4WorldId = 202U;
constexpr std::uint64_t kLiveD4TopologyEpoch = 3U;
constexpr std::uint64_t kLiveD4ReferenceFrameId = 1U;
constexpr std::uint64_t kProductD5UniverseId = 102U;
constexpr std::uint64_t kProductD5WorldId = 203U;
constexpr std::uint64_t kProductD5TopologyEpoch = 4U;
constexpr std::uint64_t kProductProjectionSchemaId =
    UINT64_C(0x443550524f4a0001);
constexpr std::uint64_t kProductContentHead = UINT64_C(7555807121937391451);
constexpr std::uint64_t kProductWorldSeed = UINT64_C(0x443550524f445631);

struct FixtureConfiguration final {
  std::uint64_t predecessor_universe_id = 0;
  std::uint64_t predecessor_world_id = 0;
  std::uint64_t predecessor_topology_epoch = 0;
  std::uint64_t successor_universe_id = 0;
  std::uint64_t successor_world_id = 0;
  std::uint64_t successor_topology_epoch = 0;
  std::uint64_t reference_frame_id = 0;
  AxisBounds bounds{};
  AuthorityHeads heads{};
  std::uint64_t projection_schema_id = 0;
};

[[nodiscard]] AxisSchema
fixture_schema(std::uint8_t dimension, std::uint64_t universe_id,
               std::uint64_t world_id, std::uint64_t epoch,
               std::uint64_t reference_frame_id, AxisBounds axis_bounds,
               bool &valid) noexcept {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    ids[axis] = 1001U + axis;
    bounds[axis] = axis_bounds;
  }
  SchemaStatus status{};
  const auto result =
      make_axis_schema(dimension, universe_id, world_id, epoch, kSpatialUnitId,
                       reference_frame_id, ids, bounds, status);
  valid = valid && status == SchemaStatus::Valid;
  return result;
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

[[nodiscard]] PlaneIdentity fixture_plane(const AxisSchema &schema,
                                          std::uint8_t axis_a,
                                          std::uint8_t axis_b,
                                          bool &valid) noexcept {
  PlaneStatus status{};
  const auto catalog = make_plane_catalog(schema, status);
  valid = valid && status == PlaneStatus::Valid;
  for (std::size_t index = 0; index < catalog.count; ++index) {
    if (catalog.planes[index].axis_a == axis_a &&
        catalog.planes[index].axis_b == axis_b) {
      return catalog.planes[index];
    }
  }
  valid = false;
  return {};
}

[[nodiscard]] SeamDefinition
fixture_seam(std::uint64_t id, std::uint64_t inverse_id,
             const Coordinate &source, std::uint64_t source_node,
             std::uint64_t destination_node, const PlaneIdentity &plane,
             const SignedPermutationTransform &transform, std::uint64_t energy,
             std::uint64_t transit_ticks, std::uint64_t cooldown_ticks,
             std::uint32_t risk_basis_points, const AuthorityHeads &heads,
             std::uint64_t projection_schema_id) noexcept {
  return {
      .id = id,
      .inverse_id = inverse_id,
      .source_surface = source,
      .source_node_id = source_node,
      .destination_node_id = destination_node,
      .plane = plane,
      .transform = transform,
      .energy_cost = energy,
      .transit_ticks = transit_ticks,
      .cooldown_ticks = cooldown_ticks,
      .risk_basis_points = risk_basis_points,
      .arrival_noise_milliunits = 0U,
      .occupancy_policy = OccupancyPolicy::Reject,
      .allowed_actor_mask = 1U,
      .ai_affordance = AiAffordance::PreviewAndUse,
      .preview_schema_id = projection_schema_id,
      .topology_head = heads.topology_head,
      .destination_head = heads.universe_head,
      .law_head = heads.law_head,
      .preview_lifetime_ticks = 8U,
  };
}

[[nodiscard]] MandatoryAxisPolicy
make_fixture(const FixtureConfiguration &configuration) noexcept {
  bool valid = true;
  MandatoryAxisPolicy policy{};
  policy.predecessor_schema = fixture_schema(
      4U, configuration.predecessor_universe_id,
      configuration.predecessor_world_id,
      configuration.predecessor_topology_epoch,
      configuration.reference_frame_id, configuration.bounds, valid);
  policy.successor_schema = fixture_schema(
      5U, configuration.successor_universe_id, configuration.successor_world_id,
      configuration.successor_topology_epoch, configuration.reference_frame_id,
      configuration.bounds, valid);
  policy.heads = configuration.heads;
  policy.added_axis_index = 4U;
  policy.added_axis_id = policy.successor_schema.axis_ids[4];
  policy.added_axis_bounds = policy.successor_schema.bounds[4];
  policy.added_axis_spawn_coordinate = 0;
  policy.start_node_id = D5FixtureIdentity::kStartNode;
  policy.objective_node_id = D5FixtureIdentity::kObjectiveNode;
  policy.completion_event_identity = UINT64_C(0x5000000000000100);
  policy.completion_event_version = 1U;

  std::array<std::int64_t, kAxisCapacity> start_axes{};
  auto fast_source_axes = start_axes;
  fast_source_axes[0] = 1;
  auto safe_source_axes = start_axes;
  safe_source_axes[3] = 1;
  auto objective_axes = start_axes;
  objective_axes[4] = 1;

  const auto start =
      fixture_coordinate(policy.successor_schema, start_axes, valid);
  const auto fast_source =
      fixture_coordinate(policy.successor_schema, fast_source_axes, valid);
  const auto safe_source =
      fixture_coordinate(policy.successor_schema, safe_source_axes, valid);
  const auto objective =
      fixture_coordinate(policy.successor_schema, objective_axes, valid);
  policy.node_count = 4U;
  policy.nodes[0] = {D5FixtureIdentity::kStartNode, start};
  policy.nodes[1] = {D5FixtureIdentity::kFastRouteSourceNode, fast_source};
  policy.nodes[2] = {D5FixtureIdentity::kSafeRouteSourceNode, safe_source};
  policy.nodes[3] = {D5FixtureIdentity::kObjectiveNode, objective};
  policy.edge_count = 2U;
  policy.edges[0] = {D5FixtureIdentity::kFastOrdinaryEdge,
                     D5FixtureIdentity::kStartNode,
                     D5FixtureIdentity::kFastRouteSourceNode};
  policy.edges[1] = {D5FixtureIdentity::kSafeOrdinaryEdge,
                     D5FixtureIdentity::kStartNode,
                     D5FixtureIdentity::kSafeRouteSourceNode};

  const auto fast_plane = fixture_plane(policy.successor_schema, 0U, 4U, valid);
  const auto safe_plane = fixture_plane(policy.successor_schema, 3U, 4U, valid);
  auto fast_transform = identity_transform(5U);
  fast_transform.source_for_destination[0] = 4U;
  fast_transform.sign[0] = -1;
  fast_transform.source_for_destination[4] = 0U;
  fast_transform.sign[4] = 1;
  auto safe_transform = identity_transform(5U);
  safe_transform.source_for_destination[3] = 4U;
  safe_transform.sign[3] = -1;
  safe_transform.source_for_destination[4] = 3U;
  safe_transform.sign[4] = 1;
  SignedPermutationTransform fast_inverse{};
  SignedPermutationTransform safe_inverse{};
  valid = valid &&
          inverse_transform(policy.successor_schema, fast_plane, fast_transform,
                            fast_inverse) == SeamStatus::Valid &&
          inverse_transform(policy.successor_schema, safe_plane, safe_transform,
                            safe_inverse) == SeamStatus::Valid;

  policy.seam_count = 4U;
  policy.seams[0] = fixture_seam(
      D5FixtureIdentity::kFastSeam, D5FixtureIdentity::kFastInverseSeam,
      fast_source, D5FixtureIdentity::kFastRouteSourceNode,
      D5FixtureIdentity::kObjectiveNode, fast_plane, fast_transform, 8U, 1U, 3U,
      7000U, policy.heads, configuration.projection_schema_id);
  policy.seams[1] = fixture_seam(
      D5FixtureIdentity::kFastInverseSeam, D5FixtureIdentity::kFastSeam,
      objective, D5FixtureIdentity::kObjectiveNode,
      D5FixtureIdentity::kFastRouteSourceNode, fast_plane, fast_inverse, 8U, 1U,
      3U, 7000U, policy.heads, configuration.projection_schema_id);
  policy.seams[2] = fixture_seam(
      D5FixtureIdentity::kSafeSeam, D5FixtureIdentity::kSafeInverseSeam,
      safe_source, D5FixtureIdentity::kSafeRouteSourceNode,
      D5FixtureIdentity::kObjectiveNode, safe_plane, safe_transform, 3U, 4U, 1U,
      1500U, policy.heads, configuration.projection_schema_id);
  policy.seams[3] = fixture_seam(
      D5FixtureIdentity::kSafeInverseSeam, D5FixtureIdentity::kSafeSeam,
      objective, D5FixtureIdentity::kObjectiveNode,
      D5FixtureIdentity::kSafeRouteSourceNode, safe_plane, safe_inverse, 3U, 4U,
      1U, 1500U, policy.heads, configuration.projection_schema_id);

  policy.routes[0].route_id = D5FixtureIdentity::kFastRoute;
  policy.routes[0].step_count = 2U;
  policy.routes[0].steps[0] = {
      RouteStepKind::OrdinaryEdge, D5FixtureIdentity::kFastOrdinaryEdge,
      D5FixtureIdentity::kStartNode, D5FixtureIdentity::kFastRouteSourceNode};
  policy.routes[0].steps[1] = {RouteStepKind::Seam,
                               D5FixtureIdentity::kFastSeam,
                               D5FixtureIdentity::kFastRouteSourceNode,
                               D5FixtureIdentity::kObjectiveNode};
  policy.routes[0].expected_metrics = {
      .energy_cost = 8U,
      .transit_ticks = 1U,
      .cooldown_ticks = 3U,
      .maximum_risk_basis_points = 7000U,
      .ordinary_steps = 1U,
      .added_axis_steps = 1U,
  };
  policy.routes[1].route_id = D5FixtureIdentity::kSafeRoute;
  policy.routes[1].step_count = 2U;
  policy.routes[1].steps[0] = {
      RouteStepKind::OrdinaryEdge, D5FixtureIdentity::kSafeOrdinaryEdge,
      D5FixtureIdentity::kStartNode, D5FixtureIdentity::kSafeRouteSourceNode};
  policy.routes[1].steps[1] = {RouteStepKind::Seam,
                               D5FixtureIdentity::kSafeSeam,
                               D5FixtureIdentity::kSafeRouteSourceNode,
                               D5FixtureIdentity::kObjectiveNode};
  policy.routes[1].expected_metrics = {
      .energy_cost = 3U,
      .transit_ticks = 4U,
      .cooldown_ticks = 1U,
      .maximum_risk_basis_points = 1500U,
      .ordinary_steps = 1U,
      .added_axis_steps = 1U,
  };
  policy.feasibility = {
      .deadline_transit_ticks = 1U,
      .constrained_energy_budget = 3U,
      .constrained_risk_budget_basis_points = 1500U,
  };
  policy.projection = {
      .version = 1U,
      .schema_id = configuration.projection_schema_id,
      .view_axes = {0U, 1U, 2U},
      .view_signs = {1, 1, 1},
      .hidden_axis_mask =
          static_cast<std::uint16_t>((UINT16_C(1) << 3U) | (UINT16_C(1) << 4U)),
      .required_route_previews = 2U,
      .disclosure_flags = ProjectionCoordinateLabels |
                          ProjectionHiddenAxisContours |
                          ProjectionRouteRibbons | ProjectionPlaneIdentity |
                          ProjectionCostAndThreat,
  };
  policy.storage = {
      .active_coordinate_axis_bytes = 5U * sizeof(std::int64_t),
      .reserved_coordinate_axis_bytes =
          static_cast<std::uint32_t>(kAxisCapacity) * sizeof(std::int64_t),
      .plane_count = 10U,
      .resident_node_count = policy.node_count,
      .resident_edge_count = policy.edge_count,
      .resident_seam_count = policy.seam_count,
      .maximum_canonical_policy_bytes = kMaximumCanonicalPolicyBytes,
  };
  if (!valid)
    return {};
  policy.policy_digest = compute_mandatory_axis_policy_digest(policy);
  return policy.policy_digest == 0U ? MandatoryAxisPolicy{} : policy;
}

} // namespace

MandatoryAxisPolicy make_d5_mandatory_axis_fixture() noexcept {
  return make_fixture({
      .predecessor_universe_id = kD4UniverseId,
      .predecessor_world_id = kD4WorldId,
      .predecessor_topology_epoch = 4U,
      .successor_universe_id = kD5UniverseId,
      .successor_world_id = kD5WorldId,
      .successor_topology_epoch = 5U,
      .reference_frame_id = kReferenceFrameId,
      .bounds = {-4, 4},
      .heads =
          {
              .universe_head = UINT64_C(0x5000000000000001),
              .topology_head = UINT64_C(0x5000000000000002),
              .law_head = UINT64_C(0x5000000000000003),
              .content_head = UINT64_C(0x5000000000000004),
          },
      .projection_schema_id = kProjectionSchemaId,
  });
}

MandatoryAxisPolicy make_d5_live_product_fixture() noexcept {
  return make_fixture({
      .predecessor_universe_id = kLiveD4UniverseId,
      .predecessor_world_id = kLiveD4WorldId,
      .predecessor_topology_epoch = kLiveD4TopologyEpoch,
      .successor_universe_id = kProductD5UniverseId,
      .successor_world_id = kProductD5WorldId,
      .successor_topology_epoch = kProductD5TopologyEpoch,
      .reference_frame_id = kLiveD4ReferenceFrameId,
      .bounds = {-8, 8},
      .heads =
          {
              .universe_head = UINT64_C(0x443550524f445501),
              .topology_head = UINT64_C(0x443550524f445502),
              .law_head = 8001U,
              .content_head = kProductContentHead,
          },
      .projection_schema_id = kProductProjectionSchemaId,
  });
}

D5ProductContract d5_live_product_contract() noexcept {
  const auto policy = make_d5_live_product_fixture();
  return {
      .axis_id = policy.added_axis_id,
      .content_head = kProductContentHead,
      .world_seed = kProductWorldSeed,
      .world_candidate_digest = UINT64_C(17197387271450429586),
      .world_admission_evidence_head = UINT64_C(2735612236120646497),
      .routes = {{{.route_id = policy.routes[0].route_id,
                   .tactic = D5RouteTactic::DeadlineBreach,
                   .metrics = policy.routes[0].expected_metrics},
                  {.route_id = policy.routes[1].route_id,
                   .tactic = D5RouteTactic::GuardedApproach,
                   .metrics = policy.routes[1].expected_metrics}}},
  };
}

D5ProductWorldgenLinkStatus bind_d5_product_worldgen_receipt(
    const MandatoryAxisPolicy &policy,
    const MandatoryAxisAdmission &policy_admission,
    const worldgen::WorldCandidate &candidate,
    const worldgen::WorldAdmission &world_admission,
    D5ProductWorldgenLink &output) noexcept {
  const auto product = make_d5_live_product_fixture();
  const auto contract = d5_live_product_contract();
  if (!mandatory_axis_policy_equal(policy, product) ||
      policy.policy_digest != product.policy_digest) {
    return D5ProductWorldgenLinkStatus::InvalidProductPolicy;
  }
  if (!mandatory_axis_admission_matches(policy_admission, policy)) {
    return D5ProductWorldgenLinkStatus::InvalidPolicyAdmission;
  }
  const auto expected_axis_mask = static_cast<std::uint16_t>(
      (UINT16_C(1) << policy.successor_schema.dimension) - 1U);
  if (candidate.version != worldgen::kWorldCandidateVersion ||
      candidate.schema != policy.successor_schema ||
      candidate.world_seed != contract.world_seed ||
      candidate.content_head != contract.content_head ||
      candidate.progression_policy_digest != policy.policy_digest ||
      candidate.mandatory_axis_mask != expected_axis_mask ||
      candidate.candidate_digest == 0U ||
      candidate.candidate_digest != contract.world_candidate_digest) {
    return D5ProductWorldgenLinkStatus::ForeignWorldCandidate;
  }
  if (world_admission.version != worldgen::kWorldAdmissionVersion ||
      world_admission.candidate_digest != candidate.candidate_digest ||
      world_admission.content_head != candidate.content_head ||
      world_admission.progression_policy_digest != policy.policy_digest ||
      world_admission.mandatory_axis_mask != expected_axis_mask ||
      world_admission.axis_ablation_proofs !=
          policy.successor_schema.dimension ||
      world_admission.evidence_head == 0U ||
      world_admission.evidence_head != contract.world_admission_evidence_head) {
    return D5ProductWorldgenLinkStatus::ForeignWorldAdmission;
  }
  // WORLDGEN-001 owns canonical re-encoding and evidence derivation.  This
  // receipt link only accepts its frozen admitted vector; it deliberately
  // does not duplicate that authority in the progression module.
  if (world_admission.canonical_candidate.size == 0U ||
      world_admission.node_count != candidate.node_count ||
      world_admission.edge_count != candidate.edge_count ||
      world_admission.reachable_nodes != candidate.node_count) {
    return D5ProductWorldgenLinkStatus::ForeignWorldAdmission;
  }
  output = {
      .topology_authority = D5CutoverTopologyAuthority::MandatoryAxisPolicy,
      .policy_digest = policy.policy_digest,
      .policy_topology_head = policy.heads.topology_head,
      .schema_digest = policy.successor_schema.schema_digest,
      .content_head = candidate.content_head,
      .world_seed = candidate.world_seed,
      .world_candidate_digest = candidate.candidate_digest,
      .world_admission_evidence_head = world_admission.evidence_head,
      .mandatory_axis_mask = candidate.mandatory_axis_mask,
  };
  return D5ProductWorldgenLinkStatus::Bound;
}

} // namespace latticewake::universe::progression
