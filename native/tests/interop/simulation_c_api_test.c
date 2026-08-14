#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arena/simulation.h"
#include "arena/d5_consequence_v1.h"
#include "arena/d5_projection_v1.h"

static int failures = 0;

static void expect(int condition, const char* message) {
  if (!condition) {
    fprintf(stderr, "FAILED: %s\n", message);
    ++failures;
  }
}

static int bytes_are(const void* data, size_t size, unsigned char expected) {
  const unsigned char* bytes = (const unsigned char*)data;
  for (size_t index = 0; index < size; ++index) {
    if (bytes[index] != expected) return 0;
  }
  return 1;
}

static arena_simulation_config_v1 valid_config(void) {
  arena_simulation_config_v1 config;
  memset(&config, 0, sizeof(config));
  config.struct_size = (uint32_t)sizeof(config);
  config.abi_version = ARENA_SIMULATION_ABI_VERSION_V1;
  config.session_id = UINT64_C(77);
  config.master_seed = UINT64_C(0x123456789abcdef0);
  config.ruleset_generation = UINT64_C(1);
  config.content_compatibility_generation = UINT64_C(1);
  config.tick_pipeline_version = UINT32_C(1);
  return config;
}

static arena_command_v1 valid_command(uint64_t tick, uint64_t sequence, uint16_t kind) {
  arena_command_v1 command;
  memset(&command, 0, sizeof(command));
  command.struct_size = (uint32_t)sizeof(command);
  command.abi_version = ARENA_SIMULATION_ABI_VERSION_V1;
  command.session_id = UINT64_C(77);
  command.target_tick = tick;
  command.issuer_id = 0;
  command.actor_id = 0;
  command.issuer_sequence = sequence;
  command.action_kind = kind;
  command.tick_pipeline_version = UINT32_C(1);
  command.ruleset_generation = UINT64_C(1);
  command.content_compatibility_generation = UINT64_C(1);
  return command;
}

static arena_command_v2 valid_command_v2(uint64_t tick, uint64_t sequence, uint32_t kind) {
  arena_command_v2 command;
  memset(&command, 0, sizeof(command));
  command.struct_size = (uint32_t)sizeof(command);
  command.abi_version = ARENA_SIMULATION_ABI_VERSION_V2;
  command.session_id = UINT64_C(77);
  command.target_tick = tick;
  command.issuer_id = 0;
  command.actor_id = 0;
  command.issuer_sequence = sequence;
  command.action_kind = kind;
  command.tick_pipeline_version = UINT32_C(1);
  command.ruleset_generation = UINT64_C(1);
  command.content_compatibility_generation = UINT64_C(1);
  return command;
}

static arena_semantic_command_v4 valid_semantic_command_v4(
    uint64_t tick, uint64_t sequence, uint32_t kind) {
  arena_semantic_command_v4 command;
  memset(&command, 0, sizeof(command));
  command.struct_size = (uint32_t)sizeof(command);
  command.abi_version = ARENA_SIMULATION_ABI_VERSION_V4;
  command.session_id = UINT64_C(77);
  command.target_tick = tick;
  command.issuer_id = 0;
  command.actor_id = 0;
  command.issuer_sequence = sequence;
  command.action_kind = kind;
  command.tick_pipeline_version = UINT32_C(1);
  command.ruleset_generation = UINT64_C(1);
  command.content_compatibility_generation = UINT64_C(1);
  return command;
}

static arena_d4_render_request_v3 valid_render_request(uint64_t camera_id,
                                                        uint64_t camera_revision) {
  arena_d4_render_request_v3 request;
  memset(&request, 0, sizeof(request));
  request.struct_size = (uint32_t)sizeof(request);
  request.abi_version = ARENA_SIMULATION_ABI_VERSION_V3;
  request.width = ARENA_D4_RENDER_SAFE_WIDTH_V3;
  request.height = ARENA_D4_RENDER_SAFE_HEIGHT_V3;
  request.row_stride_bytes = ARENA_D4_RENDER_SAFE_ROW_BYTES_V3;
  request.camera_id = camera_id;
  request.camera_revision = camera_revision;
  request.camera_axes[0] = 0;
  request.camera_axes[1] = 1;
  request.camera_axes[2] = 2;
  request.camera_signs[0] = 1;
  request.camera_signs[1] = 1;
  request.camera_signs[2] = 1;
  return request;
}

static void test_v1_layout_is_frozen(void) {
  expect(sizeof(arena_result) == 4 && sizeof(arena_action_kind_v1) == 2 &&
             sizeof(arena_command_rejection_v1) == 4,
         "ABI result and enum-like codes are fixed-width scalars");
  expect(sizeof(arena_simulation_config_v1) == ARENA_SIMULATION_CONFIG_V1_SIZE &&
             _Alignof(arena_simulation_config_v1) == ARENA_SIMULATION_CONFIG_V1_ALIGN &&
             offsetof(arena_simulation_config_v1, struct_size) == ARENA_SIMULATION_CONFIG_V1_OFFSET_STRUCT_SIZE &&
             offsetof(arena_simulation_config_v1, abi_version) == ARENA_SIMULATION_CONFIG_V1_OFFSET_ABI_VERSION &&
             offsetof(arena_simulation_config_v1, session_id) == ARENA_SIMULATION_CONFIG_V1_OFFSET_SESSION_ID &&
             offsetof(arena_simulation_config_v1, master_seed) == ARENA_SIMULATION_CONFIG_V1_OFFSET_MASTER_SEED &&
             offsetof(arena_simulation_config_v1, ruleset_generation) == ARENA_SIMULATION_CONFIG_V1_OFFSET_RULESET_GENERATION &&
             offsetof(arena_simulation_config_v1, content_compatibility_generation) == ARENA_SIMULATION_CONFIG_V1_OFFSET_CONTENT_COMPATIBILITY_GENERATION &&
             offsetof(arena_simulation_config_v1, tick_pipeline_version) == ARENA_SIMULATION_CONFIG_V1_OFFSET_TICK_PIPELINE_VERSION &&
             offsetof(arena_simulation_config_v1, reserved_must_be_zero) == ARENA_SIMULATION_CONFIG_V1_OFFSET_RESERVED,
         "config v1 C size, alignment, and offsets are frozen");
  expect(sizeof(arena_command_v1) == ARENA_COMMAND_V1_SIZE &&
             _Alignof(arena_command_v1) == ARENA_COMMAND_V1_ALIGN &&
             offsetof(arena_command_v1, struct_size) == ARENA_COMMAND_V1_OFFSET_STRUCT_SIZE &&
             offsetof(arena_command_v1, abi_version) == ARENA_COMMAND_V1_OFFSET_ABI_VERSION &&
             offsetof(arena_command_v1, session_id) == ARENA_COMMAND_V1_OFFSET_SESSION_ID &&
             offsetof(arena_command_v1, target_tick) == ARENA_COMMAND_V1_OFFSET_TARGET_TICK &&
             offsetof(arena_command_v1, issuer_id) == ARENA_COMMAND_V1_OFFSET_ISSUER_ID &&
             offsetof(arena_command_v1, actor_id) == ARENA_COMMAND_V1_OFFSET_ACTOR_ID &&
             offsetof(arena_command_v1, issuer_sequence) == ARENA_COMMAND_V1_OFFSET_ISSUER_SEQUENCE &&
             offsetof(arena_command_v1, action_kind) == ARENA_COMMAND_V1_OFFSET_ACTION_KIND &&
             offsetof(arena_command_v1, payload_size) == ARENA_COMMAND_V1_OFFSET_PAYLOAD_SIZE &&
             offsetof(arena_command_v1, tick_pipeline_version) == ARENA_COMMAND_V1_OFFSET_TICK_PIPELINE_VERSION &&
             offsetof(arena_command_v1, ruleset_generation) == ARENA_COMMAND_V1_OFFSET_RULESET_GENERATION &&
             offsetof(arena_command_v1, content_compatibility_generation) == ARENA_COMMAND_V1_OFFSET_CONTENT_COMPATIBILITY_GENERATION &&
             offsetof(arena_command_v1, payload) == ARENA_COMMAND_V1_OFFSET_PAYLOAD,
         "command v1 C size, alignment, and offsets are frozen");
  expect(sizeof(arena_tick_receipt_v1) == ARENA_TICK_RECEIPT_V1_SIZE &&
             _Alignof(arena_tick_receipt_v1) == ARENA_TICK_RECEIPT_V1_ALIGN &&
             offsetof(arena_tick_receipt_v1, struct_size) == ARENA_TICK_RECEIPT_V1_OFFSET_STRUCT_SIZE &&
             offsetof(arena_tick_receipt_v1, abi_version) == ARENA_TICK_RECEIPT_V1_OFFSET_ABI_VERSION &&
             offsetof(arena_tick_receipt_v1, committed) == ARENA_TICK_RECEIPT_V1_OFFSET_COMMITTED &&
             offsetof(arena_tick_receipt_v1, command_rejection) == ARENA_TICK_RECEIPT_V1_OFFSET_COMMAND_REJECTION &&
             offsetof(arena_tick_receipt_v1, committed_tick) == ARENA_TICK_RECEIPT_V1_OFFSET_COMMITTED_TICK &&
             offsetof(arena_tick_receipt_v1, canonical_hash) == ARENA_TICK_RECEIPT_V1_OFFSET_CANONICAL_HASH &&
             offsetof(arena_tick_receipt_v1, phase_count) == ARENA_TICK_RECEIPT_V1_OFFSET_PHASE_COUNT &&
             offsetof(arena_tick_receipt_v1, phases) == ARENA_TICK_RECEIPT_V1_OFFSET_PHASES,
         "receipt v1 C size, alignment, and offsets are frozen");
  expect(sizeof(arena_snapshot_v1) == ARENA_SNAPSHOT_V1_SIZE &&
             _Alignof(arena_snapshot_v1) == ARENA_SNAPSHOT_V1_ALIGN &&
             offsetof(arena_snapshot_v1, struct_size) == ARENA_SNAPSHOT_V1_OFFSET_STRUCT_SIZE &&
             offsetof(arena_snapshot_v1, abi_version) == ARENA_SNAPSHOT_V1_OFFSET_ABI_VERSION &&
             offsetof(arena_snapshot_v1, tick) == ARENA_SNAPSHOT_V1_OFFSET_TICK &&
             offsetof(arena_snapshot_v1, actor0_axis0) == ARENA_SNAPSHOT_V1_OFFSET_ACTOR0_AXIS0 &&
             offsetof(arena_snapshot_v1, canonical_hash) == ARENA_SNAPSHOT_V1_OFFSET_CANONICAL_HASH,
         "snapshot v1 C size, alignment, and offsets are frozen");
  expect(sizeof(arena_capabilities_v1) == ARENA_CAPABILITIES_V1_SIZE &&
             _Alignof(arena_capabilities_v1) == ARENA_CAPABILITIES_V1_ALIGN &&
             offsetof(arena_capabilities_v1, struct_size) == ARENA_CAPABILITIES_V1_OFFSET_STRUCT_SIZE &&
             offsetof(arena_capabilities_v1, abi_version) == ARENA_CAPABILITIES_V1_OFFSET_ABI_VERSION &&
             offsetof(arena_capabilities_v1, tick_rate_hz) == ARENA_CAPABILITIES_V1_OFFSET_TICK_RATE_HZ &&
             offsetof(arena_capabilities_v1, maximum_commands_per_tick) == ARENA_CAPABILITIES_V1_OFFSET_MAXIMUM_COMMANDS &&
             offsetof(arena_capabilities_v1, maximum_payload_bytes) == ARENA_CAPABILITIES_V1_OFFSET_MAXIMUM_PAYLOAD &&
             offsetof(arena_capabilities_v1, phase_count) == ARENA_CAPABILITIES_V1_OFFSET_PHASE_COUNT &&
             offsetof(arena_capabilities_v1, supports_immutable_snapshots) == ARENA_CAPABILITIES_V1_OFFSET_IMMUTABLE_SNAPSHOTS &&
             offsetof(arena_capabilities_v1, supports_caller_owned_buffers) == ARENA_CAPABILITIES_V1_OFFSET_CALLER_OWNED_BUFFERS,
         "capabilities v1 C size, alignment, and offsets are frozen");
}

