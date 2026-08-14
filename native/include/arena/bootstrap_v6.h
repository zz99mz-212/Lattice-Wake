#ifndef ARENA_BOOTSTRAP_V6_H
#define ARENA_BOOTSTRAP_V6_H

#include <stddef.h>
#include <stdint.h>

#include "arena/simulation.h"

/*
 * D4 live-bootstrap ABI v6.
 *
 * This is a host-ABI composition request, not a save, replay, or network
 * encoding.  The receipt payload is separately little-endian.  `#pragma
 * pack(8)` is part of this frozen ABI: every gap is named `reserved_*` and
 * must be zero.  All bools/enums are uint8_t scalar codes; C/C++ bool and
 * enum layouts never cross this boundary.
 *
 * Ownership/lifetime/threading: the caller owns request and both outputs for
 * the duration of the call.  The factory copies the admitted inputs before
 * publishing; it retains no request memory and installs no callbacks or
 * threads.  The returned handle belongs to arena_simulation_destroy. Calls
 * may be made from any thread; the existing simulation registry serializes
 * publication.  On every non-READY result both output objects are untouched.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_D4_BOOTSTRAP_ABI_VERSION_V6 UINT32_C(6)
#define ARENA_D4_BOOTSTRAP_RECEIPT_BYTES_V6 UINT32_C(104)
#define ARENA_D4_BOOTSTRAP_REQUEST_BYTES_V6 UINT32_C(48504)
#define ARENA_D4_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V6 UINT32_C(4096)
#define ARENA_D4_BOOTSTRAP_MAX_PROPOSAL_EVENTS_V6 UINT32_C(4)
#define ARENA_D4_BOOTSTRAP_MAX_SEASONS_V6 UINT32_C(8)
#define ARENA_D4_BOOTSTRAP_MAX_FORCINGS_V6 UINT32_C(16)
#define ARENA_D4_BOOTSTRAP_MAX_ZONES_V6 UINT32_C(32)
#define ARENA_D4_BOOTSTRAP_MAX_EVENT_TYPES_V6 UINT32_C(32)
#define ARENA_D4_BOOTSTRAP_MAX_EFFECTS_V6 UINT32_C(12)
#define ARENA_D4_BOOTSTRAP_MAX_CUES_V6 UINT32_C(8)
#define ARENA_D4_BOOTSTRAP_MAX_TOPOLOGY_BINDINGS_V6 UINT32_C(256)

typedef uint32_t arena_d4_bootstrap_status_v6;
#define ARENA_D4_BOOTSTRAP_READY_V6 UINT32_C(0)
#define ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6 UINT32_C(1)
#define ARENA_D4_BOOTSTRAP_CONTENT_RECEIPT_REJECTED_V6 UINT32_C(2)
#define ARENA_D4_BOOTSTRAP_FOREIGN_CONTENT_HEAD_V6 UINT32_C(3)
#define ARENA_D4_BOOTSTRAP_CLIMATE_REJECTED_V6 UINT32_C(4)
#define ARENA_D4_BOOTSTRAP_ADMISSION_REJECTED_V6 UINT32_C(5)
#define ARENA_D4_BOOTSTRAP_ALLOCATION_FAILURE_V6 UINT32_C(6)
#define ARENA_D4_BOOTSTRAP_CANDIDATE_CONSUMED_V6 UINT32_C(7)
#define ARENA_D4_BOOTSTRAP_HANDLE_CAPACITY_V6 UINT32_C(8)
#define ARENA_D4_BOOTSTRAP_HANDLE_PUBLICATION_REJECTED_V6 UINT32_C(9)

/* Closed scalar codes. Unknown values and nonzero reserved fields reject. */
#define ARENA_D4_SEASONAL_ASEASONAL_V6 UINT8_C(1)
#define ARENA_D4_SEASONAL_CYCLIC_V6 UINT8_C(2)
#define ARENA_D4_FORCING_CELESTIAL_ILLUMINATION_V6 UINT8_C(1)
#define ARENA_D4_FORCING_LOCAL_WEATHER_SOURCE_V6 UINT8_C(7)
#define ARENA_D4_WEATHER_WIND_V6 UINT8_C(1)
#define ARENA_D4_WEATHER_ENGINEERED_FOUNTAIN_V6 UINT8_C(14)
#define ARENA_D4_HAZARD_ADVISORY_V6 UINT8_C(1)
#define ARENA_D4_HAZARD_LETHAL_V6 UINT8_C(3)
#define ARENA_D4_EFFECT_ROUTE_COST_V6 UINT8_C(1)
#define ARENA_D4_EFFECT_POPULATION_MIGRATION_V6 UINT8_C(17)
#define ARENA_D4_SCOPE_ZONE_V6 UINT8_C(1)
#define ARENA_D4_SCOPE_BOSS_V6 UINT8_C(9)
#define ARENA_D4_COMBINE_ADD_CHECKED_V6 UINT8_C(1)
#define ARENA_D4_COMBINE_MAXIMUM_V6 UINT8_C(3)
#define ARENA_D4_CUE_SHAPE_V6 UINT8_C(1)
#define ARENA_D4_CUE_COLOR_V6 UINT8_C(7)
#define ARENA_D4_TARGET_NODE_V6 UINT8_C(1)
#define ARENA_D4_TARGET_RESOURCE_V6 UINT8_C(4)

