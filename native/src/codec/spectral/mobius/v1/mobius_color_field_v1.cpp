#include "codec/spectral/mobius/v1/mobius_color_field_v1.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace latticewake::codec::spectral::mobius::v1 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kMixConstant = UINT64_C(0x9e3779b97f4a7c15);
constexpr std::uint64_t kMaxU64 = std::numeric_limits<std::uint64_t>::max();

[[nodiscard]] constexpr std::uint64_t hash_byte(std::uint64_t hash,
                                                std::uint8_t value) noexcept {
  return (hash ^ static_cast<std::uint64_t>(value)) * kFnvPrime;
}

[[nodiscard]] constexpr std::uint64_t hash_u64(std::uint64_t hash,
                                               std::uint64_t value) noexcept {
  for (unsigned int byte = 0; byte < 8U; ++byte) {
    hash = hash_byte(
        hash, static_cast<std::uint8_t>((value >> (byte * 8U)) & 0xffU));
  }
  return hash;
}

[[nodiscard]] constexpr std::uint64_t mix64(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  value ^= value >> 31U;
  return value;
}

[[nodiscard]] constexpr bool checked_add(std::uint64_t left,
                                          std::uint64_t right,
                                          std::uint64_t &output) noexcept {
  if (right > kMaxU64 - left) {
    return false;
  }
  output = left + right;
  return true;
}

[[nodiscard]] constexpr bool checked_multiply(std::uint64_t left,
                                              std::uint64_t right,
                                              std::uint64_t &output) noexcept {
  if (left != 0U && right > kMaxU64 / left) {
    return false;
  }
  output = left * right;
  return true;
}

[[nodiscard]] constexpr bool valid_topology(topology::TopologyV1 value) noexcept {
  return value == topology::TopologyV1::Mobius;
}

[[nodiscard]] constexpr bool valid_domain(DomainV1 value) noexcept {
  return value == DomainV1::Video || value == DomainV1::Audio;
}

[[nodiscard]] constexpr bool valid_operation(OperationV1 value) noexcept {
  return value == OperationV1::Encode || value == OperationV1::Decode;
}

[[nodiscard]] constexpr bool valid_quantization_mode(
    QuantizationModeV1 value) noexcept {
  return value == QuantizationModeV1::LosslessExact ||
         value == QuantizationModeV1::BoundedUniform;
}

[[nodiscard]] constexpr bool valid_gamut(GamutPolicyV1 value) noexcept {
  return value == GamutPolicyV1::UnitCubeClamp;
}

[[nodiscard]] constexpr bool valid_accessibility(
    AccessibilityPolicyV1 value) noexcept {
  return value == AccessibilityPolicyV1::Unconstrained ||
         value == AccessibilityPolicyV1::ContrastAndAxisSafe;
}

[[nodiscard]] ErrorV1 map_topology_error(topology::ErrorV1 error) noexcept {
  switch (error) {
  case topology::ErrorV1::None:
    return ErrorV1::None;
  case topology::ErrorV1::InvalidExtent:
    return ErrorV1::InvalidExtent;
  case topology::ErrorV1::InvalidChannelCount:
    return ErrorV1::InvalidSpectralChannels;
  case topology::ErrorV1::Overflow:
    return ErrorV1::Overflow;
  case topology::ErrorV1::Cancelled:
    return ErrorV1::Cancelled;
  case topology::ErrorV1::DeadlineExceeded:
    return ErrorV1::DeadlineExceeded;
  case topology::ErrorV1::OrientationMismatch:
  case topology::ErrorV1::UnsupportedTopology:
    return ErrorV1::SeamMismatch;
  default:
    return ErrorV1::InvalidTopology;
  }
}

[[nodiscard]] bool stopped(const ExecutionControlV1 &control,
                           std::uint64_t &polls, ErrorV1 &error) noexcept {
  ++polls;
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed)) {
    error = ErrorV1::Cancelled;
    return true;
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    error = ErrorV1::DeadlineExceeded;
    return true;
  }
  return false;
}

template <typename T>
[[nodiscard]] bool ranges_overlap(std::span<const T> left,
                                  std::span<const T> right) noexcept {
  if (left.empty() || right.empty()) {
    return false;
  }
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left.data());
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right.data());
  const auto maximum = std::numeric_limits<std::uintptr_t>::max();
  const auto left_bytes = static_cast<std::uintptr_t>(left.size_bytes());
  const auto right_bytes = static_cast<std::uintptr_t>(right.size_bytes());
  if (left_begin > maximum - left_bytes ||
      right_begin > maximum - right_bytes) {
    return true;
  }
  const auto left_end = left_begin + left_bytes;
  const auto right_end = right_begin + right_bytes;
  return left_begin < right_end && right_begin < left_end;
}

[[nodiscard]] std::uint64_t color_packed(ColorQ16V1 color) noexcept {
  return static_cast<std::uint64_t>(color.r) |
         (static_cast<std::uint64_t>(color.g) << 16U) |
         (static_cast<std::uint64_t>(color.b) << 32U);
}

void update_commutative_digest(std::uint64_t &xor_digest,
                               std::uint64_t &sum_digest,
                               std::uint64_t plan_digest,
                               std::uint64_t canonical_index,
                               ColorQ16V1 color) noexcept {
  const std::uint64_t keyed = mix64(
      plan_digest ^ ((canonical_index + 1U) * kMixConstant) ^
      color_packed(color));
  xor_digest ^= keyed;
  sum_digest += keyed;
}

[[nodiscard]] std::uint64_t finish_commutative_digest(
    std::uint64_t xor_digest, std::uint64_t sum_digest,
    std::uint64_t sample_count) noexcept {
  return mix64(xor_digest ^ (sum_digest + kMixConstant) ^ sample_count);
}

[[nodiscard]] std::uint64_t update_stream_digest(std::uint64_t digest,
                                                 std::uint64_t index,
                                                 ColorQ16V1 color) noexcept {
  digest = hash_u64(digest, index);
  return hash_u64(digest, color_packed(color));
}

[[nodiscard]] std::uint16_t quantize_channel(std::uint16_t value,
                                             std::uint16_t step) noexcept {
  const std::uint32_t quantized =
      (static_cast<std::uint32_t>(value) / step) * step;
  return static_cast<std::uint16_t>(quantized);
}

[[nodiscard]] ColorQ16V1 quantize_color(ColorQ16V1 color,
                                        const QuantizationV1 &quantization) noexcept {
  if (quantization.mode == QuantizationModeV1::LosslessExact) {
    return color;
  }
  return {
      .r = quantize_channel(color.r, quantization.step_q16),
      .g = quantize_channel(color.g, quantization.step_q16),
      .b = quantize_channel(color.b, quantization.step_q16),
  };
}

