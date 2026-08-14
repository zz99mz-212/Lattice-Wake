#include "audio/codec/mobius/v1/mobius_audio_codec_v1.hpp"

#include <algorithm>
#include <limits>
#include <type_traits>

namespace latticewake::audio::codec::mobius_v1 {
namespace {

namespace CanonicalMobius = latticewake::codec::mobius;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::int64_t kMaximumCoefficientMagnitude = INT64_C(1) << 34U;
constexpr std::int64_t kMaximumPcmMagnitude = INT64_C(1) << 31U;

[[nodiscard]] constexpr bool checked_multiply(std::uint64_t left,
                                              std::uint64_t right,
                                              std::uint64_t &output) noexcept {
  if (left != 0 &&
      right > std::numeric_limits<std::uint64_t>::max() / left) {
    return false;
  }
  output = left * right;
  return true;
}

[[nodiscard]] constexpr bool checked_add(std::uint64_t left,
                                          std::uint64_t right,
                                          std::uint64_t &output) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    return false;
  }
  output = left + right;
  return true;
}

[[nodiscard]] constexpr bool valid_topology(TopologyV1 topology) noexcept {
  return topology == TopologyV1::Planar || topology == TopologyV1::Mobius;
}

[[nodiscard]] constexpr OrientationV1
toggle_orientation(OrientationV1 orientation) noexcept {
  return orientation == OrientationV1::Normal ? OrientationV1::Reflected
                                              : OrientationV1::Normal;
}

[[nodiscard]] constexpr std::uint16_t
reflect_spatial(std::uint16_t spatial, std::uint16_t count) noexcept {
  return static_cast<std::uint16_t>(count - 1U - spatial);
}

[[nodiscard]] bool stopped(const ExecutionControlV1 &control,
                           std::uint64_t &polls) noexcept {
  ++polls;
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed)) {
    return true;
  }
  return control.has_deadline &&
         std::chrono::steady_clock::now() >= control.deadline;
}

template <typename Left, typename Right>
[[nodiscard]] bool ranges_overlap(std::span<Left> left,
                                  std::span<Right> right) noexcept {
  if (left.empty() || right.empty()) {
    return false;
  }
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left.data());
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right.data());
  constexpr std::uintptr_t maximum =
      std::numeric_limits<std::uintptr_t>::max();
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

[[nodiscard]] bool coefficient_in_range(const ComplexQ31V1 &coefficient) noexcept {
  return coefficient.real_q31 >= -kMaximumCoefficientMagnitude &&
         coefficient.real_q31 <= kMaximumCoefficientMagnitude &&
         coefficient.imaginary_q31 >= -kMaximumCoefficientMagnitude &&
         coefficient.imaginary_q31 <= kMaximumCoefficientMagnitude;
}

[[nodiscard]] bool pcm_in_range(std::int64_t sample) noexcept {
  return sample >= -kMaximumPcmMagnitude && sample < kMaximumPcmMagnitude;
}

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename Integer>
void hash_integer(std::uint64_t &hash, Integer value) noexcept {
  using Unsigned = std::make_unsigned_t<Integer>;
  const auto encoded = static_cast<Unsigned>(value);
  for (std::size_t byte = 0; byte < sizeof(Unsigned); ++byte) {
    const auto shift = static_cast<unsigned int>(byte * 8U);
    hash_byte(hash,
              static_cast<std::uint8_t>((encoded >> shift) & Unsigned{0xff}));
  }
}

[[nodiscard]] constexpr bool valid_orientation(OrientationV1 orientation) noexcept {
  return orientation == OrientationV1::Normal ||
         orientation == OrientationV1::Reflected;
}

