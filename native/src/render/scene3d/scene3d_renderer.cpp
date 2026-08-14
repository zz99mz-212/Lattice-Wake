#include "render/scene3d/scene3d_renderer.hpp"
#include "render/scene3d/scene3d_visual_grammar_v1.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

namespace latticewake::render::scene3d {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint32_t kDepthClear = UINT32_MAX;
constexpr std::uint8_t kSegment = 0;
constexpr std::uint8_t kActor = 1;
constexpr std::uint8_t kCue = 2;
constexpr std::uint8_t kPortal = 3;

struct Pixel final { std::int32_t x{}; std::int32_t y{}; std::uint32_t depth{}; };
struct Rgba final { std::uint8_t r{}; std::uint8_t g{}; std::uint8_t b{}; std::uint8_t a{255}; };

[[nodiscard]] bool valid_counts(const projection::ProjectionPayloadV1& value) noexcept {
  return value.version == projection::kProjectionFrameVersionV1 &&
         value.structure_size == sizeof(projection::ProjectionPayloadV1) &&
         value.segment_count <= projection::kMaximumProjectionSegments &&
         value.actor_count <= projection::kMaximumProjectionActors &&
         value.cue_count <= projection::kMaximumProjectionCues &&
         value.portal_preview_count <= projection::kMaximumPortalPreviews;
}

[[nodiscard]] bool camera_valid(const Camera3d& value) noexcept {
  return value.field_of_view_degrees >= 55 && value.field_of_view_degrees <= 90 &&
         value.near_plane_units >= 1 && value.near_plane_units <= 8 &&
         value.far_plane_units >= 16 && value.far_plane_units <= 256 &&
         value.far_plane_units > value.near_plane_units &&
         value.orthographic_span_units >= 16 && value.orthographic_span_units <= 96;
}

[[nodiscard]] bool target_valid(const Scene3dTarget& target, Resolution expected) noexcept {
  if (target.width != expected.width || target.height != expected.height ||
      target.rgba == nullptr || target.staging_rgba == nullptr || target.depth == nullptr ||
      target.staging_depth == nullptr) return false;
  const std::size_t pixel_count = static_cast<std::size_t>(expected.width) * expected.height;
  const std::size_t min_stride = static_cast<std::size_t>(expected.width) * 4U;
  if (target.rgba_row_stride < min_stride || target.staging_rgba_row_stride < min_stride ||
      target.depth_count < pixel_count || target.staging_depth_count < pixel_count) return false;
  const std::size_t target_bytes = (static_cast<std::size_t>(expected.height) - 1U) *
                                       target.rgba_row_stride + min_stride;
  const std::size_t stage_bytes = (static_cast<std::size_t>(expected.height) - 1U) *
                                      target.staging_rgba_row_stride + min_stride;
  return target.rgba_bytes >= target_bytes && target.staging_rgba_bytes >= stage_bytes;
}

[[nodiscard]] double scalar(const projection::ProjectedScalarV1& value) noexcept {
  constexpr double kFraction = 1.0 / 18446744073709551616.0;
  return static_cast<double>(value.whole) +
         static_cast<double>(value.fraction_sign) * static_cast<double>(value.fraction_units) * kFraction;
}

[[nodiscard]] Pixel project(const projection::ProjectedPointV1& point,
                            const Camera3d& camera, Resolution size) noexcept {
  const double x = scalar(point.visible[0]);
  const double y = scalar(point.visible[1]);
  const double z = scalar(point.visible[2]);
  double view_x = x;
  double view_y = y;
  double view_z = z;
  if (camera.view == CameraView::IsometricComfort) {
    // Fixed 30-degree-like oblique basis; no roll or free camera values.
    view_x = x - z * 0.5;
    view_y = y - z * 0.25;
    view_z = z + x * 0.125 + y * 0.125;
  }
  const double center_x = static_cast<double>(size.width) * 0.5;
  const double center_y = static_cast<double>(size.height) * 0.5;
  const double span = static_cast<double>(camera.orthographic_span_units);
  double scale = static_cast<double>(std::min(size.width, size.height)) / span;
  double distance = 32.0;
  if (camera.projection == CameraProjection::Perspective) {
    distance = 32.0 + view_z;
    if (distance <= static_cast<double>(camera.near_plane_units) ||
        distance >= static_cast<double>(camera.far_plane_units)) {
      return {0, 0, kDepthClear};
    }
    scale *= 32.0 / distance;
  } else {
    const double depth_basis = view_z + 32.0;
    if (depth_basis < -32.0 || depth_basis > 224.0) return {0, 0, kDepthClear};
    distance = depth_basis + 64.0;
  }
  const auto sx = static_cast<std::int32_t>(center_x + view_x * scale);
  const auto sy = static_cast<std::int32_t>(center_y - view_y * scale);
  const auto depth = static_cast<std::uint32_t>(
      std::clamp(distance * 65536.0, 1.0, static_cast<double>(UINT32_MAX - 1U)));
  return {sx, sy, depth};
}

[[nodiscard]] constexpr Rgba rgba(
    visual_grammar::RgbaV1 value) noexcept {
  return {value.r, value.g, value.b, value.a};
}

[[nodiscard]] bool pattern_sample(visual_grammar::PatternV1 pattern,
                                  std::int32_t x, std::int32_t y) noexcept {
  using visual_grammar::PatternV1;
  const auto absolute = [](std::int32_t value) noexcept {
    return value < 0 ? -value : value;
  };
  switch (pattern) {
    case PatternV1::RuinGrain:
      return ((x * 3 + y * 5) & 3) != 0;
    case PatternV1::BeaconChevron:
      return ((absolute(x - y) / 2) & 1) == 0;
    case PatternV1::ShardHatch:
      return ((x + y) & 3) < 2;
    case PatternV1::SurveyGrid:
      return (x & 2) == 0 || (y & 2) == 0;
    case PatternV1::DotMatrix:
      return (absolute(x) % 3) == 0 && (absolute(y) % 3) == 0;
    case PatternV1::LetterBars:
      return (y & 1) == 0 || (x & 3) == 0;
    case PatternV1::SoundRings:
      return ((absolute(x) + absolute(y)) & 2) == 0;
    case PatternV1::HazardStripes:
      return ((x + y) & 3) < 2;
    case PatternV1::ThresholdLattice:
      return (x & 3) == 0 || (y & 3) == 0 || ((x - y) & 7) == 0;
  }
  return true;
}

void shade(const Scene3dTarget& target, Resolution size, std::int32_t x, std::int32_t y,
           std::uint32_t depth, Rgba color, bool patterns,
           visual_grammar::PatternV1 pattern, Scene3dStats& stats) noexcept {
  if (x < 0 || y < 0 || x >= static_cast<std::int32_t>(size.width) ||
      y >= static_cast<std::int32_t>(size.height)) return;
  const std::size_t pixel = static_cast<std::size_t>(y) * size.width + static_cast<std::size_t>(x);
  if (depth > target.staging_depth[pixel] ||
      (patterns && !pattern_sample(pattern, x, y))) return;
  target.staging_depth[pixel] = depth;
  auto* destination = target.staging_rgba + static_cast<std::size_t>(y) * target.staging_rgba_row_stride +
                      static_cast<std::size_t>(x) * 4U;
  destination[0] = color.r; destination[1] = color.g; destination[2] = color.b; destination[3] = color.a;
  ++stats.shaded_fragments;
}

void disc(const Scene3dTarget& target, Resolution size, Pixel point, std::int32_t radius,
          Rgba color, bool patterns, visual_grammar::PatternV1 pattern,
          Scene3dStats& stats) noexcept {
  const std::int32_t r2 = radius * radius;
  for (std::int32_t dy = -radius; dy <= radius; ++dy)
    for (std::int32_t dx = -radius; dx <= radius; ++dx)
      if (dx * dx + dy * dy <= r2) shade(target, size, point.x + dx, point.y + dy, point.depth,
                                          color, patterns, pattern, stats);
}

void diamond(const Scene3dTarget& target, Resolution size, Pixel point, std::int32_t radius,
             Rgba color, bool patterns, visual_grammar::PatternV1 pattern,
             Scene3dStats& stats) noexcept {
  for (std::int32_t dy = -radius; dy <= radius; ++dy)
    for (std::int32_t dx = -radius; dx <= radius; ++dx)
      if (std::abs(dx) + std::abs(dy) <= radius) shade(target, size, point.x + dx, point.y + dy,
                                                        point.depth, color, patterns, pattern, stats);
}

void line(const Scene3dTarget& target, Resolution size, Pixel a, Pixel b, Rgba color,
          bool patterns, visual_grammar::PatternV1 pattern,
          Scene3dStats& stats) noexcept {
  const std::int32_t dx = std::abs(b.x - a.x), sx = a.x < b.x ? 1 : -1;
  const std::int32_t dy = -std::abs(b.y - a.y), sy = a.y < b.y ? 1 : -1;
  std::int32_t error = dx + dy, x = a.x, y = a.y;
  const std::uint32_t steps = static_cast<std::uint32_t>(std::max(dx, -dy) + 1);
  const std::int64_t depth_delta = static_cast<std::int64_t>(b.depth) -
                                   static_cast<std::int64_t>(a.depth);
  for (std::uint32_t step = 0; step < steps; ++step) {
    const std::int64_t interpolated = static_cast<std::int64_t>(a.depth) +
        (depth_delta * static_cast<std::int64_t>(step)) /
            static_cast<std::int64_t>(std::max<std::uint32_t>(1, steps - 1));
    const std::uint32_t depth = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
        interpolated, 1, static_cast<std::int64_t>(UINT32_MAX - 1U)));
    shade(target, size, x, y, depth, color, patterns, pattern, stats);
    if (x == b.x && y == b.y) break;
    const std::int32_t twice = 2 * error;
    if (twice >= dy) { error += dy; x += sx; }
    if (twice <= dx) { error += dx; y += sy; }
  }
}

