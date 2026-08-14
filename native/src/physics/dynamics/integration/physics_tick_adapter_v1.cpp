#include "physics/dynamics/integration/physics_tick_adapter_v1.hpp"

#include <algorithm>

namespace latticewake::physics::dynamics::integration {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct Encoder final {
  std::uint64_t hash = kFnvOffset;
  void byte(std::uint8_t value) noexcept { hash = (hash ^ value) * kFnvPrime; }
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t index = 0; index < 4; ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t index = 0; index < 8; ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
};

void encode_work_without_digest(Encoder& encoder,
                                const PhysicsTickWorkReceiptV1& value) noexcept {
  encoder.byte(static_cast<std::uint8_t>(value.status));
  for (const auto byte : value.reserved) encoder.byte(byte);
  encoder.u32(value.adapter_version);
  encoder.u32(value.work_unit_deadline);
  encoder.u32(value.work_units_used);
  encoder.byte(value.cancellation_requested);
  for (const auto byte : value.reserved1) encoder.byte(byte);
  encoder.u64(value.fixed_tick);
  encoder.u64(value.source_state_head);
  encoder.u64(value.source_configuration_head);
  encoder.u64(value.source_law_head);
  encoder.u64(value.mapping_digest);
  encoder.u64(value.admission_receipt_digest);
  encoder.u64(value.solver_receipt_digest);
}

void encode_witness_without_digest(Encoder& encoder,
                                   const PhysicsSaveReplayWitnessV1& value) noexcept {
  encoder.u32(value.version);
  encoder.u32(value.reserved0);
  encoder.u64(value.fixed_tick);
  encoder.u64(value.source_state_head);
  encoder.u64(value.source_configuration_head);
  encoder.u64(value.source_law_head);
  encoder.u64(value.mapping_digest);
  encoder.u64(value.input_body_set_digest);
  encoder.u64(value.input_material_set_digest);
  encoder.u64(value.input_contact_set_digest);
  encoder.u64(value.admission_receipt_digest);
  encoder.u64(value.solver_receipt_digest);
  encoder.u64(value.proposed_body_set_digest);
  encoder.u64(value.proposed_contact_set_digest);
}

bool execution_reserved_zero(const solver::SolverExecutionV1& execution) noexcept {
  return execution.reserved[0] == 0U;
}

bool valid_execution(const solver::SolverExecutionV1& execution) noexcept {
  return execution_reserved_zero(execution) && execution.simulated_worker_lanes != 0U &&
         execution.work_unit_deadline != 0U &&
         execution.work_unit_deadline <= solver::kMaximumSolverWorkUnitsV1;
}

PhysicsTickWorkReceiptV1 terminal_receipt(
    const PhysicsTickBoundaryInputV1& input,
    PhysicsTickAdapterStatusV1 status, std::uint64_t mapping_digest = 0,
    std::uint64_t admission_digest = 0, std::uint64_t solver_digest = 0,
    std::uint32_t work_units = 0) noexcept {
  PhysicsTickWorkReceiptV1 receipt{};
  receipt.status = status;
  receipt.adapter_version = kPhysicsTickAdapterVersionV1;
  receipt.work_unit_deadline = input.execution.work_unit_deadline;
  receipt.work_units_used = work_units;
  receipt.cancellation_requested =
      input.execution.cancel_before_phase == solver::SolverPhaseV1::None ? 0U : 1U;
  receipt.fixed_tick = input.fixed_tick;
  receipt.source_state_head = input.source_state_head;
  receipt.source_configuration_head = input.source_configuration_head;
  receipt.source_law_head = input.source_law_head;
  receipt.mapping_digest = mapping_digest;
  receipt.admission_receipt_digest = admission_digest;
  receipt.solver_receipt_digest = solver_digest;
  receipt.receipt_digest = physics_tick_work_receipt_digest_v1(receipt);
  return receipt;
}

PhysicsTickAdapterStatusV1 validate_boundary(const PhysicsTickBoundaryInputV1& input) noexcept {
  if (input.version != kPhysicsTickAdapterVersionV1)
    return PhysicsTickAdapterStatusV1::UnsupportedContractVersion;
  if (input.reserved0 != 0U || !valid_execution(input.execution))
    return PhysicsTickAdapterStatusV1::ReservedNonZero;
  if (input.source_state_head == 0U || input.active_state_head == 0U ||
      input.source_configuration_head == 0U || input.active_configuration_head == 0U ||
      input.source_law_head == 0U || input.active_law_head == 0U)
    return PhysicsTickAdapterStatusV1::InvalidHead;
  if (input.source_state_head != input.active_state_head)
    return PhysicsTickAdapterStatusV1::StaleStateHead;
  if (input.source_configuration_head != input.active_configuration_head)
    return PhysicsTickAdapterStatusV1::StaleConfigurationHead;
  if (input.source_law_head != input.active_law_head ||
      input.law.law_head != input.source_law_head ||
      input.application.active_law_head != input.source_law_head)
    return PhysicsTickAdapterStatusV1::StaleLawHead;
  if (input.actor_count > kMaximumCanonicalActorBodiesV1 ||
      input.body_count > kMaximumCanonicalActorBodiesV1)
    return PhysicsTickAdapterStatusV1::CapacityExceeded;
  return PhysicsTickAdapterStatusV1::Ready;
}

PhysicsTickAdapterStatusV1 map_bodies(
    const PhysicsTickBoundaryInputV1& input, contracts::BodySetV1& mapped,
    std::uint64_t& mapping_digest) noexcept {
  if (input.actor_count != input.body_count)
    return PhysicsTickAdapterStatusV1::PartialMapping;
  std::array<CanonicalActorBodyLinkV1, kMaximumCanonicalActorBodiesV1> links{};
  for (std::size_t actor_index = 0; actor_index < input.actor_count; ++actor_index) {
    const auto& link = input.actors[actor_index];
    if (link.actor_id == 0U || link.body_id == 0U || link.stable_order_key == 0U)
      return PhysicsTickAdapterStatusV1::PartialMapping;
    for (std::size_t prior = 0; prior < actor_index; ++prior) {
      if (input.actors[prior].actor_id == link.actor_id)
        return PhysicsTickAdapterStatusV1::DuplicateActorIdentity;
      if (input.actors[prior].body_id == link.body_id)
        return PhysicsTickAdapterStatusV1::ActorBodyAliasing;
    }
    links[actor_index] = link;
  }
  std::sort(links.begin(), links.begin() + input.actor_count,
            [](const CanonicalActorBodyLinkV1& left,
               const CanonicalActorBodyLinkV1& right) {
              return left.actor_id < right.actor_id;
            });

  mapped.body_count = input.body_count;
  for (std::size_t body_index = 0; body_index < input.body_count; ++body_index) {
    const auto& body = input.bodies[body_index];
    if (body.body_id == 0U || body.stable_order_key == 0U)
      return PhysicsTickAdapterStatusV1::PartialMapping;
    for (std::size_t prior = 0; prior < body_index; ++prior)
      if (input.bodies[prior].body_id == body.body_id ||
          input.bodies[prior].stable_order_key == body.stable_order_key)
        return PhysicsTickAdapterStatusV1::DuplicateBodyIdentity;
    bool found = false;
    for (std::size_t link_index = 0; link_index < input.actor_count; ++link_index) {
      if (links[link_index].body_id == body.body_id) {
        if (links[link_index].stable_order_key != body.stable_order_key)
          return PhysicsTickAdapterStatusV1::PartialMapping;
        found = true;
        break;
      }
    }
    if (!found) return PhysicsTickAdapterStatusV1::PartialMapping;
    mapped.bodies[body_index] = body;
  }
  std::sort(mapped.bodies.begin(), mapped.bodies.begin() + mapped.body_count,
            [](const contracts::BodyStateV1& left,
               const contracts::BodyStateV1& right) {
              return left.stable_order_key < right.stable_order_key;
            });
  contracts::seal_body_set_v1(mapped);

  Encoder encoder{};
  for (std::size_t index = 0; index < input.actor_count; ++index) {
    encoder.u64(links[index].actor_id);
    encoder.u64(links[index].body_id);
    encoder.u64(links[index].stable_order_key);
  }
  mapping_digest = encoder.hash;
  return PhysicsTickAdapterStatusV1::Ready;
}

PhysicsTickAdapterStatusV1 from_solver_status(solver::SolverStatusV1 status) noexcept {
  switch (status) {
    case solver::SolverStatusV1::Cancelled:
      return PhysicsTickAdapterStatusV1::Cancelled;
    case solver::SolverStatusV1::WorkUnitDeadlineExceeded:
      return PhysicsTickAdapterStatusV1::WorkUnitDeadlineExceeded;
    case solver::SolverStatusV1::FixedPointOverflow:
      return PhysicsTickAdapterStatusV1::FixedPointOverflow;
    default:
      return PhysicsTickAdapterStatusV1::SolverRejected;
  }
}

}  // namespace

