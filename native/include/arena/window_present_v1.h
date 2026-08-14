#ifndef ARENA_WINDOW_PRESENT_V1_H
#define ARENA_WINDOW_PRESENT_V1_H

/*
 * Window/presentation owner ABI v1.
 *
 * This additive ABI owns only a noncanonical native-window presentation
 * lifecycle.  It neither receives simulation handles nor exposes Vulkan,
 * SDL, GPU, swapchain, image, queue, or allocator handles.  A platform host
 * supplies two opaque callbacks which may dynamically load SDL/Vulkan and
 * own those private handles.  The host must keep callback/context storage and
 * the borrowed native window alive until release_window succeeds.
 *
 * v1 deliberately has no direct-recording source ticket.  `present` admits a
 * generation-fenced, already-produced frame publication only; it does not
 * claim that a Scene3D GPU image can be recorded to the platform surface.
 * Until a later, separately admitted bridge supplies that ticket, consumers
 * must use the existing copied CPU RGBA upload route.
 *
 * Structs are host-ABI plain data (pack 8), not save/replay format.  Calls are
 * serialized internally. Callbacks run outside the owner registry lock behind
 * an owner-local transition fence; calls made from a callback, or against an
 * owner in transition, fail with ARENA_RESULT_RENDER_REJECTED.  C++ callback
 * exceptions are caught and become ARENA_RESULT_INTERNAL_FAILURE. C callbacks
 * must not use longjmp across this ABI. Every output is caller-owned. On any
 * non-OK return, output structs are unchanged.
 */

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_WINDOW_PRESENT_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_WINDOW_PRESENT_MAXIMUM_OWNERS_V1 UINT32_C(4)
#define ARENA_WINDOW_PRESENT_MAXIMUM_WIDTH_V1 UINT32_C(7680)
#define ARENA_WINDOW_PRESENT_MAXIMUM_HEIGHT_V1 UINT32_C(4320)
#define ARENA_WINDOW_PRESENT_MAXIMUM_FRAMES_IN_FLIGHT_V1 UINT32_C(3)

typedef uint64_t arena_window_present_owner_handle_v1;

/* Pin the callback convention for managed/native hosts without importing a
 * platform header. Public API functions use the platform C ABI; only injected
 * callbacks need this macro. */
#if defined(_WIN32)
#define ARENA_WINDOW_PRESENT_CALLBACK_V1 __stdcall
#else
#define ARENA_WINDOW_PRESENT_CALLBACK_V1
#endif

/* No DIRECT_RECORDING feature exists in v1 by design. */
#define ARENA_WINDOW_PRESENT_FEATURE_BORROWED_WINDOW_V1 UINT64_C(0x1)
#define ARENA_WINDOW_PRESENT_FEATURE_GENERATION_FENCING_V1 UINT64_C(0x2)
#define ARENA_WINDOW_PRESENT_FEATURE_DEVICE_LOSS_RECOVERY_V1 UINT64_C(0x4)
#define ARENA_WINDOW_PRESENT_FEATURE_CPU_UPLOAD_REQUIRED_V1 UINT64_C(0x8)

#define ARENA_WINDOW_PRESENT_STATE_EMPTY_V1 UINT32_C(0)
#define ARENA_WINDOW_PRESENT_STATE_READY_V1 UINT32_C(1)
#define ARENA_WINDOW_PRESENT_STATE_RESIZE_PENDING_V1 UINT32_C(2)
#define ARENA_WINDOW_PRESENT_STATE_MINIMIZED_V1 UINT32_C(3)
#define ARENA_WINDOW_PRESENT_STATE_DEVICE_LOST_V1 UINT32_C(4)

/* Opaque platform values are private to the supplied platform host. */
typedef struct arena_window_present_platform_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  void* context;
  /* Return nonzero only after a private platform surface/device context is
   * ready. `out_surface_ticket` must be nonzero and is never interpreted by
   * this ABI. This callback must not call this ABI. */
  uint32_t (ARENA_WINDOW_PRESENT_CALLBACK_V1 *create_surface)(
      void* context, uint64_t native_window_token,
      uint64_t native_window_generation, uint32_t width, uint32_t height,
      uint64_t* out_surface_ticket);
  /* Must release every private surface/device association represented by the
   * ticket before the borrowed window is destroyed. It must not call this ABI.
   */
  void (ARENA_WINDOW_PRESENT_CALLBACK_V1 *destroy_surface)(
      void* context, uint64_t surface_ticket);
} arena_window_present_platform_v1;

typedef struct arena_window_present_owner_config_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_window_present_platform_v1 platform;
  uint32_t maximum_width;
  uint32_t maximum_height;
  /* Reserved admission budget. v1 has no GPU queue, so this is validated and
   * retained for a later queue owner but does not schedule frames. */
  uint32_t maximum_frames_in_flight;
  uint32_t reserved_must_be_zero;
} arena_window_present_owner_config_v1;

