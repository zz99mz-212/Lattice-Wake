#include "render/lighting/spectral/v1/spectral_transport_v1.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <vector>

namespace spectral = latticewake::render::lighting::spectral::v1;
namespace materials = latticewake::render::materials::v1;

namespace {

[[nodiscard]] spectral::SpectralBasisV1 basis_fixture() {
  spectral::SpectralBasisV1 basis{};
  basis.basis_identity = UINT64_C(0x535045435452414c);
  basis.generation = 7U;
  basis.procedural_seed = UINT64_C(0x1020304050607080);
  basis.sample_count = 8U;
  constexpr std::array<float, 8U> wavelengths{
      400.0F, 450.0F, 500.0F, 550.0F, 600.0F, 650.0F, 700.0F, 750.0F};
  basis.wavelength_nm = {};
  basis.quadrature_weight = {};
  for (std::size_t index = 0U; index < wavelengths.size(); ++index) {
    basis.wavelength_nm[index] = wavelengths[index];
    basis.quadrature_weight[index] = 1.0F;
    basis.basis_to_xyz[index] = {
        index == 2U ? 0.70F : 0.10F,
        index == 3U ? 0.80F : 0.10F,
        index == 1U ? 0.60F : 0.10F};
  }
  basis.semantic_band_flags[2] = 1U;
  return basis;
}

[[nodiscard]] spectral::MobiusColorFieldDescriptorV1 mobius_fixture() {
  spectral::MobiusColorFieldDescriptorV1 descriptor{};
  descriptor.topology_generation = 3U;
  descriptor.color_generation = 5U;
  descriptor.spectral_generation = 7U;
  descriptor.spatial_generation = 11U;
  descriptor.spectral_seed = UINT64_C(0x123456789abcdef0);
  descriptor.spatial_seed = UINT64_C(0xfedcba9876543210);
  descriptor.major_radius = 2.0F;
  descriptor.half_width = 0.5F;
  descriptor.binding_digest =
      spectral::compute_mobius_binding_digest_v1(descriptor);
  return descriptor;
}

[[nodiscard]] spectral::DirectionBasisV1 direction(std::uint8_t dimension,
                                                   float first) {
  spectral::DirectionBasisV1 result{};
  result.dimension = dimension;
  result.component[0] = first;
  result.component[1] = 0.25F;
  result.component[2] = 0.15F;
  result.component[3] = 0.10F;
  return result;
}

[[nodiscard]] spectral::SpectralMaterialV1 material_fixture(
    const spectral::SpectralBasisV1 &basis) {
  spectral::SpectralMaterialV1 material{};
  material.material_id = 101U;
  material.spectral_basis_id = basis.basis_identity;
  material.sample_count = basis.sample_count;
  material.pbr.feature_flags =
      materials::MaterialFeatureMetallicRoughnessV1 |
      materials::MaterialFeatureEmissiveV1 |
      materials::MaterialFeatureTransmissionV1;
  material.pbr.base_color = {0.42F, 0.55F, 0.66F, 1.0F};
  material.pbr.emissive = {0.02F, 0.03F, 0.04F};
  material.pbr.emissive_strength = 1.5F;
  material.pbr.metallic = 0.2F;
  material.pbr.roughness = 0.35F;
  material.pbr.transmission = 0.15F;
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    material.albedo[index] = 0.72F;
    material.absorption[index] = 0.08F;
    material.scattering[index] = 0.10F;
    material.emission[index] = 0.20F;
  }
  material.density = 0.8F;
  material.thickness = 0.7F;
  material.semantic_cue_mask = spectral::SemanticCueCriticalVisualV1;
  return material;
}

[[nodiscard]] spectral::UniverseSpectralObservationV1 observation_fixture(
    const spectral::SpectralBasisV1 &basis,
    const spectral::MobiusColorFieldDescriptorV1 &mobius) {
  spectral::UniverseSpectralObservationV1 observation{};
  observation.observation_id = 10U;
  observation.canonical_state_digest = UINT64_C(0x1111222233334444);
  observation.law_generation = 12U;
  observation.spectral_basis_id = basis.basis_identity;
  observation.mobius_binding_digest = mobius.binding_digest;
  observation.dimension = 4U;
  observation.hidden_axis_mask = UINT16_C(0x0008);
  observation.semantic_cue_mask = spectral::SemanticCueCriticalVisualV1;
  observation.ambient.sample_count = basis.sample_count;
  observation.admitted = true;
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    observation.ambient.value[index] = 0.1F;
  }
  return observation;
}

