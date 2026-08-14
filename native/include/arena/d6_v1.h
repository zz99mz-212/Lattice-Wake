#ifndef ARENA_D6_V1_H
#define ARENA_D6_V1_H

/*
 * Additive D6 semantic copy contract.  This host-ABI packet is caller-owned,
 * pointer-free, naturally aligned data; it is neither a save/replay wire
 * format nor an activation/admission capability.  The D6 production authority
 * is topology-only, so this packet deliberately cannot claim combat, threat
 * resolution, physics, rendering, audio playback, save, or replay support.
 *
 * The C++ mapper builds and validates a complete candidate before one final
 * assignment to the caller output.  It allocates no memory, retains no input
 * pointer, and has O(routes + axes) work.  Endianness is host ABI endianness;
 * durable formats must use their separately versioned encoders.
 */

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_D6_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_D6_DIMENSION_V1 UINT32_C(6)
#define ARENA_D6_AXIS_COUNT_V1 UINT32_C(6)
#define ARENA_D6_ROUTE_COUNT_V1 UINT32_C(2)
#define ARENA_D6_TRANSCRIPT_CAPACITY_V1 UINT32_C(25)
#define ARENA_D6_MAX_PACKET_BYTES_V1 UINT32_C(16384)
#define ARENA_D6_MAX_WIRE_BYTES_V1 UINT64_C(14745856)

/* These are semantic identities, not localized strings, assets, device
 * handles, audio commands, or haptic commands.  A consumer may independently
 * map an identity to accessible presentation where such presentation exists. */
typedef struct arena_d6_accessible_identity_v1 {
  uint16_t text;
  uint16_t shape;
  uint16_t pattern;
  uint16_t audio;
  uint16_t haptic;
} arena_d6_accessible_identity_v1;

#define ARENA_D6_TEXT_NONE_V1 UINT16_C(0)
#define ARENA_D6_TEXT_DIMENSION_SIX_V1 UINT16_C(1)
#define ARENA_D6_TEXT_LITERAL_AXIS_V1 UINT16_C(2)
#define ARENA_D6_TEXT_ROUTE_V1 UINT16_C(3)
#define ARENA_D6_TEXT_SELECTED_ROUTE_V1 UINT16_C(4)
#define ARENA_D6_TEXT_TRANSITION_ARRIVAL_V1 UINT16_C(5)

#define ARENA_D6_SHAPE_NONE_V1 UINT16_C(0)
#define ARENA_D6_SHAPE_SIX_AXIS_LATTICE_V1 UINT16_C(1)
#define ARENA_D6_SHAPE_AXIS_MARKER_V1 UINT16_C(2)
#define ARENA_D6_SHAPE_PLANE_RIBBON_V1 UINT16_C(3)
#define ARENA_D6_SHAPE_SELECTED_ROUTE_V1 UINT16_C(4)
#define ARENA_D6_SHAPE_PLANE_GATE_V1 UINT16_C(5)

#define ARENA_D6_PATTERN_NONE_V1 UINT16_C(0)
#define ARENA_D6_PATTERN_AXIS_COORDINATE_V1 UINT16_C(1)
#define ARENA_D6_PATTERN_PLANE_PAIR_V1 UINT16_C(2)
#define ARENA_D6_PATTERN_SELECTED_ROUTE_V1 UINT16_C(3)
#define ARENA_D6_PATTERN_ARRIVAL_WINDOW_V1 UINT16_C(4)

#define ARENA_D6_AUDIO_NONE_V1 UINT16_C(0)
#define ARENA_D6_AUDIO_AXIS_DISCLOSED_V1 UINT16_C(1)
#define ARENA_D6_AUDIO_ROUTE_AVAILABLE_V1 UINT16_C(2)
#define ARENA_D6_AUDIO_ROUTE_SELECTED_V1 UINT16_C(3)
#define ARENA_D6_AUDIO_ARRIVAL_READY_V1 UINT16_C(4)

#define ARENA_D6_HAPTIC_NONE_V1 UINT16_C(0)
#define ARENA_D6_HAPTIC_AXIS_DISCLOSED_V1 UINT16_C(1)
#define ARENA_D6_HAPTIC_ROUTE_AVAILABLE_V1 UINT16_C(2)
#define ARENA_D6_HAPTIC_ROUTE_SELECTED_V1 UINT16_C(3)
#define ARENA_D6_HAPTIC_ARRIVAL_READY_V1 UINT16_C(4)

#define ARENA_D6_AXIS_ROLE_LITERAL_SPATIAL_V1 UINT8_C(1)

