#include "render/backends/vulkan/window_direct/v1/window_direct_v1.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <memory>
#include <type_traits>

namespace direct =
    latticewake::render::backends::vulkan::window_direct::v1;
namespace lpal = latticewake::platform::lpal;

namespace {

std::uint64_t now_ns(void *) noexcept { return 1; }

direct::DriverRecordResultV1 record(
    void *, const direct::DirectRecordRequestV1 &) noexcept {
  return {};
}

}  // namespace

int main() {
  static_assert(!std::is_default_constructible_v<direct::DirectDriverAdmissionV1>);
  lpal::CapabilityReceiptV1 capability{};
  capability.backend = lpal::BackendV1::Vulkan;
  capability.loader_attempted = true;
  capability.dynamic_rendering = true;
  capability.synchronization2 = true;
  capability.timeline_semaphore = true;
  capability.storage_image_rgba8 = true;
  capability.storage_image_r32_uint = true;
  capability.robust_buffer_access = true;
  capability.loader_api_version = (1U << 22U) | (3U << 12U);
  capability.device_api_version = capability.loader_api_version;
  capability.vendor_id = 1;
  capability.device_id = 2;
  capability.driver_version = 3;
  capability.queue_family = 4;
  capability.device_generation = 7;
  capability.device_local_budget_bytes = UINT64_C(8) * 1024U * 1024U * 1024U;
  capability.host_visible_budget_bytes = UINT64_C(512) * 1024U * 1024U;
  capability.shader_module_hash = 9;
  capability.device_uuid[0] = 1;
  capability.device_name = "external-negative";
  capability.driver_name = "external-negative";
  capability.driver_info = "no production issuer";
  const auto validation = lpal::validate_capability_receipt_v1(capability);
  assert(validation.ok());

  direct::DirectConfigV1 config{};
  config.surface = {7, 11, {640, 360}, 50, 0, 3, 0x18U,
                    1'000'001'002U};
  direct::UnverifiedDirectDriverProposalV1 proposal{};
  proposal.capability_receipt_hash = validation.receipt_hash;
  proposal.device_generation = 7;
  proposal.shader_module_hash = 9;
  proposal.pipeline_identity_hash = 10;
  proposal.descriptor_layout_identity_hash = 11;
  proposal.destination_format = 50;
  proposal.record_capacity =
      latticewake::render::core::kMaximumScenePacketRecordsV1;
  proposal.upload_capacity_bytes =
      proposal.record_capacity *
      sizeof(latticewake::render::core::ScenePacketRecordV1);
  proposal.persistent_device_bytes = 8U * 1024U * 1024U;
  proposal.persistent_host_bytes = 1U * 1024U * 1024U;
  proposal.warmup_gpu_hash = 12;
  proposal.warmup_cpu_hash = 12;
  proposal.persistent_resources = true;
  proposal.warmup_sealed = true;
  proposal.exact_warmup_parity = true;
  proposal.steady_state_readback_disabled = true;
  proposal.direct_swapchain_recording = true;

  auto guard = std::make_shared<int>(1);
  direct::DirectRecordDriverV1 driver{guard.get(), record, now_ns, guard};
  auto result = direct::create_direct_window_recorder_v1(
      driver, capability, proposal, nullptr, config);
  assert(!result.ok());
  assert(result.error == direct::DirectErrorV1::AdmissionUnavailable);
  std::cout << "window_direct_v1_external_negative_test: PASS (production has "
               "no admission issuer)\n";
  return 0;
}
