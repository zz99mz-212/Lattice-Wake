#pragma once

#include "physics/dynamics/contracts/dynamics_contract_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::dynamics::solver {

namespace contracts = latticewake::physics::dynamics::contracts;

constexpr std::uint32_t kD4RigidContactSolverVersionV1 = 1;
constexpr std::uint8_t kD4SolverDimensionV1 = 4;
constexpr std::uint32_t kMaximumSolverWorkUnitsV1 = 8192;

enum class SolverStatusV1 : std::uint8_t {
  Ready = 0,
  InvalidAdmissionReceipt,
  UnsupportedDimension,
  UnsupportedMetricOrOrientation,
  NonCanonicalInput,
  InvalidInput,
  DuplicateIdentityOrOrderKey,
  InvalidExecutionBudget,
  FixedPointOverflow,
  UnsupportedInitialOverlap,
  BroadphaseCapacityExceeded,
  ContactCapacityExceeded,
  CcdWorkCapacityExceeded,
  WorkUnitDeadlineExceeded,
  Cancelled,
};

enum class SolverPhaseV1 : std::uint8_t {
  None = 0,
  Admission,
  Broadphase,
  Integration,
  ContactGeneration,
  ConstraintSolve,
  Commit,
};

// Work-unit deadlines are deterministic instruction budgets, not wall-clock
// time. simulated_worker_lanes/reverse_worker_visit are advisory scheduler
// inputs and cannot change canonical traversal or output.
struct SolverExecutionV1 {
  std::uint32_t work_unit_deadline = kMaximumSolverWorkUnitsV1;
  SolverPhaseV1 cancel_before_phase = SolverPhaseV1::None;
  std::uint8_t simulated_worker_lanes = 1;
  bool reverse_worker_visit = false;
  std::array<std::uint8_t, 1> reserved{};
};

struct SolverReceiptV1 {
  SolverStatusV1 status = SolverStatusV1::InvalidInput;
  std::array<std::uint8_t, 7> reserved{};
  std::uint32_t solver_version = 0;
  std::uint8_t dimension = 0;
  std::uint8_t substeps = 0;
  std::uint8_t solver_iterations = 0;
  std::uint8_t reserved0 = 0;
  std::uint64_t law_digest = 0;
  std::uint64_t admission_receipt_digest = 0;
  std::uint64_t input_body_set_digest = 0;
  std::uint64_t input_material_set_digest = 0;
  std::uint64_t input_contact_set_digest = 0;
  std::uint64_t output_body_set_digest = 0;
  std::uint64_t output_contact_set_digest = 0;
  std::uint32_t broadphase_pairs = 0;
  std::uint32_t ccd_work_units = 0;
  std::uint32_t total_work_units = 0;
  std::uint32_t reserved1 = 0;
  std::uint64_t receipt_digest = 0;
};

struct SolverOutputV1 {
  contracts::BodySetV1 bodies{};
  contracts::ContactSetV1 contacts{};
  SolverReceiptV1 receipt{};
};

[[nodiscard]] std::uint64_t solver_receipt_digest_v1(
    const SolverReceiptV1& receipt) noexcept;

// The solver is standalone E1 candidate compute. It does not advance a live
// Simulation. Inputs are immutable and output is written only on Ready.
[[nodiscard]] SolverStatusV1 solve_d4_rigid_contacts_v1(
    const contracts::DynamicsLawV1& law,
    const contracts::BodySetV1& bodies,
    const contracts::MaterialSetV1& materials,
    const contracts::ContactSetV1& admitted_contacts,
    const contracts::DynamicsAdmissionReceiptV1& admission_receipt,
    const SolverExecutionV1& execution,
    SolverOutputV1& output) noexcept;

static_assert(std::is_standard_layout_v<SolverOutputV1> &&
              std::is_trivially_copyable_v<SolverOutputV1>);

}  // namespace latticewake::physics::dynamics::solver