#pragma pack(push, 8)

typedef struct arena_d4_bootstrap_handoff_v6 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d4_bootstrap_status_v6 status;
  uint32_t content_generation;
  uint64_t catalog_digest;
  uint64_t climate_manifest_digest;
  uint64_t climate_proposal_output_digest;
  uint64_t session_id;
  uint64_t master_seed;
  uint8_t bootstrap_receipt_le[ARENA_D4_BOOTSTRAP_RECEIPT_BYTES_V6];
} arena_d4_bootstrap_handoff_v6;

typedef struct arena_d4_bootstrap_season_v6 {
  uint64_t season_id;
  uint64_t start_phase_numerator;
} arena_d4_bootstrap_season_v6;

typedef struct arena_d4_bootstrap_calendar_v6 {
  uint64_t calendar_id;
  uint8_t mode;
  uint8_t reserved0[7];
  uint64_t epoch_universe_tick;
  uint64_t cycle_numerator;
  uint64_t cycle_denominator;
  uint32_t season_count;
  uint32_t reserved1_must_be_zero;
  arena_d4_bootstrap_season_v6 seasons[ARENA_D4_BOOTSTRAP_MAX_SEASONS_V6];
} arena_d4_bootstrap_calendar_v6;

typedef struct arena_d4_bootstrap_forcing_v6 {
  uint64_t forcing_id;
  uint8_t kind;
  uint8_t seasonal_driver; /* exactly 0 or 1 */
  uint8_t reserved0[6];
  uint64_t source_entity_id;
  uint64_t driver_head;
  uint64_t law_head;
  uint64_t response_field_id;
  uint64_t unit_id;
  int64_t minimum_value;
  int64_t maximum_value;
  uint64_t controller_entity_id;
  uint64_t energy_source_id;
  uint64_t failure_mode_id;
  uint64_t faction_owner_id;
} arena_d4_bootstrap_forcing_v6;

typedef struct arena_d4_bootstrap_zone_v6 {
  uint64_t zone_id;
  uint64_t topology_region_id;
  uint64_t topology_head;
  uint16_t active_axis_mask;
  uint16_t reserved0_must_be_zero;
  uint32_t environmental_media_mask;
  uint64_t hazard_budget_units;
} arena_d4_bootstrap_zone_v6;

typedef struct arena_d4_bootstrap_effect_v6 {
  uint8_t kind;
  uint8_t disclosed_to_player; /* exactly 0 or 1 */
  uint8_t target_scope;
  uint8_t combination_law;
  uint32_t reserved0_must_be_zero;
  uint64_t unit_id;
  int64_t minimum_value;
  int64_t maximum_value;
  uint64_t target_id;
  int64_t aggregate_minimum_value;
  int64_t aggregate_maximum_value;
} arena_d4_bootstrap_effect_v6;

typedef struct arena_d4_bootstrap_cue_v6 {
  uint8_t kind;
  uint8_t reserved0[7];
  uint64_t cue_id;
} arena_d4_bootstrap_cue_v6;

