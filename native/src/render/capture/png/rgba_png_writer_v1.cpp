#include "render/capture/png/rgba_png_writer_v1.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace latticewake::render::capture::png {
namespace {

namespace capture = ::latticewake::render::capture;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kAdlerModulus = UINT64_C(65521);
constexpr std::uint32_t kPngSignatureBytes = 8U;
constexpr std::uint32_t kPngIhdrDataBytes = 13U;
constexpr std::uint32_t kPngChunkEnvelopeBytes = 12U;
constexpr std::uint64_t kRawDeflateHeaderBytes = 2U;
constexpr std::uint64_t kZlibTrailerBytes = 4U;

void mix(std::uint64_t &digest, std::uint64_t value) noexcept {
  for (unsigned shift = 0U; shift < 64U; shift += 8U) {
    digest ^= (value >> shift) & UINT64_C(0xff);
    digest *= kFnvPrime;
  }
}

bool cancelled(const std::atomic_bool *flag) noexcept {
  return flag != nullptr && flag->load(std::memory_order_relaxed);
}

std::uint64_t raw_scanline_bytes(
    const capture::RgbaCaptureAnalysisReceiptV1 &analysis) noexcept {
  return static_cast<std::uint64_t>(analysis.width) * 4U + 1U;
}

std::uint64_t raw_payload_bytes(
    const capture::RgbaCaptureAnalysisReceiptV1 &analysis) noexcept {
  return static_cast<std::uint64_t>(analysis.height) *
         raw_scanline_bytes(analysis);
}

std::uint64_t stored_block_count(std::uint64_t raw_bytes) noexcept {
  return raw_bytes == 0U
             ? 0U
             : (raw_bytes + static_cast<std::uint64_t>(kPngStoredBlockMaximumV1) -
                1U) /
                   static_cast<std::uint64_t>(kPngStoredBlockMaximumV1);
}

std::uint64_t encoded_size_u64(
    const capture::RgbaCaptureAnalysisReceiptV1 &analysis) noexcept {
  const auto raw_bytes = raw_payload_bytes(analysis);
  const auto blocks = stored_block_count(raw_bytes);
  const auto zlib_bytes = kRawDeflateHeaderBytes + raw_bytes + blocks * 5U +
                          kZlibTrailerBytes;
  return static_cast<std::uint64_t>(kPngSignatureBytes) +
         static_cast<std::uint64_t>(kPngChunkEnvelopeBytes) +
         static_cast<std::uint64_t>(kPngIhdrDataBytes) +
         static_cast<std::uint64_t>(kPngChunkEnvelopeBytes) + zlib_bytes +
         static_cast<std::uint64_t>(kPngChunkEnvelopeBytes);
}

bool ranges_overlap(std::span<const std::byte> left,
                    std::span<const std::byte> right) noexcept {
  if (left.empty() || right.empty()) return false;
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left.data());
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right.data());
  if (left.size() > std::numeric_limits<std::uintptr_t>::max() - left_begin ||
      right.size() > std::numeric_limits<std::uintptr_t>::max() - right_begin)
    return true;
  const auto left_end = left_begin + left.size();
  const auto right_end = right_begin + right.size();
  return left_begin < right_end && right_begin < left_end;
}

class BufferWriter final {
public:
  explicit BufferWriter(std::span<std::byte> destination) noexcept
      : destination_(destination) {}

  [[nodiscard]] bool put(std::uint8_t value) noexcept {
    if (position_ >= destination_.size()) {
      valid_ = false;
      return false;
    }
    destination_[position_] = std::byte{value};
    ++position_;
    return true;
  }

  [[nodiscard]] bool put_be32(std::uint32_t value) noexcept {
    return put(static_cast<std::uint8_t>(value >> 24U)) &&
           put(static_cast<std::uint8_t>(value >> 16U)) &&
           put(static_cast<std::uint8_t>(value >> 8U)) &&
           put(static_cast<std::uint8_t>(value));
  }

  [[nodiscard]] bool put_le16(std::uint16_t value) noexcept {
    return put(static_cast<std::uint8_t>(value)) &&
           put(static_cast<std::uint8_t>(value >> 8U));
  }

  [[nodiscard]] bool put_bytes(std::span<const std::byte> bytes) noexcept {
    if (bytes.size() > destination_.size() - position_) {
      valid_ = false;
      return false;
    }
    std::memcpy(destination_.data() + position_, bytes.data(), bytes.size());
    position_ += bytes.size();
    return true;
  }