[[nodiscard]] bool is_canonical_color(ColorQ16V1 color,
                                      const QuantizationV1 &quantization) noexcept {
  if (quantization.mode == QuantizationModeV1::LosslessExact) {
    return true;
  }
  return (color.r % quantization.step_q16) == 0U &&
         (color.g % quantization.step_q16) == 0U &&
         (color.b % quantization.step_q16) == 0U;
}

[[nodiscard]] std::uint32_t luma_q16(ColorQ16V1 color) noexcept {
  // 54 + 183 + 19 = 256.  All products fit in uint32_t.
  const std::uint32_t weighted =
      static_cast<std::uint32_t>(color.r) * 54U +
      static_cast<std::uint32_t>(color.g) * 183U +
      static_cast<std::uint32_t>(color.b) * 19U;
  return (weighted + 128U) / 256U;
}

[[nodiscard]] std::uint16_t saturating_add(std::uint16_t value,
                                           std::int32_t delta) noexcept {
  if (delta >= 0) {
    const auto increase = static_cast<std::uint32_t>(delta);
    const auto candidate = static_cast<std::uint32_t>(value) + increase;
    return static_cast<std::uint16_t>(std::min<std::uint32_t>(
        candidate, static_cast<std::uint32_t>(kQ16MaximumV1)));
  }
  const auto decrease = static_cast<std::uint32_t>(-delta);
  const auto current = static_cast<std::uint32_t>(value);
  return static_cast<std::uint16_t>(
      decrease > current ? 0U : current - decrease);
}

[[nodiscard]] std::uint32_t axis_distance_q16(ColorQ16V1 color) noexcept {
  const std::uint32_t rg =
      (static_cast<std::uint32_t>(color.r) + color.g) / 2U;
  const std::uint32_t blue = color.b;
  return blue >= rg ? blue - rg : rg - blue;
}

[[nodiscard]] ColorQ16V1 apply_palette_policy(ColorQ16V1 color,
                                              const PalettePolicyV1 &policy,
                                              std::uint64_t &gamut_operations,
                                              std::uint64_t &accessibility_operations) noexcept {
  ++gamut_operations;
  // The generator already produces Q0.16 values.  The explicit clamp is a
  // policy boundary so a future wider generator cannot silently escape it.
  color.r = std::min(color.r, kQ16MaximumV1);
  color.g = std::min(color.g, kQ16MaximumV1);
  color.b = std::min(color.b, kQ16MaximumV1);

  if (policy.accessibility == AccessibilityPolicyV1::Unconstrained) {
    return color;
  }

  ++accessibility_operations;
  const std::uint32_t background_luma = luma_q16(policy.background);
  const std::uint32_t current_luma = luma_q16(color);
  const std::uint32_t luma_distance = current_luma >= background_luma
                                          ? current_luma - background_luma
                                          : background_luma - current_luma;
  if (luma_distance < policy.minimum_luma_delta_q16) {
    const std::uint32_t low = background_luma > policy.minimum_luma_delta_q16
                                  ? background_luma - policy.minimum_luma_delta_q16
                                  : 0U;
    const std::uint32_t high =
        background_luma + policy.minimum_luma_delta_q16 <= kQ16MaximumV1
            ? background_luma + policy.minimum_luma_delta_q16
            : static_cast<std::uint32_t>(kQ16MaximumV1);
    const std::uint32_t low_distance = background_luma - low;
    const std::uint32_t high_distance = high - background_luma;
    const auto target = high_distance >= low_distance ? high : low;
    const auto delta = static_cast<std::int32_t>(target) -
                       static_cast<std::int32_t>(current_luma);
    color.r = saturating_add(color.r, delta);
    color.g = saturating_add(color.g, delta);
    color.b = saturating_add(color.b, delta);
    if (const auto adjusted = luma_q16(color);
        (adjusted >= background_luma ? adjusted - background_luma
                                     : background_luma - adjusted) <
        policy.minimum_luma_delta_q16) {
      // A clipped chroma shift can miss its target.  A grayscale endpoint is
      // the deterministic, guaranteed in-gamut fallback.
      color = {static_cast<std::uint16_t>(target),
               static_cast<std::uint16_t>(target),
               static_cast<std::uint16_t>(target)};
    }
  }

  if (axis_distance_q16(color) < policy.minimum_axis_delta_q16) {
    const std::uint32_t rg =
        (static_cast<std::uint32_t>(color.r) + color.g) / 2U;
    const std::uint32_t minimum = policy.minimum_axis_delta_q16;
    const std::uint32_t high =
        rg + minimum <= kQ16MaximumV1 ? rg + minimum
                                      : static_cast<std::uint32_t>(kQ16MaximumV1);
    const std::uint32_t low = rg > minimum ? rg - minimum : 0U;
    const std::uint32_t high_distance = high - rg;
    const std::uint32_t low_distance = rg - low;
    color.b = static_cast<std::uint16_t>(
        high_distance >= low_distance ? high : low);
  }
  return color;
}

[[nodiscard]] ColorQ16V1 raw_palette_color(const PlanV1 &plan,
                                           const GridV1 &grid,
                                           std::uint32_t u,
                                           std::uint32_t v,
                                           std::uint8_t spectral_channel,
                                           std::uint64_t plan_digest) noexcept {
  std::uint32_t canonical_u = u;
  std::uint32_t canonical_v = v;
  std::uint8_t canonical_channel = spectral_channel;
  if (u == grid.width - 1U) {
    const topology::FrameLayoutV1 layout{
        .topology = grid.topology,
        .width = grid.width,
        .height = grid.height,
        .channel_count = grid.spectral_channels,
    };
    const topology::OrientedCoordinateV1 edge{
        .u = u, .v = v, .orientation = topology::OrientationV1::Normal};
    topology::OrientedCoordinateV1 crossed{};
    if (topology::step_neighbor(layout, edge, topology::DirectionV1::ForwardU,
                                crossed) == topology::ErrorV1::None) {
      // The topology authority performs the reflection.  The spectral lane
      // is folded with the same orientation, making the one-twist rule a
      // spatial+spectral relation rather than decorative edge colouring.
      canonical_u = crossed.u;
      canonical_v = crossed.v;
      canonical_channel = static_cast<std::uint8_t>(
          grid.spectral_channels - 1U - spectral_channel);
    }
  }

  std::uint64_t key = plan_digest ^ plan.seed;
  key ^= (static_cast<std::uint64_t>(canonical_u) + 1U) *
         UINT64_C(0x517cc1b727220a95);
  key ^= (static_cast<std::uint64_t>(canonical_v) + 1U) *
         UINT64_C(0x6eed0e9da4d94a4f);
  key ^= (static_cast<std::uint64_t>(canonical_channel) + 1U) *
         UINT64_C(0x94d049bb133111eb);
  key ^= (static_cast<std::uint64_t>(grid.width) << 32U) |
         static_cast<std::uint64_t>(grid.height);

  // Three decorrelated integer octaves keep the field structured enough for
  // a video/audio palette while retaining deterministic seeded variation.
  const std::uint64_t first = mix64(key);
  const std::uint64_t second = mix64(first ^ UINT64_C(0xd1b54a32d192ed03));
  const std::uint64_t third = mix64(second ^ UINT64_C(0xabc98388fb8fac03));
  const std::uint32_t red = static_cast<std::uint32_t>(first & 0xffffU);
  const std::uint32_t green = static_cast<std::uint32_t>((second >> 16U) & 0xffffU);
  const std::uint32_t blue = static_cast<std::uint32_t>((third >> 32U) & 0xffffU);
  return {
      .r = static_cast<std::uint16_t>((red * 3U + green * 2U + blue) / 6U),
      .g = static_cast<std::uint16_t>((green * 3U + blue * 2U + red) / 6U),
      .b = static_cast<std::uint16_t>((blue * 3U + red * 2U + green) / 6U),
  };
}