typedef struct arena_d4_bootstrap_event_type_v6 {
  uint64_t event_type_id;
  uint8_t family;
  uint8_t severity;
  uint8_t required_route_target_kind;
  uint8_t shelter_target_kind;
  uint8_t recovery_route_target_kind;
  uint8_t reserved0[3];
  uint64_t cause_forcing_id;
  uint64_t minimum_warning_lead_ticks;
  uint64_t shelter_rule_id;
  uint64_t counterplay_rule_id;
  uint64_t recovery_route_rule_id;
  uint32_t effect_count;
  uint32_t cue_count;
  arena_d4_bootstrap_effect_v6 effects[ARENA_D4_BOOTSTRAP_MAX_EFFECTS_V6];
  arena_d4_bootstrap_cue_v6 cues[ARENA_D4_BOOTSTRAP_MAX_CUES_V6];
  uint64_t zone_id;
  uint64_t required_route_rule_id;
  uint64_t required_route_target_id;
  uint64_t shelter_target_id;
  uint64_t recovery_route_target_id;
} arena_d4_bootstrap_event_type_v6;

typedef struct arena_d4_bootstrap_topology_binding_v6 {
  uint8_t target_kind;
  uint8_t safety_roles;
  uint8_t preserved_during_weather; /* exactly 0 or 1 */
  uint8_t reserved0[5];
  uint64_t target_id;
  uint64_t target_head;
  uint64_t zone_id;
  uint64_t safety_rule_id;
} arena_d4_bootstrap_topology_binding_v6;

typedef struct arena_d4_bootstrap_resident_budget_v6 {
  uint32_t maximum_active_regions;
  uint32_t maximum_active_fronts;
  uint32_t maximum_active_boundaries;
  uint32_t maximum_active_sources;
  uint32_t maximum_observers;
  uint32_t maximum_active_events;
  uint64_t maximum_event_duration_ticks;
  uint32_t maximum_topology_zone_bindings;
  uint32_t reserved0_must_be_zero;
} arena_d4_bootstrap_resident_budget_v6;

typedef struct arena_d4_bootstrap_manifest_v6 {
  uint32_t schema_version;
  uint32_t reserved0_must_be_zero;
  uint64_t manifest_id;
  uint64_t generation;
  uint64_t universe_id;
  uint64_t world_id;
  uint64_t world_head;
  uint64_t universe_law_head;
  uint64_t celestial_solution_head;
  uint64_t topology_head;
  uint64_t material_head;
  uint64_t field_head;
  uint64_t weather_grammar_id;
  uint64_t forecast_model_id;
  uint64_t cpu_fallback_id;
  arena_d4_bootstrap_calendar_v6 calendar;
  uint32_t forcing_count;
  uint32_t zone_count;
  uint32_t event_type_count;
  uint32_t topology_binding_count;
  arena_d4_bootstrap_forcing_v6 forcings[ARENA_D4_BOOTSTRAP_MAX_FORCINGS_V6];
  arena_d4_bootstrap_zone_v6 zones[ARENA_D4_BOOTSTRAP_MAX_ZONES_V6];
  arena_d4_bootstrap_event_type_v6 event_types[ARENA_D4_BOOTSTRAP_MAX_EVENT_TYPES_V6];
  arena_d4_bootstrap_topology_binding_v6 topology_bindings[ARENA_D4_BOOTSTRAP_MAX_TOPOLOGY_BINDINGS_V6];
  arena_d4_bootstrap_resident_budget_v6 resident_budget;
} arena_d4_bootstrap_manifest_v6;

typedef struct arena_d4_bootstrap_weather_effect_v6 {
  uint8_t kind;
  uint8_t reserved0[7];
  uint64_t unit_id;
  int64_t value;
} arena_d4_bootstrap_weather_effect_v6;

typedef struct arena_d4_bootstrap_weather_event_v6 {
  uint64_t event_id;
  uint64_t manifest_id;
  uint64_t manifest_generation;
  uint64_t manifest_digest;
  uint64_t universe_id;
  uint64_t world_id;
  uint64_t world_head;
  uint64_t law_head;
  uint64_t topology_head;
  uint64_t event_type_id;
  uint64_t cause_forcing_id;
  uint64_t season_id;
  uint64_t zone_id;
  uint64_t start_universe_tick;
  uint64_t end_universe_tick;
  uint64_t update_cadence_ticks;
  uint64_t forecast_model_id;
  uint64_t forecast_issued_universe_tick;
  uint64_t forecast_earliest_start_tick;
  uint64_t forecast_latest_start_tick;
  uint32_t forecast_confidence_basis_points;
  uint32_t effect_count;
  arena_d4_bootstrap_weather_effect_v6 effects[ARENA_D4_BOOTSTRAP_MAX_EFFECTS_V6];
  uint32_t manifest_schema_version;
  uint32_t reserved0_must_be_zero;
} arena_d4_bootstrap_weather_event_v6;

