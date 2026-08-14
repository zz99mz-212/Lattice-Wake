#include "render/scene3d/gpu/v1/scene3d_gpu_adapter_v1.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

using namespace latticewake;
using namespace latticewake::render::scene3d;
namespace core = latticewake::render::core;
namespace backends = latticewake::render::backends;
namespace gpu = latticewake::render::scene3d::gpu::v1;

int failures = 0;

void expect(bool value, std::string_view message) {
  if (!value) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

Scene3dFrameV1 frame() {
  Scene3dFrameV1 result{};
  result.source_generation = 7;
  result.simulation_tick = 12;
  result.canonical_state_hash = 0x1111;
  result.projection_hash = 0x2222;
  result.selected_frame.camera_id = 41;
  result.selected_frame.camera_revision = 3;
  result.actor_count = 1;
  result.actors[0].actor_id = 101;
  result.actors[0].actor_type_id = 1;
  result.actors[0].position.visible[0].whole = 0;
  result.actors[0].position.visible[1].whole = 0;
  result.actors[0].position.visible[2].whole = 4;
  result.cue_count = 1;
  result.cues[0].cue_id = 202;
  result.cues[0].cue_type_id = 3;
  result.cues[0].position.visible[0].whole = -4;
  result.cues[0].position.visible[1].whole = 2;
  result.cues[0].position.visible[2].whole = 1;
  return result;
}

core::ExecutableGraphV2 graph() {
  constexpr std::size_t input_bytes =
      core::kMaximumScenePacketRecordsV1 * sizeof(core::ScenePacketRecordV1);
  constexpr std::size_t output_bytes =
      static_cast<std::size_t>(640U) * 360U * sizeof(std::uint32_t);
  const std::array resources{
      core::GraphResourceV2{0, input_bytes, 256, true, false, false},
      core::GraphResourceV2{1, output_bytes, 256, false, true, false}};
  const std::array uses{
      core::GraphUseV2{0, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General}};
  const std::array<core::GraphPassIdV2, 0> none{};
  const std::array passes{
      core::GraphPassV2{0, core::QueueClassV2::Compute, none, uses}};
  const auto compiled = core::compile_render_graph_v2(resources, passes);
  expect(compiled.ok(), "fixture graph is the represented one-pass contract");
  return compiled.graph;
}

struct Buffers final {
  const Resolution resolution{resolution_for(ResolutionTier::Performance)};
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

  [[nodiscard]] Scene3dTarget target() noexcept {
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

core::ScenePacketV1 packet_for(const Scene3dFrameV1& source) {
  const auto built = core::build_scene_packet_v1(
      source, ResolutionTier::Performance, Camera3d{});
  expect(built.ok(), "fixture scene packet builds before adapter submission");
  return *built.packet;
}

gpu::PreparedFrameV1 prepared(const Scene3dFrameV1& source,
                              const core::ScenePacketV1& packet,
                              const core::ExecutableGraphV2& render_graph) {
  return {.projection = &source,
          .packet = &packet,
          .graph = &render_graph,
          .tier = ResolutionTier::Performance,
          .camera = Camera3d{},
          .frame_id = 1,
          .projection_digest = gpu::projection_digest_v1(source),
          .packet_digest = gpu::packet_digest_v1(packet),
          .graph_digest = gpu::executable_graph_digest_v1(render_graph),
          .camera_digest = gpu::camera_digest_v1(Camera3d{})};
}

bool always_cancel(void*) noexcept { return true; }

void absent_gpu_falls_back_atomically() {
  const Scene3dFrameV1 source = frame();
  const core::ScenePacketV1 packet = packet_for(source);
  const core::ExecutableGraphV2 render_graph = graph();
  const gpu::PreparedFrameV1 input = prepared(source, packet, render_graph);
  Buffers buffers;
  const auto before_rgba = buffers.rgba;
  const auto before_depth = buffers.depth;
  gpu::Scene3dGpuAdapterV1 adapter;
  expect(!adapter.public_grammar_parity_admitted(),
         "current procedural shader remains fail-closed until full grammar parity evidence exists");

  Scene3dTarget target = buffers.target();
  const gpu::AdapterReceiptV1 receipt = adapter.submit(input, &target);
  expect(receipt.ok(), "absent GPU commits the CPU fallback");
  expect(receipt.path == gpu::RenderPathV1::CpuFallback &&
             receipt.target_written && !receipt.gpu_primary(),
         "fallback reports CPU path and writes the public Scene3D target");
  expect(receipt.accelerator_error ==
             backends::vulkan::v1::BackendErrorV1::DeviceUnavailable,
         "absent GPU is reported separately from successful CPU presentation");
  expect(receipt.steady_state_allocation_free &&
             receipt.steady_state_readback_free,
         "adapter contract advertises allocation/readback-free steady-state submission");
  expect(buffers.rgba != before_rgba && buffers.depth != before_depth,
         "CPU fallback commits visible color and depth only after rendering");
}

void cancellation_preserves_visible_targets() {
  const Scene3dFrameV1 source = frame();
  const core::ScenePacketV1 packet = packet_for(source);
  const core::ExecutableGraphV2 render_graph = graph();
  const gpu::PreparedFrameV1 input = prepared(source, packet, render_graph);
  Buffers buffers;
  const auto before_rgba = buffers.rgba;
  const auto before_depth = buffers.depth;
  gpu::Scene3dGpuAdapterV1 adapter;

  Scene3dTarget target = buffers.target();
  const gpu::AdapterReceiptV1 receipt = adapter.submit(
      input, &target, {.query = always_cancel, .context = nullptr});
  expect(!receipt.ok() && receipt.cpu_receipt.error == Scene3dError::Cancelled,
         "cancelled fallback returns a non-committed receipt");
  expect(buffers.rgba == before_rgba && buffers.depth == before_depth,
         "cancellation leaves both public targets byte-for-byte unchanged");
}

void packet_projection_mismatch_never_reaches_gpu() {
  Scene3dFrameV1 source = frame();
  const core::ScenePacketV1 packet = packet_for(source);
  const core::ExecutableGraphV2 render_graph = graph();
  source.canonical_state_hash ^= UINT64_C(1);
  const gpu::PreparedFrameV1 input = prepared(source, packet, render_graph);
  Buffers buffers;
  gpu::Scene3dGpuAdapterV1 adapter;

  Scene3dTarget target = buffers.target();
  const gpu::AdapterReceiptV1 receipt = adapter.submit(input, &target);
  expect(receipt.ok() && receipt.path == gpu::RenderPathV1::CpuFallback,
         "mismatched immutable identities recover through CPU presentation");
  expect(receipt.fallback_reason ==
             gpu::FallbackReasonV1::PacketProjectionMismatch,
         "packet/projection mismatch is retained as a degraded-path diagnostic");
}

void full_bindings_reject_stale_packet_camera_and_graph() {
  const Scene3dFrameV1 source = frame();
  const core::ScenePacketV1 packet = packet_for(source);
  const core::ExecutableGraphV2 render_graph = graph();
  gpu::PreparedFrameV1 input = prepared(source, packet, render_graph);
  Buffers buffers;
  Scene3dTarget target = buffers.target();
  gpu::Scene3dGpuAdapterV1 adapter;

  input.packet_digest ^= UINT64_C(1);
  auto receipt = adapter.submit(input, &target);
  expect(receipt.ok() &&
             receipt.fallback_reason ==
                 gpu::FallbackReasonV1::PacketProjectionMismatch,
         "full packet record digest binding rejects a stale packet seal");

  input = prepared(source, packet, render_graph);
  input.camera.field_of_view_degrees = 71;
  receipt = adapter.submit(input, &target);
  expect(receipt.ok() &&
             receipt.fallback_reason ==
                 gpu::FallbackReasonV1::CameraBindingMismatch,
         "camera parameters are bound by digest rather than camera identity alone");

  input = prepared(source, packet, render_graph);
  auto stale_graph = render_graph;
  ++stale_graph.plan_hash;
  input.graph = &stale_graph;
  receipt = adapter.submit(input, &target);
  expect(receipt.ok() &&
             receipt.fallback_reason ==
                 gpu::FallbackReasonV1::GraphBindingMismatch,
         "the executable graph digest rejects a stale graph object");
}

void unrepresented_graph_is_rejected_before_accelerator() {
  const Scene3dFrameV1 source = frame();
  const core::ScenePacketV1 packet = packet_for(source);
  auto unsupported_graph = graph();
  unsupported_graph.barriers.push_back({0, 0, 0, core::QueueClassV2::Compute,
                                        core::QueueClassV2::Compute,
                                        core::StageComputeV2,
                                        core::StageComputeV2,
                                        core::AccessShaderReadV2,
                                        core::AccessShaderReadV2,
                                        core::ResourceLayoutV2::ShaderRead,
                                        core::ResourceLayoutV2::ShaderRead,
                                        false});
  gpu::PreparedFrameV1 input = prepared(source, packet, unsupported_graph);
  input.graph_digest = gpu::executable_graph_digest_v1(unsupported_graph);
  Buffers buffers;
  Scene3dTarget target = buffers.target();
  gpu::Scene3dGpuAdapterV1 adapter;

  const auto receipt = adapter.submit(input, &target);
  expect(receipt.ok() &&
             receipt.fallback_reason == gpu::FallbackReasonV1::UnsupportedGraph &&
             receipt.accelerator_error ==
                 backends::vulkan::v1::BackendErrorV1::InvalidGraph,
         "barrier/resource plans outside the represented one-pass graph fail closed");
}

void backend_failure_reasons_are_not_collapsed() {
  using Error = backends::vulkan::v1::BackendErrorV1;
  expect(gpu::fallback_reason_for_backend_error_v1(Error::DeviceLost) ==
             gpu::FallbackReasonV1::DeviceLost,
         "device loss retains a device-loss fallback reason");
  expect(gpu::fallback_reason_for_backend_error_v1(Error::DeadlineExceeded) ==
             gpu::FallbackReasonV1::DeadlineExceeded,
         "deadline retains a deadline fallback reason");
  expect(gpu::fallback_reason_for_backend_error_v1(Error::Backpressure) ==
             gpu::FallbackReasonV1::Backpressure,
         "backpressure retains a backpressure fallback reason");
  expect(gpu::fallback_reason_for_backend_error_v1(Error::SubmissionFailed) ==
             gpu::FallbackReasonV1::AcceleratorFailure,
         "generic submission failure is distinct from device loss");
}

void presentation_ticket_is_value_only_and_complete() {
  gpu::PresentationCompletionTicketV1 ticket{};
  ticket.source_generation = 7;
  ticket.frame_id = 1;
  ticket.device_generation = 2;
  ticket.source_image = 0x10;
  ticket.source_image_view = 0x20;
  ticket.width = 640;
  ticket.height = 360;
  ticket.producer_queue_family = 0;
  ticket.completion_mode = gpu::CompletionModeV1::ProducerWaited;
  ticket.queue_ownership = gpu::QueueOwnershipV1::ProducerExclusive;
  ticket.ready = true;
  expect(ticket.valid() && ticket.completion_semaphore == 0U &&
             !ticket.external_wait_required,
         "presentation ticket carries an explicit producer-waited completion contract");
  ticket.producer_queue_family = UINT32_MAX;
  expect(!ticket.valid(),
         "presentation ticket rejects missing queue ownership metadata");
}

void missing_fallback_target_is_fail_closed() {
  const Scene3dFrameV1 source = frame();
  const core::ScenePacketV1 packet = packet_for(source);
  const core::ExecutableGraphV2 render_graph = graph();
  const gpu::PreparedFrameV1 input = prepared(source, packet, render_graph);
  gpu::Scene3dGpuAdapterV1 adapter;

  const gpu::AdapterReceiptV1 receipt = adapter.submit(input, nullptr);
  expect(!receipt.ok() &&
             receipt.error == gpu::AdapterErrorV1::MissingCpuFallbackTarget,
         "a GPU-unavailable call without CPU storage fails closed");
}

}  // namespace

int main() {
  absent_gpu_falls_back_atomically();
  cancellation_preserves_visible_targets();
  packet_projection_mismatch_never_reaches_gpu();
  full_bindings_reject_stale_packet_camera_and_graph();
  unrepresented_graph_is_rejected_before_accelerator();
  backend_failure_reasons_are_not_collapsed();
  presentation_ticket_is_value_only_and_complete();
  missing_fallback_target_is_fail_closed();
  if (failures != 0) {
    std::cerr << failures << " Scene3D GPU adapter test(s) failed\n";
  }
  return failures == 0 ? 0 : 1;
}