typedef struct arena_d6_axis_v1 {
  uint8_t axis_index;
  uint8_t role;
  uint16_t reserved_must_be_zero;
  int64_t coordinate;
  arena_d6_accessible_identity_v1 identity;
} arena_d6_axis_v1;

/* `required_axis_mask` is the authority-sourced six-bit prerequisite mask for
 * this route; it is not a presentation-plane handle. */
typedef struct arena_d6_route_v1 {
  uint32_t ready;
  uint16_t required_axis_mask;
  uint16_t touched_axis_mask;
  uint8_t fold_count;
  uint8_t added_axis_steps;
  uint8_t distinct_cutset_count;
  uint8_t reserved_must_be_zero0;
  uint64_t route_id;
  uint64_t authority_head;
  uint64_t policy_digest;
  uint64_t projection_schema_id;
  uint64_t policy_expected_energy_cost;
  uint64_t policy_expected_transit_ticks;
  uint64_t policy_expected_cooldown_ticks;
  uint64_t expires_at_tick;
  uint32_t policy_maximum_risk_basis_points;
  uint32_t reserved_must_be_zero1;
  arena_d6_accessible_identity_v1 identity;
} arena_d6_route_v1;

/* This is the current transition-preview fact. It names only axes affected
 * by the transition; no presentation-plane identity is invented here. */
typedef struct arena_d6_transition_preview_v1 {
  uint32_t ready;
  uint16_t affected_axis_mask;
  uint16_t reserved_must_be_zero0;
  uint64_t route_id;
  uint64_t transition_id;
  uint64_t authority_head;
  uint64_t from_node_id;
  uint64_t to_node_id;
  uint64_t policy_expected_energy_cost;
  uint64_t policy_expected_arrival_tick;
  uint64_t policy_expected_cooldown_ticks;
  uint32_t policy_expected_risk_basis_points;
  uint32_t reserved_must_be_zero1;
  arena_d6_accessible_identity_v1 identity;
} arena_d6_transition_preview_v1;

/* Exact copied fields from HighDimensionProjectionContract. They are
 * constraints/facts only, never a render command or trusted publication. */
typedef struct arena_d6_projection_contract_v1 {
  uint32_t source_version;
  uint32_t reserved_must_be_zero;
  uint64_t schema_id;
  uint8_t view_axes[3];
  int8_t view_signs[3];
  uint16_t hidden_axis_mask;
  uint8_t required_route_previews;
  uint8_t maximum_simultaneous_choices;
  uint8_t counterplay;
  uint8_t reserved_must_be_zero2;
  uint64_t counterplay_window_ticks;
  uint64_t disclosure_flags;
} arena_d6_projection_contract_v1;

/* Truthful flags describe only the copied topology facts this packet carries.
 * No unset bit is an implied future capability. */
#define ARENA_D6_CAPABILITY_TOPOLOGY_SNAPSHOT_V1 UINT64_C(0x0001)
#define ARENA_D6_CAPABILITY_ROUTE_PREVIEWS_V1 UINT64_C(0x0002)
#define ARENA_D6_CAPABILITY_TRANSITION_PREVIEW_V1 UINT64_C(0x0004)
#define ARENA_D6_CAPABILITY_TRANSCRIPT_STAMPS_V1 UINT64_C(0x0008)
#define ARENA_D6_CAPABILITY_ENERGY_BALANCE_V1 UINT64_C(0x0010)
#define ARENA_D6_CAPABILITY_COOLDOWN_CLOCK_V1 UINT64_C(0x0020)
#define ARENA_D6_CAPABILITY_TOPOLOGY_ONLY_V1 \
  (ARENA_D6_CAPABILITY_TOPOLOGY_SNAPSHOT_V1 | \
   ARENA_D6_CAPABILITY_ROUTE_PREVIEWS_V1 | \
   ARENA_D6_CAPABILITY_TRANSITION_PREVIEW_V1 | \
   ARENA_D6_CAPABILITY_TRANSCRIPT_STAMPS_V1)
#define ARENA_D6_CAPABILITY_TRAVERSAL_CONSEQUENCES_V1 \
  (ARENA_D6_CAPABILITY_TOPOLOGY_ONLY_V1 | \
   ARENA_D6_CAPABILITY_ENERGY_BALANCE_V1 | \
   ARENA_D6_CAPABILITY_COOLDOWN_CLOCK_V1)

/* The D6 authority enforces traversal arrival, energy spend, and cooldown.
 * It does not imply damage, combat, threat-risk resolution, or media output. */