std::uint64_t physics_tick_work_receipt_digest_v1(
    const PhysicsTickWorkReceiptV1& receipt) noexcept {
  Encoder encoder{};
  encode_work_without_digest(encoder, receipt);
  return encoder.hash;
}

std::uint64_t physics_save_replay_witness_digest_v1(
    const PhysicsSaveReplayWitnessV1& witness) noexcept {
  Encoder encoder{};
  encode_witness_without_digest(encoder, witness);
  return encoder.hash;
}

std::uint64_t physics_tick_proposal_digest_v1(
    const PhysicsTickProposedCommitV1& proposal) noexcept {
  Encoder encoder{};
  encoder.u32(proposal.version);
  encoder.u32(proposal.reserved0);
  encoder.u64(proposal.bodies.canonical_digest);
  encoder.u64(proposal.contacts.canonical_digest);
  encoder.u64(proposal.work.receipt_digest);
  encoder.u64(proposal.save_replay.witness_digest);
  return encoder.hash;
}

PhysicsTickAdapterStatusV1 validate_solver_output_v1(
    const contracts::DynamicsLawV1& law,
    const contracts::DynamicsAdmissionReceiptV1& admission,
    const contracts::BodySetV1& bodies,
    const contracts::MaterialSetV1& materials,
    const contracts::ContactSetV1& contacts,
    const solver::SolverOutputV1& output) noexcept {
  const auto& receipt = output.receipt;
  if (receipt.status != solver::SolverStatusV1::Ready || receipt.solver_version !=
          solver::kD4RigidContactSolverVersionV1 ||
      receipt.dimension != solver::kD4SolverDimensionV1 || receipt.reserved0 != 0U ||
      receipt.reserved1 != 0U || receipt.receipt_digest !=
          solver::solver_receipt_digest_v1(receipt) || receipt.law_digest != law.canonical_digest ||
      receipt.admission_receipt_digest != admission.receipt_digest ||
      receipt.input_body_set_digest != bodies.canonical_digest ||
      receipt.input_material_set_digest != materials.canonical_digest ||
      receipt.input_contact_set_digest != contacts.canonical_digest ||
      receipt.output_body_set_digest != output.bodies.canonical_digest ||
      receipt.output_contact_set_digest != output.contacts.canonical_digest ||
      receipt.substeps != law.substeps || receipt.solver_iterations != law.solver_iterations ||
      contracts::canonical_body_set_size_v1(output.bodies) != output.bodies.canonical_size ||
      contracts::canonical_body_set_digest_v1(output.bodies) != output.bodies.canonical_digest ||
      contracts::canonical_contact_set_size_v1(output.contacts) != output.contacts.canonical_size ||
      contracts::canonical_contact_set_digest_v1(output.contacts) != output.contacts.canonical_digest)
    return PhysicsTickAdapterStatusV1::SolverOutputRejected;
  // The D4 scalar solver is the E1 reference.  Re-running it with its fixed
  // canonical execution policy prevents a self-consistent but invented output
  // receipt from becoming a proposed Simulation commit. Worker hints are
  // intentionally absent from this parity check because they are advisory.
  solver::SolverOutputV1 reference{};
  if (solver::solve_d4_rigid_contacts_v1(law, bodies, materials, contacts,
                                         admission, {}, reference) !=
          solver::SolverStatusV1::Ready ||
      reference.bodies.canonical_digest != output.bodies.canonical_digest ||
      reference.contacts.canonical_digest != output.contacts.canonical_digest ||
      reference.receipt.receipt_digest != receipt.receipt_digest)
    return PhysicsTickAdapterStatusV1::SolverOutputRejected;
  return PhysicsTickAdapterStatusV1::Ready;
}

