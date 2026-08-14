#include "codec/spectral/spectral_stream.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>
#include <vector>

namespace spectral = latticewake::codec::spectral;

namespace {

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

std::uint64_t fnv1a(std::span<const std::uint8_t> bytes) {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  for (const auto byte : bytes) {
    hash ^= byte;
    hash *= UINT64_C(1099511628211);
  }
  return hash;
}

spectral::FrameDescriptor descriptor(spectral::Profile profile) {
  spectral::FrameDescriptor d;
  d.width = 7;
  d.height = 5;
  d.tile_width = 3;
  d.tile_height = 2;
  d.profile = profile;
  d.channels = {
      {spectral::ChannelSemantic::Color, 1, 0},
      {spectral::ChannelSemantic::Color, 1, 0},
      {spectral::ChannelSemantic::Color, 1, 0},
      {spectral::ChannelSemantic::Color, 1, 0},
      {spectral::ChannelSemantic::Alpha, 1, 0},
      {spectral::ChannelSemantic::Depth, 1, 0},
      {spectral::ChannelSemantic::MotionX, 1, 0},
      {spectral::ChannelSemantic::MotionY, 1, 0},
      {spectral::ChannelSemantic::Auxiliary, 1, 0},
  };
  d.colorimetry.model = spectral::ColorModel::SpectralBasis;
  d.colorimetry.color_channel_indices = {0, 1, 2, 3};
  constexpr std::int32_t one = static_cast<std::int32_t>(spectral::kQ30One);
  d.colorimetry.basis_to_xyz_q30 = {
      one, 0, 0, one / 2, 0, one, 0, one / 4, 0, 0, one, one / 8,
  };
  d.colorimetry.basis_id = "LSC-TEST-4BAND-D65";
  return d;
}

spectral::Frame patterned_frame(
    spectral::Profile profile = spectral::Profile::LosslessReference) {
  spectral::Frame frame;
  frame.descriptor = descriptor(profile);
  const std::size_t count = std::size_t(frame.descriptor.width) *
                            frame.descriptor.height *
                            frame.descriptor.channels.size();
  frame.samples.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    frame.samples.push_back(
        static_cast<std::uint16_t>((i * 811U + (i / 9U) * 97U) & 0xffffU));
  }
  return frame;
}

std::vector<std::uint16_t> decode_all(const std::vector<std::uint8_t> &bytes,
                                      spectral::Limits limits = {}) {
  spectral::IncrementalDecoder decoder(limits);
  std::vector<std::uint16_t> image;
  std::uint32_t width = 0;
  std::size_t channels = 0;
  auto sink = [&](const spectral::FrameDescriptor &d,
                  const spectral::DecodedTile &tile) {
    width = d.width;
    channels = d.channels.size();
    if (image.empty())
      image.resize(std::size_t(d.width) * d.height * channels);
    for (std::uint32_t row = 0; row < tile.height; ++row) {
      const auto source = std::size_t(row) * tile.width * channels;
      const auto target =
          (std::size_t(tile.y + row) * width + tile.x) * channels;
      std::copy_n(tile.samples.begin() + static_cast<std::ptrdiff_t>(source),
                  std::size_t(tile.width) * channels,
                  image.begin() + static_cast<std::ptrdiff_t>(target));
    }
    return true;
  };
  spectral::FeedResult result;
  for (const auto byte : bytes) {
    result = decoder.feed(std::span<const std::uint8_t>(&byte, 1), sink);
    if (result.state == spectral::FeedState::Failed)
      break;
  }
  expect(result.state == spectral::FeedState::Complete,
         "one-byte incremental decoder completes");
  expect(decoder.receipt().tiles == 9, "decoder receipt counts emitted tiles");
  return image;
}

void test_lossless_golden_and_incremental() {
  const auto frame = patterned_frame();
  spectral::EncodedStream first;
  spectral::EncodedStream second;
  expect(bool(spectral::encode(frame, {}, first)),
         "lossless reference encode succeeds");
  expect(bool(spectral::encode(frame, {}, second)),
         "repeated lossless encode succeeds");
  expect(first.bytes == second.bytes,
         "same descriptor and samples produce deterministic bytes");
  expect(first.receipt.executed_backend == spectral::Backend::CpuScalar,
         "scalar CPU is executed authority");
  expect(first.receipt.tiles == 9 &&
             first.receipt.input_bytes == frame.samples.size() * 2U,
         "encode receipt records bounded work unit shape");
  expect(fnv1a(first.bytes) == UINT64_C(17576280165458786976),
         "golden v1 stream hash remains frozen");
  expect(decode_all(first.bytes) == frame.samples,
         "lossless reference round trip is byte exact");
}

