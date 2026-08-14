#ifndef ARENA_D6_ATOMIC_STORE_V1_H
#define ARENA_D6_ATOMIC_STORE_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_D6_ATOMIC_STORE_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_D6_ATOMIC_STORE_MAX_ARTIFACT_BYTES_V1 UINT32_C(14745856)
#define ARENA_D6_ATOMIC_STORE_MAX_PATH_BYTES_V1 UINT32_C(4096)
#define ARENA_D6_ATOMIC_STORE_MAX_LIVE_SESSIONS_V1 UINT32_C(16)

typedef uint64_t arena_d6_atomic_store_handle_v1;
typedef uint32_t arena_d6_atomic_store_result_v1;

#define ARENA_D6_ATOMIC_STORE_RESULT_OK_V1 UINT32_C(0)
#define ARENA_D6_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1 UINT32_C(1)
#define ARENA_D6_ATOMIC_STORE_RESULT_UNSUPPORTED_ABI_VERSION_V1 UINT32_C(2)
#define ARENA_D6_ATOMIC_STORE_RESULT_INVALID_STRUCT_SIZE_V1 UINT32_C(3)
#define ARENA_D6_ATOMIC_STORE_RESULT_BUFFER_TOO_SMALL_V1 UINT32_C(4)
#define ARENA_D6_ATOMIC_STORE_RESULT_INVALID_HANDLE_V1 UINT32_C(5)
#define ARENA_D6_ATOMIC_STORE_RESULT_OUTPUT_OVERLAP_V1 UINT32_C(6)
#define ARENA_D6_ATOMIC_STORE_RESULT_HANDLE_CAPACITY_EXHAUSTED_V1 UINT32_C(7)
#define ARENA_D6_ATOMIC_STORE_RESULT_CANCELLED_V1 UINT32_C(8)
#define ARENA_D6_ATOMIC_STORE_RESULT_EMPTY_V1 UINT32_C(9)
#define ARENA_D6_ATOMIC_STORE_RESULT_BUSY_V1 UINT32_C(10)
#define ARENA_D6_ATOMIC_STORE_RESULT_PERMISSION_DENIED_V1 UINT32_C(11)
#define ARENA_D6_ATOMIC_STORE_RESULT_NO_SPACE_V1 UINT32_C(12)
#define ARENA_D6_ATOMIC_STORE_RESULT_UNSAFE_ENTRY_V1 UINT32_C(13)
#define ARENA_D6_ATOMIC_STORE_RESULT_IO_FAILURE_V1 UINT32_C(14)
#define ARENA_D6_ATOMIC_STORE_RESULT_VERIFICATION_FAILED_V1 UINT32_C(15)
#define ARENA_D6_ATOMIC_STORE_RESULT_RECOVERY_REQUIRED_V1 UINT32_C(16)
#define ARENA_D6_ATOMIC_STORE_RESULT_UNRECOVERABLE_V1 UINT32_C(17)
#define ARENA_D6_ATOMIC_STORE_RESULT_ALLOCATION_FAILURE_V1 UINT32_C(18)
#define ARENA_D6_ATOMIC_STORE_RESULT_UNSUPPORTED_PLATFORM_V1 UINT32_C(19)
#define ARENA_D6_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1 UINT32_C(20)

typedef uint32_t arena_d6_atomic_store_recovery_action_v1;
#define ARENA_D6_ATOMIC_STORE_RECOVERY_NONE_V1 UINT32_C(0)
#define ARENA_D6_ATOMIC_STORE_RECOVERY_FINALIZED_NEW_V1 UINT32_C(1)
#define ARENA_D6_ATOMIC_STORE_RECOVERY_PUBLISHED_PENDING_V1 UINT32_C(2)
#define ARENA_D6_ATOMIC_STORE_RECOVERY_RESTORED_PREVIOUS_V1 UINT32_C(3)
#define ARENA_D6_ATOMIC_STORE_RECOVERY_ROLLED_BACK_OLD_CURRENT_V1 UINT32_C(4)
#define ARENA_D6_ATOMIC_STORE_RECOVERY_REMOVED_ORPHAN_V1 UINT32_C(5)

#define ARENA_D6_ATOMIC_STORE_FEATURE_PRODUCT_VALIDATED_LWD6_V1 UINT64_C(0x0001)
#define ARENA_D6_ATOMIC_STORE_FEATURE_CRASH_RECOVERY_V1 UINT64_C(0x0002)
#define ARENA_D6_ATOMIC_STORE_FEATURE_PREVIOUS_RETENTION_V1 UINT64_C(0x0004)
#define ARENA_D6_ATOMIC_STORE_FEATURE_CANCELLATION_V1 UINT64_C(0x0008)
#define ARENA_D6_ATOMIC_STORE_FEATURE_LINUX_SECURE_DIRECTORY_V1 UINT64_C(0x0010)
#define ARENA_D6_ATOMIC_STORE_OPEN_CREATE_FINAL_DIRECTORY_V1 UINT32_C(0x0001)

