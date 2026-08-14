#pragma once

#include "codec/mobius/mobius_topology_v1.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::codec::transform {

inline constexpr std::uint32_t kMaximumWindowWidthV1 = 12'288;
inline constexpr std::uint32_t kMaximumWindowHeightV1 = 6'480;
inline constexpr std::uint8_t kMaximumChannelsV1 = 64;
inline constexpr std::uint8_t kMaximumSignedPrecisionBitsV1 = 29;
inline constexpr std::uint64_t kMaximumWindowSamplesV1 =
    UINT64_C(16) * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumCallerScratchBytesV1 =
    UINT64_C(64) * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumWorkUnitsV1 =
    UINT64_C(128) * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumInternalBytesV1 = 2'048;

enum class QuantizationModeV1 : std::uint8_t {
  LosslessExact = 1,
  NearLosslessBounded = 2,
};

enum class ComponentLayoutV1 : std::uint8_t {
  ScalarChannels = 1,
  ComplexInterleaved = 2,
};

enum class ErrorV1 : std::uint8_t {
  None = 0,
  InvalidExtent,
  InvalidChannelCount,
  InvalidPrecision,
  InvalidRestartInterval,
  UnsupportedTopology,
  InvalidComponentLayout,
  InvalidPhasePolicy,
  UnsupportedQuantization,
  InvalidBuffer,
  AliasedBuffer,
  InvalidSample,
  InvalidCoefficient,
  Overflow,
  LimitExceeded,
  Cancelled,
  DeadlineExceeded,
};

struct LimitsV1 final {
  std::uint32_t maximum_width = kMaximumWindowWidthV1;
  std::uint32_t maximum_height = kMaximumWindowHeightV1;
  std::uint8_t maximum_channels = kMaximumChannelsV1;
  std::uint64_t maximum_samples = kMaximumWindowSamplesV1;
  std::uint64_t maximum_scratch_bytes = kMaximumCallerScratchBytesV1;
  std::uint64_t maximum_work_units = kMaximumWorkUnitsV1;
};

struct PlanV1 final {
  mobius::TopologyV1 topology = mobius::TopologyV1::Planar;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t channels = 0;
  std::uint8_t signed_precision_bits = 16;
  ComponentLayoutV1 component_layout = ComponentLayoutV1::ScalarChannels;
  mobius::PhasePolicyV1 phase_policy =
      mobius::PhasePolicyV1::PreserveComplex;
  QuantizationModeV1 quantization_mode = QuantizationModeV1::LosslessExact;
  std::uint32_t quantization_step = 1;
  std::uint32_t declared_maximum_absolute_error = 0;
  std::uint32_t restart_interval_pixels = 256;
};

struct ReceiptV1 final {
  mobius::TopologyV1 topology = mobius::TopologyV1::Planar;
  ComponentLayoutV1 component_layout = ComponentLayoutV1::ScalarChannels;
  mobius::PhasePolicyV1 phase_policy =
      mobius::PhasePolicyV1::PreserveComplex;
  QuantizationModeV1 quantization_mode = QuantizationModeV1::LosslessExact;
  std::uint64_t sample_count = 0;
  std::uint64_t caller_scratch_bytes = 0;
  std::uint64_t peak_internal_bytes = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t restart_count = 0;
  std::uint64_t coefficient_hash = 0;
};

// The caller owns all spans. `scratch` may contain partial derived work after
// failure, but `coefficients` and `receipt` are committed only after the final
// cancellation/deadline poll. Input, output, and scratch must not overlap.
[[nodiscard]] ErrorV1 encode_lossless_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<const std::int32_t> samples,
    std::span<std::int32_t> coefficients,
    std::span<std::int32_t> scratch,
    const mobius::ExecutionControlV1 &control, ReceiptV1 &receipt) noexcept;

// Hostile coefficients are range-checked before publication. `scratch` may
// contain partial decoded samples after failure, but `samples` and `receipt`
// remain unchanged. Input, output, and scratch must not overlap.
[[nodiscard]] ErrorV1 decode_lossless_v1(
    const PlanV1 &plan, const LimitsV1 &limits,
    std::span<const std::int32_t> coefficients,
    std::span<std::int32_t> samples, std::span<std::int32_t> scratch,
    const mobius::ExecutionControlV1 &control, ReceiptV1 &receipt) noexcept;

} // namespace latticewake::codec::transform
