#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::render::capture {

constexpr std::uint32_t kRgbaCaptureAnalysisVersionV1 = 1U;
constexpr std::uint16_t kMaximumCaptureWidthV1 = 1280U;
constexpr std::uint16_t kMaximumCaptureHeightV1 = 720U;
constexpr std::size_t kLuminanceBinCountV1 = 16U;

enum class RgbaCaptureAnalysisStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidRequest,
  CapacityExceeded,
  StaleIdentity,
  HashMismatch,
  BlankFrame,
  InvalidAlpha,
  MissingAccessibilityEquivalent,
  OverlappingOutput,
  NonCanonicalReceipt,
};

struct RgbaCaptureAnalysisRequestV1 final {
  std::span<const std::byte> rgba{};
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint32_t stride_bytes = 0;
  std::uint64_t expected_rgba_hash = 0;
  std::uint64_t source_generation = 0;
  std::uint64_t source_tick = 0;
  std::uint64_t source_hash = 0;
  std::uint64_t projection_hash = 0;
  std::uint64_t renderer_identity = 0;
  std::uint64_t camera_identity = 0;
  std::uint64_t quality_identity = 0;
  std::uint16_t safe_left = 0;
  std::uint16_t safe_top = 0;
  std::uint16_t safe_right = 0;
  std::uint16_t safe_bottom = 0;
  std::uint8_t require_opaque_alpha = 1;
  std::uint8_t critical_visual_cue_present = 0;
  std::uint8_t caption_equivalent_present = 0;
  std::uint8_t audio_equivalent_present = 0;
  std::uint8_t haptic_equivalent_present = 0;
  const std::atomic_bool *cancel_requested = nullptr;
};

struct RgbaCaptureAnalysisReceiptV1 final {
  std::uint32_t version = kRgbaCaptureAnalysisVersionV1;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint32_t stride_bytes = 0;
  std::uint64_t byte_count = 0;
  std::uint64_t rgba_hash = 0;
  std::uint64_t source_generation = 0;
  std::uint64_t source_tick = 0;
  std::uint64_t source_hash = 0;
  std::uint64_t projection_hash = 0;
  std::uint64_t renderer_identity = 0;
  std::uint64_t camera_identity = 0;
  std::uint64_t quality_identity = 0;
  std::uint64_t pixel_count = 0;
  std::uint64_t non_background_pixels = 0;
  std::uint64_t low_clipped_channels = 0;
  std::uint64_t high_clipped_channels = 0;
  std::uint64_t non_opaque_pixels = 0;
  std::uint64_t safe_region_non_background_pixels = 0;
  std::uint64_t work_units = 0;
  std::uint32_t minimum_luminance = 0;
  std::uint32_t maximum_luminance = 0;
  std::uint32_t contrast_span = 0;
  std::uint8_t accessibility_equivalent_count = 0;
  std::uint8_t blank = 0;
  std::uint16_t reserved = 0;
  std::uint64_t luminance_bins[kLuminanceBinCountV1]{};
  std::uint64_t receipt_digest = 0;
};

[[nodiscard]] std::uint64_t
compute_rgba_hash_v1(std::span<const std::byte> rgba) noexcept;
[[nodiscard]] std::uint64_t compute_rgba_rows_hash_v1(
    std::span<const std::byte> rgba, std::uint16_t width,
    std::uint16_t height, std::uint32_t stride_bytes) noexcept;
[[nodiscard]] std::uint64_t compute_rgba_capture_analysis_digest_v1(
    const RgbaCaptureAnalysisReceiptV1 &receipt) noexcept;
[[nodiscard]] RgbaCaptureAnalysisStatusV1 analyze_rgba_capture_v1(
    const RgbaCaptureAnalysisRequestV1 &request,
    RgbaCaptureAnalysisReceiptV1 &output) noexcept;
[[nodiscard]] RgbaCaptureAnalysisStatusV1 validate_rgba_capture_analysis_v1(
    const RgbaCaptureAnalysisReceiptV1 &receipt) noexcept;

} // namespace latticewake::render::capture
