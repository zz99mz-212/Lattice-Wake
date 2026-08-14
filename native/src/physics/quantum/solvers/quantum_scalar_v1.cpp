#include "physics/quantum/solvers/quantum_scalar_v1.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace latticewake::physics::quantum::solvers {
namespace {

constexpr double kEpsilon = std::numeric_limits<double>::epsilon();
constexpr double kLogTwo = 0.693147180559945309417232121458176568;
constexpr double kLogFour = 1.38629436111989061883446424291635314;
constexpr double kLogMaximum = 709.782712893383973096206318587;
constexpr double kMaximumResolvedOscillatoryPhase = 100'000'000.0;

[[nodiscard]] bool finite(double value) noexcept {
  return std::isfinite(value);
}

[[nodiscard]] ScalarSolveStatus
validate_context(const ScalarSolveContextV1 &context) noexcept {
  if (context.cancel_requested > 1U)
    return ScalarSolveStatus::InvalidCancellation;
  if (context.cancel_requested == 1U) return ScalarSolveStatus::Cancelled;
  if (context.identity.model_id == 0U ||
      context.identity.model_version == 0U ||
      context.identity.law_generation_head == 0U ||
      context.identity.source_receipt_id == 0U)
    return ScalarSolveStatus::InvalidIdentity;
  if (!finite(context.absolute_tolerance) ||
      context.absolute_tolerance <= 0.0 ||
      context.absolute_tolerance > 1.0)
    return ScalarSolveStatus::InvalidTolerance;
  return ScalarSolveStatus::Ready;
}

[[nodiscard]] double clamp_probability(double value) noexcept {
  return std::clamp(value, 0.0, 1.0);
}

[[nodiscard]] ScalarSolverReceiptV1
make_receipt(const ScalarSolveContextV1 &context, ScalarLawV1 law,
             std::uint16_t basis_dimension,
             std::uint16_t active_scalar_count, std::uint64_t work_units,
             double error_bound) noexcept {
  ScalarSolverReceiptV1 receipt{};
  receipt.identity = context.identity;
  receipt.law = law;
  receipt.basis_dimension = basis_dimension;
  receipt.active_scalar_count = active_scalar_count;
  receipt.work_units = work_units;
  receipt.requested_absolute_tolerance = context.absolute_tolerance;
  receipt.estimated_absolute_error_bound = error_bound;
  return receipt;
}

[[nodiscard]] ScalarSolveStatus accept_error(double error_bound,
                                             double tolerance) noexcept {
  if (!finite(error_bound)) return ScalarSolveStatus::NumericalOverflow;
  if (error_bound > tolerance) return ScalarSolveStatus::PrecisionNotMet;
  return ScalarSolveStatus::Ready;
}

// Returns 1/(1+exp(log_term)) without overflowing either exponential.
[[nodiscard]] double logistic_transmission(double log_term) noexcept {
  if (log_term == std::numeric_limits<double>::infinity()) return 0.0;
  if (log_term > 0.0) {
    const double inverse = std::exp(-log_term);
    return inverse / (1.0 + inverse);
  }
  const double term = std::exp(log_term);
  return 1.0 / (1.0 + term);
}

[[nodiscard]] double log_hyperbolic_sinc(double value) noexcept {
  if (value < 1.0e-4) {
    const double square = value * value;
    return std::log1p(square / 6.0 + square * square / 120.0);
  }
  if (value < 20.0) return std::log(std::sinh(value) / value);
  // log(sinh(x)/x), arranged so sinh(x) itself never overflows.
  return value - kLogTwo - std::log(value) +
         std::log1p(-std::exp(-2.0 * value));
}

[[nodiscard]] double ordinary_sinc(double value) noexcept {
  if (std::abs(value) < 1.0e-4) {
    const double square = value * value;
    return 1.0 - square / 6.0 + square * square / 120.0;
  }
  return std::sin(value) / value;
}

} // namespace

ScalarSolveStatus solve_rabi_probability(const RabiRequestV1 &request,
                                         RabiResultV1 &output) noexcept {
  const ScalarSolveStatus context_status = validate_context(request.context);
  if (context_status != ScalarSolveStatus::Ready) return context_status;
  const double omega = request.rabi_angular_frequency_radians_per_second;
  const double detuning =
      request.detuning_angular_frequency_radians_per_second;
  const double duration = request.duration_seconds;
  if (!finite(omega) || !finite(detuning) || !finite(duration))
    return ScalarSolveStatus::NonFiniteInput;
  if (omega < 0.0 || duration < 0.0)
    return ScalarSolveStatus::DomainError;

  const double generalized = std::hypot(omega, detuning);
  if (!finite(generalized)) return ScalarSolveStatus::NumericalOverflow;

  double probability = 0.0;
  double phase = 0.0;
  if (generalized > 0.0 && duration > 0.0) {
    phase = 0.5 * generalized * duration;
    if (!finite(phase)) return ScalarSolveStatus::NumericalOverflow;
    const double reduced_phase =
        std::remainder(phase, std::numbers::pi_v<double>);
    const double oscillation = std::sin(reduced_phase);
    const double coupling_fraction = omega / generalized;
    probability = coupling_fraction * coupling_fraction * oscillation *
                  oscillation;
  }

  const double error_bound =
      48.0 * kEpsilon * (1.0 + std::abs(phase));
  const ScalarSolveStatus error_status =
      accept_error(error_bound, request.context.absolute_tolerance);
  if (error_status != ScalarSolveStatus::Ready) return error_status;
  if (!finite(probability)) return ScalarSolveStatus::NumericalOverflow;

  RabiResultV1 candidate{};
  candidate.transition_probability = clamp_probability(probability);
  candidate.receipt = make_receipt(request.context, ScalarLawV1::TwoStateRabi,
                                   2U, 2U, 14U, error_bound);
  output = candidate;
  return ScalarSolveStatus::Ready;
}

