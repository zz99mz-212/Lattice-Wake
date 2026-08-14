#pragma once

#include "physics/dynamics/integration/physics_tick_adapter_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::dynamics::integration::f0::v1 {

namespace contracts = latticewake::physics::dynamics::contracts;
namespace delegate = latticewake::physics::dynamics::integration;
namespace solver = latticewake::physics::dynamics::solver;

// F0 is an immutable proposal envelope around the one existing physics tick
// adapter. It deliberately does not call the contract or solver through a
// second path. The existing adapter remains the sole dynamics mapping,
// admission, scalar-reference parity, and proposed-commit implementation.
constexpr std::uint32_t kD4RigidContactTickProposalF0VersionV1 = 1;
constexpr std::uint8_t kD4RigidContactTickProposalF0DimensionV1 = 4;
constexpr std::size_t kD4RigidContactTickProposalF0MaximumBodiesV1 =
    contracts::kMaximumBodiesV1;
constexpr std::size_t kD4RigidContactTickProposalF0MaximumContactsV1 =
    contracts::kMaximumContactsV1;
constexpr std::uint32_t kD4RigidContactTickProposalF0MaximumWorkUnitsV1 =
    solver::kMaximumSolverWorkUnitsV1;

// GCC 13 -O2 -fstack-usage measured the delegate at 257,120 bytes, its nested
// solver at 143,344 bytes, and the repaired F0 envelope at 380,192 bytes. The
// conservative measured call-chain sum is therefore 780,656 bytes. F0
// requires a caller-declared one-MiB worker stack, leaving 267,920 bytes for
// compiler variation and non-recursive helper frames. Sanitizer builds need
// their toolchain's larger diagnostic stack and are not sized by this guard.
constexpr std::uint32_t kD4RigidContactTickProposalF0MeasuredDelegateCallChainBytesV1 =
    400464;
constexpr std::uint32_t kD4RigidContactTickProposalF0MeasuredEnvelopeFrameBytesV1 =
    380192;
constexpr std::uint32_t kD4RigidContactTickProposalF0MeasuredCallChainBytesV1 =
    kD4RigidContactTickProposalF0MeasuredDelegateCallChainBytesV1 +
    kD4RigidContactTickProposalF0MeasuredEnvelopeFrameBytesV1;
constexpr std::uint32_t kD4RigidContactTickProposalF0RequiredStackBytesV1 =
    1024U * 1024U;

// The input is copied from a single canonical Simulation snapshot. Actor/body
// identity uses the existing adapter's link type, so F0 cannot introduce a
// competing mapping authority. Command/result/material-registry pins are
// proposal metadata for future replay integration; this type is not a save or
// replay format and owns no persistence authority.
struct D4RigidContactTickInputF0V1 final {
  std::uint32_t version = kD4RigidContactTickProposalF0VersionV1;
  std::uint32_t reserved0 = 0;
  std::uint64_t fixed_tick = 0;
  std::uint64_t source_state_head = 0;
  std::uint64_t active_state_head = 0;
  std::uint64_t source_configuration_head = 0;
  std::uint64_t active_configuration_head = 0;
  std::uint64_t source_law_head = 0;
  std::uint64_t active_law_head = 0;
  std::uint64_t canonical_command_head = 0;
  std::uint64_t canonical_command_digest = 0;
  std::uint64_t prior_result_head = 0;
  std::uint64_t material_registry_head = 0;
  std::uint64_t material_registry_digest = 0;
  std::uint32_t available_stack_bytes =
      kD4RigidContactTickProposalF0RequiredStackBytesV1;
  std::uint32_t actor_count = 0;
  contracts::DynamicsLawV1 law{};
  contracts::DynamicsApplicationContextV1 application{};
  std::array<delegate::CanonicalActorBodyLinkV1,
             kD4RigidContactTickProposalF0MaximumBodiesV1>
      actors{};
  contracts::BodySetV1 bodies{};
  contracts::MaterialSetV1 materials{};
  contracts::ContactSetV1 admitted_contacts{};
  solver::SolverExecutionV1 execution{};
};

enum class D4RigidContactTickProposalF0StatusV1 : std::uint8_t {
  Ready = 0,
  UnsupportedContractVersion,
  ReservedNonZero,
  InvalidTick,
  InvalidHead,
  StaleStateHead,
  StaleConfigurationHead,
  StaleLawHead,
  CapacityExceeded,
  InvalidExecution,
  InsufficientStackBudget,
  InvalidReplayPin,
  InvalidActorBodyMapping,
  UnsupportedSweptStartInsideCcd,
  DynamicsAdmissionRejected,
  SolverRejected,
  SolverOutputRejected,
  Cancelled,
  WorkUnitDeadlineExceeded,
  FixedPointOverflow,
  CollisionWitnessRejected,
  ProposalDigestMismatch,
};

struct D4RigidContactTickWorkReceiptF0V1 final {
  D4RigidContactTickProposalF0StatusV1 status =
      D4RigidContactTickProposalF0StatusV1::SolverRejected;
  std::array<std::uint8_t, 7> reserved{};
  std::uint32_t adapter_version = 0;
  std::uint32_t required_stack_bytes = 0;
  std::uint32_t work_unit_deadline = 0;
  std::uint32_t work_units_used = 0;
  std::uint8_t cancellation_requested = 0;
  std::uint8_t cancellation_phase =
      static_cast<std::uint8_t>(solver::SolverPhaseV1::None);
  std::array<std::uint8_t, 2> reserved1{};
  std::uint64_t fixed_tick = 0;
  std::uint64_t source_state_head = 0;
  std::uint64_t source_configuration_head = 0;
  std::uint64_t source_law_head = 0;
  std::uint64_t canonical_command_head = 0;
  std::uint64_t canonical_command_digest = 0;
  std::uint64_t prior_result_head = 0;
  std::uint64_t material_registry_head = 0;
  std::uint64_t material_registry_digest = 0;
  std::uint64_t input_binding_digest = 0;
  std::uint64_t actor_body_mapping_digest = 0;
  std::uint64_t input_body_set_digest = 0;
  std::uint64_t input_material_set_digest = 0;
  std::uint64_t input_contact_set_digest = 0;
  std::uint64_t delegate_work_receipt_digest = 0;
  std::uint64_t admission_receipt_digest = 0;
  std::uint64_t solver_receipt_digest = 0;
  std::uint64_t receipt_digest = 0;
};

