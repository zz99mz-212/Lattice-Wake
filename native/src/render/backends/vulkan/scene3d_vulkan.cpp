#include "render/backends/vulkan/scene3d_vulkan.hpp"
#include "render/scene3d/scene3d_visual_grammar_v1.hpp"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstring>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <limits>
#include <new>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace latticewake::render::scene3d::vulkan {
namespace {

using Clock = std::chrono::steady_clock;
constexpr std::uint32_t kDepthClear = UINT32_MAX;
constexpr std::uint8_t kSegment = 0;
constexpr std::uint8_t kActor = 1;
constexpr std::uint8_t kCue = 2;
constexpr std::uint8_t kPortal = 3;
constexpr std::uint32_t kLine = 0;
constexpr std::uint32_t kDisc = 1;
constexpr std::uint32_t kDiamond = 2;
constexpr std::uint32_t kPortalBorder = 3;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

template <typename T>
[[nodiscard]] bool checked_add(T left, T right, T& result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (right > std::numeric_limits<T>::max() - left) return false;
  result = static_cast<T>(left + right);
  return true;
}

template <typename T>
[[nodiscard]] bool checked_multiply(T left, T right, T& result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (left != 0 && right > std::numeric_limits<T>::max() / left) return false;
  result = static_cast<T>(left * right);
  return true;
}

[[nodiscard]] std::uint64_t elapsed_ns(Clock::time_point start) noexcept {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start)
          .count());
}

[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (const std::uint8_t byte : bytes) {
    hash ^= byte;
    hash *= kFnvPrime;
  }
  return hash;
}

[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::byte> bytes) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (const std::byte byte : bytes) {
    hash ^= std::to_integer<std::uint8_t>(byte);
    hash *= kFnvPrime;
  }
  return hash;
}

template <typename T>
void hash_integer(std::uint64_t& hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  using Unsigned = std::make_unsigned_t<Raw>;
  // Promote the shift register while retaining Raw's encoded width.  Shifting
  // an uint8_t by eight is ill-formed/undefined even after the final byte and
  // is diagnosed by Clang; the widened register is safe for every admitted
  // integral type through uint64_t.
  std::uint64_t bits =
      static_cast<std::uint64_t>(static_cast<Unsigned>(value));
  for (std::size_t byte = 0; byte < sizeof(Raw); ++byte) {
    hash ^= static_cast<std::uint8_t>(bits & UINT64_C(0xff));
    hash *= kFnvPrime;
    bits >>= 8U;
  }
}

struct Pixel final {
  std::int32_t x{};
  std::int32_t y{};
  std::uint32_t depth{};
};

struct Rgba final {
  std::uint8_t r{};
  std::uint8_t g{};
  std::uint8_t b{};
  std::uint8_t a{255};
};

[[nodiscard]] double scalar(const projection::ProjectedScalarV1& value) noexcept {
  constexpr double kFraction = 1.0 / 18446744073709551616.0;
  return static_cast<double>(value.whole) +
         static_cast<double>(value.fraction_sign) *
             static_cast<double>(value.fraction_units) * kFraction;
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
    view_x = x - z * 0.5;
    view_y = y - z * 0.25;
    view_z = z + x * 0.125 + y * 0.125;
  }
  const double center_x = static_cast<double>(size.width) * 0.5;
  const double center_y = static_cast<double>(size.height) * 0.5;
  double scale = static_cast<double>(std::min(size.width, size.height)) /
                 static_cast<double>(camera.orthographic_span_units);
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
    if (depth_basis < -32.0 || depth_basis > 224.0) {
      return {0, 0, kDepthClear};
    }
    distance = depth_basis + 64.0;
  }
  return {
      static_cast<std::int32_t>(center_x + view_x * scale),
      static_cast<std::int32_t>(center_y - view_y * scale),
      static_cast<std::uint32_t>(std::clamp(
          distance * 65536.0, 1.0,
          static_cast<double>(std::numeric_limits<std::uint32_t>::max() - 1U)))};
}

[[nodiscard]] bool camera_valid(const Camera3d& value) noexcept {
  return value.field_of_view_degrees >= 55 &&
         value.field_of_view_degrees <= 90 && value.near_plane_units >= 1 &&
         value.near_plane_units <= 8 && value.far_plane_units >= 16 &&
         value.far_plane_units <= 256 &&
         value.far_plane_units > value.near_plane_units &&
         value.orthographic_span_units >= 16 &&
         value.orthographic_span_units <= 96 &&
         (value.projection == CameraProjection::Orthographic ||
          value.projection == CameraProjection::Perspective) &&
         (value.view == CameraView::ForwardComfort ||
          value.view == CameraView::IsometricComfort);
}

[[nodiscard]] bool same_camera(const Camera3d& left,
                               const Camera3d& right) noexcept {
  return left.projection == right.projection && left.view == right.view &&
         left.field_of_view_degrees == right.field_of_view_degrees &&
         left.near_plane_units == right.near_plane_units &&
         left.far_plane_units == right.far_plane_units &&
         left.orthographic_span_units == right.orthographic_span_units;
}

[[nodiscard]] bool ranges_overlap(const void* left, std::size_t left_size,
                                  const void* right,
                                  std::size_t right_size) noexcept {
  if (left_size == 0 || right_size == 0) return false;
  const auto left_start = reinterpret_cast<std::uintptr_t>(left);
  const auto right_start = reinterpret_cast<std::uintptr_t>(right);
  std::uintptr_t left_end{};
  std::uintptr_t right_end{};
  if (!checked_add(left_start, left_size, left_end) ||
      !checked_add(right_start, right_size, right_end)) {
    return true;
  }
  return left_start < right_end && right_start < left_end;
}

[[nodiscard]] bool target_valid(const Scene3dTarget& target,
                                Resolution expected) noexcept {
  if (target.width != expected.width || target.height != expected.height ||
      target.rgba == nullptr || target.staging_rgba == nullptr ||
      target.depth == nullptr || target.staging_depth == nullptr) {
    return false;
  }
  std::size_t pixel_count{};
  std::size_t row_bytes{};
  if (!checked_multiply(static_cast<std::size_t>(expected.width),
                        std::size_t{4}, row_bytes) ||
      !checked_multiply(static_cast<std::size_t>(expected.width),
                        static_cast<std::size_t>(expected.height),
                        pixel_count) ||
      target.rgba_row_stride < row_bytes ||
      target.staging_rgba_row_stride < row_bytes ||
      target.depth_count < pixel_count ||
      target.staging_depth_count < pixel_count) {
    return false;
  }
  std::size_t rgba_span{};
  std::size_t staging_span{};
  std::size_t preceding{};
  if (!checked_multiply(static_cast<std::size_t>(expected.height - 1U),
                        target.rgba_row_stride, preceding) ||
      !checked_add(preceding, row_bytes, rgba_span) ||
      !checked_multiply(static_cast<std::size_t>(expected.height - 1U),
                        target.staging_rgba_row_stride, preceding) ||
      !checked_add(preceding, row_bytes, staging_span) ||
      target.rgba_bytes < rgba_span ||
      target.staging_rgba_bytes < staging_span) {
    return false;
  }
  const std::size_t depth_bytes = pixel_count * sizeof(std::uint32_t);
  return !ranges_overlap(target.rgba, rgba_span, target.staging_rgba,
                         staging_span) &&
         !ranges_overlap(target.depth, depth_bytes, target.staging_depth,
                         depth_bytes) &&
         !ranges_overlap(target.rgba, rgba_span, target.depth, depth_bytes) &&
         !ranges_overlap(target.staging_rgba, staging_span,
                         target.staging_depth, depth_bytes);
}

[[nodiscard]] constexpr Rgba rgba(
    visual_grammar::RgbaV1 value) noexcept {
  return {value.r, value.g, value.b, value.a};
}

[[nodiscard]] std::uint32_t pack_rgba(Rgba color) noexcept {
  return static_cast<std::uint32_t>(color.r) |
         (static_cast<std::uint32_t>(color.g) << 8U) |
         (static_cast<std::uint32_t>(color.b) << 16U) |
         (static_cast<std::uint32_t>(color.a) << 24U);
}

struct alignas(4) ShaderPrimitiveRecord final {
  std::uint32_t kind{};
  std::uint32_t rgba{};
  std::uint32_t stable_id_lo{};
  std::uint32_t stable_id_hi{};
  std::uint32_t ax_lo{};
  std::uint32_t ax_hi{};
  std::uint32_t ay_lo{};
  std::uint32_t ay_hi{};
  std::uint32_t az_lo{};
  std::uint32_t az_hi{};
  std::uint32_t bx_lo{};
  std::uint32_t bx_hi{};
  std::uint32_t by_lo{};
  std::uint32_t by_hi{};
  std::uint32_t bz_lo{};
  std::uint32_t bz_hi{};
  std::int32_t radius{};
  std::int32_t screen_offset_x{};
  std::int32_t screen_offset_y{};
  std::uint32_t depth_bias{};
  std::int32_t screen_offset_b_x{};
  std::int32_t screen_offset_b_y{};
  std::uint32_t depth_bias_b{};
  std::uint32_t pattern{};
};

