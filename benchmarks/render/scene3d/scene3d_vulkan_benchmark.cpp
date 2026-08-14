#include "render/backends/vulkan/scene3d_vulkan.hpp"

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

using namespace latticewake::render::scene3d;

namespace {

using Clock = std::chrono::steady_clock;

std::vector<std::uint32_t> read_spirv(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.is_open());
  const std::vector<std::uint8_t> bytes{
      std::istreambuf_iterator<char>(input),
      std::istreambuf_iterator<char>()};
  assert(!input.bad());
  assert(!bytes.empty() && bytes.size() % sizeof(std::uint32_t) == 0);
  std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words;
}

latticewake::projection::ProjectedPointV1 point(std::int64_t x, std::int64_t y,
                                                std::int64_t z) {
  latticewake::projection::ProjectedPointV1 result{};
  result.visible[0].whole = x;
  result.visible[1].whole = y;
  result.visible[2].whole = z;
  return result;
}

Scene3dFrameV1 workload() {
  Scene3dFrameV1 frame{};
  frame.source_generation = 101;
  frame.simulation_tick = 1009;
  frame.canonical_state_hash = 65537;
  frame.projection_hash = 65539;
  frame.segment_count = 128;
  for (std::size_t index = 0; index < frame.segment_count; ++index) {
    auto& record = frame.segments[index];
    record.segment_id = 1000U + index;
    const auto signed_index = static_cast<std::int64_t>(index);
    record.endpoint_a = point((signed_index * 7) % 48 - 24,
                              (signed_index * 11) % 36 - 18,
                              (signed_index * 13) % 48 - 20);
    record.endpoint_b = point((signed_index * 17) % 48 - 24,
                              (signed_index * 19) % 36 - 18,
                              (signed_index * 23) % 48 - 20);
  }
  frame.actor_count = 96;
  for (std::size_t index = 0; index < frame.actor_count; ++index) {
    auto& record = frame.actors[index];
    record.actor_id = 2000U + index;
    record.actor_type_id = index % 7U;
    const auto signed_index = static_cast<std::int64_t>(index);
    record.position = point((signed_index * 29) % 52 - 26,
                            (signed_index * 31) % 40 - 20,
                            (signed_index * 37) % 52 - 22);
  }
  frame.cue_count = 64;
  for (std::size_t index = 0; index < frame.cue_count; ++index) {
    auto& record = frame.cues[index];
    record.cue_id = 3000U + index;
    record.severity_basis_points =
        static_cast<std::uint32_t>((index % 5U) * 2500U);
    const auto signed_index = static_cast<std::int64_t>(index);
    record.position = point((signed_index * 41) % 44 - 22,
                            (signed_index * 43) % 32 - 16,
                            (signed_index * 47) % 48 - 20);
  }
  frame.portal_preview_count = 16;
  for (std::size_t index = 0; index < frame.portal_preview_count; ++index) {
    auto& record = frame.portal_previews[index];
    record.preview_id = 4000U + index;
    const auto signed_index = static_cast<std::int64_t>(index);
    record.source = point((signed_index * 5) % 32 - 16,
                          (signed_index * 7) % 24 - 12,
                          (signed_index * 11) % 40 - 16);
  }
  return frame;
}

struct Buffers final {
  explicit Buffers(ResolutionTier tier)
      : resolution(resolution_for(tier)),
        rgba(static_cast<std::size_t>(resolution.width) * resolution.height *
             4U),
        staging_rgba(rgba.size()),
        depth(static_cast<std::size_t>(resolution.width) * resolution.height),
        staging_depth(depth.size()) {}

  [[nodiscard]] Scene3dTarget target() {
    return {.rgba = rgba.data(),
            .rgba_bytes = rgba.size(),
            .rgba_row_stride = static_cast<std::size_t>(resolution.width) * 4U,
            .staging_rgba = staging_rgba.data(),
            .staging_rgba_bytes = staging_rgba.size(),
            .staging_rgba_row_stride =
                static_cast<std::size_t>(resolution.width) * 4U,
            .depth = depth.data(),
            .depth_count = depth.size(),
            .staging_depth = staging_depth.data(),
            .staging_depth_count = staging_depth.size(),
            .width = resolution.width,
            .height = resolution.height};
  }

  Resolution resolution{};
  std::vector<std::uint8_t> rgba{};
  std::vector<std::uint8_t> staging_rgba{};
  std::vector<std::uint32_t> depth{};
  std::vector<std::uint32_t> staging_depth{};
};

