#include "render/backends/vulkan/vulkan_offscreen_backend.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <vector>

using namespace latticewake::render;

namespace {

using Clock = std::chrono::steady_clock;

std::vector<std::uint32_t> read_spirv(const char *path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.is_open());
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input),
                                        std::istreambuf_iterator<char>()};
  assert(!input.bad());
  assert(!bytes.empty() && bytes.size() % sizeof(std::uint32_t) == 0);
  std::vector<std::uint32_t> words(bytes.size() / 4);
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words;
}

std::uint64_t percentile95(std::vector<std::uint64_t> values) {
  std::sort(values.begin(), values.end());
  return values[(values.size() * 95U + 99U) / 100U - 1U];
}

} // namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "usage: vulkan_offscreen_benchmark rect_raster.spv\n";
    return 64;
  }
  constexpr std::size_t kSamples = 200;
  constexpr std::size_t kWarmup = 20;
  std::vector<core::DrawRecord> records;
  for (std::uint64_t index = 0; index < 64; ++index) {
    const std::int32_t x = static_cast<std::int32_t>((index * 37U) % 300U);
    const std::int32_t y = static_cast<std::int32_t>((index * 19U) % 160U);
    records.push_back(core::DrawRecord{
        index + 1, static_cast<std::int32_t>(index),
        core::PrimitiveKind::SolidRectangle, x, y, x + 20, y + 20,
        core::Rgba8{static_cast<std::uint8_t>(index * 3U),
                    static_cast<std::uint8_t>(index * 5U),
                    static_cast<std::uint8_t>(index * 7U), 255}});
  }
  const core::FrameInput frame{
      core::FrameHeader{31, 1, 1, 320, 180, core::Rgba8{3, 5, 7, 255}},
      records};
  std::vector<std::uint8_t> cpu_pixels(320U * 180U * 4U);
  std::vector<std::uint8_t> gpu_pixels(cpu_pixels.size());
  core::CpuReferenceRenderer cpu{};
  const auto shader = read_spirv(argv[1]);
  vulkan::VulkanConfig config{};
  config.required_device_name = "AMD Radeon RX 6600";
  vulkan::VulkanOffscreenRenderer gpu{shader, config};
  if (!gpu.available()) {
    std::cerr << "required RX6600 Vulkan candidate unavailable\n";
    return 77;
  }

  for (std::size_t sample = 0; sample < kWarmup; ++sample) {
    assert(cpu.render(frame,
                      core::ImageTarget{cpu_pixels.data(), cpu_pixels.size(),
                                        320U * 4U, 320, 180})
               .ok());
    assert(gpu.render(frame,
                      core::ImageTarget{gpu_pixels.data(), gpu_pixels.size(),
                                        320U * 4U, 320, 180})
               .ok());
  }
  std::vector<std::uint64_t> cpu_total;
  std::vector<std::uint64_t> gpu_total;
  cpu_total.reserve(kSamples);
  gpu_total.reserve(kSamples);
  std::uint64_t upload_total{};
  std::uint64_t submit_total{};
  std::uint64_t readback_total{};
  vulkan::TimingReceipt last_timing{};
  for (std::size_t sample = 0; sample < kSamples; ++sample) {
    auto started = Clock::now();
    const auto cpu_result = cpu.render(
        frame, core::ImageTarget{cpu_pixels.data(), cpu_pixels.size(),
                                 320U * 4U, 320, 180});
    cpu_total.push_back(static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() -
                                                             started)
            .count()));
    const auto gpu_result = gpu.render(
        frame, core::ImageTarget{gpu_pixels.data(), gpu_pixels.size(),
                                 320U * 4U, 320, 180});
    assert(cpu_result.ok() && gpu_result.ok());
    assert(cpu_pixels == gpu_pixels);
    gpu_total.push_back(gpu_result.timing.total_path_ns);
    upload_total += gpu_result.timing.upload_ns;
    submit_total += gpu_result.timing.submit_wait_ns;
    readback_total += gpu_result.timing.readback_ns;
    last_timing = gpu_result.timing;
  }
  const auto &capability = gpu.capability();
  const std::uint64_t cpu_p95 = percentile95(cpu_total);
  const std::uint64_t gpu_p95 = percentile95(gpu_total);
  const bool admitted = gpu_p95 < cpu_p95;
  std::cout << "{\n"
            << "  \"schema\": \"lattice-render-vulkan-benchmark/v1\",\n"
            << "  \"device\": \"" << capability.device_name << "\",\n"
            << "  \"driver_name\": \"" << capability.driver_name << "\",\n"
            << "  \"driver_info\": \"" << capability.driver_info << "\",\n"
            << "  \"vendor_id\": " << capability.vendor_id << ",\n"
            << "  \"device_id\": " << capability.device_id << ",\n"
            << "  \"driver_version\": " << capability.driver_version << ",\n"
            << "  \"device_key\": " << vulkan::capability_device_key(capability)
            << ",\n"
            << "  \"module_fnv1a64\": " << capability.module_hash << ",\n"
            << "  \"workload_fnv1a64\": " << vulkan::frame_workload_key(frame)
            << ",\n"
            << "  \"resolution\": \"320x180\",\n"
            << "  \"records\": " << records.size() << ",\n"
            << "  \"warmup_frames\": " << kWarmup << ",\n"
            << "  \"samples\": " << kSamples << ",\n"
            << "  \"exact_rgba_parity\": true,\n"
            << "  \"initialization_ns\": " << last_timing.initialization_ns
            << ",\n"
            << "  \"cpu_total_path_p95_ns\": " << cpu_p95 << ",\n"
            << "  \"gpu_total_path_p95_ns\": " << gpu_p95 << ",\n"
            << "  \"gpu_upload_mean_ns\": " << upload_total / kSamples << ",\n"
            << "  \"gpu_submit_sync_mean_ns\": " << submit_total / kSamples
            << ",\n"
            << "  \"gpu_readback_mean_ns\": " << readback_total / kSamples
            << ",\n"
            << "  \"host_bytes_peak\": " << last_timing.host_bytes_peak << ",\n"
            << "  \"device_bytes_peak\": " << last_timing.device_bytes_peak
            << ",\n"
            << "  \"cpu_wins_tie\": true,\n"
            << "  \"vulkan_admitted\": " << (admitted ? "true" : "false")
            << "\n}\n";
  return 0;
}
