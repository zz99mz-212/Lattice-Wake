#include "physics/dynamics/integration/f0/v1/d4_rigid_contact_tick_proposal_f0_v1.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>

namespace latticewake::physics::dynamics::integration::f0::v1 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct Encoder final {
  std::uint64_t hash = kFnvOffset;

  void byte(std::uint8_t value) noexcept {
    hash = (hash ^ static_cast<std::uint64_t>(value)) * kFnvPrime;
  }
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t index = 0; index < 4; ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t index = 0; index < 8; ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
  void i64(std::int64_t value) noexcept { u64(static_cast<std::uint64_t>(value)); }
};

bool valid_solver_phase(std::uint8_t phase) noexcept {
  return phase <= static_cast<std::uint8_t>(solver::SolverPhaseV1::Commit);
}

bool valid_execution(const solver::SolverExecutionV1& execution) noexcept {
  return execution.work_unit_deadline != 0U &&
         execution.work_unit_deadline <= kD4RigidContactTickProposalF0MaximumWorkUnitsV1 &&
         execution.simulated_worker_lanes != 0U &&
         execution.simulated_worker_lanes <= 8U && execution.reserved[0] == 0U &&
         valid_solver_phase(static_cast<std::uint8_t>(execution.cancel_before_phase));
}

std::uint64_t magnitude(std::int64_t value) noexcept {
  return value < 0 ? static_cast<std::uint64_t>(-(value + 1)) + 1U
                   : static_cast<std::uint64_t>(value);
}

bool add_positive(std::int64_t left, std::int64_t right,
                  std::int64_t& output) noexcept {
  if (left < 0 || right < 0 ||
      left > std::numeric_limits<std::int64_t>::max() - right)
    return false;
  output = left + right;
  return true;
}

bool subtract_checked(std::int64_t left, std::int64_t right,
                      std::int64_t& output) noexcept {
  if ((right > 0 && left < std::numeric_limits<std::int64_t>::min() + right) ||
      (right < 0 && left > std::numeric_limits<std::int64_t>::max() + right))
    return false;
  output = left - right;
  return true;
}

std::uint64_t actor_body_mapping_digest(
    const D4RigidContactTickInputF0V1& input) noexcept {
  std::array<delegate::CanonicalActorBodyLinkV1,
             kD4RigidContactTickProposalF0MaximumBodiesV1>
      links{};
  const auto count = std::min<std::size_t>(input.actor_count, links.size());
  for (std::size_t index = 0; index < count; ++index)
    links[index] = input.actors[index];
  std::sort(links.begin(), links.begin() + count,
            [](const delegate::CanonicalActorBodyLinkV1& left,
               const delegate::CanonicalActorBodyLinkV1& right) {
              if (left.actor_id != right.actor_id)
                return left.actor_id < right.actor_id;
              if (left.body_id != right.body_id)
                return left.body_id < right.body_id;
              return left.stable_order_key < right.stable_order_key;
            });
  Encoder encoder{};
  for (std::size_t index = 0; index < count; ++index) {
    encoder.u64(links[index].actor_id);
    encoder.u64(links[index].body_id);
    encoder.u64(links[index].stable_order_key);
  }
  return encoder.hash;
}

std::uint64_t input_binding_digest(
    const D4RigidContactTickInputF0V1& input,
    std::uint64_t mapping_digest) noexcept {
  Encoder encoder{};
  encoder.u64(input.fixed_tick);
  encoder.u64(input.source_state_head);
  encoder.u64(input.active_state_head);
  encoder.u64(input.source_configuration_head);
  encoder.u64(input.active_configuration_head);
  encoder.u64(input.source_law_head);
  encoder.u64(input.active_law_head);
  encoder.u64(input.canonical_command_head);
  encoder.u64(input.canonical_command_digest);
  encoder.u64(input.prior_result_head);
  encoder.u64(input.material_registry_head);
  encoder.u64(input.material_registry_digest);
  encoder.u64(input.law.canonical_digest);
  encoder.u64(input.application.universe_id);
  encoder.u64(input.application.world_id);
  encoder.u64(input.application.axis_schema_digest);
  encoder.u64(input.application.coordinate_head);
  encoder.u64(input.application.reference_frame_id);
  encoder.u64(input.application.metric_head);
  encoder.u64(input.application.active_law_head);
  encoder.u64(mapping_digest);
  encoder.u64(input.bodies.canonical_digest);
  encoder.u64(input.materials.canonical_digest);
  encoder.u64(input.admitted_contacts.canonical_digest);
  return encoder.hash;
}