static_assert(sizeof(ShaderPrimitiveRecord) == 96);

void encode_double(double value, std::uint32_t& low,
                   std::uint32_t& high) noexcept {
  const std::uint64_t bits = std::bit_cast<std::uint64_t>(value);
  low = static_cast<std::uint32_t>(bits);
  high = static_cast<std::uint32_t>(bits >> 32U);
}

void encode_point(const projection::ProjectedPointV1& point,
                  std::uint32_t& x_low, std::uint32_t& x_high,
                  std::uint32_t& y_low, std::uint32_t& y_high,
                  std::uint32_t& z_low, std::uint32_t& z_high) noexcept {
  encode_double(scalar(point.visible[0]), x_low, x_high);
  encode_double(scalar(point.visible[1]), y_low, y_high);
  encode_double(scalar(point.visible[2]), z_low, z_high);
}

[[nodiscard]] ShaderPrimitiveRecord primitive(
    std::uint32_t kind, std::uint64_t stable_id, Rgba color,
    const projection::ProjectedPointV1& a,
    const projection::ProjectedPointV1* b, std::int32_t radius,
    std::int32_t offset_x = 0, std::int32_t offset_y = 0,
    std::uint32_t depth_bias = 0, std::int32_t offset_b_x = 0,
    std::int32_t offset_b_y = 0, std::uint32_t depth_bias_b = 0,
    visual_grammar::PatternV1 pattern =
        visual_grammar::PatternV1::SurveyGrid) noexcept {
  ShaderPrimitiveRecord result{};
  result.kind = kind;
  result.rgba = pack_rgba(color);
  result.stable_id_lo = static_cast<std::uint32_t>(stable_id);
  result.stable_id_hi = static_cast<std::uint32_t>(stable_id >> 32U);
  encode_point(a, result.ax_lo, result.ax_hi, result.ay_lo, result.ay_hi,
               result.az_lo, result.az_hi);
  if (b != nullptr) {
    encode_point(*b, result.bx_lo, result.bx_hi, result.by_lo, result.by_hi,
                 result.bz_lo, result.bz_hi);
  }
  result.radius = radius;
  result.screen_offset_x = offset_x;
  result.screen_offset_y = offset_y;
  result.depth_bias = depth_bias;
  result.screen_offset_b_x = offset_b_x;
  result.screen_offset_b_y = offset_b_y;
  result.depth_bias_b = depth_bias_b;
  result.pattern = static_cast<std::uint32_t>(pattern);
  return result;
}

void sift(std::array<Scene3dSortItem, kMaximumSceneRecords>& items,
          std::size_t root, std::size_t count) noexcept {
  while (true) {
    std::size_t child = root * 2U + 1U;
    if (child >= count) return;
    if (child + 1U < count && items[child].depth < items[child + 1U].depth) {
      ++child;
    }
    if (items[root].depth >= items[child].depth) return;
    std::swap(items[root], items[child]);
    root = child;
  }
}

void depth_sort(std::array<Scene3dSortItem, kMaximumSceneRecords>& items,
                std::size_t count) noexcept {
  for (std::size_t root = count / 2U; root > 0; --root) {
    sift(items, root - 1U, count);
  }
  for (std::size_t end = count; end > 1; --end) {
    std::swap(items[0], items[end - 1U]);
    sift(items, 0, end - 1U);
  }
}

struct ValidatedInput final {
  Scene3dVulkanError error{Scene3dVulkanError::None};
  Scene3dStats stats{};
  Resolution resolution{};
  std::size_t pixel_count{};
  std::size_t row_bytes{};
  std::vector<ShaderPrimitiveRecord> primitives{};
};

