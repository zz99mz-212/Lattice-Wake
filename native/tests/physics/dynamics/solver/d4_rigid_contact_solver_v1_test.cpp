#include "physics/dynamics/solver/d4_rigid_contact_solver_v1.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace contract = latticewake::physics::dynamics::contracts;
namespace solver = latticewake::physics::dynamics::solver;

namespace {

constexpr std::int64_t kOne = contract::kFixedPointOneV1;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

std::uint64_t admission_digest(
    const contract::DynamicsAdmissionReceiptV1& receipt) {
  auto hash = kFnvOffset;
  const auto byte = [&hash](std::uint8_t value) {
    hash ^= value;
    hash *= kFnvPrime;
  };
  const auto u64 = [&byte](std::uint64_t value) {
    for (std::uint32_t index = 0; index < 8; ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  };
  byte(static_cast<std::uint8_t>(receipt.status));
  for (const auto value : receipt.reserved0) byte(value);
  u64(receipt.law_head);
  u64(receipt.law_digest);
  u64(receipt.body_set_digest);
  u64(receipt.material_set_digest);
  u64(receipt.contact_set_digest);
  return hash;
}

contract::DynamicsLawV1 make_law(std::uint8_t dimension = 4,
                                 std::uint8_t substeps = 3,
                                 std::uint8_t iterations = 3) {
  contract::DynamicsLawV1 law{};
  law.law_id = 101;
  law.law_generation = 1;
  law.law_head = 1001;
  law.parent_law_head = 1000;
  law.universe_id = 201;
  law.world_id = 301;
  law.axis_schema_digest = 401;
  law.coordinate_head = 501;
  law.reference_frame_id = 601;
  law.axis_ablation_receipt_id = 701;
  law.dimension = dimension;
  law.operational_axis_mask =
      static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
  law.substeps = substeps;
  law.solver_iterations = iterations;
  law.tick_hz = contract::kCanonicalTickHzV1;
  law.length_unit_id = 1;
  law.mass_unit_id = 2;
  law.time_unit_id = 3;
  law.velocity_unit_id = 4;
  law.force_unit_id = 5;
  law.angular_rate_unit_id = 6;
  law.compliance_unit_id = 7;
  law.damping_unit_id = 8;
  law.metric.metric_id = 801;
  law.metric.metric_head = 901;
  law.metric.dimension = dimension;
  for (std::size_t axis = 0; axis < dimension; ++axis)
    law.metric.diagonal_q32[axis] = kOne;
  law.broadphase = contract::BroadphasePolicyV1::StableSweepAndPrune;
  law.ccd = contract::CcdPolicyV1::ConservativeAdvancement;
  law.max_bodies = contract::kMaximumBodiesV1;
  law.max_contacts = contract::kMaximumContactsV1;
  law.max_broadphase_pairs = 496;
  law.max_ccd_work_units = 512;
  for (std::size_t index = 0; index < law.units.size(); ++index) {
    law.units[index] = {.unit_id = static_cast<std::uint32_t>(index + 1),
                        .kind = static_cast<contract::UnitKindV1>(index + 1),
                        .q_fractional_bits = contract::kFixedPointFractionalBitsV1,
                        .scale_numerator = 1,
                        .scale_denominator = 1};
  }
  contract::seal_law_v1(law);
  return law;
}

contract::DynamicsApplicationContextV1 context_for(
    const contract::DynamicsLawV1& law) {
  return {.universe_id = law.universe_id,
          .world_id = law.world_id,
          .axis_schema_digest = law.axis_schema_digest,
          .coordinate_head = law.coordinate_head,
          .reference_frame_id = law.reference_frame_id,
          .metric_head = law.metric.metric_head,
          .active_law_head = law.law_head};
}

contract::MaterialSetV1 make_materials(const contract::DynamicsLawV1& law,
                                       std::int64_t friction = kOne / 2,
                                       std::int64_t restitution = kOne,
                                       std::int64_t compliance = 0,
                                       std::int64_t damping = 0) {
  contract::MaterialSetV1 materials{};
  materials.material_count = 1;
  materials.materials[0] = {.material_id = 1,
                             .law_head = law.law_head,
                             .stable_order_key = 1,
                             .friction_q32 = friction,
                             .restitution_q32 = restitution,
                             .compliance_q32 = compliance,
                             .damping_q32 = damping};
  contract::seal_material_set_v1(materials);
  return materials;
}

contract::BodyStateV1 make_body(const contract::DynamicsLawV1& law,
                                std::uint64_t id, std::uint64_t order_key,
                                contract::ShapeKindV1 kind, bool dynamic = true) {
  contract::BodyStateV1 body{};
  body.body_id = id;
  body.stable_order_key = order_key;
  body.law_head = law.law_head;
  body.coordinate_head = law.coordinate_head;
  body.metric_head = law.metric.metric_head;
  body.reference_frame_id = law.reference_frame_id;
  body.material_id = 1;
  body.length_unit_id = law.length_unit_id;
  body.mass_unit_id = law.mass_unit_id;
  body.velocity_unit_id = law.velocity_unit_id;
  body.force_unit_id = law.force_unit_id;
  body.angular_rate_unit_id = law.angular_rate_unit_id;
  body.dimension = law.dimension;
  body.mass_q32 = dynamic ? kOne : 0;
  body.inverse_mass_q32 = dynamic ? kOne : 0;
  body.shape.kind = kind;
  body.shape.dimension = law.dimension;
  body.shape.length_unit_id = law.length_unit_id;
  if (kind == contract::ShapeKindV1::Hypersphere) {
    body.shape.radius_q32 = kOne;
  } else {
    for (std::size_t axis = 0; axis < law.dimension; ++axis)
      body.shape.half_extents_q32[axis] = kOne;
  }
  body.orientation.dimension = law.dimension;
  for (std::size_t axis = 0; axis < law.dimension; ++axis)
    body.orientation.frame_q32[axis * contract::kMaximumAxesV1 + axis] = kOne;
  return body;
}

contract::ContactSetV1 empty_contacts() {
  contract::ContactSetV1 contacts{};
  contract::seal_contact_set_v1(contacts);
  return contacts;
}

contract::DynamicsAdmissionReceiptV1 admit(
    const contract::DynamicsLawV1& law, const contract::BodySetV1& bodies,
    const contract::MaterialSetV1& materials,
    const contract::ContactSetV1& contacts) {
  const auto context = context_for(law);
  const auto validation = contract::validate_law_v1(law, context);
  contract::DynamicsAdmissionReceiptV1 receipt{};
  expect(contract::admit_dynamics_state_v1(law, context, validation, bodies,
                                            materials, contacts, false, receipt) ==
             contract::DynamicsStatusV1::Ready,
         "test fixture must pass the dynamics admission contract");
  return receipt;
}

solver::SolverStatusV1 solve(const contract::DynamicsLawV1& law,
                             const contract::BodySetV1& bodies,
                             const contract::MaterialSetV1& materials,
                             const solver::SolverExecutionV1& execution,
                             solver::SolverOutputV1& output) {
  const auto contacts = empty_contacts();
  const auto receipt = admit(law, bodies, materials, contacts);
  return solver::solve_d4_rigid_contacts_v1(law, bodies, materials, contacts,
                                             receipt, execution, output);
}

const contract::BodyStateV1& body_by_id(const solver::SolverOutputV1& output,
                                        std::uint64_t id) {
  for (std::size_t index = 0; index < output.bodies.body_count; ++index)
    if (output.bodies.bodies[index].body_id == id) return output.bodies.bodies[index];
  std::abort();
}

void test_analytic_semi_implicit_motion_and_static_body() {
  const auto law = make_law(4, 3, 3);
  const auto materials = make_materials(law);
  contract::BodySetV1 bodies{};
  bodies.body_count = 2;
  bodies.bodies[0] = make_body(law, 10, 10, contract::ShapeKindV1::Hypersphere);
  bodies.bodies[0].position_q32[0] = -10 * kOne;
  bodies.bodies[0].velocity_q32[0] = kOne;
  bodies.bodies[1] = make_body(law, 20, 20, contract::ShapeKindV1::Hyperbox, false);
  bodies.bodies[1].position_q32[0] = 10 * kOne;
  contract::seal_body_set_v1(bodies);
  solver::SolverOutputV1 output{};
  expect(solve(law, bodies, materials, {}, output) == solver::SolverStatusV1::Ready,
         "analytic D4 motion solves");
  const auto dt = kOne / 180;
  expect(body_by_id(output, 10).position_q32[0] == -10 * kOne + 3 * dt,
         "constant velocity integrates by exactly three receipt-pinned Q32 substeps");
  expect(body_by_id(output, 10).velocity_q32[0] == kOne,
         "zero force preserves velocity exactly");
  expect(body_by_id(output, 20).position_q32[0] == 10 * kOne &&
             body_by_id(output, 20).velocity_q32[0] == 0,
         "static body remains byte-stable in motion fields");
  expect(output.receipt.receipt_digest ==
             solver::solver_receipt_digest_v1(output.receipt),
         "solver receipt is canonically self-verifying");
}

void test_sphere_collision_restitution_friction_and_no_penetration() {
  const auto law = make_law();
  const auto materials = make_materials(law, kOne, kOne);
  contract::BodySetV1 bodies{};
  bodies.body_count = 2;
  bodies.bodies[0] = make_body(law, 10, 10, contract::ShapeKindV1::Hypersphere);
  bodies.bodies[0].position_q32[0] = -kOne;
  bodies.bodies[0].velocity_q32[0] = 2 * kOne;
  bodies.bodies[0].velocity_q32[1] = kOne;
  bodies.bodies[1] = make_body(law, 20, 20, contract::ShapeKindV1::Hypersphere, false);
  bodies.bodies[1].position_q32[0] = kOne;
  contract::seal_body_set_v1(bodies);
  solver::SolverOutputV1 output{};
  expect(solve(law, bodies, materials, {}, output) == solver::SolverStatusV1::Ready,
         "sphere-sphere collision solves");
  const auto& moving = body_by_id(output, 10);
  const auto& fixed = body_by_id(output, 20);
  expect(moving.velocity_q32[0] < 0,
         "unit restitution reflects normal velocity from a static hypersphere");
  expect(moving.velocity_q32[1] < kOne,
         "friction reduces tangential velocity");
  expect(fixed.position_q32[0] == kOne && fixed.velocity_q32[0] == 0,
         "collision response cannot move the static body");
  expect(fixed.position_q32[0] - moving.position_q32[0] >=
             2 * kOne - (kOne / 4096),
         "positional correction leaves no material sphere penetration");
  expect(output.contacts.contact_count == 1 &&
             output.contacts.contacts[0].body_a_id == 10 &&
             output.contacts.contacts[0].body_b_id == 20,
         "contact output is stable and identity sorted");
  expect(admit(law, output.bodies, materials, output.contacts).status ==
             contract::DynamicsStatusV1::Ready,
         "solver body/contact output re-enters the canonical dynamics admission seam");
}

void test_box_and_sphere_box_contacts() {
  const auto law = make_law();
  const auto materials = make_materials(law, 0, 0, kOne / 8, kOne / 4);
  for (const auto second_kind : {contract::ShapeKindV1::Hyperbox,
                                 contract::ShapeKindV1::Hypersphere}) {
    contract::BodySetV1 bodies{};
    bodies.body_count = 2;
    bodies.bodies[0] = make_body(law, 1, 1, contract::ShapeKindV1::Hyperbox);
    bodies.bodies[0].position_q32[0] = -kOne;
    bodies.bodies[0].velocity_q32[0] = kOne;
    bodies.bodies[1] = make_body(law, 2, 2, second_kind, false);
    bodies.bodies[1].position_q32[0] = kOne;
    contract::seal_body_set_v1(bodies);
    solver::SolverOutputV1 output{};
    expect(solve(law, bodies, materials, {}, output) == solver::SolverStatusV1::Ready &&
               output.contacts.contact_count == 1 &&
               output.contacts.contacts[0].normal_q32[0] > 0,
           "axis-aligned box-box and box-sphere contacts produce exact axis normals");
  }
}

void test_swept_ccd_prevents_tunnelling() {
  const auto law = make_law(4, 2, 2);
  const auto materials = make_materials(law, 0, kOne);
  contract::BodySetV1 bodies{};
  bodies.body_count = 2;
  bodies.bodies[0] = make_body(law, 1, 1, contract::ShapeKindV1::Hypersphere);
  bodies.bodies[0].position_q32[0] = -10 * kOne;
  bodies.bodies[0].velocity_q32[0] = 2400 * kOne;
  bodies.bodies[1] = make_body(law, 2, 2, contract::ShapeKindV1::Hypersphere, false);
  contract::seal_body_set_v1(bodies);
  solver::SolverOutputV1 output{};
  expect(solve(law, bodies, materials, {}, output) == solver::SolverStatusV1::Ready,
         "fast swept collision solves");
  expect(body_by_id(output, 1).position_q32[0] <= -2 * kOne + 8 &&
             body_by_id(output, 1).velocity_q32[0] < 0 &&
             output.receipt.ccd_work_units > 0,
         "conservative CCD stops and reflects a body that would tunnel through a sphere");
}

void test_determinism_body_and_worker_order_invariance() {
  const auto law = make_law();
  const auto materials = make_materials(law);
  contract::BodySetV1 bodies{};
  bodies.body_count = 2;
  bodies.bodies[0] = make_body(law, 20, 1, contract::ShapeKindV1::Hypersphere, false);
  bodies.bodies[0].position_q32[0] = kOne;
  bodies.bodies[1] = make_body(law, 10, 2, contract::ShapeKindV1::Hypersphere);
  bodies.bodies[1].position_q32[0] = -kOne;
  bodies.bodies[1].velocity_q32[0] = kOne;
  contract::seal_body_set_v1(bodies);
  solver::SolverOutputV1 one_lane{};
  solver::SolverOutputV1 eight_reverse{};
  expect(solve(law, bodies, materials, {}, one_lane) == solver::SolverStatusV1::Ready,
         "one-lane deterministic solve succeeds");
  solver::SolverExecutionV1 worker_execution{};
  worker_execution.simulated_worker_lanes = 8;
  worker_execution.reverse_worker_visit = true;
  expect(solve(law, bodies, materials, worker_execution, eight_reverse) ==
             solver::SolverStatusV1::Ready &&
             one_lane.bodies.canonical_digest == eight_reverse.bodies.canonical_digest &&
             one_lane.contacts.canonical_digest == eight_reverse.contacts.canonical_digest &&
             one_lane.receipt.receipt_digest == eight_reverse.receipt.receipt_digest,
         "simulated worker count and completion direction cannot affect canonical output");

  auto permuted = bodies;
  std::swap(permuted.bodies[0], permuted.bodies[1]);
  permuted.bodies[0].stable_order_key = 1;
  permuted.bodies[1].stable_order_key = 2;
  contract::seal_body_set_v1(permuted);
  solver::SolverOutputV1 reordered{};
  expect(solve(law, permuted, materials, {}, reordered) == solver::SolverStatusV1::Ready &&
             body_by_id(one_lane, 10).position_q32 == body_by_id(reordered, 10).position_q32 &&
             body_by_id(one_lane, 10).velocity_q32 == body_by_id(reordered, 10).velocity_q32 &&
             body_by_id(one_lane, 20).position_q32 == body_by_id(reordered, 20).position_q32,
         "admitted body storage/order-key permutations preserve physical results by identity");
}

void test_32_body_and_128_contact_boundaries() {
  const auto law = make_law(4, 2, 2);
  const auto materials = make_materials(law, 0, 0);
  contract::BodySetV1 separated{};
  separated.body_count = contract::kMaximumBodiesV1;
  for (std::size_t index = 0; index < separated.body_count; ++index) {
    separated.bodies[index] = make_body(
        law, static_cast<std::uint64_t>(index + 1),
        static_cast<std::uint64_t>(index + 1), contract::ShapeKindV1::Hypersphere);
    separated.bodies[index].position_q32[0] =
        static_cast<std::int64_t>(index) * 4 * kOne;
  }
  contract::seal_body_set_v1(separated);
  solver::SolverOutputV1 separated_output{};
  expect(solve(law, separated, materials, {}, separated_output) ==
             solver::SolverStatusV1::Ready &&
             separated_output.bodies.body_count == contract::kMaximumBodiesV1,
         "literal 32-body capacity succeeds without allocation");

  contract::BodySetV1 boundary{};
  const std::array<std::size_t, 4> cluster_sizes{16, 4, 2, 2};
  std::size_t body_index = 0;
  for (std::size_t cluster = 0; cluster < cluster_sizes.size(); ++cluster) {
    for (std::size_t member = 0; member < cluster_sizes[cluster]; ++member) {
      boundary.bodies[body_index] = make_body(
          law, static_cast<std::uint64_t>(body_index + 1),
          static_cast<std::uint64_t>(body_index + 1),
          contract::ShapeKindV1::Hypersphere);
      boundary.bodies[body_index].position_q32[0] =
          static_cast<std::int64_t>(cluster) * 100 * kOne;
      ++body_index;
    }
  }
  boundary.body_count = static_cast<std::uint32_t>(body_index);
  contract::seal_body_set_v1(boundary);
  solver::SolverOutputV1 boundary_output{};
  expect(solve(law, boundary, materials, {}, boundary_output) ==
             solver::SolverStatusV1::Ready &&
             boundary_output.contacts.contact_count == contract::kMaximumContactsV1,
         "four isolated cliques exercise the exact 128-contact success boundary");
}

void test_fail_closed_controls_and_copy_commit() {
  const auto law = make_law();
  const auto materials = make_materials(law);
  contract::BodySetV1 bodies{};
  bodies.body_count = 1;
  bodies.bodies[0] = make_body(law, 1, 1, contract::ShapeKindV1::Hypersphere);
  contract::seal_body_set_v1(bodies);
  const auto contacts = empty_contacts();
  const auto receipt = admit(law, bodies, materials, contacts);
  solver::SolverOutputV1 sentinel{};
  sentinel.receipt.receipt_digest = 777;
  const auto sentinel_digest = sentinel.receipt.receipt_digest;

  auto stale_receipt = receipt;
  ++stale_receipt.law_head;
  expect(solver::solve_d4_rigid_contacts_v1(law, bodies, materials, contacts,
                                             stale_receipt, {}, sentinel) ==
             solver::SolverStatusV1::InvalidAdmissionReceipt &&
             sentinel.receipt.receipt_digest == sentinel_digest,
         "stale admission receipt rejects without output mutation");
  auto noncanonical = bodies;
  ++noncanonical.canonical_digest;
  expect(solver::solve_d4_rigid_contacts_v1(law, noncanonical, materials, contacts,
                                             receipt, {}, sentinel) ==
             solver::SolverStatusV1::NonCanonicalInput &&
             sentinel.receipt.receipt_digest == sentinel_digest,
         "noncanonical input digest rejects before receipt consumption");

  const auto law_d5 = make_law(5);
  const auto materials_d5 = make_materials(law_d5);
  contract::BodySetV1 bodies_d5{};
  bodies_d5.body_count = 1;
  bodies_d5.bodies[0] = make_body(law_d5, 1, 1,
                                  contract::ShapeKindV1::Hypersphere);
  contract::seal_body_set_v1(bodies_d5);
  const auto contacts_d5 = empty_contacts();
  const auto receipt_d5 = admit(law_d5, bodies_d5, materials_d5, contacts_d5);
  expect(solver::solve_d4_rigid_contacts_v1(law_d5, bodies_d5, materials_d5,
                                             contacts_d5, receipt_d5, {}, sentinel) ==
             solver::SolverStatusV1::UnsupportedDimension,
         "D5-D12 remain an explicit fail-closed axis-ablation boundary");

  auto non_euclidean_law = make_law();
  non_euclidean_law.metric.diagonal_q32[3] = 2 * kOne;
  contract::seal_law_v1(non_euclidean_law);
  const auto non_euclidean_materials = make_materials(non_euclidean_law);
  contract::BodySetV1 non_euclidean_bodies{};
  non_euclidean_bodies.body_count = 1;
  non_euclidean_bodies.bodies[0] = make_body(
      non_euclidean_law, 1, 1, contract::ShapeKindV1::Hypersphere);
  contract::seal_body_set_v1(non_euclidean_bodies);
  const auto non_euclidean_contacts = empty_contacts();
  const auto non_euclidean_receipt =
      admit(non_euclidean_law, non_euclidean_bodies, non_euclidean_materials,
            non_euclidean_contacts);
  expect(solver::solve_d4_rigid_contacts_v1(
             non_euclidean_law, non_euclidean_bodies, non_euclidean_materials,
             non_euclidean_contacts, non_euclidean_receipt, {}, sentinel) ==
             solver::SolverStatusV1::UnsupportedMetricOrOrientation,
         "v1 fails closed instead of mis-solving a non-unit diagonal D4 metric");

  for (const auto phase : {solver::SolverPhaseV1::Admission,
                           solver::SolverPhaseV1::Broadphase,
                           solver::SolverPhaseV1::Integration,
                           solver::SolverPhaseV1::ContactGeneration,
                           solver::SolverPhaseV1::ConstraintSolve,
                           solver::SolverPhaseV1::Commit}) {
    solver::SolverExecutionV1 execution{};
    execution.cancel_before_phase = phase;
    expect(solver::solve_d4_rigid_contacts_v1(law, bodies, materials, contacts,
                                               receipt, execution, sentinel) ==
               solver::SolverStatusV1::Cancelled &&
               sentinel.receipt.receipt_digest == sentinel_digest,
           "phase cancellation leaves output unchanged");
  }
  solver::SolverExecutionV1 deadline{};
  deadline.work_unit_deadline = 1;
  expect(solver::solve_d4_rigid_contacts_v1(law, bodies, materials, contacts,
                                             receipt, deadline, sentinel) ==
             solver::SolverStatusV1::WorkUnitDeadlineExceeded &&
             sentinel.receipt.receipt_digest == sentinel_digest,
         "deterministic work deadline rejects atomically");

  auto overflow = bodies;
  overflow.bodies[0].position_q32[0] =
      std::numeric_limits<std::int64_t>::max() - kOne;
  overflow.bodies[0].velocity_q32[0] = 120 * kOne;
  contract::seal_body_set_v1(overflow);
  const auto overflow_receipt = admit(law, overflow, materials, contacts);
  expect(solver::solve_d4_rigid_contacts_v1(law, overflow, materials, contacts,
                                             overflow_receipt, {}, sentinel) ==
             solver::SolverStatusV1::FixedPointOverflow,
         "checked prediction/integration rejects signed overflow");
}

void test_duplicate_static_overlap_and_contact_exhaustion_negative_controls() {
  const auto law = make_law(4, 2, 2);
  const auto materials = make_materials(law, 0, 0);
  const auto contacts = empty_contacts();
  contract::BodySetV1 static_overlap{};
  static_overlap.body_count = 2;
  static_overlap.bodies[0] = make_body(law, 1, 1,
                                       contract::ShapeKindV1::Hyperbox, false);
  static_overlap.bodies[1] = make_body(law, 2, 2,
                                       contract::ShapeKindV1::Hyperbox, false);
  contract::seal_body_set_v1(static_overlap);
  const auto static_receipt = admit(law, static_overlap, materials, contacts);
  solver::SolverOutputV1 output{};
  expect(solver::solve_d4_rigid_contacts_v1(law, static_overlap, materials,
                                             contacts, static_receipt, {}, output) ==
             solver::SolverStatusV1::UnsupportedInitialOverlap,
         "unresolvable initial static overlap fails closed");

  auto duplicate = static_overlap;
  duplicate.bodies[1].body_id = duplicate.bodies[0].body_id;
  duplicate.bodies[1].stable_order_key = duplicate.bodies[0].stable_order_key;
  contract::seal_body_set_v1(duplicate);
  auto forged_duplicate_receipt = static_receipt;
  forged_duplicate_receipt.body_set_digest = duplicate.canonical_digest;
  forged_duplicate_receipt.receipt_digest = admission_digest(forged_duplicate_receipt);
  expect(solver::solve_d4_rigid_contacts_v1(
             law, duplicate, materials, contacts, forged_duplicate_receipt, {}, output) ==
             solver::SolverStatusV1::DuplicateIdentityOrOrderKey,
         "even a checksum-consistent forged receipt cannot admit duplicate identity/order keys");

  contract::BodySetV1 crowded{};
  crowded.body_count = contract::kMaximumBodiesV1;
  for (std::size_t index = 0; index < crowded.body_count; ++index)
    crowded.bodies[index] = make_body(
        law, static_cast<std::uint64_t>(index + 1),
        static_cast<std::uint64_t>(index + 1), contract::ShapeKindV1::Hypersphere);
  contract::seal_body_set_v1(crowded);
  const auto crowded_receipt = admit(law, crowded, materials, contacts);
  expect(solver::solve_d4_rigid_contacts_v1(law, crowded, materials, contacts,
                                             crowded_receipt, {}, output) ==
             solver::SolverStatusV1::ContactCapacityExceeded,
         "129th simultaneous contact fails instead of truncating the 128-contact authority");
}

}  // namespace

int main() {
  test_analytic_semi_implicit_motion_and_static_body();
  test_sphere_collision_restitution_friction_and_no_penetration();
  test_box_and_sphere_box_contacts();
  test_swept_ccd_prevents_tunnelling();
  test_determinism_body_and_worker_order_invariance();
  test_32_body_and_128_contact_boundaries();
  test_fail_closed_controls_and_copy_commit();
  test_duplicate_static_overlap_and_contact_exhaustion_negative_controls();
  return 0;
}