  [[nodiscard]] std::size_t position() const noexcept { return position_; }
  [[nodiscard]] bool valid() const noexcept { return valid_; }

private:
  std::span<std::byte> destination_{};
  std::size_t position_ = 0U;
  bool valid_ = true;
};

std::uint32_t crc32_update(std::uint32_t crc, std::uint8_t value) noexcept {
  crc ^= static_cast<std::uint32_t>(value);
  for (unsigned bit = 0U; bit < 8U; ++bit)
    crc = (crc & 1U) != 0U ? (crc >> 1U) ^ UINT32_C(0xedb88320)
                           : crc >> 1U;
  return crc;
}

bool put_crc_byte(BufferWriter &writer, std::uint32_t &crc,
                  std::uint8_t value) noexcept {
  crc = crc32_update(crc, value);
  return writer.put(value);
}

bool put_chunk_type(BufferWriter &writer, std::uint32_t &crc,
                    std::uint8_t first, std::uint8_t second,
                    std::uint8_t third, std::uint8_t fourth) noexcept {
  return put_crc_byte(writer, crc, first) &&
         put_crc_byte(writer, crc, second) &&
         put_crc_byte(writer, crc, third) &&
         put_crc_byte(writer, crc, fourth);
}

bool put_u32_crc(BufferWriter &writer, std::uint32_t &crc,
                 std::uint32_t value) noexcept {
  return put_crc_byte(writer, crc, static_cast<std::uint8_t>(value >> 24U)) &&
         put_crc_byte(writer, crc, static_cast<std::uint8_t>(value >> 16U)) &&
         put_crc_byte(writer, crc, static_cast<std::uint8_t>(value >> 8U)) &&
         put_crc_byte(writer, crc, static_cast<std::uint8_t>(value));
}

bool write_ihdr(BufferWriter &writer,
                const capture::RgbaCaptureAnalysisReceiptV1 &analysis) noexcept {
  if (!writer.put_be32(kPngIhdrDataBytes)) return false;
  auto crc = std::numeric_limits<std::uint32_t>::max();
  if (!put_chunk_type(writer, crc, static_cast<std::uint8_t>('I'),
                      static_cast<std::uint8_t>('H'), static_cast<std::uint8_t>('D'),
                      static_cast<std::uint8_t>('R')))
    return false;
  if (!put_u32_crc(writer, crc, analysis.width) ||
      !put_u32_crc(writer, crc, analysis.height) ||
      !put_crc_byte(writer, crc, 8U) || !put_crc_byte(writer, crc, 6U) ||
      !put_crc_byte(writer, crc, 0U) || !put_crc_byte(writer, crc, 0U) ||
      !put_crc_byte(writer, crc, 0U))
    return false;
  return writer.put_be32(crc ^ std::numeric_limits<std::uint32_t>::max());
}

std::uint8_t raw_byte_at(std::span<const std::byte> rgba,
                         const capture::RgbaCaptureAnalysisReceiptV1 &analysis,
                         std::uint64_t raw_offset) noexcept {
  const auto row_bytes = static_cast<std::uint64_t>(analysis.width) * 4U;
  const auto scanline = row_bytes + 1U;
  const auto row = raw_offset / scanline;
  const auto column = raw_offset % scanline;
  if (column == 0U) return 0U;
  const auto source_offset = row * analysis.stride_bytes + column - 1U;
  return static_cast<std::uint8_t>(rgba[static_cast<std::size_t>(source_offset)]);
}

