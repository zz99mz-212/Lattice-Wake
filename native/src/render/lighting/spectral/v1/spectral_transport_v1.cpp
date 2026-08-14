#include "render/lighting/spectral/v1/spectral_transport_v1.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>

namespace latticewake::render::lighting::spectral::v1 {
namespace {

constexpr std::uint64_t kHashOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kHashPrime = UINT64_C(1099511628211);
constexpr float kPi = 3.14159265358979323846F;
constexpr float kEnergyTolerance = 0.00001F;

[[nodiscard]] constexpr std::uint64_t hash_byte(std::uint64_t hash,
                                                std::uint8_t value) noexcept {
  return (hash ^ value) * kHashPrime;
}

template <typename T>
[[nodiscard]] constexpr std::uint64_t hash_integer(std::uint64_t hash,
                                                   T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  using Unsigned = std::make_unsigned_t<Raw>;
  auto bits = static_cast<std::uint64_t>(static_cast<Unsigned>(value));
  for (std::size_t byte = 0U; byte < sizeof(Raw); ++byte) {
    hash = hash_byte(hash, static_cast<std::uint8_t>(bits & 0xffU));
    bits >>= 8U;
  }
  return hash;
}

[[nodiscard]] std::uint64_t hash_float(std::uint64_t hash, float value) noexcept {
  return hash_integer(hash, std::bit_cast<std::uint32_t>(value));
}

[[nodiscard]] constexpr bool finite_nonnegative(float value) noexcept {
  return std::isfinite(value) && value >= 0.0F;
}

[[nodiscard]] constexpr bool valid_output_mode(ColorOutputModeV1 value) noexcept {
  return value == ColorOutputModeV1::XyzAndLinearRgb ||
         value == ColorOutputModeV1::XyzOnly ||
         value == ColorOutputModeV1::LinearRgbFallback;
}

[[nodiscard]] bool stopped(const ExecutionControlV1 &control,
                           std::uint64_t &polls, ErrorV1 &error) noexcept {
  ++polls;
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed)) {
    error = ErrorV1::Cancelled;
    return true;
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    error = ErrorV1::DeadlineExceeded;
    return true;
  }
  return false;
}

[[nodiscard]] bool checked_multiply(std::uint64_t left, std::uint64_t right,
                                    std::uint64_t &value) noexcept {
  if (left != 0U && right > std::numeric_limits<std::uint64_t>::max() / left) {
    return false;
  }
  value = left * right;
  return true;
}

[[nodiscard]] bool checked_add(std::uint64_t left, std::uint64_t right,
                               std::uint64_t &value) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    return false;
  }
  value = left + right;
  return true;
}

[[nodiscard]] std::uint64_t hash_basis_without_digest(
    const SpectralBasisV1 &basis) noexcept {
  std::uint64_t hash = kHashOffset;
  hash = hash_integer(hash, basis.contract_version);
  hash = hash_integer(hash, basis.basis_identity);
  hash = hash_integer(hash, basis.generation);
  hash = hash_integer(hash, basis.procedural_seed);
  hash = hash_integer(hash, basis.sample_count);
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    hash = hash_float(hash, basis.wavelength_nm[index]);
    hash = hash_float(hash, basis.quadrature_weight[index]);
    for (float coefficient : basis.basis_to_xyz[index]) {
      hash = hash_float(hash, coefficient);
    }
    hash = hash_integer(hash, basis.semantic_band_flags[index]);
  }
  return hash;
}

[[nodiscard]] std::uint64_t hash_mobius_without_digest(
    const MobiusColorFieldDescriptorV1 &descriptor) noexcept {
  std::uint64_t hash = kHashOffset;
  hash = hash_integer(hash, descriptor.contract_version);
  hash = hash_integer(hash, descriptor.half_twist_count);
  hash = hash_integer(hash, descriptor.orientation_reversal);
  hash = hash_integer(hash, descriptor.seam_identification);
  hash = hash_integer(hash, descriptor.reserved);
  hash = hash_integer(hash, descriptor.dimension_limit);
  for (const auto value : descriptor.reserved_dimension) {
    hash = hash_integer(hash, value);
  }
  hash = hash_integer(hash, descriptor.topology_generation);
  hash = hash_integer(hash, descriptor.color_generation);
  hash = hash_integer(hash, descriptor.spectral_generation);
  hash = hash_integer(hash, descriptor.spatial_generation);
  hash = hash_integer(hash, descriptor.spectral_seed);
  hash = hash_integer(hash, descriptor.spatial_seed);
  hash = hash_float(hash, descriptor.major_radius);
  hash = hash_float(hash, descriptor.half_width);
  return hash;
}

