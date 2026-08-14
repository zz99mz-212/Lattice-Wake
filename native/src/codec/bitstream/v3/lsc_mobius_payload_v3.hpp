#pragma once

#include "codec/mobius/mobius_topology_v1.hpp"
#include "codec/transform/lsc_spectral_transform_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// LSM v3 is deliberately a new, additive syntax.  It does not change the
// fixed bytes or the interpretation of the LSC v1/v2 contracts.
namespace latticewake::codec::lsc::v3 {

inline constexpr std::array<std::uint8_t, 4> kMagic{'L', 'S', 'M', 0x1a};
inline constexpr std::uint16_t kMajor = 3;
inline constexpr std::uint16_t kMinor = 0;
inline constexpr std::size_t kHeaderBytes = 320;
inline constexpr std::size_t kMetadataBytes = 160;
inline constexpr std::size_t kColorMetadataBytes = 64;
inline constexpr std::size_t kAudioMetadataBytes = 96;
inline constexpr std::size_t kBasisHeaderBytes = 16;
inline constexpr std::size_t kBasisEntryBytes = 32;
inline constexpr std::size_t kTileHeaderBytes = 96;
inline constexpr std::size_t kIndexHeaderBytes = 32;
inline constexpr std::size_t kIndexEntryBytes = 64;

inline constexpr std::uint32_t kMaximumWidth = 12'288;
inline constexpr std::uint32_t kMaximumHeight = 6'480;
inline constexpr std::uint32_t kMaximumAudioBins = 4'096;
inline constexpr std::uint8_t kMaximumChannels = 64;
inline constexpr std::uint32_t kMaximumTiles = 4'096;
inline constexpr std::uint64_t kMaximumStreamBytes = 64U * 1024U * 1024U;
inline constexpr std::uint64_t kMaximumDecodedBytes = 128U * 1024U * 1024U;
inline constexpr std::uint64_t kMaximumTileDecodedBytes = 16U * 1024U * 1024U;
inline constexpr std::uint64_t kMaximumWorkspaceBytes = 64U * 1024U * 1024U;
inline constexpr std::uint8_t kMaximumAccessibilityCues = 16;

enum class TopologyV3 : std::uint8_t {
  Planar = static_cast<std::uint8_t>(mobius::TopologyV1::Planar),
  Mobius = static_cast<std::uint8_t>(mobius::TopologyV1::Mobius),
};

enum class ColorModelV3 : std::uint8_t {
  SpectralLinear = 1,
  RgbLinear = 2,
  RgbSrgb = 3,
  XyzD65 = 4,
};

enum class TransferFunctionV3 : std::uint8_t {
  Linear = 1,
  Srgb = 2,
  Pq = 3,
  Hlg = 4,
};

enum class PrimariesV3 : std::uint8_t {
  Spectral = 1,
  Rec709 = 2,
  Rec2020 = 3,
  P3D65 = 4,
};

enum class WhitePointV3 : std::uint8_t {
  None = 0,
  D65 = 1,
  D60 = 2,
};

enum class AlphaModeV3 : std::uint8_t {
  Opaque = 1,
  Straight = 2,
  Premultiplied = 3,
};

enum class AccessibilityCueV3 : std::uint16_t {
  LuminanceContrast = 1U << 0U,
  PhaseSonification = 1U << 1U,
  SeamOrientation = 1U << 2U,
  SubtitleSafe = 1U << 3U,
  ColorBlindSafe = 1U << 4U,
  HapticFallback = 1U << 5U,
  DistanceAttenuation = 1U << 6U,
  HiddenAxisWarning = 1U << 7U,
};

enum class FlagsV3 : std::uint32_t {
  ColorPresent = 1U << 0U,
  AudioPresent = 1U << 1U,
  ColorComplex = 1U << 2U,
  AudioComplex = 1U << 3U,
  LosslessExact = 1U << 4U,
};

[[nodiscard]] constexpr std::uint32_t operator|(FlagsV3 left,
                                                FlagsV3 right) noexcept {
  return static_cast<std::uint32_t>(left) | static_cast<std::uint32_t>(right);
}

enum class ErrorV3 : std::uint8_t {
  None = 0,
  InvalidArgument,
  InvalidMagic,
  UnsupportedVersion,
  NonzeroReserved,
  InvalidMetadata,
  InvalidColorMetadata,
  InvalidAudioMetadata,
  InvalidTopology,
  InvalidBasis,
  InvalidExtent,
  InvalidTileGeometry,
  InvalidIndex,
  InvalidPhasePolicy,
  UnsupportedQuantization,
  InvalidBuffer,
  AliasedBuffer,
  WorkspaceTooSmall,
  Overflow,
  LimitExceeded,
  Truncated,
  CorruptHeader,
  CorruptTile,
  DigestMismatch,
  SeekNotFound,
  Cancelled,
  DeadlineExceeded,
};

struct ResultV3 final {
  ErrorV3 error = ErrorV3::None;
  const char *detail = "ok";

