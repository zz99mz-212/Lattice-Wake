#pragma once

#include "physics/dynamics/contracts/dynamics_contract_v1.hpp"
#include "physics/dynamics/solver/d4_rigid_contact_solver_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::dynamics::integration {

namespace contracts = latticewake::physics::dynamics::contracts;
namespace solver = latticewake::physics::dynamics::solver;

// E1-only Simulation boundary.  Simulation remains the sole owner of canonical
// state: this adapter copies a bounded candidate into the dynamics contract and
// returns a proposed commit only after every receipt has been verified.
constexpr std::uint32_t kPhysicsTickAdapterVersionV1 = 1;
constexpr std::size_t kMaximumCanonicalActorBodiesV1 = contracts::kMaximumBodiesV1;

struct CanonicalActorBodyLinkV1 final {
  std::uint64_t actor_id = 0;
  std::uint64_t body_id = 0;
  std::uint64_t stable_order_key = 0;
};

// The two head pairs deliberately distinguish what was observed in canonical
// state from what the future Simulation still considers current at commit.
// A worker preference is only forwarded to SolverExecutionV1 and is excluded
// from every witness and digest that can affect canonical admission.
struct PhysicsTickBoundaryInputV1 final {
  std::uint32_t version = kPhysicsTickAdapterVersionV1;
  std::uint32_t reserved0 = 0;
  std::uint64_t fixed_tick = 0;
  std::uint64_t source_state_head = 0;
  std::uint64_t active_state_head = 0;
  std::uint64_t source_configuration_head = 0;
  std::uint64_t active_configuration_head = 0;
  std::uint64_t source_law_head = 0;
  std::uint64_t active_law_head = 0;
  contracts::DynamicsLawV1 law{};
  contracts::DynamicsApplicationContextV1 application{};
  std::uint32_t actor_count = 0;
  std::uint32_t body_count = 0;
  std::array<CanonicalActorBodyLinkV1, kMaximumCanonicalActorBodiesV1> actors{};
  std::array<contracts::BodyStateV1, kMaximumCanonicalActorBodiesV1> bodies{};
  contracts::MaterialSetV1 materials{};
  contracts::ContactSetV1 admitted_contacts{};
  solver::SolverExecutionV1 execution{};
};

enum class PhysicsTickAdapterStatusV1 : std::uint8_t {
  Ready = 0,
  UnsupportedContractVersion,
  ReservedNonZero,
  InvalidHead,
  StaleStateHead,
  StaleConfigurationHead,
  StaleLawHead,
  CapacityExceeded,
  DuplicateActorIdentity,
  DuplicateBodyIdentity,
  ActorBodyAliasing,
  PartialMapping,
  DynamicsAdmissionRejected,
  SolverRejected,
  SolverOutputRejected,
  Cancelled,
  WorkUnitDeadlineExceeded,
  FixedPointOverflow,
};

struct PhysicsTickWorkReceiptV1 final {
  PhysicsTickAdapterStatusV1 status = PhysicsTickAdapterStatusV1::SolverRejected;
  std::array<std::uint8_t, 7> reserved{};
  std::uint32_t adapter_version = 0;
  std::uint32_t work_unit_deadline = 0;
  std::uint32_t work_units_used = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 3> reserved1{};
  std::uint64_t fixed_tick = 0;
  std::uint64_t source_state_head = 0;
  std::uint64_t source_configuration_head = 0;
  std::uint64_t source_law_head = 0;
  std::uint64_t mapping_digest = 0;
  std::uint64_t admission_receipt_digest = 0;
  std::uint64_t solver_receipt_digest = 0;
  std::uint64_t receipt_digest = 0;
};

struct PhysicsSaveReplayWitnessV1 final {
  std::uint32_t version = kPhysicsTickAdapterVersionV1;
  std::uint32_t reserved0 = 0;
  std::uint64_t fixed_tick = 0;
  std::uint64_t source_state_head = 0;
  std::uint64_t source_configuration_head = 0;
  std::uint64_t source_law_head = 0;
  std::uint64_t mapping_digest = 0;
  std::uint64_t input_body_set_digest = 0;
  std::uint64_t input_material_set_digest = 0;
  std::uint64_t input_contact_set_digest = 0;
  std::uint64_t admission_receipt_digest = 0;
  std::uint64_t solver_receipt_digest = 0;
  std::uint64_t proposed_body_set_digest = 0;
  std::uint64_t proposed_contact_set_digest = 0;
  std::uint64_t witness_digest = 0;
};

struct PhysicsTickProposedCommitV1 final {
  std::uint32_t version = kPhysicsTickAdapterVersionV1;
  std::uint32_t reserved0 = 0;
  contracts::BodySetV1 bodies{};
  contracts::ContactSetV1 contacts{};
  PhysicsTickWorkReceiptV1 work{};
  PhysicsSaveReplayWitnessV1 save_replay{};
  std::uint64_t proposal_digest = 0;
};

[[nodiscard]] std::uint64_t physics_tick_work_receipt_digest_v1(
    const PhysicsTickWorkReceiptV1& receipt) noexcept;
[[nodiscard]] std::uint64_t physics_save_replay_witness_digest_v1(
    const PhysicsSaveReplayWitnessV1& witness) noexcept;
[[nodiscard]] std::uint64_t physics_tick_proposal_digest_v1(
    const PhysicsTickProposedCommitV1& proposal) noexcept;

// Verifies a standalone solver candidate against the exact admitted request.
// This is public for direct negative controls; it has no Simulation authority.
[[nodiscard]] PhysicsTickAdapterStatusV1 validate_solver_output_v1(
    const contracts::DynamicsLawV1& law,
    const contracts::DynamicsAdmissionReceiptV1& admission,
    const contracts::BodySetV1& bodies,
    const contracts::MaterialSetV1& materials,
    const contracts::ContactSetV1& contacts,
    const solver::SolverOutputV1& output) noexcept;

// output is written only on Ready.  Every rejection returns a terminal,
// digestible work receipt while leaving output byte-for-byte unchanged.
[[nodiscard]] PhysicsTickWorkReceiptV1 run_physics_tick_adapter_v1(
    const PhysicsTickBoundaryInputV1& input,
    PhysicsTickProposedCommitV1& output) noexcept;

static_assert(std::is_standard_layout_v<CanonicalActorBodyLinkV1> &&
              std::is_trivially_copyable_v<CanonicalActorBodyLinkV1>);
static_assert(std::is_standard_layout_v<PhysicsTickBoundaryInputV1> &&
              std::is_trivially_copyable_v<PhysicsTickBoundaryInputV1>);
static_assert(std::is_standard_layout_v<PhysicsTickProposedCommitV1> &&
              std::is_trivially_copyable_v<PhysicsTickProposedCommitV1>);

}  // namespace latticewake::physics::dynamics::integration
