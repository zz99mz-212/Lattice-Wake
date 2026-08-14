#include "render/quality/adaptive/v1/adaptive_render_quality_v1.hpp"

#include <cassert>
#include <cstdint>
#include <limits>
#include <type_traits>

using namespace latticewake::platform::lpal;
using namespace latticewake::render::quality::adaptive::v1;

namespace {

constexpr std::uint64_t kMiB = UINT64_C(1024) * UINT64_C(1024);
constexpr std::uint64_t kGameplayDigest = UINT64_C(0xa48d0c3e77f1285b);

[[nodiscard]] CapabilityReceiptV1 cpu_capability(std::uint64_t generation = 1U) {
  return cpu_safe_capability_receipt_v1(generation);
}

[[nodiscard]] CapabilityReceiptV1 vulkan_capability(
    std::uint64_t generation = 7U) {
  CapabilityReceiptV1 receipt{};
  receipt.backend = BackendV1::Vulkan;
  receipt.loader_attempted = true;
  receipt.dynamic_rendering = true;
  receipt.synchronization2 = true;
  receipt.timeline_semaphore = true;
  receipt.storage_image_rgba8 = true;
  receipt.storage_image_r32_uint = true;
  receipt.robust_buffer_access = true;
  receipt.loader_api_version = (1U << 22U) | (3U << 12U);
  receipt.device_api_version = receipt.loader_api_version;
  receipt.vendor_id = 0x1002U;
  receipt.device_id = 0x73ffU;
  receipt.driver_version = 19U;
  receipt.queue_family = 2U;
  receipt.device_generation = generation;
  receipt.device_local_budget_bytes = UINT64_C(8) * 1024U * kMiB;
  receipt.host_visible_budget_bytes = UINT64_C(2) * 1024U * kMiB;
  receipt.shader_module_hash = UINT64_C(0x19ac7e31);
  receipt.device_uuid[0] = 0x44U;
  receipt.device_name = "fixture-vulkan-device";
  receipt.driver_name = "fixture-driver";
  receipt.driver_info = "fixture-driver-info";
  return receipt;
}

[[nodiscard]] AuthenticatedLpalReceiptV1 lpal_receipt(
    const CapabilityReceiptV1 &capability, std::size_t host_bytes,
    std::size_t device_bytes, std::size_t host_reserved = 0U,
    std::size_t device_reserved = 0U,
    DeviceStateV1 state = DeviceStateV1::CpuSafe) {
  AuthenticatedLpalReceiptV1 result{};
  result.capability_validation = validate_capability_receipt_v1(capability);
  result.memory_budget = {.device_bytes = device_bytes,
                          .host_bytes = host_bytes};
  result.memory.device_reserved = device_reserved;
  result.memory.host_reserved = host_reserved;
  result.memory.device_peak = device_reserved;
  result.memory.host_peak = host_reserved;
  result.device_state = state;
  result.device_generation = capability.device_generation;
  result.memory_receipt_hash =
      hash_memory_receipt_v1(result.memory_budget, result.memory);
  result.authentication_digest = UINT64_C(0x720de908fe31ac45) ^
                                 result.capability_validation.receipt_hash ^
                                 result.memory_receipt_hash;
  if (result.authentication_digest == 0U) {
    result.authentication_digest = 1U;
  }
  return result;
}

[[nodiscard]] AdaptiveQualityInputV1 input_with_timings(
    std::uint64_t request_id, std::uint64_t cpu_ns, std::uint64_t gpu_ns,
    std::uint32_t samples = 8U) {
  AdaptiveQualityInputV1 input{};
  input.request_id = request_id;
  input.canonical_gameplay_digest = kGameplayDigest;
  input.display = {.width = 2'560U, .height = 1'440U, .refresh_hz = 120U};
  input.timings.sample_count = samples;
  input.timings.measured_resolution_scale_permyriad = 10'000U;
  for (std::size_t index = 0U; index < samples; ++index) {
    input.timings.cpu_frame_ns[index] = cpu_ns + index * 1'000U;
    input.timings.gpu_frame_ns[index] = gpu_ns + index * 1'000U;
  }
  input.user_maxima.maximum_frame_rate_hz = 120U;
  return input;
}

[[nodiscard]] std::uint64_t planned_bytes(
    const PresentationPlanV1 &plan) noexcept {
  return plan.geometry_byte_budget + plan.texture_byte_budget +
         plan.shadow_byte_budget + plan.temporal_byte_budget +
         plan.streaming_byte_budget;
}

void low_unknown_cpu_is_bounded_and_full_game() {
  const CapabilityReceiptV1 capability = cpu_capability();
  const auto lpal = lpal_receipt(capability, 256U * kMiB, 0U, 64U * kMiB);
  auto input = input_with_timings(1U, 1U, 0U, 0U);
  input.display = {.width = 1'366U, .height = 768U, .refresh_hz = 60U};

  AdaptiveRenderQualityPolicyV1 policy{};
  const auto result = policy.update(capability, lpal, input);
  assert(result.ok());
  assert(result.plan.path == PresentationPathV1::ScalarCpu);
  assert(result.plan.reason == PlanReasonV1::MemoryPressure);
  assert(result.plan.resolution_scale_permyriad >=
         kMinimumResolutionScalePermyriadV1);
  assert(planned_bytes(result.plan) <= result.plan.presentation_memory_budget);
  assert(result.plan.reserved_memory_headroom_bytes >=
         (192U * kMiB) / 5U);
  assert(result.plan.chunked_refinement &&
         result.plan.graceful_cpu_fallback);
  assert(result.plan.full_identical_game &&
         result.plan.canonical_simulation_unchanged &&
         result.plan.topology_and_actor_count_unchanged &&
         result.plan.legal_intents_ai_physics_unchanged &&
         result.plan.save_replay_unchanged);
  assert(result.receipt.canonical_gameplay_digest == kGameplayDigest);
  assert(result.receipt.noncanonical_presentation_only);
}

void high_hardware_derives_high_plan_without_profile_caps() {
  const CapabilityReceiptV1 capability = vulkan_capability();
  const auto lpal = lpal_receipt(capability, 1024U * kMiB, 4096U * kMiB,
                                 64U * kMiB, 128U * kMiB,
                                 DeviceStateV1::Ready);
  const auto input = input_with_timings(2U, 2'000'000U, 4'000'000U);

  AdaptiveRenderQualityPolicyV1 policy{};
  const auto first = policy.update(capability, lpal, input);
  assert(first.ok());
  assert(first.plan.path == PresentationPathV1::VulkanCandidate);
  assert(first.plan.resolution_scale_permyriad == 10'000U);
  assert(first.plan.render_width == input.display.width);
  assert(first.plan.render_height == input.display.height);
  assert(first.plan.geometry_detail_per_record ==
         input.user_maxima.maximum_geometry_detail_per_record);
  assert(first.plan.texture_byte_budget ==
         input.user_maxima.maximum_texture_bytes);
  assert(first.plan.presentation_hz == 120U);
  assert(first.receipt.capability_receipt_hash ==
         lpal.capability_validation.receipt_hash);
  assert(first.receipt.memory_receipt_hash == lpal.memory_receipt_hash);
  assert(first.receipt.input_requirements_hash != 0U &&
         first.receipt.plan_digest != 0U && first.receipt.receipt_digest != 0U);
}

void hysteresis_prevents_timing_oscillation() {
  const CapabilityReceiptV1 capability = vulkan_capability(8U);
  const auto lpal = lpal_receipt(capability, 1024U * kMiB, 4096U * kMiB,
                                 0U, 0U, DeviceStateV1::Ready);
  AdaptiveRenderQualityPolicyV1 policy{};
  auto input = input_with_timings(10U, 7'800'000U, 8'300'000U);
  const auto initial = policy.update(capability, lpal, input);
  assert(initial.ok());
  const std::uint32_t stable_scale = initial.plan.resolution_scale_permyriad;
  for (std::uint32_t pass = 0U; pass < 12U; ++pass) {
    input.request_id++;
    const std::uint64_t gpu =
        (pass & 1U) == 0U ? 8'100'000U : 8'500'000U;
    for (std::size_t index = 0U; index < input.timings.sample_count; ++index) {
      input.timings.gpu_frame_ns[index] = gpu;
    }
    const auto result = policy.update(capability, lpal, input);
    assert(result.ok());
    assert(result.plan.resolution_scale_permyriad == stable_scale);
  }
}

void pressure_loss_and_generation_fenced_recovery() {
  CapabilityReceiptV1 capability = vulkan_capability(11U);
  auto lpal = lpal_receipt(capability, 1024U * kMiB, 4096U * kMiB,
                           64U * kMiB, 128U * kMiB, DeviceStateV1::Ready);
  AdaptiveRenderQualityPolicyV1 policy{};
  auto input = input_with_timings(30U, 2'000'000U, 4'000'000U);
  const auto high = policy.update(capability, lpal, input);
  assert(high.ok() && high.plan.path == PresentationPathV1::VulkanCandidate);

  input.request_id++;
  input.events.memory_pressure = MemoryPressureV1::Critical;
  const auto pressured = policy.update(capability, lpal, input);
  assert(pressured.ok());
  assert(pressured.plan.reason == PlanReasonV1::MemoryPressure);
  assert(pressured.plan.resolution_scale_permyriad <
         high.plan.resolution_scale_permyriad);
  assert(pressured.receipt.canonical_gameplay_digest ==
         high.receipt.canonical_gameplay_digest);

  input.request_id++;
  input.events.memory_pressure = MemoryPressureV1::Normal;
  input.events.thermal_pressure = ThermalPressureV1::Hot;
  const auto thermal = policy.update(capability, lpal, input);
  assert(thermal.ok());
  assert(thermal.plan.reason == PlanReasonV1::ThermalPressure);
  assert(thermal.plan.presentation_hz < high.plan.presentation_hz);
  assert(thermal.receipt.canonical_gameplay_digest == kGameplayDigest);

  input.request_id++;
  input.events.thermal_pressure = ThermalPressureV1::Nominal;
  input.events.device_lost = true;
  input.events.event_sequence = 1U;
  input.events.affected_device_generation = capability.device_generation;
  input.events.event_digest = UINT64_C(0xd1057);
  lpal.device_state = DeviceStateV1::Lost;
  const auto lost = policy.update(capability, lpal, input);
  assert(lost.ok());
  assert(lost.plan.path == PresentationPathV1::ScalarCpu);
  assert(lost.plan.reason == PlanReasonV1::DeviceLossCpuFallback);
  assert(lost.receipt.canonical_gameplay_digest == kGameplayDigest);

  capability = vulkan_capability(12U);
  lpal = lpal_receipt(capability, 1024U * kMiB, 4096U * kMiB, 64U * kMiB,
                      128U * kMiB, DeviceStateV1::Ready);
  input.events = {};
  for (std::uint32_t attempt = 1U; attempt <= 4U; ++attempt) {
    input.request_id++;
    const auto recovered = policy.update(capability, lpal, input);
    assert(recovered.ok());
    if (attempt < 4U) {
      assert(recovered.plan.path == PresentationPathV1::ScalarCpu);
      assert(recovered.plan.reason == PlanReasonV1::DeviceRecoveryWarmup);
    } else {
      assert(recovered.plan.path == PresentationPathV1::VulkanCandidate);
    }
    assert(recovered.receipt.canonical_gameplay_digest == kGameplayDigest);
  }
}

void accessibility_is_invariant_across_quality_plans() {
  const CapabilityReceiptV1 cpu = cpu_capability(4U);
  const auto cpu_lpal = lpal_receipt(cpu, 256U * kMiB, 0U, 32U * kMiB);
  const CapabilityReceiptV1 gpu = vulkan_capability(14U);
  const auto gpu_lpal = lpal_receipt(gpu, 1024U * kMiB, 4096U * kMiB, 0U,
                                     0U, DeviceStateV1::Ready);
  auto low_input = input_with_timings(50U, 28'000'000U, 0U);
  low_input.accessibility.reduced_motion = true;
  low_input.accessibility.photosensitive_mode = true;
  low_input.accessibility.minimum_critical_cue_pixels = 6U;
  auto high_input = input_with_timings(51U, 1'000'000U, 2'000'000U);
  high_input.accessibility = low_input.accessibility;

  AdaptiveRenderQualityPolicyV1 low_policy{};
  AdaptiveRenderQualityPolicyV1 high_policy{};
  const auto low = low_policy.update(cpu, cpu_lpal, low_input);
  const auto high = high_policy.update(gpu, gpu_lpal, high_input);
  assert(low.ok() && high.ok());
  assert(low.receipt.canonical_gameplay_digest ==
         high.receipt.canonical_gameplay_digest);
  assert(low.plan.preserve_critical_cue_geometry &&
         high.plan.preserve_critical_cue_geometry);
  assert(low.plan.patterned_critical_signals &&
         high.plan.patterned_critical_signals);
  assert(low.plan.text_equivalents && high.plan.text_equivalents);
  assert(low.plan.minimum_critical_cue_pixels == 6U &&
         high.plan.minimum_critical_cue_pixels == 6U);
  assert(low.plan.temporal_history_frames == 0U &&
         high.plan.temporal_history_frames == 0U);
  assert(low.plan.volumetric_samples_per_pixel == 0U &&
         high.plan.volumetric_samples_per_pixel == 0U);
}

void malformed_overflow_and_forged_receipts_fail_closed() {
  const CapabilityReceiptV1 capability = cpu_capability(20U);
  const auto lpal = lpal_receipt(capability, 512U * kMiB, 0U);
  const auto valid = input_with_timings(60U, 10'000'000U, 0U);

  AdaptiveRenderQualityPolicyV1 policy{};
  auto forged_lpal = lpal;
  forged_lpal.capability_validation.receipt_hash ^= 1U;
  assert(policy.update(capability, forged_lpal, valid).error ==
         QualityErrorV1::UnauthenticatedReceipt);

  auto invalid_memory = lpal;
  invalid_memory.memory.host_reserved = invalid_memory.memory_budget.host_bytes + 1U;
  invalid_memory.memory.host_peak = invalid_memory.memory.host_reserved;
  invalid_memory.memory_receipt_hash = hash_memory_receipt_v1(
      invalid_memory.memory_budget, invalid_memory.memory);
  assert(policy.update(capability, invalid_memory, valid).error ==
         QualityErrorV1::InvalidMemoryReceipt);

  auto overflow = valid;
  overflow.user_maxima.maximum_geometry_bytes =
      std::numeric_limits<std::uint64_t>::max();
  overflow.user_maxima.maximum_texture_bytes = 1U;
  assert(policy.update(capability, lpal, overflow).error ==
         QualityErrorV1::InvalidUserMaxima);

  auto bad_timing = valid;
  bad_timing.timings.cpu_frame_ns[0] = 0U;
  assert(policy.update(capability, lpal, bad_timing).error ==
         QualityErrorV1::InvalidTimingWindow);

  auto inaccessible = valid;
  inaccessible.accessibility.patterned_critical_signals = false;
  assert(policy.update(capability, lpal, inaccessible).error ==
         QualityErrorV1::InvalidAccessibilityRequirements);

  CapabilityReceiptV1 malformed_capability = capability;
  malformed_capability.schema_version++;
  assert(policy.update(malformed_capability, lpal, valid).error ==
         QualityErrorV1::InvalidCapabilityReceipt);
}

struct CancelAfter final {
  std::uint32_t calls{};
  std::uint32_t cancel_at{};
};

[[nodiscard]] bool cancel_query(void *context) noexcept {
  auto &state = *static_cast<CancelAfter *>(context);
  ++state.calls;
  return state.calls >= state.cancel_at;
}

void cancellation_is_atomic() {
  const CapabilityReceiptV1 capability = vulkan_capability(30U);
  const auto lpal = lpal_receipt(capability, 1024U * kMiB, 4096U * kMiB, 0U,
                                 0U, DeviceStateV1::Ready);
  AdaptiveRenderQualityPolicyV1 policy{};
  auto input = input_with_timings(70U, 2'000'000U, 4'000'000U);
  const auto committed = policy.update(capability, lpal, input);
  assert(committed.ok());
  const std::uint64_t generation = policy.committed_generation();
  const std::uint64_t digest = policy.committed_plan_digest();

  input.request_id++;
  input.events.memory_pressure = MemoryPressureV1::Critical;
  CancelAfter cancel{.calls = 0U, .cancel_at = 2U};
  const auto cancelled = policy.update(
      capability, lpal, input,
      CancellationViewV1{.query = cancel_query, .context = &cancel});
  assert(cancelled.error == QualityErrorV1::Cancelled);
  assert(policy.committed_generation() == generation);
  assert(policy.committed_plan_digest() == digest);
  assert(cancelled.plan.plan_generation == committed.plan.plan_generation);
  assert(cancelled.receipt.receipt_digest == committed.receipt.receipt_digest);
}

} // namespace

int main() {
  static_assert(std::is_standard_layout_v<AuthenticatedLpalReceiptV1>);
  static_assert(std::is_standard_layout_v<AdaptiveQualityInputV1>);
  static_assert(sizeof(FrameTimingWindowV1) <= 512U);
  static_assert(sizeof(PresentationPlanV1) <= 512U);
  static_assert(sizeof(AdaptiveRenderQualityPolicyV1) <= 1024U);

  low_unknown_cpu_is_bounded_and_full_game();
  high_hardware_derives_high_plan_without_profile_caps();
  hysteresis_prevents_timing_oscillation();
  pressure_loss_and_generation_fenced_recovery();
  accessibility_is_invariant_across_quality_plans();
  malformed_overflow_and_forged_receipts_fail_closed();
  cancellation_is_atomic();
  return 0;
}