[[nodiscard]] ErrorV1 validate_spectrum(const SpectrumV1 &spectrum,
                                        std::uint8_t expected) noexcept {
  if (spectrum.sample_count != expected || expected == 0U ||
      expected > kMaximumSpectralSamplesV1) {
    return ErrorV1::InvalidBasis;
  }
  for (std::size_t index = 0U; index < expected; ++index) {
    if (!finite_nonnegative(spectrum.value[index]) ||
        spectrum.value[index] > 1.0e12F) {
      return std::isfinite(spectrum.value[index]) ? ErrorV1::OutOfRange
                                                  : ErrorV1::NonFinite;
    }
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 validate_observation(
    const UniverseSpectralObservationV1 &observation,
    const SpectralBasisV1 &basis,
    const MobiusColorFieldDescriptorV1 &mobius) noexcept {
  if (observation.observation_id == 0U ||
      observation.canonical_state_digest == 0U ||
      observation.law_generation == 0U ||
      observation.spectral_basis_id != basis.basis_identity ||
      observation.mobius_binding_digest != mobius.binding_digest ||
      !observation.admitted ||
      observation.dimension < kMinimumOperationalDimensionV1 ||
      observation.dimension > kMaximumOperationalDimensionV1 ||
      observation.dimension > mobius.dimension_limit) {
    return ErrorV1::InvalidObservation;
  }
  const std::uint16_t valid_mask = static_cast<std::uint16_t>(
      (UINT32_C(1) << observation.dimension) - UINT32_C(1));
  if ((observation.hidden_axis_mask & ~valid_mask) != 0U) {
    return ErrorV1::InvalidObservation;
  }
  return validate_spectrum(observation.ambient, basis.sample_count);
}

[[nodiscard]] ErrorV1 validate_light(
    const LightPathReceiptV1 &light, const SpectralBasisV1 &basis,
    const MobiusColorFieldDescriptorV1 &mobius,
    std::uint8_t expected_dimension) noexcept {
  if (light.path_id == 0U || light.observation_id == 0U ||
      light.law_generation == 0U ||
      light.spectral_basis_id != basis.basis_identity ||
      light.mobius_binding_digest != mobius.binding_digest || !light.admitted ||
      light.dimension != expected_dimension ||
      !std::isfinite(light.distance_m) || light.distance_m < 0.0F ||
      light.distance_m > 1.0e12F || !std::isfinite(light.path_throughput) ||
      light.path_throughput < 0.0F || light.path_throughput > 1.0F ||
      !std::isfinite(light.doppler_beta) || light.doppler_beta <= -0.999F ||
      light.doppler_beta >= 0.999F ||
      !std::isfinite(light.gravitational_redshift) ||
      light.gravitational_redshift <= -0.99F ||
      light.gravitational_redshift > 1.0e6F) {
    return std::isfinite(light.distance_m) &&
                   std::isfinite(light.path_throughput) &&
                   std::isfinite(light.doppler_beta) &&
                   std::isfinite(light.gravitational_redshift)
               ? ErrorV1::InvalidLightPath
               : ErrorV1::NonFinite;
  }
  const ErrorV1 direction_error = validate_direction_basis_v1(light.direction);
  if (direction_error != ErrorV1::None) {
    return direction_error;
  }
  if (light.direction.dimension != expected_dimension) {
    return ErrorV1::InvalidDirectionBasis;
  }
  const ErrorV1 spectrum_error = validate_spectrum(light.incident,
                                                   basis.sample_count);
  if (spectrum_error != ErrorV1::None) {
    return ErrorV1::InvalidLightPath;
  }
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    if (!std::isfinite(light.spectral_transmittance[index]) ||
        light.spectral_transmittance[index] < 0.0F ||
        light.spectral_transmittance[index] > 1.0F) {
      return std::isfinite(light.spectral_transmittance[index])
                 ? ErrorV1::OutOfRange
                 : ErrorV1::NonFinite;
    }
  }
  return ErrorV1::None;
}

[[nodiscard]] float pbr_base_luminance(
    const materials::v1::PbrMaterialSourceV1 &pbr) noexcept {
  return 0.2126F * pbr.base_color[0] + 0.7152F * pbr.base_color[1] +
         0.0722F * pbr.base_color[2];
}

struct LobeEnergy final {
  float reflected{};
  float transmitted{};
  float scattered{};
  float absorbed{};
  float total{};
};

[[nodiscard]] LobeEnergy lobe_energy(const SpectralMaterialV1 &material,
                                     std::size_t index) noexcept {
  const auto &pbr = material.pbr;
  const float albedo = material.albedo[index];
  const float absorption = material.absorption[index];
  const float scattering = material.scattering[index];
  const float f0 = 0.04F * (1.0F - pbr.metallic) +
                   pbr_base_luminance(pbr) * pbr.metallic;
  const float clearcoat = 0.04F * pbr.clearcoat;
  const float base_reflectance =
      f0 + (1.0F - pbr.metallic) * (1.0F - pbr.transmission) *
               (1.0F - f0) * albedo;
  LobeEnergy result{};
  // Do not clamp before the receipt check: a caller-forged clearcoat or
  // spectral absorption must be observable as an energy violation.
  result.reflected = std::max(0.0F, base_reflectance + clearcoat);
  result.transmitted =
      pbr.transmission * (1.0F - f0) * (1.0F - absorption);
  result.scattered = scattering * (1.0F - absorption);
  result.absorbed = absorption;
  result.total = result.reflected + result.transmitted + result.scattered +
                 result.absorbed;
  return result;
}

[[nodiscard]] ErrorV1 validate_material(
    const SpectralMaterialV1 &material, const SpectralBasisV1 &basis,
    EnergyReceiptV1 &receipt) noexcept {
  if (material.material_id == 0U ||
      material.spectral_basis_id != basis.basis_identity ||
      material.sample_count != basis.sample_count || material.sample_count == 0U ||
      !std::isfinite(material.density) || material.density <= 0.0F ||
      material.density > 1.0e4F || !std::isfinite(material.thickness) ||
      material.thickness <= 0.0F || material.thickness > 1.0e4F) {
    return std::isfinite(material.density) && std::isfinite(material.thickness)
               ? ErrorV1::InvalidMaterial
               : ErrorV1::NonFinite;
  }
  if (materials::v1::validate_pbr_material_v1(material.pbr) !=
      materials::v1::MaterialErrorV1::None) {
    return ErrorV1::InvalidMaterial;
  }
  receipt = {};
  receipt.brdf_energy_conserving = true;
  receipt.btdf_energy_conserving = true;
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    const float values[] = {material.albedo[index], material.absorption[index],
                            material.scattering[index], material.emission[index]};
    for (float value : values) {
      if (!std::isfinite(value)) {
        return ErrorV1::NonFinite;
      }
      if (value < 0.0F || value > 64.0F) {
        return ErrorV1::OutOfRange;
      }
    }
    if (material.albedo[index] > 1.0F || material.absorption[index] > 1.0F ||
        material.scattering[index] > 1.0F) {
      return ErrorV1::OutOfRange;
    }
    const LobeEnergy energy = lobe_energy(material, index);
    receipt.reflected = std::max(receipt.reflected, energy.reflected);
    receipt.transmitted = std::max(receipt.transmitted, energy.transmitted);
    receipt.scattered = std::max(receipt.scattered, energy.scattered);
    receipt.absorbed = std::max(receipt.absorbed, energy.absorbed);
    receipt.maximum_input_fraction =
        std::max(receipt.maximum_input_fraction, energy.total);
    if (energy.reflected + energy.transmitted + energy.scattered >
            1.0F - energy.absorbed + kEnergyTolerance ||
        energy.total > 1.0F + kEnergyTolerance) {
      receipt.brdf_energy_conserving = false;
      receipt.btdf_energy_conserving = false;
      return ErrorV1::EnergyViolation;
    }
  }
  return ErrorV1::None;
}