ScalarSolveStatus
solve_interference_intensity(const InterferenceRequestV1 &request,
                             InterferenceResultV1 &output) noexcept {
  const ScalarSolveStatus context_status = validate_context(request.context);
  if (context_status != ScalarSolveStatus::Ready) return context_status;
  const double first = request.first_path_intensity;
  const double second = request.second_path_intensity;
  const double phase = request.relative_phase_radians;
  if (!finite(first) || !finite(second) || !finite(phase))
    return ScalarSolveStatus::NonFiniteInput;
  if (first < 0.0 || second < 0.0 || (first == 0.0 && second == 0.0))
    return ScalarSolveStatus::DomainError;

  const double scale = std::max(first, second);
  const double first_amplitude = std::sqrt(first / scale);
  const double second_amplitude = std::sqrt(second / scale);
  const double denominator =
      (first_amplitude + second_amplitude) *
      (first_amplitude + second_amplitude);
  const double reduced_phase =
      std::remainder(phase, 2.0 * std::numbers::pi_v<double>);
  const double numerator =
      first_amplitude * first_amplitude +
      second_amplitude * second_amplitude +
      2.0 * first_amplitude * second_amplitude * std::cos(reduced_phase);
  const double normalized = numerator / denominator;
  const double error_bound =
      40.0 * kEpsilon * (1.0 + std::abs(phase));
  const ScalarSolveStatus error_status =
      accept_error(error_bound, request.context.absolute_tolerance);
  if (error_status != ScalarSolveStatus::Ready) return error_status;
  if (!finite(normalized)) return ScalarSolveStatus::NumericalOverflow;

  InterferenceResultV1 candidate{};
  candidate.normalized_intensity = clamp_probability(normalized);
  candidate.receipt =
      make_receipt(request.context, ScalarLawV1::TwoPathInterference, 2U, 2U,
                   17U, error_bound);
  output = candidate;
  return ScalarSolveStatus::Ready;
}

ScalarSolveStatus
solve_rectangular_barrier(const BarrierRequestV1 &request,
                          BarrierResultV1 &output) noexcept {
  const ScalarSolveStatus context_status = validate_context(request.context);
  if (context_status != ScalarSolveStatus::Ready) return context_status;
  const double energy = request.incident_energy_joules;
  const double height = request.barrier_height_joules;
  const double width = request.barrier_width_meters;
  const double mass = request.particle_mass_kilograms;
  const double hbar = request.reduced_planck_joule_seconds;
  if (!finite(energy) || !finite(height) || !finite(width) || !finite(mass) ||
      !finite(hbar))
    return ScalarSolveStatus::NonFiniteInput;
  if (energy < 0.0 || height <= 0.0 || width < 0.0 || mass <= 0.0 ||
      hbar <= 0.0)
    return ScalarSolveStatus::DomainError;

  double transmission = 0.0;
  double conditioning = 1.0;
  if (width == 0.0) {
    transmission = 1.0;
  } else if (energy == 0.0) {
    transmission = 0.0;
  } else {
    // alpha = a*sqrt(2*m*V)/hbar. Its logarithm avoids underflow in SI
    // products and permits a log-safe evanescent branch.
    const double log_alpha =
        std::log(width) +
        0.5 * (kLogTwo + std::log(mass) + std::log(height)) -
        std::log(hbar);
    const double log_y = std::log(energy) - std::log(height);
    if (!finite(log_alpha) || !finite(log_y))
      return ScalarSolveStatus::NumericalOverflow;

    double log_term = 0.0;
    if (energy == height) {
      log_term = 2.0 * log_alpha - kLogFour;
    } else if (energy < height) {
      const double y = std::exp(log_y);
      const double delta = (y == 0.0) ? 1.0 : 1.0 - y;
      const double log_x = log_alpha + 0.5 * std::log(delta);
      if (log_x > kLogMaximum) {
        log_term = std::numeric_limits<double>::infinity();
      } else {
        const double x = std::exp(log_x);
        log_term = 2.0 * log_alpha - kLogFour - log_y +
                   2.0 * log_hyperbolic_sinc(x);
        conditioning = 1.0 + std::min(x, 1'000'000.0);
      }
    } else {
      const double y = std::exp(log_y);
      if (!finite(y)) return ScalarSolveStatus::NumericalOverflow;
      const double delta = y - 1.0;
      const double log_x = log_alpha + 0.5 * std::log(delta);
      if (!finite(log_x) || log_x > kLogMaximum)
        return ScalarSolveStatus::NumericalOverflow;
      const double x = std::exp(log_x);
      if (!finite(x)) return ScalarSolveStatus::NumericalOverflow;
      if (x > kMaximumResolvedOscillatoryPhase)
        return ScalarSolveStatus::PrecisionNotMet;
      const double sinc = ordinary_sinc(x);
      if (sinc == 0.0) {
        transmission = 1.0;
      } else {
        log_term = 2.0 * log_alpha - kLogFour - log_y +
                   2.0 * std::log(std::abs(sinc));
      }
      conditioning = 1.0 + x;
    }
    if (!(energy > height && transmission == 1.0))
      transmission = logistic_transmission(log_term);
  }

  // The phase conditioning is a relative contribution to the transmitted
  // branch. Deeply evanescent results therefore retain a small absolute error
  // bound instead of inheriting the enormous relative condition number.
  const double error_bound =
      96.0 * kEpsilon * std::max(1.0, conditioning * transmission);
  const ScalarSolveStatus error_status =
      accept_error(error_bound, request.context.absolute_tolerance);
  if (error_status != ScalarSolveStatus::Ready) return error_status;
  if (!finite(transmission)) return ScalarSolveStatus::NumericalOverflow;

  BarrierResultV1 candidate{};
  candidate.transmission_probability = clamp_probability(transmission);
  candidate.receipt =
      make_receipt(request.context, ScalarLawV1::RectangularBarrier, 1U, 1U,
                   32U, error_bound);
  output = candidate;
  return ScalarSolveStatus::Ready;
}

