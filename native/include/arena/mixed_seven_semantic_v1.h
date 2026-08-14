#ifndef ARENA_MIXED_SEVEN_SEMANTIC_V1_H
#define ARENA_MIXED_SEVEN_SEMANTIC_V1_H

/* Read-only semantic copy of the canonical MixedSeven D4 population.  This
 * surface carries no content strings, AI callbacks, command authority, or
 * mutable state pointers.  Roles and teams are fixed semantic identifiers;
 * localization and presentation remain consumer concerns. */

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_MIXED_SEVEN_SEMANTIC_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1 UINT32_C(7)

#define ARENA_MIXED_SEVEN_ROLE_WAYFARER_V1 UINT8_C(0)
#define ARENA_MIXED_SEVEN_ROLE_ALLIED_CHAMPION_V1 UINT8_C(1)
#define ARENA_MIXED_SEVEN_ROLE_ORDINARY_HOSTILE_V1 UINT8_C(2)
#define ARENA_MIXED_SEVEN_ROLE_ENEMY_CHAMPION_V1 UINT8_C(3)
#define ARENA_MIXED_SEVEN_ROLE_ECHO_V1 UINT8_C(4)
#define ARENA_MIXED_SEVEN_ROLE_BOSS_COMPONENT_A_V1 UINT8_C(5)
#define ARENA_MIXED_SEVEN_ROLE_BOSS_COMPONENT_B_V1 UINT8_C(6)

#define ARENA_MIXED_SEVEN_TEAM_WAYFARER_V1 UINT8_C(1)
#define ARENA_MIXED_SEVEN_TEAM_ALLIED_V1 UINT8_C(2)
#define ARENA_MIXED_SEVEN_TEAM_HOSTILE_V1 UINT8_C(3)
#define ARENA_MIXED_SEVEN_TEAM_BOSS_V1 UINT8_C(4)

/* Exact authored MSV2 semantic identities. These are presentation facts from
 * the admitted profile, not mutable string tables or gameplay authorities. */
#define ARENA_MIXED_SEVEN_CONTENT_PATHFINDER_V1 UINT16_C(1)
#define ARENA_MIXED_SEVEN_CONTENT_ORA_V1 UINT16_C(2)
#define ARENA_MIXED_SEVEN_CONTENT_GARDEN_RAIDER_V1 UINT16_C(3)
#define ARENA_MIXED_SEVEN_CONTENT_PRISM_HERALD_V1 UINT16_C(4)
#define ARENA_MIXED_SEVEN_CONTENT_COUNTERFOLD_V1 UINT16_C(5)
#define ARENA_MIXED_SEVEN_CONTENT_JUDGE_FORECAST_DAIS_V1 UINT16_C(6)
#define ARENA_MIXED_SEVEN_CONTENT_JUDGE_RETURN_WARD_V1 UINT16_C(7)

#define ARENA_MIXED_SEVEN_FACTION_ROUTE_SONG_V1 UINT16_C(1)
#define ARENA_MIXED_SEVEN_FACTION_FOLDWARDENS_V1 UINT16_C(2)
#define ARENA_MIXED_SEVEN_FACTION_UNMOORED_COURT_V1 UINT16_C(3)
#define ARENA_MIXED_SEVEN_FACTION_PRISM_COURT_V1 UINT16_C(4)

#define ARENA_MIXED_SEVEN_DOCTRINE_PUBLIC_RISK_WITNESS_V1 UINT16_C(1)
#define ARENA_MIXED_SEVEN_DOCTRINE_RETURN_DEBT_V1 UINT16_C(2)
#define ARENA_MIXED_SEVEN_DOCTRINE_ANCHOR_EXCLUSION_V1 UINT16_C(3)
#define ARENA_MIXED_SEVEN_DOCTRINE_FORECAST_OWNERSHIP_V1 UINT16_C(4)
#define ARENA_MIXED_SEVEN_DOCTRINE_RETURN_WITNESS_V1 UINT16_C(5)
#define ARENA_MIXED_SEVEN_DOCTRINE_FORECAST_AUDIT_V1 UINT16_C(6)
#define ARENA_MIXED_SEVEN_DOCTRINE_RETURN_VERDICT_V1 UINT16_C(7)

