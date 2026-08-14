#ifndef ARENA_D5_PROJECTION_V1_H
#define ARENA_D5_PROJECTION_V1_H

/*
 * Additive D5 semantic-projection copy ABI.  This is deliberately separate
 * from simulation.h so it cannot silently revise any existing ABI revision.
 * It describes a bounded, caller-owned semantic view built while the native
 * simulation handle lock is held; it is not a renderer command buffer,
 * topology authority, or a writable campaign image.
 */

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_D5_PROJECTION_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_D5_PROJECTION_AXIS_COUNT_V1 UINT32_C(5)
#define ARENA_D5_PROJECTION_ROUTE_COUNT_V1 UINT32_C(2)
#define ARENA_D5_PROJECTION_DIMENSION_V1 UINT32_C(5)

/* Semantic identities only.  A presenter must map an identity to any
 * available combination of localized text, non-colour shape, tone, and
 * haptic signal; none of these values is an asset handle. */
typedef struct arena_d5_accessible_cue_v1 {
  uint16_t text;
  uint16_t shape;
  uint16_t tone;
  uint16_t haptic;
} arena_d5_accessible_cue_v1;

#define ARENA_D5_AXIS_ROLE_INHERITED_SPATIAL_V1 UINT8_C(1)
#define ARENA_D5_AXIS_ROLE_COUNTERFOLD_PURSUIT_PHASE_V1 UINT8_C(2)

typedef struct arena_d5_axis_disclosure_v1 {
  uint8_t axis_index;
  uint8_t role;
  uint8_t hidden_in_3d_projection;
  uint8_t reserved_must_be_zero;
  int64_t coordinate;
  arena_d5_accessible_cue_v1 cue;
} arena_d5_axis_disclosure_v1;

typedef struct arena_d5_route_disclosure_v1 {
  uint32_t ready;
  uint32_t required_hidden_axis;
  uint64_t route_id;
  uint64_t authority_head;
  uint64_t start_node_id;
  uint64_t objective_node_id;
  uint64_t energy_cost;
  uint64_t transit_ticks;
  uint64_t cooldown_ticks;
  uint32_t maximum_risk_basis_points;
  uint16_t ordinary_steps;
  uint16_t added_axis_steps;
  arena_d5_accessible_cue_v1 cue;
} arena_d5_route_disclosure_v1;

typedef struct arena_d5_transit_disclosure_v1 {
  uint32_t phase;
  uint32_t in_transit;
  uint64_t selected_route_id;
  uint32_t next_route_step;
  uint32_t reserved_must_be_zero;
  uint64_t node_id;
  uint64_t energy;
  arena_d5_accessible_cue_v1 cue;
} arena_d5_transit_disclosure_v1;

typedef struct arena_d5_seam_arrival_disclosure_v1 {
  uint32_t ready;
  uint32_t destination_dimension;
  uint64_t route_id;
  uint64_t authority_head;
  uint64_t seam_id;
  uint64_t departure_tick;
  uint64_t arrival_tick;
  uint64_t expires_at_tick;
  uint64_t remaining_energy;
  int64_t destination_axes[ARENA_D5_PROJECTION_AXIS_COUNT_V1];
  arena_d5_accessible_cue_v1 cue;
} arena_d5_seam_arrival_disclosure_v1;

/* One atomic semantic copy.  Every field has native-source provenance:
 * source_generation/campaign_hash/d5_authority_head/tick let callers discard
 * a stale view before submitting an already-existing v7 D5 intent.  The
 * output has no native pointers and contains no mutation authority. */
typedef struct arena_d5_projection_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t source_generation;
  uint64_t campaign_hash;
  uint64_t d5_authority_head;
  uint64_t tick;
  uint64_t d4_anchor_digest;
  uint64_t d4_completion_digest;
  uint64_t policy_digest;
  uint64_t worldgen_evidence_head;
  uint32_t dimension;
  uint16_t disclosed_axis_mask;
  uint16_t reserved_must_be_zero;
  arena_d5_accessible_cue_v1 dimension_cue;
  arena_d5_axis_disclosure_v1 axes[ARENA_D5_PROJECTION_AXIS_COUNT_V1];
  arena_d5_route_disclosure_v1 routes[ARENA_D5_PROJECTION_ROUTE_COUNT_V1];
  arena_d5_transit_disclosure_v1 transit;
  arena_d5_seam_arrival_disclosure_v1 seam_arrival;
} arena_d5_projection_v1;

/* `out_required_bytes` is mandatory and must not overlap `buffer`.  On
 * BUFFER_TOO_SMALL, only `out_required_bytes` is written.  On every other
 * failure neither output is changed.  The implementation serializes the
 * build and copy with the opaque handle's canonical mutation lock. */
arena_result arena_simulation_copy_d5_projection_v1(
    arena_simulation_handle handle, arena_d5_projection_v1* buffer,
    uint32_t buffer_bytes, uint32_t* out_required_bytes);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#define ARENA_D5_ACCESSIBLE_CUE_V1_SIZE UINT32_C(8)
