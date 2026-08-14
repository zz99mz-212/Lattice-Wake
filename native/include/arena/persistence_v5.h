#ifndef ARENA_PERSISTENCE_V5_H
#define ARENA_PERSISTENCE_V5_H

#include <stddef.h>
#include <stdint.h>

/*
 * Stable C ABI v5 for portable persistence artifacts.
 *
 * This ABI owns no filesystem paths, allocators, callbacks, or pointers into
 * simulation state.  A successful create copies the supplied artifact bytes,
 * then the native persistence codec cold-validates them.  A session is an
 * immutable, process-local artifact cache: it is not a second mutable
 * Simulation authority and cannot advance, submit commands, or alter the
 * recovered state.  Byte exports are copied to caller-owned storage.
 *
 * The current v1-v4 simulation registry deliberately has no public
 * base-state-export/import hook.  Therefore this standalone v5 surface cannot
 * bind an arena_simulation_handle without a root-owned bridge.  That bridge
 * must (1) serialize the owning simulation, (2) export its CanonicalBaseState,
 * (3) construct the ResumableSave and invoke this ABI's artifact encoder, and
 * (4) on load materialize a private candidate and call Simulation import only
 * after validation.  It must not expose registry storage or make a second
 * mutable authority.  Until that bridge is added, callers reach v5 by passing
 * portable save/replay bytes obtained from the engine persistence service.
 *
 * All structs below are host-ABI PODs, not artifact wire bytes.  Artifact
 * bytes remain explicitly little-endian and are versioned by the native
 * persistence layer.  Returned output structs carry their own struct_size and
 * abi_version.  Functions are serialized internally and may be called from
 * any thread; no function may be re-entered through a callback (none exist).
 * Handles use high 32-bit nonzero generation and low 32-bit one-based slot;
 * consumers must never decode them.  Destroy invalidates a handle before the
 * call returns, and an old generation always returns INVALID_HANDLE.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_PERSISTENCE_ABI_VERSION_V5 UINT32_C(5)
#define ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5 (UINT32_C(8) * UINT32_C(1024) * UINT32_C(1024) + UINT32_C(256))
#define ARENA_PERSISTENCE_MAX_LIVE_SESSIONS_V5 UINT32_C(64)
#define ARENA_PERSISTENCE_HANDLE_GENERATION_SHIFT_V5 UINT32_C(32)

typedef uint64_t arena_persistence_session_v5;
typedef uint32_t arena_persistence_result_v5;

#define ARENA_PERSISTENCE_RESULT_OK_V5 UINT32_C(0)
#define ARENA_PERSISTENCE_RESULT_INVALID_ARGUMENT_V5 UINT32_C(1)
#define ARENA_PERSISTENCE_RESULT_UNSUPPORTED_ABI_VERSION_V5 UINT32_C(2)
#define ARENA_PERSISTENCE_RESULT_INVALID_STRUCT_SIZE_V5 UINT32_C(3)
#define ARENA_PERSISTENCE_RESULT_BUFFER_TOO_SMALL_V5 UINT32_C(4)
#define ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5 UINT32_C(5)
#define ARENA_PERSISTENCE_RESULT_INVALID_ARTIFACT_V5 UINT32_C(6)
#define ARENA_PERSISTENCE_RESULT_UNSUPPORTED_ARTIFACT_V5 UINT32_C(7)
#define ARENA_PERSISTENCE_RESULT_OUTPUT_OVERLAP_V5 UINT32_C(8)
#define ARENA_PERSISTENCE_RESULT_HANDLE_CAPACITY_EXHAUSTED_V5 UINT32_C(9)
#define ARENA_PERSISTENCE_RESULT_WRONG_ARTIFACT_KIND_V5 UINT32_C(10)
#define ARENA_PERSISTENCE_RESULT_ALLOCATION_FAILURE_V5 UINT32_C(11)
#define ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5 UINT32_C(12)

typedef uint32_t arena_persistence_kind_v5;
#define ARENA_PERSISTENCE_KIND_RESUMABLE_SAVE_V5 UINT32_C(1)
#define ARENA_PERSISTENCE_KIND_REPLAY_V5 UINT32_C(2)

#define ARENA_PERSISTENCE_FEATURE_CALLER_OWNED_BUFFERS_V5 UINT64_C(0x0001)
#define ARENA_PERSISTENCE_FEATURE_COLD_RESTORE_VALIDATION_V5 UINT64_C(0x0002)
#define ARENA_PERSISTENCE_FEATURE_COLD_REPLAY_VALIDATION_V5 UINT64_C(0x0004)
#define ARENA_PERSISTENCE_FEATURE_NO_FILESYSTEM_V5 UINT64_C(0x0008)

typedef struct arena_persistence_capabilities_v5 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_artifact_bytes;
  uint32_t maximum_live_sessions;
  uint64_t feature_flags;
  uint64_t reserved_must_be_zero;
} arena_persistence_capabilities_v5;

/* A copied public verification receipt.  No secret PRNG, topology container,
 * unobserved actor, or mutable Simulation storage is exposed. */
typedef struct arena_persistence_restore_receipt_v5 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t artifact_kind;
  uint32_t restored;
  uint64_t tick;
  uint64_t canonical_hash;
  uint64_t artifact_bytes;
  uint64_t reserved_must_be_zero;
} arena_persistence_restore_receipt_v5;

