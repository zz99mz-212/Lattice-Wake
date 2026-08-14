#include "physics/dynamics/integration/f0/v1/d4_rigid_contact_tick_proposal_f0_v1.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace f0 = latticewake::physics::dynamics::integration::f0::v1;
namespace contracts = latticewake::physics::dynamics::contracts;
namespace delegate = latticewake::physics::dynamics::integration;
namespace solver = latticewake::physics::dynamics::solver;

namespace {

constexpr std::int64_t kOne = contracts::kFixedPointOneV1;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

contracts::DynamicsLawV1 make_law() {
  contracts::DynamicsLawV1 law{};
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
  law.dimension = 4;
  law.operational_axis_mask = 0x0fU;
  law.substeps = 3;
  law.solver_iterations = 3;
  law.tick_hz = contracts::kCanonicalTickHzV1;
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
  law.metric.dimension = 4;
  for (std::size_t axis = 0; axis < 4; ++axis)
    law.metric.diagonal_q32[axis] = kOne;
  law.broadphase = contracts::BroadphasePolicyV1::StableSweepAndPrune;
  law.ccd = contracts::CcdPolicyV1::ConservativeAdvancement;
  law.max_bodies = contracts::kMaximumBodiesV1;
  law.max_contacts = contracts::kMaximumContactsV1;
  law.max_broadphase_pairs = 496;
  law.max_ccd_work_units = 512;
  for (std::size_t index = 0; index < law.units.size(); ++index) {
    law.units[index] = {
        .unit_id = static_cast<std::uint32_t>(index + 1),
        .kind = static_cast<contracts::UnitKindV1>(index + 1),
        .q_fractional_bits = contracts::kFixedPointFractionalBitsV1,
        .scale_numerator = 1,
        .scale_denominator = 1,
    };
  }
  contracts::seal_law_v1(law);
  return law;
}

contracts::BodyStateV1 make_body(const contracts::DynamicsLawV1& law,
                                 std::uint64_t body_id,
                                 std::uint64_t stable_order_key,
                                 std::int64_t x) {
  contracts::BodyStateV1 body{};
  body.body_id = body_id;
  body.stable_order_key = stable_order_key;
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
  body.mass_q32 = kOne;
  body.inverse_mass_q32 = kOne;
  body.position_q32[0] = x;
  body.shape.kind = contracts::ShapeKindV1::Hypersphere;
  body.shape.dimension = law.dimension;
  body.shape.length_unit_id = law.length_unit_id;
  body.shape.radius_q32 = kOne;
  body.orientation.dimension = law.dimension;
  for (std::size_t axis = 0; axis < law.dimension; ++axis)
    body.orientation.frame_q32[axis * contracts::kMaximumAxesV1 + axis] = kOne;
  return body;
}

contracts::MaterialSetV1 make_materials(const contracts::DynamicsLawV1& law) {
  contracts::MaterialSetV1 materials{};
  materials.material_count = 1;
  materials.materials[0] = {
      .material_id = 1,
      .law_head = law.law_head,
      .stable_order_key = 1,
      .friction_q32 = kOne / 2,
      .restitution_q32 = kOne,
  };
  contracts::seal_material_set_v1(materials);
  return materials;
}

f0::D4RigidContactTickInputF0V1 make_input() {
  f0::D4RigidContactTickInputF0V1 input{};
  input.fixed_tick = 44;
  input.source_state_head = 10001;
  input.active_state_head = input.source_state_head;
  input.source_configuration_head = 10002;
  input.active_configuration_head = input.source_configuration_head;
  input.canonical_command_head = 10003;
  input.canonical_command_digest = 10004;
  input.prior_result_head = 10005;
  input.material_registry_head = 10006;
  input.material_registry_digest = 10007;
  input.law = make_law();
  input.source_law_head = input.law.law_head;
  input.active_law_head = input.law.law_head;
  input.application = {
      .universe_id = input.law.universe_id,
      .world_id = input.law.world_id,
      .axis_schema_digest = input.law.axis_schema_digest,
      .coordinate_head = input.law.coordinate_head,
      .reference_frame_id = input.law.reference_frame_id,
      .metric_head = input.law.metric.metric_head,
      .active_law_head = input.law.law_head,
  };
  input.actor_count = 2;
  input.actors[0] = {.actor_id = 9001, .body_id = 11, .stable_order_key = 1};
  input.actors[1] = {.actor_id = 9002, .body_id = 12, .stable_order_key = 2};
  input.bodies.body_count = 2;
  input.bodies.bodies[0] = make_body(input.law, 11, 1, 0);
  input.bodies.bodies[1] = make_body(input.law, 12, 2, kOne + kOne / 2);
  contracts::seal_body_set_v1(input.bodies);
  input.materials = make_materials(input.law);
  contracts::seal_contact_set_v1(input.admitted_contacts);
  input.execution.work_unit_deadline = solver::kMaximumSolverWorkUnitsV1;
  return input;
}

void reseal(f0::D4RigidContactTickProposalF0V1& proposal) {
  proposal.work.receipt_digest =
      f0::d4_rigid_contact_tick_work_receipt_digest_f0_v1(proposal.work);
  proposal.collision.witness_digest =
      f0::d4_rigid_contact_collision_witness_digest_f0_v1(proposal.collision);
  proposal.proposal_digest =
      f0::d4_rigid_contact_tick_proposal_digest_f0_v1(proposal);
}

void test_delegated_ready_proposal_and_replay_pins() {
  const auto input = make_input();
  f0::D4RigidContactTickProposalF0V1 proposal{};
  const auto work = f0::run_d4_rigid_contact_tick_proposal_f0_v1(input, proposal);
  expect(work.status == f0::D4RigidContactTickProposalF0StatusV1::Ready,
         "canonical mapped D4 input produces a delegated proposal");
  expect(proposal.contacts.contact_count == 1U &&
             proposal.collision.collision_count == 1U,
         "overlapping hyperspheres produce one ordered collision witness");
  expect(proposal.work.delegate_work_receipt_digest != 0U &&
             proposal.collision.delegate_proposal_digest != 0U,
         "F0 records the sole existing adapter delegation receipts");
  expect(proposal.work.actor_body_mapping_digest != 0U &&
             proposal.collision.actor_body_mapping_digest ==
                 proposal.work.actor_body_mapping_digest,
         "existing CanonicalActorBodyLink mapping is pinned once");
  expect(proposal.collision.canonical_command_head ==
             input.canonical_command_head &&
             proposal.collision.canonical_command_digest ==
                 input.canonical_command_digest &&
             proposal.collision.prior_result_head == input.prior_result_head &&
             proposal.collision.material_registry_head ==
                 input.material_registry_head &&
             proposal.collision.material_registry_digest ==
                 input.material_registry_digest &&
             proposal.collision.proposed_result_digest != 0U,
         "proposal-only replay pins bind command, prior result, and material registry");
  expect(f0::verify_d4_rigid_contact_tick_work_receipt_f0_v1(input, work),
         "ready work receipt reconstructs exactly");
  expect(f0::verify_d4_rigid_contact_tick_proposal_f0_v1(input, proposal) ==
             f0::D4RigidContactTickProposalF0StatusV1::Ready,
         "complete proposal reconstructs against the delegated adapter");
}

void test_atomic_heads_mapping_tick_and_stack_rejections() {
  const auto input = make_input();
  f0::D4RigidContactTickProposalF0V1 sentinel{};
  sentinel.proposal_digest = UINT64_C(0x55aa);
  const auto original = sentinel;

  auto zero_tick = input;
  zero_tick.fixed_tick = 0;
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(zero_tick, sentinel).status ==
             f0::D4RigidContactTickProposalF0StatusV1::InvalidTick,
         "tick zero is not a commit-eligible transition");
  auto stale = input;
  ++stale.active_state_head;
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(stale, sentinel).status ==
             f0::D4RigidContactTickProposalF0StatusV1::StaleStateHead,
         "stale state rejects");
  auto duplicate_mapping = input;
  duplicate_mapping.actors[1].body_id = duplicate_mapping.actors[0].body_id;
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(
             duplicate_mapping, sentinel).status ==
             f0::D4RigidContactTickProposalF0StatusV1::InvalidActorBodyMapping,
         "delegated adapter remains the only actor/body mapping authority");
  auto dirty_mapping_tail = input;
  dirty_mapping_tail.actors[2] = {
      .actor_id = 9999, .body_id = 9999, .stable_order_key = 9999};
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(
             dirty_mapping_tail, sentinel).status ==
             f0::D4RigidContactTickProposalF0StatusV1::ReservedNonZero,
         "inactive actor/link capacity is canonical zero, not hidden authority");
  auto low_stack = input;
  low_stack.available_stack_bytes =
      f0::kD4RigidContactTickProposalF0RequiredStackBytesV1 - 1U;
  const auto low_stack_receipt =
      f0::run_d4_rigid_contact_tick_proposal_f0_v1(low_stack, sentinel);
  expect(low_stack_receipt.status ==
             f0::D4RigidContactTickProposalF0StatusV1::InsufficientStackBudget &&
             low_stack_receipt.required_stack_bytes ==
                 f0::kD4RigidContactTickProposalF0RequiredStackBytesV1,
         "caller-declared worker stack fails closed below measured guard");
  auto missing_pin = input;
  missing_pin.material_registry_digest = 0;
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(missing_pin, sentinel).status ==
             f0::D4RigidContactTickProposalF0StatusV1::InvalidReplayPin,
         "missing material-registry replay pin rejects");
  expect(std::memcmp(&sentinel, &original, sizeof(sentinel)) == 0,
         "every rejection leaves proposed commit byte-for-byte unchanged");
  expect(f0::kD4RigidContactTickProposalF0MeasuredCallChainBytesV1 == 780656U &&
             f0::kD4RigidContactTickProposalF0MeasuredCallChainBytesV1 <
             f0::kD4RigidContactTickProposalF0RequiredStackBytesV1 &&
             f0::kD4RigidContactTickProposalF0OwnedValueBytesV1 <
                 f0::kD4RigidContactTickProposalF0RequiredStackBytesV1,
         "measured call chain and owned value objects fit the guarded budget");
}

