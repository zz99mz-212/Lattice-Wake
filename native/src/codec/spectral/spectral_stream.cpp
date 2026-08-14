#include "codec/spectral/spectral_stream.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace latticewake::codec::spectral {
namespace {

constexpr std::array<std::uint8_t, 4> kMagic{'L', 'S', 'C', 0x1a};
constexpr std::size_t kFixedHeaderBytes = 62;
constexpr std::size_t kChunkHeaderBytes = 31;
constexpr std::uint8_t kTileChunk = 1;
constexpr std::uint8_t kEndChunk = 0x7f;
constexpr std::uint16_t kKnownFlags = 0;

bool checked_mul(std::uint64_t a, std::uint64_t b, std::uint64_t &out) {
  if (a != 0 && b > std::numeric_limits<std::uint64_t>::max() / a)
    return false;
  out = a * b;
  return true;
}

bool checked_add(std::uint64_t a, std::uint64_t b, std::uint64_t &out) {
  if (b > std::numeric_limits<std::uint64_t>::max() - a)
    return false;
  out = a + b;
  return true;
}

void put_u16(std::vector<std::uint8_t> &out, std::uint16_t value) {
  out.push_back(static_cast<std::uint8_t>(value));
  out.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void put_u32(std::vector<std::uint8_t> &out, std::uint32_t value) {
  for (unsigned shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

void put_i32(std::vector<std::uint8_t> &out, std::int32_t value) {
  put_u32(out, static_cast<std::uint32_t>(value));
}

void put_u64(std::vector<std::uint8_t> &out, std::uint64_t value) {
  for (unsigned shift = 0; shift < 64; shift += 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

std::uint16_t get_u16(const std::uint8_t *in) {
  return static_cast<std::uint16_t>(in[0]) |
         static_cast<std::uint16_t>(static_cast<std::uint16_t>(in[1]) << 8U);
}

std::uint32_t get_u32(const std::uint8_t *in) {
  std::uint32_t value = 0;
  for (unsigned shift = 0; shift < 32; shift += 8)
    value |= std::uint32_t(in[shift / 8]) << shift;
  return value;
}

std::int32_t get_i32(const std::uint8_t *in) {
  return static_cast<std::int32_t>(get_u32(in));
}

std::uint64_t get_u64(const std::uint8_t *in) {
  std::uint64_t value = 0;
  for (unsigned shift = 0; shift < 64; shift += 8)
    value |= std::uint64_t(in[shift / 8]) << shift;
  return value;
}

void patch_u32(std::vector<std::uint8_t> &out, std::size_t offset,
               std::uint32_t value) {
  for (unsigned shift = 0; shift < 32; shift += 8)
    out[offset + shift / 8] = static_cast<std::uint8_t>(value >> shift);
}

void patch_u64(std::vector<std::uint8_t> &out, std::size_t offset,
               std::uint64_t value) {
  for (unsigned shift = 0; shift < 64; shift += 8)
    out[offset + shift / 8] = static_cast<std::uint8_t>(value >> shift);
}

std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = 0xffffffffU;
  for (const auto byte : bytes) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit)
      crc = (crc >> 1U) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}

std::uint32_t crc32_extend(std::uint32_t prior,
                           std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = ~prior;
  for (const auto byte : bytes) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit)
      crc = (crc >> 1U) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}

bool valid_semantic(ChannelSemantic semantic) {
  return semantic >= ChannelSemantic::Color &&
         semantic <= ChannelSemantic::Auxiliary;
}

Result stopped(const ExecutionControl &control) {
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed)) {
    return {Error::Cancelled, "codec operation cancelled"};
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    return {Error::DeadlineExceeded, "codec operation deadline exceeded"};
  }
  return {};
}

Result validate_descriptor(const FrameDescriptor &d, const Limits &limits,
                           std::uint64_t &decoded_bytes,
                           std::uint32_t &tile_count) {
  if (d.width == 0 || d.height == 0 || d.width > limits.max_width ||
      d.height > limits.max_height || d.channels.empty() ||
      d.channels.size() > limits.max_channels || d.tile_width == 0 ||
      d.tile_height == 0 || d.tile_width > limits.max_tile_width ||
      d.tile_height > limits.max_tile_height) {
    return {Error::InvalidArgument,
            "extent, tile, or channel count is outside declared limits"};
  }
  if (d.profile != Profile::LosslessReference &&
      d.profile != Profile::PerceptualBounded) {
    return {Error::InvalidArgument,
            "profile is not defined by stream version 1"};
  }
  if (d.colorimetry.model != ColorModel::Xyz &&
      d.colorimetry.model != ColorModel::MultiPrimary &&
      d.colorimetry.model != ColorModel::SpectralBasis) {
    return {Error::InvalidArgument, "unknown color model"};
  }
  if (d.colorimetry.transfer != TransferFunction::Linear ||
      d.colorimetry.basis_id.empty() || d.colorimetry.basis_id.size() > 63 ||
      d.colorimetry.color_channel_indices.empty() ||
      d.colorimetry.color_channel_indices.size() > d.channels.size() ||
      d.colorimetry.basis_to_xyz_q30.size() !=
          d.colorimetry.color_channel_indices.size() * 3U) {
    return {Error::InvalidArgument, "colorimetry is incomplete or unsupported"};
  }
  if (d.colorimetry.model == ColorModel::Xyz &&
      d.colorimetry.color_channel_indices.size() != 3) {
    return {Error::InvalidArgument,
            "XYZ input requires exactly three declared color channels"};
  }
  if (d.colorimetry.model == ColorModel::MultiPrimary &&
      d.colorimetry.color_channel_indices.size() < 3) {
    return {Error::InvalidArgument,
            "multi-primary input requires at least three primaries"};
  }
  if (d.colorimetry.model == ColorModel::SpectralBasis &&
      d.colorimetry.color_channel_indices.size() < 4) {
    return {Error::InvalidArgument,
            "spectral-basis input requires more than RGB channels"};
  }
  std::array<bool, 16> seen{};
  for (const auto index : d.colorimetry.color_channel_indices) {
    if (index >= d.channels.size() || seen[index] ||
        d.channels[index].semantic != ChannelSemantic::Color) {
      return {Error::InvalidArgument,
              "color channel index is invalid, duplicated, or not color data"};
    }
    seen[index] = true;
  }
  for (const auto &channel : d.channels) {
    if (!valid_semantic(channel.semantic) || channel.quantization_step == 0) {
      return {Error::InvalidArgument,
              "channel semantic or quantization step is invalid"};
    }
    const auto bound =
        static_cast<std::uint16_t>(channel.quantization_step / 2U);
    if (d.profile == Profile::LosslessReference &&
        (channel.quantization_step != 1 || channel.maximum_error != 0)) {
      return {Error::InvalidArgument, "lossless profile requires unit "
                                      "quantization and zero declared error"};
    }
    if (d.profile == Profile::PerceptualBounded &&
        channel.maximum_error < bound) {
      return {Error::InvalidArgument,
              "declared reconstruction bound is smaller than quantizer error"};
    }
    if ((channel.semantic == ChannelSemantic::Alpha ||
         channel.semantic == ChannelSemantic::MotionX ||
         channel.semantic == ChannelSemantic::MotionY) &&
        channel.quantization_step != 1) {
      return {Error::InvalidArgument, "alpha and motion channels are protected "
                                      "from perceptual quantization"};
    }
  }
  std::uint64_t pixels = 0;
  std::uint64_t samples = 0;
  if (!checked_mul(d.width, d.height, pixels) || pixels > limits.max_pixels ||
      !checked_mul(pixels, d.channels.size(), samples) ||
      !checked_mul(samples, 2, decoded_bytes) ||
      decoded_bytes > limits.max_stream_decoded_bytes) {
    return {Error::LimitExceeded, "decoded image allocation exceeds limits"};
  }
  const std::uint64_t tiles_x = (d.width + d.tile_width - 1U) / d.tile_width;
  const std::uint64_t tiles_y = (d.height + d.tile_height - 1U) / d.tile_height;
  std::uint64_t tiles = 0;
  if (!checked_mul(tiles_x, tiles_y, tiles) || tiles > limits.max_tiles) {
    return {Error::LimitExceeded, "tile count exceeds limits"};
  }
  tile_count = static_cast<std::uint32_t>(tiles);
  return {};
}

std::vector<std::uint8_t>
raw_payload(const std::vector<std::uint16_t> &samples) {
  std::vector<std::uint8_t> out;
  out.reserve(samples.size() * 2U);
  for (const auto sample : samples)
    put_u16(out, sample);
  return out;
}

std::vector<std::uint8_t>
rle_payload(const std::vector<std::uint16_t> &samples) {
  std::vector<std::uint8_t> out;
  for (std::size_t i = 0; i < samples.size();) {
    std::size_t end = i + 1;
    while (end < samples.size() && samples[end] == samples[i] &&
           end - i < 65535U)
      ++end;
    put_u16(out, static_cast<std::uint16_t>(end - i));
    put_u16(out, samples[i]);
    i = end;
  }
  return out;
}

std::uint16_t quantize(std::uint16_t value, std::uint16_t step) {
  if (step == 1)
    return value;
  const std::uint32_t rounded =
      ((std::uint32_t(value) + step / 2U) / step) * step;
  return static_cast<std::uint16_t>(std::min<std::uint32_t>(rounded, 65535U));
}

void append_chunk_header(std::vector<std::uint8_t> &out, std::uint8_t type,
                         std::uint32_t sequence, std::uint32_t x,
                         std::uint32_t y, std::uint16_t width,
                         std::uint16_t height, std::uint8_t coding,
                         std::uint32_t decoded, std::uint32_t payload,
                         std::uint32_t checksum) {
  out.push_back(type);
  put_u32(out, sequence);
  put_u32(out, x);
  put_u32(out, y);
  put_u16(out, width);
  put_u16(out, height);
  out.push_back(coding);
  out.push_back(0);
  put_u32(out, decoded);
  put_u32(out, payload);
  put_u32(out, checksum);
}

} // namespace