[[nodiscard]] ValidatedInput build_input(
    const Scene3dFrameV1& frame, ResolutionTier tier, const Camera3d& camera,
    const Scene3dTarget& target, const Scene3dVulkanLimits& limits) {
  ValidatedInput result{};
  result.resolution = resolution_for(tier);
  if (result.resolution.width == 0 || result.resolution.height == 0 ||
      !camera_valid(camera) || !target_valid(target, result.resolution)) {
    result.error = Scene3dVulkanError::InvalidInput;
    return result;
  }
  if (frame.segment_count > projection::kMaximumProjectionSegments ||
      frame.actor_count > projection::kMaximumProjectionActors ||
      frame.cue_count > projection::kMaximumProjectionCues ||
      frame.portal_preview_count > projection::kMaximumPortalPreviews ||
      !checked_multiply(static_cast<std::size_t>(result.resolution.width),
                        static_cast<std::size_t>(result.resolution.height),
                        result.pixel_count) ||
      result.pixel_count > limits.max_pixels ||
      !checked_multiply(static_cast<std::size_t>(result.resolution.width),
                        std::size_t{4}, result.row_bytes)) {
    result.error = Scene3dVulkanError::ResourceLimit;
    return result;
  }
  try {
    result.primitives.reserve(std::min(limits.max_primitives,
                                       kMaximumScene3dGpuPrimitives));
  } catch (const std::bad_alloc&) {
    result.error = Scene3dVulkanError::AllocationFailed;
    return result;
  } catch (const std::length_error&) {
    result.error = Scene3dVulkanError::ResourceLimit;
    return result;
  }

  std::array<Scene3dSortItem, kMaximumSceneRecords> items{};
  std::size_t item_count{};
  const auto append_item = [&](std::uint32_t depth, std::uint16_t index,
                               std::uint8_t kind) {
    if (depth == kDepthClear) {
      ++result.stats.culled_records;
    } else {
      items[item_count++] = {.depth = depth, .index = index, .kind = kind};
    }
  };
  for (std::size_t index = 0; index < frame.segment_count; ++index) {
    const Pixel a = project(frame.segments[index].endpoint_a, camera,
                            result.resolution);
    const Pixel b = project(frame.segments[index].endpoint_b, camera,
                            result.resolution);
    append_item(a.depth == kDepthClear || b.depth == kDepthClear ? kDepthClear
                                                                 : a.depth,
                static_cast<std::uint16_t>(index), kSegment);
  }
  for (std::size_t index = 0; index < frame.actor_count; ++index) {
    append_item(project(frame.actors[index].position, camera, result.resolution)
                    .depth,
                static_cast<std::uint16_t>(index), kActor);
  }
  for (std::size_t index = 0; index < frame.cue_count; ++index) {
    append_item(project(frame.cues[index].position, camera, result.resolution)
                    .depth,
                static_cast<std::uint16_t>(index), kCue);
  }
  for (std::size_t index = 0; index < frame.portal_preview_count; ++index) {
    append_item(project(frame.portal_previews[index].source, camera,
                        result.resolution)
                    .depth,
                static_cast<std::uint16_t>(index), kPortal);
  }
  result.stats.submitted_records = frame.segment_count + frame.actor_count +
                                   frame.cue_count +
                                   frame.portal_preview_count;
  result.stats.reduced_fidelity =
      tier == ResolutionTier::Performance ||
      tier == ResolutionTier::Accessibility;
  result.stats.accessibility_patterns =
      tier == ResolutionTier::Accessibility;
  result.stats.visible_components_consumed = 3;
  depth_sort(items, item_count);

  const auto append_primitive = [&](ShaderPrimitiveRecord value) {
    if (result.primitives.size() >= limits.max_primitives) {
      result.error = Scene3dVulkanError::ResourceLimit;
      return false;
    }
    try {
      result.primitives.push_back(value);
    } catch (const std::bad_alloc&) {
      result.error = Scene3dVulkanError::AllocationFailed;
      return false;
    } catch (const std::length_error&) {
      result.error = Scene3dVulkanError::ResourceLimit;
      return false;
    }
    return true;
  };
  const bool patterns = result.stats.accessibility_patterns;
  const bool reduced = result.stats.reduced_fidelity;
  const auto append_line = [&](std::uint64_t stable_id, Rgba color,
                               visual_grammar::PatternV1 pattern,
                               const projection::ProjectedPointV1& a,
                               const projection::ProjectedPointV1& b,
                               std::int32_t ax, std::int32_t ay,
                               std::uint32_t a_bias, std::int32_t bx,
                               std::int32_t by, std::uint32_t b_bias) {
    return append_primitive(primitive(kLine, stable_id, color, a, &b, 0, ax,
                                      ay, a_bias, bx, by, b_bias, pattern));
  };
  const auto append_disc = [&](std::uint64_t stable_id, Rgba color,
                               visual_grammar::PatternV1 pattern,
                               const projection::ProjectedPointV1& point,
                               std::int32_t radius, std::int32_t x,
                               std::int32_t y, std::uint32_t bias) {
    return append_primitive(primitive(kDisc, stable_id, color, point, nullptr,
                                      radius, x, y, bias, 0, 0, 0, pattern));
  };
  const auto append_diamond = [&](std::uint64_t stable_id, Rgba color,
                                  visual_grammar::PatternV1 pattern,
                                  const projection::ProjectedPointV1& point,
                                  std::int32_t radius, std::int32_t x,
                                  std::int32_t y, std::uint32_t bias) {
    return append_primitive(primitive(kDiamond, stable_id, color, point,
                                      nullptr, radius, x, y, bias, 0, 0, 0,
                                      pattern));
  };
  const auto append_square = [&](std::uint64_t stable_id, Rgba color,
                                 visual_grammar::PatternV1 pattern,
                                 const projection::ProjectedPointV1& point,
                                 std::int32_t radius) {
    return append_primitive(primitive(kPortalBorder, stable_id, color, point,
                                      nullptr, radius, 0, 0, 0, 0, 0, 0,
                                      pattern));
  };
  const auto append_glyph = [&](std::uint64_t stable_id,
                                const projection::ProjectedPointV1& point,
                                const visual_grammar::VisualDescriptorV1& value) {
    using visual_grammar::SilhouetteV1;
    const std::int32_t radius = std::max<std::int32_t>(
        2, static_cast<std::int32_t>(value.radius_units) -
               (reduced ? 1 : 0));
    const std::int32_t accent_radius = std::max<std::int32_t>(
        1, static_cast<std::int32_t>(value.accent_radius_units));
    const Rgba base = rgba(value.base);
    const Rgba accent = rgba(value.accent);
    const auto pattern = value.pattern;
    switch (value.silhouette) {
      case SilhouetteV1::WayfarerBeacon:
        return append_diamond(stable_id, base, pattern, point, radius, 0, 0,
                              0) &&
               append_line(stable_id, accent, pattern, point, point, -radius,
                           0, 0, 0, -radius - 2, 0) &&
               append_line(stable_id, accent, pattern, point, point, 0,
                           -radius - 2, 0, radius, 0, 0) &&
               append_disc(stable_id, accent, pattern, point, accent_radius, 0,
                           -radius - 2, 1U);
      case SilhouetteV1::EchoShard:
        return append_diamond(stable_id, base, pattern, point, radius, 0, 0,
                              0) &&
               append_line(stable_id, accent, pattern, point, point, -radius,
                           radius, 0, radius, -radius, 0) &&
               append_diamond(stable_id, accent, pattern, point,
                              accent_radius, radius + 2, -radius - 1, 1U);
      case SilhouetteV1::UnclassifiedActor:
        return append_square(stable_id, base, pattern, point, radius) &&
               append_disc(stable_id, accent, pattern, point, accent_radius, 0,
                           0, 1U);
      case SilhouetteV1::PatternCue:
        for (std::int32_t y = -1; y <= 1; ++y) {
          for (std::int32_t x = -1; x <= 1; ++x) {
            if (!append_disc(stable_id, base, pattern, point, 1, x * 3, y * 3,
                             0)) {
              return false;
            }
          }
        }
        return true;
      case SilhouetteV1::TextCue:
        for (std::int32_t bar = -1; bar <= 1; ++bar) {
          if (!append_line(stable_id, base, pattern, point, point, -radius,
                           bar * 2, 0, radius, bar * 2, 0)) {
            return false;
          }
        }
        return true;
      case SilhouetteV1::AudioCue:
        return append_square(stable_id, base, pattern, point, radius) &&
               append_square(stable_id, accent, pattern, point,
                             std::max<std::int32_t>(1, radius - 2));
      case SilhouetteV1::GeneralCue:
        return append_diamond(stable_id, base, pattern, point, radius, 0, 0,
                              0) &&
               append_line(stable_id, accent, pattern, point, point, -radius,
                           -radius, 0, radius, radius, 0);
      case SilhouetteV1::PortalThreshold:
        return append_square(stable_id, base, pattern, point, radius) &&
               append_diamond(stable_id, accent, pattern, point,
                              std::max<std::int32_t>(1, radius - 3), 0, 0,
                              0) &&
               append_line(stable_id, accent, pattern, point, point, -radius,
                           0, 0, radius, 0, 0) &&
               append_line(stable_id, accent, pattern, point, point, 0,
                           -radius, 0, 0, radius, 0);
      case SilhouetteV1::SurveyedRuinBeam:
        return true;
    }
    return false;
  };
  for (std::size_t item = 0; item < item_count; ++item) {
    const Scene3dSortItem& entry = items[item];
    if (entry.kind == kSegment) {
      const auto& record = frame.segments[entry.index];
      auto descriptor = visual_grammar::segment_descriptor_v1(record);
      if (patterns) {
        descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      }
      if (!append_line(record.segment_id, rgba(descriptor.base),
                       descriptor.pattern, record.endpoint_a,
                       record.endpoint_b, 0, 0, 0, 0, 0, 0) ||
          (!reduced &&
           !append_line(record.segment_id, rgba(descriptor.accent),
                        descriptor.pattern, record.endpoint_a,
                        record.endpoint_b, 0, -1, 0, 0, -1, 0))) {
        return result;
      }
    } else if (entry.kind == kActor) {
      const auto& record = frame.actors[entry.index];
      auto descriptor = visual_grammar::actor_descriptor_v1(record);
      if (patterns) {
        descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      }
      if (!append_glyph(record.actor_id, record.position, descriptor)) {
        return result;
      }
    } else if (entry.kind == kCue) {
      const auto& record = frame.cues[entry.index];
      auto descriptor = visual_grammar::cue_descriptor_v1(record);
      if (patterns) {
        descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      }
      if (!append_glyph(record.cue_id, record.position, descriptor)) {
        return result;
      }
      const std::int32_t particles =
          reduced ? 0
                  : static_cast<std::int32_t>(std::min<std::uint32_t>(
                        3U, record.severity_basis_points / 2500U));
      for (std::int32_t particle = 0; particle < particles; ++particle) {
        const std::uint32_t bias = static_cast<std::uint32_t>(particle) + 1U;
        if (!append_disc(record.cue_id, rgba(descriptor.accent),
                         descriptor.pattern, record.position, 1,
                         particle * 4 - 4, -particle * 3 - 3, bias)) {
          return result;
        }
      }
    } else {
      const auto& record = frame.portal_previews[entry.index];
      auto descriptor = visual_grammar::portal_descriptor_v1(record);
      if (patterns) {
        descriptor = visual_grammar::high_contrast_descriptor_v1(descriptor);
      }
      if (!append_glyph(record.preview_id, record.source, descriptor)) {
        return result;
      }
    }
    ++result.stats.visible_records;
  }

  for (std::size_t left = 0; left < frame.actor_count; ++left) {
    for (std::size_t right = left + 1U; right < frame.actor_count; ++right) {
      const Pixel a = project(frame.actors[left].position, camera,
                              result.resolution);
      const Pixel b = project(frame.actors[right].position, camera,
                              result.resolution);
      if (a.depth != kDepthClear && b.depth != kDepthClear && a.x == b.x &&
          a.y == b.y) {
        ++result.stats.projected_overlap_count;
      }
    }
  }
  return result;
}

[[nodiscard]] Scene3dVulkanError map_vk_error(VkResult result) noexcept {
  if (result == VK_ERROR_DEVICE_LOST) return Scene3dVulkanError::DeviceLost;
  if (result == VK_ERROR_OUT_OF_HOST_MEMORY ||
      result == VK_ERROR_OUT_OF_DEVICE_MEMORY) {
    return Scene3dVulkanError::AllocationFailed;
  }
  return Scene3dVulkanError::SubmissionFailed;
}

