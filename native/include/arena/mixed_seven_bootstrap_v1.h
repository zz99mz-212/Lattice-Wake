#ifndef ARENA_MIXED_SEVEN_BOOTSTRAP_V1_H
#define ARENA_MIXED_SEVEN_BOOTSTRAP_V1_H

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

/*
 * MixedSeven production bootstrap ABI v1.
 *
 * This host-ABI request is not a save, replay, catalog, law, climate, or
 * simulation-state encoding. The caller supplies only its absolute installed
 * content root, session identity/seed, a closed user opt-in policy, and
 * cancellation. Native code descriptor-loads the content-addressed MSV2
 * publication, resolves the active D4 environment, and atomically publishes
 * the resulting Simulation through the existing opaque-handle registry.
 *
 * The caller owns request and outputs for the call. Native retains neither
 * input memory nor callbacks. Calls may be made from any thread; registry
 * publication is serialized. On non-READY both output objects are untouched.
 * Returned handles are destroyed exclusively with arena_simulation_destroy.
 * All integer scalars use host ABI layout; MSV2 bytes are independently
 * canonical and validated by the native reader.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_MIXED_SEVEN_BOOTSTRAP_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_REQUEST_BYTES_V1 UINT32_C(4136)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_HANDOFF_BYTES_V1 UINT32_C(120)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V1 UINT32_C(4096)

typedef uint32_t arena_mixed_seven_bootstrap_status_v1;
#define ARENA_MIXED_SEVEN_BOOTSTRAP_READY_V1 UINT32_C(0)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_INVALID_REQUEST_V1 UINT32_C(1)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_CANCELLED_V1 UINT32_C(2)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_REJECTED_V1 UINT32_C(3)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_PUBLICATION_REJECTED_V1 UINT32_C(4)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_TAMPERED_V1 UINT32_C(5)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_READER_REJECTED_V1 UINT32_C(6)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_BINDING_REJECTED_V1 UINT32_C(7)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_ENVIRONMENT_REJECTED_V1 UINT32_C(8)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_ASSEMBLY_REJECTED_V1 UINT32_C(9)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_IMPORT_REJECTED_V1 UINT32_C(10)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_ALLOCATION_FAILURE_V1 UINT32_C(11)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_HANDLE_CAPACITY_V1 UINT32_C(12)
#define ARENA_MIXED_SEVEN_BOOTSTRAP_HANDLE_PUBLICATION_REJECTED_V1 UINT32_C(13)

/* The player may opt in to this profile, but may not choose catalog/law/world
 * identities. Unknown values reject. */
typedef uint32_t arena_mixed_seven_user_policy_v1;
#define ARENA_MIXED_SEVEN_USER_POLICY_OPT_IN_V1 UINT32_C(1)

#pragma pack(push, 8)
typedef struct arena_mixed_seven_bootstrap_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t content_root_byte_count;
  arena_mixed_seven_user_policy_v1 user_policy;
  uint64_t session_id;
  uint64_t master_seed;
  uint8_t cancellation_requested; /* exactly 0 or 1 */
  uint8_t reserved0[7];
  uint8_t content_root_bytes[ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V1];
} arena_mixed_seven_bootstrap_request_v1;

typedef struct arena_mixed_seven_bootstrap_handoff_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_mixed_seven_bootstrap_status_v1 status;
  uint32_t content_generation;
  uint64_t session_id;
  uint64_t master_seed;
  uint64_t universe_id;
  uint64_t world_id;
  uint64_t axis_schema_digest;
  uint64_t d4_law_head;
  uint64_t bootstrap_proposal_digest;
  uint64_t bootstrap_receipt_digest;
  uint64_t canonical_hash;
  uint8_t msv2_transport_sha256[32];
} arena_mixed_seven_bootstrap_handoff_v1;
#pragma pack(pop)

arena_mixed_seven_bootstrap_status_v1 arena_simulation_create_mixed_seven_bootstrap_v1(
    const arena_mixed_seven_bootstrap_request_v1* request, uint32_t request_bytes,
    arena_simulation_handle* out_handle,
    arena_mixed_seven_bootstrap_handoff_v1* out_handoff, uint32_t handoff_bytes);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* ARENA_MIXED_SEVEN_BOOTSTRAP_V1_H */
