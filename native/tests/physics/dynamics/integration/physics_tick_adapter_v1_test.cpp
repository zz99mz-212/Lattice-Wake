#include "physics/dynamics/integration/physics_tick_adapter_v1.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>

namespace contract = latticewake::physics::dynamics::contracts;
namespace integration = latticewake::physics::dynamics::integration;
namespace solver = latticewake::physics::dynamics::solver;

namespace {

constexpr std::int64_t kOne = contract::kFixedPointOneV1;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

contract::DynamicsLawV1 make_law() {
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
  law.dimension = 4;
  law.operational_axis_mask = 0x0fU;
  law.substeps = 3;
  law.solver_iterations = 3;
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
  law.metric.dimension = 4;
  for (std::size_t axis = 0; axis < 4; ++axis) law.metric.diagonal_q32[axis] = kOne;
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

contract::BodyStateV1 make_body(const contract::DynamicsLawV1& law,
                                std::uint64_t body_id,
                                std::uint64_t order_key) {
  contract::BodyStateV1 body{};
  body.body_id = body_id;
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
  body.mass_q32 = kOne;
  body.inverse_mass_q32 = kOne;
  body.shape.kind = contract::ShapeKindV1::Hypersphere;
  body.shape.dimension = law.dimension;
  body.shape.length_unit_id = law.length_unit_id;
  body.shape.radius_q32 = kOne;
  body.orientation.dimension = law.dimension;
  for (std::size_t axis = 0; axis < law.dimension; ++axis)
    body.orientation.frame_q32[axis * contract::kMaximumAxesV1 + axis] = kOne;
  return body;
}

contract::MaterialSetV1 make_materials(const contract::DynamicsLawV1& law) {
  contract::MaterialSetV1 materials{};
  materials.material_count = 1;
  materials.materials[0] = {.material_id = 1,
                             .law_head = law.law_head,
                             .stable_order_key = 1,
                             .friction_q32 = kOne / 2,
                             .restitution_q32 = kOne};
  contract::seal_material_set_v1(materials);
  return materials;
}

integration::PhysicsTickBoundaryInputV1 make_input() {
  integration::PhysicsTickBoundaryInputV1 input{};
  input.fixed_tick = 44;
  input.source_state_head = 10001;
  input.active_state_head = input.source_state_head;
  input.source_configuration_head = 10002;
  input.active_configuration_head = input.source_configuration_head;
  input.law = make_law();
  input.source_law_head = input.law.law_head;
  input.active_law_head = input.law.law_head;
  input.application = {.universe_id = input.law.universe_id,
                       .world_id = input.law.world_id,
                       .axis_schema_digest = input.law.axis_schema_digest,
                       .coordinate_head = input.law.coordinate_head,
                       .reference_frame_id = input.law.reference_frame_id,
                       .metric_head = input.law.metric.metric_head,
                       .active_law_head = input.law.law_head};
  input.actor_count = 2;
  input.body_count = 2;
  input.actors[0] = {.actor_id = 9002, .body_id = 12, .stable_order_key = 2};
  input.actors[1] = {.actor_id = 9001, .body_id = 11, .stable_order_key = 1};
  input.bodies[0] = make_body(input.law, 12, 2);
  input.bodies[0].position_q32[0] = 8 * kOne;
  input.bodies[1] = make_body(input.law, 11, 1);
  input.bodies[1].position_q32[0] = -8 * kOne;
  input.materials = make_materials(input.law);
  contract::seal_contact_set_v1(input.admitted_contacts);
  return input;
}

contract::BodySetV1 mapped_bodies(const integration::PhysicsTickBoundaryInputV1& input) {
  contract::BodySetV1 bodies{};
  bodies.body_count = input.body_count;
  for (std::size_t index = 0; index < input.body_count; ++index)
    bodies.bodies[index] = input.bodies[index];
  std::sort(bodies.bodies.begin(), bodies.bodies.begin() + bodies.body_count,
            [](const contract::BodyStateV1& left, const contract::BodyStateV1& right) {
              return left.stable_order_key < right.stable_order_key;
            });
  contract::seal_body_set_v1(bodies);
  return bodies;
}

contract::DynamicsAdmissionReceiptV1 admit(
    const integration::PhysicsTickBoundaryInputV1& input,
    const contract::BodySetV1& bodies) {
  const auto validation = contract::validate_law_v1(input.law, input.application);
  contract::DynamicsAdmissionReceiptV1 admission{};
  expect(contract::admit_dynamics_state_v1(input.law, input.application, validation,
                                            bodies, input.materials,
                                            input.admitted_contacts, false,
                                            admission) == contract::DynamicsStatusV1::Ready,
         "fixture dynamics admission must succeed");
  return admission;
}

void test_proposal_is_atomic_and_witnessed() {
  const auto input = make_input();
  integration::PhysicsTickProposedCommitV1 proposal{};
  const auto work = integration::run_physics_tick_adapter_v1(input, proposal);
  expect(work.status == integration::PhysicsTickAdapterStatusV1::Ready,
         "valid canonical input produces a proposed commit");
  expect(proposal.work.status == work.status &&
             proposal.work.receipt_digest == work.receipt_digest &&
             proposal.work.receipt_digest ==
             integration::physics_tick_work_receipt_digest_v1(proposal.work),
         "published work receipt is terminal and self-verifying");
  expect(proposal.save_replay.witness_digest ==
             integration::physics_save_replay_witness_digest_v1(proposal.save_replay) &&
             proposal.proposal_digest == integration::physics_tick_proposal_digest_v1(proposal),
         "proposed commit carries sealed save/replay witness fields");
  expect(proposal.bodies.bodies[0].body_id == 11 && proposal.bodies.bodies[1].body_id == 12,
         "adapter maps canonical actor/body records into stable solver order");
  expect(proposal.save_replay.source_state_head == input.source_state_head &&
             proposal.save_replay.source_configuration_head == input.source_configuration_head &&
             proposal.save_replay.source_law_head == input.source_law_head,
         "witness pins the three Simulation commit heads without mutating them");
}

void test_stale_mapping_and_atomic_rejections() {
  const auto input = make_input();
  integration::PhysicsTickProposedCommitV1 sentinel{};
  sentinel.proposal_digest = 0x55aaU;
  const auto original = sentinel;
  auto stale_state = input;
  ++stale_state.active_state_head;
  expect(integration::run_physics_tick_adapter_v1(stale_state, sentinel).status ==
             integration::PhysicsTickAdapterStatusV1::StaleStateHead &&
             std::memcmp(&sentinel, &original, sizeof(sentinel)) == 0,
         "stale state head rejects without proposal publication");
  auto stale_configuration = input;
  ++stale_configuration.active_configuration_head;
  expect(integration::run_physics_tick_adapter_v1(stale_configuration, sentinel).status ==
             integration::PhysicsTickAdapterStatusV1::StaleConfigurationHead,
         "stale configuration head rejects");
  auto stale_law = input;
  ++stale_law.application.active_law_head;
  expect(integration::run_physics_tick_adapter_v1(stale_law, sentinel).status ==
             integration::PhysicsTickAdapterStatusV1::StaleLawHead,
         "stale law head rejects before solver admission");
  auto alias = input;
  alias.actors[1].body_id = alias.actors[0].body_id;
  expect(integration::run_physics_tick_adapter_v1(alias, sentinel).status ==
             integration::PhysicsTickAdapterStatusV1::ActorBodyAliasing,
         "two actors may not alias one body");
  auto partial = input;
  partial.body_count = 1;
  expect(integration::run_physics_tick_adapter_v1(partial, sentinel).status ==
             integration::PhysicsTickAdapterStatusV1::PartialMapping,
         "partial actor/body mapping rejects");
  auto over_capacity = input;
  over_capacity.actor_count = static_cast<std::uint32_t>(
      integration::kMaximumCanonicalActorBodiesV1 + 1U);
  expect(integration::run_physics_tick_adapter_v1(over_capacity, sentinel).status ==
             integration::PhysicsTickAdapterStatusV1::CapacityExceeded,
         "fixed actor/body capacity rejects before indexing bounded arrays");
}

void test_forgery_cancellation_deadline_and_overflow() {
  auto input = make_input();
  const auto bodies = mapped_bodies(input);
  const auto admission = admit(input, bodies);
  solver::SolverOutputV1 output{};
  expect(solver::solve_d4_rigid_contacts_v1(input.law, bodies, input.materials,
                                             input.admitted_contacts, admission,
                                             {}, output) == solver::SolverStatusV1::Ready &&
             integration::validate_solver_output_v1(input.law, admission, bodies,
                                                    input.materials,
                                                    input.admitted_contacts, output) ==
                 integration::PhysicsTickAdapterStatusV1::Ready,
         "unmodified solver output verifies against the admitted request");
  auto forged_receipt = output;
  ++forged_receipt.receipt.law_digest;
  forged_receipt.receipt.receipt_digest =
      solver::solver_receipt_digest_v1(forged_receipt.receipt);
  expect(integration::validate_solver_output_v1(input.law, admission, bodies,
                                                 input.materials,
                                                 input.admitted_contacts,
                                                 forged_receipt) ==
             integration::PhysicsTickAdapterStatusV1::SolverOutputRejected,
         "forged solver receipt rejects even after recomputing its digest");
  auto forged_output = output;
  ++forged_output.bodies.bodies[0].position_q32[0];
  contract::seal_body_set_v1(forged_output.bodies);
  forged_output.receipt.output_body_set_digest = forged_output.bodies.canonical_digest;
  forged_output.receipt.receipt_digest =
      solver::solver_receipt_digest_v1(forged_output.receipt);
  expect(integration::validate_solver_output_v1(input.law, admission, bodies,
                                                 input.materials,
                                                 input.admitted_contacts,
                                                 forged_output) ==
             integration::PhysicsTickAdapterStatusV1::SolverOutputRejected,
         "self-consistent forged solver output fails scalar-reference parity");
  integration::PhysicsTickProposedCommitV1 proposal{};
  input.execution.cancel_before_phase = solver::SolverPhaseV1::Integration;
  const auto cancellation = integration::run_physics_tick_adapter_v1(input, proposal);
  expect(cancellation.status == integration::PhysicsTickAdapterStatusV1::Cancelled &&
             cancellation.cancellation_requested == 1U &&
             cancellation.receipt_digest ==
                 integration::physics_tick_work_receipt_digest_v1(cancellation),
         "cancellation produces a terminal receipt and no commit");
  input = make_input();
  input.execution.work_unit_deadline = 1;
  const auto deadline = integration::run_physics_tick_adapter_v1(input, proposal);
  expect(deadline.status == integration::PhysicsTickAdapterStatusV1::WorkUnitDeadlineExceeded &&
             deadline.work_unit_deadline == 1U &&
             deadline.receipt_digest == integration::physics_tick_work_receipt_digest_v1(deadline),
         "work-unit deadline rejects deterministically");
  input = make_input();
  input.bodies[0].position_q32[0] = std::numeric_limits<std::int64_t>::max() - kOne;
  input.bodies[0].velocity_q32[0] = 120 * kOne;
  expect(integration::run_physics_tick_adapter_v1(input, proposal).status ==
             integration::PhysicsTickAdapterStatusV1::FixedPointOverflow,
         "fixed-point overflow rejects without canonical mutation");
}

void test_order_and_worker_invariance() {
  const auto input = make_input();
  integration::PhysicsTickProposedCommitV1 forward{};
  expect(integration::run_physics_tick_adapter_v1(input, forward).status ==
             integration::PhysicsTickAdapterStatusV1::Ready,
         "forward proposal succeeds");
  auto reordered = input;
  std::swap(reordered.actors[0], reordered.actors[1]);
  std::swap(reordered.bodies[0], reordered.bodies[1]);
  reordered.execution.simulated_worker_lanes = 4;
  reordered.execution.reverse_worker_visit = true;
  integration::PhysicsTickProposedCommitV1 reversed{};
  expect(integration::run_physics_tick_adapter_v1(reordered, reversed).status ==
             integration::PhysicsTickAdapterStatusV1::Ready &&
             reversed.proposal_digest == forward.proposal_digest &&
             reversed.save_replay.witness_digest == forward.save_replay.witness_digest,
         "actor/body input order and advisory worker choices cannot change canonical proposal");
}

}  // namespace

int main() {
  test_proposal_is_atomic_and_witnessed();
  test_stale_mapping_and_atomic_rejections();
  test_forgery_cancellation_deadline_and_overflow();
  test_order_and_worker_invariance();
  return 0;
}