bool write_idat(BufferWriter &writer,
                const RgbaPngWriterRequestV1 &request,
                std::uint64_t raw_bytes) noexcept {
  const auto blocks = stored_block_count(raw_bytes);
  const auto zlib_bytes = kRawDeflateHeaderBytes + raw_bytes + blocks * 5U +
                          kZlibTrailerBytes;
  if (zlib_bytes > std::numeric_limits<std::uint32_t>::max()) return false;
  if (!writer.put_be32(static_cast<std::uint32_t>(zlib_bytes))) return false;
  auto crc = std::numeric_limits<std::uint32_t>::max();
  if (!put_chunk_type(writer, crc, static_cast<std::uint8_t>('I'),
                      static_cast<std::uint8_t>('D'), static_cast<std::uint8_t>('A'),
                      static_cast<std::uint8_t>('T')))
    return false;
  if (!put_crc_byte(writer, crc, 0x78U) || !put_crc_byte(writer, crc, 0x01U))
    return false;

  std::uint64_t raw_offset = 0U;
  std::uint32_t adler_a = 1U;
  std::uint32_t adler_b = 0U;
  while (raw_offset < raw_bytes) {
    if (cancelled(request.cancel_requested)) return false;
    const auto remaining = raw_bytes - raw_offset;
    const auto block_length = std::min<std::uint64_t>(
        remaining, static_cast<std::uint64_t>(kPngStoredBlockMaximumV1));
    const auto final_block = block_length == remaining;
    const auto length16 = static_cast<std::uint16_t>(block_length);
    const auto inverse16 = static_cast<std::uint16_t>(~length16);
    if (!put_crc_byte(writer, crc, final_block ? 1U : 0U) ||
        !put_crc_byte(writer, crc, static_cast<std::uint8_t>(length16)) ||
        !put_crc_byte(writer, crc, static_cast<std::uint8_t>(length16 >> 8U)) ||
        !put_crc_byte(writer, crc, static_cast<std::uint8_t>(inverse16)) ||
        !put_crc_byte(writer, crc,
                      static_cast<std::uint8_t>(inverse16 >> 8U)))
      return false;
    for (std::uint64_t block_offset = 0U; block_offset < block_length;
         ++block_offset) {
      if ((block_offset & UINT64_C(4095)) == 0U &&
          cancelled(request.cancel_requested))
        return false;
      const auto value = raw_byte_at(request.rgba, request.analysis,
                                     raw_offset + block_offset);
      if (!put_crc_byte(writer, crc, value)) return false;
      adler_a = static_cast<std::uint32_t>(
          (static_cast<std::uint64_t>(adler_a) + value) % kAdlerModulus);
      adler_b = static_cast<std::uint32_t>(
          (static_cast<std::uint64_t>(adler_b) + adler_a) % kAdlerModulus);
    }
    raw_offset += block_length;
  }
  const auto adler = (adler_b << 16U) | adler_a;
  if (!put_u32_crc(writer, crc, adler)) return false;
  return writer.put_be32(crc ^ std::numeric_limits<std::uint32_t>::max());
}

bool write_iend(BufferWriter &writer) noexcept {
  if (!writer.put_be32(0U)) return false;
  auto crc = std::numeric_limits<std::uint32_t>::max();
  if (!put_chunk_type(writer, crc, static_cast<std::uint8_t>('I'),
                      static_cast<std::uint8_t>('E'), static_cast<std::uint8_t>('N'),
                      static_cast<std::uint8_t>('D')))
    return false;
  return writer.put_be32(crc ^ std::numeric_limits<std::uint32_t>::max());
}

bool identity_matches(
    const capture::RgbaCaptureAnalysisReceiptV1 &analysis,
    const RgbaPngCaptureBindingV1 &binding) noexcept {
  return analysis.source_generation == binding.source_generation &&
         analysis.source_tick == binding.source_tick &&
         analysis.source_hash == binding.source_hash &&
         analysis.projection_hash == binding.projection_hash &&
         analysis.renderer_identity == binding.renderer_identity &&
         analysis.camera_identity == binding.camera_identity &&
         analysis.quality_identity == binding.quality_identity;
}

bool has_valid_shape(
    const capture::RgbaCaptureAnalysisReceiptV1 &analysis) noexcept {
  if (analysis.width == 0U || analysis.height == 0U ||
      analysis.width > capture::kMaximumCaptureWidthV1 ||
      analysis.height > capture::kMaximumCaptureHeightV1)
    return false;
  const auto row_bytes = static_cast<std::uint64_t>(analysis.width) * 4U;
  const auto byte_count = static_cast<std::uint64_t>(analysis.stride_bytes) *
                              static_cast<std::uint64_t>(analysis.height - 1U) +
                          row_bytes;
  return analysis.stride_bytes >= row_bytes &&
         byte_count == analysis.byte_count &&
         byte_count <= kMaximumPngInputBytesV1 &&
         analysis.pixel_count ==
             static_cast<std::uint64_t>(analysis.width) * analysis.height;
}