void encode_work_without_digest(Encoder& encoder,
                                const D4RigidContactTickWorkReceiptF0V1& value) noexcept {
  encoder.byte(static_cast<std::uint8_t>(value.status));
  for (const auto byte : value.reserved) encoder.byte(byte);
  encoder.u32(value.adapter_version);
  encoder.u32(value.required_stack_bytes);
  encoder.u32(value.work_unit_deadline);
  encoder.u32(value.work_units_used);
  encoder.byte(value.cancellation_requested);
  encoder.byte(value.cancellation_phase);
  for (const auto byte : value.reserved1) encoder.byte(byte);
  encoder.u64(value.fixed_tick);
  encoder.u64(value.source_state_head);
  encoder.u64(value.source_configuration_head);
  encoder.u64(value.source_law_head);
  encoder.u64(value.canonical_command_head);
  encoder.u64(value.canonical_command_digest);
  encoder.u64(value.prior_result_head);
  encoder.u64(value.material_registry_head);
  encoder.u64(value.material_registry_digest);
  encoder.u64(value.input_binding_digest);
  encoder.u64(value.actor_body_mapping_digest);
  encoder.u64(value.input_body_set_digest);
  encoder.u64(value.input_material_set_digest);
  encoder.u64(value.input_contact_set_digest);
  encoder.u64(value.delegate_work_receipt_digest);
  encoder.u64(value.admission_receipt_digest);
  encoder.u64(value.solver_receipt_digest);
}

void encode_collision_without_digest(
    Encoder& encoder, const D4RigidContactCollisionWitnessF0V1& value) noexcept {
  encoder.u32(value.version);
  encoder.u32(value.reserved0);
  encoder.u32(value.collision_count);
  encoder.u32(value.broadphase_pairs);
  encoder.u32(value.ccd_work_units);
  encoder.u32(value.work_units_used);
  encoder.u64(value.fixed_tick);
  encoder.u64(value.source_state_head);
  encoder.u64(value.source_configuration_head);
  encoder.u64(value.source_law_head);
  encoder.u64(value.canonical_command_head);
  encoder.u64(value.canonical_command_digest);
  encoder.u64(value.prior_result_head);
  encoder.u64(value.material_registry_head);
  encoder.u64(value.material_registry_digest);
  encoder.u64(value.input_binding_digest);
  encoder.u64(value.actor_body_mapping_digest);
  encoder.u64(value.law_digest);
  encoder.u64(value.input_body_set_digest);
  encoder.u64(value.input_material_set_digest);
  encoder.u64(value.input_contact_set_digest);
  encoder.u64(value.proposed_body_set_digest);
  encoder.u64(value.proposed_contact_set_digest);
  encoder.u64(value.delegate_proposal_digest);
  encoder.u64(value.solver_receipt_digest);
  encoder.u64(value.ordered_collision_digest);
  encoder.u64(value.proposed_result_digest);
}

void encode_collision_stream(Encoder& encoder,
                             const contracts::ContactSetV1& contacts) noexcept {
  encoder.u32(contacts.contact_count);
  for (std::size_t index = 0; index < contacts.contact_count; ++index) {
    const auto& contact = contacts.contacts[index];
    encoder.u64(contact.contact_id);
    encoder.u64(contact.stable_order_key);
    encoder.u64(contact.law_head);
    encoder.u64(contact.metric_head);
    encoder.u64(contact.body_a_id);
    encoder.u64(contact.body_b_id);
    encoder.byte(contact.dimension);
    for (const auto value : contact.reserved0) encoder.byte(value);
    encoder.i64(contact.penetration_q32);
    for (const auto value : contact.normal_q32) encoder.i64(value);
    for (const auto value : contact.reserved1) encoder.byte(value);
  }
}