// Vulkan is optional even when this candidate is compiled into the native
// runtime. The process must be able to reach the CPU fallback on machines
// without a loader, so every required entry point is resolved after dlopen.
struct VulkanDispatch final {
  void* library{};
  PFN_vkGetInstanceProcAddr get_instance_proc{};
  PFN_vkEnumerateInstanceVersion enumerate_instance_version{};
  PFN_vkCreateInstance create_instance{};
  PFN_vkDestroyInstance destroy_instance{};
  PFN_vkEnumeratePhysicalDevices enumerate_physical_devices{};
  PFN_vkGetPhysicalDeviceProperties get_physical_device_properties{};
  PFN_vkGetPhysicalDeviceProperties2 get_physical_device_properties2{};
  PFN_vkGetPhysicalDeviceFeatures2 get_physical_device_features2{};
  PFN_vkGetPhysicalDeviceQueueFamilyProperties get_queue_family_properties{};
  PFN_vkGetPhysicalDeviceMemoryProperties get_memory_properties{};
  PFN_vkCreateDevice create_device{};
  PFN_vkGetDeviceProcAddr get_device_proc{};
  PFN_vkDestroyDevice destroy_device{};
  PFN_vkGetDeviceQueue get_device_queue{};
  PFN_vkDeviceWaitIdle device_wait_idle{};
  PFN_vkCreateCommandPool create_command_pool{};
  PFN_vkDestroyCommandPool destroy_command_pool{};
  PFN_vkAllocateCommandBuffers allocate_command_buffers{};
  PFN_vkFreeCommandBuffers free_command_buffers{};
  PFN_vkBeginCommandBuffer begin_command_buffer{};
  PFN_vkEndCommandBuffer end_command_buffer{};
  PFN_vkCreateBuffer create_buffer{};
  PFN_vkDestroyBuffer destroy_buffer{};
  PFN_vkGetBufferMemoryRequirements get_buffer_requirements{};
  PFN_vkAllocateMemory allocate_memory{};
  PFN_vkFreeMemory free_memory{};
  PFN_vkBindBufferMemory bind_buffer_memory{};
  PFN_vkMapMemory map_memory{};
  PFN_vkUnmapMemory unmap_memory{};
  PFN_vkCreateDescriptorSetLayout create_descriptor_set_layout{};
  PFN_vkDestroyDescriptorSetLayout destroy_descriptor_set_layout{};
  PFN_vkCreatePipelineLayout create_pipeline_layout{};
  PFN_vkDestroyPipelineLayout destroy_pipeline_layout{};
  PFN_vkCreateShaderModule create_shader_module{};
  PFN_vkDestroyShaderModule destroy_shader_module{};
  PFN_vkCreateComputePipelines create_compute_pipelines{};
  PFN_vkDestroyPipeline destroy_pipeline{};
  PFN_vkCreateDescriptorPool create_descriptor_pool{};
  PFN_vkDestroyDescriptorPool destroy_descriptor_pool{};
  PFN_vkAllocateDescriptorSets allocate_descriptor_sets{};
  PFN_vkUpdateDescriptorSets update_descriptor_sets{};
  PFN_vkCreateFence create_fence{};
  PFN_vkDestroyFence destroy_fence{};
  PFN_vkWaitForFences wait_for_fences{};
  PFN_vkQueueSubmit queue_submit{};
  PFN_vkCmdFillBuffer cmd_fill_buffer{};
  PFN_vkCmdPipelineBarrier cmd_pipeline_barrier{};
  PFN_vkCmdBindPipeline cmd_bind_pipeline{};
  PFN_vkCmdBindDescriptorSets cmd_bind_descriptor_sets{};
  PFN_vkCmdPushConstants cmd_push_constants{};
  PFN_vkCmdDispatch cmd_dispatch{};

  template <typename Function>
  [[nodiscard]] bool load_global(Function& target,
                                 const char* name) noexcept {
    target =
        reinterpret_cast<Function>(get_instance_proc(VK_NULL_HANDLE, name));
    return target != nullptr;
  }

  template <typename Function>
  [[nodiscard]] bool load_instance(Function& target, VkInstance instance,
                                   const char* name) noexcept {
    target = reinterpret_cast<Function>(get_instance_proc(instance, name));
    return target != nullptr;
  }

  template <typename Function>
  [[nodiscard]] bool load_device(Function& target, VkDevice device,
                                 const char* name) noexcept {
    target = reinterpret_cast<Function>(get_device_proc(device, name));
    return target != nullptr;
  }

  [[nodiscard]] bool open(const char* library_name) noexcept {
    if (library_name == nullptr || library_name[0] == '\0') return false;
#if defined(_WIN32)
    const HMODULE module = LoadLibraryA(library_name);
    library = reinterpret_cast<void*>(module);
    if (module == nullptr) return false;
    get_instance_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        GetProcAddress(module, "vkGetInstanceProcAddr"));
#else
    library = dlopen(library_name, RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr) return false;
    get_instance_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        dlsym(library, "vkGetInstanceProcAddr"));
#endif
    return get_instance_proc != nullptr &&
           load_global(enumerate_instance_version,
                       "vkEnumerateInstanceVersion") &&
           load_global(create_instance, "vkCreateInstance");
  }

  [[nodiscard]] bool load_instance_functions(VkInstance instance) noexcept {
    return load_instance(destroy_instance, instance, "vkDestroyInstance") &&
           load_instance(enumerate_physical_devices, instance,
                         "vkEnumeratePhysicalDevices") &&
           load_instance(get_physical_device_properties, instance,
                         "vkGetPhysicalDeviceProperties") &&
           load_instance(get_physical_device_properties2, instance,
                         "vkGetPhysicalDeviceProperties2") &&
           load_instance(get_physical_device_features2, instance,
                         "vkGetPhysicalDeviceFeatures2") &&
           load_instance(get_queue_family_properties, instance,
                         "vkGetPhysicalDeviceQueueFamilyProperties") &&
           load_instance(get_memory_properties, instance,
                         "vkGetPhysicalDeviceMemoryProperties") &&
           load_instance(create_device, instance, "vkCreateDevice") &&
           load_instance(get_device_proc, instance, "vkGetDeviceProcAddr");
  }

  [[nodiscard]] bool load_device_functions(VkDevice device) noexcept {
#define LW_SCENE3D_LOAD_DEVICE(member, name) load_device(member, device, name)
    return LW_SCENE3D_LOAD_DEVICE(destroy_device, "vkDestroyDevice") &&
           LW_SCENE3D_LOAD_DEVICE(get_device_queue, "vkGetDeviceQueue") &&
           LW_SCENE3D_LOAD_DEVICE(device_wait_idle, "vkDeviceWaitIdle") &&
           LW_SCENE3D_LOAD_DEVICE(create_command_pool,
                                  "vkCreateCommandPool") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_command_pool,
                                  "vkDestroyCommandPool") &&
           LW_SCENE3D_LOAD_DEVICE(allocate_command_buffers,
                                  "vkAllocateCommandBuffers") &&
           LW_SCENE3D_LOAD_DEVICE(free_command_buffers,
                                  "vkFreeCommandBuffers") &&
           LW_SCENE3D_LOAD_DEVICE(begin_command_buffer,
                                  "vkBeginCommandBuffer") &&
           LW_SCENE3D_LOAD_DEVICE(end_command_buffer,
                                  "vkEndCommandBuffer") &&
           LW_SCENE3D_LOAD_DEVICE(create_buffer, "vkCreateBuffer") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_buffer, "vkDestroyBuffer") &&
           LW_SCENE3D_LOAD_DEVICE(get_buffer_requirements,
                                  "vkGetBufferMemoryRequirements") &&
           LW_SCENE3D_LOAD_DEVICE(allocate_memory, "vkAllocateMemory") &&
           LW_SCENE3D_LOAD_DEVICE(free_memory, "vkFreeMemory") &&
           LW_SCENE3D_LOAD_DEVICE(bind_buffer_memory,
                                  "vkBindBufferMemory") &&
           LW_SCENE3D_LOAD_DEVICE(map_memory, "vkMapMemory") &&
           LW_SCENE3D_LOAD_DEVICE(unmap_memory, "vkUnmapMemory") &&
           LW_SCENE3D_LOAD_DEVICE(create_descriptor_set_layout,
                                  "vkCreateDescriptorSetLayout") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_descriptor_set_layout,
                                  "vkDestroyDescriptorSetLayout") &&
           LW_SCENE3D_LOAD_DEVICE(create_pipeline_layout,
                                  "vkCreatePipelineLayout") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_pipeline_layout,
                                  "vkDestroyPipelineLayout") &&
           LW_SCENE3D_LOAD_DEVICE(create_shader_module,
                                  "vkCreateShaderModule") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_shader_module,
                                  "vkDestroyShaderModule") &&
           LW_SCENE3D_LOAD_DEVICE(create_compute_pipelines,
                                  "vkCreateComputePipelines") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_pipeline, "vkDestroyPipeline") &&
           LW_SCENE3D_LOAD_DEVICE(create_descriptor_pool,
                                  "vkCreateDescriptorPool") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_descriptor_pool,
                                  "vkDestroyDescriptorPool") &&
           LW_SCENE3D_LOAD_DEVICE(allocate_descriptor_sets,
                                  "vkAllocateDescriptorSets") &&
           LW_SCENE3D_LOAD_DEVICE(update_descriptor_sets,
                                  "vkUpdateDescriptorSets") &&
           LW_SCENE3D_LOAD_DEVICE(create_fence, "vkCreateFence") &&
           LW_SCENE3D_LOAD_DEVICE(destroy_fence, "vkDestroyFence") &&
           LW_SCENE3D_LOAD_DEVICE(wait_for_fences, "vkWaitForFences") &&
           LW_SCENE3D_LOAD_DEVICE(queue_submit, "vkQueueSubmit") &&
           LW_SCENE3D_LOAD_DEVICE(cmd_fill_buffer, "vkCmdFillBuffer") &&
           LW_SCENE3D_LOAD_DEVICE(cmd_pipeline_barrier,
                                  "vkCmdPipelineBarrier") &&
           LW_SCENE3D_LOAD_DEVICE(cmd_bind_pipeline,
                                  "vkCmdBindPipeline") &&
           LW_SCENE3D_LOAD_DEVICE(cmd_bind_descriptor_sets,
                                  "vkCmdBindDescriptorSets") &&
           LW_SCENE3D_LOAD_DEVICE(cmd_push_constants,
                                  "vkCmdPushConstants") &&
           LW_SCENE3D_LOAD_DEVICE(cmd_dispatch, "vkCmdDispatch");