static void test_v2_layout_is_frozen(void) {
  expect(sizeof(arena_action_kind_v2) == 4 && sizeof(arena_d4_rejection_v2) == 4,
         "v2 semantic and D4 rejection codes are fixed-width scalars");
  expect(sizeof(arena_command_v2) == ARENA_COMMAND_V2_SIZE &&
             _Alignof(arena_command_v2) == ARENA_COMMAND_V2_ALIGN &&
             offsetof(arena_command_v2, session_id) == ARENA_COMMAND_V2_OFFSET_SESSION_ID &&
             offsetof(arena_command_v2, action_kind) == ARENA_COMMAND_V2_OFFSET_ACTION_KIND &&
             offsetof(arena_command_v2, content_compatibility_generation) ==
                 ARENA_COMMAND_V2_OFFSET_CONTENT_COMPATIBILITY_GENERATION,
         "v2 semantic command layout is frozen");
  expect(sizeof(arena_d4_transition_preview_v2) == ARENA_D4_TRANSITION_PREVIEW_V2_SIZE &&
             _Alignof(arena_d4_transition_preview_v2) == ARENA_D4_TRANSITION_PREVIEW_V2_ALIGN &&
             offsetof(arena_d4_transition_preview_v2, canonical_hash) ==
                 ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_CANONICAL_HASH &&
             offsetof(arena_d4_transition_preview_v2, destination_axes) ==
                 ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_DESTINATION_AXES &&
             offsetof(arena_d4_transition_preview_v2, ready) ==
                 ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_READY,
         "v2 D4 receipt layout is frozen");
  expect(sizeof(arena_tick_receipt_v2) == ARENA_TICK_RECEIPT_V2_SIZE &&
             _Alignof(arena_tick_receipt_v2) == ARENA_TICK_RECEIPT_V2_ALIGN &&
             offsetof(arena_tick_receipt_v2, d4_rejection) ==
                 ARENA_TICK_RECEIPT_V2_OFFSET_D4_REJECTION,
         "v2 tick receipt layout is frozen");
  expect(sizeof(arena_snapshot_v2) == ARENA_SNAPSHOT_V2_SIZE &&
             _Alignof(arena_snapshot_v2) == ARENA_SNAPSHOT_V2_ALIGN &&
             offsetof(arena_snapshot_v2, player_axes) == ARENA_SNAPSHOT_V2_OFFSET_PLAYER_AXES &&
             offsetof(arena_snapshot_v2, ghost_axes) == ARENA_SNAPSHOT_V2_OFFSET_GHOST_AXES &&
             offsetof(arena_snapshot_v2, disclosure_flags) ==
                 ARENA_SNAPSHOT_V2_OFFSET_DISCLOSURE_FLAGS,
         "v2 disclosed snapshot layout is frozen");
  expect(sizeof(arena_d4_projection_v2) == ARENA_D4_PROJECTION_V2_SIZE &&
             _Alignof(arena_d4_projection_v2) == ARENA_D4_PROJECTION_V2_ALIGN &&
             offsetof(arena_d4_projection_v2, player_spatial_axes) ==
                 ARENA_D4_PROJECTION_V2_OFFSET_PLAYER_SPATIAL_AXES &&
             offsetof(arena_d4_projection_v2, ghost_spatial_axes) ==
                 ARENA_D4_PROJECTION_V2_OFFSET_GHOST_SPATIAL_AXES &&
             offsetof(arena_d4_projection_v2, disclosure_flags) ==
                 ARENA_D4_PROJECTION_V2_OFFSET_DISCLOSURE_FLAGS,
         "v2 projection layout is frozen");
}

static void test_v3_render_layout_is_frozen(void) {
  expect(sizeof(arena_d4_render_request_v3) == ARENA_D4_RENDER_REQUEST_V3_SIZE &&
             _Alignof(arena_d4_render_request_v3) == ARENA_D4_RENDER_REQUEST_V3_ALIGN &&
             offsetof(arena_d4_render_request_v3, width) ==
                 ARENA_D4_RENDER_REQUEST_V3_OFFSET_WIDTH &&
             offsetof(arena_d4_render_request_v3, row_stride_bytes) ==
                 ARENA_D4_RENDER_REQUEST_V3_OFFSET_ROW_STRIDE &&
             offsetof(arena_d4_render_request_v3, camera_id) ==
                 ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_ID &&
             offsetof(arena_d4_render_request_v3, camera_axes) ==
                 ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_AXES &&
             offsetof(arena_d4_render_request_v3, camera_signs) ==
                 ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_SIGNS,
         "v3 render request layout is frozen");
  expect(sizeof(arena_d4_render_receipt_v3) == ARENA_D4_RENDER_RECEIPT_V3_SIZE &&
             _Alignof(arena_d4_render_receipt_v3) == ARENA_D4_RENDER_RECEIPT_V3_ALIGN &&
             offsetof(arena_d4_render_receipt_v3, canonical_hash) ==
                 ARENA_D4_RENDER_RECEIPT_V3_OFFSET_CANONICAL_HASH &&
             offsetof(arena_d4_render_receipt_v3, rgba_hash) ==
                 ARENA_D4_RENDER_RECEIPT_V3_OFFSET_RGBA_HASH &&
             offsetof(arena_d4_render_receipt_v3, draw_record_count) ==
                 ARENA_D4_RENDER_RECEIPT_V3_OFFSET_DRAW_RECORD_COUNT,
         "v3 render receipt layout is frozen");
  expect(sizeof(arena_capabilities_v3) == ARENA_CAPABILITIES_V3_SIZE &&
             _Alignof(arena_capabilities_v3) == ARENA_CAPABILITIES_V3_ALIGN &&
             offsetof(arena_capabilities_v3, feature_flags) ==
                 ARENA_CAPABILITIES_V3_OFFSET_FEATURE_FLAGS &&
             offsetof(arena_capabilities_v3, safe_rgba_bytes) ==
                 ARENA_CAPABILITIES_V3_OFFSET_SAFE_RGBA_BYTES,
         "v3 capability layout is frozen");
}

