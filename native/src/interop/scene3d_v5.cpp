#include "arena/scene3d_v5.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

#include "interop/gpu_primary/v1/scene3d_gpu_primary_v1.hpp"
#include "projection/projection_frame.hpp"
#include "render/scene3d/scene3d_renderer.hpp"

namespace {

using latticewake::interop::gpu_primary::v1::Scene3dGpuPrimaryV1;
using latticewake::render::scene3d::Camera3d;
using latticewake::render::scene3d::CameraProjection;
using latticewake::render::scene3d::CameraView;
using latticewake::render::scene3d::Resolution;
using latticewake::render::scene3d::ResolutionTier;
using latticewake::render::scene3d::Scene3dError;
using latticewake::render::scene3d::Scene3dFrameV1;
using latticewake::render::scene3d::Scene3dTarget;

constexpr std::uint32_t kMinimumWidth = 640;
constexpr std::uint32_t kMinimumHeight = 360;
constexpr std::uint32_t kMaximumWidth = 1280;
constexpr std::uint32_t kMaximumHeight = 720;
constexpr std::uint32_t kPreferredWidth = 960;
constexpr std::uint32_t kPreferredHeight = 540;

struct Session final {
  Scene3dFrameV1 frame{};
  bool has_frame = false;
  // Private reusable scratch.  A layout change may grow these bounded
  // presentation buffers, but steady-state calls allocate neither canonical
  // nor caller-visible storage.
  std::vector<std::uint8_t> staging_rgba{};
  std::vector<std::uint32_t> visible_depth{};
  std::vector<std::uint32_t> staging_depth{};
};

struct Slot final {
  std::unique_ptr<Session> session{};
  std::uint32_t generation = 1;
};

struct Registry final {
  std::mutex mutex{};
  std::array<Slot, ARENA_SCENE3D_MAXIMUM_SESSIONS_V5> slots{};
  // All ABI calls serialize on mutex, matching the renderer's single-owner
  // contract and keeping one CPU/Vulkan candidate persistent across sessions.
  Scene3dGpuPrimaryV1 renderer{};
};

[[nodiscard]] Registry& registry() {
  static Registry value{};
  return value;
}

[[nodiscard]] arena_scene3d_session_handle_v5 encode_handle(
    std::size_t index, std::uint32_t generation) noexcept {
  return (static_cast<std::uint64_t>(generation) << 32U) |
         static_cast<std::uint64_t>(index + 1U);
}

[[nodiscard]] Slot* lookup(Registry& value,
                           arena_scene3d_session_handle_v5 handle) noexcept {
  if (handle == 0) return nullptr;
  const std::uint32_t encoded_index = static_cast<std::uint32_t>(handle);
  const std::uint32_t encoded_generation = static_cast<std::uint32_t>(handle >> 32U);
  if (encoded_index == 0 || encoded_index > value.slots.size() ||
      encoded_generation == 0) return nullptr;
  Slot& slot = value.slots[encoded_index - 1U];
  if (!slot.session || slot.generation != encoded_generation) return nullptr;
  return &slot;
}

[[nodiscard]] bool overlap(const void* lhs, std::size_t lhs_bytes,
                           const void* rhs, std::size_t rhs_bytes) noexcept {
  if (lhs == nullptr || rhs == nullptr || lhs_bytes == 0 || rhs_bytes == 0) return false;
  const auto lhs_start = reinterpret_cast<std::uintptr_t>(lhs);
  const auto rhs_start = reinterpret_cast<std::uintptr_t>(rhs);
  if (lhs_bytes > std::numeric_limits<std::uintptr_t>::max() - lhs_start ||
      rhs_bytes > std::numeric_limits<std::uintptr_t>::max() - rhs_start) return true;
  const auto lhs_end = lhs_start + lhs_bytes;
  const auto rhs_end = rhs_start + rhs_bytes;
  return lhs_start < rhs_end && rhs_start < lhs_end;
}

[[nodiscard]] bool request_layout_valid(
    const arena_scene3d_render_request_v5& request) noexcept {
  return request.struct_size == sizeof(request) &&
         request.abi_version == ARENA_SCENE3D_ABI_VERSION_V5;
}

[[nodiscard]] bool request_values_valid(
    const arena_scene3d_render_request_v5& request) noexcept {
  if (request.cancellation_requested > 1U ||
      (request.accessibility_flags & ~ARENA_SCENE3D_ACCESSIBILITY_HIGH_CONTRAST_V5) != 0 ||
      request.camera_projection > ARENA_SCENE3D_CAMERA_PERSPECTIVE_V5 ||
      request.camera_view > ARENA_SCENE3D_CAMERA_ISOMETRIC_COMFORT_V5 ||
      request.detail_preference > ARENA_SCENE3D_DETAIL_ACCESSIBILITY_V5) return false;
  return request.requested_width >= kMinimumWidth && request.requested_height >= kMinimumHeight;
}

[[nodiscard]] ResolutionTier tier_for(const arena_scene3d_render_request_v5& request,
                                       Resolution& resolution) noexcept {
  const bool high_contrast =
      (request.accessibility_flags & ARENA_SCENE3D_ACCESSIBILITY_HIGH_CONTRAST_V5) != 0;
  const auto choose = [&](ResolutionTier candidate) -> bool {
    resolution = latticewake::render::scene3d::resolution_for(candidate);
    return resolution.width <= request.requested_width &&
           resolution.height <= request.requested_height;
  };
  if (high_contrast || request.detail_preference == ARENA_SCENE3D_DETAIL_ACCESSIBILITY_V5) {
    if (choose(ResolutionTier::Accessibility)) return ResolutionTier::Accessibility;
  } else if (request.detail_preference == ARENA_SCENE3D_DETAIL_FULL_V5) {
    if (choose(ResolutionTier::Full)) return ResolutionTier::Full;
    if (choose(ResolutionTier::Balanced)) return ResolutionTier::Balanced;
    if (choose(ResolutionTier::Performance)) return ResolutionTier::Performance;
  } else if (request.detail_preference == ARENA_SCENE3D_DETAIL_BALANCED_V5) {
    if (choose(ResolutionTier::Balanced)) return ResolutionTier::Balanced;
    if (choose(ResolutionTier::Performance)) return ResolutionTier::Performance;
  } else {
    if (choose(ResolutionTier::Performance)) return ResolutionTier::Performance;
  }
  resolution = {};
  return ResolutionTier::Full;
}

[[nodiscard]] bool required_rgba_bytes(Resolution resolution, std::uint32_t stride,
                                       std::uint32_t& output) noexcept {
  const std::uint64_t row_bytes = static_cast<std::uint64_t>(resolution.width) * 4U;
  if (stride < row_bytes || resolution.height == 0) return false;
  const std::uint64_t bytes =
      static_cast<std::uint64_t>(resolution.height - 1U) * stride + row_bytes;
  if (bytes > std::numeric_limits<std::uint32_t>::max()) return false;
  output = static_cast<std::uint32_t>(bytes);
  return true;
}

[[nodiscard]] arena_result map_renderer_error(Scene3dError value) noexcept {
  switch (value) {
    case Scene3dError::None: return ARENA_RESULT_OK;
    case Scene3dError::Cancelled: return ARENA_RESULT_RENDER_CANCELLED;
    case Scene3dError::FrameUnavailable: return ARENA_RESULT_RENDER_SOURCE_CHANGED;
    default: return ARENA_RESULT_RENDER_REJECTED;
  }
}

}  // namespace