void outlined_square(const Scene3dTarget& target, Resolution size, Pixel point,
                     std::int32_t radius, Rgba color, bool patterns,
                     visual_grammar::PatternV1 pattern,
                     Scene3dStats& stats) noexcept {
  for (std::int32_t offset = -radius; offset <= radius; ++offset) {
    shade(target, size, point.x + offset, point.y - radius, point.depth,
          color, patterns, pattern, stats);
    shade(target, size, point.x + offset, point.y + radius, point.depth,
          color, patterns, pattern, stats);
    shade(target, size, point.x - radius, point.y + offset, point.depth,
          color, patterns, pattern, stats);
    shade(target, size, point.x + radius, point.y + offset, point.depth,
          color, patterns, pattern, stats);
  }
}

void glyph(const Scene3dTarget& target, Resolution size, Pixel point,
           const visual_grammar::VisualDescriptorV1& descriptor, bool patterns,
           bool reduced, Scene3dStats& stats) noexcept {
  using visual_grammar::SilhouetteV1;
  const std::int32_t radius = std::max<std::int32_t>(
      2, static_cast<std::int32_t>(descriptor.radius_units) - (reduced ? 1 : 0));
  const std::int32_t accent_radius = std::max<std::int32_t>(
      1, static_cast<std::int32_t>(descriptor.accent_radius_units));
  const Rgba base = rgba(descriptor.base);
  const Rgba accent = rgba(descriptor.accent);
  const auto pattern = descriptor.pattern;
  const auto point_at = [point](std::int32_t x, std::int32_t y,
                                std::uint32_t bias = 0U) noexcept {
    return Pixel{point.x + x, point.y + y,
                 point.depth > bias ? point.depth - bias : point.depth};
  };
  switch (descriptor.silhouette) {
    case SilhouetteV1::WayfarerBeacon:
      diamond(target, size, point, radius, base, patterns, pattern, stats);
      line(target, size, point_at(-radius, 0), point_at(0, -radius - 2), accent,
           patterns, pattern, stats);
      line(target, size, point_at(0, -radius - 2), point_at(radius, 0), accent,
           patterns, pattern, stats);
      disc(target, size, point_at(0, -radius - 2, 1U), accent_radius, accent,
           patterns, pattern, stats);
      break;
    case SilhouetteV1::EchoShard:
      diamond(target, size, point, radius, base, patterns, pattern, stats);
      line(target, size, point_at(-radius, radius), point_at(radius, -radius),
           accent, patterns, pattern, stats);
      diamond(target, size, point_at(radius + 2, -radius - 1, 1U), accent_radius,
              accent, patterns, pattern, stats);
      break;
    case SilhouetteV1::UnclassifiedActor:
      outlined_square(target, size, point, radius, base, patterns, pattern, stats);
      disc(target, size, point_at(0, 0, 1U), accent_radius, accent, patterns,
           pattern, stats);
      break;
    case SilhouetteV1::PatternCue:
      for (std::int32_t y = -1; y <= 1; ++y)
        for (std::int32_t x = -1; x <= 1; ++x)
          disc(target, size, point_at(x * 3, y * 3), 1, base, patterns, pattern,
               stats);
      break;
    case SilhouetteV1::TextCue:
      for (std::int32_t bar = -1; bar <= 1; ++bar)
        line(target, size, point_at(-radius, bar * 2), point_at(radius, bar * 2),
             base, patterns, pattern, stats);
      break;
    case SilhouetteV1::AudioCue:
      outlined_square(target, size, point, radius, base, patterns, pattern, stats);
      outlined_square(target, size, point, std::max<std::int32_t>(1, radius - 2),
                      accent, patterns, pattern, stats);
      break;
    case SilhouetteV1::GeneralCue:
      diamond(target, size, point, radius, base, patterns, pattern, stats);
      line(target, size, point_at(-radius, -radius), point_at(radius, radius),
           accent, patterns, pattern, stats);
      break;
    case SilhouetteV1::PortalThreshold:
      outlined_square(target, size, point, radius, base, patterns, pattern, stats);
      diamond(target, size, point, std::max<std::int32_t>(1, radius - 3), accent,
              patterns, pattern, stats);
      line(target, size, point_at(-radius, 0), point_at(radius, 0), accent,
           patterns, pattern, stats);
      line(target, size, point_at(0, -radius), point_at(0, radius), accent,
           patterns, pattern, stats);
      break;
    case SilhouetteV1::SurveyedRuinBeam:
      // Segments are drawn by the endpoint-aware path below.
      break;
  }
}