[[nodiscard]] ErrorV1 dimensions(const PlanV1 &plan, std::uint16_t &full_bins,
                                 std::uint64_t &pcm_samples,
                                 std::uint64_t &emitted_coefficients,
                                 std::uint64_t &full_coefficients) noexcept {
  std::uint64_t metadata_hash = 0;
  const auto metadata_error = CanonicalMobius::validate_audio_metadata(
      plan.metadata, metadata_hash);
  if (metadata_error != CanonicalMobius::ErrorV1::None) {
    return ErrorV1::InvalidMetadata;
  }
  if (!valid_topology(plan.metadata.topology)) {
    return ErrorV1::InvalidPlan;
  }
  if (plan.metadata.time_bin_count == 0 ||
      plan.metadata.time_bin_count > kMaximumTimeBinsV1) {
    return ErrorV1::InvalidExtent;
  }
  const auto positive_bins = plan.metadata.frequency_bin_count;
  if (positive_bins < kMinimumPositiveFrequencyBinsV1 ||
      positive_bins > kMaximumPositiveFrequencyBinsV1) {
    return ErrorV1::InvalidFrequencyBins;
  }
  const auto computed_full = static_cast<std::uint32_t>(positive_bins - 1U) *
                             2U;
  if (computed_full > std::numeric_limits<std::uint16_t>::max()) {
    return ErrorV1::Overflow;
  }
  full_bins = static_cast<std::uint16_t>(computed_full);
  if (plan.spatial_channel_count == 0 ||
      plan.spatial_channel_count > kMaximumSpatialChannelsV1) {
    return ErrorV1::InvalidSpatialChannelCount;
  }
  if (plan.phase_origin_bin >= full_bins) {
    return ErrorV1::InvalidPlan;
  }
  if (plan.metadata.topology == TopologyV1::Mobius &&
      plan.metadata.phase_policy != PhasePolicyV1::ConjugateOnTwist) {
    // A declared arbitrary phase rotation is not silently approximated in
    // this exact fixed-point lane.  The metadata remains available to a
    // later version that supplies a bounded rotation table.
    return ErrorV1::InvalidPlan;
  }
  if (plan.metadata.topology == TopologyV1::Planar &&
      plan.metadata.phase_policy != PhasePolicyV1::PreserveComplex) {
    return ErrorV1::InvalidPlan;
  }
  if (plan.maximum_coefficients_per_tile == 0 ||
      plan.maximum_coefficients_per_tile > kMaximumCoefficientsPerTileV1) {
    return ErrorV1::InvalidTileBudget;
  }
  if (plan.quantization_mode == QuantizationModeV1::LosslessExact) {
    if (plan.quantization_step_q31 != 1 ||
        plan.declared_maximum_absolute_error_q31 != 0) {
      return ErrorV1::InvalidQuantization;
    }
  } else if (plan.quantization_mode == QuantizationModeV1::BoundedError) {
    if (plan.quantization_step_q31 < 2 ||
        plan.quantization_step_q31 > kMaximumQuantizationStepQ31V1 ||
        plan.declared_maximum_absolute_error_q31 <
            plan.quantization_step_q31) {
      return ErrorV1::InvalidQuantization;
    }
  } else {
    return ErrorV1::InvalidQuantization;
  }

  std::uint64_t blocks_x_full = 0;
  std::uint64_t blocks_x_positive = 0;
  if (!checked_multiply(plan.metadata.time_bin_count, full_bins,
                        blocks_x_full) ||
      !checked_multiply(blocks_x_full, plan.spatial_channel_count,
                        pcm_samples) ||
      !checked_multiply(plan.metadata.time_bin_count, positive_bins,
                        blocks_x_positive) ||
      !checked_multiply(blocks_x_positive, plan.spatial_channel_count,
                        emitted_coefficients)) {
    return ErrorV1::Overflow;
  }
  full_coefficients = pcm_samples;
  if (emitted_coefficients == 0 ||
      emitted_coefficients > kMaximumEmittedCoefficientsV1) {
    return ErrorV1::LimitExceeded;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 validate_budget(const HardwareBudgetV1 &budget,
                                      const PlanV1 &plan) noexcept {
  if (budget.maximum_coefficients_per_tile == 0 ||
      budget.maximum_coefficients_per_tile >
          kMaximumCoefficientsPerTileV1 ||
      budget.maximum_scratch_bytes == 0 ||
      budget.maximum_scratch_bytes > kMaximumScratchBytesV1 ||
      budget.worker_count == 0) {
    return ErrorV1::InvalidTileBudget;
  }
  if (plan.maximum_coefficients_per_tile == 0 ||
      plan.maximum_coefficients_per_tile > kMaximumCoefficientsPerTileV1) {
    return ErrorV1::InvalidTileBudget;
  }
  return ErrorV1::None;
}

[[nodiscard]] std::uint32_t tile_capacity(const PlanV1 &plan,
                                          const HardwareBudgetV1 &budget) noexcept {
  return std::min(plan.maximum_coefficients_per_tile,
                  budget.maximum_coefficients_per_tile);
}

[[nodiscard]] bool chart_reflected(const PlanV1 &plan,
                                   std::uint16_t frequency_bin,
                                   std::uint16_t full_bins) noexcept {
  return plan.metadata.topology == TopologyV1::Mobius &&
         static_cast<std::uint32_t>(plan.phase_origin_bin) + frequency_bin >=
             full_bins;
}

[[nodiscard]] ComplexQ31V1 canonical_positive_coefficient(
    const PlanV1 &plan, std::span<const std::int32_t> pcm,
    std::uint16_t full_bins, std::uint16_t positive_bins,
    std::uint16_t time_bin, std::uint16_t frequency_bin,
    std::uint16_t spatial_channel) noexcept {
  const auto spatial_count = plan.spatial_channel_count;
  const auto block_offset =
      (static_cast<std::uint64_t>(time_bin) * full_bins) * spatial_count;
  if (frequency_bin == 0) {
    return {.real_q31 = pcm[block_offset + spatial_channel],
            .imaginary_q31 = 0};
  }
  if (frequency_bin == positive_bins - 1U) {
    return {.real_q31 =
                pcm[block_offset + spatial_count + spatial_channel],
            .imaginary_q31 = 0};
  }
  const auto first_sample = static_cast<std::uint64_t>(frequency_bin) * 2U;
  const auto first_offset = block_offset + first_sample * spatial_count +
                            spatial_channel;
  const auto first = static_cast<std::int64_t>(pcm[first_offset]);
  const auto second = static_cast<std::int64_t>(pcm[first_offset + spatial_count]);
  return {.real_q31 = first + second, .imaginary_q31 = second};
}

[[nodiscard]] bool add_or_subtract_fits(std::int64_t left, std::int64_t right,
                                        std::int64_t &output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right)) {
    return false;
  }
  output = left + right;
  return true;
}

[[nodiscard]] bool quantize(std::int64_t value, std::int64_t step,
                            std::int64_t &output) noexcept {
  if (step <= 0) {
    return false;
  }
  if (step == 1) {
    output = value;
    return true;
  }
  std::int64_t quotient = value / step;
  const std::int64_t remainder = value % step;
  if (remainder != 0) {
    const auto magnitude = remainder < 0 ? -remainder : remainder;
    if (magnitude * 2 >= step) {
      quotient += value < 0 ? -1 : 1;
    }
  }
  if ((quotient > 0 && quotient > std::numeric_limits<std::int64_t>::max() /
                              step) ||
      (quotient < 0 && quotient < std::numeric_limits<std::int64_t>::min() /
                              step)) {
    return false;
  }
  output = quotient * step;
  return coefficient_in_range({.real_q31 = output, .imaginary_q31 = 0});
}

[[nodiscard]] ErrorV1 validate_sidebands(
    std::span<const SemanticSidebandV1> sidebands, const LayoutV1 &layout,
    std::uint64_t &operations) noexcept {
  if (sidebands.size() > kMaximumSemanticSidebandsV1) {
    return ErrorV1::LimitExceeded;
  }
  for (std::size_t index = 0; index < sidebands.size(); ++index) {
    ++operations;
    const auto &sideband = sidebands[index];
    if (sideband.source_id == 0 ||
        (sideband.caption_id == 0 && sideband.haptic_pattern_id == 0 &&
         sideband.visual_cue_id == 0) ||
        sideband.time_bin >= layout.time_bin_count ||
        sideband.spatial_channel >= layout.spatial_channel_count) {
      return ErrorV1::InvalidSideband;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      ++operations;
      const auto &other = sidebands[prior];
      if (other.source_id == sideband.source_id &&
          other.time_bin == sideband.time_bin &&
          other.spatial_channel == sideband.spatial_channel) {
        return ErrorV1::DuplicateSideband;
      }
    }
    if (index != 0) {
      const auto &prior = sidebands[index - 1U];
      if (prior.source_id > sideband.source_id ||
          (prior.source_id == sideband.source_id &&
           prior.time_bin > sideband.time_bin) ||
          (prior.source_id == sideband.source_id &&
           prior.time_bin == sideband.time_bin &&
           prior.spatial_channel >= sideband.spatial_channel)) {
        return ErrorV1::InvalidSideband;
      }
    }
  }
  return ErrorV1::None;
}

[[nodiscard]] std::uint64_t hash_coefficients(
    std::span<const ComplexQ31V1> coefficients,
    std::span<const SemanticSidebandV1> sidebands) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (const auto &coefficient : coefficients) {
    hash_integer(hash, coefficient.real_q31);
    hash_integer(hash, coefficient.imaginary_q31);
  }
  for (const auto &sideband : sidebands) {
    hash_integer(hash, sideband.source_id);
    hash_integer(hash, sideband.caption_id);
    hash_integer(hash, sideband.haptic_pattern_id);
    hash_integer(hash, sideband.visual_cue_id);
    hash_integer(hash, sideband.time_bin);
    hash_integer(hash, sideband.spatial_channel);
    hash_integer(hash, sideband.priority);
    hash_integer(hash, static_cast<std::uint8_t>(sideband.accessibility_critical));
  }
  return hash;
}

