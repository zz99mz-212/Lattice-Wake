#include "render/quality/adaptive/v1/adaptive_render_quality_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::render::quality::adaptive::v1 {
namespace {

constexpr std::uint64_t kHashOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kHashPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kNanosecondsPerSecond = UINT64_C(1'000'000'000);
constexpr std::uint64_t kMaximumAcceptedFrameTimeNs =
    UINT64_C(10'000'000'000);
constexpr std::uint32_t kMaximumDisplayExtent = 16'384U;
constexpr std::uint32_t kMaximumRefreshHz = 1'000U;
constexpr std::uint32_t kHysteresisDeadband = 400U;
constexpr std::uint8_t kOverloadSamplesBeforeChange = 2U;
constexpr std::uint8_t kHealthySamplesBeforeChange = 6U;
constexpr std::uint8_t kDeviceRecoverySamples = 4U;
constexpr std::uint32_t kDegradeStep = 750U;
constexpr std::uint32_t kRecoveryStep = 500U;

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kHashPrime;
}

template <typename T>
void hash_integer(std::uint64_t &hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  if constexpr (std::is_same_v<Raw, bool>) {
    hash_byte(hash, value ? 1U : 0U);
  } else {
    using Unsigned = std::make_unsigned_t<Raw>;
    std::uint64_t bits =
        static_cast<std::uint64_t>(static_cast<Unsigned>(value));
    for (std::size_t byte = 0U; byte < sizeof(Raw); ++byte) {
      hash_byte(hash, static_cast<std::uint8_t>(bits & UINT64_C(0xff)));
      bits >>= 8U;
    }
  }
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

// Computes floor(value * multiplier / divisor) without a widened integer.
// Callers use a multiplier no larger than 10,000, keeping this bounded.
[[nodiscard]] std::uint64_t mul_div(std::uint64_t value,
                                    std::uint32_t multiplier,
                                    std::uint64_t divisor) noexcept {
  if (divisor == 0U || multiplier == 0U || value == 0U) {
    return 0U;
  }
  const std::uint64_t whole = value / divisor;
  const std::uint64_t remainder = value % divisor;
  if (whole > std::numeric_limits<std::uint64_t>::max() / multiplier) {
    return std::numeric_limits<std::uint64_t>::max();
  }
  std::uint64_t result = whole * multiplier;
  std::uint64_t accumulator = 0U;
  for (std::uint32_t index = 0U; index < multiplier; ++index) {
    if (remainder != 0U && accumulator >= divisor - remainder) {
      accumulator -= divisor - remainder;
      if (result == std::numeric_limits<std::uint64_t>::max()) {
        return result;
      }
      ++result;
    } else {
      accumulator += remainder;
    }
  }
  return result;
}

[[nodiscard]] constexpr bool valid_memory_pressure(
    MemoryPressureV1 value) noexcept {
  return value == MemoryPressureV1::Normal ||
         value == MemoryPressureV1::Warning ||
         value == MemoryPressureV1::Critical;
}

[[nodiscard]] constexpr bool valid_thermal_pressure(
    ThermalPressureV1 value) noexcept {
  return value == ThermalPressureV1::Nominal ||
         value == ThermalPressureV1::Warm ||
         value == ThermalPressureV1::Hot;
}

[[nodiscard]] bool validate_memory(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const AuthenticatedLpalReceiptV1 &lpal) noexcept {
  const auto &budget = lpal.memory_budget;
  const auto &memory = lpal.memory;
  if (budget.host_bytes == 0U || memory.host_reserved > budget.host_bytes ||
      memory.device_reserved > budget.device_bytes ||
      memory.host_peak > budget.host_bytes ||
      memory.device_peak > budget.device_bytes ||
      memory.host_peak < memory.host_reserved ||
      memory.device_peak < memory.device_reserved) {
    return false;
  }
  if (capability.backend == platform::lpal::BackendV1::Vulkan &&
      (budget.device_bytes == 0U ||
       budget.device_bytes > capability.device_local_budget_bytes ||
       budget.host_bytes > capability.host_visible_budget_bytes)) {
    return false;
  }
  return true;
}

[[nodiscard]] bool validate_maxima(
    const UserPresentationMaximaV1 &maxima) noexcept {
  if (maxima.maximum_resolution_scale_permyriad <
          kMinimumResolutionScalePermyriadV1 ||
      maxima.maximum_resolution_scale_permyriad > kQualityPermyriadV1 ||
      maxima.maximum_frame_rate_hz == 0U ||
      maxima.maximum_frame_rate_hz > kMaximumRefreshHz ||
      maxima.maximum_geometry_detail_per_record == 0U ||
      maxima.maximum_lighting_samples_per_pixel == 0U ||
      maxima.maximum_streaming_resident_chunks == 0U ||
      maxima.streaming_chunk_bytes == 0U ||
      maxima.minimum_memory_headroom_permyriad >= kQualityPermyriadV1) {
    return false;
  }

  std::uint64_t total = 0U;
  return checked_add(total, maxima.maximum_geometry_bytes, total) &&
         checked_add(total, maxima.maximum_texture_bytes, total) &&
         checked_add(total, maxima.maximum_shadow_bytes, total) &&
         checked_add(total, maxima.maximum_temporal_bytes, total) &&
         checked_add(total, maxima.maximum_streaming_bytes, total);
}

[[nodiscard]] bool validate_accessibility(
    const AccessibilityRequirementsV1 &accessibility) noexcept {
  return accessibility.preserve_critical_cue_geometry &&
         accessibility.patterned_critical_signals &&
         accessibility.text_equivalents &&
         accessibility.minimum_critical_cue_pixels != 0U &&
         accessibility.minimum_critical_cue_pixels <= 64U;
}

[[nodiscard]] QualityErrorV1 validate_timing_window(
    const FrameTimingWindowV1 &timings,
    platform::lpal::BackendV1 backend) noexcept {
  if (timings.contract_version != kAdaptiveRenderQualityContractV1 ||
      timings.sample_count > kMaximumFrameTimingSamplesV1 ||
      timings.measured_resolution_scale_permyriad <
          kMinimumResolutionScalePermyriadV1 ||
      timings.measured_resolution_scale_permyriad > kQualityPermyriadV1) {
    return QualityErrorV1::InvalidTimingWindow;
  }
  for (std::size_t index = 0U; index < timings.sample_count; ++index) {
    if (timings.cpu_frame_ns[index] == 0U ||
        timings.cpu_frame_ns[index] > kMaximumAcceptedFrameTimeNs) {
      return QualityErrorV1::InvalidTimingWindow;
    }
    if (backend == platform::lpal::BackendV1::Vulkan &&
        (timings.gpu_frame_ns[index] == 0U ||
         timings.gpu_frame_ns[index] > kMaximumAcceptedFrameTimeNs)) {
      return QualityErrorV1::InvalidTimingWindow;
    }
  }
  return QualityErrorV1::None;
}

[[nodiscard]] std::uint64_t percentile90(
    const std::array<std::uint64_t, kMaximumFrameTimingSamplesV1> &values,
    std::size_t count) noexcept {
  std::array<std::uint64_t, kMaximumFrameTimingSamplesV1> ordered{};
  std::copy_n(values.begin(), count, ordered.begin());
  std::sort(ordered.begin(), ordered.begin() +
                                 static_cast<std::ptrdiff_t>(count));
  const std::size_t rank = (count * 9U + 9U) / 10U;
  return ordered[rank == 0U ? 0U : rank - 1U];
}

[[nodiscard]] std::uint64_t timing_window_hash(
    const FrameTimingWindowV1 &timings) noexcept {
  std::uint64_t hash = kHashOffset;
  hash_integer(hash, timings.contract_version);
  hash_integer(hash, timings.sample_count);
  hash_integer(hash, timings.measured_resolution_scale_permyriad);
  for (std::size_t index = 0U; index < timings.sample_count; ++index) {
    hash_integer(hash, timings.cpu_frame_ns[index]);
    hash_integer(hash, timings.gpu_frame_ns[index]);
  }
  return hash;
}

[[nodiscard]] std::uint64_t input_requirements_hash(
    const AdaptiveQualityInputV1 &input) noexcept {
  std::uint64_t hash = kHashOffset;
  hash_integer(hash, input.display.width);
  hash_integer(hash, input.display.height);
  hash_integer(hash, input.display.refresh_hz);
  const auto &maximum = input.user_maxima;
  hash_integer(hash, maximum.maximum_resolution_scale_permyriad);
  hash_integer(hash, maximum.maximum_frame_rate_hz);
  hash_integer(hash, maximum.maximum_geometry_detail_per_record);
  hash_integer(hash, maximum.maximum_geometry_bytes);
  hash_integer(hash, maximum.maximum_texture_bytes);
  hash_integer(hash, maximum.maximum_lighting_samples_per_pixel);
  hash_integer(hash, maximum.maximum_shadow_samples_per_pixel);
  hash_integer(hash, maximum.maximum_shadow_bytes);
  hash_integer(hash, maximum.maximum_volumetric_samples_per_pixel);
  hash_integer(hash, maximum.maximum_temporal_history_frames);
  hash_integer(hash, maximum.maximum_temporal_bytes);
  hash_integer(hash, maximum.maximum_particles_per_emitter);
  hash_integer(hash, maximum.maximum_streaming_resident_chunks);
  hash_integer(hash, maximum.maximum_streaming_bytes);
  hash_integer(hash, maximum.streaming_chunk_bytes);
  hash_integer(hash, maximum.minimum_memory_headroom_permyriad);
  const auto &accessibility = input.accessibility;
  hash_integer(hash, accessibility.preserve_critical_cue_geometry);
  hash_integer(hash, accessibility.patterned_critical_signals);
  hash_integer(hash, accessibility.text_equivalents);
  hash_integer(hash, accessibility.reduced_motion);
  hash_integer(hash, accessibility.photosensitive_mode);
  hash_integer(hash, accessibility.minimum_critical_cue_pixels);
  hash_integer(hash,
               static_cast<std::uint8_t>(input.events.memory_pressure));
  hash_integer(hash,
               static_cast<std::uint8_t>(input.events.thermal_pressure));
  hash_integer(hash, input.events.device_lost);
  hash_integer(hash, input.events.event_sequence);
  hash_integer(hash, input.events.affected_device_generation);
  return hash;
}

[[nodiscard]] std::uint64_t plan_hash(
    const PresentationPlanV1 &plan) noexcept {
  std::uint64_t hash = kHashOffset;
  hash_integer(hash, plan.contract_version);
  hash_integer(hash, plan.plan_generation);
  hash_integer(hash, static_cast<std::uint8_t>(plan.path));
  hash_integer(hash, static_cast<std::uint8_t>(plan.reason));
  hash_integer(hash, plan.resolution_scale_permyriad);
  hash_integer(hash, plan.render_width);
  hash_integer(hash, plan.render_height);
  hash_integer(hash, plan.geometry_detail_per_record);
  hash_integer(hash, plan.geometry_byte_budget);
  hash_integer(hash, plan.texture_byte_budget);
  hash_integer(hash, plan.lighting_samples_per_pixel);
  hash_integer(hash, plan.shadow_samples_per_pixel);
  hash_integer(hash, plan.shadow_byte_budget);
  hash_integer(hash, plan.volumetric_samples_per_pixel);
  hash_integer(hash, plan.temporal_history_frames);
  hash_integer(hash, plan.temporal_byte_budget);
  hash_integer(hash, plan.particles_per_emitter);
  hash_integer(hash, plan.presentation_hz);
  hash_integer(hash, plan.frame_interval_ns);
  hash_integer(hash, plan.frame_deadline_ns);
  hash_integer(hash, plan.refinement_period_frames);
  hash_integer(hash, plan.streaming_resident_chunks);
  hash_integer(hash, plan.streaming_byte_budget);
  hash_integer(hash, plan.streaming_chunk_bytes);
  hash_integer(hash, plan.streaming_upload_bytes_per_frame);
  hash_integer(hash, plan.reserved_memory_headroom_bytes);
  hash_integer(hash, plan.presentation_memory_budget);
  hash_integer(hash, plan.chunked_refinement);
  hash_integer(hash, plan.graceful_cpu_fallback);
  hash_integer(hash, plan.preserve_critical_cue_geometry);
  hash_integer(hash, plan.patterned_critical_signals);
  hash_integer(hash, plan.text_equivalents);
  hash_integer(hash, plan.reduced_motion);
  hash_integer(hash, plan.photosensitive_mode);
  hash_integer(hash, plan.minimum_critical_cue_pixels);
  hash_integer(hash, plan.full_identical_game);
  hash_integer(hash, plan.canonical_simulation_unchanged);
  hash_integer(hash, plan.topology_and_actor_count_unchanged);
  hash_integer(hash, plan.legal_intents_ai_physics_unchanged);
  hash_integer(hash, plan.save_replay_unchanged);
  return hash;
}

[[nodiscard]] std::uint64_t receipt_hash(
    const AdaptiveQualityReceiptV1 &receipt) noexcept {
  std::uint64_t hash = kHashOffset;
  hash_integer(hash, receipt.contract_version);
  hash_integer(hash, receipt.request_id);
  hash_integer(hash, receipt.canonical_gameplay_digest);
  hash_integer(hash, receipt.capability_receipt_hash);
  hash_integer(hash, receipt.memory_receipt_hash);
  hash_integer(hash, receipt.lpal_authentication_digest);
  hash_integer(hash, receipt.device_generation);
  hash_integer(hash, receipt.timing_window_hash);
  hash_integer(hash, receipt.input_requirements_hash);
  hash_integer(hash, receipt.event_digest);
  hash_integer(hash, receipt.plan_digest);
  hash_integer(hash, receipt.noncanonical_presentation_only);
  return hash;
}

[[nodiscard]] std::uint64_t maximum_requested_memory(
    const UserPresentationMaximaV1 &maxima) noexcept {
  return maxima.maximum_geometry_bytes + maxima.maximum_texture_bytes +
         maxima.maximum_shadow_bytes + maxima.maximum_temporal_bytes +
         maxima.maximum_streaming_bytes;
}

[[nodiscard]] std::uint32_t scaled_count(std::uint32_t maximum,
                                         std::uint32_t quality,
                                         bool require_one) noexcept {
  const std::uint64_t scaled = mul_div(maximum, quality, kQualityPermyriadV1);
  if (scaled == 0U && require_one && maximum != 0U) {
    return 1U;
  }
  return static_cast<std::uint32_t>(scaled);
}

[[nodiscard]] std::uint64_t scaled_bytes(std::uint64_t maximum,
                                         std::uint32_t quality) noexcept {
  return mul_div(maximum, quality, kQualityPermyriadV1);
}

} // namespace

std::uint64_t hash_memory_receipt_v1(
    const platform::lpal::MemoryBudgetV1 &budget,
    const platform::lpal::MemoryReceiptV1 &receipt) noexcept {
  std::uint64_t hash = kHashOffset;
  hash_integer(hash, budget.device_bytes);
  hash_integer(hash, budget.host_bytes);
  hash_integer(hash, receipt.device_reserved);
  hash_integer(hash, receipt.host_reserved);
  hash_integer(hash, receipt.device_peak);
  hash_integer(hash, receipt.host_peak);
  hash_integer(hash, receipt.warmup_allocations);
  hash_integer(hash, receipt.steady_state_allocation_attempts);
  hash_integer(hash, receipt.warmup_sealed);
  return hash;
}

AdaptiveQualityResultV1 AdaptiveRenderQualityPolicyV1::update(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const AuthenticatedLpalReceiptV1 &lpal,
    const AdaptiveQualityInputV1 &input,
    CancellationViewV1 cancellation) noexcept {
  const auto fail = [&](QualityErrorV1 error) noexcept {
    AdaptiveQualityResultV1 result{};
    result.error = error;
    if (initialized_) {
      result.plan = committed_plan_;
      result.receipt = committed_receipt_;
    }
    return result;
  };

  if (cancellation.cancelled()) {
    return fail(QualityErrorV1::Cancelled);
  }
  if (lpal.contract_version != kAdaptiveRenderQualityContractV1 ||
      input.contract_version != kAdaptiveRenderQualityContractV1) {
    return fail(QualityErrorV1::InvalidVersion);
  }
  const auto validation =
      platform::lpal::validate_capability_receipt_v1(capability);
  if (!validation.ok()) {
    return fail(QualityErrorV1::InvalidCapabilityReceipt);
  }
  if (!lpal.capability_validation.ok() ||
      lpal.capability_validation.receipt_hash != validation.receipt_hash ||
      lpal.memory_receipt_hash !=
          hash_memory_receipt_v1(lpal.memory_budget, lpal.memory) ||
      lpal.authentication_digest == 0U) {
    return fail(QualityErrorV1::UnauthenticatedReceipt);
  }
  if (lpal.device_generation == 0U ||
      lpal.device_generation != capability.device_generation ||
      (capability.backend == platform::lpal::BackendV1::CpuSafe &&
       lpal.device_state != platform::lpal::DeviceStateV1::CpuSafe) ||
      (capability.backend == platform::lpal::BackendV1::Vulkan &&
       lpal.device_state == platform::lpal::DeviceStateV1::CpuSafe)) {
    return fail(QualityErrorV1::InvalidDeviceState);
  }
  if (!validate_memory(capability, lpal)) {
    return fail(QualityErrorV1::InvalidMemoryReceipt);
  }
  if (input.display.width == 0U || input.display.height == 0U ||
      input.display.width > kMaximumDisplayExtent ||
      input.display.height > kMaximumDisplayExtent ||
      input.display.refresh_hz == 0U ||
      input.display.refresh_hz > kMaximumRefreshHz) {
    return fail(QualityErrorV1::InvalidTarget);
  }
  const QualityErrorV1 timing_error =
      validate_timing_window(input.timings, capability.backend);
  if (timing_error != QualityErrorV1::None) {
    return fail(timing_error);
  }
  if (!validate_maxima(input.user_maxima)) {
    return fail(QualityErrorV1::InvalidUserMaxima);
  }
  if (!validate_accessibility(input.accessibility)) {
    return fail(QualityErrorV1::InvalidAccessibilityRequirements);
  }
  if (!valid_memory_pressure(input.events.memory_pressure) ||
      !valid_thermal_pressure(input.events.thermal_pressure) ||
      (input.events.event_sequence != 0U &&
       input.events.event_sequence < last_event_sequence_) ||
      (input.events.device_lost &&
       (input.events.event_sequence == 0U || input.events.event_digest == 0U ||
        input.events.affected_device_generation != lpal.device_generation ||
        lpal.device_state != platform::lpal::DeviceStateV1::Lost ||
        input.events.event_sequence <= last_event_sequence_))) {
    return fail(QualityErrorV1::InvalidEvent);
  }
  if (lpal.device_state == platform::lpal::DeviceStateV1::Lost &&
      !input.events.device_lost && lost_device_generation_ == 0U) {
    return fail(QualityErrorV1::InvalidDeviceState);
  }

  const std::uint32_t requested_hz =
      std::min(input.display.refresh_hz,
               input.user_maxima.maximum_frame_rate_hz);
  const std::uint64_t target_ns = kNanosecondsPerSecond / requested_hz;

  std::uint32_t desired_quality =
      std::min(input.user_maxima.maximum_resolution_scale_permyriad,
               input.timings.measured_resolution_scale_permyriad);
  PlanReasonV1 reason = PlanReasonV1::MeasuredSteadyState;
  if (input.timings.sample_count == 0U) {
    desired_quality = std::min(desired_quality, kQualityPermyriadV1 / 2U);
    reason = PlanReasonV1::UnknownTimingSafeStart;
  } else {
    const std::uint64_t cpu_p90 =
        percentile90(input.timings.cpu_frame_ns, input.timings.sample_count);
    std::uint64_t observed_ns = cpu_p90;
    if (capability.backend == platform::lpal::BackendV1::Vulkan) {
      const std::uint64_t gpu_p90 =
          percentile90(input.timings.gpu_frame_ns, input.timings.sample_count);
      observed_ns = std::max(cpu_p90, gpu_p90);
    }
    // The validated operands cap this product at 10^13, so the integer ratio
    // is exact without floating point or a widened implementation type.
    const std::uint64_t timing_quality =
        (static_cast<std::uint64_t>(
             input.timings.measured_resolution_scale_permyriad) *
         target_ns) /
        observed_ns;
    desired_quality = static_cast<std::uint32_t>(std::min<std::uint64_t>(
        {timing_quality,
         static_cast<std::uint64_t>(
             input.user_maxima.maximum_resolution_scale_permyriad),
         static_cast<std::uint64_t>(kQualityPermyriadV1)}));
    if (observed_ns > target_ns) {
      reason = PlanReasonV1::TimingPressure;
    }
  }

  bool use_vulkan = capability.backend == platform::lpal::BackendV1::Vulkan &&
                    lpal.device_state == platform::lpal::DeviceStateV1::Ready &&
                    input.timings.sample_count != 0U;
  std::uint64_t next_lost_generation = lost_device_generation_;
  std::uint8_t next_device_recovery_streak = device_recovery_streak_;
  if (input.events.device_lost) {
    next_lost_generation = lpal.device_generation;
    next_device_recovery_streak = 0U;
    use_vulkan = false;
    desired_quality = std::max(kMinimumResolutionScalePermyriadV1,
                               desired_quality / 2U);
    reason = PlanReasonV1::DeviceLossCpuFallback;
  } else if (next_lost_generation != 0U) {
    if (capability.backend == platform::lpal::BackendV1::Vulkan &&
        lpal.device_state == platform::lpal::DeviceStateV1::Ready &&
        lpal.device_generation > next_lost_generation &&
        input.timings.sample_count != 0U) {
      if (next_device_recovery_streak < kDeviceRecoverySamples) {
        ++next_device_recovery_streak;
      }
      if (next_device_recovery_streak < kDeviceRecoverySamples) {
        use_vulkan = false;
        reason = PlanReasonV1::DeviceRecoveryWarmup;
      } else {
        next_lost_generation = 0U;
        next_device_recovery_streak = 0U;
        use_vulkan = true;
      }
    } else {
      next_device_recovery_streak = 0U;
      use_vulkan = false;
      reason = PlanReasonV1::DeviceLossCpuFallback;
    }
  }

  const std::uint64_t memory_budget = use_vulkan
      ? static_cast<std::uint64_t>(lpal.memory_budget.device_bytes)
      : static_cast<std::uint64_t>(lpal.memory_budget.host_bytes);
  const std::uint64_t memory_reserved = use_vulkan
      ? static_cast<std::uint64_t>(lpal.memory.device_reserved)
      : static_cast<std::uint64_t>(lpal.memory.host_reserved);
  const std::uint64_t available_memory = memory_budget - memory_reserved;
  const std::uint64_t usable_memory = mul_div(
      available_memory,
      kQualityPermyriadV1 -
          input.user_maxima.minimum_memory_headroom_permyriad,
      kQualityPermyriadV1);
  const std::uint64_t requested_memory =
      maximum_requested_memory(input.user_maxima);
  std::uint32_t memory_quality_limit = kQualityPermyriadV1;
  if (requested_memory != 0U && usable_memory < requested_memory) {
    memory_quality_limit = static_cast<std::uint32_t>(
        mul_div(usable_memory, kQualityPermyriadV1, requested_memory));
    if (memory_quality_limit < desired_quality) {
      desired_quality = memory_quality_limit;
      if (reason != PlanReasonV1::DeviceLossCpuFallback &&
          reason != PlanReasonV1::DeviceRecoveryWarmup) {
        reason = PlanReasonV1::MemoryPressure;
      }
    }
  }
  desired_quality =
      std::clamp(desired_quality, kMinimumResolutionScalePermyriadV1,
                 input.user_maxima.maximum_resolution_scale_permyriad);

  if (input.events.memory_pressure == MemoryPressureV1::Warning) {
    desired_quality = std::max(kMinimumResolutionScalePermyriadV1,
                               desired_quality * 3U / 4U);
    reason = PlanReasonV1::MemoryPressure;
  } else if (input.events.memory_pressure == MemoryPressureV1::Critical) {
    desired_quality = std::max(kMinimumResolutionScalePermyriadV1,
                               desired_quality / 2U);
    reason = PlanReasonV1::MemoryPressure;
  }
  if (input.events.thermal_pressure == ThermalPressureV1::Warm) {
    desired_quality = std::max(kMinimumResolutionScalePermyriadV1,
                               desired_quality * 3U / 4U);
    reason = PlanReasonV1::ThermalPressure;
  } else if (input.events.thermal_pressure == ThermalPressureV1::Hot) {
    desired_quality = std::max(kMinimumResolutionScalePermyriadV1,
                               desired_quality / 2U);
    reason = PlanReasonV1::ThermalPressure;
  }

  std::uint32_t next_quality = committed_quality_permyriad_;
  std::uint8_t next_overload_streak = overload_streak_;
  std::uint8_t next_recovery_streak = recovery_streak_;
  if (!initialized_) {
    next_quality = desired_quality;
    next_overload_streak = 0U;
    next_recovery_streak = 0U;
  } else if (input.events.device_lost ||
             input.events.memory_pressure != MemoryPressureV1::Normal ||
             input.events.thermal_pressure != ThermalPressureV1::Nominal) {
    next_quality = std::min(next_quality, desired_quality);
    next_overload_streak = 0U;
    next_recovery_streak = 0U;
  } else if (desired_quality + kHysteresisDeadband < next_quality) {
    next_recovery_streak = 0U;
    if (next_overload_streak < kOverloadSamplesBeforeChange) {
      ++next_overload_streak;
    }
    if (next_overload_streak >= kOverloadSamplesBeforeChange) {
      next_quality = std::max(desired_quality,
                              next_quality > kDegradeStep
                                  ? next_quality - kDegradeStep
                                  : kMinimumResolutionScalePermyriadV1);
      next_overload_streak = 0U;
    }
  } else if (desired_quality > next_quality + kHysteresisDeadband) {
    next_overload_streak = 0U;
    if (next_recovery_streak < kHealthySamplesBeforeChange) {
      ++next_recovery_streak;
    }
    if (next_recovery_streak >= kHealthySamplesBeforeChange) {
      next_quality = std::min(desired_quality, next_quality + kRecoveryStep);
      next_recovery_streak = 0U;
    }
  } else {
    next_overload_streak = 0U;
    next_recovery_streak = 0U;
  }
  next_quality =
      std::clamp(next_quality, kMinimumResolutionScalePermyriadV1,
                 input.user_maxima.maximum_resolution_scale_permyriad);

  if (cancellation.cancelled()) {
    return fail(QualityErrorV1::Cancelled);
  }

  PresentationPlanV1 plan{};
  plan.plan_generation = plan_generation_ + 1U;
  if (plan.plan_generation == 0U) {
    return fail(QualityErrorV1::ArithmeticOverflow);
  }
  plan.path = use_vulkan ? PresentationPathV1::VulkanCandidate
                         : PresentationPathV1::ScalarCpu;
  plan.reason = reason;
  plan.resolution_scale_permyriad = next_quality;
  plan.render_width = static_cast<std::uint32_t>(std::max<std::uint64_t>(
      1U, mul_div(input.display.width, next_quality, kQualityPermyriadV1)));
  plan.render_height = static_cast<std::uint32_t>(std::max<std::uint64_t>(
      1U, mul_div(input.display.height, next_quality, kQualityPermyriadV1)));
  // Resolution keeps its legibility floor while byte budgets may refine below
  // that floor to preserve the authenticated memory headroom invariant.
  const std::uint32_t byte_budget_quality =
      std::min(next_quality, memory_quality_limit);
  plan.geometry_detail_per_record = scaled_count(
      input.user_maxima.maximum_geometry_detail_per_record, next_quality, true);
  plan.geometry_byte_budget =
      scaled_bytes(input.user_maxima.maximum_geometry_bytes,
                   byte_budget_quality);
  plan.texture_byte_budget =
      scaled_bytes(input.user_maxima.maximum_texture_bytes,
                   byte_budget_quality);
  plan.lighting_samples_per_pixel = scaled_count(
      input.user_maxima.maximum_lighting_samples_per_pixel, next_quality, true);
  plan.shadow_samples_per_pixel = scaled_count(
      input.user_maxima.maximum_shadow_samples_per_pixel, next_quality, false);
  plan.shadow_byte_budget =
      scaled_bytes(input.user_maxima.maximum_shadow_bytes,
                   byte_budget_quality);
  plan.volumetric_samples_per_pixel = scaled_count(
      input.user_maxima.maximum_volumetric_samples_per_pixel, next_quality,
      false);
  plan.temporal_history_frames = scaled_count(
      input.user_maxima.maximum_temporal_history_frames, next_quality, false);
  plan.temporal_byte_budget =
      scaled_bytes(input.user_maxima.maximum_temporal_bytes,
                   byte_budget_quality);
  plan.particles_per_emitter = scaled_count(
      input.user_maxima.maximum_particles_per_emitter, next_quality, false);

  plan.presentation_hz = requested_hz;
  if (input.events.thermal_pressure != ThermalPressureV1::Nominal) {
    plan.presentation_hz = std::max(1U, scaled_count(requested_hz, next_quality,
                                                     true));
  }
  plan.frame_interval_ns = kNanosecondsPerSecond / plan.presentation_hz;
  plan.frame_deadline_ns =
      mul_div(plan.frame_interval_ns, 9'000U, kQualityPermyriadV1);
  plan.refinement_period_frames =
      std::max(1U, (kQualityPermyriadV1 + next_quality - 1U) / next_quality);
  plan.streaming_byte_budget =
      scaled_bytes(input.user_maxima.maximum_streaming_bytes,
                   byte_budget_quality);
  plan.streaming_chunk_bytes = std::min(
      input.user_maxima.streaming_chunk_bytes, plan.streaming_byte_budget);
  plan.streaming_resident_chunks = 0U;
  if (plan.streaming_chunk_bytes != 0U) {
    plan.streaming_resident_chunks = static_cast<std::uint32_t>(
        std::min<std::uint64_t>(
            input.user_maxima.maximum_streaming_resident_chunks,
            plan.streaming_byte_budget / plan.streaming_chunk_bytes));
  }
  plan.streaming_upload_bytes_per_frame =
      plan.streaming_chunk_bytes == 0U
          ? 0U
          : std::max<std::uint64_t>(
                1U, plan.streaming_chunk_bytes /
                        std::max(1U, plan.refinement_period_frames));
  plan.reserved_memory_headroom_bytes = available_memory - usable_memory;
  plan.presentation_memory_budget = usable_memory;
  plan.reduced_motion = input.accessibility.reduced_motion;
  plan.photosensitive_mode = input.accessibility.photosensitive_mode;
  plan.minimum_critical_cue_pixels =
      input.accessibility.minimum_critical_cue_pixels;
  if (plan.reduced_motion) {
    plan.volumetric_samples_per_pixel = 0U;
    plan.temporal_history_frames = 0U;
    plan.temporal_byte_budget = 0U;
  }
  if (plan.photosensitive_mode) {
    plan.particles_per_emitter /= 4U;
    plan.volumetric_samples_per_pixel = 0U;
  }

  AdaptiveQualityReceiptV1 receipt{};
  receipt.request_id = input.request_id;
  receipt.canonical_gameplay_digest = input.canonical_gameplay_digest;
  receipt.capability_receipt_hash = validation.receipt_hash;
  receipt.memory_receipt_hash = lpal.memory_receipt_hash;
  receipt.lpal_authentication_digest = lpal.authentication_digest;
  receipt.device_generation = lpal.device_generation;
  receipt.timing_window_hash = timing_window_hash(input.timings);
  receipt.input_requirements_hash = input_requirements_hash(input);
  receipt.event_digest = input.events.event_digest;
  receipt.plan_digest = plan_hash(plan);
  receipt.receipt_digest = receipt_hash(receipt);

  if (cancellation.cancelled()) {
    return fail(QualityErrorV1::Cancelled);
  }

  initialized_ = true;
  overload_streak_ = next_overload_streak;
  recovery_streak_ = next_recovery_streak;
  device_recovery_streak_ = next_device_recovery_streak;
  committed_quality_permyriad_ = next_quality;
  plan_generation_ = plan.plan_generation;
  lost_device_generation_ = next_lost_generation;
  if (input.events.event_sequence != 0U) {
    last_event_sequence_ = input.events.event_sequence;
  }
  committed_plan_digest_ = receipt.plan_digest;
  committed_plan_ = plan;
  committed_receipt_ = receipt;

  return AdaptiveQualityResultV1{.error = QualityErrorV1::None,
                                 .plan = plan,
                                 .receipt = receipt};
}

} // namespace latticewake::render::quality::adaptive::v1
