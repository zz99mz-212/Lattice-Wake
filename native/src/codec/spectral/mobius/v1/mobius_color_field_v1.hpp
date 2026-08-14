#pragma once

#include "codec/mobius/mobius_topology_v1.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

// This header is deliberately a consumer-side colour contract.  It does not
// own frame geometry, spectral basis metadata, or a game-state authority.  A
// caller supplies the versioned topology descriptor from codec/mobius; this
// module only derives fixed-point colour samples and an optional permutation
// stream from that descriptor.
namespace latticewake::codec::spectral::mobius::v1 {

namespace topology = ::latticewake::codec::mobius;

inline constexpr std::uint32_t kContractMagicV1 = UINT32_C(0x31434d4d);
inline constexpr std::uint16_t kContractMajorV1 = 1;
inline constexpr std::uint16_t kContractMinorV1 = 0;
inline constexpr std::uint16_t kQ16MaximumV1 = UINT16_MAX;
inline constexpr std::uint64_t kMaximumSamplesV1 = UINT64_C(16) * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumWorkUnitsV1 = UINT64_C(128) * 1'024U * 1'024U;
inline constexpr std::uint32_t kMaximumAudioBinsV1 = 4'096;
inline constexpr std::uint32_t kMaximumTileSamplesV1 = 4'096;
inline constexpr std::uint64_t kMaximumCallerScratchBytesV1 =
    UINT64_C(64) * 1'024U * 1'024U;
inline constexpr std::uint64_t kPaletteAuthorityV1 =
    topology::kDerivedPresentationAuthorityV1 ^ UINT64_C(0x6d6f626975736331);

enum class DomainV1 : std::uint8_t { Video = 1, Audio = 2 };

enum class OperationV1 : std::uint8_t { Encode = 1, Decode = 2 };

enum class QuantizationModeV1 : std::uint8_t {
  LosslessExact = 1,
  BoundedUniform = 2,
};

enum class GamutPolicyV1 : std::uint8_t { UnitCubeClamp = 1 };

enum class AccessibilityPolicyV1 : std::uint8_t {
  Unconstrained = 0,
  ContrastAndAxisSafe = 1,
};

enum class ErrorV1 : std::uint8_t {
  None = 0,
  InvalidIdentity,
  UnsupportedVersion,
  InvalidDomain,
  InvalidTopology,
  InvalidExtent,
  InvalidSpectralChannels,
  InvalidPolicy,
  InvalidQuantization,
  InvalidSample,
  NonCanonicalSample,
  InvalidBuffer,
  AliasedBuffer,
  Overflow,
  LimitExceeded,
  SeamMismatch,
  Cancelled,
  DeadlineExceeded,
  CallbackRejected,
};

struct ColorQ16V1 final {
  // Linear, unsigned unit-cube channels.  Floating point is intentionally
  // absent from the stream representation: NaN and infinity cannot enter the
  // encoded colour path.
  std::uint16_t r = 0;
  std::uint16_t g = 0;
  std::uint16_t b = 0;