#define ARENA_D5_AXIS_DISCLOSURE_V1_SIZE UINT32_C(24)
#define ARENA_D5_ROUTE_DISCLOSURE_V1_SIZE UINT32_C(80)
#define ARENA_D5_TRANSIT_DISCLOSURE_V1_SIZE UINT32_C(48)
#define ARENA_D5_SEAM_ARRIVAL_DISCLOSURE_V1_SIZE UINT32_C(112)
#define ARENA_D5_PROJECTION_V1_SIZE UINT32_C(528)

#ifdef __cplusplus
#define ARENA_D5_PROJECTION_STATIC_ASSERT_V1(condition, message) static_assert((condition), message)
#define ARENA_D5_PROJECTION_ALIGNOF_V1(type) alignof(type)
#else
#define ARENA_D5_PROJECTION_STATIC_ASSERT_V1(condition, message) _Static_assert((condition), message)
#define ARENA_D5_PROJECTION_ALIGNOF_V1(type) _Alignof(type)
#endif

#define ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(type, member, expected) \
  ARENA_D5_PROJECTION_STATIC_ASSERT_V1(offsetof(type, member) == (expected), #type "." #member " offset")

ARENA_D5_PROJECTION_STATIC_ASSERT_V1(sizeof(arena_d5_accessible_cue_v1) == ARENA_D5_ACCESSIBLE_CUE_V1_SIZE, "cue size");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(sizeof(arena_d5_axis_disclosure_v1) == ARENA_D5_AXIS_DISCLOSURE_V1_SIZE, "axis size");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(sizeof(arena_d5_route_disclosure_v1) == ARENA_D5_ROUTE_DISCLOSURE_V1_SIZE, "route size");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(sizeof(arena_d5_transit_disclosure_v1) == ARENA_D5_TRANSIT_DISCLOSURE_V1_SIZE, "transit size");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(sizeof(arena_d5_seam_arrival_disclosure_v1) == ARENA_D5_SEAM_ARRIVAL_DISCLOSURE_V1_SIZE, "arrival size");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(sizeof(arena_d5_projection_v1) == ARENA_D5_PROJECTION_V1_SIZE, "projection size");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(ARENA_D5_PROJECTION_ALIGNOF_V1(arena_d5_accessible_cue_v1) == 2, "cue alignment");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(ARENA_D5_PROJECTION_ALIGNOF_V1(arena_d5_axis_disclosure_v1) == 8, "axis alignment");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(ARENA_D5_PROJECTION_ALIGNOF_V1(arena_d5_route_disclosure_v1) == 8, "route alignment");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(ARENA_D5_PROJECTION_ALIGNOF_V1(arena_d5_transit_disclosure_v1) == 8, "transit alignment");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(ARENA_D5_PROJECTION_ALIGNOF_V1(arena_d5_seam_arrival_disclosure_v1) == 8, "arrival alignment");
ARENA_D5_PROJECTION_STATIC_ASSERT_V1(ARENA_D5_PROJECTION_ALIGNOF_V1(arena_d5_projection_v1) == 8, "projection alignment");
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_accessible_cue_v1, text, 0);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_accessible_cue_v1, shape, 2);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_accessible_cue_v1, tone, 4);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_accessible_cue_v1, haptic, 6);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_axis_disclosure_v1, axis_index, 0);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_axis_disclosure_v1, role, 1);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_axis_disclosure_v1, hidden_in_3d_projection, 2);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_axis_disclosure_v1, reserved_must_be_zero, 3);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_axis_disclosure_v1, coordinate, 8);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_axis_disclosure_v1, cue, 16);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, ready, 0);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, required_hidden_axis, 4);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, route_id, 8);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, authority_head, 16);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, start_node_id, 24);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, objective_node_id, 32);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, energy_cost, 40);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, transit_ticks, 48);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, cooldown_ticks, 56);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, maximum_risk_basis_points, 64);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, ordinary_steps, 68);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, added_axis_steps, 70);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_route_disclosure_v1, cue, 72);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, phase, 0);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, in_transit, 4);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, selected_route_id, 8);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, next_route_step, 16);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, reserved_must_be_zero, 20);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, node_id, 24);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, energy, 32);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_transit_disclosure_v1, cue, 40);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, ready, 0);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, destination_dimension, 4);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, route_id, 8);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, authority_head, 16);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, seam_id, 24);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, departure_tick, 32);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, arrival_tick, 40);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, expires_at_tick, 48);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, remaining_energy, 56);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, destination_axes, 64);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_seam_arrival_disclosure_v1, cue, 104);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, struct_size, 0);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, abi_version, 4);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, source_generation, 8);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, campaign_hash, 16);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, d5_authority_head, 24);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, tick, 32);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, d4_anchor_digest, 40);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, d4_completion_digest, 48);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, policy_digest, 56);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, worldgen_evidence_head, 64);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, dimension, 72);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, disclosed_axis_mask, 76);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, reserved_must_be_zero, 78);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, dimension_cue, 80);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, axes, 88);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, routes, 208);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, transit, 368);
ARENA_D5_PROJECTION_ASSERT_OFFSET_V1(arena_d5_projection_v1, seam_arrival, 416);

#undef ARENA_D5_PROJECTION_ASSERT_OFFSET_V1
#undef ARENA_D5_PROJECTION_ALIGNOF_V1
#undef ARENA_D5_PROJECTION_STATIC_ASSERT_V1

#endif  /* ARENA_D5_PROJECTION_V1_H */