[[nodiscard]] spectral::LightPathReceiptV1 light_fixture(
    const spectral::SpectralBasisV1 &basis,
    const spectral::MobiusColorFieldDescriptorV1 &mobius) {
  spectral::LightPathReceiptV1 light{};
  light.path_id = 22U;
  light.observation_id = 10U;
  light.law_generation = 12U;
  light.spectral_basis_id = basis.basis_identity;
  light.mobius_binding_digest = mobius.binding_digest;
  light.dimension = 4U;
  light.direction = direction(4U, 0.9F);
  light.incident.sample_count = basis.sample_count;
  light.distance_m = 2.0F;
  light.path_throughput = 0.9F;
  light.spectral_transmittance.fill(0.9F);
  light.incident.value.fill(0.0F);
  for (std::size_t index = 0U; index < basis.sample_count; ++index) {
    light.incident.value[index] = 3.0F + static_cast<float>(index);
  }
  light.admitted = true;
  return light;
}

[[nodiscard]] spectral::TransportRequestV1 request_fixture(
    const spectral::SpectralBasisV1 &basis,
    const spectral::MobiusColorFieldDescriptorV1 &mobius,
    const spectral::UniverseSpectralObservationV1 &observation,
    const spectral::VisibleMaterialSampleV1 &sample,
    const spectral::LightPathReceiptV1 &light) {
  spectral::TransportRequestV1 request{};
  request.request_id = 99U;
  request.basis = &basis;
  request.mobius = mobius;
  request.observations = std::span<const spectral::UniverseSpectralObservationV1>(
      &observation, 1U);
  request.visible_materials =
      std::span<const spectral::VisibleMaterialSampleV1>(&sample, 1U);
  request.active_lights =
      std::span<const spectral::LightPathReceiptV1>(&light, 1U);
  request.output_mode = spectral::ColorOutputModeV1::XyzAndLinearRgb;
  request.quality.requested_spectral_samples = basis.sample_count;
  request.quality.minimum_spectral_samples = 1U;
  request.quality.maximum_work_units = 128U;
  return request;
}

void mobius_seam_is_real_and_oriented() {
  const auto descriptor = mobius_fixture();
  spectral::MobiusFieldSampleV1 start{};
  spectral::MobiusFieldSampleV1 seam{};
  assert(spectral::sample_mobius_color_field_v1(descriptor, 0.0F, 0.31F,
                                                start) == spectral::ErrorV1::None);
  assert(spectral::sample_mobius_color_field_v1(descriptor, 1.0F, -0.31F,
                                                seam) == spectral::ErrorV1::None);
  assert(seam.seam_crossed &&
         seam.orientation == spectral::OrientationV1::Reflected);
  for (std::size_t axis = 0U; axis < 3U; ++axis) {
    assert(std::fabs(start.position[axis] - seam.position[axis]) < 1.0e-5F);
  }
  auto tampered = descriptor;
  ++tampered.spectral_seed;
  assert(spectral::validate_mobius_color_field_v1(tampered) ==
         spectral::ErrorV1::InvalidMobiusField);
}

void transport_is_deterministic_and_admitted() {
  const auto basis = basis_fixture();
  const auto mobius = mobius_fixture();
  const auto observation = observation_fixture(basis, mobius);
  spectral::VisibleMaterialSampleV1 sample{};
  sample.sample_id = 1001U;
  sample.observation_id = observation.observation_id;
  sample.material = material_fixture(basis);
  sample.normal = direction(4U, 0.9F);
  sample.view = direction(4U, 0.8F);
  sample.mobius_u = 0.37F;
  sample.mobius_v = -0.22F;
  const auto light = light_fixture(basis, mobius);
  auto request = request_fixture(basis, mobius, observation, sample, light);
  spectral::TransportOutputV1 first{};
  spectral::TransportOutputV1 second{};
  assert(spectral::transport_v1(request, first) == spectral::ErrorV1::None);
  assert(spectral::transport_v1(request, second) == spectral::ErrorV1::None);
  assert(first.samples.size() == second.samples.size());
  assert(first.samples[0].digest == second.samples[0].digest);
  assert(first.receipt.output_digest == second.receipt.output_digest);
  assert(first.samples.size() == 1U);
  assert(first.receipt.cpu_reference &&
         first.receipt.sparse_linear_in_lights_materials);
  assert(first.receipt.brdf_btdf_energy_conserving);
  assert(first.samples[0].color.xyz[1] > 0.0F);
  assert(first.samples[0].color.linear_rgb[0] != 0.0F);
}