#undef LW_SCENE3D_LOAD_DEVICE
  }

  void close() noexcept {
    if (library != nullptr) {
#if defined(_WIN32)
      FreeLibrary(reinterpret_cast<HMODULE>(library));
#else
      dlclose(library);
#endif
    }
    *this = {};
  }
};

struct Buffer final {
  VkBuffer handle{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  VkDeviceSize size{};
  VkDeviceSize allocation_size{};
};

struct PushConstants final {
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t record_count{};
  std::uint32_t mode{};
  std::uint32_t camera_projection{};
  std::uint32_t camera_view{};
  std::uint32_t near_plane_units{};
  std::uint32_t far_plane_units{};
  std::uint32_t orthographic_span_units{};
  std::uint32_t accessibility_patterns{};
};

static_assert(sizeof(PushConstants) == 40);
static_assert(static_cast<std::uint8_t>(CameraProjection::Orthographic) == 0);
static_assert(static_cast<std::uint8_t>(CameraProjection::Perspective) == 1);
static_assert(static_cast<std::uint8_t>(CameraView::ForwardComfort) == 0);
static_assert(static_cast<std::uint8_t>(CameraView::IsometricComfort) == 1);

} // namespace

struct Scene3dVulkanRenderer::Impl final {
  explicit Impl(std::span<const std::uint32_t> shader_words,
                Scene3dVulkanConfig requested_config)
      : config(std::move(requested_config)) {
    const auto started = Clock::now();
    initialize(shader_words);
    receipt.available = error == Scene3dVulkanError::None;
    initialization_ns = elapsed_ns(started);
  }

  ~Impl() { destroy(); }

  void destroy() noexcept {
    if (device != VK_NULL_HANDLE && dispatch.device_wait_idle != nullptr) {
      dispatch.device_wait_idle(device);
    }
    if (pipeline != VK_NULL_HANDLE && dispatch.destroy_pipeline != nullptr) {
      dispatch.destroy_pipeline(device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE &&
        dispatch.destroy_pipeline_layout != nullptr) {
      dispatch.destroy_pipeline_layout(device, pipeline_layout, nullptr);
    }
    if (descriptor_layout != VK_NULL_HANDLE &&
        dispatch.destroy_descriptor_set_layout != nullptr) {
      dispatch.destroy_descriptor_set_layout(device, descriptor_layout, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE &&
        dispatch.destroy_command_pool != nullptr) {
      dispatch.destroy_command_pool(device, command_pool, nullptr);
    }
    if (device != VK_NULL_HANDLE && dispatch.destroy_device != nullptr) {
      dispatch.destroy_device(device, nullptr);
    }
    if (instance != VK_NULL_HANDLE && dispatch.destroy_instance != nullptr) {
      dispatch.destroy_instance(instance, nullptr);
    }
    dispatch.close();
  }

  void fail(Scene3dVulkanError failure) noexcept {
    if (error == Scene3dVulkanError::None) error = failure;
  }

  void initialize(std::span<const std::uint32_t> shader_words) {
    if (shader_words.size() < 5 || shader_words.front() != 0x07230203U ||
        config.limits.max_primitives == 0 || config.limits.max_pixels == 0 ||
        config.limits.max_device_bytes == 0) {
      fail(Scene3dVulkanError::InvalidShader);
      return;
    }
    receipt.module_hash = fnv1a64(std::as_bytes(shader_words));
    if (!dispatch.open(config.loader_library_name.c_str())) {
      fail(Scene3dVulkanError::Unavailable);
      return;
    }

    std::uint32_t loader_version = VK_API_VERSION_1_0;
    if (dispatch.enumerate_instance_version(&loader_version) != VK_SUCCESS) {
      fail(Scene3dVulkanError::Unavailable);
      return;
    }
    receipt.loader_api_version = loader_version;
    if (loader_version < VK_API_VERSION_1_3) {
      fail(Scene3dVulkanError::UnsupportedDevice);
      return;
    }

    const VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                        nullptr,
                                        "Lattice Scene3D Vulkan",
                                        1,
                                        "Lattice Render Engine",
                                        1,
                                        VK_API_VERSION_1_3};
    const VkInstanceCreateInfo instance_info{
        VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &application, 0,
        nullptr, 0, nullptr};
    VkResult status = dispatch.create_instance(&instance_info, nullptr, &instance);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }
    if (!dispatch.load_instance_functions(instance)) {
      fail(Scene3dVulkanError::Unavailable);
      return;
    }

    std::uint32_t physical_count{};
    status = dispatch.enumerate_physical_devices(instance, &physical_count, nullptr);
    if (status != VK_SUCCESS || physical_count == 0) {
      fail(Scene3dVulkanError::Unavailable);
      return;
    }
    std::vector<VkPhysicalDevice> physical_devices(physical_count);
    status = dispatch.enumerate_physical_devices(instance, &physical_count,
                                        physical_devices.data());
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }

    int best_score = -1;
    VkPhysicalDeviceProperties selected_properties{};
    for (const VkPhysicalDevice candidate : physical_devices) {
      VkPhysicalDeviceProperties properties{};
      dispatch.get_physical_device_properties(candidate, &properties);
      if (properties.apiVersion < VK_API_VERSION_1_3 ||
          (!config.required_device_name.empty() &&
           std::string_view(properties.deviceName)
                   .find(config.required_device_name) ==
               std::string_view::npos)) {
        continue;
      }
      VkPhysicalDeviceShaderAtomicInt64Features atomic_features{};
      atomic_features.sType =
          VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES;
      VkPhysicalDeviceFeatures2 features{};
      features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
      features.pNext = &atomic_features;
      dispatch.get_physical_device_features2(candidate, &features);
      if (features.features.shaderFloat64 == VK_FALSE ||
          features.features.shaderInt64 == VK_FALSE ||
          atomic_features.shaderBufferInt64Atomics == VK_FALSE) {
        continue;
      }
      std::uint32_t family_count{};
      dispatch.get_queue_family_properties(candidate, &family_count,
                                               nullptr);
      std::vector<VkQueueFamilyProperties> families(family_count);
      dispatch.get_queue_family_properties(candidate, &family_count,
                                               families.data());
      for (std::uint32_t family = 0; family < family_count; ++family) {
        if ((families[family].queueFlags & VK_QUEUE_COMPUTE_BIT) == 0) continue;
        const int score =
            properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU
                ? 2
                : properties.deviceType ==
                          VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
                      ? 1
                      : 0;
        if (score > best_score) {
          best_score = score;
          physical = candidate;
          queue_family = family;
          selected_properties = properties;
        }
        break;
      }
    }
    if (physical == VK_NULL_HANDLE) {
      fail(Scene3dVulkanError::UnsupportedDevice);
      return;
    }

    receipt.device_api_version = selected_properties.apiVersion;
    receipt.vendor_id = selected_properties.vendorID;
    receipt.device_id = selected_properties.deviceID;
    receipt.driver_version = selected_properties.driverVersion;
    receipt.queue_family = queue_family;
    receipt.max_storage_buffer_range =
        selected_properties.limits.maxStorageBufferRange;
    receipt.device_name = selected_properties.deviceName;
    receipt.shader_float64 = true;
    receipt.shader_int64 = true;
    receipt.shader_buffer_int64_atomics = true;

    VkPhysicalDeviceDriverProperties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    VkPhysicalDeviceProperties2 properties2{};
    properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties2.pNext = &driver;
    dispatch.get_physical_device_properties2(physical, &properties2);
    receipt.driver_name = driver.driverName;
    receipt.driver_info = driver.driverInfo;