#define ARENA_D6_CONSEQUENCE_TRANSIT_ARRIVAL_ENFORCED_V1 UINT64_C(0x0001)
#define ARENA_D6_CONSEQUENCE_ENERGY_SPEND_ENFORCED_V1 UINT64_C(0x0002)
#define ARENA_D6_CONSEQUENCE_COOLDOWN_ENFORCED_V1 UINT64_C(0x0004)

typedef struct arena_d6_semantic_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t source_generation;
  uint64_t capability_flags;
  uint64_t canonical_hash;
  uint64_t canonical_head;
  uint64_t predecessor_campaign_hash;
  uint64_t predecessor_d5_image_digest;
  uint64_t proposal_digest;
  uint64_t tick;
  uint64_t actor_identity;
  uint64_t node_id;
  uint64_t selected_route_id;
  /* ABI names are retained from the initial D6 proposal. Once D6 is active,
   * these are the canonical current balance and cooldown deadline. */
  uint64_t inherited_energy;
  uint64_t inherited_cooldown_until_tick;
  uint64_t transcript_final_canonical_hash;
  uint32_t transcript_entry_count;
  uint32_t dimension;
  uint16_t used_axis_mask;
  uint8_t topology_active;
  uint8_t topology_objective_complete;
  uint8_t transit_pending;
  uint8_t threat_resolution_operational;
  uint16_t reserved_must_be_zero;
  uint8_t next_route_step;
  uint8_t reserved_must_be_zero0[7];
  uint64_t pending_transition_id;
  uint64_t pending_arrival_tick;
  uint64_t consequence_flags;
  arena_d6_projection_contract_v1 projection;
  arena_d6_accessible_identity_v1 dimension_identity;
  arena_d6_axis_v1 axes[ARENA_D6_AXIS_COUNT_V1];
  arena_d6_route_v1 routes[ARENA_D6_ROUTE_COUNT_V1];
  arena_d6_transition_preview_v1 transition_preview;
} arena_d6_semantic_v1;

/* Product-owned public operations.  Requests deliberately contain no
 * verifier, migration, token, callback, clock, worker, or trust input. */
#define ARENA_D6_PUBLIC_CAPABILITY_PRODUCT_CUTOVER_V1 UINT64_C(0x0001)
#define ARENA_D6_PUBLIC_CAPABILITY_SEMANTIC_COPY_V1 UINT64_C(0x0002)
#define ARENA_D6_PUBLIC_CAPABILITY_WIRE_EXPORT_V1 UINT64_C(0x0004)
#define ARENA_D6_PUBLIC_CAPABILITY_PRODUCT_COLD_IMPORT_V1 UINT64_C(0x0008)
#define ARENA_D6_PUBLIC_CAPABILITY_TOPOLOGY_ONLY_V1 UINT64_C(0x0010)
#define ARENA_D6_PUBLIC_CAPABILITY_TOPOLOGY_INTENTS_V1 UINT64_C(0x0020)
#define ARENA_D6_PUBLIC_CAPABILITY_TRAVERSAL_CONSEQUENCES_V1 UINT64_C(0x0040)
#define ARENA_D6_PUBLIC_CAPABILITIES_ALL_V1 \
  (ARENA_D6_PUBLIC_CAPABILITY_PRODUCT_CUTOVER_V1 | \
   ARENA_D6_PUBLIC_CAPABILITY_SEMANTIC_COPY_V1 | \
   ARENA_D6_PUBLIC_CAPABILITY_WIRE_EXPORT_V1 | \
   ARENA_D6_PUBLIC_CAPABILITY_PRODUCT_COLD_IMPORT_V1 | \
   ARENA_D6_PUBLIC_CAPABILITY_TOPOLOGY_INTENTS_V1 | \
   ARENA_D6_PUBLIC_CAPABILITY_TRAVERSAL_CONSEQUENCES_V1)

typedef struct arena_d6_capabilities_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t feature_flags;
  uint32_t dimension;
  uint32_t axis_count;
  uint32_t route_count;
  uint32_t transcript_capacity;
  uint64_t maximum_wire_bytes;
} arena_d6_capabilities_v1;

typedef struct arena_d6_cutover_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  /* Mandatory freshness witness for the completed D5 campaign, never an
   * admission credential. */
  uint64_t expected_d5_campaign_hash;
  uint32_t cancellation_requested;
  uint32_t reserved_must_be_zero;
} arena_d6_cutover_request_v1;

typedef struct arena_d6_import_request_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t cancellation_requested;
  uint32_t reserved_must_be_zero;
} arena_d6_import_request_v1;

