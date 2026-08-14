#ifndef ARENA_D5_CONSEQUENCE_V1_H
#define ARENA_D5_CONSEQUENCE_V1_H

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_D5_CONSEQUENCE_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_D5_CONSEQUENCE_ABI_VERSION_V2 UINT32_C(2)

typedef uint32_t arena_d5_aftermath_choice_v1;
#define ARENA_D5_AFTERMATH_UNRESOLVED_V1 UINT32_C(0)
#define ARENA_D5_AFTERMATH_BIND_WITNESS_V1 UINT32_C(1)
#define ARENA_D5_AFTERMATH_SEAL_WAKE_V1 UINT32_C(2)

typedef uint32_t arena_d5_route_condition_v1;
#define ARENA_D5_ROUTE_LOCKED_PENDING_AFTERMATH_V1 UINT32_C(0)
#define ARENA_D5_ROUTE_CONCORD_AVAILABLE_V1 UINT32_C(1)
#define ARENA_D5_ROUTE_VEIL_AVAILABLE_V1 UINT32_C(2)

typedef uint32_t arena_d5_consequence_status_v1;
#define ARENA_D5_CONSEQUENCE_SELECTED_V1 UINT32_C(0)
#define ARENA_D5_CONSEQUENCE_STALE_V1 UINT32_C(1)
#define ARENA_D5_CONSEQUENCE_MISSING_CHOICE_V1 UINT32_C(2)
#define ARENA_D5_CONSEQUENCE_UNKNOWN_CHOICE_V1 UINT32_C(3)
#define ARENA_D5_CONSEQUENCE_DUPLICATE_CHOICE_V1 UINT32_C(4)
#define ARENA_D5_CONSEQUENCE_INVALID_V1 UINT32_C(5)
#define ARENA_D5_CONSEQUENCE_ALLOCATION_FAILURE_V1 UINT32_C(6)
#define ARENA_D5_CONSEQUENCE_CONFRONTATION_REQUIRED_V1 UINT32_C(7)

typedef uint32_t arena_d5_revelation_phase_v1;
#define ARENA_D5_REVELATION_AWAITING_CONFRONTATION_V1 UINT32_C(0)
#define ARENA_D5_REVELATION_CONFRONTED_V1 UINT32_C(1)

typedef uint32_t arena_d5_deception_mode_v1;
#define ARENA_D5_DECEPTION_CONCEAL_DOWNSTREAM_VICTIMS_V1 UINT32_C(1)

typedef uint32_t arena_d5_confrontation_status_v1;
#define ARENA_D5_CONFRONTATION_COMMITTED_V1 UINT32_C(0)
#define ARENA_D5_CONFRONTATION_STALE_V1 UINT32_C(1)
#define ARENA_D5_CONFRONTATION_DUPLICATE_V1 UINT32_C(2)
#define ARENA_D5_CONFRONTATION_INVALID_V1 UINT32_C(3)

typedef uint32_t arena_d5_accountability_observer_v1;
#define ARENA_D5_ACCOUNTABILITY_PLAYER_V1 UINT32_C(0)
#define ARENA_D5_ACCOUNTABILITY_DECEIVER_FACTION_V1 UINT32_C(1)
#define ARENA_D5_ACCOUNTABILITY_HARMED_FACTION_V1 UINT32_C(2)
#define ARENA_D5_ACCOUNTABILITY_HARMED_ACTOR_V1 UINT32_C(3)

// One observer's bounded appraisal of the player's witnessed action. These
// independent facets are deliberately not a scalar morality score. A hidden
// observer is omitted from perspective_count rather than disclosed with
// zeroes. observer_primary/secondary retain the exact faction or stable actor
// identity appropriate to observer_kind.
typedef struct arena_d5_accountability_perspective_v1 {
  arena_d5_accountability_observer_v1 observer_kind;
  uint32_t known_fields;
  uint64_t observer_primary_id;
  uint64_t observer_secondary_id;
  int16_t trust;
  int16_t fear;
  int16_t obligation;
  int16_t grief;
  int16_t legitimacy;
  int16_t complicity;
  int16_t repair;
  uint16_t confidence_basis_points;
} arena_d5_accountability_perspective_v1;

