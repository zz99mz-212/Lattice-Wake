#include "render/backends/vulkan/v1/scene_packet_backend_v1.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using namespace latticewake;
using namespace latticewake::render;
namespace backend = latticewake::render::backends::vulkan::v1;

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

projection::ProjectedPointV1 point(std::int64_t x, std::int64_t y,
                                   std::int64_t z) {
  projection::ProjectedPointV1 result{};
  result.visible[0].whole = x;
  result.visible[1].whole = y;
  result.visible[2].whole = z;
  return result;
}

projection::ProjectedPointV1 overflow_disc_point() {
  projection::ProjectedPointV1 result = point(-11'708, 32, 0);
  result.visible[0].fraction_units = UINT64_C(1) << 62U;
  result.visible[0].fraction_sign = 1;
  return result;
}

scene3d::Scene3dFrameV1 make_frame(std::uint64_t tick = 5) {
  scene3d::Scene3dFrameV1 value{};
  value.source_generation = 3;
  value.simulation_tick = tick;
  value.canonical_state_hash = 7;
  value.projection_hash = 11;
  value.selected_frame.camera_id = 13;
  value.selected_frame.camera_revision = 17;
  value.segment_count = 1;
  value.segments[0].segment_id = 101;
  value.segments[0].endpoint_a = point(-8, -4, 0);
  value.segments[0].endpoint_b = point(8, 4, 2);
  value.actor_count = 3;
  value.actors[0].actor_id = 201;
  value.actors[0].actor_type_id = 1;
  value.actors[0].position = point(0, 0, 1);
  value.actors[1].actor_id = 202;
  value.actors[1].actor_type_id = 2;
  value.actors[1].position = point(3, 2, 1);
  value.actors[2].actor_id = 203;
  value.actors[2].actor_type_id = 1;
  value.actors[2].position = overflow_disc_point();
  value.cue_count = 1;
  value.cues[0].cue_id = 301;
  value.cues[0].cue_type_id = 3;
  value.cues[0].position = point(-3, 2, 1);
  value.portal_preview_count = 1;
  value.portal_previews[0].preview_id = 401;
  value.portal_previews[0].risk_basis_points = 6000;
  value.portal_previews[0].source = point(4, -2, 1);
  return value;
}

core::ExecutableGraphV2 make_graph() {
  const std::array resources{
      core::GraphResourceV2{0, 4096, 256, true, false, false},
      core::GraphResourceV2{1, 8192, 256, false, false, true},
      core::GraphResourceV2{2, 8192, 256, false, true, false},
  };
  const std::array<core::GraphPassIdV2, 0> none{};
  const std::array first_uses{
      core::GraphUseV2{0, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General},
  };
  const std::array dependencies{core::GraphPassIdV2{0}};
  const std::array second_uses{
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{2, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General},
  };
  const std::array passes{
      core::GraphPassV2{0, core::QueueClassV2::Compute, none, first_uses},
      core::GraphPassV2{1, core::QueueClassV2::Compute, dependencies,
                        second_uses},
  };
  const auto compiled = core::compile_render_graph_v2(resources, passes);
  assert(compiled.ok());
  return compiled.graph;
}

bool always_cancel(void *) noexcept { return true; }

void real_device_lifecycle(std::span<const std::uint32_t> shader) {
  const auto performance = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  const auto balanced = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Balanced, scene3d::Camera3d{});
  assert(performance.ok() && balanced.ok());
  assert(performance.packet->records()[3].primitive ==
         core::ScenePrimitiveV1::Disc);
  assert(performance.packet->records()[3].x0 == -65'536);
  assert(performance.packet->records()[3].y0 == 0);
  assert(!backend::procedural_record_covers_pixel_v1(
      performance.packet->records()[3], 0, 0));
  const core::ExecutableGraphV2 graph = make_graph();
  backend::BackendConfigV1 config{};
  config.required_device_name = "AMD Radeon RX 6600";
  auto created = backend::create_scene_packet_backend_v1(
      shader, backend::expected_shader_identity_contract_v1(),
      *performance.packet, graph, config);
  assert(created.ok());
  auto &gpu = *created.backend;
  const auto &receipt = gpu.receipt();
  assert(receipt.capability.available);
  assert(receipt.shader_identity_verified);
  assert(receipt.shader_identity ==
         backend::expected_shader_identity_contract_v1());
  assert(receipt.capability.loader_attempted);
  assert(receipt.capability.backend == platform::lpal::BackendV1::Vulkan);
  assert(receipt.capability.device_name.find("AMD Radeon RX 6600") !=
         std::string::npos);
  assert(receipt.persistent_resources && receipt.warmup_sealed);
  assert(receipt.exact_warmup_parity);
  assert(receipt.verification_gpu_hash == receipt.verification_cpu_hash);
  assert(receipt.memory.warmup_allocations == 7);
  assert(receipt.memory.steady_state_allocation_attempts == 0);
  assert(receipt.runtime.instances_created == 1);
  assert(receipt.runtime.devices_created == 1);
  assert(receipt.runtime.live_allocations == 7);
  const std::size_t allocation_calls = receipt.api_allocation_calls;

  const backend::FrameReceiptV1 first =
      gpu.render(*performance.packet, graph, 1);
  const backend::FrameReceiptV1 second =
      gpu.render(*performance.packet, graph, 2);
  const backend::FrameReceiptV1 third =
      gpu.render(*performance.packet, graph, 3);
  assert(first.ok() && second.ok() && third.ok());
  assert(first.steady_state_readback_bytes == 0);
  assert(first.explicit_allocations_before == allocation_calls);
  assert(first.explicit_allocations_after == allocation_calls);
  assert(gpu.published_image(first).valid());
  assert(gpu.published_image(second).valid());
  assert(gpu.published_image(third).valid());
  assert(gpu.render(*performance.packet, graph, 4).error ==
         backend::BackendErrorV1::Backpressure);

  assert(gpu.release_frame(second) == backend::BackendErrorV1::None);
  const backend::FrameReceiptV1 fourth =
      gpu.render(*performance.packet, graph, 4);
  assert(fourth.ok());
  assert(gpu.release_frame(first) == backend::BackendErrorV1::None);
  assert(gpu.release_frame(third) == backend::BackendErrorV1::None);
  assert(gpu.release_frame(fourth) == backend::BackendErrorV1::None);
  assert(gpu.release_frame(fourth) == backend::BackendErrorV1::StaleFrame);
  assert(gpu.render(*performance.packet, graph, 4).error ==
         backend::BackendErrorV1::StaleFrame);

  assert(gpu.render(*performance.packet, graph, 5, {always_cancel, nullptr})
             .error == backend::BackendErrorV1::Cancelled);
  assert(gpu.render(*balanced.packet, graph, 6).error ==
         backend::BackendErrorV1::ResizeRequired);
  assert(gpu.receipt().api_allocation_calls == allocation_calls);
  assert(gpu.receipt().memory.steady_state_allocation_attempts == 0);

  std::cout << "device=" << receipt.capability.device_name
            << " driver=" << receipt.capability.driver_name << " "
            << receipt.capability.driver_info
            << " loader_ns=" << receipt.timings.loader_ns
            << " instance_device_ns=" << receipt.timings.instance_device_ns
            << " pipeline_ns=" << receipt.timings.pipeline_ns
            << " resource_warmup_ns=" << receipt.timings.resource_warmup_ns
            << " verify_upload_ns=" << receipt.timings.verification_upload_ns
            << " verify_submit_wait_ns="
            << receipt.timings.verification_submit_wait_ns
            << " verify_readback_ns="
            << receipt.timings.verification_readback_ns
            << " verify_cpu_ns=" << receipt.timings.verification_cpu_ns
            << " frame1_total_ns=" << first.timing.total_ns
            << " device_peak=" << receipt.memory.device_peak
            << " host_peak=" << receipt.memory.host_peak << "\n";
}

void resource_pressure_and_device_loss_fail_closed(
    std::span<const std::uint32_t> shader,
    std::span<const std::uint32_t> old_valid_shader) {
  const auto packet = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(packet.ok());
  const core::ExecutableGraphV2 graph = make_graph();

  const backend::ShaderIdentityContractV1 official =
      backend::expected_shader_identity_contract_v1();
  auto old_rejected = backend::create_scene_packet_backend_v1(
      old_valid_shader, official, *packet.packet, graph);
  assert(!old_rejected.ok());
  assert(old_rejected.error == backend::BackendErrorV1::ShaderIdentityMismatch);
  assert(old_rejected.backend->receipt().runtime.loader_attempts == 0);

  auto wrong_toolchain = official;
  wrong_toolchain.compiler_id = "shaderc v2023.7";
  auto provenance_rejected = backend::create_scene_packet_backend_v1(
      shader, wrong_toolchain, *packet.packet, graph);
  assert(!provenance_rejected.ok());
  assert(provenance_rejected.error ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  assert(provenance_rejected.backend->receipt().runtime.loader_attempts == 0);

  backend::BackendConfigV1 missing_capability{};
  missing_capability.required_device_name =
      "device-name-that-must-not-exist-latticewake-v1";
  auto unavailable = backend::create_scene_packet_backend_v1(
      shader, backend::expected_shader_identity_contract_v1(), *packet.packet,
      graph, missing_capability);
  assert(!unavailable.ok());
  assert(unavailable.error == backend::BackendErrorV1::DeviceUnavailable);
  assert(unavailable.backend->receipt().runtime.devices_created == 0);
  assert(unavailable.backend->receipt().runtime.live_allocations == 0);

  backend::BackendConfigV1 tiny{};
  tiny.required_device_name = "AMD Radeon RX 6600";
  tiny.budget.device_cap_bytes = 1024;
  tiny.budget.host_cap_bytes = 1024;
  auto rejected = backend::create_scene_packet_backend_v1(
      shader, backend::expected_shader_identity_contract_v1(), *packet.packet,
      graph, tiny);
  assert(!rejected.ok());
  assert(rejected.error == backend::BackendErrorV1::ResourceBudgetExceeded);

  backend::BackendConfigV1 loss{};
  loss.required_device_name = "AMD Radeon RX 6600";
  loss.failure_injection = backend::FailureInjectionV1::DeviceLostBeforePublish;
  auto injected = backend::create_scene_packet_backend_v1(
      shader, backend::expected_shader_identity_contract_v1(), *packet.packet,
      graph, loss);
  assert(injected.ok());
  const auto lost = injected.backend->render(*packet.packet, graph, 1);
  assert(lost.error == backend::BackendErrorV1::DeviceLost);
  assert(!lost.published);
  assert(!injected.backend->published_image(lost).valid());
  assert(!injected.backend->ready());
  assert(!injected.backend->receipt().capability.available);
}

} // namespace

int main(int argc, char **argv) {
  assert(argc == 3);
  const auto shader = read_spirv(argv[1]);
  const auto old_valid_shader = read_spirv(argv[2]);
  real_device_lifecycle(shader);
  resource_pressure_and_device_loss_fail_closed(shader, old_valid_shader);
  std::cout << "ScenePacket Vulkan v1 RX6600 device tests passed\n";
  return 0;
}
