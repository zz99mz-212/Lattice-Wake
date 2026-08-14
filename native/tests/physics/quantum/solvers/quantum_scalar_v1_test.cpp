#include "physics/quantum/solvers/quantum_scalar_v1.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>

namespace q = latticewake::physics::quantum::solvers;

namespace {

[[noreturn]] void fail(const char *label) {
  std::cerr << "FAIL: " << label << '\n';
  std::exit(1);
}

void expect(bool condition, const char *label) {
  if (!condition) fail(label);
}

void expect_status(q::ScalarSolveStatus actual, q::ScalarSolveStatus expected,
                   const char *label) {
  if (actual != expected) fail(label);
}

void expect_near(double actual, double expected, double tolerance,
                 const char *label) {
  if (!std::isfinite(actual) || std::abs(actual - expected) > tolerance)
    fail(label);
}

[[nodiscard]] q::ScalarSolveContextV1 context(double tolerance = 1.0e-12) {
  q::ScalarSolveContextV1 value{};
  value.identity.model_id = 101U;
  value.identity.model_version = 3U;
  value.identity.law_generation_head = 7001U;
  value.identity.source_receipt_id = 9001U;
  value.absolute_tolerance = tolerance;
  return value;
}

void expect_receipt(const q::ScalarSolverReceiptV1 &receipt,
                    q::ScalarLawV1 law, std::uint16_t basis_dimension,
                    const char *label) {
  expect(receipt.identity.model_id == 101U, label);
  expect(receipt.identity.model_version == 3U, label);
  expect(receipt.identity.law_generation_head == 7001U, label);
  expect(receipt.identity.source_receipt_id == 9001U, label);
  expect(receipt.solver_version == q::kQuantumScalarSolverVersion, label);
  expect(receipt.law == law, label);
  expect(receipt.basis_dimension == basis_dimension, label);
  expect(receipt.active_scalar_count > 0U, label);
  expect(receipt.retained_bytes == 0U, label);
  expect(receipt.scratch_bytes == 0U, label);
  expect(receipt.work_units > 0U, label);
  expect(receipt.requested_absolute_tolerance == 1.0e-12, label);
  expect(receipt.estimated_absolute_error_bound > 0.0, label);
  expect(receipt.estimated_absolute_error_bound <=
             receipt.requested_absolute_tolerance,
         label);
}

void test_rabi() {
  q::RabiRequestV1 request{};
  request.context = context();
  request.rabi_angular_frequency_radians_per_second = 2.0;
  request.duration_seconds = std::numbers::pi_v<double> / 2.0;
  q::RabiResultV1 result{};
  expect_status(q::solve_rabi_probability(request, result),
                q::ScalarSolveStatus::Ready, "Rabi resonant status");
  expect_near(result.transition_probability, 1.0, 1.0e-14,
              "Rabi resonant pi pulse");
  expect_receipt(result.receipt, q::ScalarLawV1::TwoStateRabi, 2U,
                 "Rabi receipt");

  request.duration_seconds = 0.0;
  expect_status(q::solve_rabi_probability(request, result),
                q::ScalarSolveStatus::Ready, "Rabi zero time status");
  expect_near(result.transition_probability, 0.0, 0.0, "Rabi zero time");

  request.duration_seconds = 0.7;
  request.detuning_angular_frequency_radians_per_second = 3.0;
  q::RabiResultV1 positive{};
  expect_status(q::solve_rabi_probability(request, positive),
                q::ScalarSolveStatus::Ready, "Rabi positive detuning");
  request.detuning_angular_frequency_radians_per_second = -3.0;
  q::RabiResultV1 negative{};
  expect_status(q::solve_rabi_probability(request, negative),
                q::ScalarSolveStatus::Ready, "Rabi negative detuning");
  expect_near(positive.transition_probability, negative.transition_probability,
              1.0e-15, "Rabi detuning symmetry");
  expect(positive.transition_probability >= 0.0 &&
             positive.transition_probability <= 1.0,
         "Rabi probability bounds");
}

void test_interference() {
  q::InterferenceRequestV1 request{};
  request.context = context();
  request.first_path_intensity = 1.0;
  request.second_path_intensity = 1.0;
  q::InterferenceResultV1 result{};
  expect_status(q::solve_interference_intensity(request, result),
                q::ScalarSolveStatus::Ready,
                "interference constructive status");
  expect_near(result.normalized_intensity, 1.0, 1.0e-15,
              "interference constructive");
  expect_receipt(result.receipt, q::ScalarLawV1::TwoPathInterference, 2U,
                 "interference receipt");

  request.relative_phase_radians = std::numbers::pi_v<double>;
  expect_status(q::solve_interference_intensity(request, result),
                q::ScalarSolveStatus::Ready,
                "interference destructive status");
  expect_near(result.normalized_intensity, 0.0, 1.0e-15,
              "interference destructive");

  request.first_path_intensity = 4.0;
  request.second_path_intensity = 1.0;
  expect_status(q::solve_interference_intensity(request, result),
                q::ScalarSolveStatus::Ready,
                "interference unequal status");
  expect_near(result.normalized_intensity, 1.0 / 9.0, 1.0e-15,
              "interference unequal destructive");
  const double first_order = result.normalized_intensity;
  request.first_path_intensity = 1.0;
  request.second_path_intensity = 4.0;
  expect_status(q::solve_interference_intensity(request, result),
                q::ScalarSolveStatus::Ready,
                "interference swap status");
  expect_near(result.normalized_intensity, first_order, 1.0e-15,
              "interference path symmetry");
  expect(result.normalized_intensity >= 0.0 &&
             result.normalized_intensity <= 1.0,
         "interference normalized bounds");
}

[[nodiscard]] q::BarrierRequestV1 barrier_request(double energy,
                                                  double width) {
  q::BarrierRequestV1 request{};
  request.context = context();
  request.incident_energy_joules = energy;
  request.barrier_height_joules = 1.0;
  request.barrier_width_meters = width;
  request.particle_mass_kilograms = 0.5;
  request.reduced_planck_joule_seconds = 1.0;
  return request;
}

[[nodiscard]] double transmission(double energy, double width) {
  const q::BarrierRequestV1 request = barrier_request(energy, width);
  q::BarrierResultV1 result{};
  expect_status(q::solve_rectangular_barrier(request, result),
                q::ScalarSolveStatus::Ready, "barrier helper status");
  return result.transmission_probability;
}

void test_barrier() {
  q::BarrierRequestV1 request = barrier_request(1.0, 1.0);
  q::BarrierResultV1 result{};
  expect_status(q::solve_rectangular_barrier(request, result),
                q::ScalarSolveStatus::Ready, "barrier threshold status");
  expect_near(result.transmission_probability, 0.8, 1.0e-14,
              "barrier threshold analytic limit");
  expect_receipt(result.receipt, q::ScalarLawV1::RectangularBarrier, 1U,
                 "barrier receipt");

  expect_near(transmission(0.5, 0.0), 1.0, 0.0,
              "zero-width barrier transparent");
  expect_near(transmission(0.0, 1.0), 0.0, 0.0,
              "zero-energy finite barrier opaque");
  const double narrow = transmission(0.5, 0.5);
  const double medium = transmission(0.5, 1.0);
  const double wide = transmission(0.5, 2.0);
  expect(narrow > medium && medium > wide,
         "sub-barrier transmission decreases with width");

  const double below = transmission(1.0 - 1.0e-7, 1.0);
  const double above = transmission(1.0 + 1.0e-7, 1.0);
  expect_near(below, 0.8, 1.0e-7, "barrier below-threshold continuity");
  expect_near(above, 0.8, 1.0e-7, "barrier above-threshold continuity");

  for (const double energy : std::array<double, 6>{0.01, 0.25, 0.75, 1.0,
                                                    1.5, 4.0}) {
    const double value = transmission(energy, 1.0);
    expect(value >= 0.0 && value <= 1.0,
           "barrier probability/current-like bounds");
  }

  request = barrier_request(0.5, 1.0e308);
  expect_status(q::solve_rectangular_barrier(request, result),
                q::ScalarSolveStatus::Ready, "barrier log-safe status");
  expect_near(result.transmission_probability, 0.0, 0.0,
              "barrier log-safe opaque limit");
}

void test_dephasing() {
  q::PureDephasingRequestV1 request{};
  request.context = context();
  request.population_zero = 0.5;
  request.population_one = 0.5;
  request.coherence_real = 0.5;
  q::PureDephasingResultV1 result{};
  expect_status(q::solve_pure_dephasing(request, result),
                q::ScalarSolveStatus::Ready, "dephasing identity status");
  expect_near(result.coherence_real, 0.5, 1.0e-15,
              "dephasing zero-rate coherence");
  expect_near(result.trace, 1.0, 0.0, "dephasing identity trace");
  expect_near(result.purity, 1.0, 1.0e-15,
              "dephasing identity purity");
  expect_receipt(result.receipt, q::ScalarLawV1::PureDephasing, 2U,
                 "dephasing receipt");

  request.dephasing_rate_per_second = std::log(2.0);
  request.duration_seconds = 1.0;
  expect_status(q::solve_pure_dephasing(request, result),
                q::ScalarSolveStatus::Ready, "dephasing half status");
  expect_near(result.population_zero, 0.5, 0.0,
              "dephasing preserves population zero");
  expect_near(result.population_one, 0.5, 0.0,
              "dephasing preserves population one");
  expect_near(result.coherence_real, 0.25, 1.0e-15,
              "dephasing half coherence");
  expect_near(result.purity, 0.625, 1.0e-15,
              "dephasing mixed-state purity");

  request.dephasing_rate_per_second =
      std::numeric_limits<double>::max();
  request.duration_seconds = std::numeric_limits<double>::max();
  expect_status(q::solve_pure_dephasing(request, result),
                q::ScalarSolveStatus::Ready,
                "dephasing overflow-safe limit status");
  expect_near(result.coherence_real, 0.0, 0.0,
              "dephasing complete limit coherence");
  expect_near(result.trace, 1.0, 0.0,
              "dephasing complete limit trace");
  expect_near(result.purity, 0.5, 1.0e-15,
              "dephasing complete limit purity");
}

void test_rejection_and_atomicity() {
  q::RabiRequestV1 rabi{};
  rabi.context = context();
  rabi.rabi_angular_frequency_radians_per_second = 1.0;
  rabi.duration_seconds = 1.0;
  q::RabiResultV1 rabi_output{};
  rabi_output.transition_probability = 0.375;
  rabi_output.receipt.work_units = 777U;
  rabi.context.cancel_requested = 1U;
  expect_status(q::solve_rabi_probability(rabi, rabi_output),
                q::ScalarSolveStatus::Cancelled, "Rabi cancellation");
  expect(rabi_output.transition_probability == 0.375 &&
             rabi_output.receipt.work_units == 777U,
         "Rabi cancelled output atomicity");

  rabi.context.cancel_requested = 2U;
  expect_status(q::solve_rabi_probability(rabi, rabi_output),
                q::ScalarSolveStatus::InvalidCancellation,
                "Rabi invalid cancellation value");
  rabi.context.cancel_requested = 0U;
  rabi.rabi_angular_frequency_radians_per_second =
      std::numeric_limits<double>::infinity();
  expect_status(q::solve_rabi_probability(rabi, rabi_output),
                q::ScalarSolveStatus::NonFiniteInput,
                "Rabi nonfinite rejection");
  expect(rabi_output.transition_probability == 0.375 &&
             rabi_output.receipt.work_units == 777U,
         "Rabi invalid output atomicity");

  rabi.rabi_angular_frequency_radians_per_second =
      std::numeric_limits<double>::max();
  rabi.duration_seconds = 4.0;
  expect_status(q::solve_rabi_probability(rabi, rabi_output),
                q::ScalarSolveStatus::NumericalOverflow,
                "Rabi overflow rejection");
  expect(rabi_output.transition_probability == 0.375 &&
             rabi_output.receipt.work_units == 777U,
         "Rabi overflow output atomicity");

  q::InterferenceRequestV1 interference{};
  interference.context = context();
  interference.first_path_intensity = 0.0;
  interference.second_path_intensity = 0.0;
  q::InterferenceResultV1 interference_output{};
  interference_output.normalized_intensity = 0.625;
  expect_status(q::solve_interference_intensity(interference,
                                                interference_output),
                q::ScalarSolveStatus::DomainError,
                "interference zero-input rejection");
  expect(interference_output.normalized_intensity == 0.625,
         "interference output atomicity");

  q::BarrierRequestV1 barrier = barrier_request(-1.0, 1.0);
  q::BarrierResultV1 barrier_output{};
  barrier_output.transmission_probability = 0.25;
  expect_status(q::solve_rectangular_barrier(barrier, barrier_output),
                q::ScalarSolveStatus::DomainError,
                "barrier negative-energy rejection");
  expect(barrier_output.transmission_probability == 0.25,
         "barrier output atomicity");

  q::PureDephasingRequestV1 dephasing{};
  dephasing.context = context();
  dephasing.population_zero = 0.5;
  dephasing.population_one = 0.5;
  dephasing.coherence_real = 0.6;
  q::PureDephasingResultV1 dephasing_output{};
  dephasing_output.purity = 0.75;
  expect_status(q::solve_pure_dephasing(dephasing, dephasing_output),
                q::ScalarSolveStatus::DomainError,
                "dephasing positivity rejection");
  expect(dephasing_output.purity == 0.75,
         "dephasing output atomicity");

  q::ScalarSolveContextV1 invalid_context = context();
  invalid_context.identity.law_generation_head = 0U;
  rabi = {};
  rabi.context = invalid_context;
  expect_status(q::solve_rabi_probability(rabi, rabi_output),
                q::ScalarSolveStatus::InvalidIdentity,
                "missing law identity rejection");

  rabi.context = context(1.0e-18);
  rabi.rabi_angular_frequency_radians_per_second = 2.0;
  rabi.duration_seconds = 1.0;
  expect_status(q::solve_rabi_probability(rabi, rabi_output),
                q::ScalarSolveStatus::PrecisionNotMet,
                "declared tolerance enforcement");
  expect(rabi_output.transition_probability == 0.375 &&
             rabi_output.receipt.work_units == 777U,
         "precision rejection output atomicity");
}

} // namespace

int main() {
  test_rabi();
  test_interference();
  test_barrier();
  test_dephasing();
  test_rejection_and_atomicity();
  std::cout << "quantum_scalar_v1_test: PASS\n";
  return 0;
}