  friend constexpr bool operator==(const ColorQ16V1 &, const ColorQ16V1 &) =
      default;
};

struct QuantizationV1 final {
  QuantizationModeV1 mode = QuantizationModeV1::LosslessExact;
  // A step of one is lossless.  BoundedUniform uses floor-to-step quantizing;
  // the reconstruction error is therefore at most step - 1 Q0.16 units.
  std::uint16_t step_q16 = 1;
};

struct PalettePolicyV1 final {
  GamutPolicyV1 gamut = GamutPolicyV1::UnitCubeClamp;
  AccessibilityPolicyV1 accessibility =
      AccessibilityPolicyV1::ContrastAndAxisSafe;
  ColorQ16V1 background{0x0800, 0x0800, 0x1000};
  std::uint16_t minimum_luma_delta_q16 = 4'096;
  std::uint16_t minimum_axis_delta_q16 = 2'048;
};

struct PlanV1 final {
  DomainV1 domain = DomainV1::Video;
  // Exactly one descriptor is consumed according to domain.  The descriptor
  // and its descriptor hash remain owned by codec/mobius.
  topology::FrameLayoutV1 video_layout{};
  topology::AudioTimeFrequencyMetadataV1 audio_metadata{};
  std::uint64_t seed = 0;
  QuantizationV1 quantization{};
  PalettePolicyV1 palette{};
  // Streaming APIs use this only as an advisory requested tile size.  It is
  // bounded again by LimitsV1 and the caller's scratch span.
  std::uint32_t tile_sample_capacity = 1'024;
};

struct LimitsV1 final {
  std::uint32_t maximum_width = topology::kMaximumCodedWidthV1;
  std::uint32_t maximum_height = topology::kMaximumCodedHeightV1;
  std::uint8_t maximum_spectral_channels =
      topology::kMaximumSpectralChannelsV1;
  std::uint64_t maximum_samples = kMaximumSamplesV1;
  std::uint64_t maximum_work_units = kMaximumWorkUnitsV1;
  std::uint32_t maximum_tile_samples = kMaximumTileSamplesV1;
  std::uint64_t maximum_caller_scratch_bytes =
      kMaximumCallerScratchBytesV1;
};

struct ExecutionControlV1 final {
  const std::atomic_bool *cancelled = nullptr;
  bool has_deadline = false;
  std::chrono::steady_clock::time_point deadline{};
};

struct GridV1 final {
  topology::TopologyV1 topology = topology::TopologyV1::Mobius;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t spectral_channels = 0;
  std::uint64_t sample_count = 0;
  std::uint64_t descriptor_hash = 0;
  std::uint64_t seam_hash = 0;
};

struct PlanReceiptV1 final {
  DomainV1 domain = DomainV1::Video;
  topology::TopologyV1 topology = topology::TopologyV1::Mobius;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t spectral_channels = 0;
  std::uint64_t descriptor_hash = 0;
  std::uint64_t seam_hash = 0;
  std::uint64_t sample_count = 0;
  std::uint64_t plan_digest = 0;
  std::uint64_t validation_work_units = 0;
};

struct ReceiptV1 final {
  DomainV1 domain = DomainV1::Video;
  OperationV1 operation = OperationV1::Encode;
  topology::TopologyV1 topology = topology::TopologyV1::Mobius;
  QuantizationModeV1 quantization_mode = QuantizationModeV1::LosslessExact;
  std::uint16_t quantization_step_q16 = 1;
  std::uint16_t maximum_error_q16 = 0;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t spectral_channels = 0;
  std::uint64_t descriptor_hash = 0;
  std::uint64_t seam_hash = 0;
  std::uint64_t plan_digest = 0;
  std::uint64_t sample_count = 0;
  std::uint64_t tile_count = 0;
  std::uint64_t caller_scratch_bytes = 0;
  std::uint64_t peak_internal_bytes = 0;
  std::uint64_t validation_work_units = 0;
  std::uint64_t mapping_operations = 0;
  std::uint64_t colour_operations = 0;
  std::uint64_t digest_operations = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  // The canonical digest is an order-independent digest of logical samples
  // keyed by canonical raster coordinate.  The stream digest is ordered and
  // covers encoded traversal order.  Both are stable across encode/decode.
  std::uint64_t canonical_digest = 0;
  std::uint64_t stream_digest = 0;
};

struct PaletteReceiptV1 final {
  DomainV1 domain = DomainV1::Video;
  topology::TopologyV1 topology = topology::TopologyV1::Mobius;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t spectral_channels = 0;
  std::uint64_t descriptor_hash = 0;
  std::uint64_t seam_hash = 0;
  std::uint64_t plan_digest = 0;
  std::uint64_t palette_digest = 0;
  std::uint64_t sample_count = 0;
  std::uint64_t tile_count = 0;
  std::uint64_t caller_scratch_bytes = 0;
  std::uint64_t peak_internal_bytes = 0;
  std::uint64_t validation_work_units = 0;
  std::uint64_t sampling_operations = 0;
  std::uint64_t gamut_operations = 0;
  std::uint64_t accessibility_operations = 0;
  std::uint64_t digest_operations = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
};

struct ColorTileV1 final {
  std::uint64_t sequence = 0;
  std::uint64_t first_index = 0;
  std::span<const ColorQ16V1> samples{};
};

using ColorTileSinkV1 = bool (*)(const ColorTileV1 &tile, void *user) noexcept;

// Validate the owner-supplied topology descriptor and bind this consumer
// contract to its descriptor/seam hashes.  This invokes the existing Mobius
// seam verifier; this module intentionally has no second seam implementation.
[[nodiscard]] ErrorV1 inspect_plan_v1(const PlanV1 &plan, const LimitsV1 &limits,
                                      PlanReceiptV1 &receipt) noexcept;

// Convert a bounded [0,1] floating input at an API boundary to fixed-point.
// The core and all receipts remain integer-only.  Non-finite and out-of-range
// values fail before any conversion or publication.
[[nodiscard]] ErrorV1 quantize_external_color_v1(
    double r, double g, double b, const QuantizationV1 &quantization,
    ColorQ16V1 &output) noexcept;

// Generate a seeded, deterministic colour field in canonical raster order.
// The output may contain partial samples after cancellation; the receipt is
// committed only on success.  Use generate_palette_tiles_v1 for bounded
// streaming scratch.
[[nodiscard]] ErrorV1 generate_palette_v1(
    const PlanV1 &plan, const LimitsV1 &limits, std::span<ColorQ16V1> output,
    const ExecutionControlV1 &control, PaletteReceiptV1 &receipt) noexcept;

// Sample one canonical spatial/spectral address.  On a Mobius seam the
// existing topology mapping identifies (width - 1, v, s) with
// (0, height - 1 - v, channels - 1 - s), making the spectral twist explicit.
[[nodiscard]] ErrorV1 sample_palette_v1(
    const PlanV1 &plan, const LimitsV1 &limits, std::uint32_t u,
    std::uint32_t v, std::uint8_t spectral_channel, ColorQ16V1 &output) noexcept;

// Generate palette samples with caller-owned bounded scratch.  The sink must
// consume each tile synchronously; the span is invalid after the callback.
[[nodiscard]] ErrorV1 generate_palette_tiles_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<ColorQ16V1> caller_scratch, ColorTileSinkV1 sink, void *user,
    const ExecutionControlV1 &control, PaletteReceiptV1 &receipt) noexcept;