static void test_version_capabilities_and_size_negotiation(void) {
  uint32_t required = 0;
  unsigned char untouched[sizeof(arena_capabilities_v1)];
  memset(untouched, 0xa5, sizeof(untouched));
  expect(arena_simulation_abi_version() == ARENA_SIMULATION_ABI_VERSION_V7,
         "ABI version reports the maximum compatible ABI version");
  expect(arena_simulation_get_capabilities((arena_capabilities_v1*)untouched, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL &&
             required == sizeof(arena_capabilities_v1) && bytes_are(untouched, sizeof(untouched), 0xa5),
         "capability size negotiation preserves caller buffer");
  expect(arena_simulation_get_capabilities(NULL, 0, NULL) == ARENA_RESULT_INVALID_ARGUMENT,
         "null required-size output rejects");

  arena_capabilities_v1 overlap;
  memset(&overlap, 0x7e, sizeof(overlap));
  expect(arena_simulation_get_capabilities(&overlap, sizeof(overlap), &overlap.struct_size) ==
             ARENA_RESULT_OUTPUT_OVERLAP && bytes_are(&overlap, sizeof(overlap), 0x7e),
         "exact output/required overlap rejects without mutation");
  memset(&overlap, 0x7e, sizeof(overlap));
  expect(arena_simulation_get_capabilities(&overlap, sizeof(overlap), &overlap.abi_version) ==
             ARENA_RESULT_OUTPUT_OVERLAP && bytes_are(&overlap, sizeof(overlap), 0x7e),
         "partial output/required overlap rejects without mutation");

  arena_capabilities_v1 capabilities;
  memset(&capabilities, 0, sizeof(capabilities));
  expect(arena_simulation_get_capabilities(&capabilities, sizeof(capabilities), &required) == ARENA_RESULT_OK &&
             capabilities.tick_rate_hz == 60 && capabilities.maximum_commands_per_tick == 8 &&
             capabilities.supports_caller_owned_buffers == 1,
         "capabilities copy into caller-owned buffer");

  arena_capabilities_v3 capabilities_v3;
  expect(arena_simulation_get_capabilities_v3(&capabilities_v3, sizeof(capabilities_v3), &required) ==
             ARENA_RESULT_OK &&
             capabilities_v3.maximum_abi_version == ARENA_SIMULATION_ABI_VERSION_V3 &&
             capabilities_v3.safe_width == ARENA_D4_RENDER_SAFE_WIDTH_V3 &&
             capabilities_v3.safe_height == ARENA_D4_RENDER_SAFE_HEIGHT_V3 &&
             capabilities_v3.safe_row_bytes == ARENA_D4_RENDER_SAFE_ROW_BYTES_V3 &&
             capabilities_v3.safe_rgba_bytes == ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3 &&
             (capabilities_v3.feature_flags & ARENA_CAPABILITY_D4_SAFE_RGBA_RENDER_V3) != 0,
         "v3 capabilities advertise only the bounded caller-owned Safe frame");

  arena_capabilities_v5 capabilities_v5;
  memset(&capabilities_v5, 0xa5, sizeof(capabilities_v5));
  required = 0;
  expect(sizeof(capabilities_v5) == ARENA_CAPABILITIES_V5_SIZE &&
             _Alignof(arena_capabilities_v5) == ARENA_CAPABILITIES_V5_ALIGN &&
             sizeof(arena_simulation_restore_receipt_v5) ==
                 ARENA_SIMULATION_RESTORE_RECEIPT_V5_SIZE &&
             offsetof(arena_simulation_restore_receipt_v5, next_issuer0_sequence) ==
                 ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_NEXT_ISSUER0_SEQUENCE,
         "v5 live bridge C layouts are frozen");
  expect(arena_simulation_get_capabilities_v5(NULL, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(capabilities_v5),
         "v5 bridge capability query negotiates caller-owned size");
  expect(arena_simulation_get_capabilities_v5(&capabilities_v5, sizeof(capabilities_v5), &required) ==
             ARENA_RESULT_OK && capabilities_v5.maximum_abi_version ==
                 ARENA_SIMULATION_ABI_VERSION_V5 &&
             (capabilities_v5.feature_flags & ARENA_CAPABILITY_RESUMABLE_SAVE_EXPORT_V5) != 0 &&
             (capabilities_v5.feature_flags & ARENA_CAPABILITY_RESUMABLE_SAVE_REPLACE_V5) != 0 &&
             (capabilities_v5.feature_flags & ARENA_CAPABILITY_REPLAY_EXPORT_V5) != 0 &&
             (capabilities_v5.feature_flags & ARENA_CAPABILITY_SCENE3D_RENDER_V5) != 0,
         "v5 advertises each live copied-consumer route");

  arena_capabilities_v6 capabilities_v6;
  memset(&capabilities_v6, 0xa5, sizeof(capabilities_v6));
  required = 0;
  expect(arena_simulation_abi_version() == ARENA_SIMULATION_ABI_VERSION_V7 &&
             sizeof(arena_live_ghost_ai_tick_request_v6) ==
                 ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_SIZE &&
             _Alignof(arena_live_ghost_ai_tick_request_v6) ==
                 ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_ALIGN &&
             sizeof(arena_live_ghost_ai_tick_receipt_v6) ==
                 ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_SIZE &&
             _Alignof(arena_live_ghost_ai_tick_receipt_v6) ==
                 ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_ALIGN &&
             offsetof(arena_live_ghost_ai_tick_receipt_v6, tick_phases) ==
                 ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_TICK_PHASES,
         "v6 ghost AI fixed-tick layouts are frozen");
  expect(arena_simulation_get_capabilities_v6(NULL, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(capabilities_v6) &&
             arena_simulation_get_capabilities_v6(&capabilities_v6, sizeof(capabilities_v6), &required) ==
                 ARENA_RESULT_OK &&
             capabilities_v6.maximum_abi_version == ARENA_SIMULATION_ABI_VERSION_V6 &&
             (capabilities_v6.feature_flags & ARENA_CAPABILITY_LIVE_GHOST_AI_FIXED_TICK_V6) != 0,
         "v6 capability copy advertises the native-owned combined fixed tick");

  arena_capabilities_v7 capabilities_v7;
  memset(&capabilities_v7, 0xa5, sizeof(capabilities_v7));
  required = 0;
  expect(sizeof(arena_d5_cutover_request_v7) == ARENA_D5_CUTOVER_REQUEST_V7_SIZE &&
             _Alignof(arena_d5_cutover_request_v7) == ARENA_D5_CUTOVER_REQUEST_V7_ALIGN &&
             sizeof(arena_d5_cutover_receipt_v7) == ARENA_D5_CUTOVER_RECEIPT_V7_SIZE &&
             sizeof(arena_d5_campaign_snapshot_v7) == ARENA_D5_CAMPAIGN_SNAPSHOT_V7_SIZE &&
             sizeof(arena_d5_route_preview_v7) == ARENA_D5_ROUTE_PREVIEW_V7_SIZE &&
             sizeof(arena_d5_route_previews_v7) == ARENA_D5_ROUTE_PREVIEWS_V7_SIZE &&
             sizeof(arena_d5_route_step_preview_v7) == ARENA_D5_ROUTE_STEP_PREVIEW_V7_SIZE &&
             sizeof(arena_d5_seam_preview_v7) == ARENA_D5_SEAM_PREVIEW_V7_SIZE &&
             sizeof(arena_d5_intent_v7) == ARENA_D5_INTENT_V7_SIZE &&
             sizeof(arena_d5_intent_receipt_v7) == ARENA_D5_INTENT_RECEIPT_V7_SIZE &&
             sizeof(arena_d5_consequence_v1) == 152U &&
             _Alignof(arena_d5_consequence_v1) == 8U &&
             sizeof(arena_d5_accountability_perspective_v1) == 40U &&
             sizeof(arena_d5_deception_v1) == 152U &&
             sizeof(arena_d5_deception_v2) == 320U &&
             offsetof(arena_d5_deception_v2, perspectives) == 160U &&
             sizeof(arena_d5_aftermath_request_v1) == 32U &&
             sizeof(arena_d5_aftermath_receipt_v1) == 64U &&
             sizeof(arena_capabilities_v7) == ARENA_CAPABILITIES_V7_SIZE,
         "v7 D5 campaign and v1 consequence POD layouts are fixed and pointer-free");
  expect(arena_simulation_get_capabilities_v7(NULL, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(capabilities_v7) &&
             arena_simulation_get_capabilities_v7(&capabilities_v7, sizeof(capabilities_v7), &required) ==
                 ARENA_RESULT_OK &&
             capabilities_v7.maximum_abi_version == ARENA_SIMULATION_ABI_VERSION_V7 &&
             capabilities_v7.maximum_operational_dimension == 5 &&
             capabilities_v7.route_preview_count == ARENA_D5_ROUTE_PREVIEW_COUNT_V7 &&
             (capabilities_v7.feature_flags & ARENA_CAPABILITY_D5_SAME_HANDLE_CUTOVER_V7) != 0 &&
             (capabilities_v7.feature_flags & ARENA_CAPABILITY_D5_INTENTS_V7) != 0 &&
             (capabilities_v7.feature_flags & ARENA_CAPABILITY_D5_ROUTE_STEP_PREVIEW_V7) != 0 &&
             (capabilities_v7.feature_flags & ARENA_CAPABILITY_D5_PLURAL_ACCOUNTABILITY_V7) != 0,
         "v7 advertises only the bounded same-handle D5 campaign consumer seam");
}

static void test_v7_d5_preflight_and_incomplete_cutover_are_atomic(void) {
  arena_simulation_config_v1 config = valid_config();
  arena_simulation_handle handle = 0;
  arena_d5_cutover_request_v7 request;
  arena_d5_cutover_receipt_v7 receipt;
  arena_d5_campaign_snapshot_v7 campaign;
  arena_d5_route_previews_v7 routes;
  arena_d5_route_step_preview_v7 step;
  arena_d5_intent_v7 intent;
  arena_d5_intent_receipt_v7 intent_receipt;
  arena_snapshot_v1 before;
  arena_snapshot_v1 after;
  uint32_t required = 0;
  memset(&request, 0, sizeof(request));
  request.struct_size = sizeof(request);
  request.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
  memset(&receipt, 0xa5, sizeof(receipt));
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK &&
             arena_simulation_copy_snapshot(handle, &before, sizeof(before), &required) ==
                 ARENA_RESULT_OK,
         "v7 negative test creates an ordinary D4 handle");
  memset(&step, 0xa5, sizeof(step));
  expect(arena_simulation_acquire_d5_route_step_preview_v7(
             handle, 1U, 0U, &step, 0U, &required) == ARENA_RESULT_BUFFER_TOO_SMALL &&
             required == sizeof(step) && bytes_are(&step, sizeof(step), 0xa5) &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v7 short route-step output leaves copied bytes and D4 authority untouched");
  expect(arena_simulation_acquire_d5_route_step_preview_v7(
             handle, 1U, 0U, &step, sizeof(step), &step.reserved_must_be_zero) ==
             ARENA_RESULT_OUTPUT_OVERLAP && bytes_are(&step, sizeof(step), 0xa5) &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v7 route-step output/required overlap rejects without modifying authority or output");
  expect(arena_simulation_acquire_d5_route_step_preview_v7(
             handle, 0U, 0U, &step, sizeof(step), &required) == ARENA_RESULT_INVALID_ARGUMENT &&
             bytes_are(&step, sizeof(step), 0xa5),
         "v7 route-step scalar input rejects a zero route identity before touching output");
  expect(arena_simulation_cut_over_to_d5_v7(handle, &request, &receipt, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(receipt) &&
             bytes_are(&receipt, sizeof(receipt), 0xa5) &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v7 short cutover receipt leaves authority and receipt untouched");
  expect(arena_simulation_cut_over_to_d5_v7(handle, &request, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_D5_CUTOVER_COMPLETION_REQUIRED &&
             receipt.status == ARENA_D5_CUTOVER_COMPLETION_REQUIRED_V7 &&
             receipt.cutover_committed == 0 &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v7 incomplete D4 cutover is truthful and atomic");
  request.cancellation_requested = 1;
  expect(arena_simulation_cut_over_to_d5_v7(handle, &request, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_D5_CUTOVER_CANCELLED &&
             receipt.status == ARENA_D5_CUTOVER_CANCELLED_V7 &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v7 cancellation does not reserve or mutate D4 authority");
  request.cancellation_requested = 0;
  request.expected_d4_canonical_hash = before.canonical_hash + 1;
  expect(arena_simulation_cut_over_to_d5_v7(handle, &request, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_D5_CUTOVER_STALE &&
             receipt.status == ARENA_D5_CUTOVER_STALE_CANONICAL_HASH_V7 &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v7 stale D4 cutover guard preserves canonical bytes");
  expect(arena_simulation_copy_d5_campaign_snapshot_v7(handle, &campaign, sizeof(campaign), &required) ==
             ARENA_RESULT_OK && campaign.campaign_phase == 4 && campaign.d5_active == 0 &&
             arena_simulation_copy_d5_route_previews_v7(handle, &routes, sizeof(routes), &required) ==
                 ARENA_RESULT_D5_NOT_ACTIVE &&
             arena_simulation_acquire_d5_route_step_preview_v7(
                 handle, 1U, 0U, &step, sizeof(step), &required) == ARENA_RESULT_D5_NOT_ACTIVE &&
             bytes_are(&step, sizeof(step), 0xa5),
         "v7 campaign observation remains a copied D4-phase authority view before cutover");
  memset(&intent, 0, sizeof(intent));
  intent.struct_size = sizeof(intent);
  intent.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
  intent.kind = ARENA_D5_INTENT_SELECT_ROUTE_V7;
  expect(arena_simulation_submit_d5_intent_v7(handle, &intent, NULL, &intent_receipt,
                                               sizeof(intent_receipt), &required) ==
             ARENA_RESULT_D5_NOT_ACTIVE &&
             arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v7 intents fail closed outside the D5 campaign phase");
}

static void test_d5_semantic_projection_copy_is_atomic(void) {
  arena_simulation_config_v1 config = valid_config();
  arena_simulation_handle handle = 0;
  arena_d5_projection_v1 projection;
  uint32_t required = UINT32_C(0xdeadbeef);
  memset(&projection, 0xa5, sizeof(projection));

  expect(arena_simulation_copy_d5_projection_v1(
             0, &projection, sizeof(projection), &required) == ARENA_RESULT_INVALID_HANDLE &&
             required == UINT32_C(0xdeadbeef) && bytes_are(&projection, sizeof(projection), 0xa5),
         "D5 projection invalid handle preserves both caller outputs");
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "create D4 handle for D5 semantic projection negatives");
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &projection, sizeof(projection), NULL) == ARENA_RESULT_INVALID_ARGUMENT &&
             bytes_are(&projection, sizeof(projection), 0xa5),
         "D5 projection requires a separate required-size output");
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &projection, sizeof(projection), &projection.struct_size) ==
             ARENA_RESULT_OUTPUT_OVERLAP && bytes_are(&projection, sizeof(projection), 0xa5),
         "D5 projection rejects overlapping value and required-size outputs atomically");

  required = UINT32_C(0xdeadbeef);
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &projection, sizeof(projection) - 1U, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(projection) &&
             bytes_are(&projection, sizeof(projection), 0xa5),
         "D5 projection short output writes only the exact required size");
  required = UINT32_C(0xdeadbeef);
  expect(arena_simulation_copy_d5_projection_v1(
             handle, NULL, sizeof(projection), &required) == ARENA_RESULT_INVALID_ARGUMENT &&
             required == UINT32_C(0xdeadbeef),
         "D5 projection rejects a null exact-size buffer without changing required size");
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &projection, sizeof(projection), &required) == ARENA_RESULT_D5_NOT_ACTIVE &&
             required == UINT32_C(0xdeadbeef) && bytes_are(&projection, sizeof(projection), 0xa5),
         "D5 semantic projection stays unpublished while the canonical handle is in D4");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "destroy D5 semantic projection negative-test handle");
}

static void test_v6_ghost_ai_unenabled_short_and_overlap_are_atomic(void) {
  arena_simulation_config_v1 config = valid_config();
  arena_simulation_handle handle = 0;
  arena_live_ghost_ai_tick_request_v6 request;
  arena_live_ghost_ai_tick_receipt_v6 receipt;
  arena_snapshot_v1 before;
  arena_snapshot_v1 after;
  uint32_t required = 0;
  memset(&request, 0, sizeof(request));
  request.struct_size = sizeof(request);
  request.abi_version = ARENA_SIMULATION_ABI_VERSION_V6;
  memset(&receipt, 0xa5, sizeof(receipt));
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK &&
             arena_simulation_copy_snapshot(handle, &before, sizeof(before), &required) ==
                 ARENA_RESULT_OK,
         "v6 ghost AI negative test creates an unenabled legacy handle");
  expect(arena_simulation_advance_live_ghost_ai_tick_v6(
             handle, &request, &receipt, 0, &required) == ARENA_RESULT_BUFFER_TOO_SMALL &&
             required == sizeof(receipt) && bytes_are(&receipt, sizeof(receipt), 0xa5) &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v6 short receipt preflight leaves canonical authority and receipt untouched");
  memset(&receipt, 0xa5, sizeof(receipt));
  expect(arena_simulation_advance_live_ghost_ai_tick_v6(
             handle, &request, &receipt, sizeof(receipt), &required) == ARENA_RESULT_OK &&
             receipt.status == ARENA_LIVE_GHOST_AI_NOT_ENABLED_V6 &&
             receipt.tick_committed == 0 &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v6 unenabled route returns a copied status without advancing authority");
  expect(arena_simulation_advance_live_ghost_ai_tick_v6(
             handle, &request, (arena_live_ghost_ai_tick_receipt_v6*)&required,
             sizeof(receipt), &required) == ARENA_RESULT_OUTPUT_OVERLAP &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v6 overlapping receipt and required output rejects atomically");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v6 ghost AI negative handle cleanup");
}

static void test_v5_persistence_bridge_is_atomic_and_scene_fails_closed(void) {
  arena_simulation_config_v1 config = valid_config();
  arena_simulation_handle handle = 0;
  arena_command_v1 command;
  arena_tick_receipt_v1 tick;
  arena_snapshot_v1 saved_snapshot;
  arena_snapshot_v1 changed_snapshot;
  arena_snapshot_v1 restored_snapshot;
  arena_simulation_restore_receipt_v5 restore;
  uint32_t required = 0;
  uint32_t save_byte_count = 0;
  uint8_t* save_bytes;

  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v5 persistence bridge creates a simulation authority");
  command = valid_command(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1);
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick(handle, &tick, sizeof(tick), &required) ==
                 ARENA_RESULT_OK &&
             arena_simulation_copy_snapshot(handle, &saved_snapshot, sizeof(saved_snapshot), &required) ==
                 ARENA_RESULT_OK,
         "v5 bridge save source advances through normal command admission");
  expect(arena_simulation_export_resumable_v5(handle, NULL, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required > 0 &&
             required <= ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5,
         "v5 resumable export reports an exact bounded portable artifact size");
  save_byte_count = required;
  save_bytes = (uint8_t*)malloc(required);
  expect(save_bytes != NULL, "v5 persistence test allocates caller-owned save bytes");
  if (save_bytes != NULL) {
    expect(arena_simulation_export_resumable_v5(handle, save_bytes, save_byte_count, &required) ==
               ARENA_RESULT_OK,
           "v5 resumable export copies a complete caller-owned artifact");
    /* The export is read-only; advance an empty fixed step rather than assume
     * a second move remains legal at the new coordinate. */
    expect(arena_simulation_advance_one_tick(handle, &tick, sizeof(tick), &required) ==
               ARENA_RESULT_OK && tick.committed == 1,
           "v5 persistence test advances an empty post-export fixed step");
    expect(arena_simulation_copy_snapshot(handle, &changed_snapshot, sizeof(changed_snapshot), &required) ==
               ARENA_RESULT_OK && changed_snapshot.tick == saved_snapshot.tick + 1,
           "v5 persistence test changes canonical authority after export");
    expect(arena_simulation_export_replay_v5(handle, NULL, 0, &required) ==
               ARENA_RESULT_BUFFER_TOO_SMALL && required > 0,
           "v5 replay export derives a bounded portable replay from admitted history");

    memset(&restore, 0xa5, sizeof(restore));
    expect(arena_simulation_replace_from_resumable_v5(
               handle, save_bytes, save_byte_count, &restore, 0, &required) ==
               ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(restore) &&
               bytes_are(&restore, sizeof(restore), 0xa5) &&
               arena_simulation_copy_snapshot(handle, &restored_snapshot, sizeof(restored_snapshot), &required) ==
                   ARENA_RESULT_OK && restored_snapshot.canonical_hash == changed_snapshot.canonical_hash,
           "short restore receipt preflight leaves canonical authority and receipt untouched");
    save_bytes[save_byte_count - 1] ^= UINT8_C(1);
    expect(arena_simulation_replace_from_resumable_v5(
               handle, save_bytes, save_byte_count, &restore, sizeof(restore), &required) ==
               ARENA_RESULT_PERSISTENCE_REJECTED && bytes_are(&restore, sizeof(restore), 0xa5) &&
               arena_simulation_copy_snapshot(handle, &restored_snapshot, sizeof(restored_snapshot), &required) ==
                   ARENA_RESULT_OK && restored_snapshot.canonical_hash == changed_snapshot.canonical_hash,
           "tampered artifact rejects without publishing a receipt or changing authority");
    save_bytes[save_byte_count - 1] ^= UINT8_C(1);
    memset(&restore, 0xa5, sizeof(restore));
    expect(arena_simulation_replace_from_resumable_v5(
               handle, save_bytes, save_byte_count, &restore, sizeof(restore), &required) ==
               ARENA_RESULT_OK && restore.restored == 1 &&
               restore.tick == saved_snapshot.tick &&
               restore.canonical_hash == saved_snapshot.canonical_hash &&
               restore.next_issuer0_sequence == 2 &&
               arena_simulation_copy_snapshot(handle, &restored_snapshot, sizeof(restored_snapshot), &required) ==
                   ARENA_RESULT_OK && restored_snapshot.canonical_hash == saved_snapshot.canonical_hash,
           "cold-validated save atomically restores authority and publishes next issuer sequence");
    free(save_bytes);
  }

  {
    arena_scene3d_capabilities_v5 scene_capabilities;
    arena_scene3d_render_request_v5 request;
    arena_scene3d_render_receipt_v5 scene_receipt;
    uint8_t* pixels;
    uint32_t required_rgba = 0;
    uint32_t required_receipt = 0;
    memset(&scene_capabilities, 0, sizeof(scene_capabilities));
    memset(&request, 0, sizeof(request));
    memset(&scene_receipt, 0, sizeof(scene_receipt));
    pixels = (uint8_t*)malloc((size_t)640 * 360 * 4);
    expect(pixels != NULL, "v5 Scene3D test allocates a caller-owned CPU frame");
    if (pixels != NULL) {
      memset(pixels, 0xa5, (size_t)640 * 360 * 4);
      request.struct_size = sizeof(request);
      request.abi_version = ARENA_SCENE3D_ABI_VERSION_V5;
      request.requested_width = 640;
      request.requested_height = 360;
      request.requested_row_stride_bytes = 2560;
      request.detail_preference = ARENA_SCENE3D_DETAIL_PERFORMANCE_V5;
      request.camera_projection = ARENA_SCENE3D_CAMERA_PERSPECTIVE_V5;
      request.camera_view = ARENA_SCENE3D_CAMERA_FORWARD_COMFORT_V5;
      request.field_of_view_degrees = 70;
      request.near_plane_units = 1;
      request.far_plane_units = 96;
      request.orthographic_span_units = 64;
      request.camera_id = 1;
      request.camera_revision = 1;
      request.presentation_revision = 1;
    expect(arena_simulation_get_scene3d_capabilities_v5(
               &scene_capabilities, sizeof(scene_capabilities), &required) ==
               ARENA_RESULT_OK &&
               (scene_capabilities.feature_flags & ARENA_SCENE3D_FEATURE_CPU_FALLBACK_V5) != 0 &&
               arena_simulation_render_scene3d_v5(
                   handle, &request, pixels, (uint32_t)((size_t)640 * 360 * 4), &scene_receipt,
                   sizeof(scene_receipt), &required_rgba, &required_receipt) ==
                   ARENA_RESULT_OK && scene_receipt.simulation_tick == restored_snapshot.tick &&
               scene_receipt.canonical_hash == restored_snapshot.canonical_hash &&
               scene_receipt.width == 640 && scene_receipt.height == 360 &&
               required_rgba == (uint32_t)((size_t)640 * 360 * 4) &&
               required_receipt == sizeof(scene_receipt) && !bytes_are(pixels, 16, 0xa5),
           "v5 Scene3D consumes an adapter-published immutable projection under the handle lock");
      free(pixels);
    }
  }
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v5 persistence bridge cleanup destroys its handle");
}

static void test_v4_semantic_actions_fail_closed_and_preserve_authority(void) {
  arena_simulation_config_v1 config = valid_config();
  arena_simulation_handle handle = 0;
  arena_tick_receipt_v2 receipt;
  arena_snapshot_v2 before;
  arena_snapshot_v2 after;
  arena_semantic_action_preview_v4 preview;
  arena_capabilities_v4 capabilities;
  unsigned char short_preview[sizeof(arena_semantic_action_preview_v4)];
  uint32_t required = 0;
  memset(&preview, 0x4a, sizeof(preview));
  expect(sizeof(arena_semantic_command_v4) == ARENA_SEMANTIC_COMMAND_V4_SIZE &&
             _Alignof(arena_semantic_command_v4) == ARENA_SEMANTIC_COMMAND_V4_ALIGN &&
             offsetof(arena_semantic_command_v4, action_kind) ==
                 ARENA_SEMANTIC_COMMAND_V4_OFFSET_ACTION_KIND &&
             sizeof(arena_semantic_action_preview_v4) ==
                 ARENA_SEMANTIC_ACTION_PREVIEW_V4_SIZE &&
             _Alignof(arena_semantic_action_preview_v4) ==
                 ARENA_SEMANTIC_ACTION_PREVIEW_V4_ALIGN &&
             offsetof(arena_semantic_action_preview_v4, primary_id) ==
                 ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_PRIMARY_ID &&
             sizeof(arena_capabilities_v4) == ARENA_CAPABILITIES_V4_SIZE,
         "v4 semantic POD sizes, alignment, and key offsets are frozen");
  expect(arena_simulation_get_capabilities_v4(
             &capabilities, sizeof(capabilities), &required) == ARENA_RESULT_OK &&
             capabilities.maximum_abi_version == ARENA_SIMULATION_ABI_VERSION_V4 &&
             capabilities.semantic_preview_bytes == sizeof(preview) &&
             (capabilities.feature_flags & ARENA_CAPABILITY_SEMANTIC_ACTIONS_V4) != 0,
         "v4 capabilities disclose the payload-free semantic contract");
  memset(short_preview, 0x38, sizeof(short_preview));
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             1, ARENA_ACTION_WAIT_V4,
             (arena_semantic_action_preview_v4*)short_preview, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL &&
             required == sizeof(arena_semantic_action_preview_v4) &&
             bytes_are(short_preview, sizeof(short_preview), 0x38),
         "v4 preview size negotiation leaves the caller buffer untouched");
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             1, ARENA_ACTION_WAIT_V4, &preview, sizeof(preview), &preview.struct_size) ==
             ARENA_RESULT_OUTPUT_OVERLAP && bytes_are(&preview, sizeof(preview), 0x4a),
         "v4 preview output overlap rejects before mutation");
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v4 signed movement test creates handle");
  arena_semantic_command_v4 negative = valid_semantic_command_v4(
      1, 1, ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &negative, NULL) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1 &&
             arena_simulation_copy_snapshot_v2(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.player_axes[0] == -1,
         "v4 negative-axis movement preserves its signed player intent");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v4 signed movement test cleanup");
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v4 semantic test creates handle");
  expect(arena_simulation_copy_snapshot_v2(handle, &before, sizeof(before), &required) ==
             ARENA_RESULT_OK,
         "v4 semantic test copies initial canonical snapshot");
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4, &preview,
             sizeof(preview), &required) == ARENA_RESULT_OK && preview.ready == 1 &&
             preview.primary_id != 0 && preview.secondary_id != 0,
         "v4 observed-edge preview discloses bounded current facts only");
  arena_semantic_command_v4 edge = valid_semantic_command_v4(
      1, 1, ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &edge, &preview) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1,
         "v4 observed-edge fact is internally encoded and commits atomically");
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4, &preview,
             sizeof(preview), &required) == ARENA_RESULT_OK && preview.ready == 1 &&
             arena_simulation_cancel_semantic_seam_preview_v4(handle, &preview) ==
                 ARENA_RESULT_OK,
         "v4 acquired seam preview cancels as a non-mutating lifecycle check");
  arena_semantic_command_v4 seam = valid_semantic_command_v4(
      2, 2, ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &seam, &preview) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1,
         "v4 acquired semantic seam is revalidated and committed");
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == 1,
         "v4 journey settles its scheduled arrival through fixed ticks");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v4 seam journey cleanup");

  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v4 combat test creates independent handle");
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, ARENA_ACTION_TARGETED_Q_STRIKE_V4, &preview,
             sizeof(preview), &required) == ARENA_RESULT_OK && preview.ready == 1,
         "v4 targeted Q acquires stable target facts");
  arena_semantic_command_v4 q = valid_semantic_command_v4(
      1, 1, ARENA_ACTION_TARGETED_Q_STRIKE_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &q, &preview) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1,
         "v4 targeted Q delegates resolution to the canonical combat phase");
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, ARENA_ACTION_CAUSAL_BANDAGE_V4, &preview,
             sizeof(preview), &required) == ARENA_RESULT_OK,
         "v4 Bandage acquires the current semantic target");
  arena_semantic_command_v4 bandage = valid_semantic_command_v4(
      2, 2, ARENA_ACTION_CAUSAL_BANDAGE_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &bandage, &preview) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1,
         "v4 Causal Bandage stays within the canonical ability phase");
  arena_semantic_command_v4 pulse = valid_semantic_command_v4(
      3, 3, ARENA_ACTION_ROUTE_PULSE_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &pulse, NULL) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1,
         "v4 Route Pulse is a zero-payload semantic action");
  expect(arena_simulation_copy_snapshot_v2(handle, &after, sizeof(after), &required) ==
             ARENA_RESULT_OK && after.canonical_hash != before.canonical_hash,
         "v4 journey changes authority only through the fixed-step executor");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v4 combat journey cleanup");

  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v4 rejection test creates handle");
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, ARENA_ACTION_TARGETED_Q_STRIKE_V4, &preview,
             sizeof(preview), &required) == ARENA_RESULT_OK,
         "v4 rejection test acquires a preview");
  preview.primary_id += 1;
  expect(arena_simulation_submit_semantic_action_v4(handle, &q, &preview) ==
             ARENA_RESULT_SEMANTIC_PREVIEW_TAMPERED,
         "v4 tampered target preview rejects before queue admission");
  preview.primary_id -= 1;
  preview.reserved_must_be_zero = 1;
  expect(arena_simulation_submit_semantic_action_v4(handle, &q, &preview) ==
             ARENA_RESULT_INVALID_ARGUMENT,
         "v4 reserved preview bytes reject before native encoding");
  q = valid_semantic_command_v4(1, 1, ARENA_ACTION_TRACK_TRAIL_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &q, NULL) ==
             ARENA_RESULT_SEMANTIC_ACTION_UNSUPPORTED,
         "v4 rich action lacking an executable contract fails closed");
  expect(arena_simulation_copy_snapshot_v2(handle, &after, sizeof(after), &required) ==
             ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v4 private admission failures preserve canonical state");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK &&
             arena_simulation_acquire_semantic_action_preview_v4(
                 handle, ARENA_ACTION_WAIT_V4, &preview, sizeof(preview), &required) ==
                 ARENA_RESULT_INVALID_HANDLE,
         "v4 stale generation handle remains invalid");

  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK &&
             arena_simulation_acquire_semantic_action_preview_v4(
                 handle, ARENA_ACTION_TARGETED_Q_STRIKE_V4, &preview,
                 sizeof(preview), &required) == ARENA_RESULT_OK,
         "v4 stale-preview test acquires the current target observation");
  arena_semantic_command_v4 wait = valid_semantic_command_v4(1, 1, ARENA_ACTION_WAIT_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &wait, NULL) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK,
         "v4 intervening fixed step changes the preview source");
  q = valid_semantic_command_v4(2, 2, ARENA_ACTION_TARGETED_Q_STRIKE_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &q, &preview) ==
             ARENA_RESULT_SEMANTIC_PREVIEW_STALE &&
             arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v4 stale semantic preview cannot bind a later canonical tick");

  arena_simulation_handle first = 0;
  arena_simulation_handle second = 0;
  arena_simulation_config_v1 other_config = valid_config();
  other_config.session_id = UINT64_C(78);
  expect(arena_simulation_create(&config, &first) == ARENA_RESULT_OK &&
             arena_simulation_create(&other_config, &second) == ARENA_RESULT_OK &&
             arena_simulation_acquire_semantic_action_preview_v4(
                 first, ARENA_ACTION_TARGETED_Q_STRIKE_V4, &preview,
                 sizeof(preview), &required) == ARENA_RESULT_OK,
         "v4 cross-session test acquires one handle's target observation");
  q = valid_semantic_command_v4(1, 1, ARENA_ACTION_TARGETED_Q_STRIKE_V4);
  q.session_id = UINT64_C(78);
  expect(arena_simulation_submit_semantic_action_v4(second, &q, &preview) ==
             ARENA_RESULT_SEMANTIC_PREVIEW_WRONG_SESSION &&
             arena_simulation_destroy(first) == ARENA_RESULT_OK &&
             arena_simulation_destroy(second) == ARENA_RESULT_OK,
         "v4 previews cannot cross opaque simulation sessions");
}