typedef struct arena_window_present_window_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t native_window_token;
  uint64_t native_window_generation;
  uint32_t width;
  uint32_t height;
  uint32_t minimized;
  uint32_t reserved_must_be_zero;
} arena_window_present_window_v1;

typedef struct arena_window_present_frame_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t native_window_generation;
  uint64_t source_generation;
  uint64_t frame_sequence;
  uint32_t cancellation_requested;
  uint32_t reserved_must_be_zero;
} arena_window_present_frame_v1;

typedef struct arena_window_present_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t native_window_generation;
  uint64_t surface_generation;
  uint64_t source_generation;
  uint64_t frame_sequence;
  uint32_t state;
  uint32_t direct_recorded;
  uint32_t cpu_upload_required;
  uint32_t reserved_must_be_zero;
} arena_window_present_receipt_v1;

typedef struct arena_window_present_capabilities_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t feature_flags;
  uint32_t maximum_owners;
  uint32_t maximum_width;
  uint32_t maximum_height;
  uint32_t maximum_frames_in_flight;
  uint32_t direct_recording_source_ticket_available;
  uint32_t reserved_must_be_zero;
} arena_window_present_capabilities_v1;

arena_result arena_window_present_get_capabilities_v1(
    arena_window_present_capabilities_v1* out_capabilities);
arena_result arena_window_present_owner_create_v1(
    const arena_window_present_owner_config_v1* config,
    arena_window_present_owner_handle_v1* out_owner);

/* Bind calls the injected creator. The borrowed window remains caller-owned. */
arena_result arena_window_present_owner_bind_window_v1(
    arena_window_present_owner_handle_v1 owner,
    const arena_window_present_window_v1* window);

/* Resize/minimize changes are generation-fenced. A non-minimized resize enters
 * RESIZE_PENDING and requires recreate before publication resumes. */
arena_result arena_window_present_owner_resize_v1(
    arena_window_present_owner_handle_v1 owner,
    const arena_window_present_window_v1* window);
arena_result arena_window_present_owner_recreate_surface_v1(
    arena_window_present_owner_handle_v1 owner);
arena_result arena_window_present_owner_notify_device_lost_v1(
    arena_window_present_owner_handle_v1 owner);

/* Release must succeed before the host destroys its borrowed native window.
 * owner_destroy rejects an attached window; this prevents an accidental
 * teardown-after-window path. */
arena_result arena_window_present_owner_release_window_v1(
    arena_window_present_owner_handle_v1 owner, uint64_t native_window_token,
    uint64_t native_window_generation);
arena_result arena_window_present_owner_window_will_destroy_v1(
    arena_window_present_owner_handle_v1 owner, uint64_t native_window_token,
    uint64_t native_window_generation);
arena_result arena_window_present_owner_destroy_v1(
    arena_window_present_owner_handle_v1 owner);

/* Purely presentation admission. No GPU submission/direct surface recording is
 * performed in v1, and receipt.direct_recorded is always zero. */
arena_result arena_window_present_owner_present_v1(
    arena_window_present_owner_handle_v1 owner,
    const arena_window_present_frame_v1* frame,
    arena_window_present_receipt_v1* out_receipt);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#if defined(__cplusplus)
#define ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(condition, message) static_assert((condition), message)
#define ARENA_WINDOW_PRESENT_V1_ALIGNOF(type) alignof(type)
#else
#define ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(condition, message) _Static_assert((condition), message)
#define ARENA_WINDOW_PRESENT_V1_ALIGNOF(type) _Alignof(type)
#endif

ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(sizeof(arena_window_present_platform_v1) == 32,
                                      "window platform v1 size");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(sizeof(arena_window_present_owner_config_v1) == 56,
                                      "window owner config v1 size");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(sizeof(arena_window_present_window_v1) == 40,
                                      "window descriptor v1 size");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(sizeof(arena_window_present_frame_v1) == 40,
                                      "window frame v1 size");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(sizeof(arena_window_present_receipt_v1) == 56,
                                      "window receipt v1 size");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(sizeof(arena_window_present_capabilities_v1) == 40,
                                      "window capabilities v1 size");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(ARENA_WINDOW_PRESENT_V1_ALIGNOF(arena_window_present_platform_v1) == 8,
                                      "window platform v1 alignment");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(offsetof(arena_window_present_window_v1, native_window_token) == 8,
                                      "window token offset");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(offsetof(arena_window_present_frame_v1, source_generation) == 16,
                                      "frame source generation offset");
ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT(offsetof(arena_window_present_receipt_v1, surface_generation) == 16,
                                      "receipt surface generation offset");

#undef ARENA_WINDOW_PRESENT_V1_STATIC_ASSERT
#undef ARENA_WINDOW_PRESENT_V1_ALIGNOF

#endif  /* ARENA_WINDOW_PRESENT_V1_H */