// Compact ordered collision/result boundary for checkpoint and replay hashing.
// Every field is reconstructed from the exact input and delegated proposal by
// the verifier; an FNV self-reseal cannot authorize altered Ready data.
struct D4RigidContactCollisionWitnessF0V1 final {
  std::uint32_t version = kD4RigidContactTickProposalF0VersionV1;
  std::uint32_t reserved0 = 0;
  std::uint32_t collision_count = 0;
  std::uint32_t broadphase_pairs = 0;
  std::uint32_t ccd_work_units = 0;
  std::uint32_t work_units_used = 0;
  std::uint64_t fixed_tick = 0;
  std::uint64_t source_state_head = 0;
  std::uint64_t source_configuration_head = 0;
  std::uint64_t source_law_head = 0;
  std::uint64_t canonical_command_head = 0;
  std::uint64_t canonical_command_digest = 0;
  std::uint64_t prior_result_head = 0;
  std::uint64_t material_registry_head = 0;
  std::uint64_t material_registry_digest = 0;
  std::uint64_t input_binding_digest = 0;
  std::uint64_t actor_body_mapping_digest = 0;
  std::uint64_t law_digest = 0;
  std::uint64_t input_body_set_digest = 0;
  std::uint64_t input_material_set_digest = 0;
  std::uint64_t input_contact_set_digest = 0;
  std::uint64_t proposed_body_set_digest = 0;
  std::uint64_t proposed_contact_set_digest = 0;
  std::uint64_t delegate_proposal_digest = 0;
  std::uint64_t solver_receipt_digest = 0;
  std::uint64_t ordered_collision_digest = 0;
  std::uint64_t proposed_result_digest = 0;
  std::uint64_t witness_digest = 0;
};

struct D4RigidContactTickProposalF0V1 final {
  std::uint32_t version = kD4RigidContactTickProposalF0VersionV1;
  std::uint32_t reserved0 = 0;
  contracts::BodySetV1 bodies{};
  contracts::ContactSetV1 contacts{};
  D4RigidContactTickWorkReceiptF0V1 work{};
  D4RigidContactCollisionWitnessF0V1 collision{};
  std::uint64_t proposal_digest = 0;
};

[[nodiscard]] std::uint64_t d4_rigid_contact_tick_work_receipt_digest_f0_v1(
    const D4RigidContactTickWorkReceiptF0V1& receipt) noexcept;
[[nodiscard]] std::uint64_t d4_rigid_contact_collision_witness_digest_f0_v1(
    const D4RigidContactCollisionWitnessF0V1& witness) noexcept;
[[nodiscard]] std::uint64_t d4_rigid_contact_tick_proposal_digest_f0_v1(
    const D4RigidContactTickProposalF0V1& proposal) noexcept;

// Reconstructs the exact terminal receipt, including cancellation, work,
// replay pins, and reserved bytes, then compares every field.
[[nodiscard]] bool verify_d4_rigid_contact_tick_work_receipt_f0_v1(
    const D4RigidContactTickInputF0V1& input,
    const D4RigidContactTickWorkReceiptF0V1& receipt) noexcept;

// Reconstructs the delegated proposal and compares every work/collision field
// plus the complete proposed body/contact value objects.
[[nodiscard]] D4RigidContactTickProposalF0StatusV1
verify_d4_rigid_contact_tick_proposal_f0_v1(
    const D4RigidContactTickInputF0V1& input,
    const D4RigidContactTickProposalF0V1& proposal) noexcept;

// Writes output only on Ready. Every rejection leaves output byte-for-byte
// unchanged and returns a reconstructible terminal receipt.
[[nodiscard]] D4RigidContactTickWorkReceiptF0V1
run_d4_rigid_contact_tick_proposal_f0_v1(
    const D4RigidContactTickInputF0V1& input,
    D4RigidContactTickProposalF0V1& output) noexcept;

constexpr std::size_t kD4RigidContactTickProposalF0OwnedValueBytesV1 =
    sizeof(delegate::PhysicsTickBoundaryInputV1) +
    sizeof(delegate::PhysicsTickProposedCommitV1) +
    sizeof(D4RigidContactTickProposalF0V1);

static_assert(kD4RigidContactTickProposalF0OwnedValueBytesV1 <
              kD4RigidContactTickProposalF0RequiredStackBytesV1);
static_assert(std::is_standard_layout_v<D4RigidContactTickInputF0V1> &&
              std::is_trivially_copyable_v<D4RigidContactTickInputF0V1>);
static_assert(std::is_standard_layout_v<D4RigidContactTickWorkReceiptF0V1> &&
              std::is_trivially_copyable_v<D4RigidContactTickWorkReceiptF0V1>);
static_assert(std::is_standard_layout_v<D4RigidContactCollisionWitnessF0V1> &&
              std::is_trivially_copyable_v<D4RigidContactCollisionWitnessF0V1>);
static_assert(std::is_standard_layout_v<D4RigidContactTickProposalF0V1> &&
              std::is_trivially_copyable_v<D4RigidContactTickProposalF0V1>);

}  // namespace latticewake::physics::dynamics::integration::f0::v1
