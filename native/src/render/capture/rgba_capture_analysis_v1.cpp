#include "render/capture/rgba_capture_analysis_v1.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace latticewake::render::capture {
namespace {
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
void mix(std::uint64_t &digest, std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    digest ^= (value >> shift) & UINT64_C(0xff);
    digest *= kFnvPrime;
  }
}
bool cancelled(const std::atomic_bool *flag) noexcept {
  return flag != nullptr && flag->load(std::memory_order_relaxed);
}
} // namespace

std::uint64_t compute_rgba_hash_v1(std::span<const std::byte> rgba) noexcept {
  auto digest = kFnvOffset;
  for (const auto value : rgba) {
    digest ^= static_cast<std::uint8_t>(value);
    digest *= kFnvPrime;
  }
  return digest;
}

std::uint64_t compute_rgba_rows_hash_v1(std::span<const std::byte> rgba,
                                        std::uint16_t width,
                                        std::uint16_t height,
                                        std::uint32_t stride_bytes) noexcept {
  const auto row_bytes = static_cast<std::size_t>(width) * 4U;
  auto digest = kFnvOffset;
  for (std::size_t y = 0; y < height; ++y) {
    const auto row = y * stride_bytes;
    if (row > rgba.size() || row_bytes > rgba.size() - row) return 0U;
    for (std::size_t x = 0; x < row_bytes; ++x) {
      digest ^= static_cast<std::uint8_t>(rgba[row + x]);
      digest *= kFnvPrime;
    }
  }
  return digest;
}

std::uint64_t compute_rgba_capture_analysis_digest_v1(
    const RgbaCaptureAnalysisReceiptV1 &receipt) noexcept {
  auto digest = kFnvOffset;
  mix(digest, receipt.version);
  mix(digest, receipt.width);
  mix(digest, receipt.height);
  mix(digest, receipt.stride_bytes);
  mix(digest, receipt.byte_count);
  mix(digest, receipt.rgba_hash);
  mix(digest, receipt.source_generation);
  mix(digest, receipt.source_tick);
  mix(digest, receipt.source_hash);
  mix(digest, receipt.projection_hash);
  mix(digest, receipt.renderer_identity);
  mix(digest, receipt.camera_identity);
  mix(digest, receipt.quality_identity);
  mix(digest, receipt.pixel_count);
  mix(digest, receipt.non_background_pixels);
  mix(digest, receipt.low_clipped_channels);
  mix(digest, receipt.high_clipped_channels);
  mix(digest, receipt.non_opaque_pixels);
  mix(digest, receipt.safe_region_non_background_pixels);
  mix(digest, receipt.work_units);
  mix(digest, receipt.minimum_luminance);
  mix(digest, receipt.maximum_luminance);
  mix(digest, receipt.contrast_span);
  mix(digest, receipt.accessibility_equivalent_count);
  mix(digest, receipt.blank);
  for (const auto bin : receipt.luminance_bins) mix(digest, bin);
  return digest;
}