std::uint64_t collision_stream_digest(
    const contracts::ContactSetV1& contacts) noexcept {
  Encoder encoder{};
  encode_collision_stream(encoder, contacts);
  return encoder.hash;
}

std::uint64_t proposed_result_digest(
    const D4RigidContactTickInputF0V1& input,
    const delegate::PhysicsTickProposedCommitV1& delegated) noexcept {
  Encoder encoder{};
  encoder.u64(input.prior_result_head);
  encoder.u64(input.canonical_command_head);
  encoder.u64(input.canonical_command_digest);
  encoder.u64(input.material_registry_head);
  encoder.u64(input.material_registry_digest);
  encoder.u64(delegated.bodies.canonical_digest);
  encoder.u64(delegated.contacts.canonical_digest);
  encoder.u64(delegated.save_replay.witness_digest);
  encoder.u64(delegated.proposal_digest);
  return encoder.hash;
}

void encode_proposal_without_digest(
    Encoder& encoder, const D4RigidContactTickProposalF0V1& proposal) noexcept {
  encoder.u32(proposal.version);
  encoder.u32(proposal.reserved0);
  encoder.u64(proposal.bodies.canonical_digest);
  encoder.u64(proposal.contacts.canonical_digest);
  encoder.u64(proposal.work.receipt_digest);
  encoder.u64(proposal.collision.witness_digest);
}

delegate::PhysicsTickBoundaryInputV1 make_delegate_input(
    const D4RigidContactTickInputF0V1& input) noexcept {
  delegate::PhysicsTickBoundaryInputV1 delegated{};
  delegated.fixed_tick = input.fixed_tick;
  delegated.source_state_head = input.source_state_head;
  delegated.active_state_head = input.active_state_head;
  delegated.source_configuration_head = input.source_configuration_head;
  delegated.active_configuration_head = input.active_configuration_head;
  delegated.source_law_head = input.source_law_head;
  delegated.active_law_head = input.active_law_head;
  delegated.law = input.law;
  delegated.application = input.application;
  delegated.actor_count = input.actor_count;
  delegated.body_count = input.bodies.body_count;
  delegated.actors = input.actors;
  delegated.bodies = input.bodies.bodies;
  delegated.materials = input.materials;
  delegated.admitted_contacts = input.admitted_contacts;
  delegated.execution = input.execution;
  return delegated;
}

D4RigidContactTickProposalF0StatusV1 map_delegate_status(
    delegate::PhysicsTickAdapterStatusV1 status) noexcept {
  switch (status) {
    case delegate::PhysicsTickAdapterStatusV1::Ready:
      return D4RigidContactTickProposalF0StatusV1::Ready;
    case delegate::PhysicsTickAdapterStatusV1::UnsupportedContractVersion:
      return D4RigidContactTickProposalF0StatusV1::UnsupportedContractVersion;
    case delegate::PhysicsTickAdapterStatusV1::ReservedNonZero:
      return D4RigidContactTickProposalF0StatusV1::ReservedNonZero;
    case delegate::PhysicsTickAdapterStatusV1::InvalidHead:
      return D4RigidContactTickProposalF0StatusV1::InvalidHead;
    case delegate::PhysicsTickAdapterStatusV1::StaleStateHead:
      return D4RigidContactTickProposalF0StatusV1::StaleStateHead;
    case delegate::PhysicsTickAdapterStatusV1::StaleConfigurationHead:
      return D4RigidContactTickProposalF0StatusV1::StaleConfigurationHead;
    case delegate::PhysicsTickAdapterStatusV1::StaleLawHead:
      return D4RigidContactTickProposalF0StatusV1::StaleLawHead;
    case delegate::PhysicsTickAdapterStatusV1::CapacityExceeded:
      return D4RigidContactTickProposalF0StatusV1::CapacityExceeded;
    case delegate::PhysicsTickAdapterStatusV1::DuplicateActorIdentity:
    case delegate::PhysicsTickAdapterStatusV1::DuplicateBodyIdentity:
    case delegate::PhysicsTickAdapterStatusV1::ActorBodyAliasing:
    case delegate::PhysicsTickAdapterStatusV1::PartialMapping:
      return D4RigidContactTickProposalF0StatusV1::InvalidActorBodyMapping;
    case delegate::PhysicsTickAdapterStatusV1::DynamicsAdmissionRejected:
      return D4RigidContactTickProposalF0StatusV1::DynamicsAdmissionRejected;
    case delegate::PhysicsTickAdapterStatusV1::SolverRejected:
      return D4RigidContactTickProposalF0StatusV1::SolverRejected;
    case delegate::PhysicsTickAdapterStatusV1::SolverOutputRejected:
      return D4RigidContactTickProposalF0StatusV1::SolverOutputRejected;
    case delegate::PhysicsTickAdapterStatusV1::Cancelled:
      return D4RigidContactTickProposalF0StatusV1::Cancelled;
    case delegate::PhysicsTickAdapterStatusV1::WorkUnitDeadlineExceeded:
      return D4RigidContactTickProposalF0StatusV1::WorkUnitDeadlineExceeded;
    case delegate::PhysicsTickAdapterStatusV1::FixedPointOverflow:
      return D4RigidContactTickProposalF0StatusV1::FixedPointOverflow;
  }
  return D4RigidContactTickProposalF0StatusV1::SolverRejected;
}