// Transform a canonical colour field to/from Mobius traversal order.  This is
// O(N) with O(1) topology lookup per sample and no dense auxiliary spectral or
// dimensional expansion.  Input, output, and scratch must be disjoint.  The
// output and receipt are committed only after final cancellation validation.
[[nodiscard]] ErrorV1 transform_v1(
    const PlanV1 &plan, const LimitsV1 &limits, OperationV1 operation,
    std::span<const ColorQ16V1> input, std::span<ColorQ16V1> output,
    std::span<ColorQ16V1> caller_scratch, const ExecutionControlV1 &control,
    ReceiptV1 &receipt) noexcept;

// Encode directly to bounded tiles in traversal order.  This is the streaming
// path for large consumer/prosumer frames: scratch is O(tile size), work is
// O(N), and every source sample is visited once.
[[nodiscard]] ErrorV1 encode_tiles_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<const ColorQ16V1> canonical_input,
    std::span<ColorQ16V1> caller_scratch, ColorTileSinkV1 sink, void *user,
    const ExecutionControlV1 &control, ReceiptV1 &receipt) noexcept;

// O(1) indexed seek into a canonical or encoded span.  The topology helper's
// arithmetic index is used directly; no tile enumeration is performed.
[[nodiscard]] ErrorV1 seek_v1(
    const PlanV1 &plan, const LimitsV1 &limits, OperationV1 operation,
    std::span<const ColorQ16V1> samples, std::uint64_t logical_index,
    ColorQ16V1 &output) noexcept;

[[nodiscard]] const char *error_name_v1(ErrorV1 error) noexcept;

} // namespace latticewake::codec::spectral::mobius::v1
