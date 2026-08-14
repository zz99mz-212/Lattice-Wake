#pragma once

#include <array>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::quantum::many_body {

// Source-local E1 candidate. This contract is not Simulation authority, a
// public ABI, a save format, or a scientific promotion receipt.
constexpr std::uint32_t kQuantumManyBodyVersion = 1U;
constexpr std::uint8_t kMaximumExactSpinSites = 12U;
constexpr std::uint16_t kMaximumFloquetCycles = 128U;
constexpr std::uint8_t kMaximumPerturbationPoints = 7U;
constexpr std::uint8_t kMaximumOccupationModes = 16U;

enum class ManyBodyStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidIdentity,
  InvalidTolerance,
  NonFiniteInput,
  InvalidDimension,
  InvalidBoundary,
  InvalidDrive,
  InvalidDiagnostic,
  InvalidPerturbationSweep,
  InvalidStatistics,
  OccupationMismatch,
  ExclusionViolation,
  CapacityExceeded,
  NumericalOverflow,
  NormViolation,
  PrecisionNotMet,
};

enum class SpinBoundaryV1 : std::uint8_t {
  Open = 0,
  Periodic = 1,
};

enum class ProductStateV1 : std::uint8_t {
  AllPositiveZ = 0,
  NeelPositiveZFirst = 1,
};

enum class QuantumStatisticsV1 : std::uint8_t {
  Bose = 0,
  Fermi = 1,
};

enum class DenseRepresentationV1 : std::uint8_t {
  ComplexFloat64 = 0,
};

enum class SpinBasisOrderV1 : std::uint8_t {
  LittleEndianSiteBitsPositiveZIsZero = 0,
};

enum class FloquetOperationOrderV1 : std::uint8_t {
  DiagonalInteractionThenTransversePulse = 0,
};

// This is a diagnostic disposition, never a physical phase promotion.
enum class DtcDiagnosticDispositionV1 : std::uint8_t {
  FiniteDiagnosticThresholdsMet = 0,
  RejectedNoInteraction,
  RejectedSubharmonicResponse,
  RejectedSpectralContrast,
  RejectedFiniteLifetime,
  RejectedPerturbationRigidity,
  RejectedHeatingIndicator,
};

struct ModelLawIdentityV1 final {
  std::uint32_t model_id = 0U;
  std::uint32_t model_version = 0U;
  std::uint64_t law_generation_head = 0U;
  std::uint64_t source_receipt_id = 0U;
};

struct ManyBodySolveContextV1 final {
  ModelLawIdentityV1 identity{};
  double absolute_tolerance = 0.0;
  // Immutable scheduler snapshot. Values other than zero or one are invalid.
  // The reference checks this before any exponential work.
  std::uint8_t cancel_requested = 0U;
};

struct ExactSpinReceiptV1 final {
  ModelLawIdentityV1 identity{};
  std::uint32_t solver_version = kQuantumManyBodyVersion;
  DenseRepresentationV1 representation =
      DenseRepresentationV1::ComplexFloat64;
  SpinBasisOrderV1 basis_order =
      SpinBasisOrderV1::LittleEndianSiteBitsPositiveZIsZero;
  FloquetOperationOrderV1 operation_order =
      FloquetOperationOrderV1::DiagonalInteractionThenTransversePulse;
  std::uint8_t site_count = 0U;
  std::uint32_t basis_dimension = 0U;
  std::uint16_t cycles = 0U;
  std::uint8_t executed_variants = 0U;
  std::uint8_t truncation_occurred = 0U;
  std::uint64_t work_units = 0U;
  std::uint64_t admitted_work_unit_budget = 0U;
  std::uint32_t retained_bytes = 0U;
  std::uint32_t scratch_bytes = 0U;
  std::uint32_t admitted_scratch_byte_budget = 0U;
  double discarded_weight = 0.0;
  double requested_absolute_tolerance = 0.0;
  double estimated_absolute_error_bound = 0.0;
};

struct FloquetSpinRequestV1 final {
  ManyBodySolveContextV1 context{};
  std::uint8_t site_count = 0U;
  SpinBoundaryV1 boundary = SpinBoundaryV1::Open;
  ProductStateV1 initial_state = ProductStateV1::AllPositiveZ;

  // H_z = sum_i J_i Z_i Z_(i+1) + sum_i h_i Z_i, in joules.
  // Open chains use site_count-1 interaction entries; periodic chains use
  // site_count. Unused entries must be exactly zero.
  std::array<double, kMaximumExactSpinSites> interaction_joules{};
  std::array<double, kMaximumExactSpinSites> longitudinal_field_joules{};

  // The transverse step uses H_x = hbar*Omega/2 * sum_i X_i. A nominal
  // pi pulse therefore has Omega*pulse_duration = pi. The drive period must
  // equal the two step durations within the requested absolute tolerance.
  double reduced_planck_joule_seconds = 0.0;
  double interaction_duration_seconds = 0.0;
  double pulse_duration_seconds = 0.0;
  double drive_period_seconds = 0.0;
  double pulse_angular_frequency_radians_per_second = 0.0;

  // Caller admission budgets are checked before exponential work. This exact
  // v1 implementation uses one fixed maximum-size dense state as scratch.
  std::uint64_t maximum_work_units = 0U;
  std::uint32_t maximum_scratch_bytes = 0U;