struct SelectedBands final {
  std::array<std::uint8_t, kMaximumSpectralSamplesV1> index{};
  std::uint8_t count{};
  std::uint8_t semantic_count{};
  double selected_weight{};
};

[[nodiscard]] bool contains_band(const SelectedBands &bands,
                                 std::uint8_t index) noexcept {
  for (std::size_t cursor = 0U; cursor < bands.count; ++cursor) {
    if (bands.index[cursor] == index) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] ErrorV1 select_bands(const SpectralBasisV1 &basis,
                                   const AdaptiveQualityV1 &quality,
                                   std::uint64_t material_count,
                                   std::uint64_t light_count,
                                   SelectedBands &selected) noexcept {
  const std::uint8_t requested = quality.requested_spectral_samples == 0U
                                     ? basis.sample_count
                                     : quality.requested_spectral_samples;
  if (requested == 0U || requested > basis.sample_count ||
      quality.minimum_spectral_samples == 0U ||
      quality.minimum_spectral_samples > basis.sample_count ||
      quality.maximum_work_units == 0U) {
    return ErrorV1::InvalidQuality;
  }
  std::uint8_t required_count = 0U;
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    if (basis.semantic_band_flags[index] != 0U) {
      ++required_count;
    }
  }
  const std::uint8_t minimum = std::max(quality.minimum_spectral_samples,
                                        required_count);
  if (minimum > basis.sample_count) {
    return ErrorV1::WorkLimitExceeded;
  }
  std::uint8_t target = std::max(requested, minimum);
  auto work_for = [&](std::uint8_t count, std::uint64_t &work) noexcept {
    std::uint64_t pairs = 0U;
    if (!checked_add(light_count, 1U, pairs) ||
        !checked_multiply(material_count, pairs, pairs) ||
        !checked_multiply(pairs, count, work)) {
      return false;
    }
    return true;
  };
  std::uint64_t work = 0U;
  if (!work_for(target, work)) {
    return ErrorV1::WorkLimitExceeded;
  }
  const std::uint64_t maximum_work = quality.maximum_work_units;
  if (work > maximum_work && !quality.allow_adaptation) {
    return ErrorV1::WorkLimitExceeded;
  }
  while (work > maximum_work && target > minimum) {
    --target;
    if (!work_for(target, work)) {
      return ErrorV1::WorkLimitExceeded;
    }
  }
  if (work > maximum_work) {
    return ErrorV1::WorkLimitExceeded;
  }

  selected = {};
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    if (basis.semantic_band_flags[index] != 0U) {
      selected.index[selected.count++] = static_cast<std::uint8_t>(index);
      ++selected.semantic_count;
    }
  }
  // Evenly spread non-critical basis samples.  The required set is always
  // retained, so quality changes can only remove redundant spectral detail.
  for (std::size_t pass = 0U;
       pass < basis.sample_count && selected.count < target; ++pass) {
    const std::size_t index =
        std::min<std::size_t>(basis.sample_count - 1U,
                              (pass * basis.sample_count) / target);
    if (!contains_band(selected, static_cast<std::uint8_t>(index))) {
      selected.index[selected.count++] = static_cast<std::uint8_t>(index);
    }
  }
  for (std::size_t index = 0U;
       index < basis.sample_count && selected.count < target; ++index) {
    if (!contains_band(selected, static_cast<std::uint8_t>(index))) {
      selected.index[selected.count++] = static_cast<std::uint8_t>(index);
    }
  }
  std::sort(selected.index.begin(),
            selected.index.begin() + static_cast<std::ptrdiff_t>(selected.count));
  for (std::size_t cursor = 0U; cursor < selected.count; ++cursor) {
    selected.selected_weight +=
        static_cast<double>(basis.quadrature_weight[selected.index[cursor]]);
  }
  if (!(selected.selected_weight > 0.0) ||
      selected.count < minimum || selected.count > basis.sample_count) {
    return ErrorV1::InvalidQuality;
  }
  return ErrorV1::None;
}

