#ifndef ARENA_SCENE3D_V5_H
#define ARENA_SCENE3D_V5_H

/*
 * Additive Scene3D presentation ABI v5.
 *
 * This is deliberately a sibling of simulation.h, rather than an extension
 * of its private handle registry.  A Scene3D session owns only an immutable,
 * copied projection snapshot.  The integration owner must publish that copy
 * while it holds the canonical simulation handle lock; neither this ABI nor
 * a renderer call can enqueue a command, advance a tick, or retain canonical
 * storage.  See scene3d_session_publish_projection_v5() below.
 *
 * Layouts are host-ABI plain data (pack 8), not a save/replay wire format.
 * All output is caller-owned and no caller pointer is retained after return.
 */

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_SCENE3D_ABI_VERSION_V5 UINT32_C(5)
#define ARENA_SCENE3D_MAXIMUM_SESSIONS_V5 UINT32_C(4)

typedef uint64_t arena_scene3d_session_handle_v5;

/* Capability flags identify usable presentation routes, never canonical game
 * features.  CPU is always present; SPIR-V is set only after device parity. */
#define ARENA_SCENE3D_FEATURE_CPU_FALLBACK_V5 UINT64_C(0x0000000000000001)
#define ARENA_SCENE3D_FEATURE_ATOMIC_OUTPUT_V5 UINT64_C(0x0000000000000002)
#define ARENA_SCENE3D_FEATURE_CANCELLATION_V5 UINT64_C(0x0000000000000004)
#define ARENA_SCENE3D_FEATURE_SPIRV_CERTIFIED_V5 UINT64_C(0x0000000000000008)

#define ARENA_SCENE3D_DETAIL_FULL_V5 UINT32_C(0)
#define ARENA_SCENE3D_DETAIL_BALANCED_V5 UINT32_C(1)
#define ARENA_SCENE3D_DETAIL_PERFORMANCE_V5 UINT32_C(2)
#define ARENA_SCENE3D_DETAIL_ACCESSIBILITY_V5 UINT32_C(3)
#define ARENA_SCENE3D_DETAIL_MASK_V5(detail) (UINT32_C(1) << (detail))

#define ARENA_SCENE3D_CAMERA_ORTHOGRAPHIC_V5 UINT32_C(0)
#define ARENA_SCENE3D_CAMERA_PERSPECTIVE_V5 UINT32_C(1)
#define ARENA_SCENE3D_CAMERA_FORWARD_COMFORT_V5 UINT32_C(0)
#define ARENA_SCENE3D_CAMERA_ISOMETRIC_COMFORT_V5 UINT32_C(1)
#define ARENA_SCENE3D_CAMERA_MASK_V5(camera) (UINT32_C(1) << (camera))

#define ARENA_SCENE3D_ACCESSIBILITY_HIGH_CONTRAST_V5 UINT32_C(0x00000001)

typedef struct arena_scene3d_capabilities_v5 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_abi_version;
  uint32_t maximum_operational_dimension;
  uint64_t feature_flags;
  uint32_t minimum_width;
  uint32_t minimum_height;
  uint32_t maximum_width;
  uint32_t maximum_height;
  uint64_t maximum_rgba_bytes;
  uint32_t supported_detail_mask;
  uint32_t supported_camera_mask;
  uint32_t supported_accessibility_flags;
  uint32_t maximum_frames_in_flight;
  uint32_t preferred_width;
  uint32_t preferred_height;
} arena_scene3d_capabilities_v5;

typedef struct arena_scene3d_render_request_v5 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t requested_width;
  uint32_t requested_height;
  uint32_t requested_row_stride_bytes;
  uint32_t detail_preference;
  uint32_t accessibility_flags;
  uint32_t camera_projection;
  uint32_t camera_view;
  uint16_t field_of_view_degrees;
  uint16_t near_plane_units;
  uint16_t far_plane_units;
  uint16_t orthographic_span_units;
  uint32_t cancellation_requested;
  uint64_t camera_id;
  uint64_t camera_revision;
  uint64_t presentation_revision;
} arena_scene3d_render_request_v5;

typedef struct arena_scene3d_render_receipt_v5 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t source_generation;
  uint64_t simulation_tick;
  uint64_t canonical_hash;
  uint64_t projection_hash;
  uint64_t rgba_hash;
  uint32_t width;
  uint32_t height;
  uint32_t row_stride_bytes;
  uint32_t rgba_bytes;
  uint32_t effective_detail;
  uint32_t effective_accessibility_flags;
  uint32_t segment_count;
  uint32_t actor_count;
  uint32_t cue_count;
  uint32_t portal_preview_count;
  uint32_t reduced_fidelity;
  uint32_t spirv_dispatched;
} arena_scene3d_render_receipt_v5;

/* Writes only buffer/out_required.  On BUFFER_TOO_SMALL, only out_required
 * changes; all other errors leave caller storage untouched. */
arena_result arena_scene3d_get_capabilities_v5(
    arena_scene3d_capabilities_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);

arena_result arena_scene3d_session_create_v5(
    arena_scene3d_session_handle_v5* out_handle);
