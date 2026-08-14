#ifndef ARENA_REPLAY_PLAYER_V1_H
#define ARENA_REPLAY_PLAYER_V1_H

#include <stddef.h>
#include <stdint.h>

/*
 * Stable C ABI v1 for native replay playback. The process-local opaque handle
 * owns a private ReplayPlayerV1 and never aliases a live Simulation, artifact
 * bytes, or caller memory. All output is copied to caller-owned storage; no
 * callbacks, allocation ownership, filesystem, or thread handoff exists.
 *
 * Calls are serialized by the registry. Handles have a nonzero high 32-bit
 * generation and one-based low 32-bit slot; consumers must not decode them.
 * Destroy invalidates the handle before returning. Artifact bytes are decoded
 * by the native replay contract; they remain explicitly little-endian even
 * though the structures below are host-ABI plain data.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_REPLAY_PLAYER_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_REPLAY_PLAYER_MAX_ARTIFACT_BYTES_V1 \
  (UINT32_C(8) * UINT32_C(1024) * UINT32_C(1024) + UINT32_C(256))
#define ARENA_REPLAY_PLAYER_MAX_LIVE_SESSIONS_V1 UINT32_C(16)
#define ARENA_REPLAY_PLAYER_HANDLE_GENERATION_SHIFT_V1 UINT32_C(32)

typedef uint64_t arena_replay_player_handle_v1;
typedef uint32_t arena_replay_player_result_v1;

#define ARENA_REPLAY_PLAYER_RESULT_OK_V1 UINT32_C(0)
#define ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1 UINT32_C(1)
#define ARENA_REPLAY_PLAYER_RESULT_UNSUPPORTED_ABI_VERSION_V1 UINT32_C(2)
#define ARENA_REPLAY_PLAYER_RESULT_INVALID_STRUCT_SIZE_V1 UINT32_C(3)
#define ARENA_REPLAY_PLAYER_RESULT_BUFFER_TOO_SMALL_V1 UINT32_C(4)
#define ARENA_REPLAY_PLAYER_RESULT_INVALID_HANDLE_V1 UINT32_C(5)
#define ARENA_REPLAY_PLAYER_RESULT_OUTPUT_OVERLAP_V1 UINT32_C(6)
#define ARENA_REPLAY_PLAYER_RESULT_HANDLE_CAPACITY_EXHAUSTED_V1 UINT32_C(7)
#define ARENA_REPLAY_PLAYER_RESULT_CANCELLED_V1 UINT32_C(8)
#define ARENA_REPLAY_PLAYER_RESULT_REPLAY_REJECTED_V1 UINT32_C(9)
#define ARENA_REPLAY_PLAYER_RESULT_REPLAY_DIVERGED_V1 UINT32_C(10)
#define ARENA_REPLAY_PLAYER_RESULT_LIMIT_EXCEEDED_V1 UINT32_C(11)
#define ARENA_REPLAY_PLAYER_RESULT_ALLOCATION_FAILURE_V1 UINT32_C(12)
#define ARENA_REPLAY_PLAYER_RESULT_D4_PROJECTION_UNAVAILABLE_V1 UINT32_C(13)
#define ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1 UINT32_C(14)

typedef uint32_t arena_replay_player_status_v1;
#define ARENA_REPLAY_PLAYER_STATUS_READY_V1 UINT32_C(0)
#define ARENA_REPLAY_PLAYER_STATUS_ADVANCED_V1 UINT32_C(1)
#define ARENA_REPLAY_PLAYER_STATUS_TERMINAL_V1 UINT32_C(2)

typedef uint32_t arena_replay_player_operation_v1;
#define ARENA_REPLAY_PLAYER_OPERATION_NONE_V1 UINT32_C(0)
#define ARENA_REPLAY_PLAYER_OPERATION_D4_TICK_V1 UINT32_C(1)
#define ARENA_REPLAY_PLAYER_OPERATION_D5_CUTOVER_V1 UINT32_C(2)
#define ARENA_REPLAY_PLAYER_OPERATION_D5_INTENT_V1 UINT32_C(3)

#define ARENA_REPLAY_PLAYER_FEATURE_CALLER_OWNED_BUFFERS_V1 UINT64_C(0x0001)
#define ARENA_REPLAY_PLAYER_FEATURE_CANCELLATION_V1 UINT64_C(0x0002)
#define ARENA_REPLAY_PLAYER_FEATURE_D4_PROJECTION_COPY_V1 UINT64_C(0x0004)
#define ARENA_REPLAY_PLAYER_FEATURE_D5_REPLAY_ORDERING_V1 UINT64_C(0x0008)

typedef struct arena_replay_player_capabilities_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_artifact_bytes;
  uint32_t maximum_live_sessions;
  uint32_t maximum_replay_operations;
  uint32_t reserved_must_be_zero;
  uint64_t feature_flags;
} arena_replay_player_capabilities_v1;

typedef struct arena_replay_player_create_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  const uint8_t* replay_bytes;
  uint32_t replay_byte_count;
  uint32_t cancellation_requested;
  uint64_t reserved_must_be_zero;
} arena_replay_player_create_request_v1;

typedef struct arena_replay_player_operation_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t cancellation_requested;
  uint32_t reserved_must_be_zero;
} arena_replay_player_operation_request_v1;

typedef struct arena_replay_player_load_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_replay_player_status_v1 status;
  uint32_t reserved_must_be_zero;
  uint64_t d4_tick_count;
  uint64_t d5_intent_count;
  uint64_t terminal_canonical_hash;
  uint64_t accepted_input_bytes;
  uint64_t maximum_retained_replay_bytes;
} arena_replay_player_load_receipt_v1;

typedef struct arena_replay_player_step_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_replay_player_status_v1 status;
  arena_replay_player_operation_v1 operation;
  uint64_t operation_index;
  uint64_t canonical_hash;
  uint32_t terminal;
  uint32_t reserved_must_be_zero;
} arena_replay_player_step_receipt_v1;

/* A copied bounded consumer state. In D5, axes 0..3 remain the legacy
 * visible axes; consumers use dimension and hash rather than inventing x5. */