void sift(std::array<Scene3dSortItem, kMaximumSceneRecords>& items,
          std::size_t root, std::size_t count) noexcept {
  while (true) {
    std::size_t child = root * 2U + 1U;
    if (child >= count) return;
    if (child + 1U < count && items[child].depth < items[child + 1U].depth) ++child;
    if (items[root].depth >= items[child].depth) return;
    std::swap(items[root], items[child]); root = child;
  }
}

void depth_sort(std::array<Scene3dSortItem, kMaximumSceneRecords>& items,
                std::size_t count) noexcept {
  for (std::size_t root = count / 2U; root > 0; --root) sift(items, root - 1U, count);
  for (std::size_t end = count; end > 1; --end) { std::swap(items[0], items[end - 1U]); sift(items, 0, end - 1U); }
}

[[nodiscard]] std::uint64_t hash_rows(const Scene3dTarget& target, Resolution size) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (std::uint32_t y = 0; y < size.height; ++y) {
    const auto* row = target.staging_rgba + static_cast<std::size_t>(y) * target.staging_rgba_row_stride;
    for (std::size_t byte = 0; byte < static_cast<std::size_t>(size.width) * 4U; ++byte) {
      hash ^= row[byte]; hash *= kFnvPrime;
    }
  }
  return hash;
}

} // namespace