typedef struct arena_d5_consequence_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t source_generation;
  uint64_t campaign_hash;
  uint64_t consequence_digest;
  uint64_t consequence_head;
  uint64_t continuity_digest;
  uint64_t admitted_overlay_digest;
  uint64_t parent_d4_anchor_digest;
  arena_d5_aftermath_choice_v1 choice;
  arena_d5_route_condition_v1 route_condition;
  uint8_t recovery_route_available;
  uint8_t roster_count;
  uint8_t faction_count;
  uint8_t scar_count;
  uint32_t reserved_must_be_zero;
  uint64_t affected_actor_universe_generation;
  uint64_t affected_actor_spawn_serial;
  uint32_t affected_actor_aftermath;
  uint32_t affected_faction_aftermath;
  uint64_t affected_faction_content_id;
  uint64_t affected_faction_source_content_head;
  int16_t affected_faction_stewardship_delta;
  uint16_t reserved_must_be_zero1;
  uint32_t affected_scar_aftermath;
  uint64_t affected_scar_event_id;
  uint64_t affected_scar_node_id;
  uint64_t affected_scar_observation_tick;
} arena_d5_consequence_v1;

typedef struct arena_d5_aftermath_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d5_aftermath_choice_v1 choice;
  uint32_t reserved_must_be_zero;
  uint64_t expected_campaign_hash;
  uint64_t expected_consequence_head;
} arena_d5_aftermath_request_v1;

typedef struct arena_d5_aftermath_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d5_consequence_status_v1 status;
  uint8_t committed;
  uint8_t choice;
  uint8_t route_condition;
  uint8_t recovery_route_available;
  uint64_t campaign_hash;
  uint64_t consequence_digest;
  uint64_t consequence_head;
  uint64_t affected_faction_content_id;
  int16_t affected_faction_stewardship_delta;
  uint16_t reserved_must_be_zero;
  uint32_t reserved_must_be_zero1;
  uint64_t affected_scar_event_id;
} arena_d5_aftermath_receipt_v1;

typedef struct arena_d5_deception_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t source_generation;
  uint64_t campaign_hash;
  uint64_t deception_digest;
  uint64_t evidence_chain_head;
  uint64_t continuity_digest;
  uint64_t truth_event_id;
  uint64_t confrontation_event_id;
  uint64_t deceiver_faction_content_id;
  uint64_t harmed_faction_content_id;
  uint64_t harmed_actor_universe_generation;
  uint64_t harmed_actor_spawn_serial;
  arena_d5_revelation_phase_v1 phase;
  arena_d5_deception_mode_v1 mode;
  uint8_t available_evidence_count;
  uint8_t reserved_must_be_zero[3];
  uint16_t player_belief_confidence_basis_points;
  uint16_t deceiver_belief_confidence_basis_points;
  uint16_t harmed_belief_confidence_basis_points;
  uint16_t reserved_must_be_zero1;
  uint32_t presented_disclosed_fields;
  uint32_t presented_concealed_fields;
  uint64_t presented_claim_evidence_id;
  uint64_t revelation_evidence_id;
  uint64_t causal_chain_head;
} arena_d5_deception_v1;

// V2 is an additive observation ABI. Its v1 prefix is byte-for-byte intact;
// only the new copy function may publish the plural accountability tail.
typedef struct arena_d5_deception_v2 {
  arena_d5_deception_v1 base;
  uint8_t perspective_count;
  uint8_t reserved_must_be_zero2[7];
  arena_d5_accountability_perspective_v1 perspectives[4];
} arena_d5_deception_v2;

typedef struct arena_d5_confrontation_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t expected_campaign_hash;
  uint64_t expected_evidence_chain_head;
} arena_d5_confrontation_request_v1;

typedef struct arena_d5_confrontation_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d5_confrontation_status_v1 status;
  uint8_t committed;
  uint8_t phase;
  uint8_t available_evidence_count;
  uint8_t reserved_must_be_zero;
  uint64_t campaign_hash;
  uint64_t deception_digest;
  uint64_t evidence_chain_head;
  uint64_t truth_event_id;
  uint64_t confrontation_event_id;
} arena_d5_confrontation_receipt_v1;

arena_result arena_simulation_copy_d5_consequence_v1(
    arena_simulation_handle handle, arena_d5_consequence_v1* buffer,
    uint32_t buffer_bytes, uint32_t* out_required_bytes);

