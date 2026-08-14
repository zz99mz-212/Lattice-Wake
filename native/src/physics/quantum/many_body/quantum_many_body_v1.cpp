#include "physics/quantum/many_body/quantum_many_body_v1.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numeric>
#include <numbers>

namespace latticewake::physics::quantum::many_body {
namespace {

constexpr std::uint32_t kMaximumBasisDimension =
    1U << kMaximumExactSpinSites;
constexpr double kMachineEpsilon = std::numeric_limits<double>::epsilon();
constexpr double kMaximumResolvedPhase = 1.0e10;
using Complex = std::complex<double>;
using State = std::array<Complex, kMaximumBasisDimension>;
using Samples = std::array<double, kMaximumFloquetCycles>;

struct SpectrumDiagnostic final {
  double amplitude = 0.0;
  double contrast = 0.0;
};

struct VariantDiagnostic final {
  SpectrumDiagnostic spectrum{};
  double final_heating = 0.0;
  double maximum_norm_deviation = 0.0;
  double initial_energy = 0.0;
  double final_energy = 0.0;
  std::uint16_t lifetime = 0U;
  std::uint64_t work_units = 0U;
};

[[nodiscard]] bool finite(double value) noexcept {
  return std::isfinite(value);
}

[[nodiscard]] ManyBodyStatusV1
validate_context(const ManyBodySolveContextV1 &context) noexcept {
  if (context.cancel_requested > 1U)
    return ManyBodyStatusV1::InvalidCancellation;
  if (context.cancel_requested == 1U) return ManyBodyStatusV1::Cancelled;
  if (context.identity.model_id == 0U ||
      context.identity.model_version == 0U ||
      context.identity.law_generation_head == 0U ||
      context.identity.source_receipt_id == 0U)
    return ManyBodyStatusV1::InvalidIdentity;
  if (!finite(context.absolute_tolerance) ||
      context.absolute_tolerance <= 0.0 || context.absolute_tolerance > 1.0)
    return ManyBodyStatusV1::InvalidTolerance;
  return ManyBodyStatusV1::Ready;
}

[[nodiscard]] std::uint32_t basis_dimension(std::uint8_t sites) noexcept {
  return 1U << sites;
}

[[nodiscard]] int spin_z(std::uint32_t basis,
                         std::uint8_t site) noexcept {
  return ((basis >> site) & 1U) == 0U ? 1 : -1;
}

[[nodiscard]] std::uint8_t bond_count(const FloquetSpinRequestV1 &request) {
  return request.boundary == SpinBoundaryV1::Periodic
             ? request.site_count
             : static_cast<std::uint8_t>(request.site_count - 1U);
}

[[nodiscard]] std::uint64_t estimated_work_units(
    const FloquetSpinRequestV1 &request) noexcept {
  const std::uint64_t dimension = basis_dimension(request.site_count);
  const std::uint64_t sites = request.site_count;
  const std::uint64_t initial_observation = dimension * (sites * 3U + 12U);
  const std::uint64_t per_cycle =
      dimension * (sites * 15U + 20U) + 18U;
  const std::uint64_t variants = request.perturbation_count + 2U;
  return variants *
         (initial_observation +
          static_cast<std::uint64_t>(request.cycles) * per_cycle);
}

[[nodiscard]] double diagonal_energy(
    const FloquetSpinRequestV1 &request, std::uint32_t basis) noexcept {
  double energy = 0.0;
  const std::uint8_t bonds = bond_count(request);
  for (std::uint8_t site = 0U; site < bonds; ++site) {
    const std::uint8_t neighbour = static_cast<std::uint8_t>(
        (static_cast<std::uint16_t>(site) + 1U) % request.site_count);
    energy += request.interaction_joules[site] *
              static_cast<double>(spin_z(basis, site) *
                                  spin_z(basis, neighbour));
  }
  for (std::uint8_t site = 0U; site < request.site_count; ++site) {
    energy += request.longitudinal_field_joules[site] *
              static_cast<double>(spin_z(basis, site));
  }
  return energy;
}

[[nodiscard]] ManyBodyStatusV1 validate_request(
    const FloquetSpinRequestV1 &request, bool &interactions_present) noexcept {
  const ManyBodyStatusV1 context_status = validate_context(request.context);
  if (context_status != ManyBodyStatusV1::Ready) return context_status;
  if (request.site_count < 2U ||
      request.site_count > kMaximumExactSpinSites)
    return request.site_count > kMaximumExactSpinSites
               ? ManyBodyStatusV1::CapacityExceeded
               : ManyBodyStatusV1::InvalidDimension;
  if (request.boundary != SpinBoundaryV1::Open &&
      request.boundary != SpinBoundaryV1::Periodic)
    return ManyBodyStatusV1::InvalidBoundary;
  if (request.boundary == SpinBoundaryV1::Periodic && request.site_count < 3U)
    return ManyBodyStatusV1::InvalidBoundary;
  if (request.initial_state != ProductStateV1::AllPositiveZ &&
      request.initial_state != ProductStateV1::NeelPositiveZFirst)
    return ManyBodyStatusV1::InvalidDimension;

  const std::array<double, 5U> drive_values{
      request.reduced_planck_joule_seconds,
      request.interaction_duration_seconds, request.pulse_duration_seconds,
      request.drive_period_seconds,
      request.pulse_angular_frequency_radians_per_second};
  for (const double value : drive_values) {
    if (!finite(value)) return ManyBodyStatusV1::NonFiniteInput;
  }
  if (request.reduced_planck_joule_seconds <= 0.0 ||
      request.interaction_duration_seconds <= 0.0 ||
      request.pulse_duration_seconds <= 0.0 ||
      request.drive_period_seconds <= 0.0 ||
      request.pulse_angular_frequency_radians_per_second <= 0.0)
    return ManyBodyStatusV1::InvalidDrive;
  const double composed_period = request.interaction_duration_seconds +
                                 request.pulse_duration_seconds;
  if (!finite(composed_period)) return ManyBodyStatusV1::NumericalOverflow;
  if (std::abs(composed_period - request.drive_period_seconds) >
      request.context.absolute_tolerance)
    return ManyBodyStatusV1::InvalidDrive;

  if (request.cycles < 4U || request.cycles > kMaximumFloquetCycles ||
      (request.cycles % 2U) != 0U)
    return request.cycles > kMaximumFloquetCycles
               ? ManyBodyStatusV1::CapacityExceeded
               : ManyBodyStatusV1::InvalidDiagnostic;
  if (request.perturbation_count == 0U ||
      request.perturbation_count > kMaximumPerturbationPoints)
    return request.perturbation_count > kMaximumPerturbationPoints
               ? ManyBodyStatusV1::CapacityExceeded
               : ManyBodyStatusV1::InvalidPerturbationSweep;

  bool has_zero_perturbation = false;
  for (std::uint8_t index = 0U; index < kMaximumPerturbationPoints; ++index) {
    const double value =
        request.pulse_frequency_fractional_perturbations[index];
    if (!finite(value)) return ManyBodyStatusV1::NonFiniteInput;
    if (index < request.perturbation_count) {
      if (value <= -1.0) return ManyBodyStatusV1::InvalidPerturbationSweep;
      has_zero_perturbation = has_zero_perturbation || value == 0.0;
    } else if (value != 0.0) {
      return ManyBodyStatusV1::InvalidPerturbationSweep;
    }
  }
  if (!has_zero_perturbation)
    return ManyBodyStatusV1::InvalidPerturbationSweep;

  if (request.maximum_scratch_bytes < sizeof(State) ||
      request.maximum_work_units == 0U)
    return ManyBodyStatusV1::CapacityExceeded;
  if (estimated_work_units(request) > request.maximum_work_units)
    return ManyBodyStatusV1::CapacityExceeded;

  const std::array<double, 5U> diagnostic_values{
      request.minimum_subharmonic_amplitude,
      request.minimum_spectral_contrast, request.lifetime_response_floor,
      request.maximum_final_heating_indicator,
      request.context.absolute_tolerance};
  for (const double value : diagnostic_values) {
    if (!finite(value)) return ManyBodyStatusV1::NonFiniteInput;
  }
  if (request.minimum_subharmonic_amplitude < 0.0 ||
      request.minimum_subharmonic_amplitude > 1.0 ||
      request.minimum_spectral_contrast < 1.0 ||
      request.lifetime_response_floor < 0.0 ||
      request.lifetime_response_floor > 1.0 ||
      request.maximum_final_heating_indicator < 0.0 ||
      request.maximum_final_heating_indicator > 1.0 ||
      request.minimum_lifetime_cycles == 0U ||
      request.minimum_lifetime_cycles > request.cycles ||
      request.minimum_rigid_perturbation_points == 0U ||
      request.minimum_rigid_perturbation_points > request.perturbation_count)
    return ManyBodyStatusV1::InvalidDiagnostic;

  interactions_present = false;
  const std::uint8_t bonds = bond_count(request);
  for (std::uint8_t site = 0U; site < kMaximumExactSpinSites; ++site) {
    const double interaction = request.interaction_joules[site];
    const double field = request.longitudinal_field_joules[site];
    if (!finite(interaction) || !finite(field))
      return ManyBodyStatusV1::NonFiniteInput;
    if (site >= bonds && interaction != 0.0)
      return ManyBodyStatusV1::InvalidDimension;
    if (site >= request.site_count && field != 0.0)
      return ManyBodyStatusV1::InvalidDimension;
    if (site < bonds && interaction != 0.0) interactions_present = true;
  }

  double energy_bound = 0.0;
  for (std::uint8_t site = 0U; site < bonds; ++site)
    energy_bound += std::abs(request.interaction_joules[site]);
  for (std::uint8_t site = 0U; site < request.site_count; ++site)
    energy_bound += std::abs(request.longitudinal_field_joules[site]);
  if (!finite(energy_bound)) return ManyBodyStatusV1::NumericalOverflow;
  const double interaction_phase_bound =
      energy_bound * request.interaction_duration_seconds /
      request.reduced_planck_joule_seconds;
  const double pulse_phase_bound =
      request.pulse_angular_frequency_radians_per_second *
      request.pulse_duration_seconds;
  if (!finite(interaction_phase_bound) || !finite(pulse_phase_bound))
    return ManyBodyStatusV1::NumericalOverflow;
  if (interaction_phase_bound > kMaximumResolvedPhase ||
      pulse_phase_bound > kMaximumResolvedPhase)
    return ManyBodyStatusV1::PrecisionNotMet;
  return ManyBodyStatusV1::Ready;
}

void initialize_product_state(const FloquetSpinRequestV1 &request,
                              std::uint32_t dimension,
                              State &state) noexcept {
  std::fill_n(state.begin(), dimension, Complex{0.0, 0.0});
  std::uint32_t initial_index = 0U;
  if (request.initial_state == ProductStateV1::NeelPositiveZFirst) {
    for (std::uint8_t site = 1U; site < request.site_count; site += 2U)
      initial_index |= 1U << site;
  }
  state[initial_index] = Complex{1.0, 0.0};
}

[[nodiscard]] ManyBodyStatusV1 apply_diagonal_step(
    const FloquetSpinRequestV1 &request, std::uint32_t dimension,
    State &state, std::uint64_t &work_units) noexcept {
  for (std::uint32_t basis = 0U; basis < dimension; ++basis) {
    const double energy = diagonal_energy(request, basis);
    const double phase = -energy * request.interaction_duration_seconds /
                         request.reduced_planck_joule_seconds;
    if (!finite(energy) || !finite(phase))
      return ManyBodyStatusV1::NumericalOverflow;
    if (std::abs(phase) > kMaximumResolvedPhase)
      return ManyBodyStatusV1::PrecisionNotMet;
    const double reduced =
        std::remainder(phase, 2.0 * std::numbers::pi_v<double>);
    state[basis] *= Complex{std::cos(reduced), std::sin(reduced)};
  }
  work_units += static_cast<std::uint64_t>(dimension) *
                (static_cast<std::uint64_t>(request.site_count) * 4U + 8U);
  return ManyBodyStatusV1::Ready;
}

[[nodiscard]] ManyBodyStatusV1 apply_transverse_step(
    const FloquetSpinRequestV1 &request, double fractional_perturbation,
    std::uint32_t dimension, State &state,
    std::uint64_t &work_units) noexcept {
  const double angle =
      0.5 * request.pulse_angular_frequency_radians_per_second *
      (1.0 + fractional_perturbation) * request.pulse_duration_seconds;
  if (!finite(angle)) return ManyBodyStatusV1::NumericalOverflow;
  if (std::abs(angle) > kMaximumResolvedPhase)
    return ManyBodyStatusV1::PrecisionNotMet;
  const double reduced =
      std::remainder(angle, 2.0 * std::numbers::pi_v<double>);
  const double cosine = std::cos(reduced);
  const double sine = std::sin(reduced);
  const Complex minus_i_sine{0.0, -sine};
  for (std::uint8_t site = 0U; site < request.site_count; ++site) {
    const std::uint32_t stride = 1U << site;
    const std::uint32_t block = stride << 1U;
    for (std::uint32_t start = 0U; start < dimension; start += block) {
      for (std::uint32_t offset = 0U; offset < stride; ++offset) {
        const std::uint32_t first = start + offset;
        const std::uint32_t second = first + stride;
        const Complex first_value = state[first];
        const Complex second_value = state[second];
        state[first] = cosine * first_value + minus_i_sine * second_value;
        state[second] =
            minus_i_sine * first_value + cosine * second_value;
      }
    }
  }
  work_units += static_cast<std::uint64_t>(request.site_count) *
                static_cast<std::uint64_t>(dimension) * 8U;
  return ManyBodyStatusV1::Ready;
}

[[nodiscard]] ManyBodyStatusV1 observe(
    const FloquetSpinRequestV1 &request, std::uint32_t dimension,
    const State &state, FloquetTracePointV1 &point,
    std::uint64_t &work_units) noexcept {
  double norm = 0.0;
  double magnetization = 0.0;
  double energy = 0.0;
  double entropy = 0.0;
  for (std::uint32_t basis = 0U; basis < dimension; ++basis) {
    const double probability = std::norm(state[basis]);
    if (!finite(probability)) return ManyBodyStatusV1::NumericalOverflow;
    norm += probability;
    int z_sum = 0;
    for (std::uint8_t site = 0U; site < request.site_count; ++site)
      z_sum += spin_z(basis, site);
    magnetization += probability * static_cast<double>(z_sum) /
                     static_cast<double>(request.site_count);
    energy += probability * diagonal_energy(request, basis);
    if (probability > 0.0) entropy -= probability * std::log(probability);
  }
  if (!finite(norm) || !finite(magnetization) || !finite(energy) ||
      !finite(entropy))
    return ManyBodyStatusV1::NumericalOverflow;
  point.longitudinal_magnetization = std::clamp(magnetization, -1.0, 1.0);
  point.interaction_energy_joules = energy;
  point.heating_indicator =
      dimension > 1U
          ? std::clamp(entropy / std::log(static_cast<double>(dimension)),
                       0.0, 1.0)
          : 0.0;
  point.norm = norm;
  work_units += static_cast<std::uint64_t>(dimension) *
                (static_cast<std::uint64_t>(request.site_count) * 3U + 12U);
  return ManyBodyStatusV1::Ready;
}

[[nodiscard]] SpectrumDiagnostic spectrum(const Samples &samples,
                                          std::uint16_t count) noexcept {
  SpectrumDiagnostic result{};
  double target_real = 0.0;
  double lower_real = 0.0;
  double lower_imaginary = 0.0;
  double upper_real = 0.0;
  double upper_imaginary = 0.0;
  const double count_value = static_cast<double>(count);
  for (std::uint16_t index = 0U; index < count; ++index) {
    const double sample = samples[index];
    target_real += (index % 2U == 0U ? -sample : sample);
    const double lower_angle =
        2.0 * std::numbers::pi_v<double> *
        (0.5 - 1.0 / count_value) *
        static_cast<double>(static_cast<std::uint32_t>(index) + 1U);
    const double upper_angle =
        2.0 * std::numbers::pi_v<double> *
        (0.5 + 1.0 / count_value) *
        static_cast<double>(static_cast<std::uint32_t>(index) + 1U);
    lower_real += sample * std::cos(lower_angle);
    lower_imaginary -= sample * std::sin(lower_angle);
    upper_real += sample * std::cos(upper_angle);
    upper_imaginary -= sample * std::sin(upper_angle);
  }
  result.amplitude = std::abs(target_real) / count_value;
  const double adjacent =
      std::max(std::hypot(lower_real, lower_imaginary),
               std::hypot(upper_real, upper_imaginary)) /
      count_value;
  result.contrast = result.amplitude /
                    std::max(adjacent, 64.0 * kMachineEpsilon);
  return result;
}

[[nodiscard]] std::uint16_t lifetime(const Samples &samples,
                                     std::uint16_t count,
                                     double floor) noexcept {
  std::uint16_t result = 0U;
  for (std::uint16_t index = 0U; index < count; ++index) {
    const double aligned =
        (index % 2U == 0U ? -samples[index] : samples[index]);
    if (aligned < floor) break;
    ++result;
  }
  return result;
}

[[nodiscard]] ManyBodyStatusV1 run_variant(
    const FloquetSpinRequestV1 &request, double perturbation,
    std::array<FloquetTracePointV1, kMaximumFloquetCycles> *trace,
    VariantDiagnostic &diagnostic) noexcept {
  const std::uint32_t dimension = basis_dimension(request.site_count);
  State state{};
  initialize_product_state(request, dimension, state);
  FloquetTracePointV1 initial{};
  ManyBodyStatusV1 status =
      observe(request, dimension, state, initial, diagnostic.work_units);
  if (status != ManyBodyStatusV1::Ready) return status;
  diagnostic.initial_energy = initial.interaction_energy_joules;
  Samples samples{};
  for (std::uint16_t cycle = 0U; cycle < request.cycles; ++cycle) {
    status = apply_diagonal_step(request, dimension, state,
                                 diagnostic.work_units);
    if (status != ManyBodyStatusV1::Ready) return status;
    status = apply_transverse_step(request, perturbation, dimension, state,
                                   diagnostic.work_units);
    if (status != ManyBodyStatusV1::Ready) return status;
    FloquetTracePointV1 point{};
    status = observe(request, dimension, state, point,
                     diagnostic.work_units);
    if (status != ManyBodyStatusV1::Ready) return status;
    const double deviation = std::abs(point.norm - 1.0);
    diagnostic.maximum_norm_deviation =
        std::max(diagnostic.maximum_norm_deviation, deviation);
    if (deviation > request.context.absolute_tolerance)
      return ManyBodyStatusV1::NormViolation;
    samples[cycle] = point.longitudinal_magnetization;
    if (trace != nullptr) (*trace)[cycle] = point;
    if (cycle + 1U == request.cycles) {
      diagnostic.final_energy = point.interaction_energy_joules;
      diagnostic.final_heating = point.heating_indicator;
    }
  }
  diagnostic.spectrum = spectrum(samples, request.cycles);
  diagnostic.lifetime =
      lifetime(samples, request.cycles, request.lifetime_response_floor);
  diagnostic.work_units += static_cast<std::uint64_t>(request.cycles) * 18U;
  return ManyBodyStatusV1::Ready;
}

[[nodiscard]] bool passes_thresholds(
    const FloquetSpinRequestV1 &request,
    const VariantDiagnostic &diagnostic) noexcept {
  return diagnostic.spectrum.amplitude >=
             request.minimum_subharmonic_amplitude &&
         diagnostic.spectrum.contrast >= request.minimum_spectral_contrast &&
         diagnostic.lifetime >= request.minimum_lifetime_cycles &&
         diagnostic.final_heating <=
             request.maximum_final_heating_indicator;
}

[[nodiscard]] SpectrumDiagnostic scripted_control_spectrum(
    std::uint16_t cycles, bool period_doubled) noexcept {
  Samples samples{};
  for (std::uint16_t index = 0U; index < cycles; ++index) {
    // Stroboscopic drive-frequency locking is constant. The deliberately
    // trivial period-doubled control is externally scripted as (-1)^n.
    samples[index] =
        period_doubled ? (index % 2U == 0U ? -1.0 : 1.0) : 1.0;
  }
  return spectrum(samples, cycles);
}

[[nodiscard]] bool checked_choose(std::uint64_t n, std::uint64_t r,
                                  std::uint64_t &value,
                                  std::uint64_t &work_units) noexcept {
  if (r > n) {
    value = 0U;
    return true;
  }
  r = std::min(r, n - r);
  std::uint64_t result = 1U;
  for (std::uint64_t index = 1U; index <= r; ++index) {
    const std::uint64_t numerator = n - r + index;
    const std::uint64_t divisor = index;
    const std::uint64_t common = std::gcd(numerator, divisor);
    const std::uint64_t reduced_numerator = numerator / common;
    const std::uint64_t reduced_divisor = divisor / common;
    const std::uint64_t result_common =
        std::gcd(result, reduced_divisor);
    result /= result_common;
    const std::uint64_t remaining_divisor =
        reduced_divisor / result_common;
    if (remaining_divisor != 1U ||
        result > std::numeric_limits<std::uint64_t>::max() /
                     reduced_numerator)
      return false;
    result *= reduced_numerator;
    work_units += 8U;
  }
  value = result;
  return true;
}

} // namespace

ManyBodyStatusV1
solve_exact_floquet_spin(const FloquetSpinRequestV1 &request,
                         FloquetSpinResultV1 &output) noexcept {
  bool interactions_present = false;
  const ManyBodyStatusV1 validation =
      validate_request(request, interactions_present);
  if (validation != ManyBodyStatusV1::Ready) return validation;

  FloquetSpinResultV1 candidate{};
  VariantDiagnostic base{};
  ManyBodyStatusV1 status =
      run_variant(request, 0.0, &candidate.base_trace, base);
  if (status != ManyBodyStatusV1::Ready) return status;
  candidate.base_subharmonic_amplitude = base.spectrum.amplitude;
  candidate.base_spectral_contrast = base.spectrum.contrast;
  candidate.maximum_norm_deviation = base.maximum_norm_deviation;
  candidate.initial_interaction_energy_joules = base.initial_energy;
  candidate.final_interaction_energy_joules = base.final_energy;
  candidate.final_heating_indicator = base.final_heating;
  candidate.base_lifetime_cycles = base.lifetime;
  candidate.base_lifetime_censored_at_observation_window =
      base.lifetime == request.cycles ? 1U : 0U;
  candidate.interactions_present = interactions_present ? 1U : 0U;

  std::uint64_t total_work = base.work_units;
  for (std::uint8_t index = 0U; index < request.perturbation_count; ++index) {
    const double perturbation =
        request.pulse_frequency_fractional_perturbations[index];
    VariantDiagnostic diagnostic{};
    status = run_variant(request, perturbation, nullptr, diagnostic);
    if (status != ManyBodyStatusV1::Ready) return status;
    total_work += diagnostic.work_units;
    candidate.maximum_norm_deviation =
        std::max(candidate.maximum_norm_deviation,
                 diagnostic.maximum_norm_deviation);
    PerturbationDiagnosticV1 point{};
    point.fractional_pulse_perturbation = perturbation;
    point.subharmonic_amplitude = diagnostic.spectrum.amplitude;
    point.spectral_contrast = diagnostic.spectrum.contrast;
    point.final_heating_indicator = diagnostic.final_heating;
    point.lifetime_cycles = diagnostic.lifetime;
    point.lifetime_censored_at_observation_window =
        diagnostic.lifetime == request.cycles ? 1U : 0U;
    point.passes_declared_thresholds =
        passes_thresholds(request, diagnostic) ? 1U : 0U;
    candidate.perturbations[index] = point;
    candidate.rigid_perturbation_points = static_cast<std::uint8_t>(
        candidate.rigid_perturbation_points +
        point.passes_declared_thresholds);
  }

  const SpectrumDiagnostic ordinary =
      scripted_control_spectrum(request.cycles, false);
  const SpectrumDiagnostic trivial =
      scripted_control_spectrum(request.cycles, true);
  candidate.controls.ordinary_drive_frequency_subharmonic_amplitude =
      ordinary.amplitude;
  candidate.controls.trivial_period_doubled_subharmonic_amplitude =
      trivial.amplitude;

  FloquetSpinRequestV1 noninteracting = request;
  noninteracting.interaction_joules.fill(0.0);
  noninteracting.longitudinal_field_joules.fill(0.0);
  noninteracting.pulse_angular_frequency_radians_per_second =
      std::numbers::pi_v<double> / request.pulse_duration_seconds;
  VariantDiagnostic noninteracting_diagnostic{};
  status = run_variant(noninteracting, 0.0, nullptr,
                       noninteracting_diagnostic);
  if (status != ManyBodyStatusV1::Ready) return status;
  total_work += noninteracting_diagnostic.work_units;
  candidate.controls.noninteracting_spin_subharmonic_amplitude =
      noninteracting_diagnostic.spectrum.amplitude;
  candidate.controls.demonstrates_spectrum_is_insufficient =
      trivial.amplitude >= request.minimum_subharmonic_amplitude &&
              noninteracting_diagnostic.spectrum.amplitude >=
                  request.minimum_subharmonic_amplitude
          ? 1U
          : 0U;

  if (!interactions_present) {
    candidate.disposition =
        DtcDiagnosticDispositionV1::RejectedNoInteraction;
  } else if (base.spectrum.amplitude <
             request.minimum_subharmonic_amplitude) {
    candidate.disposition =
        DtcDiagnosticDispositionV1::RejectedSubharmonicResponse;
  } else if (base.spectrum.contrast < request.minimum_spectral_contrast) {
    candidate.disposition =
        DtcDiagnosticDispositionV1::RejectedSpectralContrast;
  } else if (base.lifetime < request.minimum_lifetime_cycles) {
    candidate.disposition =
        DtcDiagnosticDispositionV1::RejectedFiniteLifetime;
  } else if (candidate.rigid_perturbation_points <
             request.minimum_rigid_perturbation_points) {
    candidate.disposition =
        DtcDiagnosticDispositionV1::RejectedPerturbationRigidity;
  } else if (base.final_heating >
             request.maximum_final_heating_indicator) {
    candidate.disposition =
        DtcDiagnosticDispositionV1::RejectedHeatingIndicator;
  } else {
    candidate.disposition =
        DtcDiagnosticDispositionV1::FiniteDiagnosticThresholdsMet;
  }

  const double error_bound =
      static_cast<double>(total_work) * 64.0 * kMachineEpsilon;
  if (!finite(error_bound)) return ManyBodyStatusV1::NumericalOverflow;
  if (error_bound > request.context.absolute_tolerance)
    return ManyBodyStatusV1::PrecisionNotMet;
  candidate.receipt.identity = request.context.identity;
  candidate.receipt.site_count = request.site_count;
  candidate.receipt.basis_dimension = basis_dimension(request.site_count);
  candidate.receipt.cycles = request.cycles;
  candidate.receipt.executed_variants = static_cast<std::uint8_t>(
      request.perturbation_count + 2U);
  candidate.receipt.work_units = total_work;
  candidate.receipt.admitted_work_unit_budget = request.maximum_work_units;
  candidate.receipt.retained_bytes = 0U;
  candidate.receipt.scratch_bytes = static_cast<std::uint32_t>(sizeof(State));
  candidate.receipt.admitted_scratch_byte_budget =
      request.maximum_scratch_bytes;
  candidate.receipt.requested_absolute_tolerance =
      request.context.absolute_tolerance;
  candidate.receipt.estimated_absolute_error_bound = error_bound;
  output = candidate;
  return ManyBodyStatusV1::Ready;
}

ManyBodyStatusV1 evaluate_occupation_oracle(
    const OccupationOracleRequestV1 &request,
    OccupationOracleResultV1 &output) noexcept {
  const ManyBodyStatusV1 context_status = validate_context(request.context);
  if (context_status != ManyBodyStatusV1::Ready) return context_status;
  if (request.statistics != QuantumStatisticsV1::Bose &&
      request.statistics != QuantumStatisticsV1::Fermi)
    return ManyBodyStatusV1::InvalidStatistics;
  if (request.mode_count == 0U ||
      request.mode_count > kMaximumOccupationModes)
    return request.mode_count > kMaximumOccupationModes
               ? ManyBodyStatusV1::CapacityExceeded
               : ManyBodyStatusV1::InvalidDimension;

  std::uint32_t total = 0U;
  std::uint16_t maximum = 0U;
  std::uint64_t work_units = 0U;
  for (std::uint8_t mode = 0U; mode < kMaximumOccupationModes; ++mode) {
    const std::uint16_t occupation = request.occupations[mode];
    if (mode >= request.mode_count && occupation != 0U)
      return ManyBodyStatusV1::InvalidDimension;
    if (mode < request.mode_count) {
      if (request.statistics == QuantumStatisticsV1::Fermi &&
          occupation > 1U)
        return ManyBodyStatusV1::ExclusionViolation;
      total += occupation;
      maximum = std::max(maximum, occupation);
      work_units += 3U;
    }
  }
  if (total != request.particle_count)
    return ManyBodyStatusV1::OccupationMismatch;
  if (request.statistics == QuantumStatisticsV1::Fermi &&
      request.particle_count > request.mode_count)
    return ManyBodyStatusV1::ExclusionViolation;

  std::uint64_t configurations = 0U;
  const std::uint64_t modes = request.mode_count;
  const std::uint64_t particles = request.particle_count;
  const bool valid_count =
      request.statistics == QuantumStatisticsV1::Fermi
          ? checked_choose(modes, particles, configurations, work_units)
          : checked_choose(particles + modes - 1U, modes - 1U,
                           configurations, work_units);
  if (!valid_count) return ManyBodyStatusV1::NumericalOverflow;

  OccupationOracleResultV1 candidate{};
  candidate.statistics = request.statistics;
  candidate.mode_count = request.mode_count;
  candidate.particle_count = request.particle_count;
  candidate.maximum_mode_occupation = maximum;
  candidate.exchange_phase_sign =
      request.statistics == QuantumStatisticsV1::Bose ? 1 : -1;
  candidate.configuration_count = configurations;
  candidate.work_units = work_units;
  candidate.identity = request.context.identity;
  output = candidate;
  return ManyBodyStatusV1::Ready;
}

} // namespace latticewake::physics::quantum::many_body