arena_result arena_scene3d_session_destroy_v5(
    arena_scene3d_session_handle_v5 handle);

/*
 * The required byte count is exactly (height - 1) * row_stride + 4 * width.
 * Extent is selected from the active CPU/device envelope and is never larger
 * than the request.  The supplied stride is never altered.  `rgba_buffer`,
 * `receipt_buffer`, and both required-size words must be disjoint.  On a
 * successful return, RGBA is a final copy; native depth/staging storage stays
 * private because this stable function signature does not expose a depth
 * pointer.  C# must publish its reusable upload slot only on success.
 */
arena_result arena_scene3d_session_render_v5(
    arena_scene3d_session_handle_v5 handle,
    const arena_scene3d_render_request_v5* request,
    uint8_t* rgba_buffer, uint32_t rgba_buffer_bytes,
    arena_scene3d_render_receipt_v5* receipt_buffer,
    uint32_t receipt_buffer_bytes,
    uint32_t* out_required_rgba_bytes,
    uint32_t* out_required_receipt_bytes);

#ifdef __cplusplus
}  /* extern "C" */

namespace latticewake::interop {
class ProjectionFrameV1BridgeTag;
}
namespace latticewake::projection {
class ProjectionFrameV1;
}
namespace latticewake::interop {
/* C++-only integration seam.  It snapshots a single already-published
 * ProjectionFrameV1 into the opaque presentation session.  Call this under
 * the canonical simulation handle lock, after obtaining its exact generation.
 * It neither aliases nor stores the source frame. */
[[nodiscard]] arena_result scene3d_session_publish_projection_v5(
    arena_scene3d_session_handle_v5 handle,
    const projection::ProjectionFrameV1& source,
    uint64_t expected_generation) noexcept;
}  // namespace latticewake::interop
#endif

#if defined(__cplusplus)
#define ARENA_SCENE3D_V5_STATIC_ASSERT(condition, message) static_assert((condition), message)
#define ARENA_SCENE3D_V5_ALIGNOF(type) alignof(type)
#else
#define ARENA_SCENE3D_V5_STATIC_ASSERT(condition, message) _Static_assert((condition), message)
#define ARENA_SCENE3D_V5_ALIGNOF(type) _Alignof(type)
#endif

ARENA_SCENE3D_V5_STATIC_ASSERT(sizeof(arena_scene3d_capabilities_v5) == 72,
                               "Scene3D capabilities v5 size");
ARENA_SCENE3D_V5_STATIC_ASSERT(sizeof(arena_scene3d_render_request_v5) == 72,
                               "Scene3D request v5 size");
ARENA_SCENE3D_V5_STATIC_ASSERT(sizeof(arena_scene3d_render_receipt_v5) == 96,
                               "Scene3D receipt v5 size");
ARENA_SCENE3D_V5_STATIC_ASSERT(ARENA_SCENE3D_V5_ALIGNOF(arena_scene3d_capabilities_v5) == 8,
                               "Scene3D capabilities v5 alignment");
ARENA_SCENE3D_V5_STATIC_ASSERT(ARENA_SCENE3D_V5_ALIGNOF(arena_scene3d_render_request_v5) == 8,
                               "Scene3D request v5 alignment");
ARENA_SCENE3D_V5_STATIC_ASSERT(ARENA_SCENE3D_V5_ALIGNOF(arena_scene3d_render_receipt_v5) == 8,
                               "Scene3D receipt v5 alignment");
ARENA_SCENE3D_V5_STATIC_ASSERT(offsetof(arena_scene3d_capabilities_v5, feature_flags) == 16,
                               "Scene3D capabilities v5 flags offset");
ARENA_SCENE3D_V5_STATIC_ASSERT(offsetof(arena_scene3d_capabilities_v5, maximum_rgba_bytes) == 40,
                               "Scene3D capabilities v5 RGBA budget offset");
ARENA_SCENE3D_V5_STATIC_ASSERT(offsetof(arena_scene3d_render_request_v5, cancellation_requested) == 44,
                               "Scene3D request v5 cancellation offset");
ARENA_SCENE3D_V5_STATIC_ASSERT(offsetof(arena_scene3d_render_request_v5, camera_id) == 48,
                               "Scene3D request v5 camera identity offset");
ARENA_SCENE3D_V5_STATIC_ASSERT(offsetof(arena_scene3d_render_receipt_v5, source_generation) == 8,
                               "Scene3D receipt v5 generation offset");
ARENA_SCENE3D_V5_STATIC_ASSERT(offsetof(arena_scene3d_render_receipt_v5, rgba_bytes) == 60,
                               "Scene3D receipt v5 RGBA size offset");
ARENA_SCENE3D_V5_STATIC_ASSERT(offsetof(arena_scene3d_render_receipt_v5, spirv_dispatched) == 92,
                               "Scene3D receipt v5 SPIR-V offset");

#undef ARENA_SCENE3D_V5_STATIC_ASSERT
#undef ARENA_SCENE3D_V5_ALIGNOF

#endif  /* ARENA_SCENE3D_V5_H */