Result encode(const Frame &frame, const EncodeOptions &options,
              EncodedStream &output) {
  output = {};
  std::uint64_t decoded_bytes = 0;
  std::uint32_t tile_count = 0;
  if (auto result = validate_descriptor(frame.descriptor, options.limits,
                                        decoded_bytes, tile_count);
      !result)
    return result;
  if (frame.samples.size() != decoded_bytes / 2U)
    return {Error::InvalidArgument, "sample count does not match descriptor"};
  if (auto result = stopped(options.control); !result)
    return result;

  std::vector<std::uint8_t> metadata;
  for (const auto &channel : frame.descriptor.channels) {
    metadata.push_back(static_cast<std::uint8_t>(channel.semantic));
    put_u16(metadata, channel.quantization_step);
    put_u16(metadata, channel.maximum_error);
  }
  for (const auto index : frame.descriptor.colorimetry.color_channel_indices)
    metadata.push_back(index);
  for (const auto coefficient : frame.descriptor.colorimetry.basis_to_xyz_q30)
    put_i32(metadata, coefficient);
  metadata.push_back(
      static_cast<std::uint8_t>(frame.descriptor.colorimetry.basis_id.size()));
  metadata.insert(metadata.end(), frame.descriptor.colorimetry.basis_id.begin(),
                  frame.descriptor.colorimetry.basis_id.end());
  if (metadata.size() > options.limits.max_header_bytes - kFixedHeaderBytes) {
    return {Error::LimitExceeded, "metadata exceeds header limit"};
  }

  auto &bytes = output.bytes;
  bytes.insert(bytes.end(), kMagic.begin(), kMagic.end());
  bytes.push_back(kStreamMajor);
  bytes.push_back(kStreamMinor);
  bytes.push_back(static_cast<std::uint8_t>(frame.descriptor.profile));
  bytes.push_back(
      static_cast<std::uint8_t>(frame.descriptor.colorimetry.model));
  put_u16(bytes, 0);
  put_u32(bytes, frame.descriptor.width);
  put_u32(bytes, frame.descriptor.height);
  put_u16(bytes, frame.descriptor.tile_width);
  put_u16(bytes, frame.descriptor.tile_height);
  bytes.push_back(static_cast<std::uint8_t>(frame.descriptor.channels.size()));
  bytes.push_back(static_cast<std::uint8_t>(
      frame.descriptor.colorimetry.color_channel_indices.size()));
  bytes.push_back(
      static_cast<std::uint8_t>(frame.descriptor.colorimetry.transfer));
  bytes.push_back(0);
  put_i32(bytes, frame.descriptor.colorimetry.white_x_q30);
  put_i32(bytes, frame.descriptor.colorimetry.white_y_q30);
  put_u64(bytes, decoded_bytes);
  put_u64(bytes, 0);
  put_u32(bytes, tile_count);
  put_u32(bytes, static_cast<std::uint32_t>(metadata.size()));
  put_u32(bytes, 0);
  bytes.insert(bytes.end(), metadata.begin(), metadata.end());

  const auto channels = frame.descriptor.channels.size();
  std::uint32_t sequence = 0;
  std::uint64_t work_units = 0;
  std::uint64_t peak_scratch = 0;
  for (std::uint32_t y = 0; y < frame.descriptor.height;
       y += frame.descriptor.tile_height) {
    for (std::uint32_t x = 0; x < frame.descriptor.width;
         x += frame.descriptor.tile_width) {
      if (auto result = stopped(options.control); !result) {
        output = {};
        return result;
      }
      const auto width = static_cast<std::uint16_t>(std::min<std::uint32_t>(
          frame.descriptor.tile_width, frame.descriptor.width - x));
      const auto height = static_cast<std::uint16_t>(std::min<std::uint32_t>(
          frame.descriptor.tile_height, frame.descriptor.height - y));
      std::vector<std::uint16_t> tile;
      tile.reserve(std::size_t(width) * height * channels);
      for (std::uint32_t row = 0; row < height; ++row) {
        const std::size_t base =
            (std::size_t(y + row) * frame.descriptor.width + x) * channels;
        for (std::uint32_t column = 0; column < width; ++column) {
          for (std::size_t channel = 0; channel < channels; ++channel) {
            tile.push_back(quantize(
                frame.samples[base + std::size_t(column) * channels + channel],
                frame.descriptor.channels[channel].quantization_step));
          }
        }
      }
      work_units += tile.size();
      if (work_units > options.limits.max_work_units) {
        output = {};
        return {Error::LimitExceeded, "encode work-unit budget exceeded"};
      }
      auto raw = raw_payload(tile);
      auto rle = rle_payload(tile);
      const bool use_rle = rle.size() < raw.size();
      const auto &payload = use_rle ? rle : raw;
      if (payload.size() > options.limits.max_chunk_encoded_bytes ||
          raw.size() > options.limits.max_tile_decoded_bytes ||
          (payload.empty() ||
           raw.size() > std::uint64_t(payload.size()) *
                            options.limits.max_expansion_ratio)) {
        output = {};
        return {Error::LimitExceeded,
                "encoded tile exceeds chunk, decoded, or expansion limits"};
      }
      const auto chunk_offset = bytes.size();
      append_chunk_header(bytes, kTileChunk, sequence, x, y, width, height,
                          use_rle ? 1 : 0,
                          static_cast<std::uint32_t>(raw.size()),
                          static_cast<std::uint32_t>(payload.size()), 0);
      bytes.insert(bytes.end(), payload.begin(), payload.end());
      auto chunk_checksum =
          crc32(std::span<const std::uint8_t>(bytes.data() + chunk_offset, 27));
      chunk_checksum = crc32_extend(chunk_checksum, payload);
      patch_u32(bytes, chunk_offset + 27, chunk_checksum);
      peak_scratch = std::max<std::uint64_t>(
          peak_scratch, tile.size() * 2U + raw.size() + rle.size());
      ++sequence;
    }
  }
  const std::size_t end_offset = bytes.size();
  append_chunk_header(bytes, kEndChunk, tile_count, 0, 0, 0, 0, 0, 0, 0, 0);
  if (bytes.size() > options.limits.max_stream_encoded_bytes) {
    output = {};
    return {Error::LimitExceeded, "encoded stream exceeds byte limit"};
  }
  patch_u64(bytes, 42, bytes.size());
  std::vector<std::uint8_t> header_crc_input(bytes.begin(), bytes.begin() + 58);
  header_crc_input.insert(header_crc_input.end(), metadata.begin(),
                          metadata.end());
  patch_u32(bytes, 58, crc32(header_crc_input));
  patch_u32(bytes, end_offset + 27,
            crc32(std::span<const std::uint8_t>(bytes.data(), end_offset)));

  output.receipt.requested_backend = options.requested_backend;
  output.receipt.executed_backend = Backend::CpuScalar;
  if (options.requested_backend != Backend::CpuScalar) {
    output.receipt.fallback_reason =
        "requested accelerator is metadata-only until parity and matched "
        "total-path evidence exists";
  }
  output.receipt.input_bytes = decoded_bytes;
  output.receipt.output_bytes = bytes.size();
  output.receipt.peak_scratch_bytes = peak_scratch;
  output.receipt.work_units = work_units;
  output.receipt.tiles = tile_count;
  return {};
}