arena_result arena_simulation_choose_d5_aftermath_v1(
    arena_simulation_handle handle,
    const arena_d5_aftermath_request_v1* request,
    arena_d5_aftermath_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);

arena_result arena_simulation_copy_d5_deception_v1(
    arena_simulation_handle handle, arena_d5_deception_v1* buffer,
    uint32_t buffer_bytes, uint32_t* out_required_bytes);

arena_result arena_simulation_copy_d5_deception_v2(
    arena_simulation_handle handle, arena_d5_deception_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required_bytes);

arena_result arena_simulation_confront_d5_deception_v1(
    arena_simulation_handle handle,
    const arena_d5_confrontation_request_v1* request,
    arena_d5_confrontation_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);

#if defined(__cplusplus)
static_assert(sizeof(arena_d5_consequence_v1) == 152U);
static_assert(alignof(arena_d5_consequence_v1) == 8U);
static_assert(offsetof(arena_d5_consequence_v1, choice) == 64U);
static_assert(offsetof(arena_d5_consequence_v1, affected_scar_event_id) == 128U);
static_assert(sizeof(arena_d5_aftermath_request_v1) == 32U);
static_assert(sizeof(arena_d5_aftermath_receipt_v1) == 64U);
static_assert(sizeof(arena_d5_deception_v1) == 152U);
static_assert(sizeof(arena_d5_accountability_perspective_v1) == 40U);
static_assert(alignof(arena_d5_accountability_perspective_v1) == 8U);
static_assert(offsetof(arena_d5_accountability_perspective_v1, trust) == 24U);
static_assert(sizeof(arena_d5_deception_v2) == 320U);
static_assert(offsetof(arena_d5_deception_v1, phase) == 96U);
static_assert(offsetof(arena_d5_deception_v1, presented_claim_evidence_id) == 128U);
static_assert(offsetof(arena_d5_deception_v2, perspective_count) == 152U);
static_assert(offsetof(arena_d5_deception_v2, perspectives) == 160U);
static_assert(sizeof(arena_d5_confrontation_request_v1) == 24U);
static_assert(sizeof(arena_d5_confrontation_receipt_v1) == 56U);
#else
_Static_assert(sizeof(arena_d5_consequence_v1) == 152U,
               "D5 consequence ABI size");
_Static_assert(_Alignof(arena_d5_consequence_v1) == 8U,
               "D5 consequence ABI alignment");
_Static_assert(offsetof(arena_d5_consequence_v1, choice) == 64U,
               "D5 consequence choice offset");
_Static_assert(offsetof(arena_d5_consequence_v1, affected_scar_event_id) == 128U,
               "D5 consequence scar offset");
_Static_assert(sizeof(arena_d5_aftermath_request_v1) == 32U,
               "D5 aftermath request ABI size");
_Static_assert(sizeof(arena_d5_aftermath_receipt_v1) == 64U,
               "D5 aftermath receipt ABI size");
_Static_assert(sizeof(arena_d5_deception_v1) == 152U,
               "D5 deception v1 ABI size");
_Static_assert(sizeof(arena_d5_accountability_perspective_v1) == 40U,
               "D5 accountability perspective ABI size");
_Static_assert(_Alignof(arena_d5_accountability_perspective_v1) == 8U,
               "D5 accountability perspective ABI alignment");
_Static_assert(offsetof(arena_d5_accountability_perspective_v1, trust) == 24U,
               "D5 accountability trust offset");
_Static_assert(sizeof(arena_d5_deception_v2) == 320U,
               "D5 deception v2 ABI size");
_Static_assert(offsetof(arena_d5_deception_v1, phase) == 96U,
               "D5 deception phase offset");
_Static_assert(offsetof(arena_d5_deception_v1, presented_claim_evidence_id) == 128U,
               "D5 deception claim offset");
_Static_assert(offsetof(arena_d5_deception_v2, perspective_count) == 152U,
               "D5 accountability count offset");
_Static_assert(offsetof(arena_d5_deception_v2, perspectives) == 160U,
               "D5 accountability perspectives offset");
_Static_assert(sizeof(arena_d5_confrontation_request_v1) == 24U,
               "D5 confrontation request ABI size");
_Static_assert(sizeof(arena_d5_confrontation_receipt_v1) == 56U,
               "D5 confrontation receipt ABI size");
#endif

#ifdef __cplusplus
}
#endif

#endif