D4RigidContactTickProposalF0StatusV1 validate_boundary(
    const D4RigidContactTickInputF0V1& input) noexcept {
  if (input.version != kD4RigidContactTickProposalF0VersionV1)
    return D4RigidContactTickProposalF0StatusV1::UnsupportedContractVersion;
  if (input.reserved0 != 0U)
    return D4RigidContactTickProposalF0StatusV1::ReservedNonZero;
  if (input.fixed_tick == 0U)
    return D4RigidContactTickProposalF0StatusV1::InvalidTick;
  if (!valid_execution(input.execution))
    return D4RigidContactTickProposalF0StatusV1::InvalidExecution;
  if (input.available_stack_bytes <
      kD4RigidContactTickProposalF0RequiredStackBytesV1)
    return D4RigidContactTickProposalF0StatusV1::InsufficientStackBudget;
  if (input.source_state_head == 0U || input.active_state_head == 0U ||
      input.source_configuration_head == 0U || input.active_configuration_head == 0U ||
      input.source_law_head == 0U || input.active_law_head == 0U)
    return D4RigidContactTickProposalF0StatusV1::InvalidHead;
  if (input.source_state_head != input.active_state_head)
    return D4RigidContactTickProposalF0StatusV1::StaleStateHead;
  if (input.source_configuration_head != input.active_configuration_head)
    return D4RigidContactTickProposalF0StatusV1::StaleConfigurationHead;
  if (input.source_law_head != input.active_law_head ||
      input.law.law_head != input.source_law_head ||
      input.application.active_law_head != input.source_law_head)
    return D4RigidContactTickProposalF0StatusV1::StaleLawHead;
  if (input.canonical_command_head == 0U ||
      input.canonical_command_digest == 0U || input.prior_result_head == 0U ||
      input.material_registry_head == 0U ||
      input.material_registry_digest == 0U)
    return D4RigidContactTickProposalF0StatusV1::InvalidReplayPin;
  if (input.actor_count > kD4RigidContactTickProposalF0MaximumBodiesV1 ||
      input.bodies.body_count > kD4RigidContactTickProposalF0MaximumBodiesV1 ||
      input.materials.material_count > contracts::kMaximumMaterialsV1 ||
      input.admitted_contacts.contact_count > kD4RigidContactTickProposalF0MaximumContactsV1)
    return D4RigidContactTickProposalF0StatusV1::CapacityExceeded;
  for (std::size_t index = input.actor_count; index < input.actors.size(); ++index)
    if (input.actors[index].actor_id != 0U || input.actors[index].body_id != 0U ||
        input.actors[index].stable_order_key != 0U)
      return D4RigidContactTickProposalF0StatusV1::ReservedNonZero;
  return D4RigidContactTickProposalF0StatusV1::Ready;
}