IncrementalDecoder::IncrementalDecoder(Limits limits, ExecutionControl control)
    : limits_(limits), control_(control) {}

const FrameDescriptor *IncrementalDecoder::descriptor() const noexcept {
  return header_parsed_ ? &descriptor_ : nullptr;
}

void IncrementalDecoder::reset() {
  pending_.clear();
  descriptor_ = {};
  receipt_ = {};
  declared_encoded_bytes_ = declared_decoded_bytes_ = consumed_bytes_ =
      decoded_bytes_ = 0;
  expected_tiles_ = next_sequence_ = rolling_crc_ = 0;
  header_parsed_ = complete_ = failed_ = false;
}

FeedResult IncrementalDecoder::fail(Error error, std::string detail) {
  failed_ = true;
  return {FeedState::Failed, {error, std::move(detail)}, 0};
}

FeedResult IncrementalDecoder::feed(std::span<const std::uint8_t> incoming,
                                    const TileSink &sink) {
  if (failed_)
    return {FeedState::Failed,
            {Error::Corrupt, "decoder is terminal; reset before reuse"},
            0};
  if (complete_) {
    if (!incoming.empty())
      return fail(Error::TrailingData, "bytes supplied after end marker");
    return {FeedState::Complete, {}, 0};
  }
  if (auto result = stopped(control_); !result)
    return fail(result.error, result.detail);
  std::uint64_t pending_total = 0;
  if (!checked_add(pending_.size(), incoming.size(), pending_total) ||
      pending_total > limits_.max_pending_bytes ||
      !checked_add(consumed_bytes_, pending_total, pending_total) ||
      pending_total > limits_.max_stream_encoded_bytes) {
    return {FeedState::Backpressure,
            {Error::Backpressure, "input exceeds bounded pending window"},
            0};
  }
  pending_.insert(pending_.end(), incoming.begin(), incoming.end());
  std::uint32_t emitted = 0;

  if (!header_parsed_) {
    if (pending_.size() < kFixedHeaderBytes)
      return {FeedState::NeedMore, {}, 0};
    if (!std::equal(kMagic.begin(), kMagic.end(), pending_.begin()))
      return fail(Error::Corrupt, "stream magic mismatch");
    if (pending_[4] != kStreamMajor || pending_[5] > kStreamMinor)
      return fail(Error::UnsupportedVersion, "unsupported stream version");
    const auto flags = get_u16(pending_.data() + 8);
    if ((flags & ~kKnownFlags) != 0)
      return fail(Error::UnknownCriticalFeature,
                  "unknown critical stream feature flag");
    const auto metadata_bytes = get_u32(pending_.data() + 54);
    std::uint64_t header_bytes = 0;
    if (!checked_add(kFixedHeaderBytes, metadata_bytes, header_bytes) ||
        header_bytes > limits_.max_header_bytes) {
      return fail(Error::LimitExceeded, "header metadata exceeds limit");
    }
    if (pending_.size() < header_bytes)
      return {FeedState::NeedMore, {}, 0};
    std::vector<std::uint8_t> crc_input(pending_.begin(),
                                        pending_.begin() + 58);
    crc_input.insert(crc_input.end(), pending_.begin() + kFixedHeaderBytes,
                     pending_.begin() +
                         static_cast<std::ptrdiff_t>(header_bytes));
    if (crc32(crc_input) != get_u32(pending_.data() + 58))
      return fail(Error::Corrupt, "header checksum mismatch");

    descriptor_.profile = static_cast<Profile>(pending_[6]);
    descriptor_.colorimetry.model = static_cast<ColorModel>(pending_[7]);
    descriptor_.width = get_u32(pending_.data() + 10);
    descriptor_.height = get_u32(pending_.data() + 14);
    descriptor_.tile_width = get_u16(pending_.data() + 18);
    descriptor_.tile_height = get_u16(pending_.data() + 20);
    const auto channel_count = pending_[22];
    const auto color_count = pending_[23];
    descriptor_.colorimetry.transfer =
        static_cast<TransferFunction>(pending_[24]);
    if (pending_[25] != 0)
      return fail(Error::NonCanonical, "reserved header byte is nonzero");
    descriptor_.colorimetry.white_x_q30 = get_i32(pending_.data() + 26);
    descriptor_.colorimetry.white_y_q30 = get_i32(pending_.data() + 30);
    declared_decoded_bytes_ = get_u64(pending_.data() + 34);
    declared_encoded_bytes_ = get_u64(pending_.data() + 42);
    expected_tiles_ = get_u32(pending_.data() + 50);
    if (declared_encoded_bytes_ < header_bytes + kChunkHeaderBytes ||
        declared_encoded_bytes_ > limits_.max_stream_encoded_bytes) {
      return fail(Error::LimitExceeded, "declared encoded size is invalid");
    }
    std::size_t cursor = kFixedHeaderBytes;
    const std::size_t metadata_end = static_cast<std::size_t>(header_bytes);
    descriptor_.channels.reserve(channel_count);
    for (std::uint8_t i = 0; i < channel_count; ++i) {
      if (cursor + 5 > metadata_end)
        return fail(Error::Truncated, "channel metadata truncated");
      descriptor_.channels.push_back(
          {static_cast<ChannelSemantic>(pending_[cursor]),
           get_u16(pending_.data() + cursor + 1),
           get_u16(pending_.data() + cursor + 3)});
      cursor += 5;
    }
    if (cursor + color_count > metadata_end)
      return fail(Error::Truncated, "color index metadata truncated");
    descriptor_.colorimetry.color_channel_indices.assign(
        pending_.begin() + static_cast<std::ptrdiff_t>(cursor),
        pending_.begin() + static_cast<std::ptrdiff_t>(cursor + color_count));
    cursor += color_count;
    const std::size_t coefficients = std::size_t(color_count) * 3U;
    if (coefficients > (metadata_end - cursor) / 4U)
      return fail(Error::Truncated, "color matrix metadata truncated");
    descriptor_.colorimetry.basis_to_xyz_q30.reserve(coefficients);
    for (std::size_t i = 0; i < coefficients; ++i, cursor += 4) {
      descriptor_.colorimetry.basis_to_xyz_q30.push_back(
          get_i32(pending_.data() + cursor));
    }
    if (cursor >= metadata_end)
      return fail(Error::Truncated, "basis identifier metadata truncated");
    const auto name_bytes = pending_[cursor++];
    if (cursor + name_bytes != metadata_end)
      return fail(Error::NonCanonical,
                  "metadata has missing or trailing bytes");
    descriptor_.colorimetry.basis_id.assign(
        reinterpret_cast<const char *>(pending_.data() + cursor), name_bytes);
    std::uint64_t checked_decoded = 0;
    std::uint32_t checked_tiles = 0;
    if (auto result = validate_descriptor(descriptor_, limits_, checked_decoded,
                                          checked_tiles);
        !result)
      return fail(result.error, result.detail);
    if (checked_decoded != declared_decoded_bytes_ ||
        checked_tiles != expected_tiles_)
      return fail(Error::Corrupt,
                  "declared decoded size or tile count mismatch");
    rolling_crc_ =
        crc32(std::span<const std::uint8_t>(pending_.data(), header_bytes));
    consumed_bytes_ = header_bytes;
    pending_.erase(pending_.begin(),
                   pending_.begin() +
                       static_cast<std::ptrdiff_t>(header_bytes));
    header_parsed_ = true;
    receipt_.executed_backend = Backend::CpuScalar;
    receipt_.requested_backend = Backend::CpuScalar;
    receipt_.input_bytes = declared_encoded_bytes_;
  }

  while (pending_.size() >= kChunkHeaderBytes) {
    if (auto result = stopped(control_); !result)
      return fail(result.error, result.detail);
    const auto *chunk = pending_.data();
    const auto type = chunk[0];
    const auto sequence = get_u32(chunk + 1);
    const auto x = get_u32(chunk + 5);
    const auto y = get_u32(chunk + 9);
    const auto width = get_u16(chunk + 13);
    const auto height = get_u16(chunk + 15);
    const auto coding = chunk[17];
    const auto reserved = chunk[18];
    const auto decoded_size = get_u32(chunk + 19);
    const auto payload_size = get_u32(chunk + 23);
    const auto checksum = get_u32(chunk + 27);
    if (reserved != 0)
      return fail(Error::NonCanonical, "reserved chunk byte is nonzero");
    std::uint64_t chunk_bytes = 0;
    if (!checked_add(kChunkHeaderBytes, payload_size, chunk_bytes) ||
        payload_size > limits_.max_chunk_encoded_bytes ||
        decoded_size > limits_.max_tile_decoded_bytes) {
      return fail(Error::LimitExceeded, "chunk length exceeds limit");
    }
    if (pending_.size() < chunk_bytes)
      return {emitted ? FeedState::Progress : FeedState::NeedMore, {}, emitted};
    std::uint64_t end_position = 0;
    if (!checked_add(consumed_bytes_, chunk_bytes, end_position) ||
        end_position > declared_encoded_bytes_) {
      return fail(Error::LimitExceeded, "chunk exceeds declared stream size");
    }
    if (type == kEndChunk) {
      if (sequence != expected_tiles_ || x != 0 || y != 0 || width != 0 ||
          height != 0 || coding != 0 || decoded_size != 0 ||
          payload_size != 0 || checksum != rolling_crc_ ||
          next_sequence_ != expected_tiles_ ||
          decoded_bytes_ != declared_decoded_bytes_ ||
          end_position != declared_encoded_bytes_) {
        return fail(
            Error::Corrupt,
            "end marker, aggregate checksum, or declared totals mismatch");
      }
      if (pending_.size() != kChunkHeaderBytes)
        return fail(Error::TrailingData, "trailing bytes follow end marker");
      consumed_bytes_ = end_position;
      pending_.clear();
      complete_ = true;
      receipt_.output_bytes = decoded_bytes_;
      receipt_.tiles = next_sequence_;
      return {FeedState::Complete, {}, emitted};
    }
    if (type != kTileChunk) {
      if ((type & 0x80U) != 0)
        return fail(Error::UnknownCriticalFeature,
                    "unknown critical chunk type");
      const auto payload = std::span<const std::uint8_t>(
          pending_.data() + kChunkHeaderBytes, payload_size);
      auto computed = crc32(std::span<const std::uint8_t>(pending_.data(), 27));
      computed = crc32_extend(computed, payload);
      if (decoded_size != 0 || computed != checksum) {
        return fail(Error::Corrupt,
                    "optional chunk declares output or has a bad checksum");
      }
      rolling_crc_ = crc32_extend(
          rolling_crc_,
          std::span<const std::uint8_t>(pending_.data(), chunk_bytes));
      consumed_bytes_ = end_position;
      pending_.erase(pending_.begin(),
                     pending_.begin() +
                         static_cast<std::ptrdiff_t>(chunk_bytes));
      continue;
    }
    if (sequence != next_sequence_ || coding > 1 || width == 0 || height == 0)
      return fail(Error::NonCanonical,
                  "tile sequence, coding, or extent is noncanonical");
    const std::uint32_t tiles_x =
        (descriptor_.width + descriptor_.tile_width - 1U) /
        descriptor_.tile_width;
    const std::uint32_t expected_x =
        (sequence % tiles_x) * descriptor_.tile_width;
    const std::uint32_t expected_y =
        (sequence / tiles_x) * descriptor_.tile_height;
    const auto expected_width =
        static_cast<std::uint16_t>(std::min<std::uint32_t>(
            descriptor_.tile_width, descriptor_.width - expected_x));
    const auto expected_height =
        static_cast<std::uint16_t>(std::min<std::uint32_t>(
            descriptor_.tile_height, descriptor_.height - expected_y));
    std::uint64_t expected_decoded = std::uint64_t(expected_width) *
                                     expected_height *
                                     descriptor_.channels.size() * 2U;
    if (x != expected_x || y != expected_y || width != expected_width ||
        height != expected_height || decoded_size != expected_decoded ||
        payload_size == 0 ||
        decoded_size >
            std::uint64_t(payload_size) * limits_.max_expansion_ratio) {
      return fail(decoded_size > std::uint64_t(payload_size) *
                                     limits_.max_expansion_ratio
                      ? Error::ExpansionRatioExceeded
                      : Error::NonCanonical,
                  "tile geometry, decoded size, or expansion ratio is invalid");
    }
    const auto payload = std::span<const std::uint8_t>(
        pending_.data() + kChunkHeaderBytes, payload_size);
    auto computed = crc32(std::span<const std::uint8_t>(pending_.data(), 27));
    computed = crc32_extend(computed, payload);
    if (computed != checksum)
      return fail(Error::Corrupt, "tile header/payload checksum mismatch");
    DecodedTile tile{sequence, x, y, width, height, {}};
    tile.samples.reserve(decoded_size / 2U);
    if (coding == 0) {
      if (payload_size != decoded_size)
        return fail(Error::Corrupt, "raw tile size mismatch");
      for (std::size_t i = 0; i < payload.size(); i += 2)
        tile.samples.push_back(get_u16(payload.data() + i));
    } else {
      if ((payload_size % 4U) != 0)
        return fail(Error::Corrupt, "RLE payload is not pair-aligned");
      for (std::size_t i = 0; i < payload.size(); i += 4) {
        const auto count = get_u16(payload.data() + i);
        const auto value = get_u16(payload.data() + i + 2);
        if (count == 0 || tile.samples.size() + count > decoded_size / 2U)
          return fail(Error::Corrupt, "RLE run exceeds tile output");
        tile.samples.insert(tile.samples.end(), count, value);
      }
      if (tile.samples.size() != decoded_size / 2U)
        return fail(Error::Corrupt, "RLE output is short");
    }
    const std::uint64_t next_work = receipt_.work_units + tile.samples.size();
    if (next_work > limits_.max_work_units)
      return fail(Error::LimitExceeded, "decode work-unit budget exceeded");
    if (!sink || !sink(descriptor_, tile))
      return {FeedState::Backpressure,
              {Error::Backpressure, "tile sink declined output"},
              emitted};

    // Extend the aggregate checksum without retaining consumed bytes. A future
    // optimized implementation must preserve this exact byte order.
    rolling_crc_ = crc32_extend(
        rolling_crc_,
        std::span<const std::uint8_t>(pending_.data(), chunk_bytes));
    receipt_.work_units = next_work;
    receipt_.peak_scratch_bytes = std::max<std::uint64_t>(
        receipt_.peak_scratch_bytes, tile.samples.size() * 2U);
    decoded_bytes_ += decoded_size;
    consumed_bytes_ = end_position;
    pending_.erase(pending_.begin(),
                   pending_.begin() + static_cast<std::ptrdiff_t>(chunk_bytes));
    ++next_sequence_;
    ++emitted;
  }
  return {emitted ? FeedState::Progress : FeedState::NeedMore, {}, emitted};
}

