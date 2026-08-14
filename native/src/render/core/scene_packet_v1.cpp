#include "render/core/scene_packet_v1.hpp"

#include "render/scene3d/scene3d_visual_grammar_v1.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <type_traits>

namespace latticewake::render::core {
namespace {

using scene3d::visual_grammar::SilhouetteV1;
using scene3d::visual_grammar::VisualDescriptorV1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint32_t kDepthClear = UINT32_MAX;

struct Pixel final {
  std::int32_t x{};
  std::int32_t y{};
  std::uint32_t depth{kDepthClear};
};

template <typename T>
void hash_integer(std::uint64_t& hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  using Unsigned = std::make_unsigned_t<Raw>;
  std::uint64_t bits =
      static_cast<std::uint64_t>(static_cast<Unsigned>(value));
  for (std::size_t byte = 0; byte < sizeof(Raw); ++byte) {
    hash ^= static_cast<std::uint8_t>(bits & UINT64_C(0xff));
    hash *= kFnvPrime;
    bits >>= 8U;
  }
}

[[nodiscard]] bool camera_valid(const scene3d::Camera3d& value) noexcept {
  return value.field_of_view_degrees >= 55 &&
         value.field_of_view_degrees <= 90 &&
         value.near_plane_units >= 1 && value.near_plane_units <= 8 &&
         value.far_plane_units >= 16 && value.far_plane_units <= 256 &&
         value.far_plane_units > value.near_plane_units &&
         value.orthographic_span_units >= 16 &&
         value.orthographic_span_units <= 96 &&
         (value.projection == scene3d::CameraProjection::Orthographic ||
          value.projection == scene3d::CameraProjection::Perspective) &&
         (value.view == scene3d::CameraView::ForwardComfort ||
          value.view == scene3d::CameraView::IsometricComfort);
}

[[nodiscard]] double scalar(
    const projection::ProjectedScalarV1& value) noexcept {
  constexpr double kFraction = 1.0 / 18446744073709551616.0;
  return static_cast<double>(value.whole) +
         static_cast<double>(value.fraction_sign) *
             static_cast<double>(value.fraction_units) * kFraction;
}

[[nodiscard]] Pixel project(const projection::ProjectedPointV1& point,
                            const scene3d::Camera3d& camera,
                            scene3d::Resolution size) noexcept {
  const double x = scalar(point.visible[0]);
  const double y = scalar(point.visible[1]);
  const double z = scalar(point.visible[2]);
  double view_x = x;
  double view_y = y;
  double view_z = z;
  if (camera.view == scene3d::CameraView::IsometricComfort) {
    view_x = x - z * 0.5;
    view_y = y - z * 0.25;
    view_z = z + x * 0.125 + y * 0.125;
  }
  const double center_x = static_cast<double>(size.width) * 0.5;
  const double center_y = static_cast<double>(size.height) * 0.5;
  double scale = static_cast<double>(std::min(size.width, size.height)) /
                 static_cast<double>(camera.orthographic_span_units);
  double distance = 32.0;
  if (camera.projection == scene3d::CameraProjection::Perspective) {
    distance = 32.0 + view_z;
    if (distance <= static_cast<double>(camera.near_plane_units) ||
        distance >= static_cast<double>(camera.far_plane_units)) {
      return {};
    }
    scale *= 32.0 / distance;
  } else {
    const double depth_basis = view_z + 32.0;
    if (depth_basis < -32.0 || depth_basis > 224.0) return {};
    distance = depth_basis + 64.0;
  }
  return {static_cast<std::int32_t>(center_x + view_x * scale),
          static_cast<std::int32_t>(center_y - view_y * scale),
          static_cast<std::uint32_t>(std::clamp(
              distance * 65536.0, 1.0,
              static_cast<double>(UINT32_MAX - 1U)))};
}

[[nodiscard]] std::uint32_t pack_rgba(
    scene3d::visual_grammar::RgbaV1 value) noexcept {
  return static_cast<std::uint32_t>(value.r) |
         (static_cast<std::uint32_t>(value.g) << 8U) |
         (static_cast<std::uint32_t>(value.b) << 16U) |
         (static_cast<std::uint32_t>(value.a) << 24U);
}

[[nodiscard]] SceneSemanticV1 semantic_for(
    const VisualDescriptorV1& descriptor) noexcept {
  switch (descriptor.silhouette) {
    case SilhouetteV1::SurveyedRuinBeam:
      return SceneSemanticV1::SurveyedSegment;
    case SilhouetteV1::WayfarerBeacon:
      return SceneSemanticV1::WayfarerActor;
    case SilhouetteV1::EchoShard:
      return SceneSemanticV1::EchoActor;
    case SilhouetteV1::UnclassifiedActor:
      return SceneSemanticV1::UnclassifiedActor;
    case SilhouetteV1::PatternCue:
      return SceneSemanticV1::PatternCue;
    case SilhouetteV1::TextCue:
      return SceneSemanticV1::TextCue;
    case SilhouetteV1::AudioCue:
      return SceneSemanticV1::AudioCue;
    case SilhouetteV1::GeneralCue:
      return SceneSemanticV1::GeneralCue;
    case SilhouetteV1::PortalThreshold:
      return SceneSemanticV1::PortalThreshold;
  }
  return SceneSemanticV1::GeneralCue;
}

[[nodiscard]] ScenePrimitiveV1 primitive_for(
    const VisualDescriptorV1& descriptor) noexcept {
  switch (descriptor.silhouette) {
    case SilhouetteV1::SurveyedRuinBeam:
      return ScenePrimitiveV1::Line;
    case SilhouetteV1::EchoShard:
    case SilhouetteV1::PatternCue:
    case SilhouetteV1::TextCue:
    case SilhouetteV1::AudioCue:
    case SilhouetteV1::GeneralCue:
      return ScenePrimitiveV1::Diamond;
    case SilhouetteV1::PortalThreshold:
      return ScenePrimitiveV1::PortalBorder;
    case SilhouetteV1::WayfarerBeacon:
    case SilhouetteV1::UnclassifiedActor:
      return ScenePrimitiveV1::Disc;
  }
  return ScenePrimitiveV1::Disc;
}

[[nodiscard]] ScenePacketRecordV1 make_record(
    std::uint64_t stable_id, VisualDescriptorV1 descriptor, Pixel a, Pixel b,
    bool accessibility) noexcept {
  if (accessibility) {
    descriptor = scene3d::visual_grammar::high_contrast_descriptor_v1(
        descriptor);
  }
  std::uint32_t flags{};
  if (a.depth != kDepthClear) flags |= SceneRecordVisibleV1;
  if (descriptor.high_contrast) flags |= SceneRecordHighContrastV1;
  if (descriptor.outlined) flags |= SceneRecordOutlinedV1;
  return {.stable_id = stable_id,
          .descriptor_digest =
              scene3d::visual_grammar::descriptor_digest_v1(descriptor),
          .semantic = semantic_for(descriptor),
          .accessibility_pattern_id =
              static_cast<std::uint32_t>(descriptor.pattern),
          .primitive = primitive_for(descriptor),
          .rgba = pack_rgba(descriptor.base),
          .x0 = a.x,
          .y0 = a.y,
          .x1 = b.x,
          .y1 = b.y,
          .depth0 = a.depth,
          .depth1 = b.depth,
          .radius = descriptor.radius_units,
          .flags = flags};
}

[[nodiscard]] std::uint64_t packet_hash(
    const ScenePacketHeaderV1& header,
    std::span<const ScenePacketRecordV1> records) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, header.schema_version);
  hash_integer(hash, header.source_generation);
  hash_integer(hash, header.simulation_tick);
  hash_integer(hash, header.canonical_state_hash);
  hash_integer(hash, header.projection_hash);
  hash_integer(hash, header.camera_id);
  hash_integer(hash, header.camera_revision);
  hash_integer(hash, header.width);
  hash_integer(hash, header.height);
  hash_integer(hash, header.record_count);
  hash_integer(hash, header.accessibility_mode);
  for (const ScenePacketRecordV1& record : records) {
    hash_integer(hash, record.stable_id);
    hash_integer(hash, record.descriptor_digest);
    hash_integer(hash, static_cast<std::uint32_t>(record.semantic));
    hash_integer(hash, record.accessibility_pattern_id);
    hash_integer(hash, static_cast<std::uint32_t>(record.primitive));
    hash_integer(hash, record.rgba);
    hash_integer(hash, record.x0);
    hash_integer(hash, record.y0);
    hash_integer(hash, record.x1);
    hash_integer(hash, record.y1);
    hash_integer(hash, record.depth0);
    hash_integer(hash, record.depth1);
    hash_integer(hash, record.radius);
    hash_integer(hash, record.flags);
  }
  return hash;
}