void adaptive_sampling_preserves_semantic_bands() {
  const auto basis = basis_fixture();
  const auto mobius = mobius_fixture();
  const auto observation = observation_fixture(basis, mobius);
  spectral::VisibleMaterialSampleV1 sample{};
  sample.sample_id = 1001U;
  sample.observation_id = observation.observation_id;
  sample.material = material_fixture(basis);
  sample.normal = direction(4U, 0.9F);
  sample.view = direction(4U, 0.8F);
  sample.mobius_u = 0.5F;
  sample.mobius_v = 0.0F;
  const auto light = light_fixture(basis, mobius);
  auto request = request_fixture(basis, mobius, observation, sample, light);
  request.quality.requested_spectral_samples = 8U;
  request.quality.maximum_work_units = 1U;
  spectral::TransportOutputV1 output{};
  assert(spectral::transport_v1(request, output) ==
         spectral::ErrorV1::WorkLimitExceeded);
  request.quality.maximum_work_units = 2U;
  assert(spectral::transport_v1(request, output) == spectral::ErrorV1::None);
  assert(output.receipt.adaptive_sampling);
  assert(output.receipt.used_spectral_samples >= 1U);
  assert(output.receipt.semantic_band_count == 1U);
  assert(output.receipt.semantic_cues_preserved);
}

void energy_violation_and_cancellation_are_atomic() {
  const auto basis = basis_fixture();
  const auto mobius = mobius_fixture();
  const auto observation = observation_fixture(basis, mobius);
  spectral::VisibleMaterialSampleV1 sample{};
  sample.sample_id = 1001U;
  sample.observation_id = observation.observation_id;
  sample.material = material_fixture(basis);
  sample.normal = direction(4U, 0.9F);
  sample.view = direction(4U, 0.8F);
  const auto light = light_fixture(basis, mobius);
  auto request = request_fixture(basis, mobius, observation, sample, light);
  spectral::TransportOutputV1 output{};
  spectral::TransportSampleV1 sentinel{};
  sentinel.sample_id = UINT64_C(0xdeadbeef);
  output.samples.push_back(sentinel);
  auto invalid = request;
  invalid.visible_materials = request.visible_materials;
  // The span points to a mutable fixture only for this negative test.
  auto mutable_sample = sample;
  mutable_sample.material.absorption[0] = 0.95F;
  mutable_sample.material.scattering[0] = 0.95F;
  invalid.visible_materials =
      std::span<const spectral::VisibleMaterialSampleV1>(&mutable_sample, 1U);
  assert(spectral::transport_v1(invalid, output) ==
         spectral::ErrorV1::EnergyViolation);
  assert(output.samples.size() == 1U &&
         output.samples[0].sample_id == UINT64_C(0xdeadbeef));

  std::atomic_bool cancelled{true};
  auto cancelled_request = request;
  cancelled_request.control.cancelled = &cancelled;
  assert(spectral::transport_v1(cancelled_request, output) ==
         spectral::ErrorV1::Cancelled);
  assert(output.samples.size() == 1U &&
         output.samples[0].sample_id == UINT64_C(0xdeadbeef));
}

void relativistic_and_hdr_fallback_paths_are_explicit() {
  const auto basis = basis_fixture();
  const auto mobius = mobius_fixture();
  const auto observation = observation_fixture(basis, mobius);
  spectral::VisibleMaterialSampleV1 sample{};
  sample.sample_id = 1001U;
  sample.observation_id = observation.observation_id;
  sample.material = material_fixture(basis);
  sample.normal = direction(4U, 0.9F);
  sample.view = direction(4U, 0.8F);
  const auto unshifted = light_fixture(basis, mobius);
  auto shifted = unshifted;
  shifted.doppler_beta = 0.25F;
  shifted.gravitational_redshift = 0.4F;
  auto request = request_fixture(basis, mobius, observation, sample, unshifted);
  spectral::TransportOutputV1 first{};
  assert(spectral::transport_v1(request, first) == spectral::ErrorV1::None);
  request.active_lights = std::span<const spectral::LightPathReceiptV1>(&shifted,
                                                                         1U);
  request.output_mode = spectral::ColorOutputModeV1::LinearRgbFallback;
  spectral::TransportOutputV1 second{};
  assert(spectral::transport_v1(request, second) == spectral::ErrorV1::None);
  assert(second.samples[0].color.rgb_fallback);
  for (float value : second.samples[0].color.linear_rgb) {
    assert(std::isfinite(value) && value >= 0.0F);
  }
  assert(first.samples[0].color.xyz != second.samples[0].color.xyz);

  auto invalid_direction = sample;
  invalid_direction.normal.dimension = 3U;
  request.visible_materials = std::span<const spectral::VisibleMaterialSampleV1>(
      &invalid_direction, 1U);
  assert(spectral::transport_v1(request, second) ==
         spectral::ErrorV1::InvalidDirectionBasis);
}

} // namespace

int main() {
  mobius_seam_is_real_and_oriented();
  transport_is_deterministic_and_admitted();
  adaptive_sampling_preserves_semantic_bands();
  energy_violation_and_cancellation_are_atomic();
  relativistic_and_hdr_fallback_paths_are_explicit();
  std::cout << "spectral_transport_v1_test: ok\n";
  return 0;
}