typedef struct arena_d4_bootstrap_request_v6 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t content_root_byte_count;
  uint32_t reserved0_must_be_zero;
  uint8_t content_root_bytes[ARENA_D4_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V6];
  uint64_t session_id;
  uint64_t master_seed;
  uint64_t ruleset_generation;
  uint64_t content_compatibility_generation;
  uint32_t tick_pipeline_version;
  uint32_t reserved1_must_be_zero;
  arena_d4_bootstrap_manifest_v6 manifest;
  uint64_t proposal_input_digest;
  uint64_t proposal_output_digest;
  uint64_t proposal_universe_tick;
  uint64_t deterministic_seed;
  uint8_t scalar_cpu_fallback_complete; /* exactly 0 or 1 */
  uint8_t reserved2[3];
  uint32_t emitted_event_count;
  arena_d4_bootstrap_weather_event_v6 emitted_events[ARENA_D4_BOOTSTRAP_MAX_PROPOSAL_EVENTS_V6];
} arena_d4_bootstrap_request_v6;

#pragma pack(pop)

#if defined(__cplusplus)
static_assert(sizeof(arena_d4_bootstrap_handoff_v6) == 160U,
              "v6 handoff image is frozen");
static_assert(offsetof(arena_d4_bootstrap_handoff_v6, bootstrap_receipt_le) == 56U,
              "v6 handoff receipt offset is frozen");
static_assert(sizeof(arena_d4_bootstrap_forcing_v6) == 104U,
              "v6 forcing image is frozen");
static_assert(sizeof(arena_d4_bootstrap_event_type_v6) == 904U,
              "v6 event-type image is frozen");
static_assert(sizeof(arena_d4_bootstrap_manifest_v6) == 42456U,
              "v6 manifest image is frozen");
static_assert(sizeof(arena_d4_bootstrap_request_v6) ==
                  ARENA_D4_BOOTSTRAP_REQUEST_BYTES_V6,
              "v6 request image is frozen");
static_assert(offsetof(arena_d4_bootstrap_request_v6, manifest) == 4152U,
              "v6 request manifest offset is frozen");
#else
_Static_assert(sizeof(arena_d4_bootstrap_handoff_v6) == 160U,
               "v6 handoff image is frozen");
_Static_assert(offsetof(arena_d4_bootstrap_handoff_v6, bootstrap_receipt_le) == 56U,
               "v6 handoff receipt offset is frozen");
_Static_assert(sizeof(arena_d4_bootstrap_forcing_v6) == 104U,
               "v6 forcing image is frozen");
_Static_assert(sizeof(arena_d4_bootstrap_event_type_v6) == 904U,
               "v6 event-type image is frozen");
_Static_assert(sizeof(arena_d4_bootstrap_manifest_v6) == 42456U,
               "v6 manifest image is frozen");
_Static_assert(sizeof(arena_d4_bootstrap_request_v6) ==
                   ARENA_D4_BOOTSTRAP_REQUEST_BYTES_V6,
               "v6 request image is frozen");
_Static_assert(offsetof(arena_d4_bootstrap_request_v6, manifest) == 4152U,
               "v6 request manifest offset is frozen");
#endif

/* Creates the only live D4 authority through the existing C-ABI registry.
 * `request_bytes` and `handoff_bytes` must be exactly sizeof their v6 image.
 * `out_handle` and `out_handoff` must be distinct, naturally 8-byte aligned
 * writable locations.  Both are written together only on READY. */
arena_d4_bootstrap_status_v6 arena_simulation_create_d4_bootstrap_v6(
    const arena_d4_bootstrap_request_v6* request, uint32_t request_bytes,
    arena_simulation_handle* out_handle,
    arena_d4_bootstrap_handoff_v6* out_handoff, uint32_t handoff_bytes);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#endif  /* ARENA_BOOTSTRAP_V6_H */
