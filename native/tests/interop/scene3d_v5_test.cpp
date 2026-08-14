#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>

#include "arena/scene3d_v5.h"
#include "projection/projection_frame.hpp"
#include "universe/coordinate.hpp"

extern "C" int scene3d_v5_c_smoke(void);

namespace {
using namespace latticewake;
using namespace latticewake::projection;
using namespace latticewake::universe;

int failures = 0;
void expect(bool value, const char* message) {
  if (!value) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

AxisSchema make_schema() {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < 4; ++axis) {
    ids[axis] = 100U + axis;
    bounds[axis] = {-64, 64};
  }
  SchemaStatus status{};
  auto value = make_axis_schema(4, 1, 2, 3, 4, 5, ids, bounds, status);
  expect(status == SchemaStatus::Valid, "projection fixture schema is valid");
  return value;
}

Coordinate point(const AxisSchema& schema, std::int64_t x, std::int64_t y,
                 std::int64_t z) {
  std::array<std::int64_t, kAxisCapacity> values{};
  values[0] = x;
  values[1] = y;
  values[2] = z;
  CoordinateStatus status{};
  auto value = make_coordinate(schema, values, status);
  expect(status == CoordinateStatus::Valid, "projection fixture coordinate is valid");
  return value;
}

std::uint32_t disclosed() {
  return knowledge_bit(KnowledgeFlagV1::RecordDisclosed) |
         knowledge_bit(KnowledgeFlagV1::PositionKnown) |
         knowledge_bit(KnowledgeFlagV1::DestinationKnown) |
         knowledge_bit(KnowledgeFlagV1::RiskKnown) |
         knowledge_bit(KnowledgeFlagV1::TopologyKnown);
}

void make_published_frame(const AxisSchema& schema, ProjectionFrameV1& result) {
  ProjectionSourceBatchV1 source{};
  source.segment_count = 1;
  source.actor_count = 2;
  source.cue_count = 1;
  source.portal_preview_count = 1;
  source.segments[0] = {.source_generation = 7, .segment_id = 101,
                        .endpoint_a_node_id = 1, .endpoint_b_node_id = 2,
                        .knowledge_flags = disclosed(),
                        .endpoint_a = {.coordinate = point(schema, -8, -3, 0), .known_axis_mask = 0x000f},
                        .endpoint_b = {.coordinate = point(schema, 8, -3, 0), .known_axis_mask = 0x000f}};
  source.actors[0] = {.source_generation = 7, .actor_id = 102, .actor_type_id = 1,
                      .knowledge_flags = disclosed(), .collision_basis = CollisionBasisV1::None,
                      .position = {.coordinate = point(schema, 0, 0, 8), .known_axis_mask = 0x000f}};
  source.actors[1] = {.source_generation = 7, .actor_id = 103, .actor_type_id = 4,
                      .knowledge_flags = disclosed(), .collision_basis = CollisionBasisV1::None,
                      .position = {.coordinate = point(schema, 2, 0, 0), .known_axis_mask = 0x000f}};
  source.cues[0] = {.source_generation = 7, .cue_id = 104, .cue_type_id = 1,
                    .knowledge_flags = disclosed(), .severity_basis_points = 9000,
                    .position = {.coordinate = point(schema, 4, 4, 0), .known_axis_mask = 0x000f}};
  source.portal_previews[0] = {.source_generation = 7, .preview_id = 105, .seam_id = 1,
                               .source_node_id = 1, .destination_node_id = 2,
                               .topology_head = 1, .destination_head = 1, .law_head = 1,
                               .expires_at_tick = 20, .risk_basis_points = 4000,
                               .knowledge_flags = disclosed(),
                               .source = {.coordinate = point(schema, -6, 6, 0), .known_axis_mask = 0x000f},
                               .destination = {.coordinate = point(schema, 6, 6, 0), .known_axis_mask = 0x000f}};
  OrderedFrame3V1 selected{.camera_id = 9, .camera_revision = 1,
      .axes = {{{.schema_axis = 0, .sign = 1, .axis_id = schema.axis_ids[0], .origin = 0},
                {.schema_axis = 1, .sign = 1, .axis_id = schema.axis_ids[1], .origin = 0},
                {.schema_axis = 2, .sign = 1, .axis_id = schema.axis_ids[2], .origin = 0}}}};
  const ProjectionBuildInputV1 input{.schema = &schema, .source = &source,
      .source_generation = 7, .simulation_tick = 10, .canonical_state_hash = 11,
      .selected_frame = selected};
  expect(build_projection_frame_v1(input, result) == ProjectionStatusV1::Valid,
         "real ProjectionFrame publication succeeds");
}

arena_scene3d_render_request_v5 request() {
  arena_scene3d_render_request_v5 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SCENE3D_ABI_VERSION_V5;
  result.requested_width = 960;
  result.requested_height = 540;
  result.requested_row_stride_bytes = 960 * 4 + 16;
  result.detail_preference = ARENA_SCENE3D_DETAIL_BALANCED_V5;
  result.camera_projection = ARENA_SCENE3D_CAMERA_PERSPECTIVE_V5;
  result.camera_view = ARENA_SCENE3D_CAMERA_FORWARD_COMFORT_V5;
  result.field_of_view_degrees = 70;
  result.near_plane_units = 1;
  result.far_plane_units = 96;
  result.orthographic_span_units = 64;
  result.camera_id = 9;
  result.camera_revision = 1;
  result.presentation_revision = 1;
  return result;
}

struct Output final {
  std::vector<std::uint8_t> rgba;
  arena_scene3d_render_receipt_v5 receipt{};
  std::uint32_t required_rgba{};
  std::uint32_t required_receipt{};
  Output() : rgba(static_cast<std::size_t>(540 - 1) * (960 * 4 + 16) + 960 * 4, 0xa5) {
    std::memset(&receipt, 0xa5, sizeof(receipt));
  }
};

arena_result render(arena_scene3d_session_handle_v5 handle,
                    const arena_scene3d_render_request_v5& value, Output& output) {
  return arena_scene3d_session_render_v5(handle, &value, output.rgba.data(),
      static_cast<std::uint32_t>(output.rgba.size()), &output.receipt,
      sizeof(output.receipt), &output.required_rgba, &output.required_receipt);
}

void test_projection_snapshot_and_atomic_render() {
  const AxisSchema schema = make_schema();
  ProjectionFrameV1 source{};
  make_published_frame(schema, source);
  arena_scene3d_session_handle_v5 handle = 0;
  expect(arena_scene3d_session_create_v5(&handle) == ARENA_RESULT_OK && handle != 0,
         "opaque Scene3D session is created");
  Output unpublished{};
  const auto valid_request = request();
  expect(render(handle, valid_request, unpublished) == ARENA_RESULT_RENDER_SOURCE_CHANGED,
         "unpublished presentation session fails without mutating outputs");
  expect(unpublished.rgba.front() == 0xa5 &&
             reinterpret_cast<const std::uint8_t*>(&unpublished.receipt)[0] == 0xa5,
         "unpublished failure preserves caller RGBA and receipt");
  expect(latticewake::interop::scene3d_session_publish_projection_v5(handle, source, 6) ==
             ARENA_RESULT_RENDER_SOURCE_CHANGED,
         "stale projection generation is rejected before it enters presentation");
  expect(latticewake::interop::scene3d_session_publish_projection_v5(handle, source, 7) ==
             ARENA_RESULT_OK,
         "published ProjectionFrame is copied into isolated Scene3D session");
  Output rendered{};
  expect(render(handle, valid_request, rendered) == ARENA_RESULT_OK,
         "CPU Scene3D C ABI renders real immutable projection publication");
  expect(rendered.receipt.width == 960 && rendered.receipt.height == 540 &&
             rendered.receipt.row_stride_bytes == valid_request.requested_row_stride_bytes &&
             rendered.receipt.segment_count == 1 && rendered.receipt.actor_count == 2 &&
             rendered.receipt.cue_count == 1 && rendered.receipt.portal_preview_count == 1 &&
             rendered.receipt.spirv_dispatched == 0 && rendered.receipt.rgba_hash != 0,
         "receipt reports disclosed aggregate facts and truthful CPU fallback");
  const auto pixels = rendered.rgba;
  const auto receipt = rendered.receipt;
  Output repeated{};
  expect(render(handle, valid_request, repeated) == ARENA_RESULT_OK &&
             repeated.receipt.rgba_hash == receipt.rgba_hash && repeated.rgba == pixels,
         "same immutable projection produces deterministic caller-owned pixels");

  auto unsafe = valid_request;
  unsafe.field_of_view_degrees = 45;
  Output invalid{};
  invalid.required_rgba = 0x11111111U;
  invalid.required_receipt = 0x22222222U;
  expect(render(handle, unsafe, invalid) == ARENA_RESULT_RENDER_REJECTED &&
             invalid.rgba.front() == 0xa5 &&
             reinterpret_cast<const std::uint8_t*>(&invalid.receipt)[0] == 0xa5 &&
             invalid.required_rgba == 0x11111111U && invalid.required_receipt == 0x22222222U,
         "unsafe camera rejects without publishing any caller output");

  auto cancelled = valid_request;
  cancelled.cancellation_requested = 1;
  Output cancelled_output{};
  expect(render(handle, cancelled, cancelled_output) == ARENA_RESULT_RENDER_CANCELLED &&
             cancelled_output.rgba.front() == 0xa5 &&
             reinterpret_cast<const std::uint8_t*>(&cancelled_output.receipt)[0] == 0xa5,
         "cancellation preserves caller output atomically");

  std::uint32_t required_rgba = 0;
  std::uint32_t required_receipt = 0;
  std::array<std::uint8_t, 8> short_rgba{};
  arena_scene3d_render_receipt_v5 short_receipt{};
  std::memset(short_rgba.data(), 0xa5, short_rgba.size());
  std::memset(&short_receipt, 0xa5, sizeof(short_receipt));
  expect(arena_scene3d_session_render_v5(handle, &valid_request, short_rgba.data(),
             static_cast<std::uint32_t>(short_rgba.size()), &short_receipt,
             sizeof(short_receipt), &required_rgba, &required_receipt) == ARENA_RESULT_BUFFER_TOO_SMALL &&
             required_rgba == rendered.required_rgba && required_receipt == sizeof(short_receipt) &&
             short_rgba.front() == 0xa5 && reinterpret_cast<const std::uint8_t*>(&short_receipt)[0] == 0xa5,
         "short buffers change only negotiated required sizes");

  std::array<std::uint8_t, 128> overlap_bytes{};
  auto* overlap_receipt = reinterpret_cast<arena_scene3d_render_receipt_v5*>(overlap_bytes.data());
  expect(arena_scene3d_session_render_v5(handle, &valid_request, overlap_bytes.data(),
             static_cast<std::uint32_t>(overlap_bytes.size()), overlap_receipt,
             sizeof(*overlap_receipt), &required_rgba, &required_receipt) == ARENA_RESULT_OUTPUT_OVERLAP,
         "overlapping output ranges are rejected before all writes");

  std::atomic<int> completed{0};
  std::array<std::uint64_t, 2> hashes{};
  std::array<std::thread, 2> workers{};
  for (std::size_t i = 0; i < workers.size(); ++i) {
    workers[i] = std::thread([&, i] {
      Output parallel{};
      if (render(handle, valid_request, parallel) == ARENA_RESULT_OK) {
        hashes[i] = parallel.receipt.rgba_hash;
        ++completed;
      }
    });
  }
  for (auto& worker : workers) worker.join();
  expect(completed == 2 && hashes[0] == receipt.rgba_hash && hashes[1] == receipt.rgba_hash,
         "concurrent presentation calls serialize safely and retain determinism");
  expect(arena_scene3d_session_destroy_v5(handle) == ARENA_RESULT_OK &&
             arena_scene3d_session_destroy_v5(handle) == ARENA_RESULT_INVALID_HANDLE,
         "destroy invalidates stale opaque presentation handles");
}

}  // namespace

int main() {
  failures += scene3d_v5_c_smoke();
  test_projection_snapshot_and_atomic_render();
  if (failures != 0) std::cerr << failures << " Scene3D v5 test(s) failed\n";
  return failures == 0 ? 0 : 1;
}
