#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::render::materials::v1 {

inline constexpr std::uint32_t kPbrMaterialContractV1 = 1U;
inline constexpr std::uint32_t kNoTexturePageV1 = UINT32_MAX;
inline constexpr std::size_t kTextureSlotCountV1 = 8U;

enum MaterialFeatureBitsV1 : std::uint32_t {
  MaterialFeatureMetallicRoughnessV1 = UINT32_C(1) << 0U,
  MaterialFeatureNormalV1 = UINT32_C(1) << 1U,
  MaterialFeatureOcclusionV1 = UINT32_C(1) << 2U,
  MaterialFeatureEmissiveV1 = UINT32_C(1) << 3U,
  MaterialFeatureTransmissionV1 = UINT32_C(1) << 4U,
  MaterialFeatureClearcoatV1 = UINT32_C(1) << 5U,
  MaterialFeatureSubsurfaceV1 = UINT32_C(1) << 6U,
};

enum class AlphaModeV1 : std::uint32_t {
  Opaque = 1U,
  Mask = 2U,
  Blend = 3U,
};

enum class TextureSlotV1 : std::uint32_t {
  BaseColor = 0U,
  MetallicRoughness = 1U,
  Normal = 2U,
  Occlusion = 3U,
  Emissive = 4U,
  Transmission = 5U,
  Clearcoat = 6U,
  Subsurface = 7U,
};

enum class MaterialErrorV1 : std::uint8_t {
  None = 0,
  InvalidVersion,
  InvalidFeatureFlags,
  InvalidAlphaMode,
  NonFinite,
  OutOfRange,
  InvalidTextureReference,
};

struct PbrMaterialSourceV1 final {
  std::uint32_t contract_version{kPbrMaterialContractV1};
  std::uint32_t feature_flags{MaterialFeatureMetallicRoughnessV1};
  AlphaModeV1 alpha_mode{AlphaModeV1::Opaque};
  bool double_sided{};
  std::array<float, 4> base_color{1.0F, 1.0F, 1.0F, 1.0F};
  std::array<float, 3> emissive{0.0F, 0.0F, 0.0F};
  float emissive_strength{};
  float metallic{};
  float roughness{1.0F};
  float normal_scale{1.0F};
  float occlusion_strength{1.0F};
  float transmission{};
  float clearcoat{};
  float clearcoat_roughness{};
  float subsurface{};
  float alpha_cutoff{0.5F};
  std::array<std::uint32_t, kTextureSlotCountV1> texture_page_ids{
      kNoTexturePageV1, kNoTexturePageV1, kNoTexturePageV1,
      kNoTexturePageV1, kNoTexturePageV1, kNoTexturePageV1,
      kNoTexturePageV1, kNoTexturePageV1};
};

// Exactly 128 bytes. Fields are arranged as 16-byte lanes so the decoded
// value can be uploaded directly to a storage/uniform buffer. It is derived
// presentation data and has no gameplay or material-simulation authority.
struct alignas(16) PackedPbrMaterialGpuV1 final {
  std::uint32_t feature_flags{};
  std::uint32_t alpha_mode{};
  std::uint32_t double_sided{};
  std::uint32_t reserved0{};
  std::array<float, 4> base_color{};
  std::array<float, 4> emissive_and_strength{};
  std::array<float, 4> metallic_roughness_normal_occlusion{};
  std::array<float, 4> transmission_clearcoat_roughness_subsurface{};
  std::array<float, 4> alpha_and_reserved{};
  std::array<std::uint32_t, kTextureSlotCountV1> texture_page_ids{};

  friend constexpr bool operator==(const PackedPbrMaterialGpuV1 &,
                                   const PackedPbrMaterialGpuV1 &) = default;
};

struct MaterialPackResultV1 final {
  MaterialErrorV1 error{MaterialErrorV1::None};
  PackedPbrMaterialGpuV1 material{};

  [[nodiscard]] bool ok() const noexcept {
    return error == MaterialErrorV1::None;
  }
};

[[nodiscard]] MaterialErrorV1
validate_pbr_material_v1(const PbrMaterialSourceV1 &source) noexcept;

[[nodiscard]] MaterialPackResultV1
pack_pbr_material_v1(const PbrMaterialSourceV1 &source) noexcept;

[[nodiscard]] MaterialErrorV1
validate_packed_pbr_material_v1(
    const PackedPbrMaterialGpuV1 &material) noexcept;

static_assert(sizeof(PackedPbrMaterialGpuV1) == 128U);
static_assert(alignof(PackedPbrMaterialGpuV1) == 16U);
static_assert(std::is_standard_layout_v<PackedPbrMaterialGpuV1>);
static_assert(std::is_trivially_copyable_v<PackedPbrMaterialGpuV1>);

} // namespace latticewake::render::materials::v1