[[nodiscard]] ErrorV1 validate_scratch_budget(
    std::uint64_t payload_bytes, std::size_t sideband_count,
    std::uint64_t maximum_scratch_bytes) noexcept {
  std::uint64_t sideband_bytes = 0;
  std::uint64_t scratch_bytes = 0;
  if (!checked_multiply(sideband_count, sizeof(SemanticSidebandV1),
                        sideband_bytes) ||
      !checked_add(payload_bytes, sideband_bytes, scratch_bytes) ||
      scratch_bytes > maximum_scratch_bytes ||
      scratch_bytes > kMaximumScratchBytesV1) {
    return ErrorV1::LimitExceeded;
  }
  return ErrorV1::None;
}

void fill_common_receipt(const LayoutV1 &layout, const PlanV1 &plan,
                         const HardwareBudgetV1 &budget,
                         std::size_t sideband_count,
                         ReceiptV1 &receipt) noexcept {
  receipt = {};
  receipt.requested_backend = budget.requested_backend;
  receipt.executed_backend = select_backend(budget, receipt.fallback_reason);
  receipt.topology = layout.topology;
  receipt.seam_orientation = layout.seam_orientation;
  receipt.quantization_mode = plan.quantization_mode;
  receipt.metadata_hash = layout.metadata_hash;
  receipt.input_sample_count = layout.pcm_sample_count;
  receipt.emitted_coefficient_count = layout.emitted_coefficient_count;
  receipt.full_hermitian_coefficient_count =
      layout.full_hermitian_coefficient_count;
  receipt.tile_count = layout.tile_count;
  receipt.semantic_sideband_count = static_cast<std::uint32_t>(sideband_count);
  receipt.peak_scratch_bytes =
      layout.emitted_coefficient_count * sizeof(ComplexQ31V1) +
      static_cast<std::uint64_t>(sideband_count) * sizeof(SemanticSidebandV1);
  receipt.guaranteed_maximum_absolute_error_q31 =
      plan.quantization_mode == QuantizationModeV1::LosslessExact
          ? 0
          : plan.quantization_step_q31;
  receipt.seam_roundtrip_verified = true;
}

[[nodiscard]] ErrorV1 validate_tile_descriptor(
    const PlanV1 &plan, const HardwareBudgetV1 &budget,
    const TileDescriptorV1 &tile, const LayoutV1 &layout) noexcept {
  TileDescriptorV1 expected{};
  if (const auto error = tile_descriptor(plan, budget, tile.sequence, expected);
      error != ErrorV1::None) {
    return error;
  }
  if (!(expected == tile) || tile.coefficient_count == 0 ||
      tile.first_coefficient >= layout.emitted_coefficient_count ||
      static_cast<std::uint64_t>(tile.coefficient_count) >
          layout.emitted_coefficient_count - tile.first_coefficient) {
    return ErrorV1::InvalidBuffer;
  }
  return ErrorV1::None;
}

void fill_tile_receipt(const LayoutV1 &layout, const PlanV1 &plan,
                       const HardwareBudgetV1 &budget,
                       const TileDescriptorV1 &tile,
                       ReceiptV1 &receipt) noexcept {
  fill_common_receipt(layout, plan, budget, 0, receipt);
  receipt.tile_sequence = tile.sequence;
  receipt.tile_first_coefficient = tile.first_coefficient;
  receipt.tile_coefficient_count = tile.coefficient_count;
  receipt.peak_scratch_bytes =
      static_cast<std::uint64_t>(tile.coefficient_count) *
      sizeof(ComplexQ31V1);
}