static void test_v3_render_handoff_is_atomic_and_downstream(void) {
  static unsigned char rgba[ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3 + 2];
  arena_simulation_handle handle = 0;
  arena_simulation_config_v1 config = valid_config();
  arena_d4_render_request_v3 request = valid_render_request(1, 1);
  arena_d4_render_receipt_v3 receipt;
  arena_snapshot_v2 before;
  arena_snapshot_v2 after;
  uint32_t required_rgba = 0;
  uint32_t required_receipt = 0;
  memset(rgba, 0x5a, sizeof(rgba));
  memset(&receipt, 0x3c, sizeof(receipt));
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK &&
             arena_simulation_copy_snapshot_v2(handle, &before, sizeof(before), &required_receipt) ==
                 ARENA_RESULT_OK,
         "v3 render test creates a canonical source");
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3,
             &receipt, sizeof(receipt), &required_rgba, &required_receipt) == ARENA_RESULT_OK &&
             receipt.struct_size == sizeof(receipt) &&
             receipt.abi_version == ARENA_SIMULATION_ABI_VERSION_V3 &&
             receipt.width == ARENA_D4_RENDER_SAFE_WIDTH_V3 &&
             receipt.height == ARENA_D4_RENDER_SAFE_HEIGHT_V3 &&
             receipt.row_stride_bytes == ARENA_D4_RENDER_SAFE_ROW_BYTES_V3 &&
             receipt.canonical_hash == before.canonical_hash &&
             receipt.projection_hash != 0 && receipt.rgba_hash != 0 &&
             receipt.actor_count == 2 && receipt.draw_record_count != 0 &&
             required_rgba == ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3 &&
             required_receipt == sizeof(receipt) && rgba[0] == 0x5a &&
             rgba[sizeof(rgba) - 1] == 0x5a &&
             !bytes_are(rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3, 0x5a) &&
             arena_simulation_copy_snapshot_v2(handle, &after, sizeof(after), &required_receipt) ==
                 ARENA_RESULT_OK &&
             after.tick == before.tick && after.canonical_hash == before.canonical_hash,
         "render copies an RGBA projection with sentinels intact and no canonical mutation");

  const uint64_t comfort_projection_hash = receipt.projection_hash;
  const uint64_t comfort_rgba_hash = receipt.rgba_hash;
  request.camera_id = 2;
  request.camera_axes[0] = 3;
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3,
             &receipt, sizeof(receipt), &required_rgba, &required_receipt) == ARENA_RESULT_OK &&
             receipt.projection_hash != comfort_projection_hash &&
             receipt.rgba_hash != comfort_rgba_hash &&
             arena_simulation_copy_snapshot_v2(handle, &after, sizeof(after), &required_receipt) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "camera axes alter only the rendered projection and pixels");

  unsigned char short_rgba[16];
  arena_d4_render_receipt_v3 short_receipt;
  memset(short_rgba, 0x9e, sizeof(short_rgba));
  memset(&short_receipt, 0x81, sizeof(short_receipt));
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, short_rgba, sizeof(short_rgba), &short_receipt,
             sizeof(short_receipt), &required_rgba, &required_receipt) ==
             ARENA_RESULT_BUFFER_TOO_SMALL &&
             required_rgba == ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3 &&
             required_receipt == sizeof(short_receipt) &&
             bytes_are(short_rgba, sizeof(short_rgba), 0x9e) &&
             bytes_are(&short_receipt, sizeof(short_receipt), 0x81),
         "RGBA size negotiation leaves both caller output buffers unchanged");

  arena_d4_render_receipt_v3 overlap_receipt;
  memset(&overlap_receipt, 0x27, sizeof(overlap_receipt));
  required_rgba = UINT32_C(0x11223344);
  required_receipt = UINT32_C(0x55667788);
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3,
             &overlap_receipt, sizeof(overlap_receipt), &overlap_receipt.struct_size,
             &required_receipt) == ARENA_RESULT_OUTPUT_OVERLAP &&
             bytes_are(&overlap_receipt, sizeof(overlap_receipt), 0x27) &&
             required_receipt == UINT32_C(0x55667788),
         "any v3 output overlap fails before required-size or receipt mutation");

  memset(rgba + 1, 0x4d, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3);
  memset(&receipt, 0x6e, sizeof(receipt));
  request.cancellation_requested = 1;
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3,
             &receipt, sizeof(receipt), &required_rgba, &required_receipt) ==
             ARENA_RESULT_RENDER_CANCELLED &&
             bytes_are(rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3, 0x4d) &&
             bytes_are(&receipt, sizeof(receipt), 0x6e) &&
             arena_simulation_copy_snapshot_v2(handle, &after, sizeof(after), &required_receipt) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "render cancellation is a non-mutating presentation rejection");
  request.cancellation_requested = 0;
  request.abi_version = 99;
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3,
             &receipt, sizeof(receipt), &required_rgba, &required_receipt) ==
             ARENA_RESULT_UNSUPPORTED_ABI_VERSION &&
             bytes_are(&receipt, sizeof(receipt), 0x6e),
         "unknown render request versions fail closed before output mutation");
  request.abi_version = ARENA_SIMULATION_ABI_VERSION_V3;
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "render lifecycle destroys the authoritative source handle");
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, rgba + 1, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3,
             &receipt, sizeof(receipt), &required_rgba, &required_receipt) ==
             ARENA_RESULT_INVALID_HANDLE && bytes_are(&receipt, sizeof(receipt), 0x6e),
         "stale render handles cannot expose a reused or destroyed source");
}