void test_analytic_swept_start_inside_hostile_fails_closed() {
  auto hostile = make_input();
  const auto corner = (8 * kOne) / 5;
  hostile.bodies.bodies[1].position_q32[0] = corner;
  hostile.bodies.bodies[1].position_q32[1] = corner;
  hostile.bodies.bodies[1].velocity_q32[0] = -240 * kOne;
  hostile.bodies.bodies[1].velocity_q32[1] = -240 * kOne;
  contracts::seal_body_set_v1(hostile.bodies);
  f0::D4RigidContactTickProposalF0V1 sentinel{};
  sentinel.proposal_digest = UINT64_C(0x7788);
  const auto original = sentinel;
  const auto receipt =
      f0::run_d4_rigid_contact_tick_proposal_f0_v1(hostile, sentinel);
  expect(receipt.status ==
             f0::D4RigidContactTickProposalF0StatusV1::UnsupportedSweptStartInsideCcd &&
             std::memcmp(&sentinel, &original, sizeof(sentinel)) == 0,
         "provably separated sphere corner inside swept AABB cannot publish false negative");
  expect(f0::verify_d4_rigid_contact_tick_work_receipt_f0_v1(hostile, receipt),
         "analytic hostile rejection receipt reconstructs exactly");
}

void test_actual_rejected_work_and_cancellation_receipts() {
  const auto input = make_input();
  f0::D4RigidContactTickProposalF0V1 sentinel{};

  auto deadline = input;
  deadline.execution.work_unit_deadline = 1;
  const auto deadline_receipt =
      f0::run_d4_rigid_contact_tick_proposal_f0_v1(deadline, sentinel);
  expect(deadline_receipt.status ==
             f0::D4RigidContactTickProposalF0StatusV1::WorkUnitDeadlineExceeded &&
             deadline_receipt.work_units_used == 1U,
         "deadline rejection charges the work unit actually consumed");
  expect(f0::verify_d4_rigid_contact_tick_work_receipt_f0_v1(
             deadline, deadline_receipt),
         "deadline receipt reconstructs exactly");

  auto broadphase_cancel = input;
  broadphase_cancel.execution.cancel_before_phase =
      solver::SolverPhaseV1::Broadphase;
  const auto broadphase_receipt =
      f0::run_d4_rigid_contact_tick_proposal_f0_v1(broadphase_cancel, sentinel);
  expect(broadphase_receipt.status ==
             f0::D4RigidContactTickProposalF0StatusV1::Cancelled &&
             broadphase_receipt.work_units_used == 0U &&
             broadphase_receipt.cancellation_phase ==
                 static_cast<std::uint8_t>(solver::SolverPhaseV1::Broadphase),
         "pre-broadphase cancellation records zero consumed solver work");

  auto integration_cancel = input;
  integration_cancel.execution.cancel_before_phase =
      solver::SolverPhaseV1::Integration;
  const auto integration_receipt =
      f0::run_d4_rigid_contact_tick_proposal_f0_v1(integration_cancel, sentinel);
  expect(integration_receipt.status ==
             f0::D4RigidContactTickProposalF0StatusV1::Cancelled &&
             integration_receipt.work_units_used == 1U,
         "integration cancellation charges the completed broadphase pair");
  expect(f0::verify_d4_rigid_contact_tick_work_receipt_f0_v1(
             integration_cancel, integration_receipt),
         "cancellation receipt reconstructs every field");

  auto forged = integration_receipt;
  forged.cancellation_requested = 0U;
  forged.reserved[0] = 1U;
  forged.receipt_digest =
      f0::d4_rigid_contact_tick_work_receipt_digest_f0_v1(forged);
  expect(!f0::verify_d4_rigid_contact_tick_work_receipt_f0_v1(
             integration_cancel, forged),
         "self-resealed cancellation/reserved forgery cannot verify");
}