  [[nodiscard]] explicit operator bool() const noexcept {
    return error == ErrorV3::None;
  }
};

struct DigestV3 final {
  std::array<std::uint8_t, 32> bytes{};
  [[nodiscard]] friend constexpr bool operator==(const DigestV3 &left,
                                                 const DigestV3 &right) noexcept {
    return left.bytes == right.bytes;
  }
};

struct ExecutionControlV3 final {
  const mobius::ExecutionControlV1 *topology_control = nullptr;
};

struct LimitsV3 final {
  std::uint32_t maximum_width = kMaximumWidth;
  std::uint32_t maximum_height = kMaximumHeight;
  std::uint32_t maximum_audio_bins = kMaximumAudioBins;
  std::uint8_t maximum_channels = kMaximumChannels;
  std::uint32_t maximum_tiles = kMaximumTiles;
  std::uint64_t maximum_stream_bytes = kMaximumStreamBytes;
  std::uint64_t maximum_decoded_bytes = kMaximumDecodedBytes;
  std::uint64_t maximum_tile_decoded_bytes = kMaximumTileDecodedBytes;
  std::uint64_t maximum_workspace_bytes = kMaximumWorkspaceBytes;
};

struct ColorMetadataV3 final {
  ColorModelV3 model = ColorModelV3::SpectralLinear;
  TransferFunctionV3 transfer = TransferFunctionV3::Linear;
  PrimariesV3 primaries = PrimariesV3::Spectral;
  WhitePointV3 white_point = WhitePointV3::None;
  AlphaModeV3 alpha_mode = AlphaModeV3::Opaque;
  std::uint32_t metadata_flags = 0;
  std::uint32_t reference_white_q30 = UINT32_C(1) << 30U;
  std::uint32_t black_level_q30 = 0;
  std::uint32_t peak_luminance_q16 = 1U << 16U;
  std::uint32_t surround_luminance_q16 = 1U << 15U;
  std::uint64_t basis_identity = 0;
};

struct AudioMetadataV3 final {
  std::uint32_t sample_rate_hz = 0;
  std::uint32_t time_bins = 0;
  std::uint32_t frequency_bins = 0;
  std::uint64_t spectral_basis_identity = 0;
  std::uint64_t spatial_basis_identity = 0;
  std::uint64_t object_layout_identity = 0;
  std::uint8_t object_count = 0;
  std::uint8_t rendered_voice_count = 0;
  std::uint8_t accessibility_critical_cue_count = 0;
  std::uint8_t accessibility_cue_count = 0;
  std::uint16_t hidden_axis_signature_mask = 0;
  std::uint16_t accessibility_cue_mask = 0;
  mobius::PhasePolicyV1 phase_policy = mobius::PhasePolicyV1::PreserveComplex;
  std::int32_t seam_phase_turn_q31 = 0;
};

struct PayloadPlanV3 final {
  TopologyV3 topology = TopologyV3::Mobius;
  std::uint32_t color_width = 0;
  std::uint32_t color_height = 0;
  std::uint8_t color_channels = 0;
  std::uint32_t audio_time_bins = 0;
  std::uint32_t audio_frequency_bins = 0;
  std::uint8_t audio_channels = 0;
  std::uint16_t tile_width = 0;
  std::uint16_t tile_height = 0;
  transform::ComponentLayoutV1 color_component_layout =
      transform::ComponentLayoutV1::ScalarChannels;
  transform::ComponentLayoutV1 audio_component_layout =
      transform::ComponentLayoutV1::ComplexInterleaved;
  std::uint8_t color_signed_precision_bits = 16;
  std::uint8_t audio_signed_precision_bits = 16;
  std::uint32_t color_restart_interval_pixels = 256;
  std::uint32_t audio_restart_interval_pixels = 256;
  mobius::PhasePolicyV1 color_phase_policy =
      mobius::PhasePolicyV1::PreserveComplex;
  ColorMetadataV3 color_metadata{};
  AudioMetadataV3 audio_metadata{};
  mobius::SpectralBasisV1 color_basis{};
};

struct LayoutReceiptV3 final {
  std::uint32_t tiles_x = 0;
  std::uint32_t tiles_y = 0;
  std::uint32_t tile_count = 0;
  std::uint64_t metadata_bytes = 0;
  std::uint64_t basis_bytes = 0;
  std::uint64_t stream_bytes = 0;
  std::uint64_t total_payload_bytes = 0;
  std::uint64_t total_decoded_bytes = 0;
  std::uint64_t maximum_tile_decoded_bytes = 0;
  std::uint64_t required_workspace_bytes = 0;
  std::uint64_t work_units = 0;
};

struct ReceiptV3 final {
  std::uint64_t bytes = 0;
  std::uint32_t tile_count = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t required_workspace_bytes = 0;
  DigestV3 semantic_digest{};
  DigestV3 stream_digest{};
};

struct TileLocatorV3 final {
  std::uint32_t sequence = 0;
  std::uint32_t flags = 0;
  std::uint64_t tile_header_offset = 0;
  std::uint64_t payload_offset = 0;
  std::uint64_t payload_bytes = 0;
  std::uint64_t decoded_bytes = 0;
};

[[nodiscard]] ErrorV3 validate_plan(const PayloadPlanV3 &plan,
                                    const LimitsV3 &limits,
                                    LayoutReceiptV3 &receipt) noexcept;

[[nodiscard]] DigestV3 sha256_v3(std::span<const std::uint8_t> bytes) noexcept;
[[nodiscard]] std::uint32_t crc32c_v3(
    std::span<const std::uint8_t> bytes) noexcept;

// `staging` and `output` must be disjoint, and both must have room for the
// exact stream reported by validate_plan.  Neither output nor receipt is
// modified until every tile, digest, and final cancellation poll succeeds.
[[nodiscard]] ResultV3 encode_v3(
    const PayloadPlanV3 &plan, const LimitsV3 &limits,
    std::span<const std::int32_t> color_samples,
    std::span<const std::int32_t> audio_samples,
    std::span<std::uint8_t> output, std::span<std::uint8_t> staging,
    std::span<std::int32_t> workspace, const ExecutionControlV3 &control,
    ReceiptV3 &receipt) noexcept;

// Decode is also transactional: caller-visible planes and receipt are
// unchanged on malformed input, cancellation, deadline, or digest failure.
// `color_staging` and `audio_staging` must be disjoint from their outputs.
[[nodiscard]] ResultV3 decode_v3(
    std::span<const std::uint8_t> input, std::span<std::int32_t> color_output,
    std::span<std::int32_t> audio_output,
    std::span<std::int32_t> color_staging,
    std::span<std::int32_t> audio_staging, std::span<std::int32_t> workspace,
    const LimitsV3 &limits, const ExecutionControlV3 &control,
    PayloadPlanV3 &plan, ReceiptV3 &receipt) noexcept;

// O(1) indexed lookup.  This operation checks fixed-header/index bounds and
// returns the tile's immutable byte ranges; decode_v3 performs full stream
// identity validation.  `verify_tile` additionally validates the tile header
// and payload CRC without scanning unrelated tiles.
[[nodiscard]] ResultV3 seek_tile_v3(std::span<const std::uint8_t> input,
                                    std::uint32_t sequence,
                                    bool verify_tile,
                                    TileLocatorV3 &locator) noexcept;

[[nodiscard]] const char *error_name_v3(ErrorV3 error) noexcept;

} // namespace latticewake::codec::lsc::v3
