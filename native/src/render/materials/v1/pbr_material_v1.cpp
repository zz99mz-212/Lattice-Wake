#include "render/materials/v1/pbr_material_v1.hpp"

#include <cmath>

namespace latticewake::render::materials::v1 {
namespace {

constexpr std::uint32_t kKnownFeatures =
    MaterialFeatureMetallicRoughnessV1 | MaterialFeatureNormalV1 |
    MaterialFeatureOcclusionV1 | MaterialFeatureEmissiveV1 |
    MaterialFeatureTransmissionV1 | MaterialFeatureClearcoatV1 |
    MaterialFeatureSubsurfaceV1;

[[nodiscard]] bool finite_unit(float value) noexcept {
  return std::isfinite(value) && value >= 0.0F && value <= 1.0F;
}

[[nodiscard]] bool valid_alpha(AlphaModeV1 mode) noexcept {
  return mode == AlphaModeV1::Opaque || mode == AlphaModeV1::Mask ||
         mode == AlphaModeV1::Blend;
}

[[nodiscard]] bool feature_texture_consistent(
    std::uint32_t flags,
    const std::array<std::uint32_t, kTextureSlotCountV1> &pages) noexcept {
  constexpr std::array<std::uint32_t, kTextureSlotCountV1> feature_for_slot{
      0U,
      MaterialFeatureMetallicRoughnessV1,
      MaterialFeatureNormalV1,
      MaterialFeatureOcclusionV1,
      MaterialFeatureEmissiveV1,
      MaterialFeatureTransmissionV1,
      MaterialFeatureClearcoatV1,
      MaterialFeatureSubsurfaceV1};
  for (std::size_t slot = 1U; slot < pages.size(); ++slot) {
    if (pages[slot] != kNoTexturePageV1 &&
        (flags & feature_for_slot[slot]) == 0U) {
      return false;
    }
  }
  return true;
}

} // namespace

MaterialErrorV1
validate_pbr_material_v1(const PbrMaterialSourceV1 &source) noexcept {
  if (source.contract_version != kPbrMaterialContractV1) {
    return MaterialErrorV1::InvalidVersion;
  }
  if ((source.feature_flags & ~kKnownFeatures) != 0U ||
      (source.feature_flags & MaterialFeatureMetallicRoughnessV1) == 0U) {
    return MaterialErrorV1::InvalidFeatureFlags;
  }
  if (!valid_alpha(source.alpha_mode)) {
    return MaterialErrorV1::InvalidAlphaMode;
  }
  for (float value : source.base_color) {
    if (!finite_unit(value)) {
      return std::isfinite(value) ? MaterialErrorV1::OutOfRange
                                  : MaterialErrorV1::NonFinite;
    }
  }
  for (float value : source.emissive) {
    if (!finite_unit(value)) {
      return std::isfinite(value) ? MaterialErrorV1::OutOfRange
                                  : MaterialErrorV1::NonFinite;
    }
  }
  const std::array<float, 9> values{
      source.metallic,          source.roughness,
      source.normal_scale,      source.occlusion_strength,
      source.transmission,      source.clearcoat,
      source.clearcoat_roughness, source.subsurface,
      source.alpha_cutoff};
  for (float value : values) {
    if (!finite_unit(value)) {
      return std::isfinite(value) ? MaterialErrorV1::OutOfRange
                                  : MaterialErrorV1::NonFinite;
    }
  }
  if (!std::isfinite(source.emissive_strength)) {
    return MaterialErrorV1::NonFinite;
  }
  if (source.emissive_strength < 0.0F || source.emissive_strength > 64.0F) {
    return MaterialErrorV1::OutOfRange;
  }
  if (!feature_texture_consistent(source.feature_flags,
                                  source.texture_page_ids)) {
    return MaterialErrorV1::InvalidTextureReference;
  }
  if (((source.feature_flags & MaterialFeatureNormalV1) == 0U &&
       source.normal_scale != 1.0F) ||
      ((source.feature_flags & MaterialFeatureOcclusionV1) == 0U &&
       source.occlusion_strength != 1.0F) ||
      ((source.feature_flags & MaterialFeatureEmissiveV1) == 0U &&
       (source.emissive[0] != 0.0F || source.emissive[1] != 0.0F ||
        source.emissive[2] != 0.0F || source.emissive_strength != 0.0F)) ||
      ((source.feature_flags & MaterialFeatureTransmissionV1) == 0U &&
       source.transmission != 0.0F) ||
      ((source.feature_flags & MaterialFeatureClearcoatV1) == 0U &&
       (source.clearcoat != 0.0F || source.clearcoat_roughness != 0.0F)) ||
      ((source.feature_flags & MaterialFeatureSubsurfaceV1) == 0U &&
       source.subsurface != 0.0F)) {
    return MaterialErrorV1::InvalidFeatureFlags;
  }
  return MaterialErrorV1::None;
}

MaterialPackResultV1
pack_pbr_material_v1(const PbrMaterialSourceV1 &source) noexcept {
  MaterialPackResultV1 result{};
  result.error = validate_pbr_material_v1(source);
  if (result.error != MaterialErrorV1::None) {
    return result;
  }
  result.material.feature_flags = source.feature_flags;
  result.material.alpha_mode = static_cast<std::uint32_t>(source.alpha_mode);
  result.material.double_sided = source.double_sided ? 1U : 0U;
  result.material.base_color = source.base_color;
  result.material.emissive_and_strength = {
      source.emissive[0], source.emissive[1], source.emissive[2],
      source.emissive_strength};
  result.material.metallic_roughness_normal_occlusion = {
      source.metallic, source.roughness, source.normal_scale,
      source.occlusion_strength};
  result.material.transmission_clearcoat_roughness_subsurface = {
      source.transmission, source.clearcoat, source.clearcoat_roughness,
      source.subsurface};
  result.material.alpha_and_reserved = {source.alpha_cutoff, 0.0F, 0.0F,
                                        0.0F};
  result.material.texture_page_ids = source.texture_page_ids;
  return result;
}

MaterialErrorV1 validate_packed_pbr_material_v1(
    const PackedPbrMaterialGpuV1 &material) noexcept {
  if (material.reserved0 != 0U || material.double_sided > 1U ||
      material.alpha_and_reserved[1] != 0.0F ||
      material.alpha_and_reserved[2] != 0.0F ||
      material.alpha_and_reserved[3] != 0.0F) {
    return MaterialErrorV1::OutOfRange;
  }
  PbrMaterialSourceV1 source{};
  source.feature_flags = material.feature_flags;
  source.alpha_mode = static_cast<AlphaModeV1>(material.alpha_mode);
  source.double_sided = material.double_sided != 0U;
  source.base_color = material.base_color;
  source.emissive = {material.emissive_and_strength[0],
                     material.emissive_and_strength[1],
                     material.emissive_and_strength[2]};
  source.emissive_strength = material.emissive_and_strength[3];
  source.metallic = material.metallic_roughness_normal_occlusion[0];
  source.roughness = material.metallic_roughness_normal_occlusion[1];
  source.normal_scale = material.metallic_roughness_normal_occlusion[2];
  source.occlusion_strength = material.metallic_roughness_normal_occlusion[3];
  source.transmission =
      material.transmission_clearcoat_roughness_subsurface[0];
  source.clearcoat =
      material.transmission_clearcoat_roughness_subsurface[1];
  source.clearcoat_roughness =
      material.transmission_clearcoat_roughness_subsurface[2];
  source.subsurface =
      material.transmission_clearcoat_roughness_subsurface[3];
  source.alpha_cutoff = material.alpha_and_reserved[0];
  source.texture_page_ids = material.texture_page_ids;
  return validate_pbr_material_v1(source);
}

} // namespace latticewake::render::materials::v1