[[nodiscard]] const UniverseSpectralObservationV1 *find_observation(
    std::span<const UniverseSpectralObservationV1> observations,
    std::uint64_t id) noexcept {
  const auto iterator = std::lower_bound(
      observations.begin(), observations.end(), id,
      [](const UniverseSpectralObservationV1 &observation,
         std::uint64_t wanted) { return observation.observation_id < wanted; });
  if (iterator == observations.end() || iterator->observation_id != id) {
    return nullptr;
  }
  return &*iterator;
}

[[nodiscard]] bool validate_observation_order(
    std::span<const UniverseSpectralObservationV1> observations) noexcept {
  for (std::size_t index = 1U; index < observations.size(); ++index) {
    if (observations[index - 1U].observation_id >=
        observations[index].observation_id) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] std::array<double, kMaximumDirectionComponentsV1>
normalized_direction(const DirectionBasisV1 &direction) noexcept {
  std::array<double, kMaximumDirectionComponentsV1> result{};
  double norm_squared = 0.0;
  for (std::size_t index = 0U; index < direction.dimension; ++index) {
    const double value = static_cast<double>(direction.component[index]);
    norm_squared += value * value;
  }
  const double inverse_norm = 1.0 / std::sqrt(norm_squared);
  for (std::size_t index = 0U; index < direction.dimension; ++index) {
    result[index] = static_cast<double>(direction.component[index]) * inverse_norm;
  }
  return result;
}

[[nodiscard]] double dot_direction(
    const DirectionBasisV1 &normal, const DirectionBasisV1 &direction,
    OrientationV1 orientation) noexcept {
  const auto n = normalized_direction(normal);
  auto d = normalized_direction(direction);
  if (orientation == OrientationV1::Reflected) {
    d[direction.dimension - 1U] = -d[direction.dimension - 1U];
  }
  double dot = 0.0;
  for (std::size_t index = 0U; index < normal.dimension; ++index) {
    dot += n[index] * d[index];
  }
  return std::clamp(dot, 0.0, 1.0);
}

[[nodiscard]] double microfacet_response(
    const SpectralMaterialV1 &material, std::size_t index,
    const DirectionBasisV1 &normal, const DirectionBasisV1 &view,
    const DirectionBasisV1 &light, OrientationV1 orientation,
    double &transmission_response) noexcept {
  const double n_dot_l = dot_direction(normal, light, orientation);
  const double n_dot_v = dot_direction(normal, view, orientation);
  if (n_dot_l <= 0.0 || n_dot_v <= 0.0) {
    transmission_response = 0.0;
    return 0.0;
  }
  auto l = normalized_direction(light);
  auto v = normalized_direction(view);
  if (orientation == OrientationV1::Reflected) {
    l[light.dimension - 1U] = -l[light.dimension - 1U];
  }
  std::array<double, kMaximumDirectionComponentsV1> h{};
  double h_norm_squared = 0.0;
  for (std::size_t axis = 0U; axis < normal.dimension; ++axis) {
    h[axis] = l[axis] + v[axis];
    h_norm_squared += h[axis] * h[axis];
  }
  if (h_norm_squared <= 1.0e-18) {
    transmission_response = 0.0;
    return 0.0;
  }
  const double h_inverse_norm = 1.0 / std::sqrt(h_norm_squared);
  for (double &value : h) {
    value *= h_inverse_norm;
  }
  const auto n = normalized_direction(normal);
  double n_dot_h = 0.0;
  double v_dot_h = 0.0;
  for (std::size_t axis = 0U; axis < normal.dimension; ++axis) {
    n_dot_h += n[axis] * h[axis];
    v_dot_h += v[axis] * h[axis];
  }
  n_dot_h = std::clamp(n_dot_h, 0.0, 1.0);
  v_dot_h = std::clamp(v_dot_h, 0.0, 1.0);
  const double roughness = std::max(0.045,
                                    static_cast<double>(material.pbr.roughness));
  const double alpha = roughness * roughness;
  const double alpha_squared = alpha * alpha;
  const double denominator =
      n_dot_h * n_dot_h * (alpha_squared - 1.0) + 1.0;
  const double d = alpha_squared /
                   (static_cast<double>(kPi) * denominator * denominator);
  const double k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
  const auto smith = [k](double n_dot_x) noexcept {
    return n_dot_x / (n_dot_x * (1.0 - k) + k);
  };
  const double g = smith(n_dot_l) * smith(n_dot_v);
  const double base_luminance = pbr_base_luminance(material.pbr);
  const double f0 = 0.04 * (1.0 - material.pbr.metallic) +
                    base_luminance * material.pbr.metallic;
  const double fresnel = f0 + (1.0 - f0) *
                                    std::pow(1.0 - v_dot_h, 5.0);
  const double specular = d * g * fresnel / (4.0 * n_dot_l * n_dot_v);
  const double diffuse =
      (1.0 - material.pbr.metallic) *
      (1.0 - material.pbr.transmission) *
      (1.0 - fresnel) * static_cast<double>(material.albedo[index]) /
      static_cast<double>(kPi);
  transmission_response =
      static_cast<double>(material.pbr.transmission) * (1.0 - fresnel) /
      static_cast<double>(kPi);
  const double raw = std::max(0.0, specular + diffuse);
  const LobeEnergy energy = lobe_energy(material, index);
  const double available =
      static_cast<double>(energy.reflected + energy.transmitted);
  const double scale = raw + transmission_response > available &&
                               raw + transmission_response > 0.0
                           ? available / (raw + transmission_response)
                           : 1.0;
  transmission_response = std::max(0.0, transmission_response * scale);
  return std::max(0.0, raw * scale);
}

[[nodiscard]] double shifted_incident(const SpectralBasisV1 &basis,
                                      const SpectrumV1 &incident,
                                      std::size_t output_index,
                                      float beta, float redshift) noexcept {
  const double doppler = std::sqrt((1.0 + static_cast<double>(beta)) /
                                   (1.0 - static_cast<double>(beta)));
  const double factor = doppler * (1.0 + static_cast<double>(redshift));
  const double source_wavelength =
      static_cast<double>(basis.wavelength_nm[output_index]) / factor;
  if (source_wavelength <= basis.wavelength_nm[0]) {
    return incident.value[0];
  }
  const std::size_t last = basis.sample_count - 1U;
  if (source_wavelength >= basis.wavelength_nm[last]) {
    return incident.value[last];
  }
  for (std::size_t index = 1U; index < basis.sample_count; ++index) {
    if (source_wavelength <= basis.wavelength_nm[index]) {
      const double left_wavelength = basis.wavelength_nm[index - 1U];
      const double right_wavelength = basis.wavelength_nm[index];
      const double fraction =
          (source_wavelength - left_wavelength) /
          (right_wavelength - left_wavelength);
      return static_cast<double>(incident.value[index - 1U]) * (1.0 - fraction) +
             static_cast<double>(incident.value[index]) * fraction;
    }
  }
  return incident.value[last];
}

[[nodiscard]] std::uint64_t hash_transport_sample(
    const TransportSampleV1 &sample) noexcept {
  std::uint64_t hash = kHashOffset;
  hash = hash_integer(hash, sample.sample_id);
  hash = hash_integer(hash, sample.observation_id);
  hash = hash_integer(hash, sample.semantic_cue_mask);
  for (float value : sample.color.xyz) {
    hash = hash_float(hash, value);
  }
  for (float value : sample.color.linear_rgb) {
    hash = hash_float(hash, value);
  }
  hash = hash_float(hash, sample.color.luminance);
  hash = hash_float(hash, sample.energy.reflected);
  hash = hash_float(hash, sample.energy.transmitted);
  hash = hash_float(hash, sample.energy.scattered);
  hash = hash_float(hash, sample.energy.absorbed);
  return hash;
}

} // namespace

