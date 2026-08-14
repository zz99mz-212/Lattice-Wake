#include "codec/spectral/spectral_stream.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>
#include <sys/resource.h>
#include <vector>

namespace spectral = latticewake::codec::spectral;

namespace {

spectral::Frame fixture(std::uint32_t width, std::uint32_t height,
                        std::uint8_t color_bands) {
  spectral::Frame frame;
  auto &d = frame.descriptor;
  d.width = width;
  d.height = height;
  d.tile_width = 32;
  d.tile_height = 32;
  d.profile = spectral::Profile::LosslessReference;
  d.channels.assign(color_bands, {spectral::ChannelSemantic::Color, 1, 0});
  d.channels.push_back({spectral::ChannelSemantic::Alpha, 1, 0});
  d.colorimetry.model = color_bands > 3 ? spectral::ColorModel::SpectralBasis
                                        : spectral::ColorModel::Xyz;
  d.colorimetry.basis_id =
      color_bands > 3 ? "LSC-BENCH-SPECTRAL" : "CIE-XYZ-D65";
  for (std::uint8_t i = 0; i < color_bands; ++i)
    d.colorimetry.color_channel_indices.push_back(i);
  d.colorimetry.basis_to_xyz_q30.assign(std::size_t(color_bands) * 3U, 0);
  const auto one = static_cast<std::int32_t>(spectral::kQ30One);
  for (std::uint8_t i = 0; i < color_bands; ++i) {
    d.colorimetry.basis_to_xyz_q30[std::size_t(i % 3U) * color_bands + i] =
        static_cast<std::int32_t>(one / (1 + i / 3U));
  }
  const auto channels = d.channels.size();
  frame.samples.resize(std::size_t(width) * height * channels);
  for (std::uint32_t y = 0; y < height; ++y) {
    for (std::uint32_t x = 0; x < width; ++x) {
      for (std::size_t c = 0; c < channels; ++c) {
        frame.samples[(std::size_t(y) * width + x) * channels + c] =
            c + 1U == channels ? 65535U
                               : static_cast<std::uint16_t>(
                                     (x * 19U + y * 31U + c * 997U) & 0xffffU);
      }
    }
  }
  return frame;
}

bool decode(const std::vector<std::uint8_t> &bytes,
            spectral::Receipt &receipt) {
  spectral::IncrementalDecoder decoder;
  const auto sink = [](const auto &, const auto &) { return true; };
  constexpr std::size_t chunk = 64U * 1024U;
  spectral::FeedResult result;
  for (std::size_t offset = 0; offset < bytes.size(); offset += chunk) {
    result = decoder.feed(
        std::span<const std::uint8_t>(bytes.data() + offset,
                                      std::min(chunk, bytes.size() - offset)),
        sink);
    if (result.state == spectral::FeedState::Failed ||
        result.state == spectral::FeedState::Backpressure)
      return false;
  }
  receipt = decoder.receipt();
  return result.state == spectral::FeedState::Complete;
}

void run_profile(std::string_view name, std::uint32_t width,
                 std::uint32_t height, std::uint8_t bands) {
  const auto frame = fixture(width, height, bands);
  spectral::EncodedStream warmup;
  if (!spectral::encode(frame, {}, warmup))
    std::exit(2);
  spectral::Receipt warmup_decode;
  if (!decode(warmup.bytes, warmup_decode))
    std::exit(3);

  constexpr int iterations = 3;
  double encode_ms = 0;
  double decode_ms = 0;
  spectral::EncodedStream encoded;
  spectral::Receipt decoded;
  for (int iteration = 0; iteration < iterations; ++iteration) {
    const auto encode_start = std::chrono::steady_clock::now();
    if (!spectral::encode(frame, {}, encoded))
      std::exit(4);
    const auto encode_end = std::chrono::steady_clock::now();
    if (!decode(encoded.bytes, decoded))
      std::exit(5);
    const auto decode_end = std::chrono::steady_clock::now();
    encode_ms +=
        std::chrono::duration<double, std::milli>(encode_end - encode_start)
            .count();
    decode_ms +=
        std::chrono::duration<double, std::milli>(decode_end - encode_end)
            .count();
  }
  rusage usage{};
  getrusage(RUSAGE_SELF, &usage);
  std::cout << "{\"profile\":\"" << name << "\",\"extent\":\"" << width << 'x'
            << height << "\",\"color_bands\":" << unsigned(bands)
            << ",\"iterations\":" << iterations
            << ",\"encode_mean_ms\":" << encode_ms / iterations
            << ",\"decode_mean_ms\":" << decode_ms / iterations
            << ",\"raw_bytes\":" << encoded.receipt.input_bytes
            << ",\"stream_bytes\":" << encoded.receipt.output_bytes
            << ",\"codec_peak_scratch_bytes\":"
            << encoded.receipt.peak_scratch_bytes
            << ",\"process_max_rss_kib\":" << usage.ru_maxrss
            << ",\"backend\":\"cpu-scalar\",\"roundtrip\":true}\n";
}

} // namespace

int main() {
  run_profile("consumer-1080p", 1920, 1080, 3);
  run_profile("prosumer-1440p-spectral", 2560, 1440, 6);
}