#define ARENA_D6_ADMISSION_KIND_LIVE_V1 UINT32_C(1)
#define ARENA_D6_ADMISSION_KIND_COLD_V1 UINT32_C(2)

typedef struct arena_d6_admission_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t admission_kind;
  uint32_t committed;
  uint64_t predecessor_campaign_hash;
  uint64_t predecessor_d5_image_digest;
  uint64_t d6_canonical_hash;
  uint64_t proposal_digest;
  uint64_t authority_head;
  uint64_t sampled_tick;
} arena_d6_admission_receipt_v1;

arena_result arena_simulation_get_d6_capabilities_v1(
    arena_d6_capabilities_v1* buffer, uint32_t buffer_bytes,
    uint32_t* out_required_bytes);
arena_result arena_simulation_cut_over_to_d6_v1(
    arena_simulation_handle handle, const arena_d6_cutover_request_v1* request,
    arena_d6_admission_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);
arena_result arena_simulation_copy_d6_semantic_v1(
    arena_simulation_handle handle, arena_d6_semantic_v1* buffer,
    uint32_t buffer_bytes, uint32_t* out_required_bytes);
arena_result arena_simulation_export_d6_wire_v1(
    arena_simulation_handle handle, uint8_t* byte_buffer,
    uint32_t byte_buffer_bytes, uint32_t* out_required_bytes);