  // Even cycle counts make the half-drive DFT bin exact.
  std::uint16_t cycles = 0U;
  std::uint8_t perturbation_count = 0U;
  // Fractional pulse-frequency perturbations. A zero point is required.
  std::array<double, kMaximumPerturbationPoints>
      pulse_frequency_fractional_perturbations{};

  // Caller-declared scientific diagnostic thresholds. They qualify only this
  // finite reference result and never promote a physical time-crystal claim.
  double minimum_subharmonic_amplitude = 0.0;
  double minimum_spectral_contrast = 0.0;
  std::uint16_t minimum_lifetime_cycles = 0U;
  double lifetime_response_floor = 0.0;
  std::uint8_t minimum_rigid_perturbation_points = 0U;
  double maximum_final_heating_indicator = 0.0;
};

struct FloquetTracePointV1 final {
  double longitudinal_magnetization = 0.0;
  double interaction_energy_joules = 0.0;
  // Computational-basis Shannon entropy / log(basis_dimension). This is a
  // bounded heating indicator, not thermodynamic entropy or thermalization.
  double heating_indicator = 0.0;
  double norm = 0.0;
};

struct PerturbationDiagnosticV1 final {
  double fractional_pulse_perturbation = 0.0;
  double subharmonic_amplitude = 0.0;
  double spectral_contrast = 0.0;
  double final_heating_indicator = 0.0;
  std::uint16_t lifetime_cycles = 0U;
  // One means the response survived the complete finite observation window;
  // lifetime_cycles is then a lower bound, never an infinite-lifetime claim.
  std::uint8_t lifetime_censored_at_observation_window = 0U;
  std::uint8_t passes_declared_thresholds = 0U;
};

struct ClassicalControlDiagnosticsV1 final {
  // cos(2*pi*n) sampled stroboscopically: ordinary drive-frequency locking.
  double ordinary_drive_frequency_subharmonic_amplitude = 0.0;
  // (-1)^n: deliberately scripted/trivially phase-locked period doubling.
  double trivial_period_doubled_subharmonic_amplitude = 0.0;
  // A noninteracting exact pi-pulsed spin control.
  double noninteracting_spin_subharmonic_amplitude = 0.0;
  std::uint8_t demonstrates_spectrum_is_insufficient = 0U;
};

struct FloquetSpinResultV1 final {
  std::array<FloquetTracePointV1, kMaximumFloquetCycles> base_trace{};
  std::array<PerturbationDiagnosticV1, kMaximumPerturbationPoints>
      perturbations{};
  ClassicalControlDiagnosticsV1 controls{};
  ExactSpinReceiptV1 receipt{};
  DtcDiagnosticDispositionV1 disposition =
      DtcDiagnosticDispositionV1::RejectedNoInteraction;
  double base_subharmonic_amplitude = 0.0;
  double base_spectral_contrast = 0.0;
  double maximum_norm_deviation = 0.0;
  double initial_interaction_energy_joules = 0.0;
  double final_interaction_energy_joules = 0.0;
  double final_heating_indicator = 0.0;
  std::uint16_t base_lifetime_cycles = 0U;
  std::uint8_t base_lifetime_censored_at_observation_window = 0U;
  std::uint8_t rigid_perturbation_points = 0U;
  std::uint8_t interactions_present = 0U;
  std::uint8_t diagnostics_only_not_phase_promotion = 1U;
};

struct OccupationOracleRequestV1 final {
  ManyBodySolveContextV1 context{};
  QuantumStatisticsV1 statistics = QuantumStatisticsV1::Bose;
  std::uint8_t mode_count = 0U;
  std::uint16_t particle_count = 0U;
  std::array<std::uint16_t, kMaximumOccupationModes> occupations{};
};

struct OccupationOracleResultV1 final {
  QuantumStatisticsV1 statistics = QuantumStatisticsV1::Bose;
  std::uint8_t mode_count = 0U;
  std::uint16_t particle_count = 0U;
  std::uint16_t maximum_mode_occupation = 0U;
  std::int8_t exchange_phase_sign = 0;
  std::uint64_t configuration_count = 0U;
  std::uint64_t work_units = 0U;
  std::uint32_t retained_bytes = 0U;
  std::uint32_t scratch_bytes = 0U;
  ModelLawIdentityV1 identity{};
  std::uint32_t solver_version = kQuantumManyBodyVersion;
};

[[nodiscard]] ManyBodyStatusV1
solve_exact_floquet_spin(const FloquetSpinRequestV1 &request,
                         FloquetSpinResultV1 &output) noexcept;

[[nodiscard]] ManyBodyStatusV1
evaluate_occupation_oracle(const OccupationOracleRequestV1 &request,
                           OccupationOracleResultV1 &output) noexcept;

static_assert(std::is_trivially_copyable_v<FloquetSpinRequestV1>);
static_assert(std::is_trivially_copyable_v<FloquetSpinResultV1>);
static_assert(std::is_trivially_copyable_v<OccupationOracleRequestV1>);
static_assert(std::is_trivially_copyable_v<OccupationOracleResultV1>);

} // namespace latticewake::physics::quantum::many_body
