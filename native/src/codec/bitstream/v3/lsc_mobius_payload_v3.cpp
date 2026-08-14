#include "codec/bitstream/v3/lsc_mobius_payload_v3.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>

namespace latticewake::codec::lsc::v3 {
namespace {

constexpr std::uint32_t kKnownFlags =
    static_cast<std::uint32_t>(FlagsV3::ColorPresent) |
    static_cast<std::uint32_t>(FlagsV3::AudioPresent) |
    static_cast<std::uint32_t>(FlagsV3::ColorComplex) |
    static_cast<std::uint32_t>(FlagsV3::AudioComplex) |
    static_cast<std::uint32_t>(FlagsV3::LosslessExact);
constexpr std::uint32_t kKnownTileFlags =
    static_cast<std::uint32_t>(FlagsV3::ColorPresent) |
    static_cast<std::uint32_t>(FlagsV3::AudioPresent);
constexpr std::uint16_t kBasisVersion = 1;
constexpr std::uint16_t kMetadataVersion = 1;
constexpr std::uint16_t kIndexVersion = 1;
constexpr std::array<std::uint32_t, 8> kShaInitial{
    UINT32_C(0x6a09e667), UINT32_C(0xbb67ae85), UINT32_C(0x3c6ef372),
    UINT32_C(0xa54ff53a), UINT32_C(0x510e527f), UINT32_C(0x9b05688c),
    UINT32_C(0x1f83d9ab), UINT32_C(0x5be0cd19)};

constexpr std::array<std::uint32_t, 64> kShaRoundConstants{
    UINT32_C(0x428a2f98), UINT32_C(0x71374491), UINT32_C(0xb5c0fbcf),
    UINT32_C(0xe9b5dba5), UINT32_C(0x3956c25b), UINT32_C(0x59f111f1),
    UINT32_C(0x923f82a4), UINT32_C(0xab1c5ed5), UINT32_C(0xd807aa98),
    UINT32_C(0x12835b01), UINT32_C(0x243185be), UINT32_C(0x550c7dc3),
    UINT32_C(0x72be5d74), UINT32_C(0x80deb1fe), UINT32_C(0x9bdc06a7),
    UINT32_C(0xc19bf174), UINT32_C(0xe49b69c1), UINT32_C(0xefbe4786),
    UINT32_C(0x0fc19dc6), UINT32_C(0x240ca1cc), UINT32_C(0x2de92c6f),
    UINT32_C(0x4a7484aa), UINT32_C(0x5cb0a9dc), UINT32_C(0x76f988da),
    UINT32_C(0x983e5152), UINT32_C(0xa831c66d), UINT32_C(0xb00327c8),
    UINT32_C(0xbf597fc7), UINT32_C(0xc6e00bf3), UINT32_C(0xd5a79147),
    UINT32_C(0x06ca6351), UINT32_C(0x14292967), UINT32_C(0x27b70a85),
    UINT32_C(0x2e1b2138), UINT32_C(0x4d2c6dfc), UINT32_C(0x53380d13),
    UINT32_C(0x650a7354), UINT32_C(0x766a0abb), UINT32_C(0x81c2c92e),
    UINT32_C(0x92722c85), UINT32_C(0xa2bfe8a1), UINT32_C(0xa81a664b),
    UINT32_C(0xc24b8b70), UINT32_C(0xc76c51a3), UINT32_C(0xd192e819),
    UINT32_C(0xd6990624), UINT32_C(0xf40e3585), UINT32_C(0x106aa070),
    UINT32_C(0x19a4c116), UINT32_C(0x1e376c08), UINT32_C(0x2748774c),
    UINT32_C(0x34b0bcb5), UINT32_C(0x391c0cb3), UINT32_C(0x4ed8aa4a),
    UINT32_C(0x5b9cca4f), UINT32_C(0x682e6ff3), UINT32_C(0x748f82ee),
    UINT32_C(0x78a5636f), UINT32_C(0x84c87814), UINT32_C(0x8cc70208),
    UINT32_C(0x90befffa), UINT32_C(0xa4506ceb), UINT32_C(0xbef9a3f7),
    UINT32_C(0xc67178f2)};

constexpr std::uint32_t rotr(std::uint32_t value, unsigned amount) noexcept {
  return (value >> amount) | (value << (32U - amount));
}

class Sha256 final {
public:
  Sha256() noexcept : state_(kShaInitial) {}

  void update(std::span<const std::uint8_t> bytes) noexcept {
    total_bytes_ += bytes.size();
    std::size_t at = 0;
    if (used_ != 0) {
      const std::size_t amount = std::min(bytes.size(), block_.size() - used_);
      std::copy_n(bytes.begin(), amount, block_.begin() + used_);
      used_ += amount;
      at += amount;
      if (used_ == block_.size()) {
        compress(block_.data());
        used_ = 0;
      }
    }
    while (at + block_.size() <= bytes.size()) {
      compress(bytes.data() + at);
      at += block_.size();
    }
    if (at != bytes.size()) {
      used_ = bytes.size() - at;
      std::copy(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.end(),
                block_.begin());
    }
  }

  [[nodiscard]] DigestV3 finish() noexcept {
    const std::uint64_t bit_length = total_bytes_ * UINT64_C(8);
    block_[used_++] = 0x80U;
    if (used_ > 56U) {
      std::fill(block_.begin() + static_cast<std::ptrdiff_t>(used_),
                block_.end(), 0U);
      compress(block_.data());
      used_ = 0;
    }
    std::fill(block_.begin() + static_cast<std::ptrdiff_t>(used_),
              block_.begin() + 56, 0U);
    for (unsigned byte = 0; byte < 8U; ++byte) {
      block_[56U + byte] = static_cast<std::uint8_t>(bit_length >>
                                                     (56U - byte * 8U));
    }
    compress(block_.data());
    DigestV3 digest{};
    for (std::size_t index = 0; index < state_.size(); ++index) {
      for (unsigned byte = 0; byte < 4U; ++byte) {
        digest.bytes[index * 4U + byte] = static_cast<std::uint8_t>(
            state_[index] >> (24U - byte * 8U));
      }
    }
    return digest;
  }

private:
  void compress(const std::uint8_t *block) noexcept {
    std::array<std::uint32_t, 64> words{};
    for (std::size_t index = 0; index < 16U; ++index) {
      words[index] = (static_cast<std::uint32_t>(block[index * 4U]) << 24U) |
                     (static_cast<std::uint32_t>(block[index * 4U + 1U])
                      << 16U) |
                     (static_cast<std::uint32_t>(block[index * 4U + 2U])
                      << 8U) |
                     static_cast<std::uint32_t>(block[index * 4U + 3U]);
    }
    for (std::size_t index = 16U; index < words.size(); ++index) {
      const std::uint32_t s0 = rotr(words[index - 15U], 7U) ^
                               rotr(words[index - 15U], 18U) ^
                               (words[index - 15U] >> 3U);
      const std::uint32_t s1 = rotr(words[index - 2U], 17U) ^
                               rotr(words[index - 2U], 19U) ^
                               (words[index - 2U] >> 10U);
      words[index] = words[index - 16U] + s0 + words[index - 7U] + s1;
    }
    std::uint32_t a = state_[0];
    std::uint32_t b = state_[1];
    std::uint32_t c = state_[2];
    std::uint32_t d = state_[3];
    std::uint32_t e = state_[4];
    std::uint32_t f = state_[5];
    std::uint32_t g = state_[6];
    std::uint32_t h = state_[7];
    for (std::size_t index = 0; index < words.size(); ++index) {
      const std::uint32_t s1 = rotr(e, 6U) ^ rotr(e, 11U) ^ rotr(e, 25U);
      const std::uint32_t choose = (e & f) ^ (~e & g);
      const std::uint32_t temp1 = h + s1 + choose + kShaRoundConstants[index] +
                                  words[index];
      const std::uint32_t s0 = rotr(a, 2U) ^ rotr(a, 13U) ^ rotr(a, 22U);
      const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
      const std::uint32_t temp2 = s0 + majority;
      h = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }
    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
  }

  std::array<std::uint32_t, 8> state_{};
  std::array<std::uint8_t, 64> block_{};
  std::size_t used_ = 0;
  std::uint64_t total_bytes_ = 0;
};

void put_u16(std::span<std::uint8_t> out, std::size_t at,
             std::uint16_t value) noexcept {
  out[at] = static_cast<std::uint8_t>(value);
  out[at + 1U] = static_cast<std::uint8_t>(value >> 8U);
}

void put_u32(std::span<std::uint8_t> out, std::size_t at,
             std::uint32_t value) noexcept {
  for (unsigned byte = 0; byte < 4U; ++byte)
    out[at + byte] = static_cast<std::uint8_t>(value >> (byte * 8U));
}

void put_u64(std::span<std::uint8_t> out, std::size_t at,
             std::uint64_t value) noexcept {
  for (unsigned byte = 0; byte < 8U; ++byte)
    out[at + byte] = static_cast<std::uint8_t>(value >> (byte * 8U));
}

void put_i64(std::span<std::uint8_t> out, std::size_t at,
             std::int64_t value) noexcept {
  put_u64(out, at, static_cast<std::uint64_t>(value));
}

void put_i32(std::span<std::uint8_t> out, std::size_t at,
             std::int32_t value) noexcept {
  put_u32(out, at, static_cast<std::uint32_t>(value));
}

[[nodiscard]] std::uint16_t get_u16(std::span<const std::uint8_t> input,
                                    std::size_t at) noexcept {
  return static_cast<std::uint16_t>(input[at]) |
         static_cast<std::uint16_t>(input[at + 1U] << 8U);
}

[[nodiscard]] std::uint32_t get_u32(std::span<const std::uint8_t> input,
                                    std::size_t at) noexcept {
  std::uint32_t value = 0;
  for (unsigned byte = 0; byte < 4U; ++byte)
    value |= static_cast<std::uint32_t>(input[at + byte]) << (byte * 8U);
  return value;
}

[[nodiscard]] std::uint64_t get_u64(std::span<const std::uint8_t> input,
                                    std::size_t at) noexcept {
  std::uint64_t value = 0;
  for (unsigned byte = 0; byte < 8U; ++byte)
    value |= static_cast<std::uint64_t>(input[at + byte]) << (byte * 8U);
  return value;
}

[[nodiscard]] std::int32_t get_i32(std::span<const std::uint8_t> input,
                                   std::size_t at) noexcept {
  return static_cast<std::int32_t>(get_u32(input, at));
}

[[nodiscard]] std::int64_t get_i64(std::span<const std::uint8_t> input,
                                   std::size_t at) noexcept {
  return static_cast<std::int64_t>(get_u64(input, at));
}

[[nodiscard]] bool all_zero(std::span<const std::uint8_t> bytes) noexcept {
  return std::all_of(bytes.begin(), bytes.end(),
                     [](std::uint8_t value) { return value == 0U; });
}

[[nodiscard]] constexpr bool checked_add(std::uint64_t left,
                                         std::uint64_t right,
                                         std::uint64_t &result) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left)
    return false;
  result = left + right;
  return true;
}

[[nodiscard]] constexpr bool checked_mul(std::uint64_t left,
                                         std::uint64_t right,
                                         std::uint64_t &result) noexcept {
  if (left != 0U &&
      right > std::numeric_limits<std::uint64_t>::max() / left)
    return false;
  result = left * right;
  return true;
}

template <typename Left, typename Right>
[[nodiscard]] bool ranges_overlap(std::span<Left> left,
                                  std::span<Right> right) noexcept {
  if (left.empty() || right.empty())
    return false;
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left.data());
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right.data());
  const auto max = std::numeric_limits<std::uintptr_t>::max();
  const auto left_bytes = static_cast<std::uintptr_t>(left.size_bytes());
  const auto right_bytes = static_cast<std::uintptr_t>(right.size_bytes());
  if (left_begin > max - left_bytes || right_begin > max - right_bytes)
    return true;
  return left_begin < right_begin + right_bytes &&
         right_begin < left_begin + left_bytes;
}

[[nodiscard]] bool valid_topology(TopologyV3 topology) noexcept {
  return topology == TopologyV3::Planar || topology == TopologyV3::Mobius;
}