arena_result arena_simulation_import_d6_wire_v1(
    arena_simulation_handle handle, const uint8_t* bytes, uint32_t byte_count,
    const arena_d6_import_request_v1* request,
    arena_d6_admission_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#define ARENA_D6_ACCESSIBLE_IDENTITY_V1_SIZE UINT32_C(10)
#define ARENA_D6_AXIS_V1_SIZE UINT32_C(32)
#define ARENA_D6_ROUTE_V1_SIZE UINT32_C(104)
#define ARENA_D6_TRANSITION_PREVIEW_V1_SIZE UINT32_C(96)
#define ARENA_D6_PROJECTION_CONTRACT_V1_SIZE UINT32_C(48)
#define ARENA_D6_SEMANTIC_V1_SIZE UINT32_C(728)
#define ARENA_D6_CAPABILITIES_V1_SIZE UINT32_C(40)
#define ARENA_D6_CUTOVER_REQUEST_V1_SIZE UINT32_C(24)
#define ARENA_D6_IMPORT_REQUEST_V1_SIZE UINT32_C(16)
#define ARENA_D6_ADMISSION_RECEIPT_V1_SIZE UINT32_C(64)

#ifdef __cplusplus
#define ARENA_D6_STATIC_ASSERT_V1(condition, message) static_assert((condition), message)
#define ARENA_D6_ALIGNOF_V1(type) alignof(type)
#else
#define ARENA_D6_STATIC_ASSERT_V1(condition, message) _Static_assert((condition), message)
#define ARENA_D6_ALIGNOF_V1(type) _Alignof(type)
#endif

#define ARENA_D6_ASSERT_OFFSET_V1(type, member, expected) \
  ARENA_D6_STATIC_ASSERT_V1(offsetof(type, member) == (expected), #type "." #member " offset")

ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_accessible_identity_v1) == ARENA_D6_ACCESSIBLE_IDENTITY_V1_SIZE, "identity size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_axis_v1) == ARENA_D6_AXIS_V1_SIZE, "axis size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_route_v1) == ARENA_D6_ROUTE_V1_SIZE, "route size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_transition_preview_v1) == ARENA_D6_TRANSITION_PREVIEW_V1_SIZE, "transition preview size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_projection_contract_v1) == ARENA_D6_PROJECTION_CONTRACT_V1_SIZE, "projection contract size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_semantic_v1) == ARENA_D6_SEMANTIC_V1_SIZE, "semantic size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_capabilities_v1) == ARENA_D6_CAPABILITIES_V1_SIZE, "capabilities size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_cutover_request_v1) == ARENA_D6_CUTOVER_REQUEST_V1_SIZE, "cutover request size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_import_request_v1) == ARENA_D6_IMPORT_REQUEST_V1_SIZE, "import request size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_admission_receipt_v1) == ARENA_D6_ADMISSION_RECEIPT_V1_SIZE, "admission receipt size");
ARENA_D6_STATIC_ASSERT_V1(sizeof(arena_d6_semantic_v1) <= ARENA_D6_MAX_PACKET_BYTES_V1, "packet budget");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_accessible_identity_v1) == 2, "identity alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_axis_v1) == 8, "axis alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_route_v1) == 8, "route alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_transition_preview_v1) == 8, "transition preview alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_projection_contract_v1) == 8, "projection contract alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_semantic_v1) == 8, "semantic alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_capabilities_v1) == 8, "capabilities alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_cutover_request_v1) == 8, "cutover request alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_import_request_v1) == 4, "import request alignment");
ARENA_D6_STATIC_ASSERT_V1(ARENA_D6_ALIGNOF_V1(arena_d6_admission_receipt_v1) == 8, "admission receipt alignment");
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_accessible_identity_v1, text, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_accessible_identity_v1, shape, 2);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_accessible_identity_v1, pattern, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_accessible_identity_v1, audio, 6);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_accessible_identity_v1, haptic, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_axis_v1, axis_index, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_axis_v1, role, 1);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_axis_v1, reserved_must_be_zero, 2);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_axis_v1, coordinate, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_axis_v1, identity, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, ready, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, required_axis_mask, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, touched_axis_mask, 6);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, fold_count, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, added_axis_steps, 9);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, distinct_cutset_count, 10);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, reserved_must_be_zero0, 11);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, route_id, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, authority_head, 24);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, policy_digest, 32);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, projection_schema_id, 40);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, policy_expected_energy_cost, 48);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, policy_expected_transit_ticks, 56);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, policy_expected_cooldown_ticks, 64);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, expires_at_tick, 72);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, policy_maximum_risk_basis_points, 80);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, reserved_must_be_zero1, 84);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_route_v1, identity, 88);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, ready, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, affected_axis_mask, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, reserved_must_be_zero0, 6);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, route_id, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, transition_id, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, authority_head, 24);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, from_node_id, 32);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, to_node_id, 40);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, policy_expected_energy_cost, 48);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, policy_expected_arrival_tick, 56);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, policy_expected_cooldown_ticks, 64);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, policy_expected_risk_basis_points, 72);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, reserved_must_be_zero1, 76);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_transition_preview_v1, identity, 80);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, source_version, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, reserved_must_be_zero, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, schema_id, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, view_axes, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, view_signs, 19);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, hidden_axis_mask, 22);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, required_route_previews, 24);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, maximum_simultaneous_choices, 25);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, counterplay, 26);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, reserved_must_be_zero2, 27);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, counterplay_window_ticks, 32);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_projection_contract_v1, disclosure_flags, 40);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, struct_size, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, abi_version, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, source_generation, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, capability_flags, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, canonical_hash, 24);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, canonical_head, 32);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, predecessor_campaign_hash, 40);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, predecessor_d5_image_digest, 48);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, proposal_digest, 56);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, tick, 64);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, actor_identity, 72);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, node_id, 80);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, selected_route_id, 88);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, inherited_energy, 96);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, inherited_cooldown_until_tick, 104);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, transcript_final_canonical_hash, 112);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, transcript_entry_count, 120);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, dimension, 124);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, used_axis_mask, 128);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, topology_active, 130);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, topology_objective_complete, 131);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, transit_pending, 132);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, threat_resolution_operational, 133);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, reserved_must_be_zero, 134);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, next_route_step, 136);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, reserved_must_be_zero0, 137);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, pending_transition_id, 144);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, pending_arrival_tick, 152);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, consequence_flags, 160);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, projection, 168);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, dimension_identity, 216);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, axes, 232);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, routes, 424);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_semantic_v1, transition_preview, 632);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, struct_size, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, abi_version, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, feature_flags, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, dimension, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, axis_count, 20);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, route_count, 24);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, transcript_capacity, 28);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_capabilities_v1, maximum_wire_bytes, 32);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_cutover_request_v1, struct_size, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_cutover_request_v1, abi_version, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_cutover_request_v1, expected_d5_campaign_hash, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_cutover_request_v1, cancellation_requested, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_cutover_request_v1, reserved_must_be_zero, 20);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_import_request_v1, struct_size, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_import_request_v1, abi_version, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_import_request_v1, cancellation_requested, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_import_request_v1, reserved_must_be_zero, 12);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, struct_size, 0);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, abi_version, 4);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, admission_kind, 8);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, committed, 12);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, predecessor_campaign_hash, 16);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, predecessor_d5_image_digest, 24);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, d6_canonical_hash, 32);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, proposal_digest, 40);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, authority_head, 48);
ARENA_D6_ASSERT_OFFSET_V1(arena_d6_admission_receipt_v1, sampled_tick, 56);

#undef ARENA_D6_ASSERT_OFFSET_V1
#undef ARENA_D6_ALIGNOF_V1
#undef ARENA_D6_STATIC_ASSERT_V1

#endif  /* ARENA_D6_V1_H */