void test_every_ready_receipt_field_is_reconstructed() {
  const auto input = make_input();
  f0::D4RigidContactTickProposalF0V1 proposal{};
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(input, proposal).status ==
             f0::D4RigidContactTickProposalF0StatusV1::Ready,
         "forgery fixture starts ready");

  auto forged_work = proposal;
  forged_work.work.reserved[0] = 1U;
  forged_work.work.cancellation_phase =
      static_cast<std::uint8_t>(solver::SolverPhaseV1::Commit);
  forged_work.work.work_units_used += 1U;
  reseal(forged_work);
  expect(f0::verify_d4_rigid_contact_tick_proposal_f0_v1(
             input, forged_work) != f0::D4RigidContactTickProposalF0StatusV1::Ready,
         "self-resealed Ready work/reserved/cancellation fields reject");

  auto forged_collision = proposal;
  forged_collision.collision.reserved0 = 1U;
  forged_collision.collision.collision_count += 1U;
  forged_collision.collision.material_registry_digest += 1U;
  reseal(forged_collision);
  expect(f0::verify_d4_rigid_contact_tick_proposal_f0_v1(
             input, forged_collision) ==
             f0::D4RigidContactTickProposalF0StatusV1::CollisionWitnessRejected,
         "self-resealed collision/reserved/replay fields reject");

  auto forged_body = proposal;
  ++forged_body.bodies.bodies[0].position_q32[0];
  contracts::seal_body_set_v1(forged_body.bodies);
  forged_body.collision.proposed_body_set_digest =
      forged_body.bodies.canonical_digest;
  reseal(forged_body);
  expect(f0::verify_d4_rigid_contact_tick_proposal_f0_v1(
             input, forged_body) != f0::D4RigidContactTickProposalF0StatusV1::Ready,
         "full expected body value comparison defeats FNV self-reseal forgery");
}

void test_worker_hints_do_not_change_proposal() {
  const auto input = make_input();
  f0::D4RigidContactTickProposalF0V1 forward{};
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(input, forward).status ==
             f0::D4RigidContactTickProposalF0StatusV1::Ready,
         "forward proposal succeeds");
  auto variant_input = input;
  variant_input.execution.simulated_worker_lanes = 8;
  variant_input.execution.reverse_worker_visit = true;
  variant_input.available_stack_bytes *= 2U;
  f0::D4RigidContactTickProposalF0V1 variant{};
  expect(f0::run_d4_rigid_contact_tick_proposal_f0_v1(
             variant_input, variant).status ==
             f0::D4RigidContactTickProposalF0StatusV1::Ready &&
             variant.proposal_digest == forward.proposal_digest,
         "worker hints and excess hardware stack cannot alter canonical proposal");
}

}  // namespace

int main() {
  test_delegated_ready_proposal_and_replay_pins();
  test_atomic_heads_mapping_tick_and_stack_rejections();
  test_analytic_swept_start_inside_hostile_fails_closed();
  test_actual_rejected_work_and_cancellation_receipts();
  test_every_ready_receipt_field_is_reconstructed();
  test_worker_hints_do_not_change_proposal();
  return 0;
}