    const float priority = 1.0F;
    const VkDeviceQueueCreateInfo queue_info{
        VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, queue_family,
        1, &priority};
    VkPhysicalDeviceShaderAtomicInt64Features atomic_features{};
    atomic_features.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES;
    atomic_features.shaderBufferInt64Atomics = VK_TRUE;
    VkPhysicalDeviceFeatures2 enabled_features{};
    enabled_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    enabled_features.pNext = &atomic_features;
    enabled_features.features.shaderFloat64 = VK_TRUE;
    enabled_features.features.shaderInt64 = VK_TRUE;
    const VkDeviceCreateInfo device_info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                                         &enabled_features,
                                         0,
                                         1,
                                         &queue_info,
                                         0,
                                         nullptr,
                                         0,
                                         nullptr,
                                         nullptr};
    status = dispatch.create_device(physical, &device_info, nullptr, &device);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }
    if (!dispatch.load_device_functions(device)) {
      fail(Scene3dVulkanError::Unavailable);
      return;
    }
    dispatch.get_device_queue(device, queue_family, 0, &queue);

    const VkCommandPoolCreateInfo pool_info{
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
        VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, queue_family};
    status = dispatch.create_command_pool(device, &pool_info, nullptr, &command_pool);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }

    const std::array bindings{
        VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        VkDescriptorSetLayoutBinding{2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        VkDescriptorSetLayoutBinding{3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
    };
    const VkDescriptorSetLayoutCreateInfo descriptor_info{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0,
        static_cast<std::uint32_t>(bindings.size()), bindings.data()};
    status = dispatch.create_descriptor_set_layout(device, &descriptor_info,
                                         nullptr, &descriptor_layout);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }
    const VkPushConstantRange push_range{VK_SHADER_STAGE_COMPUTE_BIT, 0,
                                         sizeof(PushConstants)};
    const VkPipelineLayoutCreateInfo layout_info{
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1,
        &descriptor_layout, 1, &push_range};
    status = dispatch.create_pipeline_layout(device, &layout_info, nullptr,
                                    &pipeline_layout);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }
    const VkShaderModuleCreateInfo module_info{
        VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
        shader_words.size_bytes(), shader_words.data()};
    VkShaderModule module{VK_NULL_HANDLE};
    status = dispatch.create_shader_module(device, &module_info, nullptr, &module);
    if (status != VK_SUCCESS) {
      fail(Scene3dVulkanError::InvalidShader);
      return;
    }
    const VkPipelineShaderStageCreateInfo stage{
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
        VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
    const VkComputePipelineCreateInfo pipeline_info{
        VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, nullptr, 0, stage,
        pipeline_layout, VK_NULL_HANDLE, 0};
    status = dispatch.create_compute_pipelines(device, VK_NULL_HANDLE, 1,
                                      &pipeline_info, nullptr, &pipeline);
    dispatch.destroy_shader_module(device, module, nullptr);
    if (status != VK_SUCCESS) {
      fail(Scene3dVulkanError::InvalidShader);
      return;
    }
  }

  [[nodiscard]] std::uint32_t find_memory_type(
      std::uint32_t bits, VkMemoryPropertyFlags required) const noexcept {
    VkPhysicalDeviceMemoryProperties properties{};
    dispatch.get_memory_properties(physical, &properties);
    for (std::uint32_t index = 0; index < properties.memoryTypeCount; ++index) {
      if ((bits & (1U << index)) != 0 &&
          (properties.memoryTypes[index].propertyFlags & required) ==
              required) {
        return index;
      }
    }
    return std::numeric_limits<std::uint32_t>::max();
  }

  [[nodiscard]] Scene3dVulkanError create_buffer(
      VkDeviceSize size, VkBufferUsageFlags usage,
      std::size_t allocation_budget, Buffer& buffer) const noexcept {
    const VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                  nullptr,
                                  0,
                                  size,
                                  usage,
                                  VK_SHARING_MODE_EXCLUSIVE,
                                  0,
                                  nullptr};
    VkResult status = dispatch.create_buffer(device, &info, nullptr, &buffer.handle);
    if (status != VK_SUCCESS) return map_vk_error(status);
    VkMemoryRequirements requirements{};
    dispatch.get_buffer_requirements(device, buffer.handle, &requirements);
    if (requirements.size > allocation_budget) {
      dispatch.destroy_buffer(device, buffer.handle, nullptr);
      buffer.handle = VK_NULL_HANDLE;
      return Scene3dVulkanError::ResourceLimit;
    }
    const std::uint32_t memory_type = find_memory_type(
        requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (memory_type == std::numeric_limits<std::uint32_t>::max()) {
      dispatch.destroy_buffer(device, buffer.handle, nullptr);
      buffer.handle = VK_NULL_HANDLE;
      return Scene3dVulkanError::UnsupportedDevice;
    }
    const VkMemoryAllocateInfo allocation{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
        memory_type};
    status = dispatch.allocate_memory(device, &allocation, nullptr, &buffer.memory);
    if (status != VK_SUCCESS) {
      dispatch.destroy_buffer(device, buffer.handle, nullptr);
      buffer.handle = VK_NULL_HANDLE;
      return map_vk_error(status);
    }
    status = dispatch.bind_buffer_memory(device, buffer.handle, buffer.memory, 0);
    if (status != VK_SUCCESS) {
      dispatch.free_memory(device, buffer.memory, nullptr);
      dispatch.destroy_buffer(device, buffer.handle, nullptr);
      buffer = {};
      return map_vk_error(status);
    }
    buffer.size = size;
    buffer.allocation_size = requirements.size;
    return Scene3dVulkanError::None;
  }

  void destroy_buffer(Buffer& buffer) const noexcept {
    if (buffer.handle != VK_NULL_HANDLE) {
      dispatch.destroy_buffer(device, buffer.handle, nullptr);
    }
    if (buffer.memory != VK_NULL_HANDLE) {
      dispatch.free_memory(device, buffer.memory, nullptr);
    }
    buffer = {};
  }

  VulkanDispatch dispatch{};
  Scene3dVulkanConfig config{};
  Scene3dVulkanError error{Scene3dVulkanError::None};
  CapabilityReceipt receipt{};
  std::uint64_t initialization_ns{};
  VkInstance instance{VK_NULL_HANDLE};
  VkPhysicalDevice physical{VK_NULL_HANDLE};
  VkDevice device{VK_NULL_HANDLE};
  VkQueue queue{VK_NULL_HANDLE};
  std::uint32_t queue_family{};
  VkCommandPool command_pool{VK_NULL_HANDLE};
  VkDescriptorSetLayout descriptor_layout{VK_NULL_HANDLE};
  VkPipelineLayout pipeline_layout{VK_NULL_HANDLE};
  VkPipeline pipeline{VK_NULL_HANDLE};
};

std::uint64_t capability_device_key(const CapabilityReceipt& receipt) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, receipt.vendor_id);
  hash_integer(hash, receipt.device_id);
  hash_integer(hash, receipt.driver_version);
  hash_integer(hash, receipt.device_api_version);
  hash_integer(hash, static_cast<std::uint8_t>(receipt.shader_float64));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.shader_int64));
  hash_integer(hash,
               static_cast<std::uint8_t>(
                   receipt.shader_buffer_int64_atomics));
  return hash;
}

namespace {

void hash_scalar(std::uint64_t& hash,
                 const projection::ProjectedScalarV1& value) noexcept {
  hash_integer(hash, value.whole);
  hash_integer(hash, value.fraction_units);
  hash_integer(hash, value.fraction_sign);
}

void hash_point(std::uint64_t& hash,
                const projection::ProjectedPointV1& point) noexcept {
  for (const auto& component : point.visible) hash_scalar(hash, component);
}

} // namespace

std::uint64_t scene3d_workload_key(const Scene3dFrameV1& frame,
                                   ResolutionTier tier,
                                   const Camera3d& camera) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, static_cast<std::uint8_t>(tier));
  hash_integer(hash, static_cast<std::uint8_t>(camera.projection));
  hash_integer(hash, static_cast<std::uint8_t>(camera.view));
  hash_integer(hash, camera.field_of_view_degrees);
  hash_integer(hash, camera.near_plane_units);
  hash_integer(hash, camera.far_plane_units);
  hash_integer(hash, camera.orthographic_span_units);
  hash_integer(hash, static_cast<std::uint64_t>(frame.segment_count));
  hash_integer(hash, static_cast<std::uint64_t>(frame.actor_count));
  hash_integer(hash, static_cast<std::uint64_t>(frame.cue_count));
  hash_integer(hash, static_cast<std::uint64_t>(frame.portal_preview_count));
  for (std::size_t index = 0; index < frame.segment_count &&
                              index < frame.segments.size();
       ++index) {
    hash_integer(hash, frame.segments[index].segment_id);
    hash_point(hash, frame.segments[index].endpoint_a);
    hash_point(hash, frame.segments[index].endpoint_b);
  }
  for (std::size_t index = 0;
       index < frame.actor_count && index < frame.actors.size(); ++index) {
    hash_integer(hash, frame.actors[index].actor_id);
    hash_integer(hash, frame.actors[index].actor_type_id);
    hash_point(hash, frame.actors[index].position);
  }
  for (std::size_t index = 0;
       index < frame.cue_count && index < frame.cues.size(); ++index) {
    hash_integer(hash, frame.cues[index].cue_id);
    hash_integer(hash, frame.cues[index].severity_basis_points);
    hash_point(hash, frame.cues[index].position);
  }
  for (std::size_t index = 0; index < frame.portal_preview_count &&
                              index < frame.portal_previews.size();
       ++index) {
    hash_integer(hash, frame.portal_previews[index].preview_id);
    hash_point(hash, frame.portal_previews[index].source);
  }
  return hash;
}