[[nodiscard]] bool valid_phase(mobius::PhasePolicyV1 phase) noexcept {
  return phase == mobius::PhasePolicyV1::PreserveComplex ||
         phase == mobius::PhasePolicyV1::ConjugateOnTwist;
}

[[nodiscard]] bool valid_layout(transform::ComponentLayoutV1 layout) noexcept {
  return layout == transform::ComponentLayoutV1::ScalarChannels ||
         layout == transform::ComponentLayoutV1::ComplexInterleaved;
}

[[nodiscard]] bool valid_color_model(ColorModelV3 model) noexcept {
  return model >= ColorModelV3::SpectralLinear &&
         model <= ColorModelV3::XyzD65;
}

[[nodiscard]] bool valid_transfer(TransferFunctionV3 transfer) noexcept {
  return transfer >= TransferFunctionV3::Linear &&
         transfer <= TransferFunctionV3::Hlg;
}

[[nodiscard]] bool valid_primaries(PrimariesV3 primaries) noexcept {
  return primaries >= PrimariesV3::Spectral &&
         primaries <= PrimariesV3::P3D65;
}

[[nodiscard]] bool valid_white(WhitePointV3 white) noexcept {
  return white <= WhitePointV3::D60;
}

[[nodiscard]] bool valid_alpha(AlphaModeV3 alpha) noexcept {
  return alpha >= AlphaModeV3::Opaque && alpha <= AlphaModeV3::Premultiplied;
}

[[nodiscard]] bool stopped(const ExecutionControlV3 &control,
                           ErrorV3 &error) noexcept {
  if (control.topology_control == nullptr)
    return false;
  const auto &source = *control.topology_control;
  if (source.cancelled != nullptr &&
      source.cancelled->load(std::memory_order_relaxed)) {
    error = ErrorV3::Cancelled;
    return true;
  }
  if (source.has_deadline && std::chrono::steady_clock::now() >= source.deadline) {
    error = ErrorV3::DeadlineExceeded;
    return true;
  }
  return false;
}

[[nodiscard]] ResultV3 make_result(ErrorV3 error, const char *detail) noexcept {
  return {error, detail};
}

[[nodiscard]] std::uint32_t crc32c_update(std::uint32_t crc,
                                          std::span<const std::uint8_t> bytes) noexcept {
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (unsigned bit = 0; bit < 8U; ++bit)
      crc = (crc >> 1U) ^ (UINT32_C(0x82f63b78) & (0U - (crc & 1U)));
  }
  return crc;
}

[[nodiscard]] std::uint32_t crc32c_segments(
    std::span<const std::uint8_t> first,
    std::span<const std::uint8_t> second) noexcept {
  return ~crc32c_update(crc32c_update(UINT32_C(0xffffffff), first), second);
}

[[nodiscard]] DigestV3 digest_stream(
    std::span<const std::uint8_t> bytes) noexcept {
  const std::array<std::uint8_t, 32> zero_digest{};
  const std::array<std::uint8_t, 4> zero_crc{};
  // The stream identity excludes its own digest (236..267) and the header CRC
  // (268..271), making verification streaming and allocation-free.
  Sha256 hash;
  hash.update(bytes.first(236U));
  hash.update(zero_digest);
  hash.update(zero_crc);
  hash.update(bytes.subspan(272U));
  return hash.finish();
}

[[nodiscard]] DigestV3 digest_metadata_and_basis(
    std::span<const std::uint8_t> metadata_and_basis) noexcept {
  return sha256_v3(metadata_and_basis);
}

struct TilePlan final {
  std::uint32_t sequence = 0;
  std::uint32_t flags = 0;
  std::uint32_t color_x = 0;
  std::uint32_t color_y = 0;
  std::uint16_t color_width = 0;
  std::uint16_t color_height = 0;
  std::uint16_t color_coded_width = 0;
  std::uint16_t color_coded_height = 0;
  std::uint32_t audio_x = 0;
  std::uint32_t audio_y = 0;
  std::uint16_t audio_width = 0;
  std::uint16_t audio_height = 0;
  std::uint16_t audio_coded_width = 0;
  std::uint16_t audio_coded_height = 0;
  std::uint64_t color_samples = 0;
  std::uint64_t audio_samples = 0;
  std::uint64_t color_decoded_bytes = 0;
  std::uint64_t audio_decoded_bytes = 0;
  std::uint64_t payload_bytes = 0;
};

[[nodiscard]] ErrorV3 tile_plan(const PayloadPlanV3 &plan, std::uint32_t tx,
                                std::uint32_t ty, std::uint32_t sequence,
                                TilePlan &output) noexcept {
  const std::uint64_t color_x64 =
      static_cast<std::uint64_t>(tx) * plan.tile_width;
  const std::uint64_t color_y64 =
      static_cast<std::uint64_t>(ty) * plan.tile_height;
  const std::uint64_t audio_x64 = color_x64;
  const std::uint64_t audio_y64 = color_y64;
  if (color_x64 > std::numeric_limits<std::uint32_t>::max() ||
      color_y64 > std::numeric_limits<std::uint32_t>::max())
    return ErrorV3::Overflow;
  TilePlan candidate{};
  candidate.sequence = sequence;
  candidate.color_x = static_cast<std::uint32_t>(color_x64);
  candidate.color_y = static_cast<std::uint32_t>(color_y64);
  candidate.audio_x = static_cast<std::uint32_t>(audio_x64);
  candidate.audio_y = static_cast<std::uint32_t>(audio_y64);
  if (candidate.color_x < plan.color_width &&
      candidate.color_y < plan.color_height) {
    candidate.flags |= static_cast<std::uint32_t>(FlagsV3::ColorPresent);
    candidate.color_width = static_cast<std::uint16_t>(std::min<std::uint32_t>(
        plan.tile_width, plan.color_width - candidate.color_x));
    candidate.color_height = static_cast<std::uint16_t>(std::min<std::uint32_t>(
        plan.tile_height, plan.color_height - candidate.color_y));
    candidate.color_coded_width = candidate.color_width;
    candidate.color_coded_height = candidate.color_height;
  }
  if (candidate.audio_x < plan.audio_time_bins &&
      candidate.audio_y < plan.audio_frequency_bins) {
    candidate.flags |= static_cast<std::uint32_t>(FlagsV3::AudioPresent);
    candidate.audio_width = static_cast<std::uint16_t>(std::min<std::uint32_t>(
        plan.tile_width, plan.audio_time_bins - candidate.audio_x));
    candidate.audio_height = static_cast<std::uint16_t>(std::min<std::uint32_t>(
        plan.tile_height, plan.audio_frequency_bins - candidate.audio_y));
    candidate.audio_coded_width = candidate.audio_width;
    candidate.audio_coded_height = candidate.audio_height;
  }
  if (plan.topology == TopologyV3::Mobius) {
    if (candidate.color_coded_height == 1U)
      candidate.color_coded_height = 2U;
    if (candidate.audio_coded_height == 1U)
      candidate.audio_coded_height = 2U;
  }
  std::uint64_t color_pixels = 0;
  std::uint64_t audio_pixels = 0;
  if (!checked_mul(candidate.color_coded_width, candidate.color_coded_height,
                   color_pixels) ||
      !checked_mul(color_pixels, plan.color_channels, candidate.color_samples) ||
      !checked_mul(candidate.color_samples, sizeof(std::int32_t),
                   candidate.color_decoded_bytes) ||
      !checked_mul(candidate.audio_coded_width, candidate.audio_coded_height,
                   audio_pixels) ||
      !checked_mul(audio_pixels, plan.audio_channels, candidate.audio_samples) ||
      !checked_mul(candidate.audio_samples, sizeof(std::int32_t),
                   candidate.audio_decoded_bytes))
    return ErrorV3::Overflow;
  if (!checked_add(candidate.color_decoded_bytes, candidate.audio_decoded_bytes,
                   candidate.payload_bytes))
    return ErrorV3::Overflow;
  output = candidate;
  return ErrorV3::None;
}

struct HeaderFields final {
  std::uint32_t flags = 0;
  std::uint32_t color_width = 0;
  std::uint32_t color_height = 0;
  std::uint16_t color_channels = 0;
  std::uint16_t audio_channels = 0;
  std::uint16_t tile_width = 0;
  std::uint16_t tile_height = 0;
  std::uint16_t tiles_x = 0;
  std::uint16_t tiles_y = 0;
  std::uint32_t tile_count = 0;
  std::uint32_t audio_time_bins = 0;
  std::uint32_t audio_frequency_bins = 0;
  TopologyV3 topology = TopologyV3::Planar;
  mobius::OrientationV1 seam_orientation = mobius::OrientationV1::Normal;
  mobius::PhasePolicyV1 color_phase = mobius::PhasePolicyV1::Unspecified;
  mobius::PhasePolicyV1 audio_phase = mobius::PhasePolicyV1::Unspecified;
  ColorModelV3 color_model = ColorModelV3::SpectralLinear;
  TransferFunctionV3 transfer = TransferFunctionV3::Linear;
  PrimariesV3 primaries = PrimariesV3::Spectral;
  WhitePointV3 white_point = WhitePointV3::None;
  std::uint32_t color_flags = 0;
  std::uint64_t spectral_basis_family = 0;
  std::uint64_t spatial_basis = 0;
  std::uint64_t color_basis = 0;
  std::uint64_t object_layout = 0;
  std::uint32_t sample_rate = 0;
  std::uint16_t hidden_axis = 0;
  std::uint8_t object_count = 0;
  std::uint8_t rendered_voices = 0;
  std::uint8_t critical_cues = 0;
  std::uint8_t cue_count = 0;
  std::uint16_t cue_mask = 0;
  std::int32_t seam_phase = 0;
  std::uint64_t metadata_offset = 0;
  std::uint64_t metadata_bytes = 0;
  std::uint64_t basis_offset = 0;
  std::uint64_t basis_bytes = 0;
  std::uint64_t tiles_offset = 0;
  std::uint64_t tiles_bytes = 0;
  std::uint64_t index_offset = 0;
  std::uint64_t index_bytes = 0;
  std::uint64_t maximum_tile_decoded = 0;
  std::uint64_t total_decoded = 0;
  std::uint64_t total_payload = 0;
  DigestV3 semantic_digest{};
  DigestV3 stream_digest{};
};

