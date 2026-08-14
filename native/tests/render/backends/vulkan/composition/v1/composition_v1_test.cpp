#include "render/backends/vulkan/composition/v1/composition_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>

using namespace latticewake;
using namespace latticewake::render;
namespace composition =
    latticewake::render::backends::vulkan::composition::v1;

namespace {

bool expect(bool condition, const char *label) {
  if (condition) return true;
  std::cerr << "FAIL: " << label << '\n';
  return false;
}

platform::lpal::CapabilityReceiptV1 capability() {
  platform::lpal::CapabilityReceiptV1 value{};
  value.backend = platform::lpal::BackendV1::Vulkan;
  value.available = true;
  value.loader_attempted = true;
  value.dynamic_rendering = true;
  value.synchronization2 = true;
  value.timeline_semaphore = true;
  value.storage_image_rgba8 = true;
  value.storage_image_r32_uint = true;
  value.robust_buffer_access = true;
  value.loader_api_version = (1U << 22U) | (3U << 12U);
  value.device_api_version = value.loader_api_version;
  value.vendor_id = 0x1002;
  value.device_id = 0x73ff;
  value.driver_version = 1;
  value.queue_family = 2;
  value.device_generation = 7;
  value.device_local_budget_bytes = UINT64_C(8) * 1024U * 1024U * 1024U;
  value.host_visible_budget_bytes = UINT64_C(512) * 1024U * 1024U;
  value.shader_module_hash = UINT64_C(0xa11ce55e);
  value.device_uuid[0] = 1;
  value.device_name = "composition host fixture";
  value.driver_name = "not-a-vulkan-device-claim";
  value.driver_info = "proposal-only evidence";
  return value;
}

composition::CompositionEvidenceV1 evidence() {
  composition::CompositionEvidenceV1 value{};
  value.capability = capability();
  value.capability_receipt_hash =
      platform::lpal::validate_capability_receipt_v1(value.capability)
          .receipt_hash;
  value.surface.device_generation = value.capability.device_generation;
  value.surface.surface_generation = 11;
  value.surface.width = 640;
  value.surface.height = 360;
  value.surface.format = 50;
  value.surface.color_space = 0;  // VK_COLOR_SPACE_SRGB_NONLINEAR_KHR.
  value.surface.image_count = 3;
  value.surface.image_usage = composition::kCompositionColorAttachmentUsageV1;
  value.surface.present_layout = composition::kCompositionPresentLayoutV1;
  value.memory_budget_source =
      composition::CompositionMemoryBudgetSourceV1::VulkanExtMemoryBudget;
  value.shader_module_hash = value.capability.shader_module_hash;
  value.pipeline_identity_hash = 0x1234;
  value.descriptor_layout_identity_hash = 0x5678;
  value.record_capacity = core::kMaximumScenePacketRecordsV1;
  value.upload_slot_count = composition::kCompositionFramesInFlightV1;
  constexpr std::size_t slot_bytes =
      core::kMaximumScenePacketRecordsV1 * sizeof(core::ScenePacketRecordV1);
  value.upload_slot_capacity_bytes.fill(slot_bytes);
  value.upload_capacity_bytes = slot_bytes *
                                composition::kCompositionFramesInFlightV1;
  value.persistent_device_bytes = 8U * 1024U * 1024U;
  value.persistent_host_bytes = 1U * 1024U * 1024U;
  value.warmup_object_creations = 19;
  value.warmup_readback_bytes = 640U * 360U * sizeof(std::uint32_t);
  value.observed_steady_state_frames = 3;
  value.steady_state_object_creations = 0;
  value.steady_state_readback_bytes = 0;
  value.warmup_gpu_hash = 0x4242;
  value.warmup_cpu_hash = value.warmup_gpu_hash;
  value.persistent_resources = true;
  value.warmup_sealed = true;
  value.exact_warmup_parity = true;
  value.steady_state_readback_disabled = true;
  value.direct_swapchain_recording = true;
  value.presentation_direct_record_seam_available = true;
  value.production_direct_admission_issuer_available = true;
  value.format_path_admitted = true;
  return value;
}

using Mutator = void (*)(composition::CompositionEvidenceV1 &);

bool hostile(const char *name, Mutator mutate) {
  const auto original = evidence();
  auto changed = original;
  mutate(changed);
  const auto original_binding =
      composition::composition_evidence_binding_v1(original);
  const auto changed_binding =
      composition::composition_evidence_binding_v1(changed);
  const auto result = composition::evaluate_composition_evidence_v1(changed);
  const bool rejected = !result.structurally_valid();
  const bool rebound = changed_binding != original_binding;
  return expect(rejected || rebound, name);
}

bool baseline_and_budget_policy() {
  const auto value = evidence();
  const auto capability_validation =
      platform::lpal::validate_capability_receipt_v1(value.capability);
  if (!expect(capability_validation.ok(), "fixture capability validates"))
    return false;
  const auto result = composition::evaluate_composition_evidence_v1(value);
  bool ok = true;
  ok &= expect(result.error == composition::CompositionGateErrorV1::None,
               "complete proposal validates");
  ok &= expect(!result.admission_proved,
               "proposal validation never proves admission");
  ok &= expect(result.capability_device_budget_bytes ==
                   value.capability.device_local_budget_bytes / 64U,
               "consumer device budget derives from hardware receipt");
  ok &= expect(result.capability_host_budget_bytes ==
                   value.capability.host_visible_budget_bytes / 128U,
               "consumer host budget derives from hardware receipt");

  auto missing_presentation = value;
  missing_presentation.presentation_direct_record_seam_available = false;
  const auto presentation_result =
      composition::evaluate_composition_evidence_v1(missing_presentation);
  ok &= expect(
      presentation_result.error ==
          composition::CompositionGateErrorV1::PresentationDirectSeamUnavailable,
      "missing presentation direct seam blocks");

  auto missing_issuer = value;
  missing_issuer.production_direct_admission_issuer_available = false;
  const auto issuer_result =
      composition::evaluate_composition_evidence_v1(missing_issuer);
  ok &= expect(
      issuer_result.error ==
          composition::CompositionGateErrorV1::DirectAdmissionIssuerUnavailable,
      "missing production issuer blocks");

  auto prosumer = value;
  prosumer.profile = composition::CompositionProfileV1::Prosumer;
  const auto prosumer_result =
      composition::evaluate_composition_evidence_v1(prosumer);
  const std::size_t expected_prosumer_device =
      value.capability.device_local_budget_bytes / 32U;
  const std::size_t expected_prosumer_host =
      value.capability.host_visible_budget_bytes / 64U;
  ok &= expect(prosumer_result.error == composition::CompositionGateErrorV1::None,
               "complete prosumer proposal validates");
  ok &= expect(prosumer_result.capability_device_budget_bytes ==
                   expected_prosumer_device,
               "prosumer device budget derives from hardware receipt");
  ok &= expect(prosumer_result.capability_host_budget_bytes ==
                   expected_prosumer_host,
               "prosumer host budget derives from hardware receipt");

  auto scheduler_limited = prosumer;
  scheduler_limited.budget.scheduler_device_cap_bytes =
      expected_prosumer_device / 2U;
  scheduler_limited.budget.scheduler_host_cap_bytes =
      expected_prosumer_host / 2U;
  const auto limited_result =
      composition::evaluate_composition_evidence_v1(scheduler_limited);
  ok &= expect(limited_result.error == composition::CompositionGateErrorV1::None,
               "lower scheduler caps preserve a valid prosumer proposal");
  ok &= expect(limited_result.governed_device_budget_bytes ==
                   scheduler_limited.budget.scheduler_device_cap_bytes,
               "lower scheduler device cap governs");
  ok &= expect(limited_result.governed_host_budget_bytes ==
                   scheduler_limited.budget.scheduler_host_cap_bytes,
               "lower scheduler host cap governs");

  auto exact_scheduler = prosumer;
  exact_scheduler.budget.scheduler_device_cap_bytes = expected_prosumer_device;
  exact_scheduler.budget.scheduler_host_cap_bytes = expected_prosumer_host;
  const auto exact_result =
      composition::evaluate_composition_evidence_v1(exact_scheduler);
  ok &= expect(exact_result.error == composition::CompositionGateErrorV1::None,
               "exact hardware-derived scheduler caps pass");
  ok &= expect(exact_result.governed_device_budget_bytes ==
                   expected_prosumer_device,
               "exact scheduler device cap is accepted");
  ok &= expect(exact_result.governed_host_budget_bytes == expected_prosumer_host,
               "exact scheduler host cap is accepted");

  auto over_scheduler = prosumer;
  over_scheduler.budget.scheduler_device_cap_bytes =
      expected_prosumer_device + 1U;
  const auto over_device_result =
      composition::evaluate_composition_evidence_v1(over_scheduler);
  ok &= expect(over_device_result.error ==
                   composition::CompositionGateErrorV1::ResourceBudgetExceeded,
               "scheduler device cap above hardware budget rejects");

  over_scheduler = prosumer;
  over_scheduler.budget.scheduler_host_cap_bytes = expected_prosumer_host + 1U;
  const auto over_host_result =
      composition::evaluate_composition_evidence_v1(over_scheduler);
  ok &= expect(over_host_result.error ==
                   composition::CompositionGateErrorV1::ResourceBudgetExceeded,
               "scheduler host cap above hardware budget rejects");
  return ok;
}

bool hostile_capability_mutations() {
  bool ok = true;
  ok &= hostile("capability schema", [](auto &value) {
    value.capability.schema_version = 0;
  });
  ok &= hostile("capability backend", [](auto &value) {
    value.capability.backend = platform::lpal::BackendV1::CpuSafe;
  });
  ok &= hostile("capability availability", [](auto &value) {
    value.capability.available = false;
  });
  ok &= hostile("capability loader attempted", [](auto &value) {
    value.capability.loader_attempted = false;
  });
  ok &= hostile("capability dynamic rendering", [](auto &value) {
    value.capability.dynamic_rendering = false;
  });
  ok &= hostile("capability synchronization2", [](auto &value) {
    value.capability.synchronization2 = false;
  });
  ok &= hostile("capability timeline semaphore", [](auto &value) {
    value.capability.timeline_semaphore = false;
  });
  ok &= hostile("capability storage rgba8", [](auto &value) {
    value.capability.storage_image_rgba8 = false;
  });
  ok &= hostile("capability storage r32", [](auto &value) {
    value.capability.storage_image_r32_uint = false;
  });
  ok &= hostile("capability robust access", [](auto &value) {
    value.capability.robust_buffer_access = false;
  });
  ok &= hostile("capability loader api", [](auto &value) {
    value.capability.loader_api_version = 0;
  });
  ok &= hostile("capability device api", [](auto &value) {
    value.capability.device_api_version = 0;
  });
  ok &= hostile("capability vendor", [](auto &value) {
    value.capability.vendor_id = 0;
  });
  ok &= hostile("capability device id", [](auto &value) {
    value.capability.device_id = 0;
  });
  ok &= hostile("capability driver version", [](auto &value) {
    value.capability.driver_version = 0;
  });
  ok &= hostile("capability queue family", [](auto &value) {
    value.capability.queue_family = UINT32_MAX;
  });
  ok &= hostile("capability generation", [](auto &value) {
    value.capability.device_generation = 8;
  });
  ok &= hostile("capability device heap", [](auto &value) {
    value.capability.device_local_budget_bytes = 0;
  });
  ok &= hostile("capability host heap", [](auto &value) {
    value.capability.host_visible_budget_bytes = 0;
  });
  ok &= hostile("capability shader hash", [](auto &value) {
    value.capability.shader_module_hash = 0;
  });
  ok &= hostile("capability uuid", [](auto &value) {
    value.capability.device_uuid[0] = 2;
  });
  ok &= hostile("capability device name", [](auto &value) {
    value.capability.device_name.clear();
  });
  ok &= hostile("capability driver name", [](auto &value) {
    value.capability.driver_name.clear();
  });
  ok &= hostile("capability driver info", [](auto &value) {
    value.capability.driver_info.clear();
  });
  return ok;
}

bool hostile_surface_and_recipe_mutations() {
  bool ok = true;
  ok &= hostile("contract version", [](auto &value) {
    value.contract_version = 0;
  });
  ok &= hostile("capability receipt hash", [](auto &value) {
    value.capability_receipt_hash = 0;
  });
  ok &= hostile("surface device generation", [](auto &value) {
    value.surface.device_generation = 0;
  });
  ok &= hostile("surface generation", [](auto &value) {
    value.surface.surface_generation = 0;
  });
  ok &= hostile("surface width", [](auto &value) { value.surface.width = 0; });
  ok &= hostile("surface height", [](auto &value) {
    value.surface.height = 0;
  });
  ok &= hostile("surface format", [](auto &value) {
    value.surface.format = 0;
  });
  ok &= hostile("surface color space", [](auto &value) {
    value.surface.color_space = 1;
  });
  ok &= hostile("surface image count", [](auto &value) {
    value.surface.image_count = 2;
  });
  ok &= hostile("surface image usage", [](auto &value) {
    value.surface.image_usage = 0;
  });
  ok &= hostile("surface present layout", [](auto &value) {
    value.surface.present_layout = 0;
  });
  ok &= hostile("invalid profile", [](auto &value) {
    value.profile = static_cast<composition::CompositionProfileV1>(99);
  });
  ok &= hostile("memory budget source", [](auto &value) {
    value.memory_budget_source =
        composition::CompositionMemoryBudgetSourceV1::HeapCapacityOnly;
  });
  ok &= hostile("consumer device numerator", [](auto &value) {
    value.budget.consumer_device_numerator = 2;
  });
  ok &= hostile("consumer device denominator", [](auto &value) {
    value.budget.consumer_device_denominator = 63;
  });
  ok &= hostile("consumer host numerator", [](auto &value) {
    value.budget.consumer_host_numerator = 2;
  });
  ok &= hostile("consumer host denominator", [](auto &value) {
    value.budget.consumer_host_denominator = 127;
  });
  ok &= hostile("prosumer device numerator", [](auto &value) {
    value.budget.prosumer_device_numerator = 2;
  });
  ok &= hostile("prosumer device denominator", [](auto &value) {
    value.budget.prosumer_device_denominator = 31;
  });
  ok &= hostile("prosumer host numerator", [](auto &value) {
    value.budget.prosumer_host_numerator = 2;
  });
  ok &= hostile("prosumer host denominator", [](auto &value) {
    value.budget.prosumer_host_denominator = 63;
  });
  ok &= hostile("scheduler device cap expansion", [](auto &value) {
    value.budget.scheduler_device_cap_bytes = std::numeric_limits<std::size_t>::max();
  });
  ok &= hostile("scheduler host cap expansion", [](auto &value) {
    value.budget.scheduler_host_cap_bytes = std::numeric_limits<std::size_t>::max();
  });
  ok &= hostile("shader identity", [](auto &value) {
    value.shader_module_hash = 0;
  });
  ok &= hostile("pipeline identity", [](auto &value) {
    value.pipeline_identity_hash = 0;
  });
  ok &= hostile("descriptor identity", [](auto &value) {
    value.descriptor_layout_identity_hash = 0;
  });
  ok &= hostile("workgroup x", [](auto &value) { value.workgroup_x = 0; });
  ok &= hostile("workgroup y", [](auto &value) { value.workgroup_y = 0; });
  ok &= hostile("workgroup z", [](auto &value) { value.workgroup_z = 0; });
  return ok;
}

bool hostile_resource_mutations() {
  bool ok = true;
  ok &= hostile("record capacity", [](auto &value) {
    value.record_capacity = 0;
  });
  ok &= hostile("upload slot count", [](auto &value) {
    value.upload_slot_count = 2;
  });
  ok &= hostile("upload slot zero", [](auto &value) {
    value.upload_slot_capacity_bytes[0] = 0;
  });
  ok &= hostile("upload slot one", [](auto &value) {
    value.upload_slot_capacity_bytes[1] = 0;
  });
  ok &= hostile("upload slot two", [](auto &value) {
    value.upload_slot_capacity_bytes[2] = 0;
  });
  ok &= hostile("upload slot overflow", [](auto &value) {
    value.upload_slot_capacity_bytes[0] =
        std::numeric_limits<std::size_t>::max();
  });
  ok &= hostile("upload total zero", [](auto &value) {
    value.upload_capacity_bytes = 0;
  });
  ok &= hostile("upload total overflow", [](auto &value) {
    value.upload_capacity_bytes = std::numeric_limits<std::size_t>::max();
  });
  ok &= hostile("persistent device bytes", [](auto &value) {
    value.persistent_device_bytes = 0;
  });
  ok &= hostile("persistent host bytes", [](auto &value) {
    value.persistent_host_bytes = 0;
  });
  ok &= hostile("warmup object creations", [](auto &value) {
    value.warmup_object_creations = 0;
  });
  ok &= hostile("warmup readback", [](auto &value) {
    value.warmup_readback_bytes = 0;
  });
  ok &= hostile("steady frame observations", [](auto &value) {
    value.observed_steady_state_frames = 0;
  });
  ok &= hostile("steady object creations", [](auto &value) {
    value.steady_state_object_creations = 1;
  });
  ok &= hostile("steady readback", [](auto &value) {
    value.steady_state_readback_bytes = 1;
  });
  ok &= hostile("warmup gpu hash", [](auto &value) {
    value.warmup_gpu_hash = 0;
  });
  ok &= hostile("warmup cpu hash", [](auto &value) {
    ++value.warmup_cpu_hash;
  });
  ok &= hostile("persistent resources", [](auto &value) {
    value.persistent_resources = false;
  });
  ok &= hostile("warmup sealed", [](auto &value) {
    value.warmup_sealed = false;
  });
  ok &= hostile("warmup parity", [](auto &value) {
    value.exact_warmup_parity = false;
  });
  ok &= hostile("steady readback disabled", [](auto &value) {
    value.steady_state_readback_disabled = false;
  });
  ok &= hostile("direct swapchain recording", [](auto &value) {
    value.direct_swapchain_recording = false;
  });
  ok &= hostile("format path admission", [](auto &value) {
    value.format_path_admitted = false;
  });
  ok &= hostile("presentation direct seam", [](auto &value) {
    value.presentation_direct_record_seam_available = false;
  });
  ok &= hostile("production direct issuer", [](auto &value) {
    value.production_direct_admission_issuer_available = false;
  });

  auto over_budget = evidence();
  over_budget.persistent_device_bytes =
      over_budget.capability.device_local_budget_bytes / 64U + 1U;
  const auto result = composition::evaluate_composition_evidence_v1(over_budget);
  ok &= expect(result.error == composition::CompositionGateErrorV1::
                           ResourceBudgetExceeded,
               "persistent device budget overflow rejects");

  over_budget = evidence();
  over_budget.persistent_host_bytes =
      over_budget.capability.host_visible_budget_bytes / 128U + 1U;
  const auto host_result =
      composition::evaluate_composition_evidence_v1(over_budget);
  ok &= expect(host_result.error ==
                   composition::CompositionGateErrorV1::ResourceBudgetExceeded,
               "persistent host budget overflow rejects");

  auto upload_host_too_small = evidence();
  upload_host_too_small.persistent_host_bytes =
      upload_host_too_small.upload_capacity_bytes - 1U;
  const auto upload_host_result =
      composition::evaluate_composition_evidence_v1(upload_host_too_small);
  ok &= expect(upload_host_result.error ==
                   composition::CompositionGateErrorV1::InvalidResourceEvidence,
               "upload capacity above persistent host bytes rejects");
  return ok;
}

}  // namespace

int main() {
  bool ok = true;
  ok &= baseline_and_budget_policy();
  ok &= hostile_capability_mutations();
  ok &= hostile_surface_and_recipe_mutations();
  ok &= hostile_resource_mutations();
  return ok ? 0 : 1;
}
