#include "render/capture/png/rgba_png_writer_v1.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <span>
#include <vector>

namespace png = latticewake::render::capture::png;
namespace capture = latticewake::render::capture;

namespace {

[[noreturn]] void fail(const char *label) {
  std::cerr << "FAILED: " << label << '\n';
  std::exit(1);
}

void check(bool condition, const char *label) {
  if (!condition) fail(label);
}

std::uint32_t read_be32(std::span<const std::byte> bytes,
                        std::size_t &position, bool &ok) {
  if (bytes.size() - position < 4U) {
    ok = false;
    return 0U;
  }
  const auto first = static_cast<std::uint32_t>(
      static_cast<std::uint8_t>(bytes[position]));
  const auto second = static_cast<std::uint32_t>(
      static_cast<std::uint8_t>(bytes[position + 1U]));
  const auto third = static_cast<std::uint32_t>(
      static_cast<std::uint8_t>(bytes[position + 2U]));
  const auto fourth = static_cast<std::uint32_t>(
      static_cast<std::uint8_t>(bytes[position + 3U]));
  position += 4U;
  return (first << 24U) | (second << 16U) | (third << 8U) | fourth;
}

std::uint32_t read_le16(std::span<const std::byte> bytes,
                        std::size_t &position, bool &ok) {
  if (bytes.size() - position < 2U) {
    ok = false;
    return 0U;
  }
  const auto low = static_cast<std::uint32_t>(
      static_cast<std::uint8_t>(bytes[position]));
  const auto high = static_cast<std::uint32_t>(
      static_cast<std::uint8_t>(bytes[position + 1U]));
  position += 2U;
  return low | (high << 8U);
}

std::uint32_t crc32_update(std::uint32_t crc, std::uint8_t value) {
  crc ^= static_cast<std::uint32_t>(value);
  for (unsigned bit = 0U; bit < 8U; ++bit)
    crc = (crc & 1U) != 0U ? (crc >> 1U) ^ UINT32_C(0xedb88320)
                           : crc >> 1U;
  return crc;
}

std::uint32_t crc32(std::span<const std::byte> bytes) {
  auto crc = std::numeric_limits<std::uint32_t>::max();
  for (const auto value : bytes)
    crc = crc32_update(crc, static_cast<std::uint8_t>(value));
  return crc ^ std::numeric_limits<std::uint32_t>::max();
}

std::uint32_t adler32(std::span<const std::byte> bytes) {
  constexpr std::uint32_t kModulus = 65521U;
  std::uint32_t a = 1U;
  std::uint32_t b = 0U;
  for (const auto value : bytes) {
    a = (a + static_cast<std::uint32_t>(static_cast<std::uint8_t>(value))) %
        kModulus;
    b = (b + a) % kModulus;
  }
  return (b << 16U) | a;
}

struct DecodedPng final {
  std::uint32_t width = 0U;
  std::uint32_t height = 0U;
  std::vector<std::byte> raw{};
};

// Deliberately independent from the writer: this decoder accepts only the
// bounded stored-block profile emitted by v1 and verifies every container CRC
// plus the zlib Adler-32 trailer.
bool decode_stored_rgba_png(std::span<const std::byte> bytes,
                            DecodedPng &output) {
  constexpr std::array<std::uint8_t, 8U> kSignature{
      0x89U, 0x50U, 0x4eU, 0x47U, 0x0dU, 0x0aU, 0x1aU, 0x0aU};
  if (bytes.size() < kSignature.size() ||
      !std::equal(kSignature.begin(), kSignature.end(),
                  reinterpret_cast<const std::uint8_t *>(bytes.data())))
    return false;
  std::size_t position = kSignature.size();
  bool ok = true;
  bool saw_ihdr = false;
  bool saw_iend = false;
  std::vector<std::byte> compressed{};
  while (ok && position < bytes.size()) {
    const auto length = read_be32(bytes, position, ok);
    if (!ok || bytes.size() - position < 4U ||
        static_cast<std::uint64_t>(length) + 4U > bytes.size() - position)
      return false;
    const auto type_position = position;
    position += 4U;
    const auto data_position = position;
    position += static_cast<std::size_t>(length);
    const auto crc_position = position;
    const auto expected_crc = read_be32(bytes, position, ok);
    if (!ok) return false;
    const auto actual_crc = crc32(bytes.subspan(type_position,
                                                4U + length));
    if (actual_crc != expected_crc) return false;
    const auto type0 = static_cast<std::uint8_t>(bytes[type_position]);
    const auto type1 = static_cast<std::uint8_t>(bytes[type_position + 1U]);
    const auto type2 = static_cast<std::uint8_t>(bytes[type_position + 2U]);
    const auto type3 = static_cast<std::uint8_t>(bytes[type_position + 3U]);
    if (type0 == static_cast<std::uint8_t>('I') &&
        type1 == static_cast<std::uint8_t>('H') &&
        type2 == static_cast<std::uint8_t>('D') &&
        type3 == static_cast<std::uint8_t>('R')) {
      if (saw_ihdr || length != 13U) return false;
      bool header_ok = true;
      std::size_t header_position = data_position;
      output.width = read_be32(bytes, header_position, header_ok);
      output.height = read_be32(bytes, header_position, header_ok);
      if (!header_ok || bytes[header_position++] != std::byte{8U} ||
          bytes[header_position++] != std::byte{6U} ||
          bytes[header_position++] != std::byte{0U} ||
          bytes[header_position++] != std::byte{0U} ||
          bytes[header_position] != std::byte{0U} || output.width == 0U ||
          output.height == 0U)
        return false;
      saw_ihdr = true;
    } else if (type0 == static_cast<std::uint8_t>('I') &&
               type1 == static_cast<std::uint8_t>('D') &&
               type2 == static_cast<std::uint8_t>('A') &&
               type3 == static_cast<std::uint8_t>('T')) {
      compressed.insert(compressed.end(), bytes.begin() +
                                             static_cast<std::ptrdiff_t>(data_position),
                        bytes.begin() + static_cast<std::ptrdiff_t>(crc_position));
    } else if (type0 == static_cast<std::uint8_t>('I') &&
               type1 == static_cast<std::uint8_t>('E') &&
               type2 == static_cast<std::uint8_t>('N') &&
               type3 == static_cast<std::uint8_t>('D')) {
      if (length != 0U || saw_iend) return false;
      saw_iend = true;
      if (position != bytes.size()) return false;
    } else {
      return false;
    }
  }
  if (!ok || !saw_ihdr || !saw_iend || compressed.size() < 6U) return false;
  const auto cmf = static_cast<std::uint8_t>(compressed[0]);
  const auto flg = static_cast<std::uint8_t>(compressed[1]);
  if ((static_cast<std::uint32_t>(cmf) << 8U | flg) % 31U != 0U ||
      (cmf & 0x0fU) != 8U || (cmf >> 4U) > 7U)
    return false;
  std::size_t compressed_position = 2U;
  std::vector<std::byte> raw{};
  const auto expected_raw = static_cast<std::uint64_t>(output.height) *
                            (static_cast<std::uint64_t>(output.width) * 4U + 1U);
  if (expected_raw > std::numeric_limits<std::size_t>::max()) return false;
  raw.reserve(static_cast<std::size_t>(expected_raw));
  bool final_block = false;
  while (!final_block) {
    if (compressed.size() - compressed_position < 5U) return false;
    const auto header = static_cast<std::uint8_t>(compressed[compressed_position++]);
    if (((header >> 1U) & 3U) != 0U) return false;
    final_block = (header & 1U) != 0U;
    bool block_ok = true;
    const auto length = read_le16(compressed, compressed_position, block_ok);
    const auto inverse = read_le16(compressed, compressed_position, block_ok);
    if (!block_ok || (length ^ inverse) != 0xffffU ||
        static_cast<std::uint64_t>(length) >
            compressed.size() - compressed_position)
      return false;
    raw.insert(raw.end(),
               compressed.begin() +
                   static_cast<std::ptrdiff_t>(compressed_position),
               compressed.begin() + static_cast<std::ptrdiff_t>(
                   compressed_position + static_cast<std::size_t>(length)));
    compressed_position += static_cast<std::size_t>(length);
  }
  if (compressed.size() - compressed_position != 4U || raw.size() != expected_raw)
    return false;
  bool trailer_ok = true;
  const auto expected_adler = read_be32(compressed, compressed_position, trailer_ok);
  const auto valid = trailer_ok && compressed_position == compressed.size() &&
                     expected_adler == adler32(raw);
  if (valid) output.raw = raw;
  return valid;
}

using Pixels = std::vector<std::byte>;

Pixels image(std::uint16_t width, std::uint16_t height, std::uint32_t stride) {
  const auto row_bytes = static_cast<std::size_t>(width) * 4U;
  Pixels pixels(static_cast<std::size_t>(stride) * (height - 1U) + row_bytes);
  for (std::uint16_t y = 0U; y < height; ++y) {
    for (std::uint16_t x = 0U; x < width; ++x) {
      const auto at = static_cast<std::size_t>(y) * stride +
                      static_cast<std::size_t>(x) * 4U;
      pixels[at] = std::byte{static_cast<unsigned char>(x + 7U)};
      pixels[at + 1U] = std::byte{static_cast<unsigned char>(y + 41U)};
      pixels[at + 2U] = std::byte{static_cast<unsigned char>((x * 13U + y) & 255U)};
      pixels[at + 3U] = std::byte{255U};
    }
    for (std::uint32_t padding = static_cast<std::uint32_t>(width) * 4U;
         padding < stride; ++padding)
      if (static_cast<std::size_t>(y) * stride + padding < pixels.size())
        pixels[static_cast<std::size_t>(y) * stride + padding] =
            std::byte{0xa5U};
  }
  return pixels;
}

capture::RgbaCaptureAnalysisReceiptV1 analyze(const Pixels &pixels,
                                              std::uint16_t width,
                                              std::uint16_t height,
                                              std::uint32_t stride) {
  capture::RgbaCaptureAnalysisRequestV1 request{
      .rgba = pixels,
      .width = width,
      .height = height,
      .stride_bytes = stride,
      .expected_rgba_hash =
          capture::compute_rgba_rows_hash_v1(pixels, width, height, stride),
      .source_generation = 101U,
      .source_tick = 202U,
      .source_hash = 303U,
      .projection_hash = 404U,
      .renderer_identity = 505U,
      .camera_identity = 606U,
      .quality_identity = 707U,
      .safe_left = 1U,
      .safe_top = 1U,
      .safe_right = static_cast<std::uint16_t>(width - 1U),
      .safe_bottom = static_cast<std::uint16_t>(height - 1U),
      .require_opaque_alpha = 1U,
      .critical_visual_cue_present = 1U,
      .caption_equivalent_present = 1U};
  capture::RgbaCaptureAnalysisReceiptV1 receipt{};
  const auto status = capture::analyze_rgba_capture_v1(request, receipt);
  if (status != capture::RgbaCaptureAnalysisStatusV1::Ready) {
    std::cerr << "analysis status " << static_cast<unsigned>(status) << '\n';
    fail("analysis setup");
  }
  return receipt;
}

png::RgbaPngCaptureBindingV1 binding(
    const capture::RgbaCaptureAnalysisReceiptV1 &receipt) {
  return {.source_generation = receipt.source_generation,
          .source_tick = receipt.source_tick,
          .source_hash = receipt.source_hash,
          .projection_hash = receipt.projection_hash,
          .renderer_identity = receipt.renderer_identity,
          .camera_identity = receipt.camera_identity,
          .quality_identity = receipt.quality_identity};
}

void verify_rows(std::span<const std::byte> raw, const Pixels &source,
                 std::uint16_t width, std::uint16_t height,
                 std::uint32_t stride) {
  const auto row_bytes = static_cast<std::size_t>(width) * 4U;
  const auto scanline = row_bytes + 1U;
  if (raw.size() != static_cast<std::size_t>(height) * scanline) {
    std::cerr << "decoded raw " << raw.size() << " expected "
              << static_cast<std::size_t>(height) * scanline << '\n';
    fail("decoded raw size");
  }
  for (std::uint16_t y = 0U; y < height; ++y) {
    const auto decoded_row = static_cast<std::size_t>(y) * scanline;
    check(raw[decoded_row] == std::byte{0U}, "filter byte");
    const auto source_row = static_cast<std::size_t>(y) * stride;
    check(std::memcmp(raw.data() + decoded_row + 1U,
                      source.data() + source_row, row_bytes) == 0,
          "decoded row");
  }
}

void positive_roundtrip() {
  constexpr std::uint16_t width = 257U;
  constexpr std::uint16_t height = 257U;
  constexpr std::uint32_t stride = width * 4U + 5U;
  const auto source = image(width, height, stride);
  const auto analysis = analyze(source, width, height, stride);
  const auto required = png::encoded_size_v1(analysis);
  check(required > 65535U && required < png::kMaximumPngOutputBytesV1,
        "multi block bound");
  std::vector<std::byte> output(required + 13U, std::byte{0xa5U});
  std::vector<std::byte> scratch(required, std::byte{0x5aU});
  png::RgbaPngWriterReceiptV1 receipt{};
  const png::RgbaPngWriterRequestV1 request{
      .rgba = source,
      .analysis = analysis,
      .binding = binding(analysis),
      .output = std::span<std::byte>(output.data(), required),
      .scratch = scratch};
  const auto write_status = png::write_rgba_png_v1(request, receipt);
  if (write_status != png::RgbaPngWriterStatusV1::Ready) {
    std::cerr << "write status " << static_cast<unsigned>(write_status)
              << " required " << required << " analysis bytes "
              << analysis.byte_count << '\n';
    fail("write");
  }
  check(png::validate_rgba_png_receipt_v1(receipt) ==
            png::RgbaPngWriterStatusV1::Ready,
        "receipt");
  check(output[required] == std::byte{0xa5U}, "output tail");
  check(std::memcmp(output.data(), scratch.data(), required) == 0,
        "staged bytes");
  DecodedPng decoded{};
  check(decode_stored_rgba_png(
            std::span<const std::byte>(output.data(), required), decoded),
        "decode");
  check(decoded.width == width && decoded.height == height, "dimensions");
  verify_rows(decoded.raw, source, width, height, stride);

  std::vector<std::byte> output_again(required, std::byte{0U});
  std::vector<std::byte> scratch_again(required, std::byte{0U});
  png::RgbaPngWriterReceiptV1 receipt_again{};
  const auto request_again = png::RgbaPngWriterRequestV1{
      .rgba = source,
      .analysis = analysis,
      .binding = binding(analysis),
      .output = output_again,
      .scratch = scratch_again};
  check(png::write_rgba_png_v1(request_again, receipt_again) ==
            png::RgbaPngWriterStatusV1::Ready,
        "deterministic write");
  check(receipt.receipt_digest == receipt_again.receipt_digest &&
            std::memcmp(output.data(), output_again.data(), required) == 0,
        "deterministic bytes");
}

void negative_atomicity() {
  constexpr std::uint16_t width = 8U;
  constexpr std::uint16_t height = 8U;
  constexpr std::uint32_t stride = width * 4U;
  const auto source = image(width, height, stride);
  const auto analysis = analyze(source, width, height, stride);
  const auto required = png::encoded_size_v1(analysis);
  std::vector<std::byte> output(required, std::byte{0xc3U});
  const auto sentinel = output;
  std::vector<std::byte> scratch(required, std::byte{0U});
  const auto base_request = png::RgbaPngWriterRequestV1{
      .rgba = source,
      .analysis = analysis,
      .binding = binding(analysis),
      .output = output,
      .scratch = scratch};
  png::RgbaPngWriterReceiptV1 receipt{};

  auto stale = base_request;
  stale.binding.camera_identity++;
  check(png::write_rgba_png_v1(stale, receipt) ==
            png::RgbaPngWriterStatusV1::StaleIdentity &&
            output == sentinel,
        "stale atomic");

  auto malformed = base_request;
  malformed.analysis.receipt_digest++;
  check(png::write_rgba_png_v1(malformed, receipt) ==
            png::RgbaPngWriterStatusV1::NonCanonicalReceipt &&
            output == sentinel,
        "receipt atomic");

  auto small = base_request;
  small.output = std::span<std::byte>(output.data(), required - 1U);
  check(png::write_rgba_png_v1(small, receipt) ==
            png::RgbaPngWriterStatusV1::CapacityExceeded && output == sentinel,
        "capacity atomic");

  auto mismatch_source = source;
  mismatch_source[0] = std::byte{0U};
  auto mismatch = base_request;
  mismatch.rgba = mismatch_source;
  check(png::write_rgba_png_v1(mismatch, receipt) ==
            png::RgbaPngWriterStatusV1::HashMismatch && output == sentinel,
        "hash atomic");

  auto overlap = base_request;
  overlap.rgba = std::span<const std::byte>(output.data(), analysis.byte_count);
  check(png::write_rgba_png_v1(overlap, receipt) ==
            png::RgbaPngWriterStatusV1::OverlappingBuffers && output == sentinel,
        "overlap atomic");

  std::atomic_bool cancelled{true};
  auto cancel = base_request;
  cancel.cancel_requested = &cancelled;
  check(png::write_rgba_png_v1(cancel, receipt) ==
            png::RgbaPngWriterStatusV1::Cancelled && output == sentinel,
        "cancel atomic");
}

void hostile_format_checks() {
  constexpr std::uint16_t width = 8U;
  constexpr std::uint16_t height = 8U;
  constexpr std::uint32_t stride = width * 4U;
  const auto source = image(width, height, stride);
  const auto analysis = analyze(source, width, height, stride);
  const auto required = png::encoded_size_v1(analysis);
  std::vector<std::byte> output(required, std::byte{0U});
  std::vector<std::byte> scratch(required, std::byte{0U});
  png::RgbaPngWriterReceiptV1 receipt{};
  const auto request = png::RgbaPngWriterRequestV1{
      .rgba = source,
      .analysis = analysis,
      .binding = binding(analysis),
      .output = output,
      .scratch = scratch};
  check(png::write_rgba_png_v1(request, receipt) ==
            png::RgbaPngWriterStatusV1::Ready,
        "hostile baseline");

  auto bad_signature = output;
  bad_signature[0] = std::byte{0U};
  DecodedPng decoded{};
  check(!decode_stored_rgba_png(bad_signature, decoded), "bad signature");

  auto bad_crc = output;
  bad_crc[29U] ^= std::byte{1U};
  check(!decode_stored_rgba_png(bad_crc, decoded), "bad ihdr crc");

  auto truncated = output;
  truncated.pop_back();
  check(!decode_stored_rgba_png(truncated, decoded), "truncated chunk");

  auto bad_color = output;
  bad_color[25U] = std::byte{2U};
  const auto color_crc = crc32(std::span<const std::byte>(
      bad_color.data() + 12U, 4U + 13U));
  bad_color[29U] = std::byte{static_cast<unsigned char>(color_crc >> 24U)};
  bad_color[30U] = std::byte{static_cast<unsigned char>(color_crc >> 16U)};
  bad_color[31U] = std::byte{static_cast<unsigned char>(color_crc >> 8U)};
  bad_color[32U] = std::byte{static_cast<unsigned char>(color_crc)};
  check(!decode_stored_rgba_png(bad_color, decoded), "bad color type");

  // The first IDAT data byte follows signature + IHDR chunk + IDAT header/type.
  constexpr std::size_t idat_data = 8U + 12U + 13U + 4U + 4U;
  auto bad_block = output;
  bad_block[idat_data + 4U] ^= std::byte{1U};
  check(!decode_stored_rgba_png(bad_block, decoded), "bad stored length");

  auto bad_adler = output;
  bad_adler[bad_adler.size() - 20U] ^= std::byte{1U};
  check(!decode_stored_rgba_png(bad_adler, decoded), "bad adler");
}

} // namespace

int main() {
  positive_roundtrip();
  negative_atomicity();
  hostile_format_checks();
  std::cout << "rgba_png_writer_v1_test: ok\n";
}
