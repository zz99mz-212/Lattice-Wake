#include "render/backends/vulkan/composition/v1/composition_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::render::backends::vulkan::composition::v1 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void hash_byte(std::uint64_t &hash, std::uint8_t byte) noexcept {
  hash ^= static_cast<std::uint64_t>(byte);
  hash *= kFnvPrime;
}

void hash_u64(std::uint64_t &hash, std::uint64_t value) noexcept {
  for (std::size_t byte = 0; byte < sizeof(value); ++byte) {
    hash_byte(hash, static_cast<std::uint8_t>(value & UINT64_C(0xff)));
    value >>= 8U;
  }
}

void hash_bool(std::uint64_t &hash, bool value) noexcept {
  hash_u64(hash, value ? UINT64_C(1) : UINT64_C(0));
}

[[nodiscard]] bool valid_fraction(std::uint32_t numerator,
                                  std::uint32_t denominator) noexcept {
  return numerator != 0 && denominator != 0 && numerator <= denominator;
}

[[nodiscard]] bool checked_add(std::size_t left, std::size_t right,
                               std::size_t &result) noexcept {
  if (right > std::numeric_limits<std::size_t>::max() - left) return false;
  result = left + right;
  return true;
}

[[nodiscard]] bool checked_multiply(std::size_t left, std::size_t right,
                                    std::size_t &result) noexcept {
  if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left)
    return false;
  result = left * right;
  return true;
}

[[nodiscard]] std::size_t fraction_of(std::uint64_t bytes,
                                      std::uint32_t numerator,
                                      std::uint32_t denominator) noexcept {
  if (!valid_fraction(numerator, denominator)) return 0;
  const std::uint64_t quotient = bytes / denominator;
  const std::uint64_t remainder = bytes % denominator;
  const std::uint64_t scaled_quotient = quotient * numerator;
  const std::uint64_t scaled_remainder =
      (remainder * numerator) / denominator;
  const std::uint64_t total = scaled_quotient + scaled_remainder;
  if (total > static_cast<std::uint64_t>(
                  std::numeric_limits<std::size_t>::max())) {
    return std::numeric_limits<std::size_t>::max();
  }
  return static_cast<std::size_t>(total);
}

[[nodiscard]] bool valid_budget_policy(
    const CompositionBudgetPolicyV1 &budget) noexcept {
  return valid_fraction(budget.consumer_device_numerator,
                        budget.consumer_device_denominator) &&
         valid_fraction(budget.consumer_host_numerator,
                        budget.consumer_host_denominator) &&
         valid_fraction(budget.prosumer_device_numerator,
                        budget.prosumer_device_denominator) &&
         valid_fraction(budget.prosumer_host_numerator,
                        budget.prosumer_host_denominator) &&
         budget.consumer_device_numerator == 1 &&
         budget.consumer_device_denominator == 64 &&
         budget.consumer_host_numerator == 1 &&
         budget.consumer_host_denominator == 128 &&
         budget.prosumer_device_numerator == 1 &&
         budget.prosumer_device_denominator == 32 &&
         budget.prosumer_host_numerator == 1 &&
         budget.prosumer_host_denominator == 64;
}

[[nodiscard]] bool surface_is_valid(
    const CompositionSurfaceBindingV1 &surface) noexcept {
  return surface.device_generation != 0 && surface.surface_generation != 0 &&
         surface.width != 0 && surface.height != 0 && surface.format != 0 &&
         surface.color_space == 0 &&
         surface.image_count >= kCompositionFramesInFlightV1 &&
         surface.image_count <= kCompositionMaximumImageCountV1 &&
         (surface.image_usage & kCompositionColorAttachmentUsageV1) != 0 &&
         surface.present_layout == kCompositionPresentLayoutV1;
}

}  // namespace