#define ARENA_PERSISTENCE_CAPABILITIES_V5_SIZE UINT32_C(32)
#define ARENA_PERSISTENCE_CAPABILITIES_V5_ALIGN UINT32_C(8)
#define ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_MAXIMUM_ARTIFACT_BYTES UINT32_C(8)
#define ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_MAXIMUM_LIVE_SESSIONS UINT32_C(12)
#define ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_FEATURE_FLAGS UINT32_C(16)
#define ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_RESERVED UINT32_C(24)

#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_SIZE UINT32_C(48)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_ALIGN UINT32_C(8)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_ARTIFACT_KIND UINT32_C(8)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_RESTORED UINT32_C(12)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_TICK UINT32_C(16)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_CANONICAL_HASH UINT32_C(24)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_ARTIFACT_BYTES UINT32_C(32)
#define ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_RESERVED UINT32_C(40)

/* On BUFFER_TOO_SMALL, out_required_bytes receives the exact byte count and
 * byte_buffer remains untouched. byte_buffer may be NULL only with capacity
 * zero. out_required_bytes must be non-NULL and must not overlap byte_buffer.
 * Every successful copy is complete before return; the returned bytes never
 * alias an internal artifact or caller input. */
arena_persistence_result_v5 arena_persistence_get_capabilities_v5(
    arena_persistence_capabilities_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required_bytes);

/* Creates an immutable v5 session from a copied, cold-validated artifact.
 * bytes must be non-NULL and 1..ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5.
 * out_session must not overlap bytes. */
arena_persistence_result_v5 arena_persistence_create_from_resumable_v5(
    const uint8_t* bytes, uint32_t byte_count,
    arena_persistence_session_v5* out_session);
arena_persistence_result_v5 arena_persistence_create_from_replay_v5(
    const uint8_t* bytes, uint32_t byte_count,
    arena_persistence_session_v5* out_session);
arena_persistence_result_v5 arena_persistence_destroy_v5(
    arena_persistence_session_v5 session);

/* Exports exactly the copied portable input artifact after it passed cold
 * validation. Calling the save export on a replay (or vice versa) fails
 * WRONG_ARTIFACT_KIND and writes no caller buffer. */
arena_persistence_result_v5 arena_persistence_copy_resumable_bytes_v5(
    arena_persistence_session_v5 session, uint8_t* byte_buffer,
    uint32_t byte_buffer_bytes, uint32_t* out_required_bytes);
arena_persistence_result_v5 arena_persistence_copy_replay_bytes_v5(
    arena_persistence_session_v5 session, uint8_t* byte_buffer,
    uint32_t byte_buffer_bytes, uint32_t* out_required_bytes);

/* Publishes a fixed copied receipt for the already cold-validated artifact.
 * A resumable receipt reports the imported canonical base state's tick/hash;
 * a replay receipt reports replay_cold's terminal snapshot. */
arena_persistence_result_v5 arena_persistence_copy_restore_receipt_v5(
    arena_persistence_session_v5 session,
    arena_persistence_restore_receipt_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required_bytes);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#if defined(__cplusplus)
#define ARENA_PERSISTENCE_STATIC_ASSERT_V5(condition, message) static_assert((condition), message)
#define ARENA_PERSISTENCE_ALIGNOF_V5(type) alignof(type)
#else
#define ARENA_PERSISTENCE_STATIC_ASSERT_V5(condition, message) _Static_assert((condition), message)
#define ARENA_PERSISTENCE_ALIGNOF_V5(type) _Alignof(type)
#endif

ARENA_PERSISTENCE_STATIC_ASSERT_V5(sizeof(arena_persistence_session_v5) == 8, "v5 handle width");
ARENA_PERSISTENCE_STATIC_ASSERT_V5(sizeof(arena_persistence_result_v5) == 4, "v5 result width");
ARENA_PERSISTENCE_STATIC_ASSERT_V5(sizeof(arena_persistence_capabilities_v5) == ARENA_PERSISTENCE_CAPABILITIES_V5_SIZE, "v5 capabilities size");
ARENA_PERSISTENCE_STATIC_ASSERT_V5(ARENA_PERSISTENCE_ALIGNOF_V5(arena_persistence_capabilities_v5) == ARENA_PERSISTENCE_CAPABILITIES_V5_ALIGN, "v5 capabilities alignment");
ARENA_PERSISTENCE_STATIC_ASSERT_V5(offsetof(arena_persistence_capabilities_v5, feature_flags) == ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_FEATURE_FLAGS, "v5 capabilities feature offset");
ARENA_PERSISTENCE_STATIC_ASSERT_V5(sizeof(arena_persistence_restore_receipt_v5) == ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_SIZE, "v5 receipt size");
ARENA_PERSISTENCE_STATIC_ASSERT_V5(ARENA_PERSISTENCE_ALIGNOF_V5(arena_persistence_restore_receipt_v5) == ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_ALIGN, "v5 receipt alignment");
ARENA_PERSISTENCE_STATIC_ASSERT_V5(offsetof(arena_persistence_restore_receipt_v5, canonical_hash) == ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_CANONICAL_HASH, "v5 receipt hash offset");

#undef ARENA_PERSISTENCE_STATIC_ASSERT_V5
#undef ARENA_PERSISTENCE_ALIGNOF_V5

#endif  /* ARENA_PERSISTENCE_V5_H */