[[nodiscard]] bool duplicate_identity(
    std::span<const ScenePacketRecordV1> records,
    const ScenePacketRecordV1& candidate) noexcept {
  for (const ScenePacketRecordV1& existing : records) {
    if (existing.stable_id == candidate.stable_id &&
        existing.semantic == candidate.semantic) {
      return true;
    }
  }
  return false;
}

}  // namespace

struct ScenePacketBuildAccessV1 final {
  static ScenePacketHeaderV1& header(ScenePacketV1& packet) noexcept {
    return packet.header_;
  }
  static auto& records(ScenePacketV1& packet) noexcept {
    return packet.records_;
  }
};

const ScenePacketHeaderV1& ScenePacketV1::header() const noexcept {
  return header_;
}

std::span<const ScenePacketRecordV1> ScenePacketV1::records() const noexcept {
  return {records_.data(), header_.record_count};
}

ScenePacketBuildResultV1 build_scene_packet_v1(
    const scene3d::Scene3dFrameV1& frame, scene3d::ResolutionTier tier,
    const scene3d::Camera3d& camera) noexcept {
  const scene3d::Resolution resolution = scene3d::resolution_for(tier);
  if (resolution.width == 0 || resolution.height == 0) {
    return {ScenePacketErrorV1::InvalidTier, {}};
  }
  if (!camera_valid(camera)) return {ScenePacketErrorV1::InvalidCamera, {}};
  if (frame.source_generation == 0 || frame.canonical_state_hash == 0 ||
      frame.projection_hash == 0) {
    return {ScenePacketErrorV1::InvalidFrame, {}};
  }
  if (frame.segment_count > projection::kMaximumProjectionSegments ||
      frame.actor_count > projection::kMaximumProjectionActors ||
      frame.cue_count > projection::kMaximumProjectionCues ||
      frame.portal_preview_count > projection::kMaximumPortalPreviews) {
    return {ScenePacketErrorV1::CapacityExceeded, {}};
  }
  const std::size_t count = frame.segment_count + frame.actor_count +
                            frame.cue_count + frame.portal_preview_count;
  if (count > kMaximumScenePacketRecordsV1) {
    return {ScenePacketErrorV1::CapacityExceeded, {}};
  }

  std::shared_ptr<ScenePacketV1> packet{};
  try {
    packet = std::make_shared<ScenePacketV1>();
  } catch (const std::bad_alloc&) {
    return {ScenePacketErrorV1::AllocationFailed, {}};
  }
  auto& header = ScenePacketBuildAccessV1::header(*packet);
  auto& records = ScenePacketBuildAccessV1::records(*packet);
  header.source_generation = frame.source_generation;
  header.simulation_tick = frame.simulation_tick;
  header.canonical_state_hash = frame.canonical_state_hash;
  header.projection_hash = frame.projection_hash;
  header.camera_id = frame.selected_frame.camera_id;
  header.camera_revision = frame.selected_frame.camera_revision;
  header.width = resolution.width;
  header.height = resolution.height;
  header.record_count = static_cast<std::uint32_t>(count);
  header.accessibility_mode =
      tier == scene3d::ResolutionTier::Accessibility ? 1U : 0U;

  std::size_t cursor{};
  const auto append = [&](ScenePacketRecordV1 record) {
    if (record.stable_id == 0) return ScenePacketErrorV1::MissingIdentity;
    if (duplicate_identity(std::span(records.data(), cursor), record)) {
      return ScenePacketErrorV1::DuplicateIdentity;
    }
    records[cursor++] = record;
    return ScenePacketErrorV1::None;
  };
  const bool accessibility = header.accessibility_mode != 0;
  for (std::size_t index = 0; index < frame.segment_count; ++index) {
    const auto& value = frame.segments[index];
    const auto descriptor =
        scene3d::visual_grammar::segment_descriptor_v1(value);
    const ScenePacketErrorV1 error = append(make_record(
        value.segment_id, descriptor, project(value.endpoint_a, camera, resolution),
        project(value.endpoint_b, camera, resolution), accessibility));
    if (error != ScenePacketErrorV1::None) return {error, {}};
  }
  for (std::size_t index = 0; index < frame.actor_count; ++index) {
    const auto& value = frame.actors[index];
    const Pixel point = project(value.position, camera, resolution);
    const ScenePacketErrorV1 error = append(make_record(
        value.actor_id, scene3d::visual_grammar::actor_descriptor_v1(value), point,
        point, accessibility));
    if (error != ScenePacketErrorV1::None) return {error, {}};
  }
  for (std::size_t index = 0; index < frame.cue_count; ++index) {
    const auto& value = frame.cues[index];
    const Pixel point = project(value.position, camera, resolution);
    const ScenePacketErrorV1 error = append(make_record(
        value.cue_id, scene3d::visual_grammar::cue_descriptor_v1(value), point,
        point, accessibility));
    if (error != ScenePacketErrorV1::None) return {error, {}};
  }
  for (std::size_t index = 0; index < frame.portal_preview_count; ++index) {
    const auto& value = frame.portal_previews[index];
    const Pixel point = project(value.source, camera, resolution);
    const ScenePacketErrorV1 error = append(make_record(
        value.preview_id, scene3d::visual_grammar::portal_descriptor_v1(value),
        point, point, accessibility));
    if (error != ScenePacketErrorV1::None) return {error, {}};
  }

  header.packet_hash = packet_hash(header, packet->records());
  std::shared_ptr<const ScenePacketV1> immutable = packet;
  return {ScenePacketErrorV1::None, std::move(immutable)};
}

}  // namespace latticewake::render::core