CompositionGateResultV1 evaluate_composition_evidence_v1(
    const CompositionEvidenceV1 &evidence) noexcept {
  CompositionGateResultV1 result{};
  const auto capability_validation =
      platform::lpal::validate_capability_receipt_v1(evidence.capability);
  result.capability_receipt_hash = capability_validation.receipt_hash;
  if (!capability_validation.ok() ||
      evidence.capability.backend != platform::lpal::BackendV1::Vulkan ||
      !evidence.capability.available ||
      !evidence.capability.dynamic_rendering ||
      !evidence.capability.synchronization2 ||
      !evidence.capability.robust_buffer_access) {
    result.error = CompositionGateErrorV1::InvalidCapabilityReceipt;
    return result;
  }
  if (evidence.contract_version != kCompositionContractVersionV1 ||
      !valid_budget_policy(evidence.budget) ||
      (evidence.profile != CompositionProfileV1::Consumer &&
       evidence.profile != CompositionProfileV1::Prosumer)) {
    result.error = CompositionGateErrorV1::InvalidConfiguration;
    return result;
  }
  if (evidence.memory_budget_source !=
      CompositionMemoryBudgetSourceV1::VulkanExtMemoryBudget) {
    result.error = CompositionGateErrorV1::MemoryBudgetUnavailable;
    return result;
  }
  if (evidence.capability_receipt_hash != capability_validation.receipt_hash ||
      evidence.surface.device_generation !=
          evidence.capability.device_generation ||
      !surface_is_valid(evidence.surface)) {
    result.error = surface_is_valid(evidence.surface)
                       ? CompositionGateErrorV1::InvalidConfiguration
                       : CompositionGateErrorV1::InvalidSurface;
    return result;
  }

  const bool consumer = evidence.profile == CompositionProfileV1::Consumer;
  const std::uint32_t device_numerator =
      consumer ? evidence.budget.consumer_device_numerator
               : evidence.budget.prosumer_device_numerator;
  const std::uint32_t device_denominator =
      consumer ? evidence.budget.consumer_device_denominator
               : evidence.budget.prosumer_device_denominator;
  const std::uint32_t host_numerator =
      consumer ? evidence.budget.consumer_host_numerator
               : evidence.budget.prosumer_host_numerator;
  const std::uint32_t host_denominator =
      consumer ? evidence.budget.consumer_host_denominator
               : evidence.budget.prosumer_host_denominator;
  result.capability_device_budget_bytes = fraction_of(
      evidence.capability.device_local_budget_bytes, device_numerator,
      device_denominator);
  result.capability_host_budget_bytes = fraction_of(
      evidence.capability.host_visible_budget_bytes, host_numerator,
      host_denominator);
  result.governed_device_budget_bytes =
      evidence.budget.scheduler_device_cap_bytes == 0
          ? result.capability_device_budget_bytes
          : std::min(result.capability_device_budget_bytes,
                     evidence.budget.scheduler_device_cap_bytes);
  result.governed_host_budget_bytes =
      evidence.budget.scheduler_host_cap_bytes == 0
          ? result.capability_host_budget_bytes
          : std::min(result.capability_host_budget_bytes,
                     evidence.budget.scheduler_host_cap_bytes);
  if (result.capability_device_budget_bytes == 0 ||
      result.capability_host_budget_bytes == 0 ||
      (evidence.budget.scheduler_device_cap_bytes != 0 &&
       evidence.budget.scheduler_device_cap_bytes >
           result.capability_device_budget_bytes) ||
      (evidence.budget.scheduler_host_cap_bytes != 0 &&
       evidence.budget.scheduler_host_cap_bytes >
           result.capability_host_budget_bytes) ||
      evidence.persistent_device_bytes > result.governed_device_budget_bytes ||
      evidence.persistent_host_bytes > result.governed_host_budget_bytes) {
    result.error = CompositionGateErrorV1::ResourceBudgetExceeded;
    return result;
  }

  std::size_t required_upload_bytes{};
  if (!checked_multiply(core::kMaximumScenePacketRecordsV1,
                        sizeof(core::ScenePacketRecordV1),
                        required_upload_bytes)) {
    result.error = CompositionGateErrorV1::InvalidResourceEvidence;
    return result;
  }
  std::size_t required_upload_total_bytes{};
  if (!checked_multiply(required_upload_bytes, kCompositionFramesInFlightV1,
                        required_upload_total_bytes)) {
    result.error = CompositionGateErrorV1::InvalidResourceEvidence;
    return result;
  }
  if (evidence.shader_module_hash == 0 ||
      evidence.shader_module_hash != evidence.capability.shader_module_hash ||
      !evidence.capability.timeline_semaphore ||
      evidence.workgroup_x != kCompositionWorkgroupXV1 ||
      evidence.workgroup_y != kCompositionWorkgroupYV1 ||
      evidence.workgroup_z != kCompositionWorkgroupZV1) {
    result.error = CompositionGateErrorV1::InvalidShaderRecipe;
    return result;
  }
  if (evidence.pipeline_identity_hash == 0 ||
      evidence.descriptor_layout_identity_hash == 0 ||
      evidence.record_capacity != core::kMaximumScenePacketRecordsV1 ||
      evidence.upload_slot_count != kCompositionFramesInFlightV1 ||
      evidence.upload_capacity_bytes < required_upload_total_bytes ||
      evidence.persistent_device_bytes == 0 ||
      evidence.persistent_host_bytes == 0 ||
      evidence.warmup_object_creations == 0 ||
      evidence.warmup_readback_bytes == 0 ||
      evidence.observed_steady_state_frames == 0 ||
      evidence.steady_state_object_creations != 0 ||
      evidence.steady_state_readback_bytes != 0 ||
      evidence.warmup_gpu_hash == 0 ||
      evidence.warmup_gpu_hash != evidence.warmup_cpu_hash ||
      !evidence.persistent_resources || !evidence.warmup_sealed ||
      !evidence.exact_warmup_parity ||
      !evidence.steady_state_readback_disabled ||
      !evidence.direct_swapchain_recording) {
    result.error = CompositionGateErrorV1::InvalidResourceEvidence;
    return result;
  }
  std::size_t upload_slot_sum{};
  for (const std::size_t slot_bytes : evidence.upload_slot_capacity_bytes) {
    if (slot_bytes < required_upload_bytes ||
        !checked_add(upload_slot_sum, slot_bytes, upload_slot_sum)) {
      result.error = CompositionGateErrorV1::InvalidResourceEvidence;
      return result;
    }
  }
  if (upload_slot_sum != evidence.upload_capacity_bytes) {
    result.error = CompositionGateErrorV1::InvalidResourceEvidence;
    return result;
  }
  // Upload storage is persistent host state. A proposal that advertises more
  // upload bytes than its persistent host allocation cannot describe the
  // claimed triple-ring resource inventory, even when the device budget is
  // otherwise within policy.
  if (evidence.upload_capacity_bytes > evidence.persistent_host_bytes) {
    result.error = CompositionGateErrorV1::InvalidResourceEvidence;
    return result;
  }
  if (!evidence.format_path_admitted) {
    result.error = CompositionGateErrorV1::FormatPathUnavailable;
    return result;
  }
  if (!evidence.presentation_direct_record_seam_available) {
    result.error = CompositionGateErrorV1::PresentationDirectSeamUnavailable;
    return result;
  }
  if (!evidence.production_direct_admission_issuer_available) {
    result.error = CompositionGateErrorV1::DirectAdmissionIssuerUnavailable;
    return result;
  }

  // This validator deliberately never turns a public value receipt into an
  // admission. A future private composition owner must issue that token after
  // independently observing the exact Vulkan objects and synchronization.
  result.error = CompositionGateErrorV1::None;
  result.admission_proved = false;
  return result;
}

