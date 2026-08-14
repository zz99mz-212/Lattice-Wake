#include "render/backends/vulkan/vulkan_offscreen_backend.hpp"

#include <vulkan/vulkan_core.h>

#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

using namespace latticewake::render;

namespace {

std::vector<std::uint32_t> read_spirv(const char *path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.is_open());
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input),
                                        std::istreambuf_iterator<char>()};
  assert(!input.bad());
  assert(!bytes.empty() && bytes.size() % sizeof(std::uint32_t) == 0);
  std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words;
}

core::FrameInput frame(std::span<const core::DrawRecord> records) {
  return core::FrameInput{
      core::FrameHeader{17, 3, 41, 320, 180, core::Rgba8{1, 2, 3, 255}},
      records};
}

bool always_cancel(void *) noexcept { return true; }

void exact_parity_and_atomic_failures(std::span<const std::uint32_t> shader) {
  const std::array records{
      core::DrawRecord{4, 0, core::PrimitiveKind::SolidRectangle, -2, -2, 20,
                       20, core::Rgba8{10, 20, 30, 255}},
      core::DrawRecord{9, 1, core::PrimitiveKind::SolidRectangle, 10, 10, 40,
                       35, core::Rgba8{200, 100, 50, 255}},
      core::DrawRecord{12, 2, core::PrimitiveKind::SolidRectangle, 400, 400,
                       410, 410, core::Rgba8{255, 0, 0, 255}},
  };
  std::vector<std::uint8_t> cpu_pixels(320U * 180U * 4U);
  std::vector<std::uint8_t> gpu_pixels(cpu_pixels.size(), 0xA5);
  core::CpuReferenceRenderer cpu{};
  const auto input = frame(records);
  const core::RenderResult cpu_result =
      cpu.render(input, core::ImageTarget{cpu_pixels.data(), cpu_pixels.size(),
                                          320U * 4U, 320, 180});
  assert(cpu_result.ok());

  vulkan::VulkanConfig config{};
  config.required_device_name = "AMD Radeon RX 6600";
  vulkan::VulkanOffscreenRenderer gpu{shader, config};
  assert(gpu.available());
  const vulkan::VulkanRenderResult gpu_result =
      gpu.render(input, core::ImageTarget{gpu_pixels.data(), gpu_pixels.size(),
                                          320U * 4U, 320, 180});
  assert(gpu_result.ok());
  assert(gpu_result.stats.rgba_hash == cpu_result.stats.rgba_hash);
  assert(gpu_result.stats.visible_records == cpu_result.stats.visible_records);
  assert(gpu_result.stats.culled_records == cpu_result.stats.culled_records);
  assert(gpu_result.stats.shaded_fragments ==
         cpu_result.stats.shaded_fragments);
  assert(gpu_pixels == cpu_pixels);

  gpu_pixels.assign(gpu_pixels.size(), 0xA5);
  const vulkan::VulkanRenderResult cancelled =
      gpu.render(input,
                 core::ImageTarget{gpu_pixels.data(), gpu_pixels.size(),
                                   320U * 4U, 320, 180},
                 core::CancellationView{always_cancel, nullptr});
  assert(cancelled.error == vulkan::VulkanError::Cancelled);
  assert(!cancelled.committed);
  assert(gpu_pixels.front() == 0xA5 && gpu_pixels.back() == 0xA5);

  const std::array noncanonical{records[1], records[0]};
  const vulkan::VulkanRenderResult rejected =
      gpu.render(frame(noncanonical),
                 core::ImageTarget{gpu_pixels.data(), gpu_pixels.size(),
                                   320U * 4U, 320, 180});
  assert(rejected.error == vulkan::VulkanError::InvalidInput);
  assert(gpu_pixels.front() == 0xA5 && gpu_pixels.back() == 0xA5);

  config.failure_injection = vulkan::FailureInjection::DeviceLostBeforeCommit;
  vulkan::VulkanOffscreenRenderer injected{shader, config};
  assert(injected.available());
  vulkan::PlacementEvidence admitted{};
  admitted.device_key = vulkan::capability_device_key(injected.capability());
  admitted.module_hash = injected.capability().module_hash;
  admitted.workload_hash = vulkan::frame_workload_key(input);
  admitted.width = 320;
  admitted.height = 180;
  admitted.record_count = records.size();
  admitted.sample_count = 100;
  admitted.cpu_total_path_p95_ns = 2;
  admitted.gpu_total_path_p95_ns = 1;
  admitted.exact_rgba_parity = true;
  admitted.includes_compile_warmup_upload_sync_readback = true;
  gpu_pixels.assign(gpu_pixels.size(), 0xA5);
  const vulkan::DispatchResult fallback = vulkan::render_with_fallback(
      injected, cpu, admitted, input,
      core::ImageTarget{gpu_pixels.data(), gpu_pixels.size(), 320U * 4U, 320,
                        180});
  assert(fallback.path == vulkan::RenderPath::CpuFallback);
  assert(fallback.accelerator_error == vulkan::VulkanError::DeviceLost);
  assert(fallback.result.ok());
  assert(gpu_pixels == cpu_pixels);

  const auto &receipt = gpu.capability();
  std::cout << "device=" << receipt.device_name
            << " driver=" << receipt.driver_name << " " << receipt.driver_info
            << " api=" << VK_VERSION_MAJOR(receipt.device_api_version) << "."
            << VK_VERSION_MINOR(receipt.device_api_version) << "."
            << VK_VERSION_PATCH(receipt.device_api_version)
            << " module_fnv1a64=" << receipt.module_hash << "\n";
}

} // namespace

int main(int argc, char **argv) {
  assert(argc == 2);
  const auto shader = read_spirv(argv[1]);
  exact_parity_and_atomic_failures(shader);
  std::cout << "Vulkan RX6600 device parity tests passed\n";
  return 0;
}