std::uint64_t hash_rows_with_cancellation(
    std::span<const std::byte> bytes,
    const capture::RgbaCaptureAnalysisReceiptV1 &analysis,
    const std::atomic_bool *cancel_requested, bool &was_cancelled) noexcept {
  auto digest = kFnvOffset;
  was_cancelled = false;
  const auto row_bytes = static_cast<std::size_t>(analysis.width) * 4U;
  for (std::uint16_t y = 0U; y < analysis.height; ++y) {
    const auto row = static_cast<std::size_t>(y) * analysis.stride_bytes;
    for (std::size_t x = 0U; x < row_bytes; ++x) {
      if ((x & static_cast<std::size_t>(4095U)) == 0U &&
          cancelled(cancel_requested)) {
        was_cancelled = true;
        return 0U;
      }
      const auto value = static_cast<std::uint8_t>(bytes[row + x]);
      digest ^= value;
      digest *= kFnvPrime;
    }
  }
  return digest;
}

} // namespace

std::size_t encoded_size_v1(
    const capture::RgbaCaptureAnalysisReceiptV1 &analysis) noexcept {
  if (analysis.width == 0U || analysis.height == 0U ||
      analysis.width > capture::kMaximumCaptureWidthV1 ||
      analysis.height > capture::kMaximumCaptureHeightV1)
    return 0U;
  const auto size = encoded_size_u64(analysis);
  if (size > kMaximumPngOutputBytesV1 ||
      size > std::numeric_limits<std::size_t>::max())
    return 0U;
  return static_cast<std::size_t>(size);
}

std::uint64_t compute_png_capture_receipt_digest_v1(
    const RgbaPngWriterReceiptV1 &receipt) noexcept {
  auto digest = kFnvOffset;
  mix(digest, receipt.version);
  mix(digest, receipt.width);
  mix(digest, receipt.height);
  mix(digest, receipt.source_stride_bytes);
  mix(digest, receipt.source_byte_count);
  mix(digest, receipt.encoded_byte_count);
  mix(digest, receipt.encoded_hash);
  mix(digest, receipt.rgba_hash);
  mix(digest, receipt.source_generation);
  mix(digest, receipt.source_tick);
  mix(digest, receipt.source_hash);
  mix(digest, receipt.projection_hash);
  mix(digest, receipt.renderer_identity);
  mix(digest, receipt.camera_identity);
  mix(digest, receipt.quality_identity);
  mix(digest, receipt.analysis_receipt_digest);
  return digest;
}

RgbaPngWriterStatusV1 write_rgba_png_v1(
    const RgbaPngWriterRequestV1 &request,
    RgbaPngWriterReceiptV1 &output) noexcept {
  if (cancelled(request.cancel_requested))
    return RgbaPngWriterStatusV1::Cancelled;
  const auto analysis_status =
      capture::validate_rgba_capture_analysis_v1(request.analysis);
  if (analysis_status != capture::RgbaCaptureAnalysisStatusV1::Ready)
    return analysis_status == capture::RgbaCaptureAnalysisStatusV1::NonCanonicalReceipt
               ? RgbaPngWriterStatusV1::NonCanonicalReceipt
               : RgbaPngWriterStatusV1::InvalidReceipt;
  if (!has_valid_shape(request.analysis) ||
      request.rgba.size() != request.analysis.byte_count)
    return RgbaPngWriterStatusV1::InvalidRequest;
  if (!identity_matches(request.analysis, request.binding))
    return RgbaPngWriterStatusV1::StaleIdentity;

  const auto required_size = encoded_size_v1(request.analysis);
  if (required_size == 0U || request.output.size() < required_size ||
      request.scratch.size() < required_size)
    return RgbaPngWriterStatusV1::CapacityExceeded;
  if (ranges_overlap(request.rgba, request.output) ||
      ranges_overlap(request.rgba, request.scratch) ||
      ranges_overlap(std::span<const std::byte>(request.output.data(),
                                                 request.output.size()),
                     std::span<const std::byte>(request.scratch.data(),
                                                 request.scratch.size())))
    return RgbaPngWriterStatusV1::OverlappingBuffers;

  bool was_cancelled = false;
  const auto actual_hash = hash_rows_with_cancellation(
      request.rgba, request.analysis, request.cancel_requested, was_cancelled);
  if (was_cancelled) return RgbaPngWriterStatusV1::Cancelled;
  if (actual_hash != request.analysis.rgba_hash)
    return RgbaPngWriterStatusV1::HashMismatch;

  BufferWriter writer(request.scratch.first(required_size));
  constexpr std::array<std::byte, 8U> kPngSignature{
      std::byte{0x89U}, std::byte{'P'}, std::byte{'N'}, std::byte{'G'},
      std::byte{0x0dU}, std::byte{0x0aU}, std::byte{0x1aU}, std::byte{0x0aU}};
  if (!writer.put_bytes(kPngSignature) || !write_ihdr(writer, request.analysis) ||
      !write_idat(writer, request, raw_payload_bytes(request.analysis)) ||
      !write_iend(writer) || !writer.valid() || writer.position() != required_size)
    return cancelled(request.cancel_requested) ? RgbaPngWriterStatusV1::Cancelled
                                                : RgbaPngWriterStatusV1::InvalidRequest;
  if (cancelled(request.cancel_requested)) return RgbaPngWriterStatusV1::Cancelled;

  RgbaPngWriterReceiptV1 candidate{};
  candidate.width = request.analysis.width;
  candidate.height = request.analysis.height;
  candidate.source_stride_bytes = request.analysis.stride_bytes;
  candidate.source_byte_count = request.analysis.byte_count;
  candidate.encoded_byte_count = required_size;
  candidate.encoded_hash = capture::compute_rgba_hash_v1(
      std::span<const std::byte>(request.scratch.data(), required_size));
  candidate.rgba_hash = actual_hash;
  candidate.source_generation = request.analysis.source_generation;
  candidate.source_tick = request.analysis.source_tick;
  candidate.source_hash = request.analysis.source_hash;
  candidate.projection_hash = request.analysis.projection_hash;
  candidate.renderer_identity = request.analysis.renderer_identity;
  candidate.camera_identity = request.analysis.camera_identity;
  candidate.quality_identity = request.analysis.quality_identity;
  candidate.analysis_receipt_digest = request.analysis.receipt_digest;
  candidate.receipt_digest = compute_png_capture_receipt_digest_v1(candidate);

  // Commit is deliberately a single final phase. Cancellation is sampled
  // immediately before it; once the copy starts, the output is atomically
  // considered committed and the flag cannot retract a complete PNG.
  if (cancelled(request.cancel_requested))
    return RgbaPngWriterStatusV1::Cancelled;
  std::memcpy(request.output.data(), request.scratch.data(), required_size);
  output = candidate;
  return RgbaPngWriterStatusV1::Ready;
}