FeedResult IncrementalDecoder::finish(const TileSink &sink) {
  auto result = feed({}, sink);
  if (result.state == FeedState::Complete ||
      result.state == FeedState::Failed ||
      result.state == FeedState::Backpressure) {
    return result;
  }
  return fail(Error::Truncated,
              "end of input arrived before a complete stream end marker");
}

Result color_sample_to_xyz(const FrameDescriptor &descriptor,
                           std::span<const std::uint16_t> pixel, Xyz &xyz) {
  std::uint64_t ignored_bytes = 0;
  std::uint32_t ignored_tiles = 0;
  Limits permissive;
  permissive.max_width = permissive.max_height =
      std::numeric_limits<std::uint32_t>::max();
  permissive.max_pixels = permissive.max_stream_decoded_bytes =
      std::numeric_limits<std::uint64_t>::max();
  if (auto result = validate_descriptor(descriptor, permissive, ignored_bytes,
                                        ignored_tiles);
      !result)
    return result;
  if (pixel.size() != descriptor.channels.size())
    return {Error::InvalidArgument,
            "pixel channel count does not match descriptor"};
  std::array<double, 3> result{};
  const auto count = descriptor.colorimetry.color_channel_indices.size();
  constexpr double scale = 1.0 / (65535.0 * double(kQ30One));
  for (std::size_t axis = 0; axis < 3; ++axis) {
    for (std::size_t i = 0; i < count; ++i) {
      result[axis] +=
          double(pixel[descriptor.colorimetry.color_channel_indices[i]]) *
          double(descriptor.colorimetry.basis_to_xyz_q30[axis * count + i]) *
          scale;
    }
  }
  xyz = {result[0], result[1], result[2]};
  return {};
}

