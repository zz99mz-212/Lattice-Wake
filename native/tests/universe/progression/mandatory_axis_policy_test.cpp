#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string_view>
#include <utility>

#include "universe/progression/d5_fixture.hpp"

namespace allocation_control {
bool fail = false;
}

void *operator new(std::size_t size) {
  if (allocation_control::fail)
    throw std::bad_alloc();
  if (void *memory = std::malloc(size))
    return memory;
  throw std::bad_alloc();
}

void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept {
  std::free(memory);
}

namespace {

namespace progression = latticewake::universe::progression;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

void resign(progression::MandatoryAxisPolicy &policy) {
  policy.policy_digest = 0U;
  policy.policy_digest =
      progression::compute_mandatory_axis_policy_digest(policy);
}

progression::MandatoryAxisStatus
status_for(const progression::MandatoryAxisPolicy &policy) {
  progression::MandatoryAxisAdmission ignored{};
  return progression::admit_mandatory_axis_policy(policy, ignored);
}

void test_fixture_admission_and_exact_proof() {
  const auto policy = progression::make_d5_mandatory_axis_fixture();
  progression::MandatoryAxisAdmission admission{};
  expect(policy.policy_digest != 0U,
         "fixture constructs a nonzero canonical policy identity");
  expect(progression::admit_mandatory_axis_policy(policy, admission) ==
             progression::MandatoryAxisStatus::Valid,
         "real D5 topology, seams, routes, projection, and storage admit");
  expect(admission.status == progression::MandatoryAxisStatus::Valid &&
             admission.version == progression::kMandatoryAxisAdmissionVersion &&
             admission.policy_digest == policy.policy_digest &&
             admission.evidence_head != 0U,
         "admission binds its version, full policy digest, and evidence head");
  expect(policy.policy_digest == UINT64_C(10349323263221650622) &&
             admission.evidence_head == UINT64_C(16555333993364104975) &&
             admission.canonical_policy.size == 3386U,
         "D5 policy, evidence, and canonical-size vectors are frozen");
  expect(admission.objective_reachable && admission.fixed_slice_unreachable &&
             admission.quotient_collision,
         "full D5 route reaches while the fixed-x5 slice and D4 quotient fail");
  expect(admission.route_metrics[0].transit_ticks == 1U &&
             admission.route_metrics[0].energy_cost == 8U &&
             admission.route_metrics[0].maximum_risk_basis_points == 7000U &&
             admission.route_metrics[1].transit_ticks == 4U &&
             admission.route_metrics[1].energy_cost == 3U &&
             admission.route_metrics[1].maximum_risk_basis_points == 1500U,
         "fast/high-threat and slow/low-threat metrics are recomputed");

  const auto &start = policy.nodes[0].coordinate;
  const auto &objective = policy.nodes[3].coordinate;
  bool same_d4_prefix = true;
  for (std::size_t axis = 0; axis < 4U; ++axis) {
    same_d4_prefix = same_d4_prefix && start.axes[axis] == objective.axes[axis];
  }
  expect(same_d4_prefix && start.axes[4] == 0 && objective.axes[4] == 1,
         "start and objective collide under the D4 quotient but differ on x5");
  expect(policy.seams[0].plane.axis_a == 0U &&
             policy.seams[0].plane.axis_b == 4U &&
             policy.seams[2].plane.axis_a == 3U &&
             policy.seams[2].plane.axis_b == 4U,
         "two real witnesses use the (x1,x5) and (x4,x5) planes");
  expect(
      policy.storage.active_coordinate_axis_bytes == 40U &&
          policy.storage.reserved_coordinate_axis_bytes == 96U &&
          policy.storage.plane_count == 10U,
      "storage distinguishes active D5 bytes, reserved capacity, and planes");
  expect(admission.canonical_policy.size != 0U &&
             admission.canonical_policy.size <=
                 policy.storage.maximum_canonical_policy_bytes &&
             progression::mandatory_axis_admission_matches(admission, policy),
         "full canonical policy bytes independently reproduce the admission");
}

void test_live_d4_product_policy() {
  const auto policy = progression::make_d5_live_product_fixture();
  const auto contract = progression::d5_live_product_contract();
  progression::MandatoryAxisAdmission admission{};
  expect(progression::admit_mandatory_axis_policy(policy, admission) ==
                 progression::MandatoryAxisStatus::Valid &&
             progression::mandatory_axis_admission_matches(admission, policy),
         "live-D4 product D5 topology and mandatory x5 proof admit");

  const auto &source = policy.predecessor_schema;
  bool live_axes_exact =
      source.dimension == 4U && source.universe_id == 101U &&
      source.world_id == 202U && source.topology_epoch == 3U &&
      source.spatial_unit_id == 1U && source.reference_frame_id == 1U;
  for (std::size_t axis = 0; axis < 4U; ++axis) {
    live_axes_exact =
        live_axes_exact && source.axis_ids[axis] == 1001U + axis &&
        source.bounds[axis].minimum == -8 && source.bounds[axis].maximum == 8;
  }
  expect(live_axes_exact &&
             source.schema_digest == progression::make_d5_live_product_fixture()
                                         .predecessor_schema.schema_digest,
         "product predecessor pins the exact live D4 environment schema");

  bool prefix_exact = true;
  for (std::size_t axis = 0; axis < 4U; ++axis) {
    prefix_exact =
        prefix_exact &&
        policy.successor_schema.axis_ids[axis] == source.axis_ids[axis] &&
        policy.successor_schema.bounds[axis] == source.bounds[axis];
  }
  expect(prefix_exact && policy.successor_schema.dimension == 5U &&
             contract.axis_meaning ==
                 progression::D5AxisGameplayMeaning::CounterfoldPursuitPhase &&
             contract.axis_index == policy.added_axis_index &&
             contract.axis_id == policy.added_axis_id &&
             contract.ingress_coordinate ==
                 policy.added_axis_spawn_coordinate &&
             contract.first_objective_coordinate ==
                 policy.nodes[3].coordinate.axes[4] &&
             contract.maximum_legal_step == 1,
         "x5 has an operational pursuit-phase meaning and preserves x1-x4");
  expect(contract.topology_authority ==
                 progression::D5CutoverTopologyAuthority::MandatoryAxisPolicy &&
             policy.node_count == 4U && policy.edge_count == 2U &&
             policy.seam_count == 4U && admission.objective_reachable &&
             admission.fixed_slice_unreachable && admission.quotient_collision,
         "the sparse mandatory-axis policy is the sole D5 cutover topology");
  expect(
      contract.content_head == UINT64_C(7555807121937391451) &&
          contract.content_generation == 1U &&
          contract.content_canonical_bytes == 10109U &&
          policy.heads.content_head == contract.content_head &&
          contract.routes[0].route_id == policy.routes[0].route_id &&
          contract.routes[0].tactic ==
              progression::D5RouteTactic::DeadlineBreach &&
          contract.routes[0].metrics == admission.route_metrics[0] &&
          contract.routes[1].route_id == policy.routes[1].route_id &&
          contract.routes[1].tactic ==
              progression::D5RouteTactic::GuardedApproach &&
          contract.routes[1].metrics == admission.route_metrics[1],
      "product content head and fast-risk versus slow-safe routes are pinned");
  expect(policy.projection.required_route_previews == 2U &&
             (policy.projection.hidden_axis_mask & (UINT16_C(1) << 4U)) != 0U &&
             (policy.projection.disclosure_flags &
              progression::ProjectionCostAndThreat) != 0U,
         "lossy 3D projection must disclose hidden x5 and both route costs");

  auto predecessor_drift = policy;
  predecessor_drift.predecessor_schema.bounds[0].maximum = 7;
  predecessor_drift.predecessor_schema.schema_digest =
      latticewake::universe::compute_schema_digest(
          predecessor_drift.predecessor_schema);
  resign(predecessor_drift);
  expect(status_for(predecessor_drift) ==
             progression::MandatoryAxisStatus::PrefixNotPreserved,
         "predecessor/schema drift cannot silently enter the product policy");
}

void test_canonical_identity_and_full_equality() {
  const auto first = progression::make_d5_mandatory_axis_fixture();
  const auto repeated = progression::make_d5_mandatory_axis_fixture();
  progression::CanonicalPolicyBytes first_bytes{};
  progression::CanonicalPolicyBytes repeated_bytes{};
  expect(
      progression::encode_mandatory_axis_policy(first, first_bytes) &&
          progression::encode_mandatory_axis_policy(repeated, repeated_bytes) &&
          first_bytes == repeated_bytes &&
          progression::mandatory_axis_policy_equal(first, repeated),
      "canonical little-endian bytes are repeatable and fully equal");

  auto unequal = first;
  ++unequal.completion_event_identity;
  // Simulate an equal cached digest/collision. Full canonical equality must
  // still compare the actual policy fields.
  unequal.policy_digest = first.policy_digest;
  expect(!progression::mandatory_axis_policy_equal(first, unequal),
         "equal digest-like values never replace full policy equality");
  expect(status_for(unequal) ==
             progression::MandatoryAxisStatus::PolicyDigestMismatch,
         "forged equal cached digest rejects during admission");
}

void test_route_and_strategy_negative_controls() {
  auto policy = progression::make_d5_mandatory_axis_fixture();
  policy.routes[0].expected_metrics.energy_cost++;
  resign(policy);
  expect(status_for(policy) ==
             progression::MandatoryAxisStatus::RouteMetricsMismatch,
         "authored route totals cannot override actual seam cost");

  policy = progression::make_d5_mandatory_axis_fixture();
  std::swap(policy.routes[0].steps[0], policy.routes[0].steps[1]);
  resign(policy);
  expect(status_for(policy) == progression::MandatoryAxisStatus::InvalidRoute,
         "reordered route steps reject rather than being silently repaired");

  policy = progression::make_d5_mandatory_axis_fixture();
  policy.routes[0].steps[7] = {
      progression::RouteStepKind::Seam,
      progression::D5FixtureIdentity::kSafeSeam,
      progression::D5FixtureIdentity::kSafeRouteSourceNode,
      progression::D5FixtureIdentity::kObjectiveNode};
  resign(policy);
  expect(status_for(policy) ==
             progression::MandatoryAxisStatus::DirtyInactiveRecord,
         "hidden data outside the route step count rejects");

  policy = progression::make_d5_mandatory_axis_fixture();
  for (const std::size_t index : {2U, 3U}) {
    policy.seams[index].energy_cost = 8U;
    policy.seams[index].transit_ticks = 1U;
    policy.seams[index].cooldown_ticks = 3U;
    policy.seams[index].risk_basis_points = 7000U;
  }
  policy.routes[1].expected_metrics = policy.routes[0].expected_metrics;
  resign(policy);
  expect(status_for(policy) ==
             progression::MandatoryAxisStatus::RoutesNotStrategicallyDistinct,
         "two mechanically identical route choices cannot certify D5");

  policy = progression::make_d5_mandatory_axis_fixture();
  policy.feasibility.deadline_transit_ticks = 4U;
  resign(policy);
  expect(
      status_for(policy) ==
          progression::MandatoryAxisStatus::FeasibilityContractMismatch,
      "a deadline admitting both routes does not prove distinct feasibility");
}

void test_axis_projection_storage_and_topology_negative_controls() {
  auto policy = progression::make_d5_mandatory_axis_fixture();
  policy.added_axis_id = policy.successor_schema.axis_ids[3];
  resign(policy);
  expect(status_for(policy) ==
             progression::MandatoryAxisStatus::InvalidAddedAxis,
         "a reused/decorative axis identity rejects");

  policy = progression::make_d5_mandatory_axis_fixture();
  policy.nodes[3].coordinate.axes[4] = 0;
  resign(policy);
  expect(status_for(policy) != progression::MandatoryAxisStatus::Valid,
         "an objective on the spawn x5 slice cannot certify the added axis");

  policy = progression::make_d5_mandatory_axis_fixture();
  policy.projection.hidden_axis_mask = UINT16_C(1) << 3U;
  resign(policy);
  expect(status_for(policy) ==
             progression::MandatoryAxisStatus::InvalidProjectionContract,
         "projection that hides the x5 cue contract rejects");

  policy = progression::make_d5_mandatory_axis_fixture();
  policy.storage.active_coordinate_axis_bytes = 32U;
  resign(policy);
  expect(status_for(policy) ==
             progression::MandatoryAxisStatus::InvalidStorageContract,
         "D4-sized active storage claim cannot certify D5");

  policy = progression::make_d5_mandatory_axis_fixture();
  std::swap(policy.nodes[0], policy.nodes[1]);
  resign(policy);
  expect(status_for(policy) ==
             progression::MandatoryAxisStatus::UnstableRecordOrder,
         "equivalent records in noncanonical order reject");

  policy = progression::make_d5_mandatory_axis_fixture();
  ++policy.heads.topology_head;
  resign(policy);
  expect(status_for(policy) == progression::MandatoryAxisStatus::SeamRejected,
         "stale topology authority head rejects the route evidence");
}

void test_admission_is_atomic_and_allocation_free() {
  const auto policy = progression::make_d5_mandatory_axis_fixture();
  progression::MandatoryAxisAdmission admitted{};
  expect(progression::admit_mandatory_axis_policy(policy, admitted) ==
             progression::MandatoryAxisStatus::Valid,
         "fixture admits before atomic failure checks");

  auto forged = admitted;
  ++forged.evidence_head;
  expect(!progression::mandatory_axis_admission_matches(forged, policy),
         "nonzero forged evidence head cannot substitute for full admission");

  auto invalid = policy;
  ++invalid.policy_digest;
  progression::MandatoryAxisAdmission sentinel = admitted;
  const auto before = sentinel;
  expect(progression::admit_mandatory_axis_policy(invalid, sentinel) ==
                 progression::MandatoryAxisStatus::PolicyDigestMismatch &&
             sentinel == before,
         "failed admission leaves the caller's prior receipt untouched");

  progression::MandatoryAxisAdmission no_heap{};
  allocation_control::fail = true;
  const auto status = progression::admit_mandatory_axis_policy(policy, no_heap);
  allocation_control::fail = false;
  expect(
      status == progression::MandatoryAxisStatus::Valid && no_heap == admitted,
      "admission uses fixed scratch and succeeds with heap allocation denied");
}

} // namespace

int main() {
  test_fixture_admission_and_exact_proof();
  test_live_d4_product_policy();
  test_canonical_identity_and_full_equality();
  test_route_and_strategy_negative_controls();
  test_axis_projection_storage_and_topology_negative_controls();
  test_admission_is_atomic_and_allocation_free();
  if (failures != 0) {
    std::cerr << failures << " mandatory-axis policy test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "D5 mandatory-axis authority tests passed\n";
  return EXIT_SUCCESS;
}