[[nodiscard]] ErrorV1 validate_limits(const LimitsV1 &limits) noexcept {
  if (limits.maximum_width == 0U ||
      limits.maximum_width > topology::kMaximumCodedWidthV1 ||
      limits.maximum_height == 0U ||
      limits.maximum_height > topology::kMaximumCodedHeightV1 ||
      limits.maximum_spectral_channels == 0U ||
      limits.maximum_spectral_channels > topology::kMaximumSpectralChannelsV1 ||
      limits.maximum_samples == 0U || limits.maximum_samples > kMaximumSamplesV1 ||
      limits.maximum_work_units == 0U ||
      limits.maximum_work_units > kMaximumWorkUnitsV1 ||
      limits.maximum_tile_samples == 0U ||
      limits.maximum_tile_samples > kMaximumTileSamplesV1 ||
      limits.maximum_caller_scratch_bytes == 0U ||
      limits.maximum_caller_scratch_bytes > kMaximumCallerScratchBytesV1) {
    return ErrorV1::LimitExceeded;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 validate_quantization(const QuantizationV1 &quantization) noexcept {
  if (!valid_quantization_mode(quantization.mode) ||
      quantization.step_q16 == 0U ||
      (quantization.mode == QuantizationModeV1::LosslessExact &&
       quantization.step_q16 != 1U)) {
    return ErrorV1::InvalidQuantization;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 validate_palette_policy(const PalettePolicyV1 &policy) noexcept {
  if (!valid_gamut(policy.gamut) || !valid_accessibility(policy.accessibility) ||
      policy.minimum_luma_delta_q16 > 32'768U ||
      policy.minimum_axis_delta_q16 > 32'768U) {
    return ErrorV1::InvalidPolicy;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 make_plan_grid(const PlanV1 &plan, const LimitsV1 &limits,
                                     bool verify_seam, GridV1 &grid,
                                     std::uint64_t &validation_work) noexcept {
  validation_work = 0;
  if (!valid_domain(plan.domain)) {
    return ErrorV1::InvalidDomain;
  }
  const ErrorV1 limits_error = validate_limits(limits);
  if (limits_error != ErrorV1::None) {
    return limits_error;
  }
  const ErrorV1 quantization_error = validate_quantization(plan.quantization);
  if (quantization_error != ErrorV1::None) {
    return quantization_error;
  }
  const ErrorV1 policy_error = validate_palette_policy(plan.palette);
  if (policy_error != ErrorV1::None) {
    return policy_error;
  }

  GridV1 candidate{};
  candidate.topology = topology::TopologyV1::Mobius;
  std::uint64_t descriptor_hash = 0;
  if (plan.domain == DomainV1::Video) {
    const auto &layout = plan.video_layout;
    if (layout.identity.profile != topology::ProfileV1::PlanarScalar &&
        layout.identity.profile != topology::ProfileV1::Spectral64 &&
        layout.identity.profile != topology::ProfileV1::Native12K) {
      return ErrorV1::InvalidIdentity;
    }
    const auto identity_error =
        topology::validate_identity(layout.identity, layout.identity.profile);
    if (identity_error != topology::ErrorV1::None) {
      return identity_error == topology::ErrorV1::UnsupportedVersion
                 ? ErrorV1::UnsupportedVersion
                 : ErrorV1::InvalidIdentity;
    }
    if (!valid_topology(layout.topology) || layout.descriptor_hash == 0U ||
        layout.width > topology::kMaximumCodedWidthV1 ||
        layout.height > topology::kMaximumCodedHeightV1) {
      return ErrorV1::InvalidTopology;
    }
    candidate.width = layout.width;
    candidate.height = layout.height;
    candidate.spectral_channels = layout.channel_count;
    descriptor_hash = layout.descriptor_hash;
    std::uint64_t expected_samples = 0;
    std::uint64_t pixels = 0;
    if (!checked_multiply(candidate.width, candidate.height, pixels) ||
        !checked_multiply(pixels, candidate.spectral_channels,
                          expected_samples) ||
        layout.total_sample_count != expected_samples) {
      return ErrorV1::Overflow;
    }
  } else {
    const auto &metadata = plan.audio_metadata;
    std::uint64_t metadata_hash = 0;
    const auto metadata_error =
        topology::validate_audio_metadata(metadata, metadata_hash);
    if (metadata_error != topology::ErrorV1::None) {
      return metadata_error == topology::ErrorV1::UnsupportedVersion
                 ? ErrorV1::UnsupportedVersion
                 : ErrorV1::InvalidIdentity;
    }
    if (!valid_topology(metadata.topology) || !metadata.half_twist_enabled ||
        metadata.time_bin_count < 1U || metadata.frequency_bin_count < 2U ||
        metadata.time_bin_count > kMaximumAudioBinsV1 ||
        metadata.frequency_bin_count > kMaximumAudioBinsV1) {
      return ErrorV1::InvalidExtent;
    }
    candidate.width = metadata.time_bin_count;
    candidate.height = metadata.frequency_bin_count;
    const std::uint8_t derived_channels =
        metadata.rendered_voice_count != 0U
            ? metadata.rendered_voice_count
            : (metadata.object_count != 0U ? metadata.object_count : 1U);
    candidate.spectral_channels = derived_channels;
    descriptor_hash = metadata_hash;
  }

  if (candidate.width == 0U || candidate.height < 2U ||
      candidate.width > limits.maximum_width ||
      candidate.height > limits.maximum_height ||
      candidate.spectral_channels == 0U ||
      candidate.spectral_channels > limits.maximum_spectral_channels ||
      candidate.spectral_channels > topology::kMaximumSpectralChannelsV1) {
    return candidate.spectral_channels == 0U ? ErrorV1::InvalidSpectralChannels
                                             : ErrorV1::InvalidExtent;
  }
  std::uint64_t sample_count = 0;
  std::uint64_t pixels = 0;
  if (!checked_multiply(candidate.width, candidate.height, pixels) ||
      !checked_multiply(pixels, candidate.spectral_channels, sample_count)) {
    return ErrorV1::Overflow;
  }
  if (sample_count == 0U || sample_count > limits.maximum_samples) {
    return ErrorV1::LimitExceeded;
  }

  topology::FrameLayoutV1 seam_layout{};
  seam_layout.topology = candidate.topology;
  seam_layout.width = candidate.width;
  seam_layout.height = candidate.height;
  seam_layout.channel_count = candidate.spectral_channels;
  topology::SeamReceiptV1 seam{};
  if (verify_seam) {
    const auto seam_error = topology::verify_seam(seam_layout, {}, seam);
    if (seam_error != topology::ErrorV1::None) {
      return map_topology_error(seam_error);
    }
    candidate.seam_hash = seam.seam_hash;
    validation_work = seam.work_units + 1U;
  } else {
    // Seek uses the authoritative traversal arithmetic and remains O(1).  A
    // caller that needs a durable receipt must call inspect_plan_v1 first.
    candidate.seam_hash = 0;
    validation_work = 1U;
  }
  candidate.sample_count = sample_count;
  candidate.descriptor_hash = descriptor_hash;
  grid = candidate;
  return ErrorV1::None;
}

[[nodiscard]] std::uint64_t make_plan_digest(const PlanV1 &plan,
                                             const GridV1 &grid) noexcept {
  std::uint64_t digest = kFnvOffset;
  digest = hash_u64(digest, kContractMagicV1);
  digest = hash_u64(digest, kContractMajorV1);
  digest = hash_u64(digest, kContractMinorV1);
  digest = hash_u64(digest, kPaletteAuthorityV1);
  digest = hash_u64(digest, static_cast<std::uint8_t>(plan.domain));
  digest = hash_u64(digest, static_cast<std::uint8_t>(grid.topology));
  digest = hash_u64(digest, grid.width);
  digest = hash_u64(digest, grid.height);
  digest = hash_u64(digest, grid.spectral_channels);
  digest = hash_u64(digest, grid.descriptor_hash);
  digest = hash_u64(digest, grid.seam_hash);
  digest = hash_u64(digest, plan.seed);
  digest = hash_u64(digest, static_cast<std::uint8_t>(plan.quantization.mode));
  digest = hash_u64(digest, plan.quantization.step_q16);
  digest = hash_u64(digest, static_cast<std::uint8_t>(plan.palette.gamut));
  digest = hash_u64(digest,
                    static_cast<std::uint8_t>(plan.palette.accessibility));
  digest = hash_u64(digest, color_packed(plan.palette.background));
  digest = hash_u64(digest, plan.palette.minimum_luma_delta_q16);
  digest = hash_u64(digest, plan.palette.minimum_axis_delta_q16);
  return digest;
}

[[nodiscard]] ErrorV1 inspect_plan_impl(const PlanV1 &plan,
                                        const LimitsV1 &limits,
                                        bool verify_seam,
                                        GridV1 &grid,
                                        PlanReceiptV1 &receipt) noexcept {
  GridV1 candidate{};
  std::uint64_t validation_work = 0;
  const ErrorV1 grid_error =
      make_plan_grid(plan, limits, verify_seam, candidate, validation_work);
  if (grid_error != ErrorV1::None) {
    return grid_error;
  }
  std::uint64_t plan_digest = make_plan_digest(plan, candidate);
  PlanReceiptV1 output{};
  output.domain = plan.domain;
  output.topology = candidate.topology;
  output.width = candidate.width;
  output.height = candidate.height;
  output.spectral_channels = candidate.spectral_channels;
  output.descriptor_hash = candidate.descriptor_hash;
  output.seam_hash = candidate.seam_hash;
  output.sample_count = candidate.sample_count;
  output.plan_digest = plan_digest;
  output.validation_work_units = validation_work;
  receipt = output;
  grid = candidate;
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 raster_index_for(const GridV1 &grid,
                                       const topology::TraversalAddressV1 &address,
                                       std::uint64_t &output) noexcept {
  std::uint64_t pixel = 0;
  if (!checked_multiply(address.v, grid.width, pixel) ||
      !checked_add(pixel, address.u, pixel) ||
      !checked_multiply(pixel, grid.spectral_channels, output) ||
      !checked_add(output, address.channel, output) ||
      output >= grid.sample_count) {
    return ErrorV1::Overflow;
  }
  return ErrorV1::None;
}

[[nodiscard]] topology::TraversalShapeV1 make_shape(const GridV1 &grid) noexcept {
  return {
      .topology = grid.topology,
      .width = grid.width,
      .height = grid.height,
      .channels = grid.spectral_channels,
  };
}

[[nodiscard]] ErrorV1 canonical_address(const GridV1 &grid,
                                        std::uint64_t canonical_index,
                                        topology::TraversalAddressV1 &address) noexcept {
  if (canonical_index >= grid.sample_count) {
    return ErrorV1::InvalidExtent;
  }
  const std::uint64_t pixel = canonical_index / grid.spectral_channels;
  address.u = static_cast<std::uint32_t>(pixel % grid.width);
  address.v = static_cast<std::uint32_t>(pixel / grid.width);
  address.channel = static_cast<std::uint8_t>(canonical_index %
                                                grid.spectral_channels);
  address.orientation = topology::OrientationV1::Normal;
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 make_palette_sample(const PlanV1 &plan, const GridV1 &grid,
                                          std::uint32_t u, std::uint32_t v,
                                          std::uint8_t channel,
                                          std::uint64_t plan_digest,
                                          ColorQ16V1 &output,
                                          std::uint64_t &gamut_operations,
                                          std::uint64_t &accessibility_operations) noexcept {
  if (u >= grid.width || v >= grid.height || channel >= grid.spectral_channels) {
    return ErrorV1::InvalidExtent;
  }
  ColorQ16V1 color = raw_palette_color(plan, grid, u, v, channel, plan_digest);
  color = apply_palette_policy(color, plan.palette, gamut_operations,
                               accessibility_operations);
  color = quantize_color(color, plan.quantization);
  output = color;
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 validate_sample_spans(const GridV1 &grid,
                                            const LimitsV1 &limits,
                                            std::span<const ColorQ16V1> input,
                                            std::span<ColorQ16V1> output,
                                            std::span<ColorQ16V1> scratch) noexcept {
  if (grid.sample_count > std::numeric_limits<std::size_t>::max() ||
      input.size() != static_cast<std::size_t>(grid.sample_count) ||
      output.size() != static_cast<std::size_t>(grid.sample_count) ||
      scratch.size() != static_cast<std::size_t>(grid.sample_count)) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t scratch_bytes = 0;
  if (!checked_multiply(grid.sample_count, sizeof(ColorQ16V1), scratch_bytes)) {
    return ErrorV1::Overflow;
  }
  if (scratch_bytes > limits.maximum_caller_scratch_bytes) {
    return ErrorV1::LimitExceeded;
  }
  const auto scratch_const =
      std::span<const ColorQ16V1>(scratch.data(), scratch.size());
  const auto output_const =
      std::span<const ColorQ16V1>(output.data(), output.size());
  if (ranges_overlap(input, output_const) || ranges_overlap(input, scratch_const) ||
      ranges_overlap(output_const, scratch_const)) {
    return ErrorV1::AliasedBuffer;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 checked_work(const PlanReceiptV1 &plan_receipt,
                                   std::uint64_t per_sample,
                                   std::uint64_t sample_count,
                                   const LimitsV1 &limits,
                                   std::uint64_t &output) noexcept {
  std::uint64_t sample_work = 0;
  if (!checked_multiply(per_sample, sample_count, sample_work) ||
      !checked_add(plan_receipt.validation_work_units, sample_work, output) ||
      output > limits.maximum_work_units) {
    return ErrorV1::LimitExceeded;
  }
  return ErrorV1::None;
}

} // namespace

ErrorV1 inspect_plan_v1(const PlanV1 &plan, const LimitsV1 &limits,
                        PlanReceiptV1 &receipt) noexcept {
  GridV1 grid{};
  PlanReceiptV1 candidate{};
  const ErrorV1 error = inspect_plan_impl(plan, limits, true, grid, candidate);
  if (error != ErrorV1::None) {
    return error;
  }
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 quantize_external_color_v1(double r, double g, double b,
                                   const QuantizationV1 &quantization,
                                   ColorQ16V1 &output) noexcept {
  if (validate_quantization(quantization) != ErrorV1::None ||
      !std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b) || r < 0.0 ||
      r > 1.0 || g < 0.0 || g > 1.0 || b < 0.0 || b > 1.0) {
    return ErrorV1::InvalidSample;
  }
  const auto convert = [](double value) noexcept -> std::uint16_t {
    const double scaled = value * 65'535.0;
    // scaled is finite and bounded by the checks above.  The small epsilon
    // makes exact binary representations of integral endpoints deterministic.
    const auto rounded = static_cast<std::uint32_t>(std::floor(scaled + 0.5));
    return static_cast<std::uint16_t>(std::min<std::uint32_t>(rounded, 65'535U));
  };
  const ColorQ16V1 candidate{
      .r = convert(r), .g = convert(g), .b = convert(b)};
  output = quantize_color(candidate, quantization);
  return ErrorV1::None;
}

ErrorV1 sample_palette_v1(const PlanV1 &plan, const LimitsV1 &limits,
                          std::uint32_t u, std::uint32_t v,
                          std::uint8_t spectral_channel,
                          ColorQ16V1 &output) noexcept {
  GridV1 grid{};
  PlanReceiptV1 plan_receipt{};
  const ErrorV1 plan_error =
      inspect_plan_impl(plan, limits, true, grid, plan_receipt);
  if (plan_error != ErrorV1::None) {
    return plan_error;
  }
  ColorQ16V1 candidate{};
  std::uint64_t gamut_operations = 0;
  std::uint64_t accessibility_operations = 0;
  const ErrorV1 error = make_palette_sample(
      plan, grid, u, v, spectral_channel, plan_receipt.plan_digest, candidate,
      gamut_operations, accessibility_operations);
  if (error != ErrorV1::None) {
    return error;
  }
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 generate_palette_v1(const PlanV1 &plan, const LimitsV1 &limits,
                            std::span<ColorQ16V1> output,
                            const ExecutionControlV1 &control,
                            PaletteReceiptV1 &receipt) noexcept {
  std::uint64_t polls = 0;
  ErrorV1 stop_error = ErrorV1::None;
  if (stopped(control, polls, stop_error)) {
    return stop_error;
  }
  GridV1 grid{};
  PlanReceiptV1 plan_receipt{};
  const ErrorV1 plan_error =
      inspect_plan_impl(plan, limits, true, grid, plan_receipt);
  if (plan_error != ErrorV1::None) {
    return plan_error;
  }
  if (grid.sample_count > std::numeric_limits<std::size_t>::max() ||
      output.size() != static_cast<std::size_t>(grid.sample_count)) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t work_units = 0;
  const ErrorV1 work_error =
      checked_work(plan_receipt, 4U, grid.sample_count, limits, work_units);
  if (work_error != ErrorV1::None) {
    return work_error;
  }

  PaletteReceiptV1 candidate{};
  candidate.domain = plan.domain;
  candidate.topology = grid.topology;
  candidate.width = grid.width;
  candidate.height = grid.height;
  candidate.spectral_channels = grid.spectral_channels;
  candidate.descriptor_hash = grid.descriptor_hash;
  candidate.seam_hash = grid.seam_hash;
  candidate.plan_digest = plan_receipt.plan_digest;
  candidate.sample_count = grid.sample_count;
  candidate.tile_count = plan.tile_sample_capacity == 0U
                             ? 0U
                             : (grid.sample_count + plan.tile_sample_capacity - 1U) /
                                   plan.tile_sample_capacity;
  candidate.peak_internal_bytes = sizeof(ColorQ16V1) + sizeof(PlanReceiptV1);
  candidate.validation_work_units = plan_receipt.validation_work_units;
  candidate.sampling_operations = grid.sample_count;
  candidate.gamut_operations = grid.sample_count;
  candidate.accessibility_operations =
      plan.palette.accessibility == AccessibilityPolicyV1::Unconstrained
          ? 0U
          : grid.sample_count;
  candidate.digest_operations = grid.sample_count;
  candidate.work_units = work_units;
  candidate.cancellation_polls = polls;

  std::uint64_t digest_xor = 0;
  std::uint64_t digest_sum = 0;
  for (std::uint64_t index = 0; index < grid.sample_count; ++index) {
    if ((index & UINT64_C(255)) == 0U &&
        stopped(control, candidate.cancellation_polls, stop_error)) {
      return stop_error;
    }
    const std::uint64_t pixel = index / grid.spectral_channels;
    const auto u = static_cast<std::uint32_t>(pixel % grid.width);
    const auto v = static_cast<std::uint32_t>(pixel / grid.width);
    const auto channel = static_cast<std::uint8_t>(index % grid.spectral_channels);
    ColorQ16V1 color{};
    std::uint64_t gamut_operations = 0;
    std::uint64_t accessibility_operations = 0;
    const ErrorV1 sample_error = make_palette_sample(
        plan, grid, u, v, channel, plan_receipt.plan_digest, color,
        gamut_operations, accessibility_operations);
    if (sample_error != ErrorV1::None) {
      return sample_error;
    }
    output[static_cast<std::size_t>(index)] = color;
    update_commutative_digest(digest_xor, digest_sum, plan_receipt.plan_digest,
                              index, color);
  }
  if (stopped(control, candidate.cancellation_polls, stop_error)) {
    return stop_error;
  }
  candidate.palette_digest = finish_commutative_digest(
      digest_xor, digest_sum, grid.sample_count);
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 generate_palette_tiles_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<ColorQ16V1> caller_scratch, ColorTileSinkV1 sink, void *user,
    const ExecutionControlV1 &control, PaletteReceiptV1 &receipt) noexcept {
  if (sink == nullptr || caller_scratch.empty() ||
      caller_scratch.size() > limits.maximum_tile_samples ||
      caller_scratch.size() > kMaximumTileSamplesV1) {
    return sink == nullptr ? ErrorV1::InvalidBuffer : ErrorV1::LimitExceeded;
  }
  std::uint64_t polls = 0;
  ErrorV1 stop_error = ErrorV1::None;
  if (stopped(control, polls, stop_error)) {
    return stop_error;
  }
  GridV1 grid{};
  PlanReceiptV1 plan_receipt{};
  const ErrorV1 plan_error =
      inspect_plan_impl(plan, limits, true, grid, plan_receipt);
  if (plan_error != ErrorV1::None) {
    return plan_error;
  }
  const std::uint64_t tile_capacity = caller_scratch.size();
  const std::uint64_t tile_count =
      (grid.sample_count + tile_capacity - 1U) / tile_capacity;
  std::uint64_t work_units = 0;
  const ErrorV1 work_error =
      checked_work(plan_receipt, 4U, grid.sample_count, limits, work_units);
  if (work_error != ErrorV1::None) {
    return work_error;
  }
  PaletteReceiptV1 candidate{};
  candidate.domain = plan.domain;
  candidate.topology = grid.topology;
  candidate.width = grid.width;
  candidate.height = grid.height;
  candidate.spectral_channels = grid.spectral_channels;
  candidate.descriptor_hash = grid.descriptor_hash;
  candidate.seam_hash = grid.seam_hash;
  candidate.plan_digest = plan_receipt.plan_digest;
  candidate.sample_count = grid.sample_count;
  candidate.tile_count = tile_count;
  candidate.caller_scratch_bytes = caller_scratch.size_bytes();
  candidate.peak_internal_bytes = sizeof(ColorQ16V1) + sizeof(PlanReceiptV1);
  candidate.validation_work_units = plan_receipt.validation_work_units;
  candidate.sampling_operations = grid.sample_count;
  candidate.gamut_operations = grid.sample_count;
  candidate.accessibility_operations =
      plan.palette.accessibility == AccessibilityPolicyV1::Unconstrained
          ? 0U
          : grid.sample_count;
  candidate.digest_operations = grid.sample_count;
  candidate.work_units = work_units;
  candidate.cancellation_polls = polls;

  std::uint64_t digest_xor = 0;
  std::uint64_t digest_sum = 0;
  for (std::uint64_t first = 0; first < grid.sample_count;
       first += tile_capacity) {
    if (stopped(control, candidate.cancellation_polls, stop_error)) {
      return stop_error;
    }
    const auto count = std::min<std::uint64_t>(tile_capacity,
                                               grid.sample_count - first);
    for (std::uint64_t local = 0; local < count; ++local) {
      const auto index = first + local;
      const std::uint64_t pixel = index / grid.spectral_channels;
      const auto u = static_cast<std::uint32_t>(pixel % grid.width);
      const auto v = static_cast<std::uint32_t>(pixel / grid.width);
      const auto channel =
          static_cast<std::uint8_t>(index % grid.spectral_channels);
      std::uint64_t gamut_operations = 0;
      std::uint64_t accessibility_operations = 0;
      const ErrorV1 sample_error = make_palette_sample(
          plan, grid, u, v, channel, plan_receipt.plan_digest,
          caller_scratch[static_cast<std::size_t>(local)], gamut_operations,
          accessibility_operations);
      if (sample_error != ErrorV1::None) {
        return sample_error;
      }
      update_commutative_digest(
          digest_xor, digest_sum, plan_receipt.plan_digest, index,
          caller_scratch[static_cast<std::size_t>(local)]);
    }
    const ColorTileV1 tile{
        .sequence = first / tile_capacity,
        .first_index = first,
        .samples = std::span<const ColorQ16V1>(
            caller_scratch.data(), static_cast<std::size_t>(count)),
    };
    if (!sink(tile, user)) {
      return ErrorV1::CallbackRejected;
    }
  }
  if (stopped(control, candidate.cancellation_polls, stop_error)) {
    return stop_error;
  }
  candidate.palette_digest = finish_commutative_digest(
      digest_xor, digest_sum, grid.sample_count);
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 transform_v1(const PlanV1 &plan, const LimitsV1 &limits,
                     OperationV1 operation,
                     std::span<const ColorQ16V1> input,
                     std::span<ColorQ16V1> output,
                     std::span<ColorQ16V1> caller_scratch,
                     const ExecutionControlV1 &control,
                     ReceiptV1 &receipt) noexcept {
  if (!valid_operation(operation)) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t polls = 0;
  ErrorV1 stop_error = ErrorV1::None;
  if (stopped(control, polls, stop_error)) {
    return stop_error;
  }
  GridV1 grid{};
  PlanReceiptV1 plan_receipt{};
  const ErrorV1 plan_error =
      inspect_plan_impl(plan, limits, true, grid, plan_receipt);
  if (plan_error != ErrorV1::None) {
    return plan_error;
  }
  const ErrorV1 buffer_error =
      validate_sample_spans(grid, limits, input, output, caller_scratch);
  if (buffer_error != ErrorV1::None) {
    return buffer_error;
  }
  std::uint64_t work_units = 0;
  const ErrorV1 work_error =
      checked_work(plan_receipt, 3U, grid.sample_count, limits, work_units);
  if (work_error != ErrorV1::None) {
    return work_error;
  }
  ReceiptV1 candidate{};
  candidate.domain = plan.domain;
  candidate.operation = operation;
  candidate.topology = grid.topology;
  candidate.quantization_mode = plan.quantization.mode;
  candidate.quantization_step_q16 = plan.quantization.step_q16;
  candidate.maximum_error_q16 =
      plan.quantization.mode == QuantizationModeV1::LosslessExact
          ? 0U
          : static_cast<std::uint16_t>(plan.quantization.step_q16 - 1U);
  candidate.width = grid.width;
  candidate.height = grid.height;
  candidate.spectral_channels = grid.spectral_channels;
  candidate.descriptor_hash = grid.descriptor_hash;
  candidate.seam_hash = grid.seam_hash;
  candidate.plan_digest = plan_receipt.plan_digest;
  candidate.sample_count = grid.sample_count;
  candidate.caller_scratch_bytes = caller_scratch.size_bytes();
  candidate.peak_internal_bytes = sizeof(ColorQ16V1) + sizeof(PlanReceiptV1);
  candidate.validation_work_units = plan_receipt.validation_work_units;
  candidate.mapping_operations = grid.sample_count;
  candidate.colour_operations = grid.sample_count;
  candidate.digest_operations = grid.sample_count;
  candidate.work_units = work_units;
  candidate.cancellation_polls = polls;

  const auto shape = make_shape(grid);
  std::uint64_t canonical_xor = 0;
  std::uint64_t canonical_sum = 0;
  std::uint64_t stream_digest = kFnvOffset;
  for (std::uint64_t index = 0; index < grid.sample_count; ++index) {
    if ((index & UINT64_C(255)) == 0U &&
        stopped(control, candidate.cancellation_polls, stop_error)) {
      return stop_error;
    }
    topology::TraversalAddressV1 address{};
    const auto address_error = topology::traversal_address(shape, index, address);
    if (address_error != topology::ErrorV1::None) {
      return map_topology_error(address_error);
    }
    std::uint64_t raster_index = 0;
    const auto raster_error = raster_index_for(grid, address, raster_index);
    if (raster_error != ErrorV1::None) {
      return raster_error;
    }
    if (operation == OperationV1::Encode) {
      const auto source = input[static_cast<std::size_t>(raster_index)];
      const auto encoded = quantize_color(source, plan.quantization);
      caller_scratch[static_cast<std::size_t>(index)] = encoded;
      update_commutative_digest(canonical_xor, canonical_sum,
                                plan_receipt.plan_digest, raster_index,
                                encoded);
      stream_digest = update_stream_digest(stream_digest, index, encoded);
    } else {
      const auto encoded = input[static_cast<std::size_t>(index)];
      if (!is_canonical_color(encoded, plan.quantization)) {
        return ErrorV1::NonCanonicalSample;
      }
      caller_scratch[static_cast<std::size_t>(raster_index)] = encoded;
      update_commutative_digest(canonical_xor, canonical_sum,
                                plan_receipt.plan_digest, raster_index,
                                encoded);
      stream_digest = update_stream_digest(stream_digest, index, encoded);
    }
  }
  if (stopped(control, candidate.cancellation_polls, stop_error)) {
    return stop_error;
  }
  std::copy(caller_scratch.begin(), caller_scratch.end(), output.begin());
  candidate.canonical_digest = finish_commutative_digest(
      canonical_xor, canonical_sum, grid.sample_count);
  candidate.stream_digest = stream_digest;
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 encode_tiles_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<const ColorQ16V1> canonical_input,
    std::span<ColorQ16V1> caller_scratch, ColorTileSinkV1 sink, void *user,
    const ExecutionControlV1 &control, ReceiptV1 &receipt) noexcept {
  if (sink == nullptr || caller_scratch.empty() ||
      caller_scratch.size() > limits.maximum_tile_samples ||
      caller_scratch.size() > kMaximumTileSamplesV1) {
    return sink == nullptr ? ErrorV1::InvalidBuffer : ErrorV1::LimitExceeded;
  }
  std::uint64_t polls = 0;
  ErrorV1 stop_error = ErrorV1::None;
  if (stopped(control, polls, stop_error)) {
    return stop_error;
  }
  GridV1 grid{};
  PlanReceiptV1 plan_receipt{};
  const ErrorV1 plan_error =
      inspect_plan_impl(plan, limits, true, grid, plan_receipt);
  if (plan_error != ErrorV1::None) {
    return plan_error;
  }
  if (grid.sample_count > std::numeric_limits<std::size_t>::max() ||
      canonical_input.size() != static_cast<std::size_t>(grid.sample_count) ||
      ranges_overlap(canonical_input,
                     std::span<const ColorQ16V1>(caller_scratch.data(),
                                                 caller_scratch.size()))) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t work_units = 0;
  const ErrorV1 work_error =
      checked_work(plan_receipt, 3U, grid.sample_count, limits, work_units);
  if (work_error != ErrorV1::None) {
    return work_error;
  }
  const std::uint64_t tile_capacity = caller_scratch.size();
  const std::uint64_t tile_count =
      (grid.sample_count + tile_capacity - 1U) / tile_capacity;
  ReceiptV1 candidate{};
  candidate.domain = plan.domain;
  candidate.operation = OperationV1::Encode;
  candidate.topology = grid.topology;
  candidate.quantization_mode = plan.quantization.mode;
  candidate.quantization_step_q16 = plan.quantization.step_q16;
  candidate.maximum_error_q16 =
      plan.quantization.mode == QuantizationModeV1::LosslessExact
          ? 0U
          : static_cast<std::uint16_t>(plan.quantization.step_q16 - 1U);
  candidate.width = grid.width;
  candidate.height = grid.height;
  candidate.spectral_channels = grid.spectral_channels;
  candidate.descriptor_hash = grid.descriptor_hash;
  candidate.seam_hash = grid.seam_hash;
  candidate.plan_digest = plan_receipt.plan_digest;
  candidate.sample_count = grid.sample_count;
  candidate.tile_count = tile_count;
  candidate.caller_scratch_bytes = caller_scratch.size_bytes();
  candidate.peak_internal_bytes = sizeof(ColorQ16V1) + sizeof(PlanReceiptV1);
  candidate.validation_work_units = plan_receipt.validation_work_units;
  candidate.mapping_operations = grid.sample_count;
  candidate.colour_operations = grid.sample_count;
  candidate.digest_operations = grid.sample_count;
  candidate.work_units = work_units;
  candidate.cancellation_polls = polls;
  std::uint64_t canonical_xor = 0;
  std::uint64_t canonical_sum = 0;
  std::uint64_t stream_digest = kFnvOffset;
  const auto shape = make_shape(grid);
  for (std::uint64_t first = 0; first < grid.sample_count;
       first += tile_capacity) {
    if (stopped(control, candidate.cancellation_polls, stop_error)) {
      return stop_error;
    }
    const auto count = std::min<std::uint64_t>(tile_capacity,
                                               grid.sample_count - first);
    for (std::uint64_t local = 0; local < count; ++local) {
      const auto index = first + local;
      topology::TraversalAddressV1 address{};
      const auto address_error = topology::traversal_address(shape, index, address);
      if (address_error != topology::ErrorV1::None) {
        return map_topology_error(address_error);
      }
      std::uint64_t raster_index = 0;
      const auto raster_error = raster_index_for(grid, address, raster_index);
      if (raster_error != ErrorV1::None) {
        return raster_error;
      }
      const auto encoded = quantize_color(
          canonical_input[static_cast<std::size_t>(raster_index)],
          plan.quantization);
      caller_scratch[static_cast<std::size_t>(local)] = encoded;
      update_commutative_digest(canonical_xor, canonical_sum,
                                plan_receipt.plan_digest, raster_index,
                                encoded);
      stream_digest = update_stream_digest(stream_digest, index, encoded);
    }
    const ColorTileV1 tile{
        .sequence = first / tile_capacity,
        .first_index = first,
        .samples = std::span<const ColorQ16V1>(
            caller_scratch.data(), static_cast<std::size_t>(count)),
    };
    if (!sink(tile, user)) {
      return ErrorV1::CallbackRejected;
    }
  }
  if (stopped(control, candidate.cancellation_polls, stop_error)) {
    return stop_error;
  }
  candidate.canonical_digest = finish_commutative_digest(
      canonical_xor, canonical_sum, grid.sample_count);
  candidate.stream_digest = stream_digest;
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 seek_v1(const PlanV1 &plan, const LimitsV1 &limits,
               OperationV1 operation, std::span<const ColorQ16V1> samples,
               std::uint64_t logical_index, ColorQ16V1 &output) noexcept {
  if (!valid_operation(operation)) {
    return ErrorV1::InvalidBuffer;
  }
  GridV1 grid{};
  PlanReceiptV1 ignored_receipt{};
  const ErrorV1 plan_error =
      inspect_plan_impl(plan, limits, false, grid, ignored_receipt);
  if (plan_error != ErrorV1::None) {
    return plan_error;
  }
  if (grid.sample_count > std::numeric_limits<std::size_t>::max() ||
      samples.size() != static_cast<std::size_t>(grid.sample_count) ||
      logical_index >= grid.sample_count) {
    return ErrorV1::InvalidBuffer;
  }
  const auto shape = make_shape(grid);
  if (operation == OperationV1::Encode) {
    // Encode seek addresses one encoded traversal position and reads its
    // canonical source.  traversal_address is O(1).
    topology::TraversalAddressV1 address{};
    const auto address_error = topology::traversal_address(shape, logical_index,
                                                            address);
    if (address_error != topology::ErrorV1::None) {
      return map_topology_error(address_error);
    }
    std::uint64_t raster_index = 0;
    const auto raster_error = raster_index_for(grid, address, raster_index);
    if (raster_error != ErrorV1::None) {
      return raster_error;
    }
    output = quantize_color(samples[static_cast<std::size_t>(raster_index)],
                            plan.quantization);
    return ErrorV1::None;
  }

  // Decode seek addresses one canonical raster position and finds its encoded
  // index by the existing inverse topology arithmetic.  Two orientation
  // probes are constant time and avoid tile enumeration.
  topology::TraversalAddressV1 canonical{};
  const ErrorV1 canonical_error = canonical_address(grid, logical_index, canonical);
  if (canonical_error != ErrorV1::None) {
    return canonical_error;
  }
  std::uint64_t encoded_index = 0;
  canonical.orientation = topology::OrientationV1::Normal;
  auto index_error = topology::traversal_index(shape, canonical, encoded_index);
  if (index_error != topology::ErrorV1::None) {
    canonical.orientation = topology::OrientationV1::Reflected;
    index_error = topology::traversal_index(shape, canonical, encoded_index);
  }
  if (index_error != topology::ErrorV1::None ||
      !is_canonical_color(samples[static_cast<std::size_t>(encoded_index)],
                          plan.quantization)) {
    return index_error == topology::ErrorV1::None ? ErrorV1::NonCanonicalSample
                                                   : map_topology_error(index_error);
  }
  output = samples[static_cast<std::size_t>(encoded_index)];
  return ErrorV1::None;
}

const char *error_name_v1(ErrorV1 error) noexcept {
  switch (error) {
  case ErrorV1::None:
    return "none";
  case ErrorV1::InvalidIdentity:
    return "invalid-identity";
  case ErrorV1::UnsupportedVersion:
    return "unsupported-version";
  case ErrorV1::InvalidDomain:
    return "invalid-domain";
  case ErrorV1::InvalidTopology:
    return "invalid-topology";
  case ErrorV1::InvalidExtent:
    return "invalid-extent";
  case ErrorV1::InvalidSpectralChannels:
    return "invalid-spectral-channels";
  case ErrorV1::InvalidPolicy:
    return "invalid-policy";
  case ErrorV1::InvalidQuantization:
    return "invalid-quantization";
  case ErrorV1::InvalidSample:
    return "invalid-sample";
  case ErrorV1::NonCanonicalSample:
    return "non-canonical-sample";
  case ErrorV1::InvalidBuffer:
    return "invalid-buffer";
  case ErrorV1::AliasedBuffer:
    return "aliased-buffer";
  case ErrorV1::Overflow:
    return "overflow";
  case ErrorV1::LimitExceeded:
    return "limit-exceeded";
  case ErrorV1::SeamMismatch:
    return "seam-mismatch";
  case ErrorV1::Cancelled:
    return "cancelled";
  case ErrorV1::DeadlineExceeded:
    return "deadline-exceeded";
  case ErrorV1::CallbackRejected:
    return "callback-rejected";
  }
  return "unknown";
}

} // namespace latticewake::codec::spectral::mobius::v1