extern "C" arena_result arena_scene3d_get_capabilities_v5(
    arena_scene3d_capabilities_v5* buffer, std::uint32_t buffer_bytes,
    std::uint32_t* out_required) {
  try {
    if (out_required == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    if (overlap(buffer, buffer_bytes, out_required, sizeof(*out_required))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    if (buffer_bytes < sizeof(*buffer)) {
      *out_required = sizeof(*buffer);
      return ARENA_RESULT_BUFFER_TOO_SMALL;
    }
    if (buffer == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    arena_scene3d_capabilities_v5 candidate{};
    candidate.struct_size = sizeof(candidate);
    candidate.abi_version = ARENA_SCENE3D_ABI_VERSION_V5;
    candidate.maximum_abi_version = ARENA_SCENE3D_ABI_VERSION_V5;
    candidate.maximum_operational_dimension = 12;
    candidate.feature_flags = ARENA_SCENE3D_FEATURE_CPU_FALLBACK_V5 |
                              ARENA_SCENE3D_FEATURE_ATOMIC_OUTPUT_V5 |
                              ARENA_SCENE3D_FEATURE_CANCELLATION_V5;
    candidate.minimum_width = kMinimumWidth;
    candidate.minimum_height = kMinimumHeight;
    candidate.maximum_width = kMaximumWidth;
    candidate.maximum_height = kMaximumHeight;
    candidate.maximum_rgba_bytes = static_cast<std::uint64_t>(kMaximumWidth) *
                                   kMaximumHeight * 4U;
    candidate.supported_detail_mask = ARENA_SCENE3D_DETAIL_MASK_V5(0) |
                                      ARENA_SCENE3D_DETAIL_MASK_V5(1) |
                                      ARENA_SCENE3D_DETAIL_MASK_V5(2) |
                                      ARENA_SCENE3D_DETAIL_MASK_V5(3);
    candidate.supported_camera_mask = ARENA_SCENE3D_CAMERA_MASK_V5(0) |
                                      ARENA_SCENE3D_CAMERA_MASK_V5(1);
    candidate.supported_accessibility_flags = ARENA_SCENE3D_ACCESSIBILITY_HIGH_CONTRAST_V5;
    candidate.maximum_frames_in_flight = 1;
    candidate.preferred_width = kPreferredWidth;
    candidate.preferred_height = kPreferredHeight;
    *out_required = sizeof(candidate);
    std::memcpy(buffer, &candidate, sizeof(candidate));
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_scene3d_session_create_v5(
    arena_scene3d_session_handle_v5* out_handle) {
  try {
    if (out_handle == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    Registry& value = registry();
    std::lock_guard<std::mutex> lock(value.mutex);
    for (std::size_t index = 0; index < value.slots.size(); ++index) {
      Slot& slot = value.slots[index];
      if (slot.session) continue;
      auto candidate = std::make_unique<Session>();
      *out_handle = encode_handle(index, slot.generation);
      slot.session = std::move(candidate);
      return ARENA_RESULT_OK;
    }
    return ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_scene3d_session_destroy_v5(
    arena_scene3d_session_handle_v5 handle) {
  try {
    Registry& value = registry();
    std::lock_guard<std::mutex> lock(value.mutex);
    Slot* slot = lookup(value, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    slot->session.reset();
    ++slot->generation;
    if (slot->generation == 0) ++slot->generation;
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

namespace latticewake::interop {
arena_result scene3d_session_publish_projection_v5(
    arena_scene3d_session_handle_v5 handle,
    const projection::ProjectionFrameV1& source,
    std::uint64_t expected_generation) noexcept {
  try {
    Registry& value = registry();
    std::lock_guard<std::mutex> lock(value.mutex);
    Slot* slot = lookup(value, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    Scene3dFrameV1 candidate{};
    if (render::scene3d::snapshot_projection_frame_v1(source, expected_generation,
                                                       candidate) != Scene3dError::None) {
      return ARENA_RESULT_RENDER_SOURCE_CHANGED;
    }
    slot->session->frame = candidate;
    slot->session->has_frame = true;
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}
}  // namespace latticewake::interop

extern "C" arena_result arena_scene3d_session_render_v5(
    arena_scene3d_session_handle_v5 handle,
    const arena_scene3d_render_request_v5* request,
    std::uint8_t* rgba_buffer, std::uint32_t rgba_buffer_bytes,
    arena_scene3d_render_receipt_v5* receipt_buffer,
    std::uint32_t receipt_buffer_bytes,
    std::uint32_t* out_required_rgba_bytes,
    std::uint32_t* out_required_receipt_bytes) {
  try {
    if (request == nullptr || out_required_rgba_bytes == nullptr ||
        out_required_receipt_bytes == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    if (!request_layout_valid(*request)) {
      return request->abi_version != ARENA_SCENE3D_ABI_VERSION_V5
                 ? ARENA_RESULT_UNSUPPORTED_ABI_VERSION
                 : ARENA_RESULT_INVALID_STRUCT_SIZE;
    }
    if (!request_values_valid(*request)) return ARENA_RESULT_INVALID_ARGUMENT;
    if (request->cancellation_requested != 0U) return ARENA_RESULT_RENDER_CANCELLED;
    Resolution resolution{};
    const ResolutionTier tier = tier_for(*request, resolution);
    std::uint32_t required_rgba = 0;
    if (resolution.width == 0 || !required_rgba_bytes(resolution,
                                                      request->requested_row_stride_bytes,
                                                      required_rgba)) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    constexpr std::uint32_t kReceiptBytes = sizeof(arena_scene3d_render_receipt_v5);
    if (overlap(rgba_buffer, rgba_buffer_bytes, receipt_buffer, receipt_buffer_bytes) ||
        overlap(rgba_buffer, rgba_buffer_bytes, out_required_rgba_bytes,
                sizeof(*out_required_rgba_bytes)) ||
        overlap(rgba_buffer, rgba_buffer_bytes, out_required_receipt_bytes,
                sizeof(*out_required_receipt_bytes)) ||
        overlap(receipt_buffer, receipt_buffer_bytes, out_required_rgba_bytes,
                sizeof(*out_required_rgba_bytes)) ||
        overlap(receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
                sizeof(*out_required_receipt_bytes)) ||
        overlap(out_required_rgba_bytes, sizeof(*out_required_rgba_bytes),
                out_required_receipt_bytes, sizeof(*out_required_receipt_bytes))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    if ((rgba_buffer == nullptr && rgba_buffer_bytes != 0) ||
        (receipt_buffer == nullptr && receipt_buffer_bytes != 0)) return ARENA_RESULT_INVALID_ARGUMENT;
    if (rgba_buffer_bytes < required_rgba || receipt_buffer_bytes < kReceiptBytes) {
      *out_required_rgba_bytes = required_rgba;
      *out_required_receipt_bytes = kReceiptBytes;
      return ARENA_RESULT_BUFFER_TOO_SMALL;
    }
    if (rgba_buffer == nullptr || receipt_buffer == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;

    Registry& value = registry();
    std::lock_guard<std::mutex> lock(value.mutex);
    Slot* slot = lookup(value, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    Session& session = *slot->session;
    if (!session.has_frame) return ARENA_RESULT_RENDER_SOURCE_CHANGED;

    const std::size_t pixels = static_cast<std::size_t>(resolution.width) * resolution.height;
    const std::size_t row_bytes = static_cast<std::size_t>(resolution.width) * 4U;
    session.staging_rgba.resize(pixels * 4U);
    session.visible_depth.resize(pixels);
    session.staging_depth.resize(pixels);
    Camera3d camera{};
    camera.projection = request->camera_projection == ARENA_SCENE3D_CAMERA_ORTHOGRAPHIC_V5
                            ? CameraProjection::Orthographic : CameraProjection::Perspective;
    camera.view = request->camera_view == ARENA_SCENE3D_CAMERA_FORWARD_COMFORT_V5
                      ? CameraView::ForwardComfort : CameraView::IsometricComfort;
    camera.field_of_view_degrees = request->field_of_view_degrees;
    camera.near_plane_units = request->near_plane_units;
    camera.far_plane_units = request->far_plane_units;
    camera.orthographic_span_units = request->orthographic_span_units;
    Scene3dTarget target{.rgba = rgba_buffer, .rgba_bytes = rgba_buffer_bytes,
                          .rgba_row_stride = request->requested_row_stride_bytes,
                          .staging_rgba = session.staging_rgba.data(),
                          .staging_rgba_bytes = session.staging_rgba.size(),
                          .staging_rgba_row_stride = row_bytes,
                          .depth = session.visible_depth.data(),
                          .depth_count = session.visible_depth.size(),
                          .staging_depth = session.staging_depth.data(),
                          .staging_depth_count = session.staging_depth.size(),
                          .width = resolution.width, .height = resolution.height};
    const auto rendered = value.renderer.render(session.frame, tier, camera, target);
    const arena_result render_result = map_renderer_error(rendered.receipt.error);
    if (render_result != ARENA_RESULT_OK) return render_result;
    arena_scene3d_render_receipt_v5 candidate{};
    candidate.struct_size = sizeof(candidate);
    candidate.abi_version = ARENA_SCENE3D_ABI_VERSION_V5;
    candidate.source_generation = session.frame.source_generation;
    candidate.simulation_tick = session.frame.simulation_tick;
    candidate.canonical_hash = session.frame.canonical_state_hash;
    candidate.projection_hash = session.frame.projection_hash;
    candidate.rgba_hash = rendered.receipt.stats.rgba_hash;
    candidate.width = resolution.width;
    candidate.height = resolution.height;
    candidate.row_stride_bytes = request->requested_row_stride_bytes;
    candidate.rgba_bytes = required_rgba;
    candidate.effective_detail = static_cast<std::uint32_t>(tier);
    candidate.effective_accessibility_flags =
        tier == ResolutionTier::Accessibility ? ARENA_SCENE3D_ACCESSIBILITY_HIGH_CONTRAST_V5 : 0U;
    candidate.segment_count = static_cast<std::uint32_t>(session.frame.segment_count);
    candidate.actor_count = static_cast<std::uint32_t>(session.frame.actor_count);
    candidate.cue_count = static_cast<std::uint32_t>(session.frame.cue_count);
    candidate.portal_preview_count = static_cast<std::uint32_t>(session.frame.portal_preview_count);
    candidate.reduced_fidelity = rendered.receipt.stats.reduced_fidelity ? 1U : 0U;
    candidate.spirv_dispatched = rendered.spirv_dispatched ? 1U : 0U;
    *out_required_rgba_bytes = required_rgba;
    *out_required_receipt_bytes = kReceiptBytes;
    std::memcpy(receipt_buffer, &candidate, sizeof(candidate));
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}