static void test_v2_d4_semantics_and_disclosure(void) {
  arena_simulation_handle handle = 0;
  arena_simulation_config_v1 config = valid_config();
  uint32_t required = 0;
  arena_capabilities_v2 capabilities;
  unsigned char short_preview[sizeof(arena_d4_transition_preview_v2)];
  memset(short_preview, 0x7a, sizeof(short_preview));
  expect(arena_simulation_get_capabilities_v2(&capabilities, sizeof(capabilities), &required) ==
             ARENA_RESULT_OK &&
             capabilities.maximum_abi_version == ARENA_SIMULATION_ABI_VERSION_V3 &&
             capabilities.maximum_operational_dimension == 4 &&
             (capabilities.feature_flags & ARENA_CAPABILITY_D4_TRANSITION_PREVIEW_V2) != 0,
         "v2 capability negotiation advertises bounded D4 consumers");
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v1 creation remains compatible with v2 consumers");

  arena_d4_transition_preview_v2 overlap_preview;
  memset(&overlap_preview, 0x63, sizeof(overlap_preview));
  expect(arena_simulation_acquire_d4_transition_preview_v2(
             handle, &overlap_preview, sizeof(overlap_preview), &overlap_preview.struct_size) ==
             ARENA_RESULT_OUTPUT_OVERLAP && bytes_are(&overlap_preview, sizeof(overlap_preview), 0x63),
         "v2 preview overlap fails closed without caller-buffer writes");

  arena_command_v2 move = valid_command_v2(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V2);
  expect(arena_simulation_submit_commands_v2(handle, &move, 1) == ARENA_RESULT_OK,
         "v2 semantic ordinary movement queues without payload bytes");
  arena_tick_receipt_v2 receipt;
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == 1 &&
             receipt.d4_rejection == ARENA_D4_REJECTION_NONE_V2,
         "v2 receipt carries stable D4 rejection mapping");

  expect(arena_simulation_acquire_d4_transition_preview_v2(
             handle, (arena_d4_transition_preview_v2*)short_preview, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(arena_d4_transition_preview_v2) &&
             bytes_are(short_preview, sizeof(short_preview), 0x7a),
         "short D4 preview buffer does not disclose or mutate");
  arena_d4_transition_preview_v2 preview;
  expect(arena_simulation_acquire_d4_transition_preview_v2(handle, &preview, sizeof(preview), &required) ==
             ARENA_RESULT_OK && preview.ready == 1 && preview.session_id == 77 &&
             preview.dimension == 4 && preview.destination_axes[3] == 1,
         "D4 preview is copied from the authoritative simulation receipt");

  arena_snapshot_v2 snapshot;
  arena_d4_projection_v2 projection;
  expect(arena_simulation_copy_snapshot_v2(handle, &snapshot, sizeof(snapshot), &required) ==
             ARENA_RESULT_OK && snapshot.dimension == 4 && snapshot.player_axes[0] == 1 &&
             snapshot.ghost_vitality_milliunits == 6000 &&
             snapshot.disclosure_flags == ARENA_D4_DISCLOSURE_ALL_CURRENT_V2,
         "v2 snapshot exposes only declared player-visible D4 facts");
  expect(arena_simulation_copy_d4_projection_v2(handle, &projection, sizeof(projection), &required) ==
             ARENA_RESULT_OK && projection.visible_actor_count == 2 &&
             projection.player_spatial_axes[0] == snapshot.player_axes[0] &&
             projection.player_hidden_axis == snapshot.player_axes[3],
         "projection is a copied observation with an explicit hidden-axis cue");

  arena_command_v2 transit = valid_command_v2(2, 2, ARENA_ACTION_D4_TRANSITION_V2);
  expect(arena_simulation_submit_d4_transition_v2(handle, &transit, &preview) == ARENA_RESULT_OK,
         "semantic transition submit encodes private native payload internally");
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == 1,
         "preview transition commits departure through the fixed tick");
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == 1,
         "preview transition commits scheduled arrival through the fixed tick");
  arena_command_v2 q = valid_command_v2(4, 3, ARENA_ACTION_Q_SPECTRAL_STRIKE_V2);
  expect(arena_simulation_submit_commands_v2(handle, &q, 1) == ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1,
         "semantic Q maps to authoritative combat instead of legacy probe naming");
  expect(arena_simulation_copy_snapshot_v2(handle, &snapshot, sizeof(snapshot), &required) ==
             ARENA_RESULT_OK && snapshot.player_axes[3] == 1 &&
             snapshot.ghost_vitality_milliunits < 5000 && snapshot.ghost_status_count == 1 &&
             snapshot.combat_event_count == 3 && snapshot.universe_ticks == 4 &&
             snapshot.proper_subticks == 8 && snapshot.causal_event_count == 2 &&
             snapshot.last_causal_observation_tick == 4,
         "arrival, combat, time, and causal facts copy from canonical state");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "v2 journey cleanup");
}

