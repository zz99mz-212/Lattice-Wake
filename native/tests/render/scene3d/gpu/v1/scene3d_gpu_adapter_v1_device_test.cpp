#include "render/scene3d/gpu/v1/scene3d_gpu_adapter_v1.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using namespace latticewake;
using namespace latticewake::render;
namespace backend = latticewake::render::backends::vulkan::v1;
namespace core = latticewake::render::core;
namespace scene3d = latticewake::render::scene3d;
namespace gpu = latticewake::render::scene3d::gpu::v1;

namespace {

std::vector<std::uint32_t> read_spirv(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.is_open());
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input),
                                        std::istreambuf_iterator<char>()};
  assert(!input.bad() && !bytes.empty() &&
         bytes.size() % sizeof(std::uint32_t) == 0U);
  std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words;
}

scene3d::Scene3dFrameV1 make_frame() {
  scene3d::Scene3dFrameV1 value{};
  value.source_generation = 3;
  value.simulation_tick = 5;
  value.canonical_state_hash = 7;
  value.projection_hash = 11;
  value.selected_frame.camera_id = 13;
  value.selected_frame.camera_revision = 17;
  value.segment_count = 1;
  value.segments[0].segment_id = 101;
  value.segments[0].endpoint_a.visible[0].whole = -8;
  value.segments[0].endpoint_a.visible[1].whole = -4;
  value.segments[0].endpoint_b.visible[0].whole = 8;
  value.segments[0].endpoint_b.visible[1].whole = 4;
  value.actor_count = 2;
  value.actors[0].actor_id = 201;
  value.actors[0].actor_type_id = 1;
  value.actors[0].position.visible[2].whole = 1;
  value.actors[1].actor_id = 202;
  value.actors[1].actor_type_id = 2;
  value.actors[1].position.visible[0].whole = 3;
  value.actors[1].position.visible[1].whole = 2;
  value.actors[1].position.visible[2].whole = 1;
  value.cue_count = 1;
  value.cues[0].cue_id = 301;
  value.cues[0].cue_type_id = 3;
  value.cues[0].position.visible[0].whole = -3;
  value.cues[0].position.visible[1].whole = 2;
  value.cues[0].position.visible[2].whole = 1;
  return value;
}

core::ExecutableGraphV2 make_graph() {
  constexpr std::size_t input_bytes =
      core::kMaximumScenePacketRecordsV1 * sizeof(core::ScenePacketRecordV1);
  constexpr std::size_t output_bytes =
      static_cast<std::size_t>(640U) * 360U * sizeof(std::uint32_t);
  const std::array resources{
      core::GraphResourceV2{0, input_bytes, 256, true, false, false},
      core::GraphResourceV2{1, output_bytes, 256, false, true, false}};
  const std::array<core::GraphPassIdV2, 0> none{};
  const std::array uses{
      core::GraphUseV2{0, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General}};
  const std::array passes{
      core::GraphPassV2{0, core::QueueClassV2::Compute, none, uses}};
  const auto compiled = core::compile_render_graph_v2(resources, passes);
  assert(compiled.ok());
  return compiled.graph;
}

struct Buffers final {
  const scene3d::Resolution resolution{
      scene3d::resolution_for(scene3d::ResolutionTier::Performance)};
  std::vector<std::uint8_t> rgba = std::vector<std::uint8_t>(
      static_cast<std::size_t>(resolution.width) * resolution.height * 4U,
      0xa5U);
  std::vector<std::uint8_t> staging_rgba =
      std::vector<std::uint8_t>(rgba.size(), 0U);
  std::vector<std::uint32_t> depth = std::vector<std::uint32_t>(
      static_cast<std::size_t>(resolution.width) * resolution.height,
      0xeeeeeeeeU);
  std::vector<std::uint32_t> staging_depth =
      std::vector<std::uint32_t>(depth.size(), 0U);

  [[nodiscard]] scene3d::Scene3dTarget target() noexcept {
    const auto row_stride = static_cast<std::size_t>(resolution.width) * 4U;
    return {.rgba = rgba.data(),
            .rgba_bytes = rgba.size(),
            .rgba_row_stride = row_stride,
            .staging_rgba = staging_rgba.data(),
            .staging_rgba_bytes = staging_rgba.size(),
            .staging_rgba_row_stride = row_stride,
            .depth = depth.data(),
            .depth_count = depth.size(),
            .staging_depth = staging_depth.data(),
            .staging_depth_count = staging_depth.size(),
            .width = resolution.width,
            .height = resolution.height};
  }
};

