#pragma once

#include <cstdint>
#include <type_traits>

namespace latticewake::physics::quantum::solvers {

// Source-local candidate contract. This is neither a Simulation authority, a
// public ABI, nor a save format. All solves are deterministic scalar CPU
// references and assign their output only after successful validation.
constexpr std::uint32_t kQuantumScalarSolverVersion = 1;

enum class ScalarLawV1 : std::uint8_t {
  TwoStateRabi = 0,
  TwoPathInterference = 1,
  RectangularBarrier = 2,
  PureDephasing = 3,
};

enum class ScalarSolveStatus : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidIdentity,
  InvalidTolerance,
  NonFiniteInput,
  DomainError,
  NumericalOverflow,
  PrecisionNotMet,
};

struct ModelLawIdentityV1 final {
  std::uint32_t model_id = 0;
  std::uint32_t model_version = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t source_receipt_id = 0;
};

struct ScalarSolveContextV1 final {
  ModelLawIdentityV1 identity{};
  // Required absolute error tolerance for the dimensionless scalar result.
  double absolute_tolerance = 0.0;
  // Snapshot supplied by the scheduling owner. Values other than 0 or 1 are
  // invalid. These O(1) analytical solves observe it once, before work begins.
  std::uint8_t cancel_requested = 0;
};

struct ScalarSolverReceiptV1 final {
  ModelLawIdentityV1 identity{};
  std::uint32_t solver_version = kQuantumScalarSolverVersion;
  ScalarLawV1 law = ScalarLawV1::TwoStateRabi;
  std::uint16_t basis_dimension = 0;
  std::uint16_t active_scalar_count = 0;
  std::uint32_t retained_bytes = 0;
  std::uint32_t scratch_bytes = 0;
  // Deterministic count of the declared arithmetic/transcendental work units,
  // not elapsed time and not a performance claim.
  std::uint64_t work_units = 0;
  double requested_absolute_tolerance = 0.0;
  double estimated_absolute_error_bound = 0.0;
};

struct RabiRequestV1 final {
  ScalarSolveContextV1 context{};
  // Angular Rabi frequency and detuning in radians/second; duration in seconds.
  double rabi_angular_frequency_radians_per_second = 0.0;
  double detuning_angular_frequency_radians_per_second = 0.0;
  double duration_seconds = 0.0;
};

struct RabiResultV1 final {
  double transition_probability = 0.0;
  ScalarSolverReceiptV1 receipt{};
};

struct InterferenceRequestV1 final {
  ScalarSolveContextV1 context{};
  // Nonnegative incident path intensities in one common arbitrary unit. The
  // result is normalized by the constructive maximum (sqrt(I1)+sqrt(I2))^2.
  double first_path_intensity = 0.0;
  double second_path_intensity = 0.0;
  double relative_phase_radians = 0.0;
};

struct InterferenceResultV1 final {
  double normalized_intensity = 0.0;
  ScalarSolverReceiptV1 receipt{};
};

struct BarrierRequestV1 final {
  ScalarSolveContextV1 context{};
  // SI units for the one-dimensional nonrelativistic rectangular barrier.
  double incident_energy_joules = 0.0;
  double barrier_height_joules = 0.0;
  double barrier_width_meters = 0.0;
  double particle_mass_kilograms = 0.0;
  double reduced_planck_joule_seconds = 0.0;
};

struct BarrierResultV1 final {
  double transmission_probability = 0.0;
  ScalarSolverReceiptV1 receipt{};
};

struct PureDephasingRequestV1 final {
  ScalarSolveContextV1 context{};
  // Hermitian two-level density matrix [[p0, c], [conj(c), p1]].
  double population_zero = 0.0;
  double population_one = 0.0;
  double coherence_real = 0.0;
  double coherence_imaginary = 0.0;
  // Markovian pure-dephasing rate in 1/second and duration in seconds.
  double dephasing_rate_per_second = 0.0;
  double duration_seconds = 0.0;
};

struct PureDephasingResultV1 final {
  double population_zero = 0.0;
  double population_one = 0.0;
  double coherence_real = 0.0;
  double coherence_imaginary = 0.0;
  double trace = 0.0;
  double purity = 0.0;
  ScalarSolverReceiptV1 receipt{};
};

[[nodiscard]] ScalarSolveStatus solve_rabi_probability(
    const RabiRequestV1 &request, RabiResultV1 &output) noexcept;
[[nodiscard]] ScalarSolveStatus solve_interference_intensity(
    const InterferenceRequestV1 &request,
    InterferenceResultV1 &output) noexcept;
[[nodiscard]] ScalarSolveStatus solve_rectangular_barrier(
    const BarrierRequestV1 &request, BarrierResultV1 &output) noexcept;
[[nodiscard]] ScalarSolveStatus solve_pure_dephasing(
    const PureDephasingRequestV1 &request,
    PureDephasingResultV1 &output) noexcept;

static_assert(std::is_trivially_copyable_v<RabiRequestV1>);
static_assert(std::is_trivially_copyable_v<RabiResultV1>);
static_assert(std::is_trivially_copyable_v<InterferenceRequestV1>);
static_assert(std::is_trivially_copyable_v<InterferenceResultV1>);
static_assert(std::is_trivially_copyable_v<BarrierRequestV1>);
static_assert(std::is_trivially_copyable_v<BarrierResultV1>);
static_assert(std::is_trivially_copyable_v<PureDephasingRequestV1>);
static_assert(std::is_trivially_copyable_v<PureDephasingResultV1>);

} // namespace latticewake::physics::quantum::solvers
