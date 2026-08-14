#pragma once

// The audio lane consumes the canonical Möbius topology contract.  It does
// not define a second topology, metadata authority, or platform ABI.
#include "codec/mobius/mobius_topology_v1.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::audio::codec::mobius_v1 {

inline constexpr std::uint16_t kContractMajorV1 = 1;
inline constexpr std::uint16_t kContractMinorV1 = 0;
inline constexpr std::uint16_t kMinimumPositiveFrequencyBinsV1 = 3;
inline constexpr std::uint16_t kMaximumPositiveFrequencyBinsV1 = 4'096;
inline constexpr std::uint16_t kMaximumTimeBinsV1 = 4'096;
inline constexpr std::uint16_t kMaximumSpatialChannelsV1 = 32;
inline constexpr std::uint32_t kMaximumSemanticSidebandsV1 = 256;
inline constexpr std::uint32_t kMaximumCoefficientsPerTileV1 = 16'384;
inline constexpr std::uint64_t kMaximumEmittedCoefficientsV1 =
    UINT64_C(16) * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumScratchBytesV1 =
    UINT64_C(64) * 1'024U * 1'024U;
inline constexpr std::int64_t kMaximumQuantizationStepQ31V1 =
    INT64_C(1) << 24U;
inline constexpr bool kGpuCodecPathImplementedV1 = false;

using TopologyV1 = latticewake::codec::mobius::TopologyV1;
using OrientationV1 = latticewake::codec::mobius::OrientationV1;
using PhasePolicyV1 = latticewake::codec::mobius::PhasePolicyV1;
using AudioMetadataV1 =
    latticewake::codec::mobius::AudioTimeFrequencyMetadataV1;
using ExecutionControlV1 = latticewake::codec::mobius::ExecutionControlV1;

enum class QuantizationModeV1 : std::uint8_t {
  LosslessExact = 1,
  BoundedError = 2,
};

enum class BackendV1 : std::uint8_t {
  CpuScalar = 1,
  GpuCandidate = 2,
};

enum class FallbackReasonV1 : std::uint8_t {
  None = 0,
  GpuCapabilityUnavailable = 1,
  GpuParityEvidenceMissing = 2,
  GpuBenefitEvidenceMissing = 3,
  BudgetExceeded = 4,
};

enum class ErrorV1 : std::uint8_t {
  None = 0,
  InvalidPlan,
  InvalidMetadata,
  InvalidExtent,
  InvalidFrequencyBins,
  InvalidSpatialChannelCount,
  InvalidTileBudget,
  InvalidQuantization,
  InvalidBuffer,
  AliasedBuffer,
  InvalidSideband,
  DuplicateSideband,
  InvalidCoefficient,
  HermitianViolation,
  Overflow,
  LimitExceeded,
  OutOfBounds,
  SeamMismatch,
  Cancelled,
  DeadlineExceeded,
};

// Complex values are signed fixed-point Q31 components.  The reversible
// lifting basis can produce a sum wider than int32, so the carrier is int64.
// No floating-point or platform-dependent transcendental operation is used.
struct ComplexQ31V1 final {
  std::int64_t real_q31 = 0;
  std::int64_t imaginary_q31 = 0;

  friend constexpr bool operator==(const ComplexQ31V1 &, const ComplexQ31V1 &) =
      default;
};

// IDs are semantic references, not audio payloads.  The sideband is copied
// through encode/decode and can be consumed by caption, visual, and haptic
// presentation without allowing those consumers to mutate simulation state.
struct SemanticSidebandV1 final {
  std::uint64_t source_id = 0;
  std::uint64_t caption_id = 0;
  std::uint64_t haptic_pattern_id = 0;
  std::uint64_t visual_cue_id = 0;
  std::uint16_t time_bin = 0;
  std::uint16_t spatial_channel = 0;
  std::uint8_t priority = 0;
  bool accessibility_critical = false;

  friend constexpr bool operator==(const SemanticSidebandV1 &,
                                   const SemanticSidebandV1 &) = default;
};

struct AccelerationEvidenceV1 final {
  std::uint32_t contract_major = kContractMajorV1;
  std::uint32_t contract_minor = kContractMinorV1;
  std::uint64_t module_digest = 0;
  std::uint64_t measurement_digest = 0;
  std::uint64_t end_to_end_p95_nanoseconds = 0;
  bool capability_present = false;
  bool exact_cpu_parity = false;
  bool measured_benefit = false;
  bool quarantined = false;
};

