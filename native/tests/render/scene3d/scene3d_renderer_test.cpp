#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string_view>
#include <vector>

#include "projection/projection_frame.hpp"
#include "render/scene3d/scene3d_renderer.hpp"
#include "render/scene3d/scene3d_visual_grammar_v1.hpp"
#include "universe/coordinate.hpp"

namespace {
using namespace latticewake;
using namespace latticewake::projection;
using namespace latticewake::render::scene3d;
using namespace latticewake::universe;

int failures = 0;
void expect(bool value, std::string_view message) {
  if (!value) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

AxisSchema schema() {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < 4; ++axis) { ids[axis] = 100 + axis; bounds[axis] = {-64, 64}; }
  SchemaStatus status{};
  const AxisSchema result = make_axis_schema(4, 1, 2, 3, 4, 5, ids, bounds, status);
  expect(status == SchemaStatus::Valid, "scene fixture schema is valid");
  return result;
}

Coordinate coordinate(const AxisSchema& schema, std::int64_t x, std::int64_t y, std::int64_t z) {
  std::array<std::int64_t, kAxisCapacity> values{}; values[0] = x; values[1] = y; values[2] = z;
  CoordinateStatus status{}; const Coordinate result = make_coordinate(schema, values, status);
  expect(status == CoordinateStatus::Valid, "scene fixture coordinate is valid"); return result;
}

OrderedFrame3V1 camera_frame(const AxisSchema& source) {
  return {.camera_id = 9, .camera_revision = 1,
          .axes = {{{.schema_axis = 0, .sign = 1, .axis_id = source.axis_ids[0], .origin = 0},
                    {.schema_axis = 1, .sign = 1, .axis_id = source.axis_ids[1], .origin = 0},
                    {.schema_axis = 2, .sign = 1, .axis_id = source.axis_ids[2], .origin = 0}}}};
}

std::uint32_t disclosed() {
  return knowledge_bit(KnowledgeFlagV1::RecordDisclosed) |
         knowledge_bit(KnowledgeFlagV1::PositionKnown) |
         knowledge_bit(KnowledgeFlagV1::DestinationKnown) |
         knowledge_bit(KnowledgeFlagV1::RiskKnown) |
         knowledge_bit(KnowledgeFlagV1::TopologyKnown);
}

Scene3dFrameV1 make_frame() {
  const AxisSchema source_schema = schema();
  ProjectionSourceBatchV1 source{};
  source.actor_count = 2; source.segment_count = 1; source.cue_count = 1; source.portal_preview_count = 1;
  source.actors[0] = {.source_generation = 7, .actor_id = 101, .actor_type_id = 1,
                      .knowledge_flags = disclosed(), .collision_basis = CollisionBasisV1::None,
                      .position = {.coordinate = coordinate(source_schema, 0, 0, 8), .known_axis_mask = 0x000f}};
  source.actors[1] = {.source_generation = 7, .actor_id = 202, .actor_type_id = 4,
                      .knowledge_flags = disclosed(), .collision_basis = CollisionBasisV1::None,
                      .position = {.coordinate = coordinate(source_schema, 0, 0, -8), .known_axis_mask = 0x000f}};
  source.segments[0] = {.source_generation = 7, .segment_id = 303, .endpoint_a_node_id = 1,
                        .endpoint_b_node_id = 2, .knowledge_flags = disclosed(),
                        .endpoint_a = {.coordinate = coordinate(source_schema, -8, -4, 0), .known_axis_mask = 0x000f},
                        .endpoint_b = {.coordinate = coordinate(source_schema, 8, -4, 0), .known_axis_mask = 0x000f}};
  source.cues[0] = {.source_generation = 7, .cue_id = 404, .cue_type_id = 1,
                    .knowledge_flags = disclosed(), .severity_basis_points = 9000,
                    .position = {.coordinate = coordinate(source_schema, 4, 4, 0), .known_axis_mask = 0x000f}};
  source.portal_previews[0] = {.source_generation = 7, .preview_id = 505, .seam_id = 7,
                               .source_node_id = 1, .destination_node_id = 2, .topology_head = 1,
                               .destination_head = 1, .law_head = 1, .expires_at_tick = 20,
                               .risk_basis_points = 4000, .knowledge_flags = disclosed(),
                               .source = {.coordinate = coordinate(source_schema, -6, 6, 0), .known_axis_mask = 0x000f},
                               .destination = {.coordinate = coordinate(source_schema, 6, 6, 0), .known_axis_mask = 0x000f}};
  ProjectionFrameV1 published;
  const ProjectionBuildInputV1 input{.schema = &source_schema, .source = &source, .source_generation = 7,
                                     .simulation_tick = 10, .canonical_state_hash = 11, .selected_frame = camera_frame(source_schema)};
  expect(build_projection_frame_v1(input, published) == ProjectionStatusV1::Valid, "projection scene fixture publishes");
  Scene3dFrameV1 result{};
  expect(snapshot_projection_frame_v1(published, 7, result) == Scene3dError::None, "scene receives an immutable copied projection frame");
  expect(result.actor_count == 2 && result.cue_count == 1 && result.portal_preview_count == 1 &&
             result.actors[0].position.visible[2].whole == 8,
         "copied records retain all visible components and consumers");
  return result;
}

struct Buffers final {
  Resolution resolution{resolution_for(ResolutionTier::Performance)};
  std::vector<std::uint8_t> rgba;
  std::vector<std::uint8_t> staging_rgba;
  std::vector<std::uint32_t> depth;
  std::vector<std::uint32_t> staging_depth;
  Buffers() : rgba(static_cast<std::size_t>(resolution.width) * resolution.height * 4U, 0xa5),
              staging_rgba(rgba.size()), depth(static_cast<std::size_t>(resolution.width) * resolution.height, 0xeeeeeeeeU),
              staging_depth(depth.size()) {}
  [[nodiscard]] Scene3dTarget target() {
    return {.rgba = rgba.data(), .rgba_bytes = rgba.size(), .rgba_row_stride = static_cast<std::size_t>(resolution.width) * 4U,
            .staging_rgba = staging_rgba.data(), .staging_rgba_bytes = staging_rgba.size(), .staging_rgba_row_stride = static_cast<std::size_t>(resolution.width) * 4U,
            .depth = depth.data(), .depth_count = depth.size(), .staging_depth = staging_depth.data(), .staging_depth_count = staging_depth.size(), .width = resolution.width, .height = resolution.height};
  }
};

bool always_cancel(void*) noexcept { return true; }

void test_depth_camera_and_determinism() {
  Scene3dFrameV1 frame = make_frame(); Buffers buffers; CpuScene3dRenderer renderer;
  const Scene3dFrameV1 before = frame;
  const auto first = renderer.render(frame, ResolutionTier::Performance, {}, buffers.target());
  expect(first.ok() && first.stats.visible_components_consumed == 3, "perspective scene consumes x/y/z and renders");
  expect(first.stats.visible_records == 5 && first.stats.shaded_fragments > 0, "segments, actors, climate cues, and portal plane are visible");
  expect(buffers.depth[static_cast<std::size_t>(180) * 640U + 320U] < UINT32_MAX, "near actor writes a depth-tested center pixel");
  const auto saved_hash = first.stats.rgba_hash;
  const auto second = renderer.render(frame, ResolutionTier::Performance, {}, buffers.target());
  expect(second.ok() && second.stats.rgba_hash == saved_hash, "identical frame and camera produce deterministic pixel hash");
  Camera3d orthographic{}; orthographic.projection = CameraProjection::Orthographic;
  orthographic.view = CameraView::IsometricComfort;
  const auto ortho = renderer.render(frame, ResolutionTier::Performance, orthographic, buffers.target());
  expect(ortho.ok() && ortho.stats.rgba_hash != saved_hash, "orthographic camera is an independently rendered presentation mode");
  expect(std::memcmp(&before, &frame, sizeof(frame)) == 0,
         "renderer does not mutate its copied projection consumer frame");
}

void test_visual_grammar_semantics_and_digest() {
  using namespace latticewake::render::scene3d::visual_grammar;
  ProjectedActorV1 wayfarer{};
  wayfarer.actor_type_id = 1;
  ProjectedActorV1 echo{};
  echo.actor_type_id = 2;
  ProjectedActorV1 unknown{};
  unknown.actor_type_id = 901;
  const auto wayfarer_visual = actor_descriptor_v1(wayfarer);
  const auto echo_visual = actor_descriptor_v1(echo);
  const auto unknown_visual = actor_descriptor_v1(unknown);
  expect(wayfarer_visual.silhouette != echo_visual.silhouette &&
             echo_visual.silhouette != unknown_visual.silhouette &&
             wayfarer_visual.pattern != echo_visual.pattern,
         "current player and Echo classes plus unclassified future actors have distinct non-colour grammar");
  expect(descriptor_digest_v1(wayfarer_visual) == descriptor_digest_v1(actor_descriptor_v1(wayfarer)) &&
             descriptor_digest_v1(wayfarer_visual) != descriptor_digest_v1(echo_visual),
         "descriptor digest is deterministic and role-distinguishing");

  ProjectedCueV1 pattern_cue{};
  pattern_cue.cue_type_id = 2;
  ProjectedCueV1 text_cue{};
  text_cue.cue_type_id = 3;
  ProjectedCueV1 audio_cue{};
  audio_cue.cue_type_id = 5;
  expect(cue_descriptor_v1(pattern_cue).silhouette != cue_descriptor_v1(text_cue).silhouette &&
             cue_descriptor_v1(text_cue).silhouette != cue_descriptor_v1(audio_cue).silhouette,
         "pattern, text, and audio cues retain distinct silhouettes");

  ProjectedPortalPreviewV1 safe_portal{};
  safe_portal.risk_basis_points = 100;
  ProjectedPortalPreviewV1 hazardous_portal{};
  hazardous_portal.risk_basis_points = 9000;
  expect(portal_descriptor_v1(safe_portal).base != portal_descriptor_v1(hazardous_portal).base &&
             portal_descriptor_v1(safe_portal).pattern ==
                 portal_descriptor_v1(hazardous_portal).pattern,
         "portal risk changes the disclosed threshold material without changing its readable form");

  const auto contrast = high_contrast_descriptor_v1(echo_visual);
  expect(contrast.silhouette == echo_visual.silhouette && contrast.pattern == echo_visual.pattern &&
             contrast.base.r == contrast.base.g && contrast.base.g == contrast.base.b &&
             contrast.accent.r == contrast.accent.g && contrast.accent.g == contrast.accent.b,
         "high contrast preserves semantic silhouette and pattern while removing hue dependence");
}

void test_comfort_overlap_accessibility_and_atomic_cancel() {
  Scene3dFrameV1 frame = make_frame(); frame.actors[1].collision_basis = CollisionBasisV1::ProjectedOverlap;
  Buffers buffers; CpuScene3dRenderer renderer;
  const auto rendered = renderer.render(frame, ResolutionTier::Accessibility, {}, buffers.target());
  expect(rendered.ok() && rendered.stats.projected_overlap_count == 1 && rendered.stats.accessibility_patterns,
         "projected actor overlap remains a visual observation with pattern-safe accessibility rendering");
  const std::size_t center = (static_cast<std::size_t>(180) * 640U + 320U) * 4U;
  expect(buffers.rgba[center] == buffers.rgba[center + 1] && buffers.rgba[center + 1] == buffers.rgba[center + 2],
         "accessibility tier encodes geometry with grayscale pattern rather than hue alone");
  const auto before_pixels = buffers.rgba; const auto before_depth = buffers.depth;
  const auto cancelled = renderer.render(frame, ResolutionTier::Performance, {}, buffers.target(), {.query = always_cancel});
  expect(cancelled.error == Scene3dError::Cancelled && buffers.rgba == before_pixels && buffers.depth == before_depth,
         "cancellation leaves both visible color and depth targets atomically unchanged");
  Camera3d uncomfortable{}; uncomfortable.field_of_view_degrees = 45;
  const auto rejected = renderer.render(frame, ResolutionTier::Performance, uncomfortable, buffers.target());
  expect(rejected.error == Scene3dError::InvalidCamera, "camera comfort bounds reject unsafe field of view");
}

} // namespace

int main() {
  test_depth_camera_and_determinism();
  test_visual_grammar_semantics_and_digest();
  test_comfort_overlap_accessibility_and_atomic_cancel();
  if (failures != 0) std::cerr << failures << " scene3d test(s) failed\n";
  return failures == 0 ? 0 : 1;
}