typedef struct arena_replay_player_snapshot_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t tick;
  uint64_t canonical_hash;
  uint32_t dimension;
  uint32_t player_phase;
  int64_t player_axes[4];
  int64_t ghost_axes[4];
  int32_t ghost_vitality_milliunits;
  uint32_t ghost_status_count;
  uint32_t combat_event_count;
  uint32_t causal_event_count;
  uint64_t universe_ticks;
  uint64_t proper_subticks;
  uint64_t last_causal_observation_tick;
} arena_replay_player_snapshot_v1;

/* D4-only projection copy. D5 returns D4_PROJECTION_UNAVAILABLE and does not
 * modify the output, preventing a stale D4 frame from being relabeled D5. */
typedef struct arena_replay_player_d4_projection_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t observation_tick;
  uint64_t canonical_hash;
  uint32_t dimension;
  uint32_t visible_actor_count;
  int64_t player_spatial_axes[3];
  int64_t ghost_spatial_axes[3];
  int64_t player_hidden_axis;
  int64_t ghost_hidden_axis;
  uint64_t disclosure_flags;
} arena_replay_player_d4_projection_v1;

/* Every output has size negotiation. out_required_bytes is mandatory and
 * disjoint from the output buffer. On BUFFER_TOO_SMALL only that word is
 * written. On all other failures the buffer and required word stay unchanged.
 * Create additionally requires request/replay bytes, handle, receipt, and
 * required word to be disjoint. */
arena_replay_player_result_v1 arena_replay_player_get_capabilities_v1(
    arena_replay_player_capabilities_v1* buffer, uint32_t buffer_bytes,
    uint32_t* out_required_bytes);
arena_replay_player_result_v1 arena_replay_player_create_v1(
    const arena_replay_player_create_request_v1* request,
    arena_replay_player_handle_v1* out_handle,
    arena_replay_player_load_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);
arena_replay_player_result_v1 arena_replay_player_destroy_v1(
    arena_replay_player_handle_v1 handle);
arena_replay_player_result_v1 arena_replay_player_advance_v1(
    arena_replay_player_handle_v1 handle,
    const arena_replay_player_operation_request_v1* request,
    arena_replay_player_step_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);
arena_replay_player_result_v1 arena_replay_player_restart_v1(
    arena_replay_player_handle_v1 handle,
    const arena_replay_player_operation_request_v1* request,
    arena_replay_player_load_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);
arena_replay_player_result_v1 arena_replay_player_copy_snapshot_v1(
    arena_replay_player_handle_v1 handle,
    arena_replay_player_snapshot_v1* buffer, uint32_t buffer_bytes,
    uint32_t* out_required_bytes);
arena_replay_player_result_v1 arena_replay_player_copy_d4_projection_v1(
    arena_replay_player_handle_v1 handle,
    arena_replay_player_d4_projection_v1* buffer, uint32_t buffer_bytes,
    uint32_t* out_required_bytes);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#if defined(__cplusplus)
#define ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(condition, message) static_assert((condition), message)
#define ARENA_REPLAY_PLAYER_ALIGNOF_V1(type) alignof(type)
#else
#define ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(condition, message) _Static_assert((condition), message)
#define ARENA_REPLAY_PLAYER_ALIGNOF_V1(type) _Alignof(type)
#endif

ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_handle_v1) == 8, "replay handle width");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_capabilities_v1) == 32, "capabilities size");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_create_request_v1) == 32, "create request size");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_operation_request_v1) == 16, "operation request size");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_load_receipt_v1) == 56, "load receipt size");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_step_receipt_v1) == 40, "step receipt size");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_snapshot_v1) == 136, "snapshot size");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(sizeof(arena_replay_player_d4_projection_v1) == 104, "projection size");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(ARENA_REPLAY_PLAYER_ALIGNOF_V1(arena_replay_player_load_receipt_v1) == 8, "receipt alignment");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(offsetof(arena_replay_player_step_receipt_v1, canonical_hash) == 24, "step hash offset");
ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1(offsetof(arena_replay_player_snapshot_v1, player_axes) == 32, "snapshot axes offset");

#undef ARENA_REPLAY_PLAYER_STATIC_ASSERT_V1
#undef ARENA_REPLAY_PLAYER_ALIGNOF_V1

#endif  /* ARENA_REPLAY_PLAYER_V1_H */
