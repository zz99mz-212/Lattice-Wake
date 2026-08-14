#include "render/capture/rgba_capture_analysis_v1.hpp"

#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace capture = latticewake::render::capture;

namespace {
[[noreturn]] void fail(const char *label) {
  std::cerr << "FAILED: " << label << '\n';
  std::exit(1);
}
void check(bool condition, const char *label) {
  if (!condition) fail(label);
}

using Pixels = std::array<std::byte, 8U * 8U * 4U>;

Pixels image() {
  Pixels pixels{};
  for (std::size_t pixel = 0; pixel < 64U; ++pixel) {
    pixels[pixel * 4U] = std::byte{static_cast<unsigned char>(20U + pixel)};
    pixels[pixel * 4U + 1U] = std::byte{80U};
    pixels[pixel * 4U + 2U] = std::byte{160U};
    pixels[pixel * 4U + 3U] = std::byte{255U};
  }
  return pixels;
}

capture::RgbaCaptureAnalysisRequestV1 request_for(const Pixels &pixels) {
  return {.rgba = pixels,
          .width = 8U,
          .height = 8U,
          .stride_bytes = 32U,
          .expected_rgba_hash =
              capture::compute_rgba_rows_hash_v1(pixels, 8U, 8U, 32U),
          .source_generation = 11U,
          .source_tick = 12U,
          .source_hash = 13U,
          .projection_hash = 14U,
          .renderer_identity = 15U,
          .camera_identity = 16U,
          .quality_identity = 17U,
          .safe_left = 1U,
          .safe_top = 1U,
          .safe_right = 7U,
          .safe_bottom = 7U,
          .require_opaque_alpha = 1U,
          .critical_visual_cue_present = 1U,
          .caption_equivalent_present = 1U};
}

void padded_stride_matches_scene3d_domain() {
  std::array<std::byte, 2U * 20U - 4U> padded{};
  for (std::size_t i = 0; i < 16U; ++i) {
    padded[i] = std::byte{static_cast<unsigned char>(i + 1U)};
    padded[20U + i] = std::byte{static_cast<unsigned char>(i + 17U)};
  }
  padded[16U] = std::byte{0xaaU};
  padded[17U] = std::byte{0xbbU};
  padded[18U] = std::byte{0xccU};
  padded[19U] = std::byte{0xddU};
  std::array<std::byte, 32U> packed{};
  std::memcpy(packed.data(), padded.data(), 16U);
  std::memcpy(packed.data() + 16U, padded.data() + 20U, 16U);
  check(capture::compute_rgba_rows_hash_v1(padded, 4U, 2U, 20U) ==
            capture::compute_rgba_hash_v1(packed),
        "padded hash excludes padding");
}

void positive() {
  const auto pixels = image();
  const auto request = request_for(pixels);
  capture::RgbaCaptureAnalysisReceiptV1 receipt{};
  check(capture::analyze_rgba_capture_v1(request, receipt) ==
            capture::RgbaCaptureAnalysisStatusV1::Ready,
        "analyze");
  check(capture::validate_rgba_capture_analysis_v1(receipt) ==
            capture::RgbaCaptureAnalysisStatusV1::Ready,
        "validate");
  check(receipt.pixel_count == 64U && receipt.non_background_pixels == 64U &&
            receipt.non_opaque_pixels == 0U && receipt.contrast_span > 0U &&
            receipt.safe_region_non_background_pixels == 36U,
        "metrics");
  auto tampered = receipt;
  ++tampered.source_hash;
  check(capture::validate_rgba_capture_analysis_v1(tampered) ==
            capture::RgbaCaptureAnalysisStatusV1::NonCanonicalReceipt,
        "tamper");

  auto redigested = receipt;
  ++redigested.pixel_count;
  redigested.receipt_digest =
      capture::compute_rgba_capture_analysis_digest_v1(redigested);
  check(capture::validate_rgba_capture_analysis_v1(redigested) ==
            capture::RgbaCaptureAnalysisStatusV1::InvalidRequest,
        "redigested impossible metrics");
}

void negative_atomicity() {
  const auto pixels = image();
  auto request = request_for(pixels);
  capture::RgbaCaptureAnalysisReceiptV1 output{};
  check(capture::analyze_rgba_capture_v1(request, output) ==
            capture::RgbaCaptureAnalysisStatusV1::Ready,
        "baseline");
  const auto sentinel = output;

  ++request.expected_rgba_hash;
  check(capture::analyze_rgba_capture_v1(request, output) ==
            capture::RgbaCaptureAnalysisStatusV1::HashMismatch &&
            std::memcmp(&output, &sentinel, sizeof(output)) == 0,
        "hash atomic");

  request = request_for(pixels);
  request.caption_equivalent_present = 0U;
  check(capture::analyze_rgba_capture_v1(request, output) ==
            capture::RgbaCaptureAnalysisStatusV1::MissingAccessibilityEquivalent,
        "color only");

  auto transparent = pixels;
  transparent[3] = std::byte{0U};
  request = request_for(transparent);
  check(capture::analyze_rgba_capture_v1(request, output) ==
            capture::RgbaCaptureAnalysisStatusV1::InvalidAlpha,
        "alpha");

  Pixels blank{};
  for (std::size_t pixel = 0; pixel < 64U; ++pixel)
    blank[pixel * 4U + 3U] = std::byte{255U};
  request = request_for(blank);
  check(capture::analyze_rgba_capture_v1(request, output) ==
            capture::RgbaCaptureAnalysisStatusV1::BlankFrame,
        "blank");

  std::atomic_bool cancel{true};
  request = request_for(pixels);
  request.cancel_requested = &cancel;
  check(capture::analyze_rgba_capture_v1(request, output) ==
            capture::RgbaCaptureAnalysisStatusV1::Cancelled &&
            std::memcmp(&output, &sentinel, sizeof(output)) == 0,
        "cancel atomic");
}
} // namespace

int main() {
  positive();
  padded_stride_matches_scene3d_domain();
  negative_atomicity();
  std::cout << "rgba_capture_analysis_v1_test: ok\n";
}
