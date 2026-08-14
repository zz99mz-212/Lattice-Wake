#include "physics/quantum/many_body/quantum_many_body_v1.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>

namespace q = latticewake::physics::quantum::many_body;

namespace {

[[noreturn]] void fail(const char *label) {
  std::cerr << "FAIL: " << label << '\n';
  std::exit(1);
}

void expect(bool condition, const char *label) {
  if (!condition) fail(label);
}

void expect_status(q::ManyBodyStatusV1 actual,
                   q::ManyBodyStatusV1 expected, const char *label) {
  if (actual != expected) fail(label);
}

void expect_near(double actual, double expected, double tolerance,
                 const char *label) {
  if (!std::isfinite(actual) || std::abs(actual - expected) > tolerance)
    fail(label);
}

[[nodiscard]] q::ManyBodySolveContextV1 context(
    double tolerance = 1.0e-8) {
  q::ManyBodySolveContextV1 result{};
  result.identity.model_id = 303U;
  result.identity.model_version = 2U;
  result.identity.law_generation_head = 8003U;
  result.identity.source_receipt_id = 9103U;
  result.absolute_tolerance = tolerance;
  return result;
}

[[nodiscard]] q::FloquetSpinRequestV1 request(std::uint8_t sites = 4U) {
  q::FloquetSpinRequestV1 result{};
  result.context = context();
  result.site_count = sites;
  result.boundary = q::SpinBoundaryV1::Open;
  result.initial_state = q::ProductStateV1::AllPositiveZ;
  for (std::uint8_t site = 0U; site + 1U < sites; ++site)
    result.interaction_joules[site] = 0.25;
  for (std::uint8_t site = 0U; site < sites; ++site) {
    result.longitudinal_field_joules[site] =
        site % 2U == 0U ? 0.03 : -0.02;
  }
  result.reduced_planck_joule_seconds = 1.0;
  result.interaction_duration_seconds = 0.4;
  result.pulse_duration_seconds = 0.6;
  result.drive_period_seconds = 1.0;
  result.pulse_angular_frequency_radians_per_second =
      std::numbers::pi_v<double> / result.pulse_duration_seconds;
  result.maximum_work_units = 1'000'000U;
  result.maximum_scratch_bytes = 65'536U;
  result.cycles = 16U;
  result.perturbation_count = 3U;
  result.pulse_frequency_fractional_perturbations[0] = -0.02;
  result.pulse_frequency_fractional_perturbations[1] = 0.0;
  result.pulse_frequency_fractional_perturbations[2] = 0.02;
  result.minimum_subharmonic_amplitude = 0.70;
  result.minimum_spectral_contrast = 2.0;
  result.minimum_lifetime_cycles = 8U;
  result.lifetime_response_floor = 0.30;
  result.minimum_rigid_perturbation_points = 1U;
  result.maximum_final_heating_indicator = 0.60;
  return result;
}

void test_interacting_floquet_diagnostics() {
  const q::FloquetSpinRequestV1 input = request();
  q::FloquetSpinResultV1 result{};
  expect_status(q::solve_exact_floquet_spin(input, result),
                q::ManyBodyStatusV1::Ready, "interacting solve status");
  expect(result.interactions_present == 1U, "interaction receipt");
  expect(result.diagnostics_only_not_phase_promotion == 1U,
         "diagnostics are not phase promotion");
  expect(result.disposition ==
             q::DtcDiagnosticDispositionV1::FiniteDiagnosticThresholdsMet,
         "finite candidate thresholds");
  expect_near(result.base_subharmonic_amplitude, 1.0, 1.0e-12,
              "ideal pi-pulse subharmonic amplitude");
  expect(result.base_spectral_contrast > 1000.0,
         "isolated half-drive spectral peak");
  expect(result.base_lifetime_cycles == input.cycles,
         "declared finite lifetime window");
  expect(result.base_lifetime_censored_at_observation_window == 1U,
         "survival is a censored lower bound, not infinite lifetime");
  expect(result.maximum_norm_deviation <= input.context.absolute_tolerance,
         "unitary norm bound");
  expect(result.final_heating_indicator <= 1.0,
         "bounded heating indicator");
  expect(result.rigid_perturbation_points >= 1U,
         "perturbation sweep reports threshold points");

  expect_near(
      result.controls.ordinary_drive_frequency_subharmonic_amplitude, 0.0,
      1.0e-14, "ordinary oscillator control has no half-drive response");
  expect_near(result.controls.trivial_period_doubled_subharmonic_amplitude,
              1.0, 1.0e-14,
              "scripted phase-lock control mimics half-drive response");
  expect_near(result.controls.noninteracting_spin_subharmonic_amplitude, 1.0,
              1.0e-12,
              "noninteracting pi-pulse control mimics response");
  expect(result.controls.demonstrates_spectrum_is_insufficient == 1U,
         "controls reject spectrum-only claim");

  expect(result.receipt.identity.model_id == 303U, "receipt model identity");
  expect(result.receipt.solver_version == q::kQuantumManyBodyVersion,
         "receipt solver version");
  expect(result.receipt.representation ==
             q::DenseRepresentationV1::ComplexFloat64,
         "receipt representation");
  expect(result.receipt.basis_order ==
             q::SpinBasisOrderV1::LittleEndianSiteBitsPositiveZIsZero,
         "receipt basis order");
  expect(result.receipt.operation_order ==
             q::FloquetOperationOrderV1::
                 DiagonalInteractionThenTransversePulse,
         "receipt operation order");
  expect(result.receipt.site_count == 4U, "receipt site count");
  expect(result.receipt.basis_dimension == 16U, "receipt basis dimension");
  expect(result.receipt.cycles == input.cycles, "receipt cycles");
  expect(result.receipt.executed_variants == 5U,
         "receipt bounded variants");
  expect(result.receipt.truncation_occurred == 0U &&
             result.receipt.discarded_weight == 0.0,
         "exact solve has no hidden truncation");
  expect(result.receipt.retained_bytes == 0U,
         "source-local solver retains no state");
  expect(result.receipt.scratch_bytes == 4096U * 16U,
         "fixed maximum dense-state scratch receipt");
  expect(result.receipt.work_units > 0U, "receipt work units");
  expect(result.receipt.work_units <=
             result.receipt.admitted_work_unit_budget &&
             result.receipt.admitted_work_unit_budget ==
                 input.maximum_work_units,
         "work remains within caller budget");
  expect(result.receipt.admitted_scratch_byte_budget ==
             input.maximum_scratch_bytes,
         "scratch admission receipt");
  expect(result.receipt.estimated_absolute_error_bound <=
             result.receipt.requested_absolute_tolerance,
         "receipt precision admitted");

  for (std::uint16_t cycle = 0U; cycle < input.cycles; ++cycle) {
    const double expected = cycle % 2U == 0U ? -1.0 : 1.0;
    expect_near(result.base_trace[cycle].longitudinal_magnetization,
                expected, 1.0e-12, "stroboscopic period doubling");
    expect_near(result.base_trace[cycle].norm, 1.0, 1.0e-12,
                "trace unit norm");
  }
}

void test_noninteracting_rejection_and_finite_size() {
  q::FloquetSpinRequestV1 input = request();
  input.interaction_joules.fill(0.0);
  q::FloquetSpinResultV1 result{};
  expect_status(q::solve_exact_floquet_spin(input, result),
                q::ManyBodyStatusV1::Ready, "noninteracting solve status");
  expect(result.disposition ==
             q::DtcDiagnosticDispositionV1::RejectedNoInteraction,
         "noninteracting period doubling rejected");
  expect(result.base_subharmonic_amplitude > 0.99,
         "noninteracting false positive is explicit");

  input = request(6U);
  input.cycles = 8U;
  input.minimum_lifetime_cycles = 4U;
  q::FloquetSpinResultV1 larger{};
  expect_status(q::solve_exact_floquet_spin(input, larger),
                q::ManyBodyStatusV1::Ready, "second finite size status");
  expect(larger.receipt.basis_dimension == 64U,
         "second finite-size basis");
  expect_near(larger.base_subharmonic_amplitude, 1.0, 1.0e-12,
              "second finite-size response");
}

void test_occupation_oracles() {
  q::OccupationOracleRequestV1 bose{};
  bose.context = context();
  bose.statistics = q::QuantumStatisticsV1::Bose;
  bose.mode_count = 3U;
  bose.particle_count = 3U;
  bose.occupations[0] = 2U;
  bose.occupations[1] = 1U;
  q::OccupationOracleResultV1 result{};
  expect_status(q::evaluate_occupation_oracle(bose, result),
                q::ManyBodyStatusV1::Ready, "Bose oracle status");
  expect(result.configuration_count == 10U,
         "Bose stars-and-bars dimension");
  expect(result.maximum_mode_occupation == 2U,
         "Bose multiple occupation");
  expect(result.exchange_phase_sign == 1, "Bose exchange phase");
  expect(result.work_units > 0U && result.retained_bytes == 0U &&
             result.scratch_bytes == 0U,
         "Bose bounded receipt");

  q::OccupationOracleRequestV1 fermi{};
  fermi.context = context();
  fermi.statistics = q::QuantumStatisticsV1::Fermi;
  fermi.mode_count = 4U;
  fermi.particle_count = 2U;
  fermi.occupations[0] = 1U;
  fermi.occupations[2] = 1U;
  expect_status(q::evaluate_occupation_oracle(fermi, result),
                q::ManyBodyStatusV1::Ready, "Fermi oracle status");
  expect(result.configuration_count == 6U,
         "Fermi exclusion dimension");
  expect(result.maximum_mode_occupation == 1U,
         "Fermi maximum occupation");
  expect(result.exchange_phase_sign == -1, "Fermi exchange phase");

  fermi.occupations[0] = 2U;
  fermi.occupations[2] = 0U;
  expect_status(q::evaluate_occupation_oracle(fermi, result),
                q::ManyBodyStatusV1::ExclusionViolation,
                "Fermi exclusion rejection");

  bose.particle_count = std::numeric_limits<std::uint16_t>::max();
  bose.occupations.fill(0U);
  bose.occupations[0] = bose.particle_count;
  bose.mode_count = q::kMaximumOccupationModes;
  expect_status(q::evaluate_occupation_oracle(bose, result),
                q::ManyBodyStatusV1::NumericalOverflow,
                "occupation dimension overflow rejection");
}

void test_rejection_cancellation_and_atomicity() {
  q::FloquetSpinRequestV1 input = request();
  q::FloquetSpinResultV1 output{};
  output.base_subharmonic_amplitude = 0.375;
  output.receipt.work_units = 777U;

  input.context.cancel_requested = 1U;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::Cancelled, "cancellation status");
  expect(output.base_subharmonic_amplitude == 0.375 &&
             output.receipt.work_units == 777U,
         "cancelled output atomicity");
  input.context.cancel_requested = 2U;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::InvalidCancellation,
                "invalid cancellation rejection");

  input = request();
  input.site_count = static_cast<std::uint8_t>(
      static_cast<std::uint16_t>(q::kMaximumExactSpinSites) + 1U);
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::CapacityExceeded,
                "spin cap rejection");
  input = request();
  input.cycles = 15U;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::InvalidDiagnostic,
                "non-bin-centered cycle rejection");
  input = request();
  input.maximum_work_units = 1U;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::CapacityExceeded,
                "prework budget rejection");
  input = request();
  input.maximum_scratch_bytes = 65'535U;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::CapacityExceeded,
                "scratch budget rejection");
  input = request();
  input.pulse_frequency_fractional_perturbations[1] = 0.01;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::InvalidPerturbationSweep,
                "missing zero perturbation rejection");
  input = request();
  input.longitudinal_field_joules[0] =
      std::numeric_limits<double>::infinity();
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::NonFiniteInput,
                "nonfinite Hamiltonian rejection");
  input = request();
  input.interaction_joules[0] = std::numeric_limits<double>::max();
  input.interaction_duration_seconds =
      std::numeric_limits<double>::max();
  input.drive_period_seconds =
      input.interaction_duration_seconds + input.pulse_duration_seconds;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::NumericalOverflow,
                "phase overflow rejection");
  expect(output.base_subharmonic_amplitude == 0.375 &&
             output.receipt.work_units == 777U,
         "invalid output atomicity");

  input = request();
  input.context.absolute_tolerance = 1.0e-12;
  expect_status(q::solve_exact_floquet_spin(input, output),
                q::ManyBodyStatusV1::PrecisionNotMet,
                "declared precision rejection");
  expect(output.base_subharmonic_amplitude == 0.375 &&
             output.receipt.work_units == 777U,
         "precision rejection output atomicity");

  q::OccupationOracleRequestV1 occupation{};
  occupation.context = context();
  occupation.statistics = q::QuantumStatisticsV1::Fermi;
  occupation.mode_count = 2U;
  occupation.particle_count = 2U;
  occupation.occupations[0] = 2U;
  q::OccupationOracleResultV1 occupation_output{};
  occupation_output.configuration_count = 99U;
  expect_status(q::evaluate_occupation_oracle(occupation, occupation_output),
                q::ManyBodyStatusV1::ExclusionViolation,
                "occupation invalid status");
  expect(occupation_output.configuration_count == 99U,
         "occupation output atomicity");
}

} // namespace

int main() {
  test_interacting_floquet_diagnostics();
  test_noninteracting_rejection_and_finite_size();
  test_occupation_oracles();
  test_rejection_cancellation_and_atomicity();
  std::cout << "quantum_many_body_v1_test: PASS\n";
  return 0;
}