RgbaCaptureAnalysisStatusV1 analyze_rgba_capture_v1(
    const RgbaCaptureAnalysisRequestV1 &request,
    RgbaCaptureAnalysisReceiptV1 &output) noexcept {
  if (cancelled(request.cancel_requested))
    return RgbaCaptureAnalysisStatusV1::Cancelled;
  if (request.width == 0U || request.height == 0U ||
      request.width > kMaximumCaptureWidthV1 ||
      request.height > kMaximumCaptureHeightV1)
    return RgbaCaptureAnalysisStatusV1::CapacityExceeded;
  const auto row_bytes = static_cast<std::uint64_t>(request.width) * 4U;
  const auto required_bytes =
      static_cast<std::uint64_t>(request.stride_bytes) *
          static_cast<std::uint64_t>(request.height - 1U) +
      row_bytes;
  if (request.stride_bytes < row_bytes || required_bytes != request.rgba.size() ||
      request.safe_left >= request.safe_right ||
      request.safe_top >= request.safe_bottom ||
      request.safe_right > request.width || request.safe_bottom > request.height)
    return RgbaCaptureAnalysisStatusV1::InvalidRequest;
  if (request.expected_rgba_hash == 0U || request.source_generation == 0U ||
      request.source_hash == 0U || request.projection_hash == 0U ||
      request.renderer_identity == 0U || request.camera_identity == 0U ||
      request.quality_identity == 0U)
    return RgbaCaptureAnalysisStatusV1::StaleIdentity;
  const auto actual_hash = compute_rgba_rows_hash_v1(
      request.rgba, request.width, request.height, request.stride_bytes);
  if (actual_hash != request.expected_rgba_hash)
    return RgbaCaptureAnalysisStatusV1::HashMismatch;
  const auto equivalents = static_cast<std::uint8_t>(
      request.caption_equivalent_present + request.audio_equivalent_present +
      request.haptic_equivalent_present);
  if (request.critical_visual_cue_present != 0U && equivalents == 0U)
    return RgbaCaptureAnalysisStatusV1::MissingAccessibilityEquivalent;

  RgbaCaptureAnalysisReceiptV1 candidate{};
  candidate.width = request.width;
  candidate.height = request.height;
  candidate.stride_bytes = request.stride_bytes;
  candidate.byte_count = required_bytes;
  candidate.rgba_hash = actual_hash;
  candidate.source_generation = request.source_generation;
  candidate.source_tick = request.source_tick;
  candidate.source_hash = request.source_hash;
  candidate.projection_hash = request.projection_hash;
  candidate.renderer_identity = request.renderer_identity;
  candidate.camera_identity = request.camera_identity;
  candidate.quality_identity = request.quality_identity;
  candidate.pixel_count = static_cast<std::uint64_t>(request.width) * request.height;
  candidate.minimum_luminance = std::numeric_limits<std::uint32_t>::max();
  candidate.accessibility_equivalent_count = equivalents;

  for (std::uint32_t y = 0; y < request.height; ++y) {
    if (cancelled(request.cancel_requested))
      return RgbaCaptureAnalysisStatusV1::Cancelled;
    const auto row = static_cast<std::size_t>(y) * request.stride_bytes;
    for (std::uint32_t x = 0; x < request.width; ++x) {
      const auto at = row + static_cast<std::size_t>(x) * 4U;
      const auto r = static_cast<std::uint8_t>(request.rgba[at]);
      const auto g = static_cast<std::uint8_t>(request.rgba[at + 1U]);
      const auto b = static_cast<std::uint8_t>(request.rgba[at + 2U]);
      const auto a = static_cast<std::uint8_t>(request.rgba[at + 3U]);
      const auto luminance = static_cast<std::uint32_t>(54U * r + 183U * g + 19U * b) >> 8U;
      candidate.minimum_luminance = std::min(candidate.minimum_luminance, luminance);
      candidate.maximum_luminance = std::max(candidate.maximum_luminance, luminance);
      ++candidate.luminance_bins[std::min<std::size_t>(luminance / 16U, 15U)];
      if (r != 0U || g != 0U || b != 0U) {
        ++candidate.non_background_pixels;
        if (x >= request.safe_left && x < request.safe_right &&
            y >= request.safe_top && y < request.safe_bottom)
          ++candidate.safe_region_non_background_pixels;
      }
      candidate.low_clipped_channels +=
          static_cast<std::uint64_t>(r == 0U) + static_cast<std::uint64_t>(g == 0U) +
          static_cast<std::uint64_t>(b == 0U);
      candidate.high_clipped_channels +=
          static_cast<std::uint64_t>(r == 255U) + static_cast<std::uint64_t>(g == 255U) +
          static_cast<std::uint64_t>(b == 255U);
      candidate.non_opaque_pixels += static_cast<std::uint64_t>(a != 255U);
    }
  }
  candidate.work_units = candidate.pixel_count;
  candidate.blank = static_cast<std::uint8_t>(candidate.non_background_pixels == 0U);
  candidate.contrast_span = candidate.maximum_luminance - candidate.minimum_luminance;
  if (candidate.blank != 0U) return RgbaCaptureAnalysisStatusV1::BlankFrame;
  if (request.require_opaque_alpha != 0U && candidate.non_opaque_pixels != 0U)
    return RgbaCaptureAnalysisStatusV1::InvalidAlpha;
  if (cancelled(request.cancel_requested))
    return RgbaCaptureAnalysisStatusV1::Cancelled;
  candidate.receipt_digest = compute_rgba_capture_analysis_digest_v1(candidate);
  output = candidate;
  return RgbaCaptureAnalysisStatusV1::Ready;
}

RgbaCaptureAnalysisStatusV1 validate_rgba_capture_analysis_v1(
    const RgbaCaptureAnalysisReceiptV1 &receipt) noexcept {
  if (receipt.version != kRgbaCaptureAnalysisVersionV1 || receipt.width == 0U ||
      receipt.height == 0U || receipt.width > kMaximumCaptureWidthV1 ||
      receipt.height > kMaximumCaptureHeightV1 ||
      receipt.stride_bytes < static_cast<std::uint32_t>(receipt.width) * 4U ||
      receipt.pixel_count !=
          static_cast<std::uint64_t>(receipt.width) * receipt.height ||
      receipt.byte_count !=
          static_cast<std::uint64_t>(receipt.stride_bytes) *
                  static_cast<std::uint64_t>(receipt.height - 1U) +
              static_cast<std::uint64_t>(receipt.width) * 4U ||
      receipt.rgba_hash == 0U ||
      receipt.source_generation == 0U || receipt.source_hash == 0U ||
      receipt.projection_hash == 0U || receipt.renderer_identity == 0U ||
      receipt.camera_identity == 0U || receipt.quality_identity == 0U ||
      receipt.blank != 0U || receipt.non_background_pixels == 0U ||
      receipt.non_background_pixels > receipt.pixel_count ||
      receipt.non_opaque_pixels > receipt.pixel_count ||
      receipt.safe_region_non_background_pixels > receipt.non_background_pixels ||
      receipt.low_clipped_channels > receipt.pixel_count * 3U ||
      receipt.high_clipped_channels > receipt.pixel_count * 3U ||
      receipt.work_units != receipt.pixel_count ||
      receipt.minimum_luminance > receipt.maximum_luminance ||
      receipt.maximum_luminance > 255U ||
      receipt.contrast_span !=
          receipt.maximum_luminance - receipt.minimum_luminance ||
      receipt.accessibility_equivalent_count > 3U || receipt.reserved != 0U)
    return RgbaCaptureAnalysisStatusV1::InvalidRequest;
  std::uint64_t binned_pixels = 0U;
  for (const auto bin : receipt.luminance_bins) {
    if (bin > receipt.pixel_count - binned_pixels)
      return RgbaCaptureAnalysisStatusV1::InvalidRequest;
    binned_pixels += bin;
  }
  if (binned_pixels != receipt.pixel_count)
    return RgbaCaptureAnalysisStatusV1::InvalidRequest;
  if (receipt.receipt_digest != compute_rgba_capture_analysis_digest_v1(receipt))
    return RgbaCaptureAnalysisStatusV1::NonCanonicalReceipt;
  return RgbaCaptureAnalysisStatusV1::Ready;
}

static_assert(std::is_trivially_copyable_v<RgbaCaptureAnalysisReceiptV1>);
static_assert(sizeof(RgbaCaptureAnalysisReceiptV1) <= 320U);
} // namespace latticewake::render::capture