Scene3dError copy_projection_payload_v1(const projection::ProjectionPayloadV1& source,
                                        Scene3dFrameV1& destination) noexcept {
  if (!valid_counts(source)) return Scene3dError::InvalidFrame;
  Scene3dFrameV1 candidate{};
  candidate.source_generation = source.source_generation;
  candidate.simulation_tick = source.simulation_tick;
  candidate.canonical_state_hash = source.canonical_state_hash;
  candidate.projection_hash = source.projection_hash;
  candidate.selected_frame = source.selected_frame;
  candidate.segment_count = source.segment_count;
  candidate.actor_count = source.actor_count;
  candidate.cue_count = source.cue_count;
  candidate.portal_preview_count = source.portal_preview_count;
  std::copy_n(source.segments.begin(), candidate.segment_count, candidate.segments.begin());
  std::copy_n(source.actors.begin(), candidate.actor_count, candidate.actors.begin());
  std::copy_n(source.cues.begin(), candidate.cue_count, candidate.cues.begin());
  std::copy_n(source.portal_previews.begin(), candidate.portal_preview_count, candidate.portal_previews.begin());
  destination = candidate;
  return Scene3dError::None;
}

Scene3dError snapshot_projection_frame_v1(const projection::ProjectionFrameV1& source,
                                          std::uint64_t expected_generation,
                                          Scene3dFrameV1& destination) noexcept {
  const projection::ProjectionPayloadV1* payload = nullptr;
  if (projection::acquire_projection_frame_v1(source, expected_generation, payload) !=
          projection::ProjectionStatusV1::Valid || payload == nullptr) return Scene3dError::FrameUnavailable;
  return copy_projection_payload_v1(*payload, destination);
}