std::uint64_t compute_basis_digest_v1(const SpectralBasisV1 &basis) noexcept {
  return hash_basis_without_digest(basis);
}

std::uint64_t compute_mobius_binding_digest_v1(
    const MobiusColorFieldDescriptorV1 &descriptor) noexcept {
  return hash_mobius_without_digest(descriptor);
}

ErrorV1 validate_spectral_basis_v1(const SpectralBasisV1 &basis) noexcept {
  if (basis.contract_version != kContractVersionV1 ||
      basis.basis_identity == 0U || basis.generation == 0U ||
      basis.procedural_seed == 0U || basis.sample_count == 0U ||
      basis.sample_count > kMaximumSpectralSamplesV1) {
    return ErrorV1::InvalidBasis;
  }
  double total_weight = 0.0;
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    const float wavelength = basis.wavelength_nm[index];
    const float weight = basis.quadrature_weight[index];
    if (!std::isfinite(wavelength) || !std::isfinite(weight)) {
      return ErrorV1::NonFinite;
    }
    if (wavelength < kMinimumWavelengthNmV1 ||
        wavelength > kMaximumWavelengthNmV1 || weight <= 0.0F ||
        (index != 0U && wavelength <= basis.wavelength_nm[index - 1U])) {
      return ErrorV1::OutOfRange;
    }
    total_weight += weight;
    for (float coefficient : basis.basis_to_xyz[index]) {
      if (!std::isfinite(coefficient)) {
        return ErrorV1::NonFinite;
      }
      if (coefficient < 0.0F || coefficient > 1.0e6F) {
        return ErrorV1::OutOfRange;
      }
    }
  }
  return std::isfinite(total_weight) && total_weight > 0.0
             ? ErrorV1::None
             : ErrorV1::InvalidBasis;
}

ErrorV1 validate_mobius_color_field_v1(
    const MobiusColorFieldDescriptorV1 &descriptor) noexcept {
  if (descriptor.contract_version != kContractVersionV1 ||
      descriptor.half_twist_count != 1U ||
      descriptor.orientation_reversal != 1U ||
      descriptor.seam_identification != 1U || descriptor.reserved != 0U ||
      descriptor.dimension_limit < kMinimumOperationalDimensionV1 ||
      descriptor.dimension_limit > kMaximumOperationalDimensionV1 ||
      descriptor.reserved_dimension[0] != 0U ||
      descriptor.reserved_dimension[1] != 0U ||
      descriptor.reserved_dimension[2] != 0U ||
      descriptor.topology_generation == 0U ||
      descriptor.color_generation == 0U ||
      descriptor.spectral_generation == 0U ||
      descriptor.spatial_generation == 0U || descriptor.spectral_seed == 0U ||
      descriptor.spatial_seed == 0U || descriptor.binding_digest == 0U ||
      !std::isfinite(descriptor.major_radius) ||
      !std::isfinite(descriptor.half_width) || descriptor.major_radius <= 0.0F ||
      descriptor.half_width <= 0.0F || descriptor.major_radius > 1.0e6F ||
      descriptor.half_width > 1.0e6F) {
    return ErrorV1::InvalidMobiusField;
  }
  return descriptor.binding_digest == compute_mobius_binding_digest_v1(descriptor)
             ? ErrorV1::None
             : ErrorV1::InvalidMobiusField;
}