RgbaPngWriterStatusV1 validate_rgba_png_receipt_v1(
    const RgbaPngWriterReceiptV1 &receipt) noexcept {
  if (receipt.version != kRgbaPngWriterVersionV1 || receipt.width == 0U ||
      receipt.height == 0U || receipt.width > capture::kMaximumCaptureWidthV1 ||
      receipt.height > capture::kMaximumCaptureHeightV1 ||
      receipt.source_byte_count == 0U ||
      receipt.source_byte_count > kMaximumPngInputBytesV1 ||
      receipt.encoded_hash == 0U || receipt.rgba_hash == 0U ||
      receipt.source_generation == 0U || receipt.source_hash == 0U ||
      receipt.projection_hash == 0U || receipt.renderer_identity == 0U ||
      receipt.camera_identity == 0U || receipt.quality_identity == 0U ||
      receipt.analysis_receipt_digest == 0U)
    return RgbaPngWriterStatusV1::InvalidReceipt;
  const auto expected_source_bytes =
      static_cast<std::uint64_t>(receipt.source_stride_bytes) *
          static_cast<std::uint64_t>(receipt.height - 1U) +
      static_cast<std::uint64_t>(receipt.width) * 4U;
  if (receipt.source_stride_bytes <
          static_cast<std::uint32_t>(receipt.width) * 4U ||
      receipt.source_byte_count != expected_source_bytes)
    return RgbaPngWriterStatusV1::InvalidReceipt;
  capture::RgbaCaptureAnalysisReceiptV1 shape{};
  shape.width = receipt.width;
  shape.height = receipt.height;
  shape.stride_bytes = receipt.source_stride_bytes;
  const auto expected_size = encoded_size_v1(shape);
  if (expected_size == 0U || receipt.encoded_byte_count != expected_size)
    return RgbaPngWriterStatusV1::InvalidReceipt;
  if (receipt.receipt_digest != compute_png_capture_receipt_digest_v1(receipt))
    return RgbaPngWriterStatusV1::NonCanonicalReceipt;
  return RgbaPngWriterStatusV1::Ready;
}

static_assert(std::is_trivially_copyable_v<RgbaPngWriterReceiptV1>);
static_assert(sizeof(RgbaPngWriterReceiptV1) <= 192U);

} // namespace latticewake::render::capture::png
