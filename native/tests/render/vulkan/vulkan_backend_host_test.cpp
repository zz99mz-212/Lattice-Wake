#include "render/backends/vulkan/vulkan_offscreen_backend.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace latticewake::render;

namespace {

core::FrameInput make_frame(std::span<const core::DrawRecord> records) {
  return core::FrameInput{
      core::FrameHeader{7, 2, 9, 320, 180, core::Rgba8{2, 3, 5, 255}}, records};
}

void placement_is_fail_closed() {
  const std::array records{
      core::DrawRecord{1, 0, core::PrimitiveKind::SolidRectangle, 0, 0, 8, 8,
                       core::Rgba8{20, 30, 40, 255}},
      core::DrawRecord{2, 1, core::PrimitiveKind::SolidRectangle, 8, 8, 16, 16,
                       core::Rgba8{40, 50, 60, 255}},
      core::DrawRecord{3, 2, core::PrimitiveKind::SolidRectangle, 16, 16, 24,
                       24, core::Rgba8{60, 70, 80, 255}},
      core::DrawRecord{4, 3, core::PrimitiveKind::SolidRectangle, 24, 24, 32,
                       32, core::Rgba8{80, 90, 100, 255}},
  };
  const core::FrameInput workload = make_frame(records);
  vulkan::CapabilityReceipt capability{};
  capability.available = true;
  capability.vendor_id = 0x1002;
  capability.device_id = 0x73ff;
  capability.driver_version = 42;
  capability.device_api_version = 13;
  capability.module_hash = 99;

  vulkan::PlacementEvidence evidence{};
  evidence.device_key = vulkan::capability_device_key(capability);
  evidence.module_hash = capability.module_hash;
  evidence.workload_hash = vulkan::frame_workload_key(workload);
  evidence.width = 320;
  evidence.height = 180;
  evidence.record_count = 4;
  evidence.sample_count = 100;
  evidence.cpu_total_path_p95_ns = 200;
  evidence.gpu_total_path_p95_ns = 199;
  evidence.exact_rgba_parity = true;
  evidence.includes_compile_warmup_upload_sync_readback = true;
  assert(vulkan::admits_vulkan(capability, evidence, workload));

  auto rejected = evidence;
  rejected.gpu_total_path_p95_ns = rejected.cpu_total_path_p95_ns;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
  rejected = evidence;
  rejected.sample_count = 99;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
  rejected = evidence;
  rejected.exact_rgba_parity = false;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
  rejected = evidence;
  rejected.includes_compile_warmup_upload_sync_readback = false;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
  rejected = evidence;
  rejected.module_hash++;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
  rejected = evidence;
  rejected.device_key++;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
  rejected = evidence;
  rejected.workload_hash++;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
  rejected = evidence;
  rejected.record_count--;
  assert(!vulkan::admits_vulkan(capability, rejected, workload));
}

void unavailable_candidate_falls_back_without_gpu_initialization() {
  const std::array invalid_shader{std::uint32_t{0}};
  vulkan::VulkanOffscreenRenderer candidate{invalid_shader};
  assert(!candidate.available());
  assert(candidate.initialization_error() ==
         vulkan::VulkanError::InvalidShader);

  const std::array records{
      core::DrawRecord{1, 0, core::PrimitiveKind::SolidRectangle, 0, 0, 8, 8,
                       core::Rgba8{20, 30, 40, 255}}};
  std::vector<std::uint8_t> pixels(320U * 180U * 4U, 0xA5);
  core::CpuReferenceRenderer cpu{};
  vulkan::PlacementEvidence no_evidence{};
  const vulkan::DispatchResult dispatched = vulkan::render_with_fallback(
      candidate, cpu, no_evidence, make_frame(records),
      core::ImageTarget{pixels.data(), pixels.size(), 320U * 4U, 320, 180});
  assert(dispatched.path == vulkan::RenderPath::CpuReference);
  assert(dispatched.result.ok());
  assert(pixels[0] == 20 && pixels[1] == 30 && pixels[2] == 40 &&
         pixels[3] == 255);
}

} // namespace

int main() {
  placement_is_fail_closed();
  unavailable_candidate_falls_back_without_gpu_initialization();
  std::cout << "Vulkan backend host policy tests passed\n";
  return 0;
}