[[nodiscard]] ErrorV1 check_encode_aliases(const EncodeRequestV1 &request,
                                           std::size_t sideband_count) noexcept {
  const auto coefficients = request.output_coefficients.first(
      static_cast<std::size_t>(request.output_coefficients.size()));
  const auto scratch_coefficients = request.caller_scratch_coefficients.first(
      static_cast<std::size_t>(request.caller_scratch_coefficients.size()));
  const auto output_sidebands = request.output_sidebands.first(sideband_count);
  const auto scratch_sidebands =
      request.caller_scratch_sidebands.first(sideband_count);
  if (ranges_overlap(coefficients, scratch_coefficients) ||
      ranges_overlap(coefficients, request.pcm_q31) ||
      ranges_overlap(coefficients, request.semantic_sidebands) ||
      ranges_overlap(coefficients, output_sidebands) ||
      ranges_overlap(coefficients, scratch_sidebands) ||
      ranges_overlap(scratch_coefficients, request.pcm_q31) ||
      ranges_overlap(scratch_coefficients, request.semantic_sidebands) ||
      ranges_overlap(scratch_coefficients, output_sidebands) ||
      ranges_overlap(scratch_coefficients, scratch_sidebands) ||
      ranges_overlap(output_sidebands, request.semantic_sidebands) ||
      ranges_overlap(output_sidebands, scratch_sidebands) ||
      ranges_overlap(scratch_sidebands, request.semantic_sidebands)) {
    return ErrorV1::AliasedBuffer;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 check_decode_aliases(const DecodeRequestV1 &request,
                                           std::size_t sideband_count) noexcept {
  const auto input_coefficients = request.input_coefficients;
  const auto output_pcm = request.output_pcm_q31;
  const auto scratch_pcm = request.caller_scratch_pcm_q31;
  const auto output_sidebands = request.output_sidebands.first(sideband_count);
  const auto scratch_sidebands =
      request.caller_scratch_sidebands.first(sideband_count);
  if (ranges_overlap(input_coefficients, output_pcm) ||
      ranges_overlap(input_coefficients, scratch_pcm) ||
      ranges_overlap(input_coefficients, output_sidebands) ||
      ranges_overlap(input_coefficients, scratch_sidebands) ||
      ranges_overlap(output_pcm, scratch_pcm) ||
      ranges_overlap(output_pcm, request.input_sidebands) ||
      ranges_overlap(output_pcm, output_sidebands) ||
      ranges_overlap(output_pcm, scratch_sidebands) ||
      ranges_overlap(scratch_pcm, request.input_sidebands) ||
      ranges_overlap(scratch_pcm, output_sidebands) ||
      ranges_overlap(scratch_pcm, scratch_sidebands) ||
      ranges_overlap(output_sidebands, request.input_sidebands) ||
      ranges_overlap(output_sidebands, scratch_sidebands) ||
      ranges_overlap(scratch_sidebands, request.input_sidebands)) {
    return ErrorV1::AliasedBuffer;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 validate_positive_coefficients(
    const LayoutV1 &layout, std::span<const ComplexQ31V1> coefficients,
    std::uint64_t &operations) noexcept {
  for (std::uint64_t index = 0; index < layout.emitted_coefficient_count;
       ++index) {
    ++operations;
    const auto &coefficient = coefficients[static_cast<std::size_t>(index)];
    if (!coefficient_in_range(coefficient)) {
      return ErrorV1::InvalidCoefficient;
    }
    const auto frequency = static_cast<std::uint16_t>(
        (index / layout.spatial_channel_count) %
        layout.positive_frequency_bin_count);
    if ((frequency == 0 ||
         frequency == layout.positive_frequency_bin_count - 1U) &&
        coefficient.imaginary_q31 != 0) {
      return ErrorV1::HermitianViolation;
    }
  }
  return ErrorV1::None;
}

} // namespace

ErrorV1 build_layout(const PlanV1 &plan, const HardwareBudgetV1 &budget,
                     LayoutV1 &output) noexcept {
  LayoutV1 candidate{};
  std::uint16_t full_bins = 0;
  std::uint64_t pcm_samples = 0;
  std::uint64_t emitted_coefficients = 0;
  std::uint64_t full_coefficients = 0;
  const auto dimensions_error = dimensions(
      plan, full_bins, pcm_samples, emitted_coefficients, full_coefficients);
  if (dimensions_error != ErrorV1::None) {
    return dimensions_error;
  }
  const auto budget_error = validate_budget(budget, plan);
  if (budget_error != ErrorV1::None) {
    return budget_error;
  }
  const auto capacity = tile_capacity(plan, budget);
  if (capacity == 0) {
    return ErrorV1::InvalidTileBudget;
  }
  candidate.topology = plan.metadata.topology;
  candidate.seam_orientation = plan.metadata.topology == TopologyV1::Mobius
                                   ? OrientationV1::Reflected
                                   : OrientationV1::Normal;
  candidate.time_bin_count = plan.metadata.time_bin_count;
  candidate.positive_frequency_bin_count = plan.metadata.frequency_bin_count;
  candidate.full_frequency_bin_count = full_bins;
  candidate.spatial_channel_count = plan.spatial_channel_count;
  candidate.pcm_sample_count = pcm_samples;
  candidate.emitted_coefficient_count = emitted_coefficients;
  candidate.full_hermitian_coefficient_count = full_coefficients;
  const auto tile_count64 =
      (emitted_coefficients + capacity - 1U) / capacity;
  if (tile_count64 > std::numeric_limits<std::uint32_t>::max()) {
    return ErrorV1::LimitExceeded;
  }
  candidate.tile_count = static_cast<std::uint32_t>(tile_count64);
  std::uint64_t metadata_hash = 0;
  if (CanonicalMobius::validate_audio_metadata(plan.metadata, metadata_hash) !=
      CanonicalMobius::ErrorV1::None) {
    return ErrorV1::InvalidMetadata;
  }
  candidate.metadata_hash = metadata_hash;
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 coefficient_address(const PlanV1 &plan, std::uint64_t linear_index,
                            CoefficientAddressV1 &output) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(plan, {}, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (linear_index >= layout.emitted_coefficient_count) {
    return ErrorV1::OutOfBounds;
  }
  const auto spatial = static_cast<std::uint16_t>(
      linear_index % layout.spatial_channel_count);
  const auto frequency_index = linear_index / layout.spatial_channel_count;
  const auto frequency = static_cast<std::uint16_t>(
      frequency_index % layout.positive_frequency_bin_count);
  const auto time = static_cast<std::uint16_t>(
      frequency_index / layout.positive_frequency_bin_count);
  CoefficientAddressV1 candidate{
      .time_bin = time,
      .frequency_bin = frequency,
      .spatial_channel = spatial,
      .orientation = chart_reflected(plan, frequency,
                                     layout.full_frequency_bin_count)
                         ? OrientationV1::Reflected
                         : OrientationV1::Normal,
  };
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 coefficient_index(const PlanV1 &plan,
                          const CoefficientAddressV1 &address,
                          std::uint64_t &output) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(plan, {}, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (address.time_bin >= layout.time_bin_count ||
      address.frequency_bin >= layout.positive_frequency_bin_count ||
      address.spatial_channel >= layout.spatial_channel_count ||
      !valid_orientation(address.orientation)) {
    return ErrorV1::OutOfBounds;
  }
  const auto expected =
      chart_reflected(plan, address.frequency_bin,
                      layout.full_frequency_bin_count)
          ? OrientationV1::Reflected
          : OrientationV1::Normal;
  if (address.orientation != expected) {
    return ErrorV1::SeamMismatch;
  }
  std::uint64_t index = 0;
  if (!checked_multiply(address.time_bin,
                        layout.positive_frequency_bin_count, index) ||
      !checked_add(index, address.frequency_bin, index) ||
      !checked_multiply(index, layout.spatial_channel_count, index) ||
      !checked_add(index, address.spatial_channel, index) ||
      index >= layout.emitted_coefficient_count) {
    return ErrorV1::Overflow;
  }
  output = index;
  return ErrorV1::None;
}

ErrorV1 tile_descriptor(const PlanV1 &plan, const HardwareBudgetV1 &budget,
                        std::uint32_t sequence,
                        TileDescriptorV1 &output) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(plan, budget, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (sequence >= layout.tile_count) {
    return ErrorV1::OutOfBounds;
  }
  const auto capacity = tile_capacity(plan, budget);
  const auto first = static_cast<std::uint64_t>(sequence) * capacity;
  const auto remaining = layout.emitted_coefficient_count - first;
  const auto count = std::min<std::uint64_t>(capacity, remaining);
  TileDescriptorV1 candidate{
      .sequence = sequence,
      .first_coefficient = first,
      .coefficient_count = static_cast<std::uint32_t>(count),
  };
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 normalize_phase_coordinate(const PlanV1 &plan,
                                   std::int64_t lifted_phase,
                                   std::int64_t lifted_spatial,
                                   PhaseAddressV1 &output) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(plan, {}, layout);
      error != ErrorV1::None) {
    return error;
  }
  const auto modulus = static_cast<std::int64_t>(layout.full_frequency_bin_count);
  std::int64_t phase_quotient = lifted_phase / modulus;
  std::int64_t phase_remainder = lifted_phase % modulus;
  if (phase_remainder < 0) {
    phase_remainder += modulus;
    --phase_quotient;
  }
  const auto spatial_modulus =
      static_cast<std::int64_t>(layout.spatial_channel_count);
  std::int64_t spatial_remainder = lifted_spatial % spatial_modulus;
  if (spatial_remainder < 0) {
    spatial_remainder += spatial_modulus;
  }
  auto spatial = static_cast<std::uint16_t>(spatial_remainder);
  auto orientation = OrientationV1::Normal;
  if (plan.metadata.topology == TopologyV1::Mobius &&
      (phase_quotient % 2 != 0)) {
    spatial = reflect_spatial(spatial, layout.spatial_channel_count);
    orientation = OrientationV1::Reflected;
  }
  output = {.phase_bin = static_cast<std::uint16_t>(phase_remainder),
            .spatial_channel = spatial,
            .orientation = orientation};
  return ErrorV1::None;
}

ErrorV1 step_phase(const PlanV1 &plan, const PhaseAddressV1 &origin,
                  bool forward, PhaseAddressV1 &output) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(plan, {}, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (origin.phase_bin >= layout.full_frequency_bin_count ||
      origin.spatial_channel >= layout.spatial_channel_count ||
      !valid_orientation(origin.orientation)) {
    return ErrorV1::OutOfBounds;
  }
  if (plan.metadata.topology == TopologyV1::Planar &&
      origin.orientation != OrientationV1::Normal) {
    return ErrorV1::SeamMismatch;
  }
  PhaseAddressV1 candidate = origin;
  const bool crossing = forward
                            ? origin.phase_bin == layout.full_frequency_bin_count - 1U
                            : origin.phase_bin == 0;
  if (forward) {
    candidate.phase_bin = crossing
                              ? 0
                              : static_cast<std::uint16_t>(origin.phase_bin + 1U);
  } else {
    candidate.phase_bin = crossing
                              ? static_cast<std::uint16_t>(
                                    layout.full_frequency_bin_count - 1U)
                              : static_cast<std::uint16_t>(origin.phase_bin - 1U);
  }
  if (crossing && plan.metadata.topology == TopologyV1::Mobius) {
    candidate.spatial_channel =
        reflect_spatial(origin.spatial_channel, layout.spatial_channel_count);
    candidate.orientation = toggle_orientation(origin.orientation);
  }
  output = candidate;
  return ErrorV1::None;
}

BackendV1 select_backend(const HardwareBudgetV1 &budget,
                         FallbackReasonV1 &reason) noexcept {
  reason = FallbackReasonV1::None;
  if (budget.requested_backend == BackendV1::CpuScalar) {
    return BackendV1::CpuScalar;
  }
  if (budget.requested_backend != BackendV1::GpuCandidate ||
      !budget.acceleration.capability_present || !kGpuCodecPathImplementedV1) {
    reason = FallbackReasonV1::GpuCapabilityUnavailable;
    return BackendV1::CpuScalar;
  }
  if (!budget.acceleration.exact_cpu_parity) {
    reason = FallbackReasonV1::GpuParityEvidenceMissing;
    return BackendV1::CpuScalar;
  }
  if (!budget.acceleration.measured_benefit) {
    reason = FallbackReasonV1::GpuBenefitEvidenceMissing;
    return BackendV1::CpuScalar;
  }
  return BackendV1::GpuCandidate;
}

ErrorV1 encode(const EncodeRequestV1 &request, ReceiptV1 &receipt) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(request.plan, request.budget, layout);
      error != ErrorV1::None) {
    return error;
  }
  const auto sideband_count = request.semantic_sidebands.size();
  if (request.pcm_q31.size() != layout.pcm_sample_count ||
      request.output_coefficients.size() < layout.emitted_coefficient_count ||
      request.caller_scratch_coefficients.size() <
          layout.emitted_coefficient_count ||
      request.output_sidebands.size() < sideband_count ||
      request.caller_scratch_sidebands.size() < sideband_count) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t coefficient_bytes = 0;
  if (!checked_multiply(layout.emitted_coefficient_count,
                        sizeof(ComplexQ31V1), coefficient_bytes)) {
    return ErrorV1::Overflow;
  }
  if (const auto error = validate_scratch_budget(
          coefficient_bytes, sideband_count,
          request.budget.maximum_scratch_bytes);
      error != ErrorV1::None) {
    return error;
  }
  if (const auto error = check_encode_aliases(request, sideband_count);
      error != ErrorV1::None) {
    return error;
  }
  std::uint64_t operations = 0;
  if (const auto error = validate_sidebands(request.semantic_sidebands, layout,
                                            operations);
      error != ErrorV1::None) {
    return error;
  }
  std::uint64_t polls = 0;
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  const auto capacity = tile_capacity(request.plan, request.budget);
  for (std::uint64_t index = 0; index < layout.emitted_coefficient_count;
       ++index) {
    if (index % capacity == 0 && index != 0 &&
        stopped(request.control, polls)) {
      return request.control.cancelled != nullptr &&
                     request.control.cancelled->load(std::memory_order_relaxed)
                 ? ErrorV1::Cancelled
                 : ErrorV1::DeadlineExceeded;
    }
    const auto spatial = static_cast<std::uint16_t>(
        index % layout.spatial_channel_count);
    const auto frequency_index = index / layout.spatial_channel_count;
    const auto frequency = static_cast<std::uint16_t>(
        frequency_index % layout.positive_frequency_bin_count);
    const auto time = static_cast<std::uint16_t>(
        frequency_index / layout.positive_frequency_bin_count);
    const bool reflected = chart_reflected(
        request.plan, frequency, layout.full_frequency_bin_count);
    const auto source_spatial =
        reflected ? reflect_spatial(spatial, layout.spatial_channel_count)
                   : spatial;
    auto coefficient = canonical_positive_coefficient(
        request.plan, request.pcm_q31, layout.full_frequency_bin_count,
        layout.positive_frequency_bin_count, time, frequency, source_spatial);
    if (reflected) {
      coefficient.imaginary_q31 = -coefficient.imaginary_q31;
    }
    ComplexQ31V1 quantized{};
    if (!quantize(coefficient.real_q31, request.plan.quantization_step_q31,
                  quantized.real_q31) ||
        !quantize(coefficient.imaginary_q31,
                  request.plan.quantization_step_q31,
                  quantized.imaginary_q31)) {
      return ErrorV1::InvalidCoefficient;
    }
    if ((frequency == 0 ||
         frequency == layout.positive_frequency_bin_count - 1U) &&
        quantized.imaginary_q31 != 0) {
      return ErrorV1::HermitianViolation;
    }
    request.caller_scratch_coefficients[static_cast<std::size_t>(index)] =
        quantized;
    operations += 4;
  }
  for (std::size_t index = 0; index < sideband_count; ++index) {
    request.caller_scratch_sidebands[index] = request.semantic_sidebands[index];
    ++operations;
  }
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  ReceiptV1 candidate{};
  fill_common_receipt(layout, request.plan, request.budget, sideband_count,
                      candidate);
  candidate.peak_scratch_bytes =
      coefficient_bytes + static_cast<std::uint64_t>(sideband_count) *
                      sizeof(SemanticSidebandV1);
  candidate.operation_count = operations;
  candidate.cancellation_polls = polls;
  candidate.measured_maximum_absolute_error_q31 =
      candidate.guaranteed_maximum_absolute_error_q31;
  candidate.hermitian_constraints_preserved = true;
  candidate.coefficient_hash = hash_coefficients(
      request.caller_scratch_coefficients.first(
          static_cast<std::size_t>(layout.emitted_coefficient_count)),
      request.caller_scratch_sidebands.first(sideband_count));
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  std::copy_n(request.caller_scratch_coefficients.begin(),
              static_cast<std::size_t>(layout.emitted_coefficient_count),
              request.output_coefficients.begin());
  std::copy_n(request.caller_scratch_sidebands.begin(), sideband_count,
              request.output_sidebands.begin());
  candidate.cancellation_polls = polls;
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 decode(const DecodeRequestV1 &request, ReceiptV1 &receipt) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(request.plan, request.budget, layout);
      error != ErrorV1::None) {
    return error;
  }
  const auto sideband_count = request.input_sidebands.size();
  if (request.input_coefficients.size() < layout.emitted_coefficient_count ||
      request.output_pcm_q31.size() < layout.pcm_sample_count ||
      request.caller_scratch_pcm_q31.size() < layout.pcm_sample_count ||
      request.output_sidebands.size() < sideband_count ||
      request.caller_scratch_sidebands.size() < sideband_count) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t pcm_bytes = 0;
  if (!checked_multiply(layout.pcm_sample_count, sizeof(std::int32_t),
                        pcm_bytes)) {
    return ErrorV1::Overflow;
  }
  if (const auto error = validate_scratch_budget(
          pcm_bytes, sideband_count, request.budget.maximum_scratch_bytes);
      error != ErrorV1::None) {
    return error;
  }
  if (const auto error = check_decode_aliases(request, sideband_count);
      error != ErrorV1::None) {
    return error;
  }
  std::uint64_t operations = 0;
  if (const auto error = validate_sidebands(request.input_sidebands, layout,
                                            operations);
      error != ErrorV1::None) {
    return error;
  }
  if (const auto error = validate_positive_coefficients(
          layout, request.input_coefficients, operations);
      error != ErrorV1::None) {
    return error;
  }
  std::uint64_t polls = 0;
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  const auto capacity = tile_capacity(request.plan, request.budget);
  for (std::uint64_t index = 0; index < layout.emitted_coefficient_count;
       ++index) {
    if (index % capacity == 0 && index != 0 &&
        stopped(request.control, polls)) {
      return request.control.cancelled != nullptr &&
                     request.control.cancelled->load(std::memory_order_relaxed)
                 ? ErrorV1::Cancelled
                 : ErrorV1::DeadlineExceeded;
    }
    const auto spatial = static_cast<std::uint16_t>(
        index % layout.spatial_channel_count);
    const auto frequency_index = index / layout.spatial_channel_count;
    const auto frequency = static_cast<std::uint16_t>(
        frequency_index % layout.positive_frequency_bin_count);
    const auto time = static_cast<std::uint16_t>(
        frequency_index / layout.positive_frequency_bin_count);
    const bool reflected = chart_reflected(
        request.plan, frequency, layout.full_frequency_bin_count);
    const auto source_spatial =
        reflected ? reflect_spatial(spatial, layout.spatial_channel_count)
                   : spatial;
    auto coefficient = request.input_coefficients[static_cast<std::size_t>(index)];
    if (reflected) {
      coefficient.imaginary_q31 = -coefficient.imaginary_q31;
    }
    const auto block_offset =
        (static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count) *
        layout.spatial_channel_count;
    if (frequency == 0) {
      if (!pcm_in_range(coefficient.real_q31)) {
        return ErrorV1::InvalidCoefficient;
      }
      request.caller_scratch_pcm_q31[block_offset + source_spatial] =
          static_cast<std::int32_t>(coefficient.real_q31);
    } else if (frequency == layout.positive_frequency_bin_count - 1U) {
      if (!pcm_in_range(coefficient.real_q31)) {
        return ErrorV1::InvalidCoefficient;
      }
      request.caller_scratch_pcm_q31[block_offset +
                                     layout.spatial_channel_count +
                                     source_spatial] =
          static_cast<std::int32_t>(coefficient.real_q31);
    } else {
      std::int64_t first = 0;
      if (!add_or_subtract_fits(coefficient.real_q31,
                                -coefficient.imaginary_q31, first) ||
          !pcm_in_range(first) || !pcm_in_range(coefficient.imaginary_q31)) {
        return ErrorV1::InvalidCoefficient;
      }
      const auto first_sample = static_cast<std::uint64_t>(frequency) * 2U;
      const auto first_offset = block_offset +
                                first_sample * layout.spatial_channel_count +
                                source_spatial;
      request.caller_scratch_pcm_q31[first_offset] =
          static_cast<std::int32_t>(first);
      request.caller_scratch_pcm_q31[first_offset +
                                     layout.spatial_channel_count] =
          static_cast<std::int32_t>(coefficient.imaginary_q31);
    }
    operations += 4;
  }
  for (std::size_t index = 0; index < sideband_count; ++index) {
    request.caller_scratch_sidebands[index] = request.input_sidebands[index];
    ++operations;
  }
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  ReceiptV1 candidate{};
  fill_common_receipt(layout, request.plan, request.budget, sideband_count,
                      candidate);
  candidate.peak_scratch_bytes =
      pcm_bytes + static_cast<std::uint64_t>(sideband_count) *
                      sizeof(SemanticSidebandV1);
  candidate.operation_count = operations;
  candidate.cancellation_polls = polls;
  candidate.measured_maximum_absolute_error_q31 =
      candidate.guaranteed_maximum_absolute_error_q31;
  candidate.hermitian_constraints_preserved = true;
  candidate.coefficient_hash = hash_coefficients(
      request.input_coefficients.first(
          static_cast<std::size_t>(layout.emitted_coefficient_count)),
      request.input_sidebands);
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  std::copy_n(request.caller_scratch_pcm_q31.begin(),
              static_cast<std::size_t>(layout.pcm_sample_count),
              request.output_pcm_q31.begin());
  std::copy_n(request.caller_scratch_sidebands.begin(), sideband_count,
              request.output_sidebands.begin());
  candidate.cancellation_polls = polls;
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 encode_tile(const EncodeTileRequestV1 &request,
                    ReceiptV1 &receipt) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(request.plan, request.budget, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (const auto error = validate_tile_descriptor(
          request.plan, request.budget, request.tile, layout);
      error != ErrorV1::None) {
    return error;
  }
  const auto count = static_cast<std::size_t>(request.tile.coefficient_count);
  if (request.pcm_q31.size() != layout.pcm_sample_count ||
      request.output_coefficients.size() < count ||
      request.caller_scratch_coefficients.size() < count) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t payload_bytes = 0;
  if (!checked_multiply(request.tile.coefficient_count,
                        sizeof(ComplexQ31V1), payload_bytes)) {
    return ErrorV1::Overflow;
  }
  if (const auto error = validate_scratch_budget(
          payload_bytes, 0, request.budget.maximum_scratch_bytes);
      error != ErrorV1::None) {
    return error;
  }
  if (ranges_overlap(request.output_coefficients.first(count),
                     request.caller_scratch_coefficients.first(count)) ||
      ranges_overlap(request.output_coefficients.first(count),
                     request.pcm_q31) ||
      ranges_overlap(request.caller_scratch_coefficients.first(count),
                     request.pcm_q31)) {
    return ErrorV1::AliasedBuffer;
  }
  std::uint64_t polls = 0;
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  std::uint64_t operations = 0;
  for (std::uint32_t local = 0; local < request.tile.coefficient_count;
       ++local) {
    const auto global = request.tile.first_coefficient + local;
    const auto spatial = static_cast<std::uint16_t>(
        global % layout.spatial_channel_count);
    const auto frequency_index = global / layout.spatial_channel_count;
    const auto frequency = static_cast<std::uint16_t>(
        frequency_index % layout.positive_frequency_bin_count);
    const auto time = static_cast<std::uint16_t>(
        frequency_index / layout.positive_frequency_bin_count);
    const bool reflected = chart_reflected(
        request.plan, frequency, layout.full_frequency_bin_count);
    const auto source_spatial =
        reflected ? reflect_spatial(spatial, layout.spatial_channel_count)
                   : spatial;
    auto coefficient = canonical_positive_coefficient(
        request.plan, request.pcm_q31, layout.full_frequency_bin_count,
        layout.positive_frequency_bin_count, time, frequency, source_spatial);
    if (reflected) {
      coefficient.imaginary_q31 = -coefficient.imaginary_q31;
    }
    ComplexQ31V1 quantized{};
    if (!quantize(coefficient.real_q31, request.plan.quantization_step_q31,
                  quantized.real_q31) ||
        !quantize(coefficient.imaginary_q31,
                  request.plan.quantization_step_q31,
                  quantized.imaginary_q31)) {
      return ErrorV1::InvalidCoefficient;
    }
    if ((frequency == 0 ||
         frequency == layout.positive_frequency_bin_count - 1U) &&
        quantized.imaginary_q31 != 0) {
      return ErrorV1::HermitianViolation;
    }
    request.caller_scratch_coefficients[local] = quantized;
    operations += 4;
  }
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  ReceiptV1 candidate{};
  fill_tile_receipt(layout, request.plan, request.budget, request.tile,
                    candidate);
  candidate.operation_count = operations;
  candidate.cancellation_polls = polls;
  candidate.measured_maximum_absolute_error_q31 =
      candidate.guaranteed_maximum_absolute_error_q31;
  candidate.hermitian_constraints_preserved = true;
  candidate.coefficient_hash = hash_coefficients(
      request.caller_scratch_coefficients.first(count), {});
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  std::copy_n(request.caller_scratch_coefficients.begin(), count,
              request.output_coefficients.begin());
  candidate.cancellation_polls = polls;
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 decode_tile(const DecodeTileRequestV1 &request,
                    ReceiptV1 &receipt) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(request.plan, request.budget, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (const auto error = validate_tile_descriptor(
          request.plan, request.budget, request.tile, layout);
      error != ErrorV1::None) {
    return error;
  }
  const auto count = static_cast<std::size_t>(request.tile.coefficient_count);
  const auto maximum_decoded_samples = count * 2U;
  if (request.input_coefficients.size() < count ||
      request.output_samples.size() < maximum_decoded_samples ||
      request.caller_scratch_samples.size() < maximum_decoded_samples) {
    return ErrorV1::InvalidBuffer;
  }
  if (ranges_overlap(request.input_coefficients.first(count),
                     request.output_samples.first(maximum_decoded_samples)) ||
      ranges_overlap(request.input_coefficients.first(count),
                     request.caller_scratch_samples.first(maximum_decoded_samples)) ||
      ranges_overlap(request.output_samples.first(maximum_decoded_samples),
                     request.caller_scratch_samples.first(maximum_decoded_samples))) {
    return ErrorV1::AliasedBuffer;
  }
  std::uint64_t payload_bytes = 0;
  if (!checked_multiply(maximum_decoded_samples, sizeof(DecodedSampleV1),
                        payload_bytes)) {
    return ErrorV1::Overflow;
  }
  if (const auto error = validate_scratch_budget(
          payload_bytes, 0, request.budget.maximum_scratch_bytes);
      error != ErrorV1::None) {
    return error;
  }
  std::uint64_t polls = 0;
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  std::uint64_t operations = 0;
  std::size_t written = 0;
  for (std::uint32_t local = 0; local < request.tile.coefficient_count;
       ++local) {
    const auto global = request.tile.first_coefficient + local;
    const auto spatial = static_cast<std::uint16_t>(
        global % layout.spatial_channel_count);
    const auto frequency_index = global / layout.spatial_channel_count;
    const auto frequency = static_cast<std::uint16_t>(
        frequency_index % layout.positive_frequency_bin_count);
    const auto time = static_cast<std::uint16_t>(
        frequency_index / layout.positive_frequency_bin_count);
    const bool reflected = chart_reflected(
        request.plan, frequency, layout.full_frequency_bin_count);
    const auto source_spatial =
        reflected ? reflect_spatial(spatial, layout.spatial_channel_count)
                   : spatial;
    auto coefficient = request.input_coefficients[local];
    if (!coefficient_in_range(coefficient)) {
      return ErrorV1::InvalidCoefficient;
    }
    if ((frequency == 0 ||
         frequency == layout.positive_frequency_bin_count - 1U) &&
        coefficient.imaginary_q31 != 0) {
      return ErrorV1::HermitianViolation;
    }
    if (reflected) {
      coefficient.imaginary_q31 = -coefficient.imaginary_q31;
    }
    const auto block_offset =
        (static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count) *
        layout.spatial_channel_count;
    if (frequency == 0) {
      if (!pcm_in_range(coefficient.real_q31)) {
        return ErrorV1::InvalidCoefficient;
      }
      request.caller_scratch_samples[written++] = {
          .pcm_index = block_offset + source_spatial,
          .sample_q31 = static_cast<std::int32_t>(coefficient.real_q31)};
    } else if (frequency == layout.positive_frequency_bin_count - 1U) {
      if (!pcm_in_range(coefficient.real_q31)) {
        return ErrorV1::InvalidCoefficient;
      }
      request.caller_scratch_samples[written++] = {
          .pcm_index = block_offset + layout.spatial_channel_count +
                       source_spatial,
          .sample_q31 = static_cast<std::int32_t>(coefficient.real_q31)};
    } else {
      std::int64_t first = 0;
      if (!add_or_subtract_fits(coefficient.real_q31,
                                -coefficient.imaginary_q31, first) ||
          !pcm_in_range(first) || !pcm_in_range(coefficient.imaginary_q31)) {
        return ErrorV1::InvalidCoefficient;
      }
      const auto first_sample = static_cast<std::uint64_t>(frequency) * 2U;
      const auto first_index = block_offset +
                               first_sample * layout.spatial_channel_count +
                               source_spatial;
      request.caller_scratch_samples[written++] = {
          .pcm_index = first_index,
          .sample_q31 = static_cast<std::int32_t>(first)};
      request.caller_scratch_samples[written++] = {
          .pcm_index = first_index + layout.spatial_channel_count,
          .sample_q31 = static_cast<std::int32_t>(coefficient.imaginary_q31)};
    }
    operations += 4;
  }
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  ReceiptV1 candidate{};
  fill_tile_receipt(layout, request.plan, request.budget, request.tile,
                    candidate);
  candidate.operation_count = operations;
  candidate.cancellation_polls = polls;
  candidate.decoded_tile_sample_count = static_cast<std::uint32_t>(written);
  candidate.peak_scratch_bytes = static_cast<std::uint64_t>(maximum_decoded_samples) *
                                sizeof(DecodedSampleV1);
  candidate.measured_maximum_absolute_error_q31 =
      candidate.guaranteed_maximum_absolute_error_q31;
  candidate.hermitian_constraints_preserved = true;
  candidate.coefficient_hash = hash_coefficients(
      request.input_coefficients.first(count), {});
  if (stopped(request.control, polls)) {
    return request.control.cancelled != nullptr &&
                   request.control.cancelled->load(std::memory_order_relaxed)
               ? ErrorV1::Cancelled
               : ErrorV1::DeadlineExceeded;
  }
  std::copy_n(request.caller_scratch_samples.begin(), written,
              request.output_samples.begin());
  candidate.cancellation_polls = polls;
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 expand_hermitian(
    const PlanV1 &plan, std::span<const ComplexQ31V1> positive_coefficients,
    std::span<ComplexQ31V1> full_coefficients) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(plan, {}, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (positive_coefficients.size() < layout.emitted_coefficient_count ||
      full_coefficients.size() < layout.full_hermitian_coefficient_count) {
    return ErrorV1::InvalidBuffer;
  }
  if (ranges_overlap(positive_coefficients, full_coefficients)) {
    return ErrorV1::AliasedBuffer;
  }
  std::uint64_t ignored_operations = 0;
  if (const auto error = validate_positive_coefficients(
          layout, positive_coefficients, ignored_operations);
      error != ErrorV1::None) {
    return error;
  }
  for (std::uint16_t time = 0; time < layout.time_bin_count; ++time) {
    for (std::uint16_t frequency = 0;
         frequency < layout.positive_frequency_bin_count; ++frequency) {
      for (std::uint16_t spatial = 0;
           spatial < layout.spatial_channel_count; ++spatial) {
        const auto positive_index =
            ((static_cast<std::uint64_t>(time) *
              layout.positive_frequency_bin_count +
              frequency) *
             layout.spatial_channel_count) +
            spatial;
        const auto full_index =
            ((static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count +
              frequency) *
             layout.spatial_channel_count) +
            spatial;
        full_coefficients[full_index] = positive_coefficients[positive_index];
      }
    }
    for (std::uint16_t frequency = layout.positive_frequency_bin_count;
         frequency < layout.full_frequency_bin_count; ++frequency) {
      const auto source_frequency =
          static_cast<std::uint16_t>(layout.full_frequency_bin_count - frequency);
      for (std::uint16_t spatial = 0;
           spatial < layout.spatial_channel_count; ++spatial) {
        const auto source_index =
            ((static_cast<std::uint64_t>(time) *
              layout.full_frequency_bin_count +
              source_frequency) *
             layout.spatial_channel_count) +
            spatial;
        const auto destination_index =
            ((static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count +
              frequency) *
             layout.spatial_channel_count) +
            spatial;
        full_coefficients[destination_index] = {
            .real_q31 = full_coefficients[source_index].real_q31,
            .imaginary_q31 = -full_coefficients[source_index].imaginary_q31};
      }
    }
  }
  return ErrorV1::None;
}

ErrorV1 verify_hermitian(const PlanV1 &plan,
                         std::span<const ComplexQ31V1> full_coefficients,
                         std::uint64_t &operation_count) noexcept {
  LayoutV1 layout{};
  if (const auto error = build_layout(plan, {}, layout);
      error != ErrorV1::None) {
    return error;
  }
  if (full_coefficients.size() < layout.full_hermitian_coefficient_count) {
    return ErrorV1::InvalidBuffer;
  }
  std::uint64_t operations = 0;
  for (std::uint16_t time = 0; time < layout.time_bin_count; ++time) {
    for (std::uint16_t spatial = 0;
         spatial < layout.spatial_channel_count; ++spatial) {
      const auto dc_index =
          (static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count) *
              layout.spatial_channel_count +
          spatial;
      const auto nyquist_index =
          (static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count +
           layout.full_frequency_bin_count / 2U) *
              layout.spatial_channel_count +
          spatial;
      ++operations;
      if (full_coefficients[dc_index].imaginary_q31 != 0 ||
          full_coefficients[nyquist_index].imaginary_q31 != 0) {
        return ErrorV1::HermitianViolation;
      }
      for (std::uint16_t frequency = 1;
           frequency < layout.full_frequency_bin_count / 2U; ++frequency) {
        const auto left_index =
            (static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count +
             frequency) *
                layout.spatial_channel_count +
            spatial;
        const auto right_index =
            (static_cast<std::uint64_t>(time) * layout.full_frequency_bin_count +
             layout.full_frequency_bin_count - frequency) *
                layout.spatial_channel_count +
            spatial;
        ++operations;
        if (full_coefficients[left_index].real_q31 !=
                full_coefficients[right_index].real_q31 ||
            full_coefficients[left_index].imaginary_q31 !=
                -full_coefficients[right_index].imaginary_q31) {
          return ErrorV1::HermitianViolation;
        }
      }
    }
  }
  operation_count = operations;
  return ErrorV1::None;
}

const char *error_name(ErrorV1 error) noexcept {
  switch (error) {
  case ErrorV1::None:
    return "none";
  case ErrorV1::InvalidPlan:
    return "invalid_plan";
  case ErrorV1::InvalidMetadata:
    return "invalid_metadata";
  case ErrorV1::InvalidExtent:
    return "invalid_extent";
  case ErrorV1::InvalidFrequencyBins:
    return "invalid_frequency_bins";
  case ErrorV1::InvalidSpatialChannelCount:
    return "invalid_spatial_channel_count";
  case ErrorV1::InvalidTileBudget:
    return "invalid_tile_budget";
  case ErrorV1::InvalidQuantization:
    return "invalid_quantization";
  case ErrorV1::InvalidBuffer:
    return "invalid_buffer";
  case ErrorV1::AliasedBuffer:
    return "aliased_buffer";
  case ErrorV1::InvalidSideband:
    return "invalid_sideband";
  case ErrorV1::DuplicateSideband:
    return "duplicate_sideband";
  case ErrorV1::InvalidCoefficient:
    return "invalid_coefficient";
  case ErrorV1::HermitianViolation:
    return "hermitian_violation";
  case ErrorV1::Overflow:
    return "overflow";
  case ErrorV1::LimitExceeded:
    return "limit_exceeded";
  case ErrorV1::OutOfBounds:
    return "out_of_bounds";
  case ErrorV1::SeamMismatch:
    return "seam_mismatch";
  case ErrorV1::Cancelled:
    return "cancelled";
  case ErrorV1::DeadlineExceeded:
    return "deadline_exceeded";
  }
  return "unknown";
}

} // namespace latticewake::audio::codec::mobius_v1