struct HardwareBudgetV1 final {
  BackendV1 requested_backend = BackendV1::CpuScalar;
  std::uint32_t maximum_coefficients_per_tile =
      kMaximumCoefficientsPerTileV1;
  std::uint64_t maximum_scratch_bytes = kMaximumScratchBytesV1;
  std::uint16_t worker_count = 1;
  AccelerationEvidenceV1 acceleration{};
};

// `frequency_bin_count` in the canonical metadata is the number of
// non-negative bins emitted for one real analysis block.  The implied real
// block length is 2 * (frequency_bin_count - 1); negative frequencies are
// derived by Hermitian conjugation and are never a second emitted product.
// `phase_origin_bin` selects a local chart.  A positive half-spectrum can
// cross the single cyclic seam at most once because origin < full cycle.
struct PlanV1 final {
  AudioMetadataV1 metadata{};
  std::uint16_t spatial_channel_count = 0;
  std::uint32_t maximum_coefficients_per_tile =
      kMaximumCoefficientsPerTileV1;
  std::uint16_t phase_origin_bin = 0;
  QuantizationModeV1 quantization_mode = QuantizationModeV1::LosslessExact;
  std::int64_t quantization_step_q31 = 1;
  std::int64_t declared_maximum_absolute_error_q31 = 0;
};

struct LayoutV1 final {
  TopologyV1 topology = TopologyV1::Planar;
  OrientationV1 seam_orientation = OrientationV1::Normal;
  std::uint16_t time_bin_count = 0;
  std::uint16_t positive_frequency_bin_count = 0;
  std::uint16_t full_frequency_bin_count = 0;
  std::uint16_t spatial_channel_count = 0;
  std::uint64_t pcm_sample_count = 0;
  std::uint64_t emitted_coefficient_count = 0;
  std::uint64_t full_hermitian_coefficient_count = 0;
  std::uint32_t tile_count = 0;
  std::uint64_t metadata_hash = 0;
};

struct CoefficientAddressV1 final {
  std::uint16_t time_bin = 0;
  std::uint16_t frequency_bin = 0;
  std::uint16_t spatial_channel = 0;
  OrientationV1 orientation = OrientationV1::Normal;
};

struct PhaseAddressV1 final {
  std::uint16_t phase_bin = 0;
  std::uint16_t spatial_channel = 0;
  OrientationV1 orientation = OrientationV1::Normal;
};

struct TileDescriptorV1 final {
  std::uint32_t sequence = 0;
  std::uint64_t first_coefficient = 0;
  std::uint32_t coefficient_count = 0;

  friend constexpr bool operator==(const TileDescriptorV1 &,
                                   const TileDescriptorV1 &) = default;
};

struct DecodedSampleV1 final {
  std::uint64_t pcm_index = 0;
  std::int32_t sample_q31 = 0;

  friend constexpr bool operator==(const DecodedSampleV1 &,
                                   const DecodedSampleV1 &) = default;
};

struct ReceiptV1 final {
  ErrorV1 error = ErrorV1::None;
  BackendV1 requested_backend = BackendV1::CpuScalar;
  BackendV1 executed_backend = BackendV1::CpuScalar;
  FallbackReasonV1 fallback_reason = FallbackReasonV1::None;
  TopologyV1 topology = TopologyV1::Planar;
  OrientationV1 seam_orientation = OrientationV1::Normal;
  QuantizationModeV1 quantization_mode = QuantizationModeV1::LosslessExact;
  std::uint64_t metadata_hash = 0;
  std::uint64_t input_sample_count = 0;
  std::uint64_t emitted_coefficient_count = 0;
  std::uint64_t full_hermitian_coefficient_count = 0;
  std::uint64_t operation_count = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t peak_scratch_bytes = 0;
  std::uint32_t tile_count = 0;
  std::uint32_t semantic_sideband_count = 0;
  std::uint32_t tile_sequence = 0;
  std::uint64_t tile_first_coefficient = 0;
  std::uint32_t tile_coefficient_count = 0;
  std::uint32_t decoded_tile_sample_count = 0;
  std::int64_t guaranteed_maximum_absolute_error_q31 = 0;
  std::int64_t measured_maximum_absolute_error_q31 = 0;
  std::uint64_t coefficient_hash = 0;
  bool hermitian_constraints_preserved = false;
  bool seam_roundtrip_verified = false;
};

struct EncodeRequestV1 final {
  PlanV1 plan{};
  std::span<const std::int32_t> pcm_q31{};
  std::span<const SemanticSidebandV1> semantic_sidebands{};
  std::span<ComplexQ31V1> output_coefficients{};
  std::span<SemanticSidebandV1> output_sidebands{};
  std::span<ComplexQ31V1> caller_scratch_coefficients{};
  std::span<SemanticSidebandV1> caller_scratch_sidebands{};
  HardwareBudgetV1 budget{};
  ExecutionControlV1 control{};
};