LinearRgb xyz_to_linear_srgb(Xyz xyz) noexcept {
  return {3.2404542 * xyz.x - 1.5371385 * xyz.y - 0.4985314 * xyz.z,
          -0.9692660 * xyz.x + 1.8760108 * xyz.y + 0.0415560 * xyz.z,
          0.0556434 * xyz.x - 0.2040259 * xyz.y + 1.0572252 * xyz.z};
}

const char *error_name(Error error) noexcept {
  switch (error) {
  case Error::None:
    return "none";
  case Error::InvalidArgument:
    return "invalid-argument";
  case Error::UnsupportedVersion:
    return "unsupported-version";
  case Error::UnknownCriticalFeature:
    return "unknown-critical-feature";
  case Error::LimitExceeded:
    return "limit-exceeded";
  case Error::ExpansionRatioExceeded:
    return "expansion-ratio-exceeded";
  case Error::Truncated:
    return "truncated";
  case Error::Corrupt:
    return "corrupt";
  case Error::NonCanonical:
    return "noncanonical";
  case Error::Cancelled:
    return "cancelled";
  case Error::DeadlineExceeded:
    return "deadline-exceeded";
  case Error::Backpressure:
    return "backpressure";
  case Error::TrailingData:
    return "trailing-data";
  }
  return "unknown";
}

} // namespace latticewake::codec::spectral
