#ifndef ARENA_D6_INTENTS_V1_H
#define ARENA_D6_INTENTS_V1_H

/*
 * Additive D6 topology-intent contract.  These host-ABI PODs describe a
 * request for the already-admitted canonical D6 authority; they are not a
 * save/replay encoding, activation credential, verifier, migration input, or
 * callback registration surface.  The C-ABI composition owns handle lookup,
 * registry serialization, output atomicity, and the sole public submit symbol.
 *
 * Each request and receipt is caller-owned, naturally aligned, fixed-size,
 * pointer-free data.  The mapper validates only ABI shape and intent kind;
 * route, transition, authority-head, and tick legality remain exclusively
 * with Simulation::submit_d6_intent and its D6CampaignState authority.
 * Endianness is host ABI endianness.  Durable records use the separately
 * versioned D6 persistence encoder.
 */

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_D6_INTENT_ABI_VERSION_V1 UINT32_C(1)

typedef uint32_t arena_d6_intent_kind_v1;
#define ARENA_D6_INTENT_SELECT_ROUTE_V1 UINT32_C(1)
#define ARENA_D6_INTENT_COMMIT_TRANSITION_V1 UINT32_C(2)
#define ARENA_D6_INTENT_SETTLE_TRANSITION_V1 UINT32_C(3)
#define ARENA_D6_INTENT_ADVANCE_TO_COOLDOWN_V1 UINT32_C(4)

/* This is a stable mirror of HighDimensionIntentStatus.  It is a receipt,
 * not an arena_result: a well-formed request can be rejected by the canonical
 * D6 authority while still producing a complete, caller-owned receipt. */
typedef uint32_t arena_d6_intent_status_v1;
#define ARENA_D6_INTENT_COMMITTED_V1 UINT32_C(0)
#define ARENA_D6_INTENT_NOT_ACTIVE_V1 UINT32_C(1)
#define ARENA_D6_INTENT_OBJECTIVE_COMPLETE_V1 UINT32_C(2)
#define ARENA_D6_INTENT_STALE_AUTHORITY_V1 UINT32_C(3)
#define ARENA_D6_INTENT_ILLEGAL_ROUTE_V1 UINT32_C(4)
#define ARENA_D6_INTENT_ILLEGAL_TRANSITION_V1 UINT32_C(5)
#define ARENA_D6_INTENT_ILLEGAL_TRANSIT_V1 UINT32_C(6)
#define ARENA_D6_INTENT_TRANSIT_NOT_DUE_V1 UINT32_C(7)
#define ARENA_D6_INTENT_ARITHMETIC_OVERFLOW_V1 UINT32_C(8)
#define ARENA_D6_INTENT_INSUFFICIENT_ENERGY_V1 UINT32_C(9)
#define ARENA_D6_INTENT_COOLDOWN_ACTIVE_V1 UINT32_C(10)
#define ARENA_D6_INTENT_ILLEGAL_ADVANCE_V1 UINT32_C(11)

/* The composed handle API returns ARENA_RESULT_D6_NOT_ACTIVE before authority
 * submission, so NOT_ACTIVE is reserved for mapper compatibility and future
 * composed versions; v1 public callers do not receive that receipt status. */

typedef struct arena_d6_intent_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d6_intent_kind_v1 kind;
  uint32_t reserved_must_be_zero;
  uint64_t route_id;
  uint64_t transition_id;
  uint64_t authority_head;
  uint64_t target_tick;
} arena_d6_intent_v1;

typedef struct arena_d6_intent_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d6_intent_status_v1 status;
  uint32_t committed;
  uint64_t canonical_head;
  uint64_t committed_tick;
} arena_d6_intent_receipt_v1;

arena_result arena_simulation_submit_d6_intent_v1(
    arena_simulation_handle handle, const arena_d6_intent_v1* intent,
    arena_d6_intent_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#define ARENA_D6_INTENT_V1_SIZE UINT32_C(48)
#define ARENA_D6_INTENT_RECEIPT_V1_SIZE UINT32_C(32)

#ifdef __cplusplus
#define ARENA_D6_INTENTS_STATIC_ASSERT_V1(condition, message) static_assert((condition), message)
#define ARENA_D6_INTENTS_ALIGNOF_V1(type) alignof(type)
#else
#define ARENA_D6_INTENTS_STATIC_ASSERT_V1(condition, message) _Static_assert((condition), message)
#define ARENA_D6_INTENTS_ALIGNOF_V1(type) _Alignof(type)
#endif

#define ARENA_D6_INTENTS_ASSERT_OFFSET_V1(type, member, expected) \
  ARENA_D6_INTENTS_STATIC_ASSERT_V1(offsetof(type, member) == (expected), #type "." #member " offset")

ARENA_D6_INTENTS_STATIC_ASSERT_V1(sizeof(arena_d6_intent_v1) == ARENA_D6_INTENT_V1_SIZE,
                                  "D6 intent size");
ARENA_D6_INTENTS_STATIC_ASSERT_V1(sizeof(arena_d6_intent_receipt_v1) == ARENA_D6_INTENT_RECEIPT_V1_SIZE,
                                  "D6 intent receipt size");
ARENA_D6_INTENTS_STATIC_ASSERT_V1(ARENA_D6_INTENTS_ALIGNOF_V1(arena_d6_intent_v1) == 8,
                                  "D6 intent alignment");
ARENA_D6_INTENTS_STATIC_ASSERT_V1(ARENA_D6_INTENTS_ALIGNOF_V1(arena_d6_intent_receipt_v1) == 8,
                                  "D6 intent receipt alignment");
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, struct_size, 0);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, abi_version, 4);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, kind, 8);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, reserved_must_be_zero, 12);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, route_id, 16);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, transition_id, 24);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, authority_head, 32);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_v1, target_tick, 40);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_receipt_v1, struct_size, 0);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_receipt_v1, abi_version, 4);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_receipt_v1, status, 8);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_receipt_v1, committed, 12);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_receipt_v1, canonical_head, 16);
ARENA_D6_INTENTS_ASSERT_OFFSET_V1(arena_d6_intent_receipt_v1, committed_tick, 24);

#undef ARENA_D6_INTENTS_ASSERT_OFFSET_V1
#undef ARENA_D6_INTENTS_ALIGNOF_V1
#undef ARENA_D6_INTENTS_STATIC_ASSERT_V1

#endif  /* ARENA_D6_INTENTS_V1_H */