static void test_v2_transition_rejections_are_atomic(void) {
  arena_simulation_handle handle = 0;
  arena_simulation_config_v1 config = valid_config();
  uint32_t required = 0;
  arena_tick_receipt_v2 receipt;
  arena_d4_transition_preview_v2 preview;
  arena_snapshot_v2 before;
  arena_snapshot_v2 after;
  arena_command_v2 move = valid_command_v2(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V2);
  arena_command_v2 transit = valid_command_v2(2, 2, ARENA_ACTION_D4_TRANSITION_V2);
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK &&
             arena_simulation_submit_commands_v2(handle, &move, 1) == ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK &&
             arena_simulation_acquire_d4_transition_preview_v2(handle, &preview, sizeof(preview), &required) ==
                 ARENA_RESULT_OK,
         "create a D4 receipt for atomic rejection controls");
  expect(arena_simulation_copy_snapshot_v2(handle, &before, sizeof(before), &required) == ARENA_RESULT_OK,
         "capture canonical observation before bad receipt submit");
  preview.seam_id ^= UINT64_C(1);
  expect(arena_simulation_submit_d4_transition_v2(handle, &transit, &preview) ==
             ARENA_RESULT_D4_PREVIEW_TAMPERED &&
             arena_simulation_copy_snapshot_v2(handle, &after, sizeof(after), &required) == ARENA_RESULT_OK &&
             after.tick == before.tick && after.canonical_hash == before.canonical_hash,
         "tampered preview fails closed without canonical mutation");
  preview.seam_id ^= UINT64_C(1);
  transit.session_id = 88;
  expect(arena_simulation_submit_d4_transition_v2(handle, &transit, &preview) ==
             ARENA_RESULT_D4_PREVIEW_WRONG_SESSION,
         "wrong-session preview receipt has a stable precise rejection");
  transit.session_id = 77;
  transit.abi_version = ARENA_SIMULATION_ABI_VERSION_V1;
  expect(arena_simulation_submit_d4_transition_v2(handle, &transit, &preview) ==
             ARENA_RESULT_UNSUPPORTED_ABI_VERSION,
         "v2 transition rejects an unknown command contract version");
  transit.abi_version = ARENA_SIMULATION_ABI_VERSION_V2;
  arena_command_v2 retreat = valid_command_v2(2, 2, ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V2);
  expect(arena_simulation_submit_commands_v2(handle, &retreat, 1) == ARENA_RESULT_OK &&
             arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.committed == 1 &&
             arena_simulation_submit_d4_transition_v2(handle, &transit, &preview) ==
                 ARENA_RESULT_D4_PREVIEW_STALE,
         "receipt head becomes stale only after an authoritative state change");
  transit.action_kind = 99;
  expect(arena_simulation_submit_d4_transition_v2(handle, &transit, &preview) == ARENA_RESULT_INVALID_ENUM,
         "unknown v2 action rejects before mutation");
  transit = valid_command_v2(3, 3, 99);
  expect(arena_simulation_submit_commands_v2(handle, &transit, 1) == ARENA_RESULT_INVALID_ENUM,
         "unknown semantic command action rejects before queue admission");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "atomic rejection cleanup");
}

