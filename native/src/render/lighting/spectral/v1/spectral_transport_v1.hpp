#pragma once

#include "render/materials/v1/pbr_material_v1.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// This is a consumer-side lighting contract.  It accepts copied observation,
// path, material, and procedural-colour receipts; it never owns a Universe or
// mutates simulation state.  The CPU implementation is the reference path.
// A GPU implementation may consume the same admitted request only after the
// reference and GPU receipts are matched by an integration owner.
namespace latticewake::render::lighting::spectral::v1 {

inline constexpr std::uint32_t kContractVersionV1 = 1U;
inline constexpr std::uint8_t kMinimumOperationalDimensionV1 = 4U;
inline constexpr std::uint8_t kMaximumOperationalDimensionV1 = 12U;
inline constexpr std::size_t kMaximumSpectralSamplesV1 = 64U;
inline constexpr std::size_t kMaximumDirectionComponentsV1 = 12U;
inline constexpr std::size_t kMaximumVisibleMaterialsV1 = 4'096U;
inline constexpr std::size_t kMaximumActiveLightsV1 = 4'096U;
inline constexpr std::uint64_t kMaximumWorkUnitsV1 = UINT64_C(128) * 1024U * 1024U;
inline constexpr float kMinimumWavelengthNmV1 = 360.0F;
inline constexpr float kMaximumWavelengthNmV1 = 830.0F;

enum class ErrorV1 : std::uint8_t {
  None = 0,
  InvalidVersion,
  InvalidArgument,
  InvalidBasis,
  InvalidMobiusField,
  InvalidObservation,
  InvalidMaterial,
  InvalidLightPath,
  InvalidDirectionBasis,
  InvalidQuality,
  NonFinite,
  OutOfRange,
  EnergyViolation,
  WorkLimitExceeded,
  Cancelled,
  DeadlineExceeded,
  AllocationFailed,
};

enum class OrientationV1 : std::uint8_t {
  Normal = 1U,
  Reflected = 2U,
};

enum class ColorOutputModeV1 : std::uint8_t {
  XyzAndLinearRgb = 1U,
  XyzOnly = 2U,
  LinearRgbFallback = 3U,
};

enum SemanticCueBitsV1 : std::uint64_t {
  SemanticCueNoneV1 = 0U,
  SemanticCueCriticalVisualV1 = UINT64_C(1) << 0U,
  SemanticCueCriticalAudioV1 = UINT64_C(1) << 1U,
  SemanticCueCriticalHapticV1 = UINT64_C(1) << 2U,
  SemanticCueCaptionV1 = UINT64_C(1) << 3U,
};

struct ExecutionControlV1 final {
  const std::atomic_bool *cancelled = nullptr;
  bool has_deadline = false;
  std::chrono::steady_clock::time_point deadline{};
};

// The basis is copied from the Universe's spectral child.  Wavelengths are
// presentation coordinates; they are not a second source of canonical state.
// basis_to_xyz is row-major per sample: [X,Y,Z].
struct SpectralBasisV1 final {
  std::uint32_t contract_version{kContractVersionV1};
  std::uint64_t basis_identity{};
  std::uint64_t generation{};
  std::uint64_t procedural_seed{};
  std::uint8_t sample_count{};
  std::array<float, kMaximumSpectralSamplesV1> wavelength_nm{};
  std::array<float, kMaximumSpectralSamplesV1> quadrature_weight{};
  std::array<std::array<float, 3U>, kMaximumSpectralSamplesV1>
      basis_to_xyz{};
  // Nonzero means this band is a semantic cue carrier.  Adaptive sampling
  // must retain every such band or fail closed.
  std::array<std::uint8_t, kMaximumSpectralSamplesV1> semantic_band_flags{};
};

struct SpectrumV1 final {
  std::uint8_t sample_count{};
  std::array<float, kMaximumSpectralSamplesV1> value{};
};

// This is the copied, minimal Möbius colour-field receipt.  The half twist is
// physical in the parameterisation below: crossing u=1 reverses v and the
// local orientation.  It is bounded and linear to sample, not a dense world
// enumeration.  Seeds/generations bind spectral and spatial children.
struct MobiusColorFieldDescriptorV1 final {
  std::uint32_t contract_version{kContractVersionV1};
  std::uint8_t half_twist_count{1U};
  std::uint8_t orientation_reversal{1U};
  std::uint8_t seam_identification{1U};
  std::uint8_t reserved{};
  // The strip is native to this operational universe child and cannot be
  // sampled with directions above the admitted dimensional law.
  std::uint8_t dimension_limit{kMaximumOperationalDimensionV1};
  std::array<std::uint8_t, 3U> reserved_dimension{};
  std::uint64_t topology_generation{};
  std::uint64_t color_generation{};
  std::uint64_t spectral_generation{};
  std::uint64_t spatial_generation{};
  std::uint64_t spectral_seed{};
  std::uint64_t spatial_seed{};
  float major_radius{1.0F};
  float half_width{1.0F};
  std::uint64_t binding_digest{};
};

struct MobiusFieldSampleV1 final {
  std::array<float, 3U> position{};
  float spectral_phase{};
  float spatial_phase{};
  OrientationV1 orientation{OrientationV1::Normal};
  bool seam_crossed{};
};

// Direction components are coordinates in the active operational dimension,
// not an implicit 3D projection.  Hidden axes therefore still affect the
// transport dot products and can be reflected at the Möbius seam.
struct DirectionBasisV1 final {
  std::uint8_t dimension{};
  std::array<float, kMaximumDirectionComponentsV1> component{};
};

// Copied from a universe-native spectral observation at the authority boundary.
// It carries enough identity to reject a path from another law generation.
struct UniverseSpectralObservationV1 final {
  std::uint64_t observation_id{};
  std::uint64_t canonical_state_digest{};
  std::uint64_t law_generation{};
  std::uint64_t spectral_basis_id{};
  std::uint64_t mobius_binding_digest{};
  std::uint8_t dimension{};
  std::uint16_t hidden_axis_mask{};
  std::uint64_t semantic_cue_mask{};
  SpectrumV1 ambient{};
  bool admitted{};
};

struct SpectralMaterialV1 final {
  std::uint64_t material_id{};
  std::uint64_t spectral_basis_id{};
  materials::v1::PbrMaterialSourceV1 pbr{};
  std::uint8_t sample_count{};
  std::array<float, kMaximumSpectralSamplesV1> albedo{};
  std::array<float, kMaximumSpectralSamplesV1> absorption{};
  std::array<float, kMaximumSpectralSamplesV1> scattering{};
  std::array<float, kMaximumSpectralSamplesV1> emission{};
  float density{1.0F};
  float thickness{1.0F};
  std::uint64_t semantic_cue_mask{};
};

struct LightPathReceiptV1 final {
  std::uint64_t path_id{};
  std::uint64_t observation_id{};
  std::uint64_t law_generation{};
  std::uint64_t spectral_basis_id{};
  std::uint64_t mobius_binding_digest{};
  std::uint8_t dimension{};
  DirectionBasisV1 direction{};
  SpectrumV1 incident{};
  std::array<float, kMaximumSpectralSamplesV1> spectral_transmittance = [] {
    std::array<float, kMaximumSpectralSamplesV1> value{};
    value.fill(1.0F);
    return value;
  }();
  float distance_m{};
  float path_throughput{1.0F};
  // beta is the signed line-of-sight velocity as a fraction of c.  z is a
  // dimensionless gravitational/cosmological redshift.  Both are receipt
  // inputs; this contract does not infer them from canonical state.
  float doppler_beta{};
  float gravitational_redshift{};
  bool admitted{};
  bool occluded{};
};

struct VisibleMaterialSampleV1 final {
  std::uint64_t sample_id{};
  std::uint64_t observation_id{};
  SpectralMaterialV1 material{};
  DirectionBasisV1 normal{};
  DirectionBasisV1 view{};
  // u is [0,1], v is [-1,1] in the Möbius strip parameterisation.
  float mobius_u{};
  float mobius_v{};
};

struct AdaptiveQualityV1 final {
  std::uint8_t requested_spectral_samples{64U};
  std::uint8_t minimum_spectral_samples{1U};
  std::uint64_t maximum_work_units{kMaximumWorkUnitsV1};
  bool allow_adaptation{true};
  bool preserve_semantic_cues{true};
};

struct TransportRequestV1 final {
  std::uint32_t contract_version{kContractVersionV1};
  std::uint64_t request_id{};
  const SpectralBasisV1 *basis{};
  MobiusColorFieldDescriptorV1 mobius{};
  std::span<const UniverseSpectralObservationV1> observations{};
  std::span<const VisibleMaterialSampleV1> visible_materials{};
  std::span<const LightPathReceiptV1> active_lights{};
  ColorOutputModeV1 output_mode{ColorOutputModeV1::XyzAndLinearRgb};
  AdaptiveQualityV1 quality{};
  ExecutionControlV1 control{};
};

struct EnergyReceiptV1 final {
  float reflected{};
  float transmitted{};
  float scattered{};
  float absorbed{};
  float maximum_input_fraction{};
  bool brdf_energy_conserving{};
  bool btdf_energy_conserving{};
};

struct HdrColorV1 final {
  std::array<float, 3U> xyz{};
  std::array<float, 3U> linear_rgb{};
  float luminance{};
  ColorOutputModeV1 selected_mode{ColorOutputModeV1::XyzAndLinearRgb};
  bool rgb_fallback{};
};

struct TransportSampleV1 final {
  std::uint64_t sample_id{};
  std::uint64_t observation_id{};
  std::uint64_t semantic_cue_mask{};
  HdrColorV1 color{};
  EnergyReceiptV1 energy{};
  std::uint64_t digest{};
};

struct TransportReceiptV1 final {
  std::uint32_t contract_version{kContractVersionV1};
  std::uint64_t request_id{};
  std::uint64_t basis_digest{};
  std::uint64_t mobius_binding_digest{};
  std::uint32_t active_light_count{};
  std::uint32_t visible_material_count{};
  std::uint32_t requested_spectral_samples{};
  std::uint32_t used_spectral_samples{};
  std::uint32_t semantic_band_count{};
  std::uint32_t semantic_material_count{};
  std::uint64_t work_units{};
  std::uint64_t cancellation_polls{};
  bool sparse_linear_in_lights_materials{true};
  bool cpu_reference{true};
  bool adaptive_sampling{};
  bool semantic_cues_preserved{};
  bool brdf_btdf_energy_conserving{};
  std::uint64_t output_digest{};
};

struct TransportOutputV1 final {
  std::vector<TransportSampleV1> samples{};
  TransportReceiptV1 receipt{};
};

[[nodiscard]] std::uint64_t compute_basis_digest_v1(
    const SpectralBasisV1 &basis) noexcept;
[[nodiscard]] std::uint64_t compute_mobius_binding_digest_v1(
    const MobiusColorFieldDescriptorV1 &descriptor) noexcept;

[[nodiscard]] ErrorV1 validate_spectral_basis_v1(
    const SpectralBasisV1 &basis) noexcept;
[[nodiscard]] ErrorV1 validate_mobius_color_field_v1(
    const MobiusColorFieldDescriptorV1 &descriptor) noexcept;
[[nodiscard]] ErrorV1 sample_mobius_color_field_v1(
    const MobiusColorFieldDescriptorV1 &descriptor, float u, float v,
    MobiusFieldSampleV1 &output) noexcept;
[[nodiscard]] ErrorV1 validate_direction_basis_v1(
    const DirectionBasisV1 &basis) noexcept;
[[nodiscard]] ErrorV1 validate_material_energy_v1(
    const SpectralMaterialV1 &material, const SpectralBasisV1 &basis,
    EnergyReceiptV1 &receipt) noexcept;

// On every failure, including cancellation/deadline, output is left untouched.
// The candidate is privately built and moved across one commit boundary after
// all input, work-limit, semantic, and energy checks have succeeded.
[[nodiscard]] ErrorV1 transport_v1(const TransportRequestV1 &request,
                                   TransportOutputV1 &output) noexcept;

[[nodiscard]] const char *error_name_v1(ErrorV1 error) noexcept;

} // namespace latticewake::render::lighting::spectral::v1