std::uint64_t percentile(std::vector<std::uint64_t> values,
                         std::size_t numerator) {
  std::sort(values.begin(), values.end());
  const std::size_t index =
      (values.size() * numerator + 99U) / 100U - 1U;
  return values[index];
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: scene3d_vulkan_benchmark scene3d.spv\n";
    return 64;
  }
  constexpr std::size_t kSamples = 100;
  constexpr std::size_t kWarmup = 20;
  constexpr ResolutionTier kTier = ResolutionTier::Balanced;
  const Camera3d camera{};
  const Scene3dFrameV1 frame = workload();
  Buffers cpu_buffers(kTier);
  Buffers gpu_buffers(kTier);
  CpuScene3dRenderer cpu{};
  const auto shader = read_spirv(argv[1]);
  vulkan::Scene3dVulkanConfig config{};
  config.required_device_name = "AMD Radeon RX 6600";
  vulkan::Scene3dVulkanRenderer gpu{shader, config};
  if (!gpu.available()) {
    std::cerr << "required RX6600 Scene3D Vulkan candidate unavailable\n";
    return 77;
  }

  for (std::size_t sample = 0; sample < kWarmup; ++sample) {
    assert(cpu.render(frame, kTier, camera, cpu_buffers.target()).ok());
    assert(gpu.render(frame, kTier, camera, gpu_buffers.target()).ok());
    assert(cpu_buffers.rgba == gpu_buffers.rgba);
    assert(cpu_buffers.depth == gpu_buffers.depth);
  }

  std::vector<std::uint64_t> cpu_total{};
  std::vector<std::uint64_t> gpu_total{};
  cpu_total.reserve(kSamples);
  gpu_total.reserve(kSamples);
  std::uint64_t upload_total{};
  std::uint64_t dispatch_total{};
  std::uint64_t readback_total{};
  vulkan::TimingReceipt last_timing{};
  for (std::size_t sample = 0; sample < kSamples; ++sample) {
    const auto cpu_started = Clock::now();
    const Scene3dReceipt cpu_result =
        cpu.render(frame, kTier, camera, cpu_buffers.target());
    cpu_total.push_back(static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() -
                                                             cpu_started)
            .count()));
    const vulkan::Scene3dVulkanResult gpu_result =
        gpu.render(frame, kTier, camera, gpu_buffers.target());
    assert(cpu_result.ok() && gpu_result.ok());
    assert(cpu_buffers.rgba == gpu_buffers.rgba);
    assert(cpu_buffers.depth == gpu_buffers.depth);
    gpu_total.push_back(gpu_result.timing.total_path_ns);
    upload_total += gpu_result.timing.projection_pack_upload_ns;
    dispatch_total += gpu_result.timing.dispatch_sync_ns;
    readback_total += gpu_result.timing.readback_verify_ns;
    last_timing = gpu_result.timing;
  }

  const auto& capability = gpu.capability();
  const std::uint64_t cpu_p95 = percentile(cpu_total, 95);
  const std::uint64_t gpu_steady_p95 = percentile(gpu_total, 95);
  const std::uint64_t gpu_amortized_p95 =
      gpu_steady_p95 + last_timing.initialization_ns / kSamples;
  const bool admitted = gpu_amortized_p95 < cpu_p95;
  std::cout
      << "{\n"
      << "  \"schema\": \"lattice-scene3d-vulkan-benchmark/v1\",\n"
      << "  \"device\": \"" << capability.device_name << "\",\n"
      << "  \"driver_name\": \"" << capability.driver_name << "\",\n"
      << "  \"driver_info\": \"" << capability.driver_info << "\",\n"
      << "  \"vendor_id\": " << capability.vendor_id << ",\n"
      << "  \"device_id\": " << capability.device_id << ",\n"
      << "  \"driver_version\": " << capability.driver_version << ",\n"
      << "  \"device_key\": "
      << vulkan::capability_device_key(capability) << ",\n"
      << "  \"module_fnv1a64\": " << capability.module_hash << ",\n"
      << "  \"workload_fnv1a64\": "
      << vulkan::scene3d_workload_key(frame, kTier, camera) << ",\n"
      << "  \"resolution\": \"960x540\",\n"
      << "  \"scene_records\": "
      << frame.segment_count + frame.actor_count + frame.cue_count +
             frame.portal_preview_count
      << ",\n"
      << "  \"warmup_frames\": " << kWarmup << ",\n"
      << "  \"samples\": " << kSamples << ",\n"
      << "  \"exact_rgba_depth_parity\": true,\n"
      << "  \"shaded_fragment_stats_excluded\": true,\n"
      << "  \"initialization_compile_ns\": "
      << last_timing.initialization_ns << ",\n"
      << "  \"cpu_total_path_p50_ns\": " << percentile(cpu_total, 50)
      << ",\n"
      << "  \"cpu_total_path_p95_ns\": " << cpu_p95 << ",\n"
      << "  \"cpu_total_path_p99_ns\": " << percentile(cpu_total, 99)
      << ",\n"
      << "  \"gpu_steady_total_path_p50_ns\": "
      << percentile(gpu_total, 50) << ",\n"
      << "  \"gpu_steady_total_path_p95_ns\": " << gpu_steady_p95
      << ",\n"
      << "  \"gpu_steady_total_path_p99_ns\": "
      << percentile(gpu_total, 99) << ",\n"
      << "  \"gpu_compile_amortized_total_path_p95_ns\": "
      << gpu_amortized_p95 << ",\n"
      << "  \"gpu_projection_pack_upload_mean_ns\": "
      << upload_total / kSamples << ",\n"
      << "  \"gpu_dispatch_sync_mean_ns\": "
      << dispatch_total / kSamples << ",\n"
      << "  \"gpu_readback_verify_mean_ns\": "
      << readback_total / kSamples << ",\n"
      << "  \"host_bytes_peak\": " << last_timing.host_bytes_peak
      << ",\n"
      << "  \"device_bytes_peak\": " << last_timing.device_bytes_peak
      << ",\n"
      << "  \"readback_bytes\": " << last_timing.readback_bytes << ",\n"
      << "  \"cpu_wins_tie\": true,\n"
      << "  \"vulkan_admitted\": " << (admitted ? "true" : "false")
      << "\n}\n";
  return 0;
}