static void test_lifecycle_and_command_tick(void) {
  arena_simulation_handle handle = 0;
  arena_simulation_config_v1 config = valid_config();
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK && handle != 0,
         "create returns opaque handle");

  arena_command_v1 command = valid_command(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1);
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_OK,
         "bounded C command converts and queues");

  uint32_t required = 0;
  unsigned char untouched[sizeof(arena_tick_receipt_v1)];
  memset(untouched, 0x5a, sizeof(untouched));
  expect(arena_simulation_advance_one_tick(handle, (arena_tick_receipt_v1*)untouched, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(arena_tick_receipt_v1) &&
             bytes_are(untouched, sizeof(untouched), 0x5a),
         "undersized receipt buffer cannot advance or mutate buffer");

  arena_tick_receipt_v1 overlap_receipt;
  memset(&overlap_receipt, 0x1d, sizeof(overlap_receipt));
  expect(arena_simulation_advance_one_tick(handle, &overlap_receipt, sizeof(overlap_receipt),
                                            &overlap_receipt.abi_version) == ARENA_RESULT_OUTPUT_OVERLAP &&
             bytes_are(&overlap_receipt, sizeof(overlap_receipt), 0x1d),
         "receipt overlap rejects before canonical advancement");

  arena_tick_receipt_v1 receipt;
  expect(arena_simulation_advance_one_tick(handle, &receipt, sizeof(receipt), &required) == ARENA_RESULT_OK &&
             receipt.committed == 1 && receipt.committed_tick == 1 &&
             receipt.command_rejection == ARENA_COMMAND_REJECTION_NONE_V1 && receipt.phase_count == 13,
         "receipt reports canonical committed tick");

  arena_snapshot_v1 snapshot;
  unsigned char untouched_snapshot[sizeof(arena_snapshot_v1)];
  memset(untouched_snapshot, 0x3c, sizeof(untouched_snapshot));
  expect(arena_simulation_copy_snapshot(handle, (arena_snapshot_v1*)untouched_snapshot, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(arena_snapshot_v1) &&
             bytes_are(untouched_snapshot, sizeof(untouched_snapshot), 0x3c),
         "undersized snapshot buffer preserves caller bytes");
  expect(arena_simulation_copy_snapshot(handle, &snapshot, sizeof(snapshot), &required) == ARENA_RESULT_OK &&
             snapshot.tick == 1 && snapshot.actor0_axis0 == 1 &&
             snapshot.canonical_hash == receipt.canonical_hash,
         "snapshot parity reflects C++ canonical state");

  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "destroy releases handle");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_INVALID_HANDLE,
         "double destroy fails without dereference");
  expect(arena_simulation_copy_snapshot(handle, &snapshot, sizeof(snapshot), &required) ==
             ARENA_RESULT_INVALID_HANDLE,
         "stale handle fails without use-after-free");
}