struct DecodeRequestV1 final {
  PlanV1 plan{};
  std::span<const ComplexQ31V1> input_coefficients{};
  std::span<const SemanticSidebandV1> input_sidebands{};
  std::span<std::int32_t> output_pcm_q31{};
  std::span<SemanticSidebandV1> output_sidebands{};
  std::span<std::int32_t> caller_scratch_pcm_q31{};
  std::span<SemanticSidebandV1> caller_scratch_sidebands{};
  HardwareBudgetV1 budget{};
  ExecutionControlV1 control{};
};

[[nodiscard]] ErrorV1 build_layout(const PlanV1 &plan,
                                   const HardwareBudgetV1 &budget,
                                   LayoutV1 &output) noexcept;

// These indexed operations are O(1); they do not enumerate hidden axes or
// materialize the negative Hermitian half.  Orientation is the chart state
// after the single Möbius seam has been crossed by the selected origin.
[[nodiscard]] ErrorV1 coefficient_address(const PlanV1 &plan,
                                          std::uint64_t linear_index,
                                          CoefficientAddressV1 &output) noexcept;
[[nodiscard]] ErrorV1 coefficient_index(const PlanV1 &plan,
                                        const CoefficientAddressV1 &address,
                                        std::uint64_t &output) noexcept;
[[nodiscard]] ErrorV1 tile_descriptor(const PlanV1 &plan,
                                      const HardwareBudgetV1 &budget,
                                      std::uint32_t sequence,
                                      TileDescriptorV1 &output) noexcept;
[[nodiscard]] ErrorV1 normalize_phase_coordinate(
    const PlanV1 &plan, std::int64_t lifted_phase,
    std::int64_t lifted_spatial, PhaseAddressV1 &output) noexcept;
[[nodiscard]] ErrorV1 step_phase(const PlanV1 &plan,
                                 const PhaseAddressV1 &origin,
                                 bool forward,
                                 PhaseAddressV1 &output) noexcept;

[[nodiscard]] ErrorV1 encode(const EncodeRequestV1 &request,
                             ReceiptV1 &receipt) noexcept;
[[nodiscard]] ErrorV1 decode(const DecodeRequestV1 &request,
                             ReceiptV1 &receipt) noexcept;

// Tile operations are independently transactional.  They read the full
// canonical PCM/coefficient view but stage only one tile, allowing a caller
// owned stream/ring to keep scratch bounded by the declared tile capacity.
struct EncodeTileRequestV1 final {
  PlanV1 plan{};
  TileDescriptorV1 tile{};
  std::span<const std::int32_t> pcm_q31{};
  std::span<ComplexQ31V1> output_coefficients{};
  std::span<ComplexQ31V1> caller_scratch_coefficients{};
  HardwareBudgetV1 budget{};
  ExecutionControlV1 control{};
};

struct DecodeTileRequestV1 final {
  PlanV1 plan{};
  TileDescriptorV1 tile{};
  std::span<const ComplexQ31V1> input_coefficients{};
  std::span<DecodedSampleV1> output_samples{};
  std::span<DecodedSampleV1> caller_scratch_samples{};
  HardwareBudgetV1 budget{};
  ExecutionControlV1 control{};
};

[[nodiscard]] ErrorV1 encode_tile(const EncodeTileRequestV1 &request,
                                  ReceiptV1 &receipt) noexcept;
[[nodiscard]] ErrorV1 decode_tile(const DecodeTileRequestV1 &request,
                                  ReceiptV1 &receipt) noexcept;

// Expands an emitted non-negative spectrum into a full Hermitian spectrum for
// a device/kernel that needs it.  This is an explicit O(N) view operation,
// not part of the encoded payload and not a hidden dimensional product.
[[nodiscard]] ErrorV1 expand_hermitian(
    const PlanV1 &plan, std::span<const ComplexQ31V1> positive_coefficients,
    std::span<ComplexQ31V1> full_coefficients) noexcept;
[[nodiscard]] ErrorV1 verify_hermitian(
    const PlanV1 &plan, std::span<const ComplexQ31V1> full_coefficients,
    std::uint64_t &operation_count) noexcept;

[[nodiscard]] BackendV1 select_backend(const HardwareBudgetV1 &budget,
                                       FallbackReasonV1 &reason) noexcept;
[[nodiscard]] const char *error_name(ErrorV1 error) noexcept;

} // namespace latticewake::audio::codec::mobius_v1