PhysicsTickWorkReceiptV1 run_physics_tick_adapter_v1(
    const PhysicsTickBoundaryInputV1& input,
    PhysicsTickProposedCommitV1& output) noexcept {
  const auto boundary_status = validate_boundary(input);
  if (boundary_status != PhysicsTickAdapterStatusV1::Ready)
    return terminal_receipt(input, boundary_status);

  contracts::BodySetV1 bodies{};
  std::uint64_t mapping_digest = 0;
  const auto mapping_status = map_bodies(input, bodies, mapping_digest);
  if (mapping_status != PhysicsTickAdapterStatusV1::Ready)
    return terminal_receipt(input, mapping_status, mapping_digest);

  const auto law_receipt = contracts::validate_law_v1(input.law, input.application);
  if (law_receipt.status != contracts::DynamicsStatusV1::Ready)
    return terminal_receipt(input, PhysicsTickAdapterStatusV1::DynamicsAdmissionRejected,
                            mapping_digest);
  contracts::DynamicsAdmissionReceiptV1 admission{};
  if (contracts::admit_dynamics_state_v1(input.law, input.application, law_receipt,
                                         bodies, input.materials,
                                         input.admitted_contacts, false,
                                         admission) != contracts::DynamicsStatusV1::Ready)
    return terminal_receipt(input, PhysicsTickAdapterStatusV1::DynamicsAdmissionRejected,
                            mapping_digest);

  solver::SolverOutputV1 solver_output{};
  const auto solver_status = solver::solve_d4_rigid_contacts_v1(
      input.law, bodies, input.materials, input.admitted_contacts, admission,
      input.execution, solver_output);
  if (solver_status != solver::SolverStatusV1::Ready)
    return terminal_receipt(input, from_solver_status(solver_status), mapping_digest,
                            admission.receipt_digest);
  const auto output_status = validate_solver_output_v1(
      input.law, admission, bodies, input.materials, input.admitted_contacts,
      solver_output);
  if (output_status != PhysicsTickAdapterStatusV1::Ready)
    return terminal_receipt(input, output_status, mapping_digest,
                            admission.receipt_digest, solver_output.receipt.receipt_digest);

  PhysicsTickProposedCommitV1 candidate{};
  candidate.bodies = solver_output.bodies;
  candidate.contacts = solver_output.contacts;
  candidate.work = terminal_receipt(
      input, PhysicsTickAdapterStatusV1::Ready, mapping_digest,
      admission.receipt_digest, solver_output.receipt.receipt_digest,
      solver_output.receipt.total_work_units);
  candidate.save_replay = {
      .fixed_tick = input.fixed_tick,
      .source_state_head = input.source_state_head,
      .source_configuration_head = input.source_configuration_head,
      .source_law_head = input.source_law_head,
      .mapping_digest = mapping_digest,
      .input_body_set_digest = bodies.canonical_digest,
      .input_material_set_digest = input.materials.canonical_digest,
      .input_contact_set_digest = input.admitted_contacts.canonical_digest,
      .admission_receipt_digest = admission.receipt_digest,
      .solver_receipt_digest = solver_output.receipt.receipt_digest,
      .proposed_body_set_digest = candidate.bodies.canonical_digest,
      .proposed_contact_set_digest = candidate.contacts.canonical_digest,
  };
  candidate.save_replay.witness_digest =
      physics_save_replay_witness_digest_v1(candidate.save_replay);
  candidate.proposal_digest = physics_tick_proposal_digest_v1(candidate);
  output = candidate;
  return candidate.work;
}

}  // namespace latticewake::physics::dynamics::integration