Scene3dReceipt CpuScene3dRenderer::render(const Scene3dFrameV1& frame, ResolutionTier tier,
                                          const Camera3d& camera, const Scene3dTarget& target,
                                          CancellationView cancellation) noexcept {
  Scene3dReceipt result{};
  const Resolution resolution = resolution_for(tier);
  if (resolution.width == 0 || resolution.height == 0) { result.error = Scene3dError::InvalidTier; return result; }
  if (!camera_valid(camera)) { result.error = Scene3dError::InvalidCamera; return result; }
  if (!target_valid(target, resolution)) { result.error = Scene3dError::TargetMismatch; return result; }
  if (frame.segment_count > projection::kMaximumProjectionSegments ||
      frame.actor_count > projection::kMaximumProjectionActors || frame.cue_count > projection::kMaximumProjectionCues ||
      frame.portal_preview_count > projection::kMaximumPortalPreviews) { result.error = Scene3dError::InvalidFrame; return result; }
  const std::size_t pixels = static_cast<std::size_t>(resolution.width) * resolution.height;
  std::fill_n(target.staging_depth, pixels, kDepthClear);
  for (std::uint32_t y = 0; y < resolution.height; ++y) {
    auto* row = target.staging_rgba + static_cast<std::size_t>(y) * target.staging_rgba_row_stride;
    for (std::uint32_t x = 0; x < resolution.width; ++x) {
      const bool grid = ((x / 16U) + (y / 16U)) % 2U == 0U;
      row[x * 4U] = grid ? 10 : 16; row[x * 4U + 1U] = grid ? 16 : 22;
      row[x * 4U + 2U] = grid ? 27 : 34; row[x * 4U + 3U] = 255;
    }
  }
  const bool patterns = tier == ResolutionTier::Accessibility;
  const bool reduced = tier == ResolutionTier::Performance || patterns;
  result.stats.reduced_fidelity = reduced; result.stats.accessibility_patterns = patterns;
  result.stats.visible_components_consumed = 3;
  std::size_t count = 0;
  const auto append = [&](std::uint32_t depth, std::uint16_t index, std::uint8_t kind) {
    if (depth != kDepthClear) items_[count++] = {.depth = depth, .index = index, .kind = kind};
    else ++result.stats.culled_records;
  };
  for (std::size_t i = 0; i < frame.segment_count; ++i) {
    const auto a = project(frame.segments[i].endpoint_a, camera, resolution);
    const auto b = project(frame.segments[i].endpoint_b, camera, resolution);
    append(a.depth == kDepthClear || b.depth == kDepthClear ? kDepthClear : a.depth,
           static_cast<std::uint16_t>(i), kSegment);
  }
  for (std::size_t i = 0; i < frame.actor_count; ++i) {
    append(project(frame.actors[i].position, camera, resolution).depth,
           static_cast<std::uint16_t>(i), kActor);
  }
  for (std::size_t i = 0; i < frame.cue_count; ++i) {
    append(project(frame.cues[i].position, camera, resolution).depth,
           static_cast<std::uint16_t>(i), kCue);
  }
  for (std::size_t i = 0; i < frame.portal_preview_count; ++i) {
    append(project(frame.portal_previews[i].source, camera, resolution).depth,
           static_cast<std::uint16_t>(i), kPortal);
  }
  result.stats.submitted_records = frame.segment_count + frame.actor_count + frame.cue_count + frame.portal_preview_count;
  depth_sort(items_, count);
  for (std::size_t item = 0; item < count; ++item) {
    if (cancellation.cancelled()) { result.error = Scene3dError::Cancelled; return result; }
    const Scene3dSortItem& entry = items_[item];
    if (entry.kind == kSegment) {
      const auto& record = frame.segments[entry.index];
      auto descriptor = visual_grammar::segment_descriptor_v1(record);
      if (patterns) descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      const Pixel a = project(record.endpoint_a, camera, resolution);
      const Pixel b = project(record.endpoint_b, camera, resolution);
      line(target, resolution, a, b, rgba(descriptor.base), patterns,
           descriptor.pattern, result.stats);
      if (!reduced) {
        line(target, resolution, {a.x, a.y - 1, a.depth},
             {b.x, b.y - 1, b.depth}, rgba(descriptor.accent), patterns,
             descriptor.pattern, result.stats);
      }
    } else if (entry.kind == kActor) {
      const auto& record = frame.actors[entry.index];
      auto descriptor = visual_grammar::actor_descriptor_v1(record);
      if (patterns) descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      glyph(target, resolution, project(record.position, camera, resolution),
            descriptor, patterns, reduced, result.stats);
    } else if (entry.kind == kCue) {
      const auto& record = frame.cues[entry.index];
      const Pixel point = project(record.position, camera, resolution);
      auto descriptor = visual_grammar::cue_descriptor_v1(record);
      if (patterns) descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      glyph(target, resolution, point, descriptor, patterns, reduced, result.stats);
      // Severity controls a finite, non-animated debris tell. It carries no
      // new game semantics and the accessibility tier retains the same cue
      // silhouette without temporal motion.
      const std::int32_t particles = reduced ? 0 : static_cast<std::int32_t>(
          std::min<std::uint32_t>(3U, record.severity_basis_points / 2500U));
      for (std::int32_t particle = 0; particle < particles; ++particle) {
        const std::uint32_t bias = static_cast<std::uint32_t>(particle) + 1U;
        disc(target, resolution,
             {point.x + particle * 4 - 4, point.y - particle * 3 - 3,
              point.depth > bias ? point.depth - bias : point.depth},
             1, rgba(descriptor.accent), patterns, descriptor.pattern,
             result.stats);
      }
    } else {
      const auto& record = frame.portal_previews[entry.index];
      auto descriptor = visual_grammar::portal_descriptor_v1(record);
      if (patterns) descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      glyph(target, resolution, project(record.source, camera, resolution),
            descriptor, patterns, reduced, result.stats);
    }
    ++result.stats.visible_records;
  }
  // Projected overlap is a visual observation only; no collision command,
  // response, or canonical-state mutation is possible in this module.
  for (std::size_t a = 0; a < frame.actor_count; ++a) for (std::size_t b = a + 1; b < frame.actor_count; ++b) { const Pixel pa = project(frame.actors[a].position, camera, resolution); const Pixel pb = project(frame.actors[b].position, camera, resolution); if (pa.depth != kDepthClear && pb.depth != kDepthClear && pa.x == pb.x && pa.y == pb.y) ++result.stats.projected_overlap_count; }
  result.stats.rgba_hash = hash_rows(target, resolution);
  if (cancellation.cancelled()) { result.error = Scene3dError::Cancelled; return result; }
  const std::size_t row_bytes = static_cast<std::size_t>(resolution.width) * 4U;
  for (std::uint32_t y = 0; y < resolution.height; ++y) std::memcpy(target.rgba + static_cast<std::size_t>(y) * target.rgba_row_stride, target.staging_rgba + static_cast<std::size_t>(y) * target.staging_rgba_row_stride, row_bytes);
  std::memcpy(target.depth, target.staging_depth, pixels * sizeof(std::uint32_t));
  return result;
}

} // namespace latticewake::render::scene3d