[[nodiscard]] ErrorV3 parse_header(std::span<const std::uint8_t> input,
                                   HeaderFields &output) noexcept {
  if (input.size() < kHeaderBytes)
    return ErrorV3::Truncated;
  if (!std::equal(kMagic.begin(), kMagic.end(), input.begin()))
    return ErrorV3::InvalidMagic;
  if (get_u16(input, 4U) != kMajor || get_u16(input, 6U) != kMinor)
    return ErrorV3::UnsupportedVersion;
  if (get_u16(input, 8U) != kHeaderBytes ||
      get_u16(input, 10U) != kTileHeaderBytes ||
      get_u16(input, 12U) != kIndexHeaderBytes ||
      get_u16(input, 14U) != kIndexEntryBytes)
    return ErrorV3::UnsupportedVersion;
  if (get_u32(input, 20U) != 0U || !all_zero(input.subspan(272U, 48U)))
    return ErrorV3::NonzeroReserved;
  HeaderFields candidate{};
  candidate.flags = get_u32(input, 16U);
  if ((candidate.flags & ~kKnownFlags) != 0U ||
      (candidate.flags & static_cast<std::uint32_t>(FlagsV3::LosslessExact)) ==
          0U ||
      (candidate.flags & static_cast<std::uint32_t>(FlagsV3::ColorPresent)) ==
          0U ||
      (candidate.flags & static_cast<std::uint32_t>(FlagsV3::AudioPresent)) ==
          0U)
    return ErrorV3::InvalidMetadata;
  candidate.color_width = get_u32(input, 24U);
  candidate.color_height = get_u32(input, 28U);
  candidate.color_channels = get_u16(input, 32U);
  candidate.audio_channels = get_u16(input, 34U);
  candidate.tile_width = get_u16(input, 36U);
  candidate.tile_height = get_u16(input, 38U);
  candidate.tiles_x = get_u16(input, 40U);
  candidate.tiles_y = get_u16(input, 42U);
  candidate.tile_count = get_u32(input, 44U);
  candidate.audio_time_bins = get_u32(input, 48U);
  candidate.audio_frequency_bins = get_u32(input, 52U);
  candidate.topology = static_cast<TopologyV3>(input[56U]);
  candidate.seam_orientation = static_cast<mobius::OrientationV1>(input[57U]);
  candidate.color_phase = static_cast<mobius::PhasePolicyV1>(input[58U]);
  candidate.audio_phase = static_cast<mobius::PhasePolicyV1>(input[59U]);
  candidate.color_model = static_cast<ColorModelV3>(input[60U]);
  candidate.transfer = static_cast<TransferFunctionV3>(input[61U]);
  candidate.primaries = static_cast<PrimariesV3>(input[62U]);
  candidate.white_point = static_cast<WhitePointV3>(input[63U]);
  candidate.color_flags = get_u32(input, 64U);
  candidate.spectral_basis_family = get_u64(input, 68U);
  candidate.spatial_basis = get_u64(input, 76U);
  candidate.color_basis = get_u64(input, 84U);
  candidate.object_layout = get_u64(input, 92U);
  candidate.sample_rate = get_u32(input, 100U);
  candidate.hidden_axis = get_u16(input, 104U);
  candidate.object_count = input[106U];
  candidate.rendered_voices = input[107U];
  candidate.critical_cues = input[108U];
  candidate.cue_count = input[109U];
  candidate.cue_mask = get_u16(input, 110U);
  candidate.seam_phase = get_i32(input, 112U);
  candidate.metadata_offset = get_u64(input, 116U);
  candidate.metadata_bytes = get_u64(input, 124U);
  candidate.basis_offset = get_u64(input, 132U);
  candidate.basis_bytes = get_u64(input, 140U);
  candidate.tiles_offset = get_u64(input, 148U);
  candidate.tiles_bytes = get_u64(input, 156U);
  candidate.index_offset = get_u64(input, 164U);
  candidate.index_bytes = get_u64(input, 172U);
  candidate.maximum_tile_decoded = get_u64(input, 180U);
  candidate.total_decoded = get_u64(input, 188U);
  candidate.total_payload = get_u64(input, 196U);
  std::copy_n(input.begin() + 204, 32, candidate.semantic_digest.bytes.begin());
  std::copy_n(input.begin() + 236, 32, candidate.stream_digest.bytes.begin());
  if (get_u32(input, 268U) != crc32c_v3(input.first(268U)))
    return ErrorV3::CorruptHeader;
  output = candidate;
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 decode_metadata(std::span<const std::uint8_t> bytes,
                                      const HeaderFields &header,
                                      PayloadPlanV3 &plan) noexcept {
  if (bytes.size() != kMetadataBytes)
    return ErrorV3::InvalidMetadata;
  if (get_u16(bytes, 0U) != kMetadataVersion ||
      get_u16(bytes, 2U) != kColorMetadataBytes ||
      get_u16(bytes, 64U) != kMetadataVersion ||
      get_u16(bytes, 66U) != kAudioMetadataBytes)
    return ErrorV3::UnsupportedVersion;
  if (!all_zero(bytes.subspan(29U, 3U)) ||
      !all_zero(bytes.subspan(58U, 6U)) ||
      !all_zero(bytes.subspan(126U, 34U)))
    return ErrorV3::NonzeroReserved;
  ColorMetadataV3 color{};
  color.model = static_cast<ColorModelV3>(bytes[4U]);
  color.transfer = static_cast<TransferFunctionV3>(bytes[5U]);
  color.primaries = static_cast<PrimariesV3>(bytes[6U]);
  color.white_point = static_cast<WhitePointV3>(bytes[7U]);
  color.metadata_flags = get_u32(bytes, 8U);
  color.reference_white_q30 = get_u32(bytes, 12U);
  color.black_level_q30 = get_u32(bytes, 16U);
  color.peak_luminance_q16 = get_u32(bytes, 20U);
  color.surround_luminance_q16 = get_u32(bytes, 24U);
  color.alpha_mode = static_cast<AlphaModeV3>(bytes[28U]);
  color.basis_identity = get_u64(bytes, 32U);
  const std::uint8_t color_channels = bytes[40U];
  const std::uint8_t color_precision = bytes[41U];
  const auto color_layout =
      static_cast<transform::ComponentLayoutV1>(bytes[42U]);
  const auto color_phase = static_cast<mobius::PhasePolicyV1>(bytes[43U]);
  const std::uint32_t color_restart = get_u32(bytes, 44U);
  const std::uint64_t color_family = get_u64(bytes, 48U);
  const auto metadata_topology = static_cast<TopologyV3>(bytes[56U]);
  const auto metadata_orientation =
      static_cast<mobius::OrientationV1>(bytes[57U]);
  if (color.model != header.color_model || color.transfer != header.transfer ||
      color.primaries != header.primaries ||
      color.white_point != header.white_point ||
      color.metadata_flags != header.color_flags ||
      color.basis_identity != header.color_basis ||
      color_family != header.spectral_basis_family ||
      color_channels != header.color_channels ||
      color_phase != header.color_phase || metadata_topology != header.topology ||
      metadata_orientation != header.seam_orientation ||
      !valid_topology(header.topology) ||
      !valid_phase(header.color_phase) ||
      header.seam_orientation !=
          (header.topology == TopologyV3::Mobius
               ? mobius::OrientationV1::Reflected
               : mobius::OrientationV1::Normal))
    return ErrorV3::InvalidColorMetadata;

  AudioMetadataV3 audio{};
  audio.sample_rate_hz = get_u32(bytes, 68U);
  audio.time_bins = get_u32(bytes, 72U);
  audio.frequency_bins = get_u32(bytes, 76U);
  audio.spectral_basis_identity = get_u64(bytes, 80U);
  audio.spatial_basis_identity = get_u64(bytes, 88U);
  audio.object_layout_identity = get_u64(bytes, 96U);
  audio.object_count = bytes[104U];
  audio.rendered_voice_count = bytes[105U];
  audio.accessibility_critical_cue_count = bytes[106U];
  audio.accessibility_cue_count = bytes[107U];
  audio.hidden_axis_signature_mask = get_u16(bytes, 108U);
  audio.accessibility_cue_mask = get_u16(bytes, 110U);
  audio.phase_policy = static_cast<mobius::PhasePolicyV1>(bytes[112U]);
  const auto audio_orientation = static_cast<mobius::OrientationV1>(bytes[113U]);
  const auto audio_layout =
      static_cast<transform::ComponentLayoutV1>(bytes[114U]);
  const std::uint8_t audio_precision = bytes[115U];
  const std::uint32_t audio_restart = get_u32(bytes, 116U);
  audio.seam_phase_turn_q31 = get_i32(bytes, 120U);
  const std::uint16_t audio_channels = get_u16(bytes, 124U);
  if (audio.sample_rate_hz != header.sample_rate ||
      audio.time_bins != header.audio_time_bins ||
      audio.frequency_bins != header.audio_frequency_bins ||
      audio.spatial_basis_identity != header.spatial_basis ||
      audio.object_layout_identity != header.object_layout ||
      audio.object_count != header.object_count ||
      audio.rendered_voice_count != header.rendered_voices ||
      audio.accessibility_critical_cue_count != header.critical_cues ||
      audio.accessibility_cue_count != header.cue_count ||
      audio.hidden_axis_signature_mask != header.hidden_axis ||
      audio.accessibility_cue_mask != header.cue_mask ||
      audio.phase_policy != header.audio_phase ||
      audio.seam_phase_turn_q31 != header.seam_phase ||
      audio_orientation != header.seam_orientation ||
      audio_channels != header.audio_channels)
    return ErrorV3::InvalidAudioMetadata;

  plan.topology = header.topology;
  plan.color_width = header.color_width;
  plan.color_height = header.color_height;
  plan.color_channels = color_channels;
  plan.audio_time_bins = header.audio_time_bins;
  plan.audio_frequency_bins = header.audio_frequency_bins;
  plan.audio_channels = static_cast<std::uint8_t>(audio_channels);
  plan.tile_width = header.tile_width;
  plan.tile_height = header.tile_height;
  plan.color_component_layout = color_layout;
  plan.audio_component_layout = audio_layout;
  plan.color_signed_precision_bits = color_precision;
  plan.audio_signed_precision_bits = audio_precision;
  plan.color_restart_interval_pixels = color_restart;
  plan.audio_restart_interval_pixels = audio_restart;
  plan.color_phase_policy = color_phase;
  plan.color_metadata = color;
  plan.audio_metadata = audio;
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 decode_basis(std::span<const std::uint8_t> bytes,
                                   std::uint16_t expected_channels,
                                   mobius::SpectralBasisV1 &output) noexcept {
  if (bytes.size() < kBasisHeaderBytes || get_u16(bytes, 0U) != kBasisVersion ||
      get_u16(bytes, 2U) != kBasisHeaderBytes ||
      get_u16(bytes, 4U) != kBasisEntryBytes ||
      get_u16(bytes, 6U) != expected_channels)
    return ErrorV3::InvalidBasis;
  const std::uint64_t expected_bytes =
      kBasisHeaderBytes + static_cast<std::uint64_t>(expected_channels) *
                              kBasisEntryBytes;
  if (bytes.size() != expected_bytes)
    return ErrorV3::InvalidBasis;
  mobius::SpectralBasisV1 candidate{};
  candidate.basis_family_identity = get_u64(bytes, 8U);
  candidate.channel_count = static_cast<std::uint8_t>(expected_channels);
  for (std::size_t index = 0; index < expected_channels; ++index) {
    const auto entry = bytes.subspan(kBasisHeaderBytes + index * kBasisEntryBytes,
                                      kBasisEntryBytes);
    if (!all_zero(entry.subspan(9U, 3U)))
      return ErrorV3::NonzeroReserved;
    auto &channel = candidate.channels[index];
    channel.basis_identity = get_u64(entry, 0U);
    channel.support_unit = static_cast<mobius::SupportUnitV1>(entry[8U]);
    channel.support_minimum = get_i64(entry, 12U);
    channel.support_maximum = get_i64(entry, 20U);
    channel.normalization_q30 = get_u32(entry, 28U);
  }
  std::uint64_t work = 0;
  if (mobius::validate_spectral_basis(candidate, candidate.channel_count,
                                      work) != mobius::ErrorV1::None)
    return ErrorV3::InvalidBasis;
  output = candidate;
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 check_offsets(const HeaderFields &header,
                                    std::size_t input_bytes) noexcept {
  const auto in_size = static_cast<std::uint64_t>(input_bytes);
  const auto in_range = [in_size](std::uint64_t offset,
                                  std::uint64_t bytes) noexcept {
    std::uint64_t end = 0;
    return checked_add(offset, bytes, end) && end <= in_size;
  };
  std::uint64_t metadata_end = 0;
  std::uint64_t basis_end = 0;
  std::uint64_t tiles_end = 0;
  std::uint64_t index_end = 0;
  if (!checked_add(header.metadata_offset, header.metadata_bytes, metadata_end) ||
      !checked_add(header.basis_offset, header.basis_bytes, basis_end) ||
      !checked_add(header.tiles_offset, header.tiles_bytes, tiles_end) ||
      !checked_add(header.index_offset, header.index_bytes, index_end) ||
      header.metadata_offset != kHeaderBytes ||
      header.metadata_bytes != kMetadataBytes ||
      !in_range(header.metadata_offset, header.metadata_bytes) ||
      header.basis_offset != metadata_end || !in_range(header.basis_offset, header.basis_bytes) ||
      header.tiles_offset != basis_end || !in_range(header.tiles_offset, header.tiles_bytes) ||
      header.index_offset != tiles_end || !in_range(header.index_offset, header.index_bytes) ||
      index_end != in_size)
    return ErrorV3::InvalidIndex;
  std::uint64_t expected_basis_bytes = 0;
  if (!checked_mul(header.color_channels, kBasisEntryBytes,
                   expected_basis_bytes) ||
      !checked_add(kBasisHeaderBytes, expected_basis_bytes,
                   expected_basis_bytes) ||
      header.basis_bytes != expected_basis_bytes)
    return ErrorV3::InvalidBasis;
  std::uint64_t expected_index_bytes = 0;
  if (!checked_mul(header.tile_count, kIndexEntryBytes, expected_index_bytes) ||
      !checked_add(kIndexHeaderBytes, expected_index_bytes,
                   expected_index_bytes) ||
      header.index_bytes != expected_index_bytes)
    return ErrorV3::InvalidIndex;
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 validate_index(
    std::span<const std::uint8_t> input, const HeaderFields &header,
    std::span<TileLocatorV3> locators) noexcept {
  if (header.index_bytes < kIndexHeaderBytes ||
      locators.size() < header.tile_count)
    return ErrorV3::InvalidIndex;
  const auto index = input.subspan(static_cast<std::size_t>(header.index_offset),
                                   static_cast<std::size_t>(header.index_bytes));
  if (get_u16(index, 0U) != kIndexVersion ||
      get_u16(index, 2U) != kIndexHeaderBytes ||
      get_u16(index, 4U) != kIndexEntryBytes || get_u16(index, 6U) != 0U ||
      get_u32(index, 12U) != 0U || !all_zero(index.subspan(20U, 12U)))
    return ErrorV3::InvalidIndex;
  if (get_u32(index, 8U) != header.tile_count ||
      get_u32(index, 16U) !=
          crc32c_segments(index.first(16U), index.subspan(kIndexHeaderBytes)))
    return ErrorV3::CorruptHeader;
  std::uint64_t tiles_end = 0;
  if (!checked_add(header.tiles_offset, header.tiles_bytes, tiles_end))
    return ErrorV3::Overflow;
  std::uint64_t previous_tile_end = header.tiles_offset;
  for (std::uint32_t sequence = 0; sequence < header.tile_count; ++sequence) {
    const auto entry = index.subspan(kIndexHeaderBytes +
                                         static_cast<std::size_t>(sequence) *
                                             kIndexEntryBytes,
                                     kIndexEntryBytes);
    TileLocatorV3 locator{};
    locator.sequence = get_u32(entry, 0U);
    locator.flags = get_u32(entry, 4U);
    locator.tile_header_offset = get_u64(entry, 8U);
    locator.payload_offset = get_u64(entry, 16U);
    locator.payload_bytes = get_u64(entry, 24U);
    locator.decoded_bytes = get_u64(entry, 32U);
    std::uint64_t expected_payload_offset = 0;
    std::uint64_t payload_end = 0;
    if (!checked_add(locator.tile_header_offset, kTileHeaderBytes,
                     expected_payload_offset) ||
        !checked_add(locator.payload_offset, locator.payload_bytes, payload_end) ||
        locator.sequence != sequence ||
        (locator.flags & ~kKnownTileFlags) != 0U ||
        locator.tile_header_offset != previous_tile_end ||
        locator.payload_offset != expected_payload_offset ||
        payload_end > tiles_end || locator.decoded_bytes != locator.payload_bytes ||
        get_u64(entry, 56U) != 0U)
      return ErrorV3::InvalidIndex;
    previous_tile_end = payload_end;
    locators[sequence] = locator;
  }
  if (previous_tile_end != tiles_end)
    return ErrorV3::InvalidIndex;
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 decode_tile_header(
    std::span<const std::uint8_t> bytes, TilePlan &tile) noexcept {
  if (bytes.size() != kTileHeaderBytes)
    return ErrorV3::Truncated;
  if (get_u32(bytes, 84U) != crc32c_v3(bytes.first(84U)))
    return ErrorV3::CorruptTile;
  if (!all_zero(bytes.subspan(88U, 8U)))
    return ErrorV3::NonzeroReserved;
  TilePlan candidate{};
  candidate.sequence = get_u32(bytes, 0U);
  candidate.flags = get_u32(bytes, 4U);
  candidate.color_x = get_u32(bytes, 8U);
  candidate.color_y = get_u32(bytes, 12U);
  candidate.color_width = get_u16(bytes, 16U);
  candidate.color_height = get_u16(bytes, 18U);
  candidate.color_coded_width = get_u16(bytes, 20U);
  candidate.color_coded_height = get_u16(bytes, 22U);
  candidate.audio_x = get_u32(bytes, 24U);
  candidate.audio_y = get_u32(bytes, 28U);
  candidate.audio_width = get_u16(bytes, 32U);
  candidate.audio_height = get_u16(bytes, 34U);
  candidate.audio_coded_width = get_u16(bytes, 36U);
  candidate.audio_coded_height = get_u16(bytes, 38U);
  candidate.color_samples = get_u64(bytes, 40U);
  candidate.audio_samples = get_u64(bytes, 48U);
  candidate.color_decoded_bytes = get_u64(bytes, 56U);
  candidate.audio_decoded_bytes = get_u64(bytes, 64U);
  candidate.payload_bytes = get_u64(bytes, 72U);
  std::uint64_t expected = 0;
  if ((candidate.flags & ~kKnownTileFlags) != 0U ||
      !checked_mul(candidate.color_samples, sizeof(std::int32_t), expected) ||
      expected != candidate.color_decoded_bytes ||
      !checked_mul(candidate.audio_samples, sizeof(std::int32_t), expected) ||
      expected != candidate.audio_decoded_bytes ||
      !checked_add(candidate.color_decoded_bytes, candidate.audio_decoded_bytes,
                   expected) ||
      expected != candidate.payload_bytes)
    return ErrorV3::CorruptTile;
  tile = candidate;
  return ErrorV3::None;
}

[[nodiscard]] bool same_tile(const TilePlan &left,
                             const TilePlan &right) noexcept {
  return left.sequence == right.sequence && left.flags == right.flags &&
         left.color_x == right.color_x && left.color_y == right.color_y &&
         left.color_width == right.color_width &&
         left.color_height == right.color_height &&
         left.color_coded_width == right.color_coded_width &&
         left.color_coded_height == right.color_coded_height &&
         left.audio_x == right.audio_x && left.audio_y == right.audio_y &&
         left.audio_width == right.audio_width &&
         left.audio_height == right.audio_height &&
         left.audio_coded_width == right.audio_coded_width &&
         left.audio_coded_height == right.audio_coded_height &&
         left.color_samples == right.color_samples &&
         left.audio_samples == right.audio_samples &&
         left.color_decoded_bytes == right.color_decoded_bytes &&
         left.audio_decoded_bytes == right.audio_decoded_bytes &&
         left.payload_bytes == right.payload_bytes;
}

void encode_metadata(const PayloadPlanV3 &plan,
                     std::span<std::uint8_t> bytes) noexcept {
  std::fill(bytes.begin(), bytes.end(), 0U);
  put_u16(bytes, 0U, kMetadataVersion);
  put_u16(bytes, 2U, kColorMetadataBytes);
  bytes[4U] = static_cast<std::uint8_t>(plan.color_metadata.model);
  bytes[5U] = static_cast<std::uint8_t>(plan.color_metadata.transfer);
  bytes[6U] = static_cast<std::uint8_t>(plan.color_metadata.primaries);
  bytes[7U] = static_cast<std::uint8_t>(plan.color_metadata.white_point);
  put_u32(bytes, 8U, plan.color_metadata.metadata_flags);
  put_u32(bytes, 12U, plan.color_metadata.reference_white_q30);
  put_u32(bytes, 16U, plan.color_metadata.black_level_q30);
  put_u32(bytes, 20U, plan.color_metadata.peak_luminance_q16);
  put_u32(bytes, 24U, plan.color_metadata.surround_luminance_q16);
  bytes[28U] = static_cast<std::uint8_t>(plan.color_metadata.alpha_mode);
  put_u64(bytes, 32U, plan.color_metadata.basis_identity);
  bytes[40U] = plan.color_channels;
  bytes[41U] = plan.color_signed_precision_bits;
  bytes[42U] = static_cast<std::uint8_t>(plan.color_component_layout);
  bytes[43U] = static_cast<std::uint8_t>(plan.color_phase_policy);
  put_u32(bytes, 44U, plan.color_restart_interval_pixels);
  put_u64(bytes, 48U, plan.color_basis.basis_family_identity);
  bytes[56U] = static_cast<std::uint8_t>(plan.topology);
  bytes[57U] = static_cast<std::uint8_t>(
      plan.topology == TopologyV3::Mobius ? mobius::OrientationV1::Reflected
                                          : mobius::OrientationV1::Normal);
  put_u16(bytes, 64U, kMetadataVersion);
  put_u16(bytes, 66U, kAudioMetadataBytes);
  put_u32(bytes, 68U, plan.audio_metadata.sample_rate_hz);
  put_u32(bytes, 72U, plan.audio_time_bins);
  put_u32(bytes, 76U, plan.audio_frequency_bins);
  put_u64(bytes, 80U, plan.audio_metadata.spectral_basis_identity);
  put_u64(bytes, 88U, plan.audio_metadata.spatial_basis_identity);
  put_u64(bytes, 96U, plan.audio_metadata.object_layout_identity);
  bytes[104U] = plan.audio_metadata.object_count;
  bytes[105U] = plan.audio_metadata.rendered_voice_count;
  bytes[106U] = plan.audio_metadata.accessibility_critical_cue_count;
  bytes[107U] = plan.audio_metadata.accessibility_cue_count;
  put_u16(bytes, 108U, plan.audio_metadata.hidden_axis_signature_mask);
  put_u16(bytes, 110U, plan.audio_metadata.accessibility_cue_mask);
  bytes[112U] = static_cast<std::uint8_t>(plan.audio_metadata.phase_policy);
  bytes[113U] = static_cast<std::uint8_t>(
      plan.topology == TopologyV3::Mobius ? mobius::OrientationV1::Reflected
                                          : mobius::OrientationV1::Normal);
  bytes[114U] = static_cast<std::uint8_t>(plan.audio_component_layout);
  bytes[115U] = plan.audio_signed_precision_bits;
  put_u32(bytes, 116U, plan.audio_restart_interval_pixels);
  put_i32(bytes, 120U, plan.audio_metadata.seam_phase_turn_q31);
  put_u16(bytes, 124U, plan.audio_channels);
}

void encode_basis(const mobius::SpectralBasisV1 &basis,
                  std::span<std::uint8_t> bytes) noexcept {
  std::fill(bytes.begin(), bytes.end(), 0U);
  put_u16(bytes, 0U, kBasisVersion);
  put_u16(bytes, 2U, kBasisHeaderBytes);
  put_u16(bytes, 4U, kBasisEntryBytes);
  put_u16(bytes, 6U, basis.channel_count);
  put_u64(bytes, 8U, basis.basis_family_identity);
  for (std::size_t index = 0; index < basis.channel_count; ++index) {
    const auto &channel = basis.channels[index];
    auto entry = bytes.subspan(kBasisHeaderBytes + index * kBasisEntryBytes,
                               kBasisEntryBytes);
    put_u64(entry, 0U, channel.basis_identity);
    entry[8U] = static_cast<std::uint8_t>(channel.support_unit);
    put_i64(entry, 12U, channel.support_minimum);
    put_i64(entry, 20U, channel.support_maximum);
    put_u32(entry, 28U, channel.normalization_q30);
  }
}

void encode_header(const PayloadPlanV3 &plan, const LayoutReceiptV3 &layout,
                   std::uint64_t metadata_offset, std::uint64_t basis_offset,
                   std::uint64_t tiles_offset, std::uint64_t index_offset,
                   std::span<std::uint8_t> bytes) noexcept {
  std::fill(bytes.begin(), bytes.end(), 0U);
  std::copy(kMagic.begin(), kMagic.end(), bytes.begin());
  put_u16(bytes, 4U, kMajor);
  put_u16(bytes, 6U, kMinor);
  put_u16(bytes, 8U, kHeaderBytes);
  put_u16(bytes, 10U, kTileHeaderBytes);
  put_u16(bytes, 12U, kIndexHeaderBytes);
  put_u16(bytes, 14U, kIndexEntryBytes);
  std::uint32_t flags = static_cast<std::uint32_t>(FlagsV3::ColorPresent) |
                        static_cast<std::uint32_t>(FlagsV3::AudioPresent) |
                        static_cast<std::uint32_t>(FlagsV3::LosslessExact);
  if (plan.color_component_layout == transform::ComponentLayoutV1::ComplexInterleaved)
    flags |= static_cast<std::uint32_t>(FlagsV3::ColorComplex);
  if (plan.audio_component_layout == transform::ComponentLayoutV1::ComplexInterleaved)
    flags |= static_cast<std::uint32_t>(FlagsV3::AudioComplex);
  put_u32(bytes, 16U, flags);
  put_u32(bytes, 24U, plan.color_width);
  put_u32(bytes, 28U, plan.color_height);
  put_u16(bytes, 32U, plan.color_channels);
  put_u16(bytes, 34U, plan.audio_channels);
  put_u16(bytes, 36U, plan.tile_width);
  put_u16(bytes, 38U, plan.tile_height);
  put_u16(bytes, 40U, layout.tiles_x);
  put_u16(bytes, 42U, layout.tiles_y);
  put_u32(bytes, 44U, layout.tile_count);
  put_u32(bytes, 48U, plan.audio_time_bins);
  put_u32(bytes, 52U, plan.audio_frequency_bins);
  bytes[56U] = static_cast<std::uint8_t>(plan.topology);
  bytes[57U] = static_cast<std::uint8_t>(
      plan.topology == TopologyV3::Mobius ? mobius::OrientationV1::Reflected
                                          : mobius::OrientationV1::Normal);
  bytes[58U] = static_cast<std::uint8_t>(plan.color_phase_policy);
  bytes[59U] = static_cast<std::uint8_t>(plan.audio_metadata.phase_policy);
  bytes[60U] = static_cast<std::uint8_t>(plan.color_metadata.model);
  bytes[61U] = static_cast<std::uint8_t>(plan.color_metadata.transfer);
  bytes[62U] = static_cast<std::uint8_t>(plan.color_metadata.primaries);
  bytes[63U] = static_cast<std::uint8_t>(plan.color_metadata.white_point);
  put_u32(bytes, 64U, plan.color_metadata.metadata_flags);
  put_u64(bytes, 68U, plan.color_basis.basis_family_identity);
  put_u64(bytes, 76U, plan.audio_metadata.spatial_basis_identity);
  put_u64(bytes, 84U, plan.color_metadata.basis_identity);
  put_u64(bytes, 92U, plan.audio_metadata.object_layout_identity);
  put_u32(bytes, 100U, plan.audio_metadata.sample_rate_hz);
  put_u16(bytes, 104U, plan.audio_metadata.hidden_axis_signature_mask);
  bytes[106U] = plan.audio_metadata.object_count;
  bytes[107U] = plan.audio_metadata.rendered_voice_count;
  bytes[108U] = plan.audio_metadata.accessibility_critical_cue_count;
  bytes[109U] = plan.audio_metadata.accessibility_cue_count;
  put_u16(bytes, 110U, plan.audio_metadata.accessibility_cue_mask);
  put_i32(bytes, 112U, plan.audio_metadata.seam_phase_turn_q31);
  put_u64(bytes, 116U, metadata_offset);
  put_u64(bytes, 124U, kMetadataBytes);
  put_u64(bytes, 132U, basis_offset);
  put_u64(bytes, 140U, layout.basis_bytes);
  put_u64(bytes, 148U, tiles_offset);
  put_u64(bytes, 156U, index_offset - tiles_offset);
  put_u64(bytes, 164U, index_offset);
  put_u64(bytes, 172U, layout.stream_bytes - index_offset);
  put_u64(bytes, 180U, layout.maximum_tile_decoded_bytes);
  put_u64(bytes, 188U, layout.total_decoded_bytes);
  put_u64(bytes, 196U, layout.total_payload_bytes);
  // Digests and header CRC are filled after all tile/index bytes are written.
}

void encode_tile_header(const TilePlan &tile, std::uint32_t payload_crc,
                        std::span<std::uint8_t> bytes) noexcept {
  std::fill(bytes.begin(), bytes.end(), 0U);
  put_u32(bytes, 0U, tile.sequence);
  put_u32(bytes, 4U, tile.flags);
  put_u32(bytes, 8U, tile.color_x);
  put_u32(bytes, 12U, tile.color_y);
  put_u16(bytes, 16U, tile.color_width);
  put_u16(bytes, 18U, tile.color_height);
  put_u16(bytes, 20U, tile.color_coded_width);
  put_u16(bytes, 22U, tile.color_coded_height);
  put_u32(bytes, 24U, tile.audio_x);
  put_u32(bytes, 28U, tile.audio_y);
  put_u16(bytes, 32U, tile.audio_width);
  put_u16(bytes, 34U, tile.audio_height);
  put_u16(bytes, 36U, tile.audio_coded_width);
  put_u16(bytes, 38U, tile.audio_coded_height);
  put_u64(bytes, 40U, tile.color_samples);
  put_u64(bytes, 48U, tile.audio_samples);
  put_u64(bytes, 56U, tile.color_decoded_bytes);
  put_u64(bytes, 64U, tile.audio_decoded_bytes);
  put_u64(bytes, 72U, tile.payload_bytes);
  put_u32(bytes, 80U, payload_crc);
  put_u32(bytes, 84U, crc32c_v3(bytes.first(84U)));
}

void encode_index_entry(const TilePlan &tile, std::uint64_t tile_offset,
                        std::uint64_t payload_offset,
                        std::span<std::uint8_t> bytes) noexcept {
  std::fill(bytes.begin(), bytes.end(), 0U);
  put_u32(bytes, 0U, tile.sequence);
  put_u32(bytes, 4U, tile.flags);
  put_u64(bytes, 8U, tile_offset);
  put_u64(bytes, 16U, payload_offset);
  put_u64(bytes, 24U, tile.payload_bytes);
  put_u64(bytes, 32U, tile.payload_bytes);
  put_u32(bytes, 40U, tile.color_x);
  put_u32(bytes, 44U, tile.color_y);
  put_u32(bytes, 48U, tile.audio_x);
  put_u32(bytes, 52U, tile.audio_y);
}

void make_transform_plan(const PayloadPlanV3 &plan, bool audio,
                         std::uint16_t width, std::uint16_t height,
                         transform::PlanV1 &output) noexcept {
  output.topology = static_cast<mobius::TopologyV1>(plan.topology);
  output.width = width;
  output.height = height;
  output.channels = audio ? plan.audio_channels : plan.color_channels;
  output.signed_precision_bits =
      audio ? plan.audio_signed_precision_bits : plan.color_signed_precision_bits;
  output.component_layout =
      audio ? plan.audio_component_layout : plan.color_component_layout;
  output.phase_policy =
      audio ? plan.audio_metadata.phase_policy : plan.color_phase_policy;
  output.quantization_mode = transform::QuantizationModeV1::LosslessExact;
  output.quantization_step = 1;
  output.declared_maximum_absolute_error = 0;
  output.restart_interval_pixels =
      audio ? plan.audio_restart_interval_pixels
            : plan.color_restart_interval_pixels;
}

[[nodiscard]] ErrorV3 map_transform_error(transform::ErrorV1 error) noexcept {
  using T = transform::ErrorV1;
  switch (error) {
  case T::None:
    return ErrorV3::None;
  case T::Cancelled:
    return ErrorV3::Cancelled;
  case T::DeadlineExceeded:
    return ErrorV3::DeadlineExceeded;
  case T::InvalidExtent:
    return ErrorV3::InvalidExtent;
  case T::InvalidChannelCount:
    return ErrorV3::InvalidMetadata;
  case T::LimitExceeded:
    return ErrorV3::LimitExceeded;
  case T::InvalidBuffer:
  case T::AliasedBuffer:
    return ErrorV3::InvalidBuffer;
  case T::InvalidSample:
  case T::InvalidCoefficient:
    return ErrorV3::CorruptTile;
  default:
    return ErrorV3::InvalidMetadata;
  }
}

[[nodiscard]] ErrorV3 gather_plane(
    std::span<const std::int32_t> source, std::uint32_t source_width,
    std::uint32_t source_height, std::uint8_t channels, std::uint32_t x,
    std::uint32_t y, std::uint16_t actual_width, std::uint16_t actual_height,
    std::uint16_t coded_width, std::uint16_t coded_height,
    std::span<std::int32_t> destination) noexcept {
  std::uint64_t sample_count = 0;
  if (!checked_mul(coded_width, coded_height, sample_count) ||
      !checked_mul(sample_count, channels, sample_count) ||
      destination.size() < sample_count || x > source_width || y > source_height ||
      actual_width > source_width - x || actual_height > source_height - y)
    return ErrorV3::InvalidBuffer;
  std::fill(destination.begin(),
            destination.begin() + static_cast<std::ptrdiff_t>(sample_count),
            0);
  for (std::uint32_t row = 0; row < actual_height; ++row) {
    const auto source_row = static_cast<std::uint64_t>(y + row) * source_width;
    const auto destination_row = static_cast<std::uint64_t>(row) * coded_width;
    for (std::uint32_t column = 0; column < actual_width; ++column) {
      const auto source_base = (source_row + x + column) * channels;
      const auto destination_base = (destination_row + column) * channels;
      for (std::uint8_t channel = 0; channel < channels; ++channel)
        destination[static_cast<std::size_t>(destination_base + channel)] =
            source[static_cast<std::size_t>(source_base + channel)];
    }
  }
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 transform_encode_plane(
    const PayloadPlanV3 &plan, bool audio, const TilePlan &tile,
    std::span<const std::int32_t> source, std::span<std::int32_t> tile_input,
    std::span<std::int32_t> tile_coefficients,
    std::span<std::int32_t> transform_scratch,
    std::span<std::uint8_t> payload, std::size_t &payload_at,
    const ExecutionControlV3 &control) noexcept {
  const bool present =
      (tile.flags & static_cast<std::uint32_t>(audio ? FlagsV3::AudioPresent
                                                     : FlagsV3::ColorPresent)) !=
      0U;
  if (!present)
    return ErrorV3::None;
  const auto width = audio ? tile.audio_width : tile.color_width;
  const auto height = audio ? tile.audio_height : tile.color_height;
  const auto coded_width = audio ? tile.audio_coded_width : tile.color_coded_width;
  const auto coded_height =
      audio ? tile.audio_coded_height : tile.color_coded_height;
  const auto x = audio ? tile.audio_x : tile.color_x;
  const auto y = audio ? tile.audio_y : tile.color_y;
  const auto source_width = audio ? plan.audio_time_bins : plan.color_width;
  const auto source_height = audio ? plan.audio_frequency_bins : plan.color_height;
  const auto channels = audio ? plan.audio_channels : plan.color_channels;
  const auto samples = audio ? tile.audio_samples : tile.color_samples;
  if (gather_plane(source, source_width, source_height, channels, x, y, width,
                   height, coded_width, coded_height, tile_input) !=
      ErrorV3::None)
    return ErrorV3::InvalidBuffer;
  transform::PlanV1 transform_plan{};
  make_transform_plan(plan, audio, coded_width, coded_height, transform_plan);
  transform::ReceiptV1 transform_receipt{};
  const auto error = transform::encode_lossless_v1(
      transform_plan, {},
      std::span<const std::int32_t>(tile_input.data(),
                                    static_cast<std::size_t>(samples)),
      std::span<std::int32_t>(tile_coefficients.data(),
                              static_cast<std::size_t>(samples)),
      std::span<std::int32_t>(transform_scratch.data(),
                              static_cast<std::size_t>(samples)),
      control.topology_control == nullptr ? mobius::ExecutionControlV1{}
                                           : *control.topology_control,
      transform_receipt);
  const ErrorV3 mapped = map_transform_error(error);
  if (mapped != ErrorV3::None)
    return mapped;
  if (payload_at > payload.size() ||
      samples > (payload.size() - payload_at) / sizeof(std::int32_t))
    return ErrorV3::InvalidBuffer;
  for (std::size_t index = 0; index < samples; ++index) {
    put_u32(payload, payload_at,
            static_cast<std::uint32_t>(tile_coefficients[index]));
    payload_at += sizeof(std::int32_t);
  }
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 scatter_plane(
    std::span<const std::int32_t> tile_samples, std::uint32_t destination_width,
    std::uint32_t destination_height, std::uint8_t channels, std::uint32_t x,
    std::uint32_t y, std::uint16_t actual_width, std::uint16_t actual_height,
    std::uint16_t coded_width, std::uint16_t coded_height,
    std::span<std::int32_t> destination) noexcept {
  std::uint64_t coded_count = 0;
  if (!checked_mul(coded_width, coded_height, coded_count) ||
      !checked_mul(coded_count, channels, coded_count) ||
      tile_samples.size() < coded_count || x > destination_width ||
      y > destination_height || actual_width > destination_width - x ||
      actual_height > destination_height - y)
    return ErrorV3::InvalidBuffer;
  for (std::uint32_t row = 0; row < actual_height; ++row) {
    const auto destination_row = static_cast<std::uint64_t>(y + row) *
                                 destination_width;
    const auto source_row = static_cast<std::uint64_t>(row) * coded_width;
    for (std::uint32_t column = 0; column < actual_width; ++column) {
      const auto source_base = (source_row + column) * channels;
      const auto destination_base = (destination_row + x + column) * channels;
      for (std::uint8_t channel = 0; channel < channels; ++channel)
        destination[static_cast<std::size_t>(destination_base + channel)] =
            tile_samples[static_cast<std::size_t>(source_base + channel)];
    }
  }
  return ErrorV3::None;
}

[[nodiscard]] ErrorV3 transform_decode_plane(
    const PayloadPlanV3 &plan, bool audio, const TilePlan &tile,
    std::span<const std::uint8_t> payload, std::size_t &payload_at,
    std::span<std::int32_t> tile_coefficients, std::span<std::int32_t> tile_output,
    std::span<std::int32_t> transform_scratch,
    std::span<std::int32_t> destination, const ExecutionControlV3 &control) noexcept {
  const bool present =
      (tile.flags & static_cast<std::uint32_t>(audio ? FlagsV3::AudioPresent
                                                     : FlagsV3::ColorPresent)) !=
      0U;
  if (!present)
    return ErrorV3::None;
  const auto coded_width = audio ? tile.audio_coded_width : tile.color_coded_width;
  const auto coded_height =
      audio ? tile.audio_coded_height : tile.color_coded_height;
  const auto samples = audio ? tile.audio_samples : tile.color_samples;
  if (payload_at > payload.size() ||
      samples > (payload.size() - payload_at) / sizeof(std::int32_t))
    return ErrorV3::CorruptTile;
  for (std::size_t index = 0; index < samples; ++index) {
    tile_coefficients[index] = get_i32(payload, payload_at);
    payload_at += sizeof(std::int32_t);
  }
  transform::PlanV1 transform_plan{};
  make_transform_plan(plan, audio, coded_width, coded_height, transform_plan);
  transform::ReceiptV1 transform_receipt{};
  const auto error = transform::decode_lossless_v1(
      transform_plan, {},
      std::span<const std::int32_t>(tile_coefficients.data(),
                                    static_cast<std::size_t>(samples)),
      std::span<std::int32_t>(tile_output.data(),
                              static_cast<std::size_t>(samples)),
      std::span<std::int32_t>(transform_scratch.data(),
                              static_cast<std::size_t>(samples)),
      control.topology_control == nullptr ? mobius::ExecutionControlV1{}
                                           : *control.topology_control,
      transform_receipt);
  const ErrorV3 mapped = map_transform_error(error);
  if (mapped != ErrorV3::None)
    return mapped;
  const auto width = audio ? tile.audio_width : tile.color_width;
  const auto height = audio ? tile.audio_height : tile.color_height;
  const auto x = audio ? tile.audio_x : tile.color_x;
  const auto y = audio ? tile.audio_y : tile.color_y;
  const auto destination_width = audio ? plan.audio_time_bins : plan.color_width;
  const auto destination_height =
      audio ? plan.audio_frequency_bins : plan.color_height;
  const auto channels = audio ? plan.audio_channels : plan.color_channels;
  return scatter_plane(tile_output, destination_width, destination_height,
                       channels, x, y, width, height, coded_width, coded_height,
                       destination);
}

} // namespace

std::uint32_t crc32c_v3(std::span<const std::uint8_t> bytes) noexcept {
  return ~crc32c_update(UINT32_C(0xffffffff), bytes);
}

DigestV3 sha256_v3(std::span<const std::uint8_t> bytes) noexcept {
  Sha256 hash;
  hash.update(bytes);
  return hash.finish();
}

ErrorV3 validate_plan(const PayloadPlanV3 &plan, const LimitsV3 &limits,
                      LayoutReceiptV3 &receipt) noexcept {
  if (!valid_topology(plan.topology))
    return ErrorV3::InvalidTopology;
  if (plan.color_width == 0U || plan.color_height == 0U ||
      plan.audio_time_bins == 0U || plan.audio_frequency_bins == 0U ||
      plan.color_width > kMaximumWidth || plan.color_height > kMaximumHeight ||
      plan.color_width > limits.maximum_width ||
      plan.color_height > limits.maximum_height ||
      plan.audio_time_bins > kMaximumAudioBins ||
      plan.audio_frequency_bins > kMaximumAudioBins ||
      plan.audio_time_bins > limits.maximum_audio_bins ||
      plan.audio_frequency_bins > limits.maximum_audio_bins ||
      (plan.topology == TopologyV3::Mobius &&
       (plan.color_height < 2U || plan.audio_frequency_bins < 2U)))
    return ErrorV3::InvalidExtent;
  if (plan.color_channels == 0U || plan.audio_channels == 0U ||
      plan.color_channels > kMaximumChannels ||
      plan.audio_channels > kMaximumChannels ||
      plan.color_channels > limits.maximum_channels ||
      plan.audio_channels > limits.maximum_channels ||
      plan.color_basis.channel_count != plan.color_channels ||
      plan.audio_metadata.time_bins != plan.audio_time_bins ||
      plan.audio_metadata.frequency_bins != plan.audio_frequency_bins)
    return ErrorV3::InvalidMetadata;
  if (plan.tile_width == 0U || plan.tile_height == 0U ||
      plan.tile_width > kMaximumWidth || plan.tile_height > kMaximumHeight)
    return ErrorV3::InvalidTileGeometry;
  if (!valid_layout(plan.color_component_layout) ||
      !valid_layout(plan.audio_component_layout) ||
      (plan.color_component_layout == transform::ComponentLayoutV1::ComplexInterleaved &&
       (plan.color_channels & 1U) != 0U) ||
      (plan.audio_component_layout == transform::ComponentLayoutV1::ComplexInterleaved &&
       (plan.audio_channels & 1U) != 0U))
    return ErrorV3::InvalidMetadata;
  if (plan.color_signed_precision_bits < 2U ||
      plan.color_signed_precision_bits > 29U ||
      plan.audio_signed_precision_bits < 2U ||
      plan.audio_signed_precision_bits > 29U ||
      plan.color_restart_interval_pixels == 0U ||
      plan.audio_restart_interval_pixels == 0U)
    return ErrorV3::InvalidMetadata;
  if (!valid_phase(plan.color_phase_policy) ||
      !valid_phase(plan.audio_metadata.phase_policy))
    return ErrorV3::InvalidPhasePolicy;
  if (plan.topology == TopologyV3::Planar &&
      (plan.color_phase_policy == mobius::PhasePolicyV1::ConjugateOnTwist ||
       plan.audio_metadata.phase_policy == mobius::PhasePolicyV1::ConjugateOnTwist ||
       plan.audio_metadata.seam_phase_turn_q31 != 0))
    return ErrorV3::InvalidPhasePolicy;
  if (plan.topology == TopologyV3::Mobius &&
      plan.audio_metadata.seam_phase_turn_q31 != 0)
    return ErrorV3::InvalidPhasePolicy;
  if ((plan.color_phase_policy == mobius::PhasePolicyV1::ConjugateOnTwist &&
       plan.color_component_layout != transform::ComponentLayoutV1::ComplexInterleaved) ||
      (plan.audio_metadata.phase_policy == mobius::PhasePolicyV1::ConjugateOnTwist &&
       plan.audio_component_layout != transform::ComponentLayoutV1::ComplexInterleaved))
    return ErrorV3::InvalidPhasePolicy;
  if (!valid_color_model(plan.color_metadata.model) ||
      !valid_transfer(plan.color_metadata.transfer) ||
      !valid_primaries(plan.color_metadata.primaries) ||
      !valid_white(plan.color_metadata.white_point) ||
      !valid_alpha(plan.color_metadata.alpha_mode) ||
      plan.color_metadata.basis_identity == 0U ||
      plan.color_metadata.reference_white_q30 == 0U ||
      plan.color_metadata.peak_luminance_q16 == 0U ||
      plan.color_metadata.black_level_q30 >
          plan.color_metadata.reference_white_q30 ||
      plan.color_basis.basis_family_identity == 0U ||
      plan.audio_metadata.sample_rate_hz < 8'000U ||
      plan.audio_metadata.sample_rate_hz > 384'000U ||
      plan.audio_metadata.spectral_basis_identity == 0U ||
      plan.audio_metadata.spatial_basis_identity == 0U ||
      plan.audio_metadata.object_layout_identity == 0U ||
      plan.audio_metadata.object_count > 8U ||
      plan.audio_metadata.rendered_voice_count > 32U ||
      plan.audio_metadata.accessibility_critical_cue_count >
          plan.audio_metadata.accessibility_cue_count ||
      plan.audio_metadata.accessibility_cue_count > kMaximumAccessibilityCues ||
      (plan.audio_metadata.accessibility_cue_mask & 0xff00U) != 0U ||
      (plan.audio_metadata.hidden_axis_signature_mask & 0xf000U) != 0U)
    return ErrorV3::InvalidAudioMetadata;
  if (plan.color_metadata.model == ColorModelV3::SpectralLinear &&
      (plan.color_metadata.transfer != TransferFunctionV3::Linear ||
       plan.color_metadata.primaries != PrimariesV3::Spectral))
    return ErrorV3::InvalidColorMetadata;
  if (plan.color_metadata.model == ColorModelV3::RgbSrgb &&
      (plan.color_metadata.transfer != TransferFunctionV3::Srgb ||
       plan.color_metadata.primaries != PrimariesV3::Rec709))
    return ErrorV3::InvalidColorMetadata;
  std::uint64_t basis_work = 0;
  if (mobius::validate_spectral_basis(plan.color_basis, plan.color_channels,
                                      basis_work) != mobius::ErrorV1::None)
    return ErrorV3::InvalidBasis;
  const std::uint32_t tiles_x =
      std::max((plan.color_width - 1U) / plan.tile_width + 1U,
               (plan.audio_time_bins - 1U) / plan.tile_width + 1U);
  const std::uint32_t tiles_y =
      std::max((plan.color_height - 1U) / plan.tile_height + 1U,
               (plan.audio_frequency_bins - 1U) / plan.tile_height + 1U);
  const std::uint64_t tile_count = static_cast<std::uint64_t>(tiles_x) * tiles_y;
  if (tiles_x == 0U || tiles_y == 0U || tile_count > kMaximumTiles ||
      tile_count > limits.maximum_tiles || tiles_x > UINT16_MAX ||
      tiles_y > UINT16_MAX)
    return ErrorV3::LimitExceeded;
  std::uint64_t basis_bytes = 0;
  if (!checked_mul(plan.color_channels, kBasisEntryBytes, basis_bytes) ||
      !checked_add(kBasisHeaderBytes, basis_bytes, basis_bytes))
    return ErrorV3::Overflow;
  std::uint64_t total_payload = 0;
  std::uint64_t total_decoded = 0;
  std::uint64_t maximum_tile = 0;
  for (std::uint32_t sequence = 0; sequence < tile_count; ++sequence) {
    TilePlan tile{};
    const ErrorV3 error = tile_plan(plan, sequence % tiles_x, sequence / tiles_x,
                                    sequence, tile);
    if (error != ErrorV3::None)
      return error;
    if (tile.payload_bytes > kMaximumTileDecodedBytes ||
        tile.payload_bytes > limits.maximum_tile_decoded_bytes)
      return ErrorV3::LimitExceeded;
    if (!checked_add(total_payload, tile.payload_bytes, total_payload) ||
        !checked_add(total_decoded, tile.payload_bytes, total_decoded))
      return ErrorV3::Overflow;
    maximum_tile = std::max(maximum_tile, tile.payload_bytes);
  }
  if (total_decoded > kMaximumDecodedBytes ||
      total_decoded > limits.maximum_decoded_bytes)
    return ErrorV3::LimitExceeded;
  std::uint64_t tiles_bytes = 0;
  std::uint64_t index_bytes = 0;
  if (!checked_mul(tile_count, kTileHeaderBytes, tiles_bytes) ||
      !checked_add(tiles_bytes, total_payload, tiles_bytes) ||
      !checked_mul(tile_count, kIndexEntryBytes, index_bytes) ||
      !checked_add(index_bytes, kIndexHeaderBytes, index_bytes))
    return ErrorV3::Overflow;
  std::uint64_t stream_bytes = kHeaderBytes;
  if (!checked_add(stream_bytes, kMetadataBytes, stream_bytes) ||
      !checked_add(stream_bytes, basis_bytes, stream_bytes) ||
      !checked_add(stream_bytes, tiles_bytes, stream_bytes) ||
      !checked_add(stream_bytes, index_bytes, stream_bytes))
    return ErrorV3::Overflow;
  if (stream_bytes > kMaximumStreamBytes ||
      stream_bytes > limits.maximum_stream_bytes)
    return ErrorV3::LimitExceeded;
  std::uint64_t required_samples = maximum_tile / sizeof(std::int32_t);
  if (!checked_mul(required_samples, 3U, required_samples))
    return ErrorV3::Overflow;
  std::uint64_t required_workspace = 0;
  if (!checked_mul(required_samples, sizeof(std::int32_t), required_workspace) ||
      required_workspace > kMaximumWorkspaceBytes ||
      required_workspace > limits.maximum_workspace_bytes)
    return ErrorV3::LimitExceeded;
  LayoutReceiptV3 candidate{};
  candidate.tiles_x = tiles_x;
  candidate.tiles_y = tiles_y;
  candidate.tile_count = static_cast<std::uint32_t>(tile_count);
  candidate.metadata_bytes = kMetadataBytes;
  candidate.basis_bytes = basis_bytes;
  candidate.stream_bytes = stream_bytes;
  candidate.total_payload_bytes = total_payload;
  candidate.total_decoded_bytes = total_decoded;
  candidate.maximum_tile_decoded_bytes = maximum_tile;
  candidate.required_workspace_bytes = required_workspace;
  candidate.work_units = total_decoded / sizeof(std::int32_t) +
                         basis_work + tile_count * 4U;
  receipt = candidate;
  return ErrorV3::None;
}

ResultV3 encode_v3(
    const PayloadPlanV3 &plan, const LimitsV3 &limits,
    std::span<const std::int32_t> color_samples,
    std::span<const std::int32_t> audio_samples, std::span<std::uint8_t> output,
    std::span<std::uint8_t> staging, std::span<std::int32_t> workspace,
    const ExecutionControlV3 &control, ReceiptV3 &receipt) noexcept {
  LayoutReceiptV3 layout{};
  const ErrorV3 layout_error = validate_plan(plan, limits, layout);
  if (layout_error != ErrorV3::None)
    return make_result(layout_error, "payload plan is invalid");
  std::uint64_t color_count = 0;
  std::uint64_t audio_count = 0;
  if (!checked_mul(plan.color_width, plan.color_height, color_count) ||
      !checked_mul(color_count, plan.color_channels, color_count) ||
      !checked_mul(plan.audio_time_bins, plan.audio_frequency_bins, audio_count) ||
      !checked_mul(audio_count, plan.audio_channels, audio_count) ||
      color_count > std::numeric_limits<std::size_t>::max() ||
      audio_count > std::numeric_limits<std::size_t>::max() ||
      color_samples.size() != color_count || audio_samples.size() != audio_count)
    return make_result(ErrorV3::InvalidBuffer, "source plane extent mismatch");
  if (output.size() < layout.stream_bytes || staging.size() < layout.stream_bytes ||
      workspace.size_bytes() < layout.required_workspace_bytes)
    return make_result(ErrorV3::WorkspaceTooSmall, "caller staging/workspace is too small");
  if (ranges_overlap(output, staging) || ranges_overlap(output, workspace) ||
      ranges_overlap(staging, workspace) || ranges_overlap(color_samples, workspace) ||
      ranges_overlap(audio_samples, workspace))
    return make_result(ErrorV3::AliasedBuffer, "payload buffers overlap");
  ErrorV3 stop_error = ErrorV3::None;
  if (stopped(control, stop_error))
    return make_result(stop_error, "payload encode stopped");
  std::fill(staging.begin(),
            staging.begin() + static_cast<std::ptrdiff_t>(layout.stream_bytes), 0U);
  const std::uint64_t metadata_offset = kHeaderBytes;
  const std::uint64_t basis_offset = metadata_offset + kMetadataBytes;
  const std::uint64_t tiles_offset = basis_offset + layout.basis_bytes;
  const std::uint64_t index_offset = layout.stream_bytes -
                                      (kIndexHeaderBytes +
                                       static_cast<std::uint64_t>(layout.tile_count) *
                                           kIndexEntryBytes);
  encode_header(plan, layout, metadata_offset, basis_offset, tiles_offset,
                index_offset, staging.first(kHeaderBytes));
  encode_metadata(plan, staging.subspan(metadata_offset, kMetadataBytes));
  encode_basis(plan.color_basis,
               staging.subspan(basis_offset, layout.basis_bytes));
  const std::size_t max_samples = static_cast<std::size_t>(
      layout.maximum_tile_decoded_bytes / sizeof(std::int32_t));
  auto tile_input = workspace.first(max_samples);
  auto tile_coefficients = workspace.subspan(max_samples, max_samples);
  auto transform_scratch = workspace.subspan(max_samples * 2U, max_samples);
  std::array<std::uint64_t, kMaximumTiles> tile_offsets{};
  std::uint64_t tile_offset = tiles_offset;
  std::uint64_t cancellation_polls = 0;
  for (std::uint32_t sequence = 0; sequence < layout.tile_count; ++sequence) {
    ++cancellation_polls;
    if (stopped(control, stop_error))
      return make_result(stop_error, "payload encode cancelled");
    TilePlan tile{};
    const ErrorV3 tile_error =
        tile_plan(plan, sequence % layout.tiles_x, sequence / layout.tiles_x,
                  sequence, tile);
    if (tile_error != ErrorV3::None)
      return make_result(tile_error, "tile geometry is invalid");
    if (tile_offset + kTileHeaderBytes + tile.payload_bytes > index_offset)
      return make_result(ErrorV3::Overflow, "tile region exceeds stream");
    tile_offsets[sequence] = tile_offset;
    auto payload = staging.subspan(static_cast<std::size_t>(tile_offset +
                                                             kTileHeaderBytes),
                                   static_cast<std::size_t>(tile.payload_bytes));
    std::size_t payload_at = 0;
    ErrorV3 error = transform_encode_plane(
        plan, false, tile, color_samples, tile_input, tile_coefficients,
        transform_scratch, payload, payload_at, control);
    if (error != ErrorV3::None)
      return make_result(error, "color transform failed");
    error = transform_encode_plane(plan, true, tile, audio_samples, tile_input,
                                   tile_coefficients, transform_scratch, payload,
                                   payload_at, control);
    if (error != ErrorV3::None)
      return make_result(error, "audio transform failed");
    if (payload_at != payload.size())
      return make_result(ErrorV3::CorruptTile, "tile payload length mismatch");
    encode_tile_header(tile, crc32c_v3(payload),
                       staging.subspan(static_cast<std::size_t>(tile_offset),
                                       kTileHeaderBytes));
    tile_offset += kTileHeaderBytes + tile.payload_bytes;
  }
  if (tile_offset != index_offset)
    return make_result(ErrorV3::InvalidIndex, "tile region does not close");
  auto index = staging.subspan(static_cast<std::size_t>(index_offset),
                               static_cast<std::size_t>(layout.stream_bytes -
                                                        index_offset));
  std::fill(index.begin(), index.end(), 0U);
  put_u16(index, 0U, kIndexVersion);
  put_u16(index, 2U, kIndexHeaderBytes);
  put_u16(index, 4U, kIndexEntryBytes);
  put_u32(index, 8U, layout.tile_count);
  for (std::uint32_t sequence = 0; sequence < layout.tile_count; ++sequence) {
    TilePlan tile{};
    const ErrorV3 tile_error =
        tile_plan(plan, sequence % layout.tiles_x, sequence / layout.tiles_x,
                  sequence, tile);
    if (tile_error != ErrorV3::None)
      return make_result(tile_error, "tile index geometry is invalid");
    encode_index_entry(tile, tile_offsets[sequence],
                       tile_offsets[sequence] + kTileHeaderBytes,
                       index.subspan(kIndexHeaderBytes +
                                         static_cast<std::size_t>(sequence) *
                                             kIndexEntryBytes,
                                     kIndexEntryBytes));
  }
  put_u32(index, 16U, crc32c_segments(index.first(16U), index.subspan(kIndexHeaderBytes)));
  const DigestV3 semantic = digest_metadata_and_basis(
      staging.subspan(static_cast<std::size_t>(metadata_offset),
                      static_cast<std::size_t>(layout.metadata_bytes +
                                               layout.basis_bytes)));
  std::copy(semantic.bytes.begin(), semantic.bytes.end(), staging.begin() + 204);
  const DigestV3 stream = digest_stream(
      staging.first(static_cast<std::size_t>(layout.stream_bytes)));
  std::copy(stream.bytes.begin(), stream.bytes.end(), staging.begin() + 236);
  put_u32(staging, 268U, crc32c_v3(staging.first(268U)));
  ++cancellation_polls;
  if (stopped(control, stop_error))
    return make_result(stop_error, "payload encode cancelled at commit");
  std::copy_n(staging.begin(), static_cast<std::size_t>(layout.stream_bytes),
              output.begin());
  ReceiptV3 candidate{.bytes = layout.stream_bytes,
                      .tile_count = layout.tile_count,
                      .work_units = layout.work_units,
                      .cancellation_polls = cancellation_polls,
                      .required_workspace_bytes = layout.required_workspace_bytes,
                      .semantic_digest = semantic,
                      .stream_digest = stream};
  receipt = candidate;
  return {};
}

ResultV3 decode_v3(
    std::span<const std::uint8_t> input, std::span<std::int32_t> color_output,
    std::span<std::int32_t> audio_output, std::span<std::int32_t> color_staging,
    std::span<std::int32_t> audio_staging, std::span<std::int32_t> workspace,
    const LimitsV3 &limits, const ExecutionControlV3 &control,
    PayloadPlanV3 &plan, ReceiptV3 &receipt) noexcept {
  if (input.size() > limits.maximum_stream_bytes ||
      input.size() > kMaximumStreamBytes)
    return make_result(ErrorV3::LimitExceeded, "stream exceeds decode cap");
  HeaderFields header{};
  ErrorV3 error = parse_header(input, header);
  if (error != ErrorV3::None)
    return make_result(error, "header is invalid");
  error = check_offsets(header, input.size());
  if (error != ErrorV3::None)
    return make_result(error, "stream offsets are invalid");
  if (header.maximum_tile_decoded > limits.maximum_tile_decoded_bytes ||
      header.maximum_tile_decoded > kMaximumTileDecodedBytes ||
      header.total_decoded > limits.maximum_decoded_bytes ||
      header.total_decoded > kMaximumDecodedBytes ||
      header.tile_count > kMaximumTiles || header.tile_count > limits.maximum_tiles)
    return make_result(ErrorV3::LimitExceeded, "declared decoded extent exceeds cap");
  PayloadPlanV3 candidate{};
  error = decode_metadata(
      input.subspan(static_cast<std::size_t>(header.metadata_offset),
                    static_cast<std::size_t>(header.metadata_bytes)),
      header, candidate);
  if (error != ErrorV3::None)
    return make_result(error, "metadata is invalid");
  const bool header_color_complex =
      (header.flags & static_cast<std::uint32_t>(FlagsV3::ColorComplex)) != 0U;
  const bool header_audio_complex =
      (header.flags & static_cast<std::uint32_t>(FlagsV3::AudioComplex)) != 0U;
  if (header_color_complex !=
          (candidate.color_component_layout ==
           transform::ComponentLayoutV1::ComplexInterleaved) ||
      header_audio_complex !=
          (candidate.audio_component_layout ==
           transform::ComponentLayoutV1::ComplexInterleaved))
    return make_result(ErrorV3::InvalidMetadata, "component layout flag mismatch");
  error = decode_basis(
      input.subspan(static_cast<std::size_t>(header.basis_offset),
                    static_cast<std::size_t>(header.basis_bytes)),
      header.color_channels, candidate.color_basis);
  if (error != ErrorV3::None ||
      candidate.color_basis.basis_family_identity != header.spectral_basis_family)
    return make_result(ErrorV3::InvalidBasis, "basis is invalid");
  LayoutReceiptV3 layout{};
  error = validate_plan(candidate, limits, layout);
  if (error != ErrorV3::None ||
      layout.stream_bytes != input.size() || layout.total_payload_bytes != header.total_payload ||
      layout.total_decoded_bytes != header.total_decoded ||
      layout.maximum_tile_decoded_bytes != header.maximum_tile_decoded)
    return make_result(error == ErrorV3::None ? ErrorV3::InvalidMetadata : error,
                       "header and metadata disagree");
  const DigestV3 semantic = digest_metadata_and_basis(
      input.subspan(static_cast<std::size_t>(header.metadata_offset),
                    static_cast<std::size_t>(header.metadata_bytes +
                                             header.basis_bytes)));
  if (semantic != header.semantic_digest)
    return make_result(ErrorV3::DigestMismatch, "semantic SHA-256 mismatch");
  if (digest_stream(input) != header.stream_digest)
    return make_result(ErrorV3::DigestMismatch, "stream SHA-256 mismatch");
  if (color_output.size() !=
          static_cast<std::size_t>(candidate.color_width) * candidate.color_height *
              candidate.color_channels ||
      audio_output.size() !=
          static_cast<std::size_t>(candidate.audio_time_bins) *
              candidate.audio_frequency_bins * candidate.audio_channels ||
      color_staging.size() != color_output.size() ||
      audio_staging.size() != audio_output.size() ||
      workspace.size_bytes() < layout.required_workspace_bytes)
    return make_result(ErrorV3::WorkspaceTooSmall, "decode buffers are too small");
  if (ranges_overlap(color_output, color_staging) ||
      ranges_overlap(audio_output, audio_staging) ||
      ranges_overlap(color_output, audio_output) ||
      ranges_overlap(color_output, audio_staging) ||
      ranges_overlap(audio_output, color_staging) ||
      ranges_overlap(color_staging, audio_staging) ||
      ranges_overlap(color_output, workspace) || ranges_overlap(audio_output, workspace) ||
      ranges_overlap(color_staging, workspace) || ranges_overlap(audio_staging, workspace))
    return make_result(ErrorV3::AliasedBuffer, "decode buffers overlap");
  const std::size_t max_samples = static_cast<std::size_t>(
      layout.maximum_tile_decoded_bytes / sizeof(std::int32_t));
  auto tile_coefficients = workspace.first(max_samples);
  auto tile_output = workspace.subspan(max_samples, max_samples);
  auto transform_scratch = workspace.subspan(max_samples * 2U, max_samples);
  std::array<TileLocatorV3, kMaximumTiles> locators{};
  error = validate_index(input, header,
                         std::span<TileLocatorV3>(locators).first(header.tile_count));
  if (error != ErrorV3::None)
    return make_result(error, "tile index is invalid");
  ErrorV3 stop_error = ErrorV3::None;
  std::uint64_t cancellation_polls = 0;
  for (std::uint32_t sequence = 0; sequence < header.tile_count; ++sequence) {
    ++cancellation_polls;
    if (stopped(control, stop_error))
      return make_result(stop_error, "payload decode cancelled");
    const auto &locator = locators[sequence];
    const auto tile_header_bytes = input.subspan(
        static_cast<std::size_t>(locator.tile_header_offset), kTileHeaderBytes);
    TilePlan tile{};
    error = decode_tile_header(tile_header_bytes, tile);
    if (error != ErrorV3::None || tile.sequence != sequence ||
        tile.flags != locator.flags || tile.payload_bytes != locator.payload_bytes)
      return make_result(error == ErrorV3::None ? ErrorV3::CorruptTile : error,
                         "tile header is invalid");
    TilePlan expected{};
    if (tile_plan(candidate, sequence % layout.tiles_x, sequence / layout.tiles_x,
                  sequence, expected) != ErrorV3::None ||
        !same_tile(tile, expected))
      return make_result(ErrorV3::CorruptTile, "tile geometry does not match descriptor");
    const auto payload = input.subspan(
        static_cast<std::size_t>(locator.payload_offset),
        static_cast<std::size_t>(locator.payload_bytes));
    if (crc32c_v3(payload) != get_u32(tile_header_bytes, 80U))
      return make_result(ErrorV3::CorruptTile, "tile payload CRC mismatch");
    std::size_t payload_at = 0;
    error = transform_decode_plane(candidate, false, tile, payload, payload_at,
                                   tile_coefficients, tile_output,
                                   transform_scratch, color_staging, control);
    if (error != ErrorV3::None)
      return make_result(error, "color tile decode failed");
    error = transform_decode_plane(candidate, true, tile, payload, payload_at,
                                   tile_coefficients, tile_output,
                                   transform_scratch, audio_staging, control);
    if (error != ErrorV3::None)
      return make_result(error, "audio tile decode failed");
    if (payload_at != payload.size())
      return make_result(ErrorV3::CorruptTile, "tile payload was not consumed");
  }
  ++cancellation_polls;
  if (stopped(control, stop_error))
    return make_result(stop_error, "payload decode cancelled at commit");
  std::copy(color_staging.begin(), color_staging.end(), color_output.begin());
  std::copy(audio_staging.begin(), audio_staging.end(), audio_output.begin());
  const ReceiptV3 candidate_receipt{.bytes = input.size(),
                                    .tile_count = header.tile_count,
                                    .work_units = layout.work_units,
                                    .cancellation_polls = cancellation_polls,
                                    .required_workspace_bytes =
                                        layout.required_workspace_bytes,
                                    .semantic_digest = semantic,
                                    .stream_digest = header.stream_digest};
  plan = candidate;
  receipt = candidate_receipt;
  return {};
}

ResultV3 seek_tile_v3(std::span<const std::uint8_t> input,
                      std::uint32_t sequence, bool verify_tile,
                      TileLocatorV3 &locator) noexcept {
  if (input.size() > kMaximumStreamBytes)
    return make_result(ErrorV3::LimitExceeded, "stream exceeds seek cap");
  HeaderFields header{};
  ErrorV3 error = parse_header(input, header);
  if (error != ErrorV3::None)
    return make_result(error, "header is invalid");
  error = check_offsets(header, input.size());
  if (error != ErrorV3::None)
    return make_result(error, "stream offsets are invalid");
  if (header.tile_count > kMaximumTiles)
    return make_result(ErrorV3::LimitExceeded, "tile count exceeds seek cap");
  if (sequence >= header.tile_count)
    return make_result(ErrorV3::SeekNotFound, "tile sequence is outside index");
  const std::uint64_t entry_offset = header.index_offset + kIndexHeaderBytes +
                                     static_cast<std::uint64_t>(sequence) *
                                         kIndexEntryBytes;
  const auto entry = input.subspan(static_cast<std::size_t>(entry_offset),
                                   kIndexEntryBytes);
  TileLocatorV3 candidate{};
  candidate.sequence = get_u32(entry, 0U);
  candidate.flags = get_u32(entry, 4U);
  candidate.tile_header_offset = get_u64(entry, 8U);
  candidate.payload_offset = get_u64(entry, 16U);
  candidate.payload_bytes = get_u64(entry, 24U);
  candidate.decoded_bytes = get_u64(entry, 32U);
  std::uint64_t tiles_end = 0;
  std::uint64_t expected_payload_offset = 0;
  std::uint64_t candidate_payload_end = 0;
  if (!checked_add(header.tiles_offset, header.tiles_bytes, tiles_end) ||
      !checked_add(candidate.tile_header_offset, kTileHeaderBytes,
                   expected_payload_offset) ||
      !checked_add(candidate.payload_offset, candidate.payload_bytes,
                   candidate_payload_end) ||
      candidate.sequence != sequence ||
      (candidate.flags & ~kKnownTileFlags) != 0U || get_u64(entry, 56U) != 0U ||
      candidate.tile_header_offset < header.tiles_offset ||
      candidate.payload_offset != expected_payload_offset ||
      candidate_payload_end > tiles_end ||
      candidate.decoded_bytes != candidate.payload_bytes)
    return make_result(ErrorV3::InvalidIndex, "indexed tile is invalid");
  if (verify_tile) {
    const auto tile_header = input.subspan(
        static_cast<std::size_t>(candidate.tile_header_offset), kTileHeaderBytes);
    TilePlan tile{};
    error = decode_tile_header(tile_header, tile);
    if (error != ErrorV3::None || tile.sequence != sequence ||
        tile.flags != candidate.flags || tile.payload_bytes != candidate.payload_bytes ||
        crc32c_v3(input.subspan(static_cast<std::size_t>(candidate.payload_offset),
                                static_cast<std::size_t>(candidate.payload_bytes))) !=
            get_u32(tile_header, 80U))
      return make_result(error == ErrorV3::None ? ErrorV3::CorruptTile : error,
                         "indexed tile failed CRC");
  }
  locator = candidate;
  return {};
}

const char *error_name_v3(ErrorV3 error) noexcept {
  switch (error) {
  case ErrorV3::None:
    return "none";
  case ErrorV3::InvalidArgument:
    return "invalid_argument";
  case ErrorV3::InvalidMagic:
    return "invalid_magic";
  case ErrorV3::UnsupportedVersion:
    return "unsupported_version";
  case ErrorV3::NonzeroReserved:
    return "nonzero_reserved";
  case ErrorV3::InvalidMetadata:
    return "invalid_metadata";
  case ErrorV3::InvalidColorMetadata:
    return "invalid_color_metadata";
  case ErrorV3::InvalidAudioMetadata:
    return "invalid_audio_metadata";
  case ErrorV3::InvalidTopology:
    return "invalid_topology";
  case ErrorV3::InvalidBasis:
    return "invalid_basis";
  case ErrorV3::InvalidExtent:
    return "invalid_extent";
  case ErrorV3::InvalidTileGeometry:
    return "invalid_tile_geometry";
  case ErrorV3::InvalidIndex:
    return "invalid_index";
  case ErrorV3::InvalidPhasePolicy:
    return "invalid_phase_policy";
  case ErrorV3::UnsupportedQuantization:
    return "unsupported_quantization";
  case ErrorV3::InvalidBuffer:
    return "invalid_buffer";
  case ErrorV3::AliasedBuffer:
    return "aliased_buffer";
  case ErrorV3::WorkspaceTooSmall:
    return "workspace_too_small";
  case ErrorV3::Overflow:
    return "overflow";
  case ErrorV3::LimitExceeded:
    return "limit_exceeded";
  case ErrorV3::Truncated:
    return "truncated";
  case ErrorV3::CorruptHeader:
    return "corrupt_header";
  case ErrorV3::CorruptTile:
    return "corrupt_tile";
  case ErrorV3::DigestMismatch:
    return "digest_mismatch";
  case ErrorV3::SeekNotFound:
    return "seek_not_found";
  case ErrorV3::Cancelled:
    return "cancelled";
  case ErrorV3::DeadlineExceeded:
    return "deadline_exceeded";
  }
  return "unknown";
}

} // namespace latticewake::codec::lsc::v3