// The shared solver currently suppresses swept tests when two hyperspheres
// start inside their Minkowski AABB even if they are provably outside the
// hypersphere and moving. F0 cannot change that shared law. This analytic
// sufficient-condition guard converts the hostile into a fail-closed proposal
// rejection instead of publishing a false-negative collision result.
bool has_swept_start_inside_hostile(
    const D4RigidContactTickInputF0V1& input) noexcept {
  const auto count = static_cast<std::size_t>(input.bodies.body_count);
  for (std::size_t a_index = 0; a_index < count; ++a_index) {
    const auto& a = input.bodies.bodies[a_index];
    if (a.shape.kind != contracts::ShapeKindV1::Hypersphere)
      continue;
    for (std::size_t b_index = a_index + 1; b_index < count; ++b_index) {
      const auto& b = input.bodies.bodies[b_index];
      if (b.shape.kind != contracts::ShapeKindV1::Hypersphere)
        continue;
      std::int64_t radii = 0;
      if (!add_positive(a.shape.radius_q32, b.shape.radius_q32, radii))
        continue;
      const auto radii_magnitude = static_cast<std::uint64_t>(radii);
      const auto outside_component_threshold =
          radii_magnitude - radii_magnitude / 4U;
      std::uint32_t outside_components = 0;
      bool inside_aabb = true;
      bool relative_motion = false;
      bool moving_closer = false;
      for (std::size_t axis = 0;
           axis < kD4RigidContactTickProposalF0DimensionV1; ++axis) {
        std::int64_t delta = 0;
        std::int64_t relative_velocity = 0;
        if (!subtract_checked(b.position_q32[axis], a.position_q32[axis],
                              delta) ||
            !subtract_checked(b.velocity_q32[axis], a.velocity_q32[axis],
                              relative_velocity)) {
          inside_aabb = false;
          break;
        }
        const auto distance = magnitude(delta);
        inside_aabb = inside_aabb && distance <= radii_magnitude;
        if (distance > outside_component_threshold)
          ++outside_components;
        if (relative_velocity != 0) {
          relative_motion = true;
          moving_closer = moving_closer ||
                          (delta > 0 && relative_velocity < 0) ||
                          (delta < 0 && relative_velocity > 0);
        }
        relative_motion = relative_motion || a.force_q32[axis] != 0 ||
                          b.force_q32[axis] != 0;
      }
      // Two components greater than 3R/4 prove squared distance > R^2
      // without overflow-prone multiplication.
      if (inside_aabb && outside_components >= 2U && relative_motion &&
          moving_closer)
        return true;
    }
  }
  return false;
}

std::uint32_t charged_rejected_work(
    const delegate::PhysicsTickBoundaryInputV1& delegated_input,
    const delegate::PhysicsTickWorkReceiptV1& delegated_receipt) noexcept {
  if (delegated_receipt.status == delegate::PhysicsTickAdapterStatusV1::Ready)
    return delegated_receipt.work_units_used;
  if (delegated_receipt.status ==
      delegate::PhysicsTickAdapterStatusV1::WorkUnitDeadlineExceeded)
    return delegated_input.execution.work_unit_deadline;
  if (delegated_receipt.status != delegate::PhysicsTickAdapterStatusV1::Cancelled)
    return delegated_receipt.work_units_used;
  const auto phase = delegated_input.execution.cancel_before_phase;
  if (phase == solver::SolverPhaseV1::Admission ||
      phase == solver::SolverPhaseV1::Broadphase)
    return 0U;

  // The delegated solver exposes no rejection receipt. Find the minimum
  // deterministic work budget that reaches the same cancellation phase. Each
  // current solver WorkCounter charge is exactly one unit, so the threshold is
  // the work completed before cancellation (with a conservative one-unit
  // charge for the API's unrepresentable zero/one threshold).
  auto low = UINT32_C(1);
  auto high = delegated_input.execution.work_unit_deadline;
  while (low < high) {
    const auto middle = low + (high - low) / 2U;
    auto probe_input = delegated_input;
    probe_input.execution.work_unit_deadline = middle;
    delegate::PhysicsTickProposedCommitV1 probe_output{};
    const auto probe = delegate::run_physics_tick_adapter_v1(probe_input,
                                                              probe_output);
    if (probe.status == delegate::PhysicsTickAdapterStatusV1::Cancelled)
      high = middle;
    else
      low = middle + 1U;
  }
  return low;
}