typedef struct arena_d6_atomic_store_capabilities_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_artifact_bytes;
  uint32_t maximum_path_bytes;
  uint32_t maximum_live_sessions;
  uint32_t reserved_must_be_zero;
  uint64_t feature_flags;
} arena_d6_atomic_store_capabilities_v1;

typedef struct arena_d6_atomic_store_open_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  const uint8_t *absolute_path_utf8;
  uint32_t absolute_path_byte_count;
  uint32_t cancellation_requested;
  uint32_t flags;
  uint32_t reserved_must_be_zero;
} arena_d6_atomic_store_open_request_v1;

typedef struct arena_d6_atomic_store_operation_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t cancellation_requested;
  uint32_t reserved_must_be_zero;
} arena_d6_atomic_store_operation_request_v1;

typedef struct arena_d6_atomic_store_persist_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  const uint8_t *artifact_bytes;
  uint32_t artifact_byte_count;
  uint32_t cancellation_requested;
  uint64_t reserved_must_be_zero;
} arena_d6_atomic_store_persist_request_v1;

typedef struct arena_d6_atomic_store_commit_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t transaction;
  uint64_t new_digest;
  uint64_t previous_digest;
  uint64_t bytes_written;
  uint32_t cancellation_deferred;
  uint32_t reserved_must_be_zero;
} arena_d6_atomic_store_commit_receipt_v1;

typedef struct arena_d6_atomic_store_recovery_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d6_atomic_store_recovery_action_v1 action;
  uint32_t previous_retained;
  uint64_t selected_digest;
  uint64_t reserved_must_be_zero;
} arena_d6_atomic_store_recovery_receipt_v1;

typedef struct arena_d6_atomic_store_load_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t d6_canonical_hash;
  uint64_t artifact_bytes;
  uint64_t reserved_must_be_zero;
} arena_d6_atomic_store_load_receipt_v1;

arena_d6_atomic_store_result_v1 arena_d6_atomic_store_get_capabilities_v1(
    arena_d6_atomic_store_capabilities_v1 *buffer, uint32_t buffer_bytes,
    uint32_t *out_required_bytes);
arena_d6_atomic_store_result_v1 arena_d6_atomic_store_open_v1(
    const arena_d6_atomic_store_open_request_v1 *request,
    arena_d6_atomic_store_handle_v1 *out_handle);
arena_d6_atomic_store_result_v1
arena_d6_atomic_store_destroy_v1(arena_d6_atomic_store_handle_v1 handle);
arena_d6_atomic_store_result_v1 arena_d6_atomic_store_persist_v1(
    arena_d6_atomic_store_handle_v1 handle,
    const arena_d6_atomic_store_persist_request_v1 *request,
    arena_d6_atomic_store_commit_receipt_v1 *receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t *out_required_receipt_bytes);
arena_d6_atomic_store_result_v1 arena_d6_atomic_store_recover_v1(
    arena_d6_atomic_store_handle_v1 handle,
    const arena_d6_atomic_store_operation_request_v1 *request,
    arena_d6_atomic_store_recovery_receipt_v1 *receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t *out_required_receipt_bytes);
arena_d6_atomic_store_result_v1 arena_d6_atomic_store_copy_current_v1(
    arena_d6_atomic_store_handle_v1 handle,
    const arena_d6_atomic_store_operation_request_v1 *request,
    uint8_t *artifact_buffer, uint32_t artifact_buffer_bytes,
    arena_d6_atomic_store_load_receipt_v1 *receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t *out_required_artifact_bytes,
    uint32_t *out_required_receipt_bytes);

#ifdef __cplusplus
}
#endif

#if defined(__cplusplus)
#define ARENA_D6_ATOMIC_STORE_ASSERT_V1(c, m) static_assert((c), m)
#else
#define ARENA_D6_ATOMIC_STORE_ASSERT_V1(c, m) _Static_assert((c), m)
#endif
ARENA_D6_ATOMIC_STORE_ASSERT_V1(sizeof(arena_d6_atomic_store_capabilities_v1) ==
                                    32,
                                "capabilities size");
ARENA_D6_ATOMIC_STORE_ASSERT_V1(sizeof(arena_d6_atomic_store_open_request_v1) ==
                                    32,
                                "open request size");
ARENA_D6_ATOMIC_STORE_ASSERT_V1(
    sizeof(arena_d6_atomic_store_operation_request_v1) == 16,
    "operation request size");
ARENA_D6_ATOMIC_STORE_ASSERT_V1(
    sizeof(arena_d6_atomic_store_persist_request_v1) == 32,
    "persist request size");
ARENA_D6_ATOMIC_STORE_ASSERT_V1(
    sizeof(arena_d6_atomic_store_commit_receipt_v1) == 48,
    "commit receipt size");
ARENA_D6_ATOMIC_STORE_ASSERT_V1(
    sizeof(arena_d6_atomic_store_recovery_receipt_v1) == 32,
    "recovery receipt size");
ARENA_D6_ATOMIC_STORE_ASSERT_V1(sizeof(arena_d6_atomic_store_load_receipt_v1) ==
                                    32,
                                "load receipt size");
#undef ARENA_D6_ATOMIC_STORE_ASSERT_V1

#endif