std::uint64_t composition_evidence_binding_v1(
    const CompositionEvidenceV1 &evidence) noexcept {
  const auto capability_validation =
      platform::lpal::validate_capability_receipt_v1(evidence.capability);
  std::uint64_t hash = kFnvOffset;
  hash_u64(hash, evidence.contract_version);
  hash_u64(hash, capability_validation.receipt_hash);
  hash_u64(hash, evidence.capability_receipt_hash);
  hash_u64(hash, evidence.surface.device_generation);
  hash_u64(hash, evidence.surface.surface_generation);
  hash_u64(hash, evidence.surface.width);
  hash_u64(hash, evidence.surface.height);
  hash_u64(hash, evidence.surface.format);
  hash_u64(hash, evidence.surface.color_space);
  hash_u64(hash, evidence.surface.image_count);
  hash_u64(hash, evidence.surface.image_usage);
  hash_u64(hash, evidence.surface.present_layout);
  hash_u64(hash, static_cast<std::uint8_t>(evidence.profile));
  hash_u64(hash, evidence.budget.consumer_device_numerator);
  hash_u64(hash, evidence.budget.consumer_device_denominator);
  hash_u64(hash, evidence.budget.consumer_host_numerator);
  hash_u64(hash, evidence.budget.consumer_host_denominator);
  hash_u64(hash, evidence.budget.prosumer_device_numerator);
  hash_u64(hash, evidence.budget.prosumer_device_denominator);
  hash_u64(hash, evidence.budget.prosumer_host_numerator);
  hash_u64(hash, evidence.budget.prosumer_host_denominator);
  hash_u64(hash, static_cast<std::uint64_t>(
                    evidence.budget.scheduler_device_cap_bytes));
  hash_u64(hash, static_cast<std::uint64_t>(
                    evidence.budget.scheduler_host_cap_bytes));
  hash_u64(hash, static_cast<std::uint8_t>(evidence.memory_budget_source));
  hash_u64(hash, evidence.shader_module_hash);
  hash_u64(hash, evidence.pipeline_identity_hash);
  hash_u64(hash, evidence.descriptor_layout_identity_hash);
  hash_u64(hash, evidence.workgroup_x);
  hash_u64(hash, evidence.workgroup_y);
  hash_u64(hash, evidence.workgroup_z);
  hash_u64(hash, static_cast<std::uint64_t>(evidence.record_capacity));
  hash_u64(hash, evidence.upload_slot_count);
  for (const std::size_t slot_bytes : evidence.upload_slot_capacity_bytes)
    hash_u64(hash, static_cast<std::uint64_t>(slot_bytes));
  hash_u64(hash, static_cast<std::uint64_t>(evidence.upload_capacity_bytes));
  hash_u64(hash, static_cast<std::uint64_t>(evidence.persistent_device_bytes));
  hash_u64(hash, static_cast<std::uint64_t>(evidence.persistent_host_bytes));
  hash_u64(hash, static_cast<std::uint64_t>(evidence.warmup_object_creations));
  hash_u64(hash, static_cast<std::uint64_t>(evidence.warmup_readback_bytes));
  hash_u64(hash, static_cast<std::uint64_t>(
                    evidence.observed_steady_state_frames));
  hash_u64(hash, static_cast<std::uint64_t>(
                    evidence.steady_state_object_creations));
  hash_u64(hash, static_cast<std::uint64_t>(
                    evidence.steady_state_readback_bytes));
  hash_u64(hash, evidence.warmup_gpu_hash);
  hash_u64(hash, evidence.warmup_cpu_hash);
  hash_bool(hash, evidence.persistent_resources);
  hash_bool(hash, evidence.warmup_sealed);
  hash_bool(hash, evidence.exact_warmup_parity);
  hash_bool(hash, evidence.steady_state_readback_disabled);
  hash_bool(hash, evidence.direct_swapchain_recording);
  hash_bool(hash, evidence.presentation_direct_record_seam_available);
  hash_bool(hash, evidence.production_direct_admission_issuer_available);
  hash_bool(hash, evidence.format_path_admitted);
  return hash == 0 ? UINT64_C(1) : hash;
}

}  // namespace latticewake::render::backends::vulkan::composition::v1