ScalarSolveStatus
solve_pure_dephasing(const PureDephasingRequestV1 &request,
                     PureDephasingResultV1 &output) noexcept {
  const ScalarSolveStatus context_status = validate_context(request.context);
  if (context_status != ScalarSolveStatus::Ready) return context_status;
  const double p0 = request.population_zero;
  const double p1 = request.population_one;
  const double coherence_real = request.coherence_real;
  const double coherence_imaginary = request.coherence_imaginary;
  const double rate = request.dephasing_rate_per_second;
  const double duration = request.duration_seconds;
  if (!finite(p0) || !finite(p1) || !finite(coherence_real) ||
      !finite(coherence_imaginary) || !finite(rate) || !finite(duration))
    return ScalarSolveStatus::NonFiniteInput;
  if (p0 < 0.0 || p1 < 0.0 || p0 > 1.0 || p1 > 1.0 || rate < 0.0 ||
      duration < 0.0)
    return ScalarSolveStatus::DomainError;
  const double trace = p0 + p1;
  if (!finite(trace) ||
      std::abs(trace - 1.0) > request.context.absolute_tolerance)
    return ScalarSolveStatus::DomainError;
  const double maximum_coherence = std::sqrt(p0 * p1);
  const double input_coherence = std::hypot(coherence_real, coherence_imaginary);
  if (!finite(input_coherence)) return ScalarSolveStatus::NumericalOverflow;
  if (input_coherence > maximum_coherence)
    return ScalarSolveStatus::DomainError;

  double attenuation = 1.0;
  if (rate > 0.0 && duration > 0.0) {
    const double log_exponent = std::log(rate) + std::log(duration);
    if (!finite(log_exponent)) return ScalarSolveStatus::NumericalOverflow;
    if (log_exponent > kLogMaximum) {
      attenuation = 0.0;
    } else {
      const double exponent = std::exp(log_exponent);
      attenuation = (exponent > -std::log(std::numeric_limits<double>::denorm_min()))
                        ? 0.0
                        : std::exp(-exponent);
    }
  }

  const double output_real = coherence_real * attenuation;
  const double output_imaginary = coherence_imaginary * attenuation;
  const double purity = p0 * p0 + p1 * p1 +
                        2.0 * (output_real * output_real +
                               output_imaginary * output_imaginary);
  if (!finite(purity) || purity < 0.0 ||
      purity > trace * trace + request.context.absolute_tolerance)
    return ScalarSolveStatus::NumericalOverflow;
  const double error_bound = 64.0 * kEpsilon;
  const ScalarSolveStatus error_status =
      accept_error(error_bound, request.context.absolute_tolerance);
  if (error_status != ScalarSolveStatus::Ready) return error_status;

  PureDephasingResultV1 candidate{};
  candidate.population_zero = p0;
  candidate.population_one = p1;
  candidate.coherence_real = output_real;
  candidate.coherence_imaginary = output_imaginary;
  candidate.trace = trace;
  candidate.purity = purity;
  candidate.receipt =
      make_receipt(request.context, ScalarLawV1::PureDephasing, 2U, 4U, 20U,
                   error_bound);
  output = candidate;
  return ScalarSolveStatus::Ready;
}

} // namespace latticewake::physics::quantum::solvers