D4RigidContactTickWorkReceiptF0V1 make_receipt(
    const D4RigidContactTickInputF0V1& input,
    D4RigidContactTickProposalF0StatusV1 status,
    const delegate::PhysicsTickWorkReceiptV1* delegated_receipt = nullptr,
    std::uint32_t charged_work = 0U) noexcept {
  const auto local_mapping_digest = actor_body_mapping_digest(input);
  const auto mapping_digest =
      delegated_receipt != nullptr && delegated_receipt->mapping_digest != 0U
          ? delegated_receipt->mapping_digest
          : local_mapping_digest;
  D4RigidContactTickWorkReceiptF0V1 receipt{};
  receipt.status = status;
  receipt.adapter_version = kD4RigidContactTickProposalF0VersionV1;
  receipt.required_stack_bytes =
      kD4RigidContactTickProposalF0RequiredStackBytesV1;
  receipt.work_unit_deadline = input.execution.work_unit_deadline;
  receipt.work_units_used = charged_work;
  receipt.cancellation_requested =
      input.execution.cancel_before_phase == solver::SolverPhaseV1::None ? 0U : 1U;
  receipt.cancellation_phase =
      static_cast<std::uint8_t>(input.execution.cancel_before_phase);
  receipt.fixed_tick = input.fixed_tick;
  receipt.source_state_head = input.source_state_head;
  receipt.source_configuration_head = input.source_configuration_head;
  receipt.source_law_head = input.source_law_head;
  receipt.canonical_command_head = input.canonical_command_head;
  receipt.canonical_command_digest = input.canonical_command_digest;
  receipt.prior_result_head = input.prior_result_head;
  receipt.material_registry_head = input.material_registry_head;
  receipt.material_registry_digest = input.material_registry_digest;
  receipt.actor_body_mapping_digest = mapping_digest;
  receipt.input_binding_digest = input_binding_digest(input, mapping_digest);
  receipt.input_body_set_digest = input.bodies.canonical_digest;
  receipt.input_material_set_digest = input.materials.canonical_digest;
  receipt.input_contact_set_digest = input.admitted_contacts.canonical_digest;
  if (delegated_receipt != nullptr) {
    receipt.delegate_work_receipt_digest =
        delegate::physics_tick_work_receipt_digest_v1(*delegated_receipt);
    receipt.admission_receipt_digest =
        delegated_receipt->admission_receipt_digest;
    receipt.solver_receipt_digest = delegated_receipt->solver_receipt_digest;
  }
  receipt.receipt_digest =
      d4_rigid_contact_tick_work_receipt_digest_f0_v1(receipt);
  return receipt;
}

bool work_equal(const D4RigidContactTickWorkReceiptF0V1& left,
                const D4RigidContactTickWorkReceiptF0V1& right) noexcept {
  return left.status == right.status && left.reserved == right.reserved &&
         left.adapter_version == right.adapter_version &&
         left.required_stack_bytes == right.required_stack_bytes &&
         left.work_unit_deadline == right.work_unit_deadline &&
         left.work_units_used == right.work_units_used &&
         left.cancellation_requested == right.cancellation_requested &&
         left.cancellation_phase == right.cancellation_phase &&
         left.reserved1 == right.reserved1 && left.fixed_tick == right.fixed_tick &&
         left.source_state_head == right.source_state_head &&
         left.source_configuration_head == right.source_configuration_head &&
         left.source_law_head == right.source_law_head &&
         left.canonical_command_head == right.canonical_command_head &&
         left.canonical_command_digest == right.canonical_command_digest &&
         left.prior_result_head == right.prior_result_head &&
         left.material_registry_head == right.material_registry_head &&
         left.material_registry_digest == right.material_registry_digest &&
         left.input_binding_digest == right.input_binding_digest &&
         left.actor_body_mapping_digest == right.actor_body_mapping_digest &&
         left.input_body_set_digest == right.input_body_set_digest &&
         left.input_material_set_digest == right.input_material_set_digest &&
         left.input_contact_set_digest == right.input_contact_set_digest &&
         left.delegate_work_receipt_digest == right.delegate_work_receipt_digest &&
         left.admission_receipt_digest == right.admission_receipt_digest &&
         left.solver_receipt_digest == right.solver_receipt_digest &&
         left.receipt_digest == right.receipt_digest;
}

