#include "render/core/scene_packet_v1.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>

using namespace latticewake::render;

namespace {

latticewake::projection::ProjectedPointV1 point(std::int64_t x,
                                                std::int64_t y,
                                                std::int64_t z) {
  latticewake::projection::ProjectedPointV1 result{};
  result.visible[0].whole = x;
  result.visible[1].whole = y;
  result.visible[2].whole = z;
  return result;
}

scene3d::Scene3dFrameV1 frame() {
  scene3d::Scene3dFrameV1 value{};
  value.source_generation = 7;
  value.simulation_tick = 11;
  value.canonical_state_hash = 13;
  value.projection_hash = 17;
  value.selected_frame.camera_id = 19;
  value.selected_frame.camera_revision = 23;
  value.segment_count = 1;
  value.segments[0].segment_id = 101;
  value.segments[0].endpoint_a = point(-8, -4, 0);
  value.segments[0].endpoint_b = point(8, 4, 2);
  value.actor_count = 2;
  value.actors[0].actor_id = 201;
  value.actors[0].actor_type_id = 1;
  value.actors[0].position = point(0, 0, 1);
  value.actors[1].actor_id = 202;
  value.actors[1].actor_type_id = 2;
  value.actors[1].position = point(3, 2, 1);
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

void deterministic_immutable_copy() {
  scene3d::Scene3dFrameV1 source = frame();
  const auto first = core::build_scene_packet_v1(
      source, scene3d::ResolutionTier::Balanced, scene3d::Camera3d{});
  const auto second = core::build_scene_packet_v1(
      source, scene3d::ResolutionTier::Balanced, scene3d::Camera3d{});
  assert(first.ok() && second.ok());
  assert(first.packet.get() != second.packet.get());
  assert(first.packet->header() == second.packet->header());
  assert(first.packet->records().size() == 5);
  assert(std::ranges::equal(first.packet->records(), second.packet->records()));
  assert(first.packet->header().packet_hash != 0);
  assert(first.packet->header().canonical_state_hash ==
         source.canonical_state_hash);
  assert(first.packet->records()[1].semantic ==
         core::SceneSemanticV1::WayfarerActor);
  assert(first.packet->records()[2].semantic ==
         core::SceneSemanticV1::EchoActor);
  assert(first.packet->records()[3].semantic ==
         core::SceneSemanticV1::TextCue);
  assert(first.packet->records()[4].semantic ==
         core::SceneSemanticV1::PortalThreshold);
  assert(first.packet->records()[4].accessibility_pattern_id != 0);

  source.actors[0].actor_id = 999;
  assert(first.packet->records()[1].stable_id == 201);
}

void accessibility_preserves_semantics() {
  const auto normal = core::build_scene_packet_v1(
      frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  const auto accessible = core::build_scene_packet_v1(
      frame(), scene3d::ResolutionTier::Accessibility, scene3d::Camera3d{});
  assert(normal.ok() && accessible.ok());
  assert(normal.packet->records().size() == accessible.packet->records().size());
  for (std::size_t index = 0; index < normal.packet->records().size(); ++index) {
    assert(normal.packet->records()[index].stable_id ==
           accessible.packet->records()[index].stable_id);
    assert(normal.packet->records()[index].semantic ==
           accessible.packet->records()[index].semantic);
    assert(normal.packet->records()[index].accessibility_pattern_id ==
           accessible.packet->records()[index].accessibility_pattern_id);
    assert((accessible.packet->records()[index].flags &
            core::SceneRecordHighContrastV1) != 0);
  }
  assert(normal.packet->header().packet_hash !=
         accessible.packet->header().packet_hash);
}

void malformed_inputs_fail_closed() {
  scene3d::Scene3dFrameV1 missing = frame();
  missing.source_generation = 0;
  assert(core::build_scene_packet_v1(missing, scene3d::ResolutionTier::Balanced,
                                     scene3d::Camera3d{})
             .error == core::ScenePacketErrorV1::InvalidFrame);
  scene3d::Camera3d invalid_camera{};
  invalid_camera.near_plane_units = 12;
  assert(core::build_scene_packet_v1(frame(), scene3d::ResolutionTier::Balanced,
                                     invalid_camera)
             .error == core::ScenePacketErrorV1::InvalidCamera);
  scene3d::Scene3dFrameV1 duplicate = frame();
  duplicate.actor_count = 3;
  duplicate.actors[2] = duplicate.actors[0];
  assert(core::build_scene_packet_v1(duplicate,
                                     scene3d::ResolutionTier::Balanced,
                                     scene3d::Camera3d{})
             .error == core::ScenePacketErrorV1::DuplicateIdentity);
}

}  // namespace

int main() {
  deterministic_immutable_copy();
  accessibility_preserves_semantics();
  malformed_inputs_fail_closed();
  std::cout << "ScenePacket v1 host contracts passed\n";
  return 0;
}
