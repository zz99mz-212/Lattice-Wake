#include "codec/transform/lsc_spectral_transform_v1.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <type_traits>

namespace latticewake::codec::transform {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct ValidatedPlan final {
  std::uint64_t pixels = 0;
  std::uint64_t samples = 0;
  std::uint64_t scratch_bytes = 0;
  std::uint64_t work_units = 0;
  std::int64_t maximum_sample_magnitude = 0;
};

[[nodiscard]] constexpr bool checked_multiply(std::uint64_t left,
                                              std::uint64_t right,
                                              std::uint64_t &result) noexcept {
  if (left != 0 &&
      right > std::numeric_limits<std::uint64_t>::max() / left) {
    return false;
  }
  result = left * right;
  return true;
}

[[nodiscard]] constexpr bool checked_add(std::uint64_t left,
                                         std::uint64_t right,
                                         std::uint64_t &result) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    return false;
  }
  result = left + right;
  return true;
}

[[nodiscard]] constexpr bool valid_topology(
    mobius::TopologyV1 topology) noexcept {
  return topology == mobius::TopologyV1::Planar ||
         topology == mobius::TopologyV1::Mobius;
}

[[nodiscard]] ErrorV1 validate_plan(const PlanV1 &plan,
                                    const LimitsV1 &limits,
                                    ValidatedPlan &validated) noexcept {
  if (!valid_topology(plan.topology)) {
    return ErrorV1::UnsupportedTopology;
  }
  if (plan.width == 0 || plan.height == 0 || plan.width > limits.maximum_width ||
      plan.height > limits.maximum_height ||
      plan.width > kMaximumWindowWidthV1 ||
      plan.height > kMaximumWindowHeightV1 ||
      (plan.topology == mobius::TopologyV1::Mobius && plan.height < 2)) {
    return ErrorV1::InvalidExtent;
  }
  if (plan.channels == 0 || plan.channels > limits.maximum_channels ||
      plan.channels > kMaximumChannelsV1) {
    return ErrorV1::InvalidChannelCount;
  }
  if (plan.signed_precision_bits < 2 ||
      plan.signed_precision_bits > kMaximumSignedPrecisionBitsV1) {
    return ErrorV1::InvalidPrecision;
  }
  if (plan.restart_interval_pixels == 0) {
    return ErrorV1::InvalidRestartInterval;
  }
  if (plan.component_layout != ComponentLayoutV1::ScalarChannels &&
      plan.component_layout != ComponentLayoutV1::ComplexInterleaved) {
    return ErrorV1::InvalidComponentLayout;
  }
  if (plan.component_layout == ComponentLayoutV1::ComplexInterleaved &&
      (plan.channels & 1U) != 0U) {
    return ErrorV1::InvalidComponentLayout;
  }
  if (plan.phase_policy != mobius::PhasePolicyV1::PreserveComplex &&
      plan.phase_policy != mobius::PhasePolicyV1::ConjugateOnTwist) {
    return ErrorV1::InvalidPhasePolicy;
  }
  if (plan.phase_policy == mobius::PhasePolicyV1::ConjugateOnTwist &&
      (plan.topology != mobius::TopologyV1::Mobius ||
       plan.component_layout != ComponentLayoutV1::ComplexInterleaved)) {
    return ErrorV1::InvalidPhasePolicy;
  }
  if (plan.quantization_mode != QuantizationModeV1::LosslessExact ||
      plan.quantization_step != 1 ||
      plan.declared_maximum_absolute_error != 0) {
    // Near-lossless is a separate syntax mode and deliberately unavailable
    // until a non-accumulating end-to-end error proof exists.
    return ErrorV1::UnsupportedQuantization;
  }

  ValidatedPlan candidate{};
  if (!checked_multiply(plan.width, plan.height, candidate.pixels) ||
      !checked_multiply(candidate.pixels, plan.channels, candidate.samples) ||
      !checked_multiply(candidate.samples, sizeof(std::int32_t),
                        candidate.scratch_bytes)) {
    return ErrorV1::Overflow;
  }
  if (candidate.samples > limits.maximum_samples ||
      candidate.samples > kMaximumWindowSamplesV1 ||
      candidate.scratch_bytes > limits.maximum_scratch_bytes ||
      candidate.scratch_bytes > kMaximumCallerScratchBytesV1) {
    return ErrorV1::LimitExceeded;
  }
  std::uint64_t sample_work = 0;
  if (!checked_multiply(candidate.samples, UINT64_C(7), sample_work) ||
      !checked_add(sample_work, candidate.pixels, candidate.work_units)) {
    return ErrorV1::Overflow;
  }
  if (candidate.work_units > limits.maximum_work_units ||
      candidate.work_units > kMaximumWorkUnitsV1) {
    return ErrorV1::LimitExceeded;
  }
  candidate.maximum_sample_magnitude =
      (INT64_C(1) << (plan.signed_precision_bits - 1U)) - 1;
  validated = candidate;
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 poll(const mobius::ExecutionControlV1 &control) noexcept {
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed)) {
    return ErrorV1::Cancelled;
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    return ErrorV1::DeadlineExceeded;
  }
  return ErrorV1::None;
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