ErrorV1 sample_mobius_color_field_v1(
    const MobiusColorFieldDescriptorV1 &descriptor, float u, float v,
    MobiusFieldSampleV1 &output) noexcept {
  const ErrorV1 descriptor_error = validate_mobius_color_field_v1(descriptor);
  if (descriptor_error != ErrorV1::None) {
    return descriptor_error;
  }
  if (!std::isfinite(u) || !std::isfinite(v)) {
    return ErrorV1::NonFinite;
  }
  if (u < 0.0F || u > 1.0F || v < -1.0F || v > 1.0F) {
    return ErrorV1::OutOfRange;
  }
  const bool seam = u >= 1.0F;
  const float normalized_u = seam ? 0.0F : u;
  const float signed_v = seam ? -v : v;
  const float theta = 2.0F * kPi * normalized_u;
  const float half_theta = kPi * normalized_u;
  const float radial = descriptor.major_radius +
                       descriptor.half_width * signed_v * std::cos(half_theta);
  MobiusFieldSampleV1 candidate{};
  candidate.position = {radial * std::cos(theta), radial * std::sin(theta),
                        descriptor.half_width * signed_v * std::sin(half_theta)};
  const float spectral_seed = static_cast<float>(descriptor.spectral_seed & 0xffffU) /
                              65535.0F;
  const float spatial_seed = static_cast<float>(descriptor.spatial_seed & 0xffffU) /
                             65535.0F;
  candidate.spectral_phase =
      std::sin(2.0F * kPi * normalized_u + spectral_seed * 2.0F * kPi);
  candidate.spatial_phase =
      std::cos(kPi * signed_v + spatial_seed * 2.0F * kPi);
  candidate.orientation = seam ? OrientationV1::Reflected
                                : OrientationV1::Normal;
  candidate.seam_crossed = seam;
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 validate_direction_basis_v1(const DirectionBasisV1 &basis) noexcept {
  if (basis.dimension < kMinimumOperationalDimensionV1 ||
      basis.dimension > kMaximumOperationalDimensionV1) {
    return ErrorV1::InvalidDirectionBasis;
  }
  double norm_squared = 0.0;
  for (std::size_t index = 0U; index < basis.dimension; ++index) {
    if (!std::isfinite(basis.component[index])) {
      return ErrorV1::NonFinite;
    }
    if (std::fabs(basis.component[index]) > 1.0e6F) {
      return ErrorV1::OutOfRange;
    }
    const double component = basis.component[index];
    norm_squared += component * component;
  }
  return std::isfinite(norm_squared) && norm_squared > 1.0e-12
             ? ErrorV1::None
             : ErrorV1::InvalidDirectionBasis;
}

ErrorV1 validate_material_energy_v1(const SpectralMaterialV1 &material,
                                    const SpectralBasisV1 &basis,
                                    EnergyReceiptV1 &receipt) noexcept {
  const ErrorV1 basis_error = validate_spectral_basis_v1(basis);
  if (basis_error != ErrorV1::None) {
    return basis_error;
  }
  return validate_material(material, basis, receipt);
}

ErrorV1 transport_v1(const TransportRequestV1 &request,
                     TransportOutputV1 &output) noexcept {
  try {
    if (request.contract_version != kContractVersionV1 ||
        request.request_id == 0U || request.basis == nullptr ||
        request.visible_materials.size() > kMaximumVisibleMaterialsV1 ||
        request.active_lights.size() > kMaximumActiveLightsV1 ||
        request.observations.empty() || request.visible_materials.empty() ||
        !valid_output_mode(request.output_mode)) {
      return request.contract_version != kContractVersionV1
                 ? ErrorV1::InvalidVersion
                 : ErrorV1::InvalidArgument;
    }
    std::uint64_t polls = 0U;
    ErrorV1 stopped_error = ErrorV1::None;
    if (stopped(request.control, polls, stopped_error)) {
      return stopped_error;
    }
    const SpectralBasisV1 &basis = *request.basis;
    const ErrorV1 basis_error = validate_spectral_basis_v1(basis);
    if (basis_error != ErrorV1::None) {
      return basis_error;
    }
    const ErrorV1 mobius_error =
        validate_mobius_color_field_v1(request.mobius);
    if (mobius_error != ErrorV1::None) {
      return mobius_error;
    }
    if (!validate_observation_order(request.observations)) {
      return ErrorV1::InvalidObservation;
    }
    if (request.quality.preserve_semantic_cues == false) {
      for (std::size_t index = 0U; index < basis.sample_count; ++index) {
        if (basis.semantic_band_flags[index] != 0U) {
          return ErrorV1::InvalidQuality;
        }
      }
    }
    for (const auto &observation : request.observations) {
      if (stopped(request.control, polls, stopped_error)) {
        return stopped_error;
      }
      const ErrorV1 error = validate_observation(observation, basis,
                                                 request.mobius);
      if (error != ErrorV1::None) {
        return error;
      }
    }
    for (const auto &sample : request.visible_materials) {
      if (stopped(request.control, polls, stopped_error)) {
        return stopped_error;
      }
      const auto *observation = find_observation(request.observations,
                                                 sample.observation_id);
      if (observation == nullptr) {
        return ErrorV1::InvalidObservation;
      }
      EnergyReceiptV1 ignored{};
      const ErrorV1 material_error =
          validate_material(sample.material, basis, ignored);
      if (material_error != ErrorV1::None) {
        return material_error;
      }
      const ErrorV1 normal_error = validate_direction_basis_v1(sample.normal);
      const ErrorV1 view_error = validate_direction_basis_v1(sample.view);
      if (normal_error != ErrorV1::None || view_error != ErrorV1::None ||
          sample.normal.dimension != observation->dimension ||
          sample.view.dimension != observation->dimension ||
          !std::isfinite(sample.mobius_u) || !std::isfinite(sample.mobius_v) ||
          sample.mobius_u < 0.0F || sample.mobius_u > 1.0F ||
          sample.mobius_v < -1.0F || sample.mobius_v > 1.0F) {
        return normal_error != ErrorV1::None ? normal_error
                                             : ErrorV1::InvalidArgument;
      }
    }
    for (const auto &light : request.active_lights) {
      if (stopped(request.control, polls, stopped_error)) {
        return stopped_error;
      }
      const auto *observation = find_observation(request.observations,
                                                 light.observation_id);
      if (observation == nullptr) {
        return ErrorV1::InvalidObservation;
      }
      const ErrorV1 light_error =
          validate_light(light, basis, request.mobius, observation->dimension);
      if (light_error != ErrorV1::None) {
        return light_error;
      }
    }
    SelectedBands selected{};
    const ErrorV1 quality_error = select_bands(
        basis, request.quality, request.visible_materials.size(),
        request.active_lights.size(), selected);
    if (quality_error != ErrorV1::None) {
      return quality_error;
    }
    std::uint64_t work_units = 0U;
    std::uint64_t pairs = 0U;
    if (!checked_add(request.active_lights.size(), 1U, pairs) ||
        !checked_multiply(request.visible_materials.size(), pairs, pairs) ||
        !checked_multiply(pairs, selected.count, work_units) ||
        work_units > request.quality.maximum_work_units) {
      return ErrorV1::WorkLimitExceeded;
    }

    TransportOutputV1 candidate{};
    candidate.samples.reserve(request.visible_materials.size());
    candidate.receipt.contract_version = kContractVersionV1;
    candidate.receipt.request_id = request.request_id;
    candidate.receipt.basis_digest = compute_basis_digest_v1(basis);
    candidate.receipt.mobius_binding_digest = request.mobius.binding_digest;
    candidate.receipt.active_light_count =
        static_cast<std::uint32_t>(request.active_lights.size());
    candidate.receipt.visible_material_count =
        static_cast<std::uint32_t>(request.visible_materials.size());
    candidate.receipt.requested_spectral_samples =
        request.quality.requested_spectral_samples == 0U
            ? basis.sample_count
            : request.quality.requested_spectral_samples;
    candidate.receipt.used_spectral_samples = selected.count;
    candidate.receipt.semantic_band_count = selected.semantic_count;
    candidate.receipt.work_units = work_units;
    candidate.receipt.cancellation_polls = polls;
    candidate.receipt.adaptive_sampling =
        selected.count != candidate.receipt.requested_spectral_samples;
    candidate.receipt.sparse_linear_in_lights_materials = true;
    candidate.receipt.cpu_reference = true;
    candidate.receipt.semantic_cues_preserved = true;
    candidate.receipt.brdf_btdf_energy_conserving = true;

    const double weight_scale = 1.0 / selected.selected_weight;
    for (const auto &sample : request.visible_materials) {
      if (stopped(request.control, polls, stopped_error)) {
        return stopped_error;
      }
      const auto *observation = find_observation(request.observations,
                                                 sample.observation_id);
      if (observation == nullptr) {
        return ErrorV1::InvalidObservation;
      }
      EnergyReceiptV1 energy{};
      const ErrorV1 energy_error =
          validate_material(sample.material, basis, energy);
      if (energy_error != ErrorV1::None) {
        return energy_error;
      }
      candidate.receipt.brdf_btdf_energy_conserving =
          candidate.receipt.brdf_btdf_energy_conserving &&
          energy.brdf_energy_conserving && energy.btdf_energy_conserving;
      if ((sample.material.semantic_cue_mask != 0U) ||
          (observation->semantic_cue_mask != 0U)) {
        ++candidate.receipt.semantic_material_count;
      }
      MobiusFieldSampleV1 field{};
      const ErrorV1 field_error = sample_mobius_color_field_v1(
          request.mobius, sample.mobius_u, sample.mobius_v, field);
      if (field_error != ErrorV1::None) {
        return field_error;
      }
      std::array<double, 3U> xyz{};
      for (std::size_t band_cursor = 0U; band_cursor < selected.count;
           ++band_cursor) {
        const std::size_t index = selected.index[band_cursor];
        const double basis_weight =
            static_cast<double>(basis.quadrature_weight[index]) * weight_scale;
        double radiance = static_cast<double>(observation->ambient.value[index]) *
                          0.05;
        for (const auto &light : request.active_lights) {
          if ((light.path_id & UINT64_C(0x1f)) == 0U &&
              stopped(request.control, polls, stopped_error)) {
            return stopped_error;
          }
          if (light.observation_id != sample.observation_id || light.occluded) {
            continue;
          }
          const double incident = shifted_incident(
              basis, light.incident, index, light.doppler_beta,
              light.gravitational_redshift);
          const double n_dot_l = dot_direction(sample.normal, light.direction,
                                               field.orientation);
          if (incident <= 0.0 || n_dot_l <= 0.0) {
            continue;
          }
          double btdf = 0.0;
          const double brdf = microfacet_response(
              sample.material, index, sample.normal, sample.view,
              light.direction, field.orientation, btdf);
          const auto lobe = lobe_energy(sample.material, index);
          const double medium_extinction =
              (static_cast<double>(sample.material.absorption[index]) +
               static_cast<double>(sample.material.scattering[index])) *
              static_cast<double>(sample.material.density) *
              static_cast<double>(sample.material.thickness);
          const double medium_transmission =
              std::exp(-std::max(0.0, medium_extinction));
          const double medium_scatter =
              medium_extinction > 1.0e-12
                  ? static_cast<double>(sample.material.scattering[index]) /
                        (static_cast<double>(sample.material.absorption[index]) +
                         static_cast<double>(sample.material.scattering[index]) +
                         1.0e-12) *
                        (1.0 - medium_transmission)
                  : 0.0;
          const double path_distance = static_cast<double>(light.distance_m);
          const double inverse_square = 1.0 / (1.0 + path_distance * path_distance);
          const double field_gain =
              0.97 + 0.03 *
                          (0.5 + 0.25 * static_cast<double>(field.spectral_phase) +
                           0.25 * static_cast<double>(field.spatial_phase));
          const double throughput =
              static_cast<double>(light.path_throughput) *
              static_cast<double>(light.spectral_transmittance[index]) *
              inverse_square * field_gain;
          const double surface =
              brdf + btdf * medium_transmission *
                          static_cast<double>(lobe.transmitted);
          radiance += incident * n_dot_l * throughput *
                      (surface + medium_scatter);
        }
        const double medium_extinction =
            (static_cast<double>(sample.material.absorption[index]) +
             static_cast<double>(sample.material.scattering[index])) *
            static_cast<double>(sample.material.density) *
            static_cast<double>(sample.material.thickness);
        const double emission =
            static_cast<double>(sample.material.emission[index]) *
                static_cast<double>(sample.material.pbr.emissive_strength) *
                (1.0 - std::exp(-std::max(0.0, medium_extinction))) +
            static_cast<double>(pbr_base_luminance(sample.material.pbr)) *
                static_cast<double>(sample.material.pbr.emissive_strength) *
                0.001;
        radiance += emission;
        if (!std::isfinite(radiance) || radiance < 0.0) {
          return ErrorV1::NonFinite;
        }
        for (std::size_t channel = 0U; channel < 3U; ++channel) {
          xyz[channel] += radiance *
                          static_cast<double>(basis.basis_to_xyz[index][channel]) *
                          basis_weight;
        }
      }
      TransportSampleV1 rendered{};
      rendered.sample_id = sample.sample_id;
      rendered.observation_id = sample.observation_id;
      rendered.semantic_cue_mask = sample.material.semantic_cue_mask |
                                    observation->semantic_cue_mask;
      for (std::size_t channel = 0U; channel < 3U; ++channel) {
        rendered.color.xyz[channel] = static_cast<float>(xyz[channel]);
      }
      const double red = 3.2406 * xyz[0] - 1.5372 * xyz[1] - 0.4986 * xyz[2];
      const double green = -0.9689 * xyz[0] + 1.8758 * xyz[1] + 0.0415 * xyz[2];
      const double blue = 0.0557 * xyz[0] - 0.2040 * xyz[1] + 1.0570 * xyz[2];
      rendered.color.linear_rgb = {static_cast<float>(red),
                                   static_cast<float>(green),
                                   static_cast<float>(blue)};
      rendered.color.luminance = rendered.color.xyz[1];
      rendered.color.selected_mode = request.output_mode;
      rendered.color.rgb_fallback =
          request.output_mode == ColorOutputModeV1::LinearRgbFallback;
      if (rendered.color.rgb_fallback) {
        for (float &channel : rendered.color.linear_rgb) {
          channel = std::max(0.0F, channel);
        }
      }
      rendered.energy = energy;
      rendered.digest = hash_transport_sample(rendered);
      candidate.samples.push_back(rendered);
      candidate.receipt.output_digest =
          hash_integer(candidate.receipt.output_digest, rendered.digest);
    }
    candidate.receipt.cancellation_polls = polls;
    if (stopped(request.control, polls, stopped_error)) {
      return stopped_error;
    }
    // This is the only publication point.  No caller-owned output was touched
    // while validation or transport was in flight.
    output = std::move(candidate);
    return ErrorV1::None;
  } catch (const std::bad_alloc &) {
    return ErrorV1::AllocationFailed;
  } catch (...) {
    return ErrorV1::InvalidArgument;
  }
}

const char *error_name_v1(ErrorV1 error) noexcept {
  switch (error) {
  case ErrorV1::None:
    return "none";
  case ErrorV1::InvalidVersion:
    return "invalid_version";
  case ErrorV1::InvalidArgument:
    return "invalid_argument";
  case ErrorV1::InvalidBasis:
    return "invalid_basis";
  case ErrorV1::InvalidMobiusField:
    return "invalid_mobius_field";
  case ErrorV1::InvalidObservation:
    return "invalid_observation";
  case ErrorV1::InvalidMaterial:
    return "invalid_material";
  case ErrorV1::InvalidLightPath:
    return "invalid_light_path";
  case ErrorV1::InvalidDirectionBasis:
    return "invalid_direction_basis";
  case ErrorV1::InvalidQuality:
    return "invalid_quality";
  case ErrorV1::NonFinite:
    return "non_finite";
  case ErrorV1::OutOfRange:
    return "out_of_range";
  case ErrorV1::EnergyViolation:
    return "energy_violation";
  case ErrorV1::WorkLimitExceeded:
    return "work_limit_exceeded";
  case ErrorV1::Cancelled:
    return "cancelled";
  case ErrorV1::DeadlineExceeded:
    return "deadline_exceeded";
  case ErrorV1::AllocationFailed:
    return "allocation_failed";
  }
  return "unknown";
}

} // namespace latticewake::render::lighting::spectral::v1