void test_perceptual_bounds_and_protected_channels() {
  auto frame = patterned_frame(spectral::Profile::PerceptualBounded);
  frame.descriptor.channels[0] = {spectral::ChannelSemantic::Color, 8, 4};
  frame.descriptor.channels[1] = {spectral::ChannelSemantic::Color, 7, 3};
  frame.descriptor.channels[2] = {spectral::ChannelSemantic::Color, 16, 8};
  frame.descriptor.channels[3] = {spectral::ChannelSemantic::Color, 3, 1};
  frame.descriptor.channels[5] = {spectral::ChannelSemantic::Depth, 10, 5};
  frame.descriptor.channels[8] = {spectral::ChannelSemantic::Auxiliary, 32, 16};
  spectral::EncodedStream encoded;
  expect(bool(spectral::encode(frame, {}, encoded)),
         "bounded perceptual encode succeeds");
  const auto decoded = decode_all(encoded.bytes);
  for (std::size_t i = 0; i < frame.samples.size(); ++i) {
    const auto channel = i % frame.descriptor.channels.size();
    const auto delta = std::abs(int(frame.samples[i]) - int(decoded[i]));
    expect(delta <= frame.descriptor.channels[channel].maximum_error,
           "per-channel reconstruction error stays within declared maximum");
    if (channel == 4 || channel == 6 || channel == 7) {
      expect(decoded[i] == frame.samples[i],
             "alpha and motion channels stay exact");
    }
  }
}

void test_colorimetry() {
  const auto d = descriptor(spectral::Profile::LosslessReference);
  std::array<std::uint16_t, 9> pixel{13107, 19661, 26214, 32768, 65535,
                                     1,     2,     3,     4};
  spectral::Xyz xyz;
  expect(bool(spectral::color_sample_to_xyz(d, pixel, xyz)),
         "declared four-band basis converts to XYZ");
  expect(std::abs(xyz.x - 0.45) < 0.0001 && std::abs(xyz.y - 0.425) < 0.0001 &&
             std::abs(xyz.z - 0.4625) < 0.0001,
         "Q2.30 spectral basis matrix has expected XYZ result");
  const auto rgb = spectral::xyz_to_linear_srgb(xyz);
  expect(std::isfinite(rgb.r) && std::isfinite(rgb.g) && std::isfinite(rgb.b),
         "XYZ to linear sRGB projection is finite");
}

void test_fallback_cancel_deadline_and_backpressure() {
  const auto frame = patterned_frame();
  spectral::EncodeOptions requested_spirv;
  requested_spirv.requested_backend = spectral::Backend::Spirv;
  spectral::EncodedStream encoded;
  expect(bool(spectral::encode(frame, requested_spirv, encoded)),
         "SPIR-V request safely falls back");
  expect(encoded.receipt.executed_backend == spectral::Backend::CpuScalar &&
             !encoded.receipt.fallback_reason.empty(),
         "fallback receipt names scalar execution and reason");

  std::atomic_bool cancelled{true};
  spectral::EncodeOptions cancelled_options;
  cancelled_options.control.cancelled = &cancelled;
  spectral::EncodedStream ignored;
  const auto cancelled_result =
      spectral::encode(frame, cancelled_options, ignored);
  expect(cancelled_result.error == spectral::Error::Cancelled &&
             ignored.bytes.empty(),
         "pre-cancelled encode publishes no partial output");

  spectral::ExecutionControl expired;
  expired.has_deadline = true;
  expired.deadline =
      std::chrono::steady_clock::now() - std::chrono::milliseconds(1);
  spectral::IncrementalDecoder expired_decoder({}, expired);
  const auto expired_result = expired_decoder.feed(
      encoded.bytes, [](const auto &, const auto &) { return true; });
  expect(expired_result.result.error == spectral::Error::DeadlineExceeded,
         "expired decoder deadline fails before publication");

  spectral::IncrementalDecoder decoder;
  int sink_calls = 0;
  auto sink = [&](const auto &, const auto &) { return ++sink_calls > 1; };
  auto result = decoder.feed(encoded.bytes, sink);
  expect(result.state == spectral::FeedState::Backpressure,
         "declining sink applies tile backpressure");
  result = decoder.feed({}, sink);
  expect(result.state == spectral::FeedState::Complete,
         "empty retry drains retained tile after backpressure");
}