static void test_generation_handles_reuse_and_exhaustion(void) {
  arena_simulation_config_v1 config = valid_config();
  arena_simulation_handle stale = 0;
  arena_simulation_handle replacement = 0;
  arena_snapshot_v1 snapshot;
  uint32_t required = 0;
  expect(arena_simulation_create(&config, &stale) == ARENA_RESULT_OK,
         "create generation-tagged handle");
  expect(arena_simulation_destroy(stale) == ARENA_RESULT_OK, "destroy generation-tagged handle");
  expect(arena_simulation_create(&config, &replacement) == ARENA_RESULT_OK && replacement != stale,
         "reused slot produces a new generation-tagged identity");
  expect(arena_simulation_copy_snapshot(stale, &snapshot, sizeof(snapshot), &required) ==
             ARENA_RESULT_INVALID_HANDLE,
         "stale generation rejects after slot reuse");
  expect(arena_simulation_destroy(replacement) == ARENA_RESULT_OK, "destroy replacement handle");

  arena_simulation_handle handles[ARENA_SIMULATION_MAX_LIVE_HANDLES_V1];
  memset(handles, 0, sizeof(handles));
  for (uint32_t index = 0; index < ARENA_SIMULATION_MAX_LIVE_HANDLES_V1; ++index) {
    expect(arena_simulation_create(&config, &handles[index]) == ARENA_RESULT_OK,
           "bounded registry allocates each advertised live slot");
  }
  expect(arena_simulation_create(&config, &replacement) == ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED,
         "bounded registry reports handle exhaustion");
  for (uint32_t index = 0; index < ARENA_SIMULATION_MAX_LIVE_HANDLES_V1; ++index) {
    expect(arena_simulation_destroy(handles[index]) == ARENA_RESULT_OK,
           "bounded registry destroys exhausted-slot handle");
  }
}

static void test_invalid_inputs_are_fail_closed(void) {
  arena_simulation_handle handle = 0;
  arena_simulation_config_v1 config = valid_config();
  expect(arena_simulation_create(NULL, &handle) == ARENA_RESULT_INVALID_ARGUMENT,
         "null config rejects");
  expect(arena_simulation_create(&config, NULL) == ARENA_RESULT_INVALID_ARGUMENT,
         "null handle output rejects");
  config.struct_size = 0;
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_INVALID_STRUCT_SIZE,
         "wrong config struct size rejects");
  config = valid_config();
  config.abi_version = 2;
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_UNSUPPORTED_ABI_VERSION,
         "wrong config ABI version rejects");
  config = valid_config();
  config.tick_pipeline_version = 2;
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_UNSUPPORTED_PIPELINE_VERSION,
         "unsupported pipeline rejects");

  config = valid_config();
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK, "create for negatives");
  expect(arena_simulation_submit_commands(handle, NULL, 1) == ARENA_RESULT_INVALID_ARGUMENT,
         "null command buffer rejects");
  arena_command_v1 command = valid_command(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1);
  command.struct_size = 0;
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_INVALID_STRUCT_SIZE,
         "wrong command struct size rejects");
  command = valid_command(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1);
  command.abi_version = 2;
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_UNSUPPORTED_ABI_VERSION,
         "wrong command ABI version rejects");
  command = valid_command(1, 1, UINT16_C(99));
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_INVALID_ENUM,
         "invalid action enum rejects");
  command = valid_command(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1);
  command.payload_size = 17;
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_INVALID_PAYLOAD,
         "oversized payload rejects");
  command = valid_command(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1);
  command.tick_pipeline_version = 2;
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_UNSUPPORTED_PIPELINE_VERSION,
         "wrong command pipeline rejects");
  expect(arena_simulation_submit_commands(handle, &command, 9) == ARENA_RESULT_COMMAND_LIMIT_EXCEEDED,
         "oversized command count rejects");
  expect(arena_simulation_submit_commands(0, &command, 1) == ARENA_RESULT_INVALID_HANDLE,
         "null handle rejects");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "negative handle cleanup");
}

int main(void) {
  test_v1_layout_is_frozen();
  test_v2_layout_is_frozen();
  test_v3_render_layout_is_frozen();
  test_version_capabilities_and_size_negotiation();
  test_v6_ghost_ai_unenabled_short_and_overlap_are_atomic();
  test_v7_d5_preflight_and_incomplete_cutover_are_atomic();
  test_d5_semantic_projection_copy_is_atomic();
  test_lifecycle_and_command_tick();
  test_invalid_inputs_are_fail_closed();
  test_generation_handles_reuse_and_exhaustion();
  test_v2_d4_semantics_and_disclosure();
  test_v2_transition_rejections_are_atomic();
  test_v3_render_handoff_is_atomic_and_downstream();
  test_v4_semantic_actions_fail_closed_and_preserve_authority();
  test_v5_persistence_bridge_is_atomic_and_scene_fails_closed();
  if (failures == 0) puts("C ABI focused tests passed");
  return failures == 0 ? 0 : 1;
}