[[nodiscard]] ErrorV1 validate_buffers(
    std::uint64_t sample_count, std::span<const std::int32_t> input,
    std::span<std::int32_t> output,
    std::span<std::int32_t> scratch) noexcept {
  if (sample_count > std::numeric_limits<std::size_t>::max() ||
      input.size() != static_cast<std::size_t>(sample_count) ||
      output.size() != static_cast<std::size_t>(sample_count) ||
      scratch.size() != static_cast<std::size_t>(sample_count)) {
    return ErrorV1::InvalidBuffer;
  }
  if (ranges_overlap(input, output) || ranges_overlap(input, scratch) ||
      ranges_overlap(std::span<const std::int32_t>(output), scratch)) {
    return ErrorV1::AliasedBuffer;
  }
  return ErrorV1::None;
}

[[nodiscard]] constexpr std::uint32_t traversal_row(
    std::uint32_t order, std::uint32_t height,
    mobius::TopologyV1 topology) noexcept {
  if (topology == mobius::TopologyV1::Planar) {
    return order;
  }
  const std::uint32_t pair = order / 2U;
  return (order & 1U) == 0U ? pair : height - 1U - pair;
}

[[nodiscard]] constexpr mobius::OrientationV1 traversal_orientation(
    std::uint32_t order, mobius::TopologyV1 topology) noexcept {
  return topology == mobius::TopologyV1::Mobius && (order & 1U) != 0U
             ? mobius::OrientationV1::Reflected
             : mobius::OrientationV1::Normal;
}

[[nodiscard]] constexpr bool conjugate_component(
    const PlanV1 &plan, mobius::OrientationV1 orientation,
    std::uint8_t channel) noexcept {
  return plan.phase_policy == mobius::PhasePolicyV1::ConjugateOnTwist &&
         orientation == mobius::OrientationV1::Reflected &&
         (channel & 1U) != 0U;
}

[[nodiscard]] constexpr std::uint64_t hash_byte(std::uint64_t hash,
                                                std::uint8_t value) noexcept {
  return (hash ^ value) * kFnvPrime;
}

[[nodiscard]] constexpr std::uint64_t hash_coefficient(
    std::uint64_t hash, std::int32_t coefficient) noexcept {
  const auto bits = static_cast<std::uint32_t>(coefficient);
  for (std::uint32_t byte = 0; byte < 4U; ++byte) {
    hash = hash_byte(hash,
                     static_cast<std::uint8_t>((bits >> (byte * 8U)) & 0xffU));
  }
  return hash;
}

[[nodiscard]] constexpr bool in_int32(std::int64_t value) noexcept {
  return value >= std::numeric_limits<std::int32_t>::min() &&
         value <= std::numeric_limits<std::int32_t>::max();
}

[[nodiscard]] constexpr std::size_t raster_index(
    std::uint32_t row, std::uint32_t column, std::uint8_t channel,
    const PlanV1 &plan) noexcept {
  return (static_cast<std::size_t>(row) * plan.width + column) *
             plan.channels +
         channel;
}

[[nodiscard]] ReceiptV1 make_receipt(const PlanV1 &plan,
                                     const ValidatedPlan &validated,
                                     std::uint64_t cancellation_polls,
                                     std::uint64_t restart_count,
                                     std::uint64_t coefficient_hash) noexcept {
  return ReceiptV1{
      .topology = plan.topology,
      .component_layout = plan.component_layout,
      .phase_policy = plan.phase_policy,
      .quantization_mode = plan.quantization_mode,
      .sample_count = validated.samples,
      .caller_scratch_bytes = validated.scratch_bytes,
      .peak_internal_bytes = kMaximumInternalBytesV1,
      .work_units = validated.work_units,
      .cancellation_polls = cancellation_polls,
      .restart_count = restart_count,
      .coefficient_hash = coefficient_hash,
  };
}

} // namespace