bool admits_vulkan(const CapabilityReceipt& capability,
                    const PlacementEvidence& evidence,
                    const Scene3dFrameV1& frame, ResolutionTier tier,
                    const Camera3d& camera) noexcept {
  return capability.available && capability.shader_float64 &&
         capability.shader_int64 &&
         capability.shader_buffer_int64_atomics &&
         evidence.schema_version == 1 &&
         evidence.device_key == capability_device_key(capability) &&
         evidence.module_hash == capability.module_hash &&
         evidence.workload_hash == scene3d_workload_key(frame, tier, camera) &&
         evidence.tier == tier && same_camera(evidence.camera, camera) &&
         evidence.sample_count >= 100 && evidence.exact_rgba_depth_parity &&
         evidence.includes_compile_warmup_upload_sync_readback &&
         evidence.cpu_total_path_p95_ns > 0 &&
         evidence.gpu_total_path_p95_ns > 0 &&
         evidence.gpu_total_path_p95_ns < evidence.cpu_total_path_p95_ns;
}

Scene3dVulkanRenderer::Scene3dVulkanRenderer(
    std::span<const std::uint32_t> shader_words, Scene3dVulkanConfig config)
    : impl_(std::make_unique<Impl>(shader_words, std::move(config))) {}

Scene3dVulkanRenderer::~Scene3dVulkanRenderer() = default;

bool Scene3dVulkanRenderer::available() const noexcept {
  return impl_ != nullptr && impl_->error == Scene3dVulkanError::None;
}

Scene3dVulkanError Scene3dVulkanRenderer::initialization_error() const noexcept {
  return impl_ == nullptr ? Scene3dVulkanError::Unavailable : impl_->error;
}

const CapabilityReceipt& Scene3dVulkanRenderer::capability() const noexcept {
  return impl_->receipt;
}