bool collision_equal(const D4RigidContactCollisionWitnessF0V1& left,
                     const D4RigidContactCollisionWitnessF0V1& right) noexcept {
  return left.version == right.version && left.reserved0 == right.reserved0 &&
         left.collision_count == right.collision_count &&
         left.broadphase_pairs == right.broadphase_pairs &&
         left.ccd_work_units == right.ccd_work_units &&
         left.work_units_used == right.work_units_used &&
         left.fixed_tick == right.fixed_tick &&
         left.source_state_head == right.source_state_head &&
         left.source_configuration_head == right.source_configuration_head &&
         left.source_law_head == right.source_law_head &&
         left.canonical_command_head == right.canonical_command_head &&
         left.canonical_command_digest == right.canonical_command_digest &&
         left.prior_result_head == right.prior_result_head &&
         left.material_registry_head == right.material_registry_head &&
         left.material_registry_digest == right.material_registry_digest &&
         left.input_binding_digest == right.input_binding_digest &&
         left.actor_body_mapping_digest == right.actor_body_mapping_digest &&
         left.law_digest == right.law_digest &&
         left.input_body_set_digest == right.input_body_set_digest &&
         left.input_material_set_digest == right.input_material_set_digest &&
         left.input_contact_set_digest == right.input_contact_set_digest &&
         left.proposed_body_set_digest == right.proposed_body_set_digest &&
         left.proposed_contact_set_digest == right.proposed_contact_set_digest &&
         left.delegate_proposal_digest == right.delegate_proposal_digest &&
         left.solver_receipt_digest == right.solver_receipt_digest &&
         left.ordered_collision_digest == right.ordered_collision_digest &&
         left.proposed_result_digest == right.proposed_result_digest &&
         left.witness_digest == right.witness_digest;
}

bool proposal_equal(const D4RigidContactTickProposalF0V1& left,
                    const D4RigidContactTickProposalF0V1& right) noexcept {
  return left.version == right.version && left.reserved0 == right.reserved0 &&
         std::memcmp(&left.bodies, &right.bodies, sizeof(left.bodies)) == 0 &&
         std::memcmp(&left.contacts, &right.contacts, sizeof(left.contacts)) == 0 &&
         work_equal(left.work, right.work) &&
         collision_equal(left.collision, right.collision) &&
         left.proposal_digest == right.proposal_digest;
}

}  // namespace

std::uint64_t d4_rigid_contact_tick_work_receipt_digest_f0_v1(
    const D4RigidContactTickWorkReceiptF0V1& receipt) noexcept {
  Encoder encoder{};
  encode_work_without_digest(encoder, receipt);
  return encoder.hash;
}

std::uint64_t d4_rigid_contact_collision_witness_digest_f0_v1(
    const D4RigidContactCollisionWitnessF0V1& witness) noexcept {
  Encoder encoder{};
  encode_collision_without_digest(encoder, witness);
  return encoder.hash;
}

std::uint64_t d4_rigid_contact_tick_proposal_digest_f0_v1(
    const D4RigidContactTickProposalF0V1& proposal) noexcept {
  Encoder encoder{};
  encode_proposal_without_digest(encoder, proposal);
  return encoder.hash;
}

bool verify_d4_rigid_contact_tick_work_receipt_f0_v1(
    const D4RigidContactTickInputF0V1& input,
    const D4RigidContactTickWorkReceiptF0V1& receipt) noexcept {
  D4RigidContactTickProposalF0V1 ignored{};
  const auto expected =
      run_d4_rigid_contact_tick_proposal_f0_v1(input, ignored);
  return work_equal(receipt, expected);
}

