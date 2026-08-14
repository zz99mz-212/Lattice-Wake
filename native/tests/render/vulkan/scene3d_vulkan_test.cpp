#include "render/backends/vulkan/scene3d_vulkan.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

using namespace latticewake::render::scene3d;

namespace {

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

Scene3dFrameV1 make_frame() {
  Scene3dFrameV1 frame{};
  frame.source_generation = 7;
  frame.simulation_tick = 11;
  frame.canonical_state_hash = 13;
  frame.projection_hash = 17;
  frame.segment_count = 2;
  frame.segments[0].segment_id = 101;
  frame.segments[0].endpoint_a = point(-10, -5, 0);
  frame.segments[0].endpoint_b = point(10, -5, 4);
  frame.segments[1].segment_id = 102;
  frame.segments[1].endpoint_a = point(-8, 8, 6);
  frame.segments[1].endpoint_b = point(8, -8, -6);
  frame.actor_count = 3;
  frame.actors[0].actor_id = 201;
  frame.actors[0].actor_type_id = 1;
  frame.actors[0].position = point(0, 0, 8);
  frame.actors[1].actor_id = 202;
  frame.actors[1].actor_type_id = 4;
  frame.actors[1].position = point(0, 0, -8);
  frame.actors[2].actor_id = 203;
  frame.actors[2].actor_type_id = 2;
  frame.actors[2].position = point(-6, 4, 3);
  frame.cue_count = 4;
  frame.cues[0].cue_id = 301;
  frame.cues[0].cue_type_id = 2;
  frame.cues[0].severity_basis_points = 9000;
  frame.cues[0].position = point(4, 4, 1);
  frame.cues[1].cue_id = 302;
  frame.cues[1].cue_type_id = 3;
  frame.cues[1].severity_basis_points = 2500;
  frame.cues[1].position = point(-4, 2, -2);
  frame.cues[2].cue_id = 303;
  frame.cues[2].cue_type_id = 5;
  frame.cues[2].severity_basis_points = 5000;
  frame.cues[2].position = point(7, -3, 4);
  frame.cues[3].cue_id = 304;
  frame.cues[3].cue_type_id = 1;
  frame.cues[3].severity_basis_points = 7500;
  frame.cues[3].position = point(-7, -4, -3);
  frame.portal_preview_count = 2;
  frame.portal_previews[0].preview_id = 401;
  frame.portal_previews[0].source = point(-6, 6, 2);
  frame.portal_previews[0].risk_basis_points = 4999;
  frame.portal_previews[1].preview_id = 402;
  frame.portal_previews[1].source = point(6, 7, -1);
  frame.portal_previews[1].risk_basis_points = 5000;
  return frame;
}

struct Buffers final {
  explicit Buffers(ResolutionTier tier)
      : resolution(resolution_for(tier)),
        rgba(static_cast<std::size_t>(resolution.width) * resolution.height *
                 4U,
             0xa5),
        staging_rgba(rgba.size(), 0x5a),
        depth(static_cast<std::size_t>(resolution.width) * resolution.height,
              0xeeeeeeeeU),
        staging_depth(depth.size(), 0xddddddddU) {}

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

bool always_cancel(void*) noexcept { return true; }

void compare_camera(std::span<const std::uint32_t> shader,
                    ResolutionTier tier, Camera3d camera) {
  const Scene3dFrameV1 frame = make_frame();
  Buffers cpu_buffers(tier);
  Buffers gpu_buffers(tier);
  CpuScene3dRenderer cpu{};
  const Scene3dReceipt cpu_result =
      cpu.render(frame, tier, camera, cpu_buffers.target());
  assert(cpu_result.ok());

  vulkan::Scene3dVulkanConfig config{};
  config.required_device_name = "AMD Radeon RX 6600";
  vulkan::Scene3dVulkanRenderer gpu{shader, config};
  assert(gpu.available());
  const vulkan::Scene3dVulkanResult gpu_result =
      gpu.render(frame, tier, camera, gpu_buffers.target());
  assert(gpu_result.ok());
  assert(gpu_result.output_contract_complete);
  assert(!gpu_result.shaded_fragment_telemetry_complete);
  assert(gpu_result.stats.visible_components_consumed == 3);
  assert(gpu_result.stats.submitted_records ==
         cpu_result.stats.submitted_records);
  assert(gpu_result.stats.visible_records == cpu_result.stats.visible_records);
  assert(gpu_result.stats.culled_records == cpu_result.stats.culled_records);
  assert(gpu_result.stats.projected_overlap_count ==
         cpu_result.stats.projected_overlap_count);
  if (gpu_result.stats.rgba_hash != cpu_result.stats.rgba_hash ||
      gpu_buffers.rgba != cpu_buffers.rgba ||
      gpu_buffers.depth != cpu_buffers.depth) {
    std::size_t rgba_differences{};
    std::size_t first_rgba = gpu_buffers.rgba.size();
    for (std::size_t index = 0; index < gpu_buffers.rgba.size(); ++index) {
      if (gpu_buffers.rgba[index] != cpu_buffers.rgba[index]) {
        ++rgba_differences;
        first_rgba = std::min(first_rgba, index);
      }
    }
    std::size_t depth_differences{};
    std::size_t first_depth = gpu_buffers.depth.size();
    for (std::size_t index = 0; index < gpu_buffers.depth.size(); ++index) {
      if (gpu_buffers.depth[index] != cpu_buffers.depth[index]) {
        ++depth_differences;
        first_depth = std::min(first_depth, index);
      }
    }
    std::cerr << "scene3d parity mismatch tier="
              << static_cast<unsigned>(tier)
              << " projection=" << static_cast<unsigned>(camera.projection)
              << " view=" << static_cast<unsigned>(camera.view)
              << " cpu_hash=" << cpu_result.stats.rgba_hash
              << " gpu_hash=" << gpu_result.stats.rgba_hash
              << " rgba_differences=" << rgba_differences
              << " depth_differences=" << depth_differences;
    if (first_rgba < gpu_buffers.rgba.size()) {
      std::cerr << " first_rgba_byte=" << first_rgba
                << " cpu_rgba="
                << static_cast<unsigned>(cpu_buffers.rgba[first_rgba])
                << " gpu_rgba="
                << static_cast<unsigned>(gpu_buffers.rgba[first_rgba]);
    }
    if (first_depth < gpu_buffers.depth.size()) {
      std::cerr << " first_depth_pixel=" << first_depth
                << " first_depth_x="
                << first_depth % gpu_buffers.resolution.width
                << " first_depth_y="
                << first_depth / gpu_buffers.resolution.width
                << " cpu_depth=" << cpu_buffers.depth[first_depth]
                << " gpu_depth=" << gpu_buffers.depth[first_depth];
    }
    std::cerr << '\n';
  }
  assert(gpu_result.stats.rgba_hash == cpu_result.stats.rgba_hash);
  assert(gpu_buffers.rgba == cpu_buffers.rgba);
  assert(gpu_buffers.depth == cpu_buffers.depth);
  assert(gpu_buffers.staging_rgba == cpu_buffers.staging_rgba);
  assert(gpu_buffers.staging_depth == cpu_buffers.staging_depth);

  const std::size_t center =
      static_cast<std::size_t>(gpu_buffers.resolution.height / 2U) *
          gpu_buffers.resolution.width +
      gpu_buffers.resolution.width / 2U;
  assert(gpu_buffers.depth[center] < UINT32_MAX);
  const auto& receipt = gpu.capability();
  assert(receipt.shader_float64 && receipt.shader_int64 &&
         receipt.shader_buffer_int64_atomics);
  std::cout << "device=" << receipt.device_name
            << " driver=" << receipt.driver_name << ' ' << receipt.driver_info
            << " module_fnv1a64=" << receipt.module_hash
            << " total_ns=" << gpu_result.timing.total_path_ns
            << " device_bytes=" << gpu_result.timing.device_bytes_peak << '\n';
}

void atomic_failures_and_fallback(std::span<const std::uint32_t> shader) {
  constexpr ResolutionTier tier = ResolutionTier::Performance;
  const Camera3d camera{};
  const Scene3dFrameV1 frame = make_frame();
  vulkan::Scene3dVulkanConfig config{};
  config.required_device_name = "AMD Radeon RX 6600";
  vulkan::Scene3dVulkanRenderer gpu{shader, config};
  assert(gpu.available());
  Buffers cancelled_buffers(tier);
  const auto before_rgba = cancelled_buffers.rgba;
  const auto before_depth = cancelled_buffers.depth;
  const vulkan::Scene3dVulkanResult cancelled = gpu.render(
      frame, tier, camera, cancelled_buffers.target(),
      CancellationView{always_cancel, nullptr});
  assert(cancelled.error == vulkan::Scene3dVulkanError::Cancelled);
  assert(!cancelled.committed);
  assert(cancelled_buffers.rgba == before_rgba);
  assert(cancelled_buffers.depth == before_depth);

  Scene3dFrameV1 invalid = frame;
  invalid.actor_count =
      latticewake::projection::kMaximumProjectionActors + 1U;
  const vulkan::Scene3dVulkanResult rejected =
      gpu.render(invalid, tier, camera, cancelled_buffers.target());
  assert(rejected.error == vulkan::Scene3dVulkanError::ResourceLimit);
  assert(cancelled_buffers.rgba == before_rgba);

  config.failure_injection = vulkan::FailureInjection::DeviceLostBeforeCommit;
  vulkan::Scene3dVulkanRenderer injected{shader, config};
  assert(injected.available());
  vulkan::PlacementEvidence evidence{};
  evidence.device_key =
      vulkan::capability_device_key(injected.capability());
  evidence.module_hash = injected.capability().module_hash;
  evidence.workload_hash =
      vulkan::scene3d_workload_key(frame, tier, camera);
  evidence.tier = tier;
  evidence.camera = camera;
  evidence.sample_count = 100;
  evidence.cpu_total_path_p95_ns = 2;
  evidence.gpu_total_path_p95_ns = 1;
  evidence.exact_rgba_depth_parity = true;
  evidence.includes_compile_warmup_upload_sync_readback = true;
  Buffers fallback_buffers(tier);
  CpuScene3dRenderer cpu{};
  const vulkan::Scene3dDispatchResult fallback = vulkan::render_with_fallback(
      injected, cpu, evidence, frame, tier, camera, fallback_buffers.target());
  assert(fallback.path == vulkan::Scene3dRenderPath::CpuFallback);
  assert(fallback.accelerator_error ==
         vulkan::Scene3dVulkanError::DeviceLost);
  assert(fallback.result.ok());

  vulkan::Scene3dVulkanRenderer tie_candidate{shader, config};
  assert(tie_candidate.available());
  evidence.device_key =
      vulkan::capability_device_key(tie_candidate.capability());
  evidence.module_hash = tie_candidate.capability().module_hash;
  evidence.gpu_total_path_p95_ns = evidence.cpu_total_path_p95_ns;
  assert(!vulkan::admits_vulkan(tie_candidate.capability(), evidence, frame,
                                tier, camera));
}

void host_policy_gates() {
  constexpr ResolutionTier tier = ResolutionTier::Performance;
  const Camera3d camera{};
  Scene3dFrameV1 frame = make_frame();
  const std::uint64_t original_key =
      vulkan::scene3d_workload_key(frame, tier, camera);
  frame.actors[0].position.visible[2].whole += 1;
  assert(vulkan::scene3d_workload_key(frame, tier, camera) != original_key);
  frame = make_frame();

  vulkan::CapabilityReceipt capability{};
  capability.available = true;
  capability.shader_float64 = true;
  capability.shader_int64 = true;
  capability.shader_buffer_int64_atomics = true;
  capability.vendor_id = 1;
  capability.device_id = 2;
  capability.driver_version = 3;
  capability.device_api_version = 3;
  capability.module_hash = 5;
  vulkan::PlacementEvidence evidence{};
  evidence.device_key = vulkan::capability_device_key(capability);
  evidence.module_hash = capability.module_hash;
  evidence.workload_hash = original_key;
  evidence.tier = tier;
  evidence.camera = camera;
  evidence.sample_count = 100;
  evidence.cpu_total_path_p95_ns = 20;
  evidence.gpu_total_path_p95_ns = 19;
  evidence.exact_rgba_depth_parity = true;
  evidence.includes_compile_warmup_upload_sync_readback = true;
  assert(vulkan::admits_vulkan(capability, evidence, frame, tier, camera));
  evidence.gpu_total_path_p95_ns = evidence.cpu_total_path_p95_ns;
  assert(!vulkan::admits_vulkan(capability, evidence, frame, tier, camera));
  evidence.gpu_total_path_p95_ns = 19;
  evidence.sample_count = 99;
  assert(!vulkan::admits_vulkan(capability, evidence, frame, tier, camera));
  evidence.sample_count = 100;
  evidence.exact_rgba_depth_parity = false;
  assert(!vulkan::admits_vulkan(capability, evidence, frame, tier, camera));

  const std::array<std::uint32_t, 5> structurally_valid_shader{
      0x07230203U, 0x00010600U, 0U, 1U, 0U};
  vulkan::Scene3dVulkanConfig missing_loader_config{};
  missing_loader_config.loader_library_name =
      "/latticewake/missing-loader/libvulkan.so.1";
  vulkan::Scene3dVulkanRenderer missing_loader{structurally_valid_shader,
                                                missing_loader_config};
  assert(!missing_loader.available());
  assert(missing_loader.initialization_error() ==
         vulkan::Scene3dVulkanError::Unavailable);
  Buffers missing_loader_buffers(tier);
  CpuScene3dRenderer missing_loader_cpu{};
  const auto missing_loader_fallback = vulkan::render_with_fallback(
      missing_loader, missing_loader_cpu, evidence, frame, tier, camera,
      missing_loader_buffers.target());
  assert(missing_loader_fallback.path ==
         vulkan::Scene3dRenderPath::CpuReference);
  assert(missing_loader_fallback.result.ok());
}

} // namespace

int main(int argc, char** argv) {
  host_policy_gates();
  const std::array<std::uint32_t, 1> invalid_shader{0};
  vulkan::Scene3dVulkanRenderer unavailable{invalid_shader};
  assert(!unavailable.available());
  assert(unavailable.initialization_error() ==
         vulkan::Scene3dVulkanError::InvalidShader);

  if (argc == 1) {
    std::cout << "Scene3D Vulkan host policy tests passed\n";
    return 0;
  }
  assert(argc == 2);

  const auto shader = read_spirv(argv[1]);
  compare_camera(shader, ResolutionTier::Performance, Camera3d{});
  compare_camera(shader, ResolutionTier::Accessibility, Camera3d{});
  Camera3d isometric{};
  isometric.projection = CameraProjection::Orthographic;
  isometric.view = CameraView::IsometricComfort;
  compare_camera(shader, ResolutionTier::Performance, isometric);
  atomic_failures_and_fallback(shader);
  std::cout << "Scene3D Vulkan RX6600 exact RGBA/depth parity tests passed\n";
  return 0;
}