int skip_if_unavailable(backend::BackendErrorV1 error) {
  switch (error) {
    case backend::BackendErrorV1::LoaderUnavailable:
    case backend::BackendErrorV1::UnsupportedLoader:
    case backend::BackendErrorV1::DeviceUnavailable:
    case backend::BackendErrorV1::UnsupportedDevice:
    case backend::BackendErrorV1::ResourceBudgetExceeded:
      return 77;
    default:
      return 1;
  }
}

void parity_gate_fails_closed_on_device(
    const std::vector<std::uint32_t>& shader) {
  const scene3d::Scene3dFrameV1 source = make_frame();
  const auto built = core::build_scene_packet_v1(
      source, scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(built.ok());
  const core::ExecutableGraphV2 graph = make_graph();
  auto created = backend::create_scene_packet_backend_v1(
      shader, backend::expected_shader_identity_contract_v1(), *built.packet,
      graph);
  if (!created.ok()) std::exit(skip_if_unavailable(created.error));
  gpu::Scene3dGpuAdapterV1 adapter(std::move(created.backend));
  gpu::PreparedFrameV1 input{.projection = &source,
                             .packet = built.packet.get(),
                             .graph = &graph,
                             .tier = scene3d::ResolutionTier::Performance,
                             .camera = scene3d::Camera3d{},
                             .frame_id = 1,
                             .projection_digest = gpu::projection_digest_v1(source),
                             .packet_digest = gpu::packet_digest_v1(*built.packet),
                             .graph_digest = gpu::executable_graph_digest_v1(graph),
                             .camera_digest = gpu::camera_digest_v1(scene3d::Camera3d{})};
  Buffers buffers;
  scene3d::Scene3dTarget target = buffers.target();
  const std::vector<std::uint8_t> before = buffers.rgba;
  const gpu::AdapterReceiptV1 receipt = adapter.submit(input, &target);
  assert(receipt.ok() && !receipt.gpu_primary());
  assert(receipt.path == gpu::RenderPathV1::CpuFallback);
  assert(receipt.error == gpu::AdapterErrorV1::None);
  assert(receipt.fallback_reason ==
         gpu::FallbackReasonV1::PublicGrammarParityUnavailable);
  assert(receipt.target_written == true);
  assert(receipt.steady_state_allocation_free);
  assert(receipt.steady_state_readback_free);
  assert(buffers.rgba != before);
}

void injected_gpu_failure_uses_cpu(const std::vector<std::uint32_t>& shader) {
  const scene3d::Scene3dFrameV1 source = make_frame();
  const auto built = core::build_scene_packet_v1(
      source, scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(built.ok());
  const core::ExecutableGraphV2 graph = make_graph();
  backend::BackendConfigV1 config{};
  config.failure_injection = backend::FailureInjectionV1::DeviceLostBeforePublish;
  auto created = backend::create_scene_packet_backend_v1(
      shader, backend::expected_shader_identity_contract_v1(), *built.packet,
      graph, config);
  assert(created.ok());
  const auto direct_loss = created.backend->render(*built.packet, graph, 1);
  assert(direct_loss.error == backend::BackendErrorV1::DeviceLost);
  assert(!created.backend->ready());
  gpu::Scene3dGpuAdapterV1 adapter(std::move(created.backend));
  gpu::PreparedFrameV1 input{.projection = &source,
                             .packet = built.packet.get(),
                             .graph = &graph,
                             .tier = scene3d::ResolutionTier::Performance,
                             .camera = scene3d::Camera3d{},
                             .frame_id = 1,
                             .projection_digest = gpu::projection_digest_v1(source),
                             .packet_digest = gpu::packet_digest_v1(*built.packet),
                             .graph_digest = gpu::executable_graph_digest_v1(graph),
                             .camera_digest = gpu::camera_digest_v1(scene3d::Camera3d{})};
  Buffers buffers;
  scene3d::Scene3dTarget target = buffers.target();
  const auto receipt = adapter.submit(input, &target);
  assert(receipt.ok() && receipt.path == gpu::RenderPathV1::CpuFallback);
  assert(receipt.accelerator_error == backend::BackendErrorV1::DeviceLost);
  assert(receipt.fallback_reason == gpu::FallbackReasonV1::DeviceLost);
  assert(receipt.target_written);
  assert(!receipt.gpu_lease_active);
}

}  // namespace

int main(int argc, char** argv) {
  assert(argc == 2);
  const auto shader = read_spirv(argv[1]);
  parity_gate_fails_closed_on_device(shader);
  injected_gpu_failure_uses_cpu(shader);
  std::cout << "Scene3D GPU adapter v1 device tests passed\n";
  return 0;
}