D4RigidContactTickProposalF0StatusV1
verify_d4_rigid_contact_tick_proposal_f0_v1(
    const D4RigidContactTickInputF0V1& input,
    const D4RigidContactTickProposalF0V1& proposal) noexcept {
  D4RigidContactTickProposalF0V1 expected{};
  const auto receipt =
      run_d4_rigid_contact_tick_proposal_f0_v1(input, expected);
  if (receipt.status != D4RigidContactTickProposalF0StatusV1::Ready)
    return receipt.status;
  if (!proposal_equal(proposal, expected)) {
    if (!work_equal(proposal.work, expected.work))
      return D4RigidContactTickProposalF0StatusV1::SolverOutputRejected;
    if (!collision_equal(proposal.collision, expected.collision))
      return D4RigidContactTickProposalF0StatusV1::CollisionWitnessRejected;
    return D4RigidContactTickProposalF0StatusV1::ProposalDigestMismatch;
  }
  return D4RigidContactTickProposalF0StatusV1::Ready;
}

D4RigidContactTickWorkReceiptF0V1
run_d4_rigid_contact_tick_proposal_f0_v1(
    const D4RigidContactTickInputF0V1& input,
    D4RigidContactTickProposalF0V1& output) noexcept {
  const auto boundary_status = validate_boundary(input);
  if (boundary_status != D4RigidContactTickProposalF0StatusV1::Ready)
    return make_receipt(input, boundary_status);
  if (has_swept_start_inside_hostile(input))
    return make_receipt(
        input,
        D4RigidContactTickProposalF0StatusV1::UnsupportedSweptStartInsideCcd);

  auto delegated_input = make_delegate_input(input);
  delegate::PhysicsTickProposedCommitV1 delegated{};
  const auto delegated_receipt =
      delegate::run_physics_tick_adapter_v1(delegated_input, delegated);
  const auto status = map_delegate_status(delegated_receipt.status);
  const auto charged_work =
      charged_rejected_work(delegated_input, delegated_receipt);
  if (status != D4RigidContactTickProposalF0StatusV1::Ready)
    return make_receipt(input, status, &delegated_receipt, charged_work);

  D4RigidContactTickProposalF0V1 candidate{};
  candidate.bodies = delegated.bodies;
  candidate.contacts = delegated.contacts;
  candidate.work =
      make_receipt(input, status, &delegated_receipt, charged_work);
  candidate.collision = {
      .version = kD4RigidContactTickProposalF0VersionV1,
      .collision_count = candidate.contacts.contact_count,
      // Existing adapter v1 does not expose broadphase/CCD counters. Zero is
      // reconstructed and is not presented as measured device evidence.
      .broadphase_pairs = 0,
      .ccd_work_units = 0,
      .work_units_used = charged_work,
      .fixed_tick = input.fixed_tick,
      .source_state_head = input.source_state_head,
      .source_configuration_head = input.source_configuration_head,
      .source_law_head = input.source_law_head,
      .canonical_command_head = input.canonical_command_head,
      .canonical_command_digest = input.canonical_command_digest,
      .prior_result_head = input.prior_result_head,
      .material_registry_head = input.material_registry_head,
      .material_registry_digest = input.material_registry_digest,
      .input_binding_digest = candidate.work.input_binding_digest,
      .actor_body_mapping_digest = candidate.work.actor_body_mapping_digest,
      .law_digest = input.law.canonical_digest,
      .input_body_set_digest = delegated.save_replay.input_body_set_digest,
      .input_material_set_digest = delegated.save_replay.input_material_set_digest,
      .input_contact_set_digest = delegated.save_replay.input_contact_set_digest,
      .proposed_body_set_digest = candidate.bodies.canonical_digest,
      .proposed_contact_set_digest = candidate.contacts.canonical_digest,
      .delegate_proposal_digest = delegated.proposal_digest,
      .solver_receipt_digest = delegated.save_replay.solver_receipt_digest,
      .ordered_collision_digest = collision_stream_digest(candidate.contacts),
      .proposed_result_digest = proposed_result_digest(input, delegated),
  };
  candidate.collision.witness_digest =
      d4_rigid_contact_collision_witness_digest_f0_v1(candidate.collision);
  candidate.proposal_digest =
      d4_rigid_contact_tick_proposal_digest_f0_v1(candidate);
  output = candidate;
  return candidate.work;
}

}  // namespace latticewake::physics::dynamics::integration::f0::v1