#define ARENA_MIXED_SEVEN_ACTION_SPECTRAL_STRIKE_V1 UINT16_C(1)
#define ARENA_MIXED_SEVEN_ACTION_RETURN_WARD_V1 UINT16_C(2)
#define ARENA_MIXED_SEVEN_ACTION_GARDEN_PRESS_V1 UINT16_C(3)
#define ARENA_MIXED_SEVEN_ACTION_PRISM_SHEAR_V1 UINT16_C(4)

#define ARENA_MIXED_SEVEN_TELL_SPECTRAL_STRIKE_V1 UINT16_C(1)
#define ARENA_MIXED_SEVEN_TELL_RETURN_WARD_V1 UINT16_C(2)
#define ARENA_MIXED_SEVEN_TELL_GARDEN_PRESS_V1 UINT16_C(3)
#define ARENA_MIXED_SEVEN_TELL_PRISM_SHEAR_V1 UINT16_C(4)

#define ARENA_MIXED_SEVEN_COUNTER_NAME_RISK_V1 UINT16_C(1)
#define ARENA_MIXED_SEVEN_COUNTER_PRESERVE_RETURN_V1 UINT16_C(2)
#define ARENA_MIXED_SEVEN_COUNTER_LEAVE_FOUNTAIN_RING_V1 UINT16_C(3)
#define ARENA_MIXED_SEVEN_COUNTER_VERIFY_FORECAST_V1 UINT16_C(4)
#define ARENA_MIXED_SEVEN_COUNTER_INSPECT_RETURN_EDGE_V1 UINT16_C(5)
#define ARENA_MIXED_SEVEN_COUNTER_INTERRUPT_FORECAST_DAIS_V1 UINT16_C(6)
#define ARENA_MIXED_SEVEN_COUNTER_CHALLENGE_RETURN_VERDICT_V1 UINT16_C(7)

#define ARENA_MIXED_SEVEN_TENSION_WITNESS_EXCLUSION_V1 UINT16_C(1)
#define ARENA_MIXED_SEVEN_TENSION_RETREAT_ABANDONMENT_V1 UINT16_C(2)
#define ARENA_MIXED_SEVEN_TENSION_ANCHOR_OUTSIDER_COST_V1 UINT16_C(3)
#define ARENA_MIXED_SEVEN_TENSION_WITHHELD_FORECAST_V1 UINT16_C(4)
#define ARENA_MIXED_SEVEN_TENSION_RETURN_DEBT_V1 UINT16_C(5)
#define ARENA_MIXED_SEVEN_TENSION_FORECAST_AS_LAW_V1 UINT16_C(6)
#define ARENA_MIXED_SEVEN_TENSION_ABANDONED_BEYOND_RETURN_V1 UINT16_C(7)

typedef struct arena_mixed_seven_lane_semantic_v1 {
  uint64_t stable_identity;
  uint64_t faction_binding_identity;
  uint64_t content_binding_head;
  uint64_t faction_binding_head;
  uint64_t doctrine_binding_head;
  uint64_t embodiment_binding_head;
  uint64_t issuer_sequence;
  uint64_t issuer_sequence_head;
  uint64_t coordinate_head;
  uint64_t reference_frame_id;
  int64_t axes[4];
  uint32_t current_health;
  uint32_t maximum_health;
  uint32_t status_mask;
  uint8_t role;
  uint8_t team;
  uint8_t lane;
  uint8_t boss_component_ordinal;
  uint64_t boss_parent_identity;
  uint64_t boss_phase_head;
  uint32_t boss_phase_generation;
  uint8_t boss_active;
  uint8_t boss_retired;
  uint8_t reserved_must_be_zero[2];
  uint16_t content_semantic_id;
  uint16_t faction_semantic_id;
  uint16_t doctrine_semantic_id;
  uint16_t primary_action_semantic_id;
  uint16_t primary_tell_semantic_id;
  uint16_t counterplay_semantic_id;
  uint16_t moral_tension_semantic_id;
  uint16_t semantic_reserved_must_be_zero;
} arena_mixed_seven_lane_semantic_v1;