void test_malformed_and_limits() {
  const auto frame = patterned_frame();
  spectral::EncodedStream encoded;
  expect(bool(spectral::encode(frame, {}, encoded)),
         "malformed corpus source encodes");
  const auto metadata_bytes = std::uint32_t(encoded.bytes[54]) |
                              (std::uint32_t(encoded.bytes[55]) << 8U) |
                              (std::uint32_t(encoded.bytes[56]) << 16U) |
                              (std::uint32_t(encoded.bytes[57]) << 24U);
  const std::size_t first_chunk = 62U + metadata_bytes;
  auto run = [](const std::vector<std::uint8_t> &bytes,
                spectral::Limits limits = {}) {
    spectral::IncrementalDecoder decoder(limits);
    return decoder.feed(bytes, [](const auto &, const auto &) { return true; });
  };

  auto bad = encoded.bytes;
  bad[0] ^= 1U;
  expect(run(bad).result.error == spectral::Error::Corrupt,
         "bad magic rejects");
  bad = encoded.bytes;
  bad[4] = 2;
  expect(run(bad).result.error == spectral::Error::UnsupportedVersion,
         "unknown major version rejects");
  bad = encoded.bytes;
  bad[8] = 1;
  expect(run(bad).result.error == spectral::Error::UnknownCriticalFeature,
         "unknown critical feature rejects");
  bad = encoded.bytes;
  bad[first_chunk] = 0x80;
  expect(run(bad).result.error == spectral::Error::UnknownCriticalFeature,
         "unknown critical chunk rejects");
  bad = encoded.bytes;
  bad[first_chunk + 31] ^= 0x40U;
  expect(run(bad).result.error == spectral::Error::Corrupt,
         "payload corruption rejects before tile publication");
  bad = encoded.bytes;
  bad.push_back(0);
  expect(run(bad).result.error == spectral::Error::TrailingData,
         "trailing bytes reject");

  spectral::IncrementalDecoder truncated;
  const auto partial =
      truncated.feed(std::span<const std::uint8_t>(encoded.bytes.data(),
                                                   encoded.bytes.size() - 1),
                     [](const auto &, const auto &) { return true; });
  expect(partial.state != spectral::FeedState::Failed,
         "partial stream waits for more input");
  expect(truncated.finish([](const auto &, const auto &) { return true; })
                 .result.error == spectral::Error::Truncated,
         "explicit end of input reports truncation");

  auto constant = frame;
  std::fill(constant.samples.begin(), constant.samples.end(), 7);
  spectral::EncodedStream compressed;
  expect(bool(spectral::encode(constant, {}, compressed)),
         "constant ratio fixture encodes");
  spectral::Limits strict_ratio;
  strict_ratio.max_expansion_ratio = 2;
  expect(run(compressed.bytes, strict_ratio).result.error ==
             spectral::Error::ExpansionRatioExceeded,
         "configured expansion-ratio bomb limit rejects compressed tile");
  spectral::Limits strict_size;
  strict_size.max_stream_decoded_bytes = 64;
  expect(run(encoded.bytes, strict_size).result.error ==
             spectral::Error::LimitExceeded,
         "declared decoded allocation cap rejects before tile decode");
}

void test_invalid_metadata() {
  auto frame = patterned_frame(spectral::Profile::PerceptualBounded);
  frame.descriptor.channels[4] = {spectral::ChannelSemantic::Alpha, 4, 2};
  spectral::EncodedStream encoded;
  expect(spectral::encode(frame, {}, encoded).error ==
             spectral::Error::InvalidArgument,
         "perceptually quantized alpha rejects");
  frame = patterned_frame();
  frame.descriptor.colorimetry.basis_to_xyz_q30.pop_back();
  expect(spectral::encode(frame, {}, encoded).error ==
             spectral::Error::InvalidArgument,
         "incomplete color transform rejects before allocation");
}

} // namespace

int main() {
  test_lossless_golden_and_incremental();
  test_perceptual_bounds_and_protected_channels();
  test_colorimetry();
  test_fallback_cancel_deadline_and_backpressure();
  test_malformed_and_limits();
  test_invalid_metadata();
  if (failures != 0) {
    std::cerr << failures << " spectral codec test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "spectral stream focused tests passed\n";
  return EXIT_SUCCESS;
}
