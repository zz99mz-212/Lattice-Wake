#pragma once

#include "render/capture/rgba_capture_analysis_v1.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::render::capture::png {

constexpr std::uint32_t kRgbaPngWriterVersionV1 = 1U;
constexpr std::uint32_t kMaximumPngInputBytesV1 = 8U * 1024U * 1024U;
constexpr std::uint32_t kMaximumPngOutputBytesV1 = 4U * 1024U * 1024U;
constexpr std::uint32_t kPngStoredBlockMaximumV1 = 65535U;

enum class RgbaPngWriterStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidRequest,
  CapacityExceeded,
  StaleIdentity,
  HashMismatch,
  InvalidReceipt,
  OverlappingBuffers,
  NonCanonicalReceipt,
};

struct RgbaPngCaptureBindingV1 final {
  std::uint64_t source_generation = 0;
  std::uint64_t source_tick = 0;
  std::uint64_t source_hash = 0;
  std::uint64_t projection_hash = 0;
  std::uint64_t renderer_identity = 0;
  std::uint64_t camera_identity = 0;
  std::uint64_t quality_identity = 0;
};

struct RgbaPngWriterRequestV1 final {
  std::span<const std::byte> rgba{};
  RgbaCaptureAnalysisReceiptV1 analysis{};
  RgbaPngCaptureBindingV1 binding{};
  std::span<std::byte> output{};
  std::span<std::byte> scratch{};
  const std::atomic_bool *cancel_requested = nullptr;
};

struct RgbaPngWriterReceiptV1 final {
  std::uint32_t version = kRgbaPngWriterVersionV1;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint32_t source_stride_bytes = 0;
  std::uint64_t source_byte_count = 0;
  std::uint64_t encoded_byte_count = 0;
  std::uint64_t encoded_hash = 0;
  std::uint64_t rgba_hash = 0;
  std::uint64_t source_generation = 0;
  std::uint64_t source_tick = 0;
  std::uint64_t source_hash = 0;
  std::uint64_t projection_hash = 0;
  std::uint64_t renderer_identity = 0;
  std::uint64_t camera_identity = 0;
  std::uint64_t quality_identity = 0;
  std::uint64_t analysis_receipt_digest = 0;
  std::uint64_t receipt_digest = 0;
};

[[nodiscard]] std::size_t encoded_size_v1(
    const RgbaCaptureAnalysisReceiptV1 &analysis) noexcept;
[[nodiscard]] std::uint64_t compute_png_capture_receipt_digest_v1(
    const RgbaPngWriterReceiptV1 &receipt) noexcept;
[[nodiscard]] RgbaPngWriterStatusV1 write_rgba_png_v1(
    const RgbaPngWriterRequestV1 &request,
    RgbaPngWriterReceiptV1 &output) noexcept;
[[nodiscard]] RgbaPngWriterStatusV1 validate_rgba_png_receipt_v1(
    const RgbaPngWriterReceiptV1 &receipt) noexcept;

} // namespace latticewake::render::capture::png