typedef struct arena_mixed_seven_semantic_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t source_generation;
  uint64_t canonical_hash;
  uint64_t tick;
  uint64_t resident_state_digest;
  uint64_t bootstrap_proposal_digest;
  uint64_t bootstrap_receipt_digest;
  uint64_t law_identity;
  uint32_t active_lane_count;
  uint32_t reserved_must_be_zero;
  arena_mixed_seven_lane_semantic_v1 lanes[ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1];
} arena_mixed_seven_semantic_v1;

/* BUFFER_TOO_SMALL writes only out_required_bytes. Every other failure leaves
 * both caller outputs unchanged. The semantic copy is made while the opaque
 * simulation handle's canonical mutation lock is held. */
arena_result arena_simulation_copy_mixed_seven_semantic_v1(
    arena_simulation_handle handle, arena_mixed_seven_semantic_v1* buffer,
    uint32_t buffer_bytes, uint32_t* out_required_bytes);

#ifdef __cplusplus
} /* extern "C" */
#endif

#define ARENA_MIXED_SEVEN_LANE_SEMANTIC_V1_SIZE UINT32_C(168)
#define ARENA_MIXED_SEVEN_SEMANTIC_V1_SIZE UINT32_C(1248)

#ifdef __cplusplus
#define ARENA_MIXED_SEVEN_ASSERT_V1(condition, message) static_assert((condition), message)
#define ARENA_MIXED_SEVEN_ALIGNOF_V1(type) alignof(type)
#else
#define ARENA_MIXED_SEVEN_ASSERT_V1(condition, message) _Static_assert((condition), message)
#define ARENA_MIXED_SEVEN_ALIGNOF_V1(type) _Alignof(type)
#endif

ARENA_MIXED_SEVEN_ASSERT_V1(sizeof(arena_mixed_seven_lane_semantic_v1) == ARENA_MIXED_SEVEN_LANE_SEMANTIC_V1_SIZE, "lane size");
ARENA_MIXED_SEVEN_ASSERT_V1(sizeof(arena_mixed_seven_semantic_v1) == ARENA_MIXED_SEVEN_SEMANTIC_V1_SIZE, "semantic size");
ARENA_MIXED_SEVEN_ASSERT_V1(ARENA_MIXED_SEVEN_ALIGNOF_V1(arena_mixed_seven_lane_semantic_v1) == 8, "lane alignment");
ARENA_MIXED_SEVEN_ASSERT_V1(ARENA_MIXED_SEVEN_ALIGNOF_V1(arena_mixed_seven_semantic_v1) == 8, "semantic alignment");
ARENA_MIXED_SEVEN_ASSERT_V1(offsetof(arena_mixed_seven_lane_semantic_v1, axes) == 80, "axes offset");
ARENA_MIXED_SEVEN_ASSERT_V1(offsetof(arena_mixed_seven_lane_semantic_v1, role) == 124, "role offset");
ARENA_MIXED_SEVEN_ASSERT_V1(offsetof(arena_mixed_seven_lane_semantic_v1, boss_parent_identity) == 128, "boss offset");
ARENA_MIXED_SEVEN_ASSERT_V1(offsetof(arena_mixed_seven_lane_semantic_v1, content_semantic_id) == 152, "content semantic offset");
ARENA_MIXED_SEVEN_ASSERT_V1(offsetof(arena_mixed_seven_semantic_v1, lanes) == 72, "lanes offset");

#undef ARENA_MIXED_SEVEN_ALIGNOF_V1
#undef ARENA_MIXED_SEVEN_ASSERT_V1

#endif