ErrorV1 encode_lossless_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<const std::int32_t> samples,
    std::span<std::int32_t> coefficients,
    std::span<std::int32_t> scratch,
    const mobius::ExecutionControlV1 &control, ReceiptV1 &receipt) noexcept {
  ValidatedPlan validated{};
  ErrorV1 error = validate_plan(plan, limits, validated);
  if (error != ErrorV1::None) {
    return error;
  }
  error = validate_buffers(validated.samples, samples, coefficients, scratch);
  if (error != ErrorV1::None) {
    return error;
  }

  std::array<std::int64_t, kMaximumChannelsV1> previous{};
  std::array<std::int64_t, kMaximumChannelsV1> lifted{};
  std::uint64_t pixel_sequence = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t restart_count = 0;
  std::uint64_t hash = kFnvOffset;

  for (std::uint32_t order = 0; order < plan.height; ++order) {
    const std::uint32_t row = traversal_row(order, plan.height, plan.topology);
    const auto orientation = traversal_orientation(order, plan.topology);
    for (std::uint32_t column = 0; column < plan.width;
         ++column, ++pixel_sequence) {
      ++cancellation_polls;
      error = poll(control);
      if (error != ErrorV1::None) {
        return error;
      }
      if ((pixel_sequence % plan.restart_interval_pixels) == 0U) {
        previous.fill(0);
        ++restart_count;
      }

      for (std::uint8_t channel = 0; channel < plan.channels; ++channel) {
        const std::size_t index = raster_index(row, column, channel, plan);
        std::int64_t value = samples[index];
        if (value < -validated.maximum_sample_magnitude ||
            value > validated.maximum_sample_magnitude) {
          return ErrorV1::InvalidSample;
        }
        if (conjugate_component(plan, orientation, channel)) {
          value = -value;
        }
        if (plan.component_layout == ComponentLayoutV1::ComplexInterleaved &&
            (channel & 1U) != 0U) {
          value -= lifted[static_cast<std::size_t>(channel - 1U)];
        }
        lifted[channel] = value;
      }

      const std::size_t traversal_base =
          static_cast<std::size_t>(pixel_sequence) * plan.channels;
      for (std::uint8_t channel = 0; channel < plan.channels; ++channel) {
        const std::int64_t residual = lifted[channel] - previous[channel];
        if (!in_int32(residual)) {
          return ErrorV1::Overflow;
        }
        const auto coefficient = static_cast<std::int32_t>(residual);
        scratch[traversal_base + channel] = coefficient;
        previous[channel] = lifted[channel];
        hash = hash_coefficient(hash, coefficient);
      }
    }
  }

  ++cancellation_polls;
  error = poll(control);
  if (error != ErrorV1::None) {
    return error;
  }
  // The commit is the operation's linearization point and is deliberately not
  // cancellable. Cancellation observed after this point belongs to the next
  // operation rather than exposing a partial published window.
  std::copy(scratch.begin(), scratch.end(), coefficients.begin());
  const ReceiptV1 candidate = make_receipt(
      plan, validated, cancellation_polls, restart_count, hash);
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 decode_lossless_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<const std::int32_t> coefficients,
    std::span<std::int32_t> samples, std::span<std::int32_t> scratch,
    const mobius::ExecutionControlV1 &control, ReceiptV1 &receipt) noexcept {
  ValidatedPlan validated{};
  ErrorV1 error = validate_plan(plan, limits, validated);
  if (error != ErrorV1::None) {
    return error;
  }
  error = validate_buffers(validated.samples, coefficients, samples, scratch);
  if (error != ErrorV1::None) {
    return error;
  }

  std::array<std::int64_t, kMaximumChannelsV1> previous{};
  std::array<std::int64_t, kMaximumChannelsV1> lifted{};
  std::uint64_t pixel_sequence = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t restart_count = 0;
  std::uint64_t hash = kFnvOffset;

  for (std::uint32_t order = 0; order < plan.height; ++order) {
    const std::uint32_t row = traversal_row(order, plan.height, plan.topology);
    const auto orientation = traversal_orientation(order, plan.topology);
    for (std::uint32_t column = 0; column < plan.width;
         ++column, ++pixel_sequence) {
      ++cancellation_polls;
      error = poll(control);
      if (error != ErrorV1::None) {
        return error;
      }
      if ((pixel_sequence % plan.restart_interval_pixels) == 0U) {
        previous.fill(0);
        ++restart_count;
      }

      const std::size_t traversal_base =
          static_cast<std::size_t>(pixel_sequence) * plan.channels;
      for (std::uint8_t channel = 0; channel < plan.channels; ++channel) {
        const std::int32_t residual = coefficients[traversal_base + channel];
        hash = hash_coefficient(hash, residual);
        const std::int64_t value =
            previous[channel] + static_cast<std::int64_t>(residual);
        if (!in_int32(value)) {
          return ErrorV1::InvalidCoefficient;
        }
        lifted[channel] = value;
        previous[channel] = value;
      }

      for (std::uint8_t channel = 0; channel < plan.channels; ++channel) {
        std::int64_t value = lifted[channel];
        if (plan.component_layout == ComponentLayoutV1::ComplexInterleaved &&
            (channel & 1U) != 0U) {
          value += lifted[static_cast<std::size_t>(channel - 1U)];
        }
        if (conjugate_component(plan, orientation, channel)) {
          value = -value;
        }
        if (value < -validated.maximum_sample_magnitude ||
            value > validated.maximum_sample_magnitude) {
          return ErrorV1::InvalidCoefficient;
        }
        const std::size_t index = raster_index(row, column, channel, plan);
        scratch[index] = static_cast<std::int32_t>(value);
      }
    }
  }

  ++cancellation_polls;
  error = poll(control);
  if (error != ErrorV1::None) {
    return error;
  }
  std::copy(scratch.begin(), scratch.end(), samples.begin());
  const ReceiptV1 candidate = make_receipt(
      plan, validated, cancellation_polls, restart_count, hash);
  receipt = candidate;
  return ErrorV1::None;
}

} // namespace latticewake::codec::transform