Scene3dVulkanResult Scene3dVulkanRenderer::render(
    const Scene3dFrameV1& frame, ResolutionTier tier, const Camera3d& camera,
    const Scene3dTarget& target, CancellationView cancellation) {
  Scene3dVulkanResult result{};
  const auto total_started = Clock::now();
  result.timing.initialization_ns = impl_->initialization_ns;
  if (!available()) {
    result.error = initialization_error();
    return result;
  }
  const auto upload_started = Clock::now();
  ValidatedInput input =
      build_input(frame, tier, camera, target, impl_->config.limits);
  if (input.error != Scene3dVulkanError::None) {
    result.error = input.error;
    return result;
  }
  if (cancellation.cancelled()) {
    result.error = Scene3dVulkanError::Cancelled;
    return result;
  }
  if (impl_->config.failure_injection ==
      FailureInjection::DeviceLostBeforeSubmit) {
    result.error = Scene3dVulkanError::DeviceLost;
    return result;
  }

  const VkDeviceSize record_bytes = std::max<VkDeviceSize>(
      sizeof(ShaderPrimitiveRecord),
      input.primitives.size() * sizeof(ShaderPrimitiveRecord));
  const VkDeviceSize winner_bytes =
      input.pixel_count * sizeof(std::uint64_t);
  const VkDeviceSize rgba_bytes = input.pixel_count * sizeof(std::uint32_t);
  const VkDeviceSize depth_bytes = input.pixel_count * sizeof(std::uint32_t);
  std::size_t requested_device_bytes{};
  if (!checked_add(static_cast<std::size_t>(record_bytes),
                   static_cast<std::size_t>(winner_bytes),
                   requested_device_bytes) ||
      !checked_add(requested_device_bytes,
                   static_cast<std::size_t>(rgba_bytes),
                   requested_device_bytes) ||
      !checked_add(requested_device_bytes,
                   static_cast<std::size_t>(depth_bytes),
                   requested_device_bytes) ||
      requested_device_bytes > impl_->config.limits.max_device_bytes ||
      record_bytes > impl_->receipt.max_storage_buffer_range ||
      winner_bytes > impl_->receipt.max_storage_buffer_range ||
      rgba_bytes > impl_->receipt.max_storage_buffer_range ||
      depth_bytes > impl_->receipt.max_storage_buffer_range) {
    result.error = Scene3dVulkanError::ResourceLimit;
    return result;
  }
  result.timing.input_bytes =
      input.primitives.size() * sizeof(ShaderPrimitiveRecord);
  result.timing.readback_bytes =
      static_cast<std::size_t>(rgba_bytes + depth_bytes);
  result.timing.host_bytes_peak = result.timing.input_bytes +
                                  result.timing.readback_bytes;

  Buffer records{};
  Buffer winners{};
  Buffer pixels{};
  Buffer depths{};
  VkDescriptorPool descriptor_pool{VK_NULL_HANDLE};
  VkCommandBuffer command{VK_NULL_HANDLE};
  VkFence fence{VK_NULL_HANDLE};
  const auto cleanup = [&]() {
    if (fence != VK_NULL_HANDLE) {
      impl_->dispatch.destroy_fence(impl_->device, fence, nullptr);
    }
    if (command != VK_NULL_HANDLE) {
      impl_->dispatch.free_command_buffers(impl_->device, impl_->command_pool, 1, &command);
    }
    if (descriptor_pool != VK_NULL_HANDLE) {
      impl_->dispatch.destroy_descriptor_pool(impl_->device, descriptor_pool, nullptr);
    }
    impl_->destroy_buffer(depths);
    impl_->destroy_buffer(pixels);
    impl_->destroy_buffer(winners);
    impl_->destroy_buffer(records);
  };
  const auto fail_cleanup = [&](Scene3dVulkanError error) {
    result.error = error;
    if (error == Scene3dVulkanError::DeviceLost) {
      impl_->error = Scene3dVulkanError::DeviceLost;
      impl_->receipt.available = false;
    }
    cleanup();
    return result;
  };

  std::size_t remaining_device_bytes = impl_->config.limits.max_device_bytes;
  Scene3dVulkanError buffer_error = impl_->create_buffer(
      record_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
      remaining_device_bytes, records);
  if (buffer_error != Scene3dVulkanError::None) {
    return fail_cleanup(buffer_error);
  }
  remaining_device_bytes -= static_cast<std::size_t>(records.allocation_size);
  buffer_error = impl_->create_buffer(
      winner_bytes,
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
      remaining_device_bytes, winners);
  if (buffer_error != Scene3dVulkanError::None) {
    return fail_cleanup(buffer_error);
  }
  remaining_device_bytes -= static_cast<std::size_t>(winners.allocation_size);
  buffer_error = impl_->create_buffer(
      rgba_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, remaining_device_bytes,
      pixels);
  if (buffer_error != Scene3dVulkanError::None) {
    return fail_cleanup(buffer_error);
  }
  remaining_device_bytes -= static_cast<std::size_t>(pixels.allocation_size);
  buffer_error = impl_->create_buffer(
      depth_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, remaining_device_bytes,
      depths);
  if (buffer_error != Scene3dVulkanError::None) {
    return fail_cleanup(buffer_error);
  }
  remaining_device_bytes -= static_cast<std::size_t>(depths.allocation_size);
  result.timing.device_bytes_peak =
      impl_->config.limits.max_device_bytes - remaining_device_bytes;

  void* mapped{};
  VkResult status = impl_->dispatch.map_memory(impl_->device, records.memory, 0, record_bytes,
                                0, &mapped);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  if (!input.primitives.empty()) {
    std::memcpy(mapped, input.primitives.data(),
                input.primitives.size() * sizeof(ShaderPrimitiveRecord));
  } else {
    std::memset(mapped, 0, sizeof(ShaderPrimitiveRecord));
  }
  impl_->dispatch.unmap_memory(impl_->device, records.memory);
  result.timing.projection_pack_upload_ns = elapsed_ns(upload_started);

  const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4};
  const VkDescriptorPoolCreateInfo pool_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 1,
      &pool_size};
  status = impl_->dispatch.create_descriptor_pool(impl_->device, &pool_info, nullptr,
                                  &descriptor_pool);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  const VkDescriptorSetAllocateInfo set_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descriptor_pool,
      1, &impl_->descriptor_layout};
  VkDescriptorSet descriptor_set{VK_NULL_HANDLE};
  status = impl_->dispatch.allocate_descriptor_sets(impl_->device, &set_info, &descriptor_set);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  const std::array buffer_infos{
      VkDescriptorBufferInfo{records.handle, 0, record_bytes},
      VkDescriptorBufferInfo{winners.handle, 0, winner_bytes},
      VkDescriptorBufferInfo{pixels.handle, 0, rgba_bytes},
      VkDescriptorBufferInfo{depths.handle, 0, depth_bytes},
  };
  std::array<VkWriteDescriptorSet, 4> writes{};
  for (std::uint32_t index = 0;
       index < static_cast<std::uint32_t>(writes.size()); ++index) {
    writes[index] = VkWriteDescriptorSet{
        VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptor_set,
        index, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr,
        &buffer_infos[index], nullptr};
  }
  impl_->dispatch.update_descriptor_sets(impl_->device,
                         static_cast<std::uint32_t>(writes.size()),
                         writes.data(), 0, nullptr);

  const VkCommandBufferAllocateInfo command_info{
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr,
      impl_->command_pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
  status = impl_->dispatch.allocate_command_buffers(impl_->device, &command_info, &command);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  const VkCommandBufferBeginInfo begin{
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
      VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
  status = impl_->dispatch.begin_command_buffer(command, &begin);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  impl_->dispatch.cmd_fill_buffer(command, winners.handle, 0, winner_bytes, 0);
  const VkBufferMemoryBarrier clear_barrier{
      VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
      nullptr,
      VK_ACCESS_TRANSFER_WRITE_BIT,
      VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
      VK_QUEUE_FAMILY_IGNORED,
      VK_QUEUE_FAMILY_IGNORED,
      winners.handle,
      0,
      winner_bytes};
  impl_->dispatch.cmd_pipeline_barrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 1,
                       &clear_barrier, 0, nullptr);
  impl_->dispatch.cmd_bind_pipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, impl_->pipeline);
  impl_->dispatch.cmd_bind_descriptor_sets(command, VK_PIPELINE_BIND_POINT_COMPUTE,
                          impl_->pipeline_layout, 0, 1, &descriptor_set, 0,
                          nullptr);
  PushConstants push{
      input.resolution.width,
      input.resolution.height,
      static_cast<std::uint32_t>(input.primitives.size()),
      0,
      static_cast<std::uint32_t>(camera.projection),
      static_cast<std::uint32_t>(camera.view),
      camera.near_plane_units,
      camera.far_plane_units,
      camera.orthographic_span_units,
      tier == ResolutionTier::Accessibility ? 1U : 0U};
  if (!input.primitives.empty()) {
    impl_->dispatch.cmd_push_constants(command, impl_->pipeline_layout,
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
    impl_->dispatch.cmd_dispatch(command,
                  (static_cast<std::uint32_t>(input.primitives.size()) + 63U) /
                      64U,
                  1, 1);
  }
  const VkBufferMemoryBarrier winner_barrier{
      VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
      nullptr,
      VK_ACCESS_SHADER_WRITE_BIT,
      VK_ACCESS_SHADER_READ_BIT,
      VK_QUEUE_FAMILY_IGNORED,
      VK_QUEUE_FAMILY_IGNORED,
      winners.handle,
      0,
      winner_bytes};
  impl_->dispatch.cmd_pipeline_barrier(command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 1,
                       &winner_barrier, 0, nullptr);
  push.mode = 1;
  impl_->dispatch.cmd_push_constants(command, impl_->pipeline_layout,
                     VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
  impl_->dispatch.cmd_dispatch(command,
                (static_cast<std::uint32_t>(input.pixel_count) + 63U) / 64U, 1,
                1);
  const std::array host_barriers{
      VkBufferMemoryBarrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, nullptr,
                            VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT,
                            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                            pixels.handle, 0, rgba_bytes},
      VkBufferMemoryBarrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, nullptr,
                            VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT,
                            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                            depths.handle, 0, depth_bytes},
  };
  impl_->dispatch.cmd_pipeline_barrier(command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr,
                       static_cast<std::uint32_t>(host_barriers.size()),
                       host_barriers.data(), 0, nullptr);
  status = impl_->dispatch.end_command_buffer(command);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  VkFenceCreateInfo fence_info{};
  fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  status = impl_->dispatch.create_fence(impl_->device, &fence_info, nullptr, &fence);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  const VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                            nullptr,
                            0,
                            nullptr,
                            nullptr,
                            1,
                            &command,
                            0,
                            nullptr};
  const auto dispatch_started = Clock::now();
  status = impl_->dispatch.queue_submit(impl_->queue, 1, &submit, fence);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  status = impl_->dispatch.wait_for_fences(impl_->device, 1, &fence, VK_TRUE,
                           impl_->config.limits.wait_timeout_ns);
  result.timing.dispatch_sync_ns = elapsed_ns(dispatch_started);
  if (status == VK_TIMEOUT) {
    impl_->dispatch.device_wait_idle(impl_->device);
    return fail_cleanup(Scene3dVulkanError::DeadlineExceeded);
  }
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  if (cancellation.cancelled()) {
    return fail_cleanup(Scene3dVulkanError::Cancelled);
  }
  if (impl_->config.failure_injection ==
      FailureInjection::DeviceLostBeforeCommit) {
    return fail_cleanup(Scene3dVulkanError::DeviceLost);
  }

  const auto readback_started = Clock::now();
  std::vector<std::uint8_t> rgba{};
  std::vector<std::uint32_t> depth{};
  try {
    rgba.resize(static_cast<std::size_t>(rgba_bytes));
    depth.resize(input.pixel_count);
  } catch (const std::bad_alloc&) {
    return fail_cleanup(Scene3dVulkanError::AllocationFailed);
  } catch (const std::length_error&) {
    return fail_cleanup(Scene3dVulkanError::ResourceLimit);
  }
  status = impl_->dispatch.map_memory(impl_->device, pixels.memory, 0, rgba_bytes, 0, &mapped);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  const auto* packed = static_cast<const std::uint32_t*>(mapped);
  for (std::size_t index = 0; index < input.pixel_count; ++index) {
    const std::uint32_t value = packed[index];
    rgba[index * 4U] = static_cast<std::uint8_t>(value);
    rgba[index * 4U + 1U] = static_cast<std::uint8_t>(value >> 8U);
    rgba[index * 4U + 2U] = static_cast<std::uint8_t>(value >> 16U);
    rgba[index * 4U + 3U] = static_cast<std::uint8_t>(value >> 24U);
  }
  impl_->dispatch.unmap_memory(impl_->device, pixels.memory);
  status = impl_->dispatch.map_memory(impl_->device, depths.memory, 0, depth_bytes, 0,
                       &mapped);
  if (status != VK_SUCCESS) return fail_cleanup(map_vk_error(status));
  std::memcpy(depth.data(), mapped, static_cast<std::size_t>(depth_bytes));
  impl_->dispatch.unmap_memory(impl_->device, depths.memory);
  input.stats.rgba_hash = fnv1a64(rgba);
  result.timing.readback_verify_ns = elapsed_ns(readback_started);
  if (cancellation.cancelled()) {
    return fail_cleanup(Scene3dVulkanError::Cancelled);
  }

  for (std::uint32_t row = 0; row < input.resolution.height; ++row) {
    const auto offset = static_cast<std::size_t>(row) * input.row_bytes;
    std::memcpy(target.staging_rgba +
                    static_cast<std::size_t>(row) *
                        target.staging_rgba_row_stride,
                rgba.data() + offset, input.row_bytes);
  }
  std::memcpy(target.staging_depth, depth.data(),
              input.pixel_count * sizeof(std::uint32_t));
  for (std::uint32_t row = 0; row < input.resolution.height; ++row) {
    const auto offset = static_cast<std::size_t>(row) * input.row_bytes;
    std::memcpy(target.rgba + static_cast<std::size_t>(row) *
                                  target.rgba_row_stride,
                rgba.data() + offset, input.row_bytes);
  }
  std::memcpy(target.depth, depth.data(),
              input.pixel_count * sizeof(std::uint32_t));
  result.stats = input.stats;
  result.output_contract_complete = true;
  result.shaded_fragment_telemetry_complete = false;
  result.committed = true;
  result.timing.total_path_ns = elapsed_ns(total_started);
  cleanup();
  return result;
}

Scene3dDispatchResult render_with_fallback(
    Scene3dVulkanRenderer& candidate, CpuScene3dRenderer& cpu,
    const PlacementEvidence& evidence, const Scene3dFrameV1& frame,
    ResolutionTier tier, const Camera3d& camera, const Scene3dTarget& target,
    CancellationView cancellation) {
  Scene3dDispatchResult result{};
  if (!admits_vulkan(candidate.capability(), evidence, frame, tier, camera)) {
    result.path = Scene3dRenderPath::CpuReference;
    result.result = cpu.render(frame, tier, camera, target, cancellation);
    return result;
  }
  const Scene3dVulkanResult accelerated =
      candidate.render(frame, tier, camera, target, cancellation);
  result.accelerator_error = accelerated.error;
  result.accelerator_timing = accelerated.timing;
  result.accelerated_rgba_depth_exact =
      accelerated.ok() && evidence.exact_rgba_depth_parity;
  result.accelerated_stats_complete =
      accelerated.shaded_fragment_telemetry_complete;
  if (accelerated.ok()) {
    result.path = Scene3dRenderPath::VulkanCandidate;
    result.result = Scene3dReceipt{Scene3dError::None, accelerated.stats};
    return result;
  }
  result.path = Scene3dRenderPath::CpuFallback;
  result.result = cpu.render(frame, tier, camera, target, cancellation);
  return result;
}

} // namespace latticewake::render::scene3d::vulkan
