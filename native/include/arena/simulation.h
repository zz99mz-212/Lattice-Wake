#ifndef ARENA_SIMULATION_H
#define ARENA_SIMULATION_H

#include <stdint.h>
#include <stddef.h>

/*
 * Stable C ABI v1 for the native deterministic simulation proof.
 *
 * Layout and scalar values are host-ABI values, not a save/replay wire format.
 * All caller-provided structs must be naturally aligned and set struct_size to
 * sizeof(their v1 struct).  No pointer returned by this API aliases canonical
 * state: callers own every output buffer and copy is completed before return.
 *
 * Threading: calls are serialized by the ABI implementation.  A call may be
 * made from any thread, but callers must not re-enter this ABI from a callback
 * (there are no callbacks in v1).  Handles are opaque process-local,
 * generation-tagged slot IDs; after destroy or slot reuse, every use of the
 * old ID returns ARENA_RESULT_INVALID_HANDLE.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define ARENA_SIMULATION_ABI_VERSION_V1 UINT32_C(1)
#define ARENA_SIMULATION_ABI_VERSION_V2 UINT32_C(2)
#define ARENA_SIMULATION_ABI_VERSION_V3 UINT32_C(3)
#define ARENA_SIMULATION_ABI_VERSION_V4 UINT32_C(4)
#define ARENA_SIMULATION_ABI_VERSION_V5 UINT32_C(5)
#define ARENA_SIMULATION_ABI_VERSION_V6 UINT32_C(6)
#define ARENA_SIMULATION_ABI_VERSION_V7 UINT32_C(7)
#define ARENA_SIMULATION_TICK_RATE_HZ_V1 UINT32_C(60)
#define ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1 UINT32_C(8)
#define ARENA_SIMULATION_MAX_PAYLOAD_BYTES_V1 UINT32_C(16)
#define ARENA_SIMULATION_PHASE_COUNT_V1 UINT32_C(13)
#define ARENA_SIMULATION_MAX_LIVE_HANDLES_V1 UINT32_C(64)

/* Opaque handle encoding: high 32 bits are a nonzero slot generation; low
 * 32 bits are a one-based registry slot index.  Consumers must not decode it.
 */
#define ARENA_SIMULATION_HANDLE_GENERATION_SHIFT_V1 UINT32_C(32)

typedef uint64_t arena_simulation_handle;

/* Result/action/rejection codes are fixed-width scalars rather than C enums,
 * whose storage and calling convention are implementation-defined. */
typedef uint32_t arena_result;
#define ARENA_RESULT_OK UINT32_C(0)
#define ARENA_RESULT_INVALID_ARGUMENT UINT32_C(1)
#define ARENA_RESULT_UNSUPPORTED_ABI_VERSION UINT32_C(2)
#define ARENA_RESULT_INVALID_STRUCT_SIZE UINT32_C(3)
#define ARENA_RESULT_BUFFER_TOO_SMALL UINT32_C(4)
#define ARENA_RESULT_INVALID_HANDLE UINT32_C(5)
#define ARENA_RESULT_COMMAND_LIMIT_EXCEEDED UINT32_C(6)
#define ARENA_RESULT_INVALID_ENUM UINT32_C(7)
#define ARENA_RESULT_INVALID_PAYLOAD UINT32_C(8)
#define ARENA_RESULT_UNSUPPORTED_PIPELINE_VERSION UINT32_C(9)
#define ARENA_RESULT_ALLOCATION_FAILURE UINT32_C(10)
#define ARENA_RESULT_INTERNAL_FAILURE UINT32_C(11)
#define ARENA_RESULT_OUTPUT_OVERLAP UINT32_C(12)
#define ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED UINT32_C(13)
#define ARENA_RESULT_D4_PREVIEW_UNAVAILABLE UINT32_C(14)
#define ARENA_RESULT_D4_PREVIEW_WRONG_SESSION UINT32_C(15)
#define ARENA_RESULT_D4_PREVIEW_STALE UINT32_C(16)
#define ARENA_RESULT_D4_PREVIEW_TAMPERED UINT32_C(17)
/* v3 render failures are deliberately separate from simulation command
 * rejections.  A render call never advances, queues, imports, or otherwise
 * mutates canonical state. */
#define ARENA_RESULT_RENDER_CANCELLED UINT32_C(18)
#define ARENA_RESULT_RENDER_SOURCE_CHANGED UINT32_C(19)
#define ARENA_RESULT_RENDER_REJECTED UINT32_C(20)
/* v4 semantic previews name only current, player-disclosed facts.  These
 * distinct results are stable C-ABI mappings for private admission failures;
 * consumers must not infer a private native rejection enum from them. */
#define ARENA_RESULT_SEMANTIC_PREVIEW_UNAVAILABLE UINT32_C(21)
#define ARENA_RESULT_SEMANTIC_PREVIEW_WRONG_SESSION UINT32_C(22)
#define ARENA_RESULT_SEMANTIC_PREVIEW_STALE UINT32_C(23)
#define ARENA_RESULT_SEMANTIC_PREVIEW_TAMPERED UINT32_C(24)
#define ARENA_RESULT_SEMANTIC_ACTION_UNSUPPORTED UINT32_C(25)
/* v5 bridge failures distinguish unavailable bounded source material from a
 * caller-supplied artifact that was rejected.  Neither exposes a native
 * persistence/parser status. */
#define ARENA_RESULT_PERSISTENCE_UNAVAILABLE UINT32_C(26)
#define ARENA_RESULT_PERSISTENCE_REJECTED UINT32_C(27)
#define ARENA_RESULT_REPLAY_UNAVAILABLE UINT32_C(28)
#define ARENA_RESULT_SCENE3D_UNAVAILABLE UINT32_C(29)
/* v7 is the first public D5 campaign seam.  The bridge composes its fixed
 * product worldgen evidence internally; callers never pass candidate or
 * admission graphs across this ABI. */
#define ARENA_RESULT_D5_CUTOVER_COMPLETION_REQUIRED UINT32_C(30)
#define ARENA_RESULT_D5_CUTOVER_STALE UINT32_C(31)
#define ARENA_RESULT_D5_CUTOVER_CANCELLED UINT32_C(32)
#define ARENA_RESULT_D5_CUTOVER_REJECTED UINT32_C(33)
#define ARENA_RESULT_D5_NOT_ACTIVE UINT32_C(34)
#define ARENA_RESULT_D5_PREVIEW_STALE UINT32_C(35)
#define ARENA_RESULT_D5_PREVIEW_TAMPERED UINT32_C(36)
#define ARENA_RESULT_D5_INTENT_REJECTED UINT32_C(37)
/* Standalone D6 v1 maps private product-trust failures into stable public
 * categories.  No result reveals verifier, token, migration, or authority
 * implementation details. */
#define ARENA_RESULT_D6_CANCELLED UINT32_C(38)
#define ARENA_RESULT_D6_D5_REQUIRED UINT32_C(39)
#define ARENA_RESULT_D6_D5_OBJECTIVE_REQUIRED UINT32_C(40)
#define ARENA_RESULT_D6_STALE UINT32_C(41)
#define ARENA_RESULT_D6_ALREADY_ACTIVE UINT32_C(42)
#define ARENA_RESULT_D6_NOT_ACTIVE UINT32_C(43)
#define ARENA_RESULT_D6_ADMISSION_REJECTED UINT32_C(44)
#define ARENA_RESULT_D6_PERSISTENCE_UNAVAILABLE UINT32_C(45)
#define ARENA_RESULT_D6_PERSISTENCE_REJECTED UINT32_C(46)
#define ARENA_RESULT_D6_INTENT_REJECTED UINT32_C(47)
#define ARENA_RESULT_D5_AFTERMATH_REJECTED UINT32_C(48)
#define ARENA_RESULT_D5_CONFRONTATION_REJECTED UINT32_C(49)
#define ARENA_RESULT_MIXED_SEVEN_NOT_ACTIVE UINT32_C(50)

typedef uint16_t arena_action_kind_v1;
#define ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1 UINT16_C(1)
#define ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V1 UINT16_C(2)
#define ARENA_ACTION_COMBAT_PROBE_V1 UINT16_C(3)

/* Values are pinned to the simulation command rejection contract. */
typedef uint32_t arena_command_rejection_v1;
#define ARENA_COMMAND_REJECTION_NONE_V1 UINT32_C(0)
#define ARENA_COMMAND_REJECTION_TOO_MANY_COMMANDS_V1 UINT32_C(1)
#define ARENA_COMMAND_REJECTION_UNSUPPORTED_ENVELOPE_VERSION_V1 UINT32_C(2)
#define ARENA_COMMAND_REJECTION_WRONG_SESSION_V1 UINT32_C(3)
#define ARENA_COMMAND_REJECTION_STALE_TICK_V1 UINT32_C(4)
#define ARENA_COMMAND_REJECTION_FUTURE_TICK_V1 UINT32_C(5)
#define ARENA_COMMAND_REJECTION_UNAUTHORIZED_ISSUER_V1 UINT32_C(6)
#define ARENA_COMMAND_REJECTION_DUPLICATE_ISSUER_SEQUENCE_V1 UINT32_C(7)
#define ARENA_COMMAND_REJECTION_UNSUPPORTED_RULESET_V1 UINT32_C(8)
#define ARENA_COMMAND_REJECTION_INCOMPATIBLE_CONTENT_V1 UINT32_C(9)
#define ARENA_COMMAND_REJECTION_UNSUPPORTED_TICK_PIPELINE_V1 UINT32_C(10)
#define ARENA_COMMAND_REJECTION_UNKNOWN_ACTOR_V1 UINT32_C(11)
#define ARENA_COMMAND_REJECTION_UNKNOWN_ACTION_V1 UINT32_C(12)
#define ARENA_COMMAND_REJECTION_MALFORMED_PAYLOAD_V1 UINT32_C(13)
#define ARENA_COMMAND_REJECTION_TICK_OVERFLOW_V1 UINT32_C(14)
#define ARENA_COMMAND_REJECTION_MOVEMENT_OVERFLOW_V1 UINT32_C(15)

typedef struct arena_simulation_config_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t session_id;
  uint64_t master_seed;
  uint64_t ruleset_generation;
  uint64_t content_compatibility_generation;
  uint32_t tick_pipeline_version;
  uint32_t reserved_must_be_zero;
} arena_simulation_config_v1;

/* Bounded, fixed-width semantic command.  payload_size may not exceed 16. */
typedef struct arena_command_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t session_id;
  uint64_t target_tick;
  uint32_t issuer_id;
  uint32_t actor_id;
  uint64_t issuer_sequence;
  uint16_t action_kind;
  uint16_t payload_size;
  uint32_t tick_pipeline_version;
  uint64_t ruleset_generation;
  uint64_t content_compatibility_generation;
  uint8_t payload[ARENA_SIMULATION_MAX_PAYLOAD_BYTES_V1];
} arena_command_v1;

typedef struct arena_tick_receipt_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t committed;
  uint32_t command_rejection;
  uint64_t committed_tick;
  uint64_t canonical_hash;
  uint32_t phase_count;
  uint32_t phases[ARENA_SIMULATION_PHASE_COUNT_V1];
} arena_tick_receipt_v1;

typedef struct arena_snapshot_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t tick;
  int64_t actor0_axis0;
  uint64_t canonical_hash;
} arena_snapshot_v1;

typedef struct arena_capabilities_v1 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t tick_rate_hz;
  uint32_t maximum_commands_per_tick;
  uint32_t maximum_payload_bytes;
  uint32_t phase_count;
  uint32_t supports_immutable_snapshots;
  uint32_t supports_caller_owned_buffers;
} arena_capabilities_v1;

/*
 * ABI v2 adds a semantic D4 consumer surface without changing any v1 layout
 * or symbol.  These structs are host-ABI PODs, not save/replay encodings.
 * They contain only bounded player-disclosed facts.  In particular they never
 * disclose RNG state, topology internals, unseen actors, or mutable canonical
 * storage.  Every output is copied into a caller-owned buffer.
 */
typedef uint32_t arena_action_kind_v2;
#define ARENA_ACTION_MOVE_POSITIVE_AXIS0_V2 UINT32_C(1)
#define ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V2 UINT32_C(2)
#define ARENA_ACTION_Q_SPECTRAL_STRIKE_V2 UINT32_C(3)
#define ARENA_ACTION_D4_TRANSITION_V2 UINT32_C(4)

/* Pinned mirror of the authoritative D4 rejection receipt, never a C++ enum. */
typedef uint32_t arena_d4_rejection_v2;
#define ARENA_D4_REJECTION_NONE_V2 UINT32_C(0)
#define ARENA_D4_REJECTION_SETUP_UNAVAILABLE_V2 UINT32_C(1)
#define ARENA_D4_REJECTION_MALFORMED_INTENT_V2 UINT32_C(2)
#define ARENA_D4_REJECTION_ILLEGAL_MOVEMENT_V2 UINT32_C(3)
#define ARENA_D4_REJECTION_MOVEMENT_STATE_OVERFLOW_V2 UINT32_C(4)
#define ARENA_D4_REJECTION_DUPLICATE_TRANSITION_V2 UINT32_C(5)
#define ARENA_D4_REJECTION_WRONG_SEAM_PREVIEW_V2 UINT32_C(6)
#define ARENA_D4_REJECTION_STALE_ACTOR_PREVIEW_V2 UINT32_C(7)
#define ARENA_D4_REJECTION_TRANSITION_REJECTED_V2 UINT32_C(8)
#define ARENA_D4_REJECTION_ILLEGAL_COMBAT_V2 UINT32_C(9)
#define ARENA_D4_REJECTION_COMBAT_REJECTED_V2 UINT32_C(10)
#define ARENA_D4_REJECTION_CAUSALITY_REJECTED_V2 UINT32_C(11)
#define ARENA_D4_REJECTION_TIME_REJECTED_V2 UINT32_C(12)
#define ARENA_D4_REJECTION_CANONICAL_ENCODING_REJECTED_V2 UINT32_C(13)

#define ARENA_D4_DISCLOSURE_PLAYER_COORDINATES_V2 UINT64_C(0x0001)
#define ARENA_D4_DISCLOSURE_GHOST_COORDINATES_V2 UINT64_C(0x0002)
#define ARENA_D4_DISCLOSURE_GHOST_VITALITY_V2 UINT64_C(0x0004)
#define ARENA_D4_DISCLOSURE_GHOST_STATUS_V2 UINT64_C(0x0008)
#define ARENA_D4_DISCLOSURE_COMBAT_FACTS_V2 UINT64_C(0x0010)
#define ARENA_D4_DISCLOSURE_TIME_FACTS_V2 UINT64_C(0x0020)
#define ARENA_D4_DISCLOSURE_CAUSAL_FACTS_V2 UINT64_C(0x0040)
#define ARENA_D4_DISCLOSURE_ALL_CURRENT_V2 UINT64_C(0x007f)

typedef struct arena_command_v2 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t session_id;
  uint64_t target_tick;
  uint32_t issuer_id;
  uint32_t actor_id;
  uint64_t issuer_sequence;
  arena_action_kind_v2 action_kind;
  uint32_t tick_pipeline_version;
  uint64_t ruleset_generation;
  uint64_t content_compatibility_generation;
} arena_command_v2;

/* An immutable, copied transition receipt.  It can only be acquired from its
 * originating simulation handle.  submit_d4_transition_v2 verifies every
 * field against that handle's current pure preview before constructing the
 * private native command payload; callers never encode those bytes. */
typedef struct arena_d4_transition_preview_v2 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t session_id;
  uint64_t observation_tick;
  uint64_t canonical_hash;
  uint64_t seam_id;
  uint64_t actor_state_head;
  uint64_t expires_at_tick;
  uint64_t arrival_tick;
  int64_t destination_axes[4];
  uint32_t dimension;
  uint32_t player_phase;
  uint32_t ready;
  uint32_t reserved_must_be_zero;
} arena_d4_transition_preview_v2;

typedef struct arena_tick_receipt_v2 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t committed;
  arena_command_rejection_v1 command_rejection;
  uint64_t committed_tick;
  uint64_t canonical_hash;
  uint32_t phase_count;
  uint32_t phases[ARENA_SIMULATION_PHASE_COUNT_V1];
  arena_d4_rejection_v2 d4_rejection;
  uint32_t reserved_must_be_zero;
} arena_tick_receipt_v2;

/* A player-visible D4 observation.  A field is meaningful only when its
 * corresponding ARENA_D4_DISCLOSURE_* bit is set.  The current vertical slice
 * discloses the resident player/ghost and its public combat/time/causal facts;
 * it does not enumerate other actors or topology. */
typedef struct arena_snapshot_v2 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t tick;
  uint64_t canonical_hash;
  uint32_t dimension;
  uint32_t player_phase;
  int64_t player_axes[4];
  int64_t ghost_axes[4];
  int32_t ghost_vitality_milliunits;
  uint32_t ghost_status_count;
  uint32_t combat_event_count;
  uint32_t causal_event_count;
  uint64_t disclosure_flags;
  uint64_t universe_ticks;
  uint64_t proper_subticks;
  uint64_t last_causal_observation_tick;
} arena_snapshot_v2;

/* Projection is a bounded observation product, not geometry or collision
 * authority.  spatial_axes are the exact axes 0..2; hidden_axis is axis 3 so
 * a presentation client can truthfully show the D4 cue without inventing state.
 */
typedef struct arena_d4_projection_v2 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t observation_tick;
  uint64_t canonical_hash;
  uint32_t dimension;
  uint32_t visible_actor_count;
  int64_t player_spatial_axes[3];
  int64_t ghost_spatial_axes[3];
  int64_t player_hidden_axis;
  int64_t ghost_hidden_axis;
  uint64_t disclosure_flags;
} arena_d4_projection_v2;

typedef struct arena_capabilities_v2 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_abi_version;
  uint32_t maximum_operational_dimension;
  uint64_t feature_flags;
  uint32_t maximum_commands_per_tick;
  uint32_t reserved_must_be_zero;
} arena_capabilities_v2;

#define ARENA_CAPABILITY_D4_SEMANTIC_ACTIONS_V2 UINT64_C(0x0001)
#define ARENA_CAPABILITY_D4_TRANSITION_PREVIEW_V2 UINT64_C(0x0002)
#define ARENA_CAPABILITY_D4_PROJECTION_V2 UINT64_C(0x0004)
#define ARENA_CAPABILITY_D4_DISCLOSURE_SNAPSHOT_V2 UINT64_C(0x0008)

/*
 * ABI v3 is an additive, caller-owned RGBA handoff for the D4 Safe CPU frame.
 * It consumes a simulation snapshot under the handle lock and publishes a
 * copied image; it is never a second simulation authority.  This first
 * contract deliberately fixes the safe frame at 320x180.  Future scalable
 * render tiers require a later ABI revision/capability rather than silently
 * changing this bounded work and memory contract.
 */
#define ARENA_D4_RENDER_SAFE_WIDTH_V3 UINT32_C(320)
#define ARENA_D4_RENDER_SAFE_HEIGHT_V3 UINT32_C(180)
#define ARENA_D4_RENDER_SAFE_ROW_BYTES_V3 UINT32_C(1280)
#define ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3 UINT32_C(230400)

typedef struct arena_d4_render_request_v3 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t width;
  uint32_t height;
  uint32_t row_stride_bytes;
  /* A copied cancellation state, not a callback or retained pointer.  Only
   * zero and one are valid; one returns RENDER_CANCELLED before any pixel or
   * receipt write. */
  uint32_t cancellation_requested;
  uint64_t camera_id;
  uint64_t camera_revision;
  uint8_t camera_axes[3];
  int8_t camera_signs[3];
  uint8_t reserved_must_be_zero[2];
} arena_d4_render_request_v3;

/* All receipt fields are facts already disclosed by the rendered frame.  The
 * compact counts deliberately omit draw records, actor identities, topology
 * storage, RNG, and any mutable canonical pointer. */
typedef struct arena_d4_render_receipt_v3 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t source_generation;
  uint64_t simulation_tick;
  uint64_t canonical_hash;
  uint64_t projection_hash;
  uint64_t rgba_hash;
  uint32_t width;
  uint32_t height;
  uint32_t row_stride_bytes;
  uint32_t segment_count;
  uint32_t actor_count;
  uint32_t portal_preview_count;
  uint32_t draw_record_count;
} arena_d4_render_receipt_v3;

typedef struct arena_capabilities_v3 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_abi_version;
  uint32_t maximum_operational_dimension;
  uint64_t feature_flags;
  uint32_t safe_width;
  uint32_t safe_height;
  uint32_t safe_row_bytes;
  uint32_t safe_rgba_bytes;
} arena_capabilities_v3;

#define ARENA_CAPABILITY_D4_SAFE_RGBA_RENDER_V3 UINT64_C(0x0010)
#define ARENA_CAPABILITY_D4_RENDER_CAMERA_FRAME_V3 UINT64_C(0x0020)
#define ARENA_CAPABILITY_D4_RENDER_ATOMIC_OUTPUT_V3 UINT64_C(0x0040)

/*
 * ABI v4 admits only the ActionKind v2 mechanics implemented by the current
 * deterministic D4 slice.  `arena_semantic_command_v4` is deliberately
 * payload-free: observed topology, seam receipt, and target identities are
 * acquired from this handle then encoded little-endian by the native owner
 * while it holds the handle lock.  These host-ABI PODs are not save/replay
 * encodings; no pointer, native object representation, or hidden payload
 * crosses the boundary.
 */
typedef uint32_t arena_action_kind_v4;
#define ARENA_ACTION_MOVE_POSITIVE_AXIS0_V4 UINT32_C(1)
#define ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V4 UINT32_C(2)
#define ARENA_ACTION_WAIT_V4 UINT32_C(4)
#define ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4 UINT32_C(5)
#define ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4 UINT32_C(6)
#define ARENA_ACTION_TARGETED_Q_STRIKE_V4 UINT32_C(7)
#define ARENA_ACTION_ROUTE_PULSE_V4 UINT32_C(8)
#define ARENA_ACTION_CAUSAL_BANDAGE_V4 UINT32_C(9)
/* Known ActionKind v2 values which still lack an executable v4 contract. */
#define ARENA_ACTION_TRACK_TRAIL_V4 UINT32_C(10)
#define ARENA_ACTION_DENY_SEAM_V4 UINT32_C(11)
/* Objective Guard is executable through an exact native-issued preview. */
#define ARENA_ACTION_GUARD_OBJECTIVE_V4 UINT32_C(12)
/* Boss actions are owned by the native resident policy, not public players. */
#define ARENA_ACTION_TELEGRAPH_BOSS_STRIKE_V4 UINT32_C(13)
#define ARENA_ACTION_COMMIT_BOSS_STRIKE_V4 UINT32_C(14)

typedef struct arena_semantic_command_v4 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t session_id;
  uint64_t target_tick;
  uint32_t issuer_id;
  uint32_t actor_id;
  uint64_t issuer_sequence;
  arena_action_kind_v4 action_kind;
  uint32_t tick_pipeline_version;
  uint64_t ruleset_generation;
  uint64_t content_compatibility_generation;
} arena_semantic_command_v4;

/* `primary_id`/`secondary_id` are semantic values whose meaning is fixed by
 * action_kind: observed edge/topology head, seam receipt/topology head, or
 * target universe generation/spawn serial.  They are copied, never retained.
 * `ready == 0` has no submit authority. */
typedef struct arena_semantic_action_preview_v4 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint64_t session_id;
  uint64_t observation_tick;
  uint64_t canonical_hash;
  arena_action_kind_v4 action_kind;
  uint32_t ready;
  uint64_t primary_id;
  uint64_t secondary_id;
  uint32_t reserved_must_be_zero;
  uint32_t reserved_padding_must_be_zero;
} arena_semantic_action_preview_v4;

typedef struct arena_capabilities_v4 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_abi_version;
  uint32_t maximum_operational_dimension;
  uint64_t feature_flags;
  uint32_t maximum_commands_per_tick;
  uint32_t semantic_preview_bytes;
  uint32_t reserved_must_be_zero;
  uint32_t reserved_padding_must_be_zero;
} arena_capabilities_v4;

#define ARENA_CAPABILITY_SEMANTIC_ACTIONS_V4 UINT64_C(0x0080)
#define ARENA_CAPABILITY_SEMANTIC_PREVIEWS_V4 UINT64_C(0x0100)
#define ARENA_CAPABILITY_SEMANTIC_CANCEL_V4 UINT64_C(0x0200)

/* ABI v5 is the live-handle bridge to portable artifacts and Scene3D. Its
 * feature bits identify routes actually usable by this binary, not a product
 * promise. A source route remains clear until its immutable producer exists. */
typedef struct arena_capabilities_v5 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_abi_version;
  uint32_t maximum_operational_dimension;
  uint64_t feature_flags;
  uint32_t maximum_artifact_bytes;
  uint32_t maximum_replay_ticks;
  uint32_t reserved_must_be_zero;
  uint32_t reserved_padding_must_be_zero;
} arena_capabilities_v5;

/* A live-handle restore receipt deliberately differs from the standalone
 * persistence receipt: it additionally tells the public issuer-0 command
 * channel which exact sequence to admit next.  This prevents a C#/C consumer
 * from guessing restored authority state after a successful replacement. A
 * zero next_issuer_sequence means the restored channel is exhausted. */
typedef struct arena_simulation_restore_receipt_v5 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t artifact_kind;
  uint32_t restored;
  uint64_t tick;
  uint64_t canonical_hash;
  uint64_t artifact_bytes;
  uint64_t next_issuer0_sequence;
} arena_simulation_restore_receipt_v5;

#define ARENA_CAPABILITY_RESUMABLE_SAVE_EXPORT_V5 UINT64_C(0x0400)
#define ARENA_CAPABILITY_RESUMABLE_SAVE_REPLACE_V5 UINT64_C(0x0800)
#define ARENA_CAPABILITY_REPLAY_EXPORT_V5 UINT64_C(0x1000)
#define ARENA_CAPABILITY_SCENE3D_RENDER_V5 UINT64_C(0x2000)

/* v6 exposes the already-admitted combined ghost-AI fixed tick as one atomic
 * simulation operation. The policy stays native-owned: callers supply only a
 * stale-source guard and receive copied bounded metrics/receipt facts. */
typedef uint32_t arena_live_ghost_ai_tick_status_v6;
#define ARENA_LIVE_GHOST_AI_POLICY_COMMAND_COMMITTED_V6 UINT32_C(0)
#define ARENA_LIVE_GHOST_AI_FALLBACK_COMMAND_COMMITTED_V6 UINT32_C(1)
#define ARENA_LIVE_GHOST_AI_INVALID_HANDLE_V6 UINT32_C(2)
#define ARENA_LIVE_GHOST_AI_NOT_ENABLED_V6 UINT32_C(3)
#define ARENA_LIVE_GHOST_AI_INVALID_CONFIGURATION_V6 UINT32_C(4)
#define ARENA_LIVE_GHOST_AI_CANONICAL_COPY_UNAVAILABLE_V6 UINT32_C(5)
#define ARENA_LIVE_GHOST_AI_STALE_EXPECTED_CANONICAL_HASH_V6 UINT32_C(6)
#define ARENA_LIVE_GHOST_AI_COMMAND_BATCH_FULL_V6 UINT32_C(7)
#define ARENA_LIVE_GHOST_AI_GHOST_ISSUER_CONFLICT_V6 UINT32_C(8)
#define ARENA_LIVE_GHOST_AI_FALLBACK_UNAVAILABLE_V6 UINT32_C(9)
#define ARENA_LIVE_GHOST_AI_TICK_REJECTED_V6 UINT32_C(10)

typedef struct arena_live_ghost_ai_tick_request_v6 {
  uint32_t struct_size;
  uint32_t abi_version;
  /* Zero accepts the handle-locked copied canonical hash. Nonzero is a
   * stale-source guard and never becomes policy input. */
  uint64_t expected_canonical_hash;
} arena_live_ghost_ai_tick_request_v6;

typedef struct arena_live_ghost_ai_tick_receipt_v6 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_live_ghost_ai_tick_status_v6 status;
  uint32_t contract_version;
  uint64_t policy_identity;
  uint64_t catalog_digest;
  uint64_t source_canonical_hash;
  uint64_t source_state_digest;
  uint64_t source_tick;
  uint64_t work_budget_units;
  uint64_t operations_examined;
  uint32_t caller_command_count;
  uint32_t submitted_command_count;
  uint32_t used_policy_command;
  uint32_t used_wait_fallback;
  uint32_t tick_committed;
  arena_command_rejection_v1 tick_command_rejection;
  uint64_t tick_committed_tick;
  uint64_t tick_canonical_hash;
  uint32_t tick_phase_count;
  uint32_t tick_phases[ARENA_SIMULATION_PHASE_COUNT_V1];
} arena_live_ghost_ai_tick_receipt_v6;

typedef struct arena_capabilities_v6 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_abi_version;
  uint32_t maximum_operational_dimension;
  uint64_t feature_flags;
  uint32_t maximum_commands_per_tick;
  uint32_t maximum_tick_phase_count;
  uint64_t maximum_work_budget_units;
  uint32_t reserved_must_be_zero;
  uint32_t reserved_padding_must_be_zero;
} arena_capabilities_v6;

#define ARENA_CAPABILITY_LIVE_GHOST_AI_FIXED_TICK_V6 UINT64_C(0x4000)

/* v7 is deliberately a compact campaign consumer contract, rather than a
 * topology/worldgen import surface.  Its fixed route count is a declared
 * player-disclosure bound, not an invitation to enumerate a world. */
#define ARENA_D5_ROUTE_PREVIEW_COUNT_V7 UINT32_C(2)

typedef uint32_t arena_d5_cutover_status_v7;
#define ARENA_D5_CUTOVER_CUT_OVER_V7 UINT32_C(0)
#define ARENA_D5_CUTOVER_ALREADY_IN_D5_V7 UINT32_C(1)
#define ARENA_D5_CUTOVER_CANCELLED_V7 UINT32_C(2)
#define ARENA_D5_CUTOVER_STALE_CANONICAL_HASH_V7 UINT32_C(3)
#define ARENA_D5_CUTOVER_COMPLETION_REQUIRED_V7 UINT32_C(4)
#define ARENA_D5_CUTOVER_REJECTED_V7 UINT32_C(5)

typedef uint32_t arena_d5_intent_kind_v7;
#define ARENA_D5_INTENT_SELECT_ROUTE_V7 UINT32_C(1)
#define ARENA_D5_INTENT_TRAVERSE_ORDINARY_EDGE_V7 UINT32_C(2)
#define ARENA_D5_INTENT_COMMIT_SEAM_V7 UINT32_C(3)
#define ARENA_D5_INTENT_SETTLE_TRANSIT_V7 UINT32_C(4)

typedef uint32_t arena_d5_route_step_kind_v7;
#define ARENA_D5_ROUTE_STEP_ORDINARY_EDGE_V7 UINT32_C(1)
#define ARENA_D5_ROUTE_STEP_SEAM_V7 UINT32_C(2)

typedef uint32_t arena_d5_intent_status_v7;
#define ARENA_D5_INTENT_COMMITTED_V7 UINT32_C(0)
#define ARENA_D5_INTENT_NOT_IN_D5_V7 UINT32_C(1)
#define ARENA_D5_INTENT_OBJECTIVE_COMPLETE_V7 UINT32_C(2)
#define ARENA_D5_INTENT_STALE_PREVIEW_V7 UINT32_C(3)
#define ARENA_D5_INTENT_ILLEGAL_ROUTE_V7 UINT32_C(4)
#define ARENA_D5_INTENT_ILLEGAL_STEP_V7 UINT32_C(5)
#define ARENA_D5_INTENT_ILLEGAL_TRANSIT_V7 UINT32_C(6)
#define ARENA_D5_INTENT_TRANSIT_NOT_DUE_V7 UINT32_C(7)
#define ARENA_D5_INTENT_ARITHMETIC_OVERFLOW_V7 UINT32_C(8)

typedef struct arena_d5_cutover_request_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  /* Zero accepts the handle-locked D4 canonical head. */
  uint64_t expected_d4_canonical_hash;
  uint32_t cancellation_requested;
  uint32_t reserved_must_be_zero;
} arena_d5_cutover_request_v7;

typedef struct arena_d5_cutover_receipt_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d5_cutover_status_v7 status;
  uint32_t campaign_phase;
  uint64_t source_d4_canonical_hash;
  uint64_t campaign_hash;
  uint64_t d4_anchor_digest;
  uint64_t d5_canonical_head;
  uint32_t cutover_committed;
  uint32_t reserved_must_be_zero;
} arena_d5_cutover_receipt_v7;

typedef struct arena_d5_campaign_snapshot_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t campaign_phase;
  uint32_t d5_active;
  uint32_t objective_complete;
  uint32_t transit_phase;
  uint64_t campaign_hash;
  uint64_t d4_anchor_digest;
  uint64_t d4_completion_digest;
  uint64_t policy_digest;
  uint64_t world_candidate_digest;
  uint64_t world_admission_evidence_head;
  uint64_t tick;
  uint64_t canonical_head;
  uint64_t node_id;
  int64_t axes[5];
  uint64_t energy;
  uint64_t selected_route_id;
  uint32_t next_route_step;
  uint32_t reserved_must_be_zero;
} arena_d5_campaign_snapshot_v7;

typedef struct arena_d5_route_preview_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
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
  uint32_t reserved_must_be_zero;
} arena_d5_route_preview_v7;

typedef struct arena_d5_route_previews_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t route_count;
  uint32_t reserved_must_be_zero;
  arena_d5_route_preview_v7 routes[ARENA_D5_ROUTE_PREVIEW_COUNT_V7];
} arena_d5_route_previews_v7;

/* A copied disclosure of the exact next ordinary route step.  This is issued
 * only for the selected route, its current step, and the current campaign
 * head; it is not an import format for topology.  `target_disclosed` is zero
 * when the admitted projection contract does not permit coordinate labels. */
typedef struct arena_d5_route_step_preview_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t ready;
  uint32_t step_index;
  arena_d5_route_step_kind_v7 step_kind;
  uint32_t target_disclosed;
  uint32_t required_hidden_axis;
  uint32_t reserved_must_be_zero;
  uint64_t route_id;
  uint64_t authority_head;
  uint64_t transition_id;
  uint64_t from_node_id;
  uint64_t target_node_id;
  int64_t target_axes[5];
  uint64_t route_energy_cost;
  uint64_t route_transit_ticks;
  uint64_t route_cooldown_ticks;
  uint32_t route_maximum_risk_basis_points;
  uint32_t reserved2_must_be_zero;
  uint64_t projection_disclosure_flags;
} arena_d5_route_step_preview_v7;

typedef struct arena_d5_seam_preview_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t ready;
  uint32_t transit_status;
  uint64_t route_id;
  uint64_t authority_head;
  uint64_t seam_id;
  uint64_t observation_tick;
  uint64_t arrival_tick;
  uint64_t expires_at_tick;
  uint64_t remaining_energy;
  uint64_t cooldown_until_tick;
  int64_t destination_axes[5];
  uint32_t return_policy;
  uint32_t source_transit_phase;
} arena_d5_seam_preview_v7;

typedef struct arena_d5_intent_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d5_intent_kind_v7 kind;
  uint32_t reserved_must_be_zero;
  uint64_t route_id;
  uint64_t transition_id;
  uint64_t authority_head;
  uint64_t target_tick;
} arena_d5_intent_v7;

typedef struct arena_d5_intent_receipt_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  arena_d5_intent_status_v7 status;
  uint32_t committed;
  uint64_t canonical_head;
  uint64_t committed_tick;
  uint64_t campaign_hash;
  uint64_t reserved_must_be_zero;
} arena_d5_intent_receipt_v7;

typedef struct arena_capabilities_v7 {
  uint32_t struct_size;
  uint32_t abi_version;
  uint32_t maximum_abi_version;
  uint32_t maximum_operational_dimension;
  uint64_t feature_flags;
  uint32_t route_preview_count;
  uint32_t maximum_axes_per_campaign_snapshot;
  uint32_t maximum_seam_preview_bytes;
  uint32_t reserved_must_be_zero;
} arena_capabilities_v7;

#define ARENA_CAPABILITY_D5_SAME_HANDLE_CUTOVER_V7 UINT64_C(0x8000)
#define ARENA_CAPABILITY_D5_CAMPAIGN_SNAPSHOT_V7 UINT64_C(0x10000)
#define ARENA_CAPABILITY_D5_BOUNDED_ROUTE_PREVIEWS_V7 UINT64_C(0x20000)
#define ARENA_CAPABILITY_D5_SEAM_PREVIEW_V7 UINT64_C(0x40000)
#define ARENA_CAPABILITY_D5_INTENTS_V7 UINT64_C(0x80000)
#define ARENA_CAPABILITY_D5_ROUTE_STEP_PREVIEW_V7 UINT64_C(0x100000)
#define ARENA_CAPABILITY_D5_PLURAL_ACCOUNTABILITY_V7 UINT64_C(0x200000)

/* Frozen v1 host-ABI layout constants.  Persisted/network encodings remain
 * independent and explicitly little endian in their owning contracts. */
#define ARENA_SIMULATION_CONFIG_V1_SIZE UINT32_C(48)
#define ARENA_SIMULATION_CONFIG_V1_ALIGN UINT32_C(8)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_SESSION_ID UINT32_C(8)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_MASTER_SEED UINT32_C(16)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_RULESET_GENERATION UINT32_C(24)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_CONTENT_COMPATIBILITY_GENERATION UINT32_C(32)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_TICK_PIPELINE_VERSION UINT32_C(40)
#define ARENA_SIMULATION_CONFIG_V1_OFFSET_RESERVED UINT32_C(44)

#define ARENA_COMMAND_V1_SIZE UINT32_C(80)
#define ARENA_COMMAND_V1_ALIGN UINT32_C(8)
#define ARENA_COMMAND_V1_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_COMMAND_V1_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_COMMAND_V1_OFFSET_SESSION_ID UINT32_C(8)
#define ARENA_COMMAND_V1_OFFSET_TARGET_TICK UINT32_C(16)
#define ARENA_COMMAND_V1_OFFSET_ISSUER_ID UINT32_C(24)
#define ARENA_COMMAND_V1_OFFSET_ACTOR_ID UINT32_C(28)
#define ARENA_COMMAND_V1_OFFSET_ISSUER_SEQUENCE UINT32_C(32)
#define ARENA_COMMAND_V1_OFFSET_ACTION_KIND UINT32_C(40)
#define ARENA_COMMAND_V1_OFFSET_PAYLOAD_SIZE UINT32_C(42)
#define ARENA_COMMAND_V1_OFFSET_TICK_PIPELINE_VERSION UINT32_C(44)
#define ARENA_COMMAND_V1_OFFSET_RULESET_GENERATION UINT32_C(48)
#define ARENA_COMMAND_V1_OFFSET_CONTENT_COMPATIBILITY_GENERATION UINT32_C(56)
#define ARENA_COMMAND_V1_OFFSET_PAYLOAD UINT32_C(64)

#define ARENA_TICK_RECEIPT_V1_SIZE UINT32_C(88)
#define ARENA_TICK_RECEIPT_V1_ALIGN UINT32_C(8)
#define ARENA_TICK_RECEIPT_V1_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_TICK_RECEIPT_V1_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_TICK_RECEIPT_V1_OFFSET_COMMITTED UINT32_C(8)
#define ARENA_TICK_RECEIPT_V1_OFFSET_COMMAND_REJECTION UINT32_C(12)
#define ARENA_TICK_RECEIPT_V1_OFFSET_COMMITTED_TICK UINT32_C(16)
#define ARENA_TICK_RECEIPT_V1_OFFSET_CANONICAL_HASH UINT32_C(24)
#define ARENA_TICK_RECEIPT_V1_OFFSET_PHASE_COUNT UINT32_C(32)
#define ARENA_TICK_RECEIPT_V1_OFFSET_PHASES UINT32_C(36)

#define ARENA_SNAPSHOT_V1_SIZE UINT32_C(32)
#define ARENA_SNAPSHOT_V1_ALIGN UINT32_C(8)
#define ARENA_SNAPSHOT_V1_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_SNAPSHOT_V1_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_SNAPSHOT_V1_OFFSET_TICK UINT32_C(8)
#define ARENA_SNAPSHOT_V1_OFFSET_ACTOR0_AXIS0 UINT32_C(16)
#define ARENA_SNAPSHOT_V1_OFFSET_CANONICAL_HASH UINT32_C(24)

#define ARENA_CAPABILITIES_V1_SIZE UINT32_C(32)
#define ARENA_CAPABILITIES_V1_ALIGN UINT32_C(4)
#define ARENA_CAPABILITIES_V1_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_CAPABILITIES_V1_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_CAPABILITIES_V1_OFFSET_TICK_RATE_HZ UINT32_C(8)
#define ARENA_CAPABILITIES_V1_OFFSET_MAXIMUM_COMMANDS UINT32_C(12)
#define ARENA_CAPABILITIES_V1_OFFSET_MAXIMUM_PAYLOAD UINT32_C(16)
#define ARENA_CAPABILITIES_V1_OFFSET_PHASE_COUNT UINT32_C(20)
#define ARENA_CAPABILITIES_V1_OFFSET_IMMUTABLE_SNAPSHOTS UINT32_C(24)
#define ARENA_CAPABILITIES_V1_OFFSET_CALLER_OWNED_BUFFERS UINT32_C(28)

#define ARENA_COMMAND_V2_SIZE UINT32_C(64)
#define ARENA_COMMAND_V2_ALIGN UINT32_C(8)
#define ARENA_COMMAND_V2_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_COMMAND_V2_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_COMMAND_V2_OFFSET_SESSION_ID UINT32_C(8)
#define ARENA_COMMAND_V2_OFFSET_TARGET_TICK UINT32_C(16)
#define ARENA_COMMAND_V2_OFFSET_ISSUER_ID UINT32_C(24)
#define ARENA_COMMAND_V2_OFFSET_ACTOR_ID UINT32_C(28)
#define ARENA_COMMAND_V2_OFFSET_ISSUER_SEQUENCE UINT32_C(32)
#define ARENA_COMMAND_V2_OFFSET_ACTION_KIND UINT32_C(40)
#define ARENA_COMMAND_V2_OFFSET_TICK_PIPELINE_VERSION UINT32_C(44)
#define ARENA_COMMAND_V2_OFFSET_RULESET_GENERATION UINT32_C(48)
#define ARENA_COMMAND_V2_OFFSET_CONTENT_COMPATIBILITY_GENERATION UINT32_C(56)

#define ARENA_D4_TRANSITION_PREVIEW_V2_SIZE UINT32_C(112)
#define ARENA_D4_TRANSITION_PREVIEW_V2_ALIGN UINT32_C(8)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_SESSION_ID UINT32_C(8)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_OBSERVATION_TICK UINT32_C(16)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_CANONICAL_HASH UINT32_C(24)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_SEAM_ID UINT32_C(32)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_ACTOR_STATE_HEAD UINT32_C(40)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_EXPIRES_AT_TICK UINT32_C(48)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_ARRIVAL_TICK UINT32_C(56)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_DESTINATION_AXES UINT32_C(64)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_DIMENSION UINT32_C(96)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_PLAYER_PHASE UINT32_C(100)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_READY UINT32_C(104)
#define ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_RESERVED UINT32_C(108)

#define ARENA_TICK_RECEIPT_V2_SIZE UINT32_C(96)
#define ARENA_TICK_RECEIPT_V2_ALIGN UINT32_C(8)
#define ARENA_TICK_RECEIPT_V2_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_TICK_RECEIPT_V2_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_TICK_RECEIPT_V2_OFFSET_COMMITTED UINT32_C(8)
#define ARENA_TICK_RECEIPT_V2_OFFSET_COMMAND_REJECTION UINT32_C(12)
#define ARENA_TICK_RECEIPT_V2_OFFSET_COMMITTED_TICK UINT32_C(16)
#define ARENA_TICK_RECEIPT_V2_OFFSET_CANONICAL_HASH UINT32_C(24)
#define ARENA_TICK_RECEIPT_V2_OFFSET_PHASE_COUNT UINT32_C(32)
#define ARENA_TICK_RECEIPT_V2_OFFSET_PHASES UINT32_C(36)
#define ARENA_TICK_RECEIPT_V2_OFFSET_D4_REJECTION UINT32_C(88)
#define ARENA_TICK_RECEIPT_V2_OFFSET_RESERVED UINT32_C(92)

#define ARENA_SNAPSHOT_V2_SIZE UINT32_C(144)
#define ARENA_SNAPSHOT_V2_ALIGN UINT32_C(8)
#define ARENA_SNAPSHOT_V2_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_SNAPSHOT_V2_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_SNAPSHOT_V2_OFFSET_TICK UINT32_C(8)
#define ARENA_SNAPSHOT_V2_OFFSET_CANONICAL_HASH UINT32_C(16)
#define ARENA_SNAPSHOT_V2_OFFSET_DIMENSION UINT32_C(24)
#define ARENA_SNAPSHOT_V2_OFFSET_PLAYER_PHASE UINT32_C(28)
#define ARENA_SNAPSHOT_V2_OFFSET_PLAYER_AXES UINT32_C(32)
#define ARENA_SNAPSHOT_V2_OFFSET_GHOST_AXES UINT32_C(64)
#define ARENA_SNAPSHOT_V2_OFFSET_GHOST_VITALITY UINT32_C(96)
#define ARENA_SNAPSHOT_V2_OFFSET_GHOST_STATUS_COUNT UINT32_C(100)
#define ARENA_SNAPSHOT_V2_OFFSET_COMBAT_EVENT_COUNT UINT32_C(104)
#define ARENA_SNAPSHOT_V2_OFFSET_CAUSAL_EVENT_COUNT UINT32_C(108)
#define ARENA_SNAPSHOT_V2_OFFSET_DISCLOSURE_FLAGS UINT32_C(112)
#define ARENA_SNAPSHOT_V2_OFFSET_UNIVERSE_TICKS UINT32_C(120)
#define ARENA_SNAPSHOT_V2_OFFSET_PROPER_SUBTICKS UINT32_C(128)
#define ARENA_SNAPSHOT_V2_OFFSET_LAST_CAUSAL_OBSERVATION_TICK UINT32_C(136)

#define ARENA_D4_PROJECTION_V2_SIZE UINT32_C(104)
#define ARENA_D4_PROJECTION_V2_ALIGN UINT32_C(8)
#define ARENA_D4_PROJECTION_V2_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_D4_PROJECTION_V2_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_D4_PROJECTION_V2_OFFSET_OBSERVATION_TICK UINT32_C(8)
#define ARENA_D4_PROJECTION_V2_OFFSET_CANONICAL_HASH UINT32_C(16)
#define ARENA_D4_PROJECTION_V2_OFFSET_DIMENSION UINT32_C(24)
#define ARENA_D4_PROJECTION_V2_OFFSET_VISIBLE_ACTOR_COUNT UINT32_C(28)
#define ARENA_D4_PROJECTION_V2_OFFSET_PLAYER_SPATIAL_AXES UINT32_C(32)
#define ARENA_D4_PROJECTION_V2_OFFSET_GHOST_SPATIAL_AXES UINT32_C(56)
#define ARENA_D4_PROJECTION_V2_OFFSET_PLAYER_HIDDEN_AXIS UINT32_C(80)
#define ARENA_D4_PROJECTION_V2_OFFSET_GHOST_HIDDEN_AXIS UINT32_C(88)
#define ARENA_D4_PROJECTION_V2_OFFSET_DISCLOSURE_FLAGS UINT32_C(96)

#define ARENA_CAPABILITIES_V2_SIZE UINT32_C(32)
#define ARENA_CAPABILITIES_V2_ALIGN UINT32_C(8)
#define ARENA_CAPABILITIES_V2_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_CAPABILITIES_V2_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_CAPABILITIES_V2_OFFSET_MAXIMUM_ABI_VERSION UINT32_C(8)
#define ARENA_CAPABILITIES_V2_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION UINT32_C(12)
#define ARENA_CAPABILITIES_V2_OFFSET_FEATURE_FLAGS UINT32_C(16)
#define ARENA_CAPABILITIES_V2_OFFSET_MAXIMUM_COMMANDS UINT32_C(24)
#define ARENA_CAPABILITIES_V2_OFFSET_RESERVED UINT32_C(28)

#define ARENA_D4_RENDER_REQUEST_V3_SIZE UINT32_C(48)
#define ARENA_D4_RENDER_REQUEST_V3_ALIGN UINT32_C(8)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_WIDTH UINT32_C(8)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_HEIGHT UINT32_C(12)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_ROW_STRIDE UINT32_C(16)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_CANCELLATION_REQUESTED UINT32_C(20)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_ID UINT32_C(24)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_REVISION UINT32_C(32)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_AXES UINT32_C(40)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_SIGNS UINT32_C(43)
#define ARENA_D4_RENDER_REQUEST_V3_OFFSET_RESERVED UINT32_C(46)

#define ARENA_D4_RENDER_RECEIPT_V3_SIZE UINT32_C(80)
#define ARENA_D4_RENDER_RECEIPT_V3_ALIGN UINT32_C(8)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_SOURCE_GENERATION UINT32_C(8)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_SIMULATION_TICK UINT32_C(16)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_CANONICAL_HASH UINT32_C(24)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_PROJECTION_HASH UINT32_C(32)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_RGBA_HASH UINT32_C(40)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_WIDTH UINT32_C(48)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_HEIGHT UINT32_C(52)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_ROW_STRIDE UINT32_C(56)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_SEGMENT_COUNT UINT32_C(60)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_ACTOR_COUNT UINT32_C(64)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_PORTAL_PREVIEW_COUNT UINT32_C(68)
#define ARENA_D4_RENDER_RECEIPT_V3_OFFSET_DRAW_RECORD_COUNT UINT32_C(72)

#define ARENA_CAPABILITIES_V3_SIZE UINT32_C(40)
#define ARENA_CAPABILITIES_V3_ALIGN UINT32_C(8)
#define ARENA_CAPABILITIES_V3_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_CAPABILITIES_V3_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_CAPABILITIES_V3_OFFSET_MAXIMUM_ABI_VERSION UINT32_C(8)
#define ARENA_CAPABILITIES_V3_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION UINT32_C(12)
#define ARENA_CAPABILITIES_V3_OFFSET_FEATURE_FLAGS UINT32_C(16)
#define ARENA_CAPABILITIES_V3_OFFSET_SAFE_WIDTH UINT32_C(24)
#define ARENA_CAPABILITIES_V3_OFFSET_SAFE_HEIGHT UINT32_C(28)
#define ARENA_CAPABILITIES_V3_OFFSET_SAFE_ROW_BYTES UINT32_C(32)
#define ARENA_CAPABILITIES_V3_OFFSET_SAFE_RGBA_BYTES UINT32_C(36)

#define ARENA_SEMANTIC_COMMAND_V4_SIZE UINT32_C(64)
#define ARENA_SEMANTIC_COMMAND_V4_ALIGN UINT32_C(8)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_SESSION_ID UINT32_C(8)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_TARGET_TICK UINT32_C(16)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_ISSUER_ID UINT32_C(24)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_ACTOR_ID UINT32_C(28)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_ISSUER_SEQUENCE UINT32_C(32)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_ACTION_KIND UINT32_C(40)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_TICK_PIPELINE_VERSION UINT32_C(44)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_RULESET_GENERATION UINT32_C(48)
#define ARENA_SEMANTIC_COMMAND_V4_OFFSET_CONTENT_COMPATIBILITY_GENERATION UINT32_C(56)

#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_SIZE UINT32_C(64)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_ALIGN UINT32_C(8)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_SESSION_ID UINT32_C(8)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_OBSERVATION_TICK UINT32_C(16)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_CANONICAL_HASH UINT32_C(24)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_ACTION_KIND UINT32_C(32)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_READY UINT32_C(36)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_PRIMARY_ID UINT32_C(40)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_SECONDARY_ID UINT32_C(48)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_RESERVED UINT32_C(56)
#define ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_RESERVED_PADDING UINT32_C(60)

#define ARENA_CAPABILITIES_V4_SIZE UINT32_C(40)
#define ARENA_CAPABILITIES_V4_ALIGN UINT32_C(8)
#define ARENA_CAPABILITIES_V4_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_CAPABILITIES_V4_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_CAPABILITIES_V4_OFFSET_MAXIMUM_ABI_VERSION UINT32_C(8)
#define ARENA_CAPABILITIES_V4_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION UINT32_C(12)
#define ARENA_CAPABILITIES_V4_OFFSET_FEATURE_FLAGS UINT32_C(16)
#define ARENA_CAPABILITIES_V4_OFFSET_MAXIMUM_COMMANDS UINT32_C(24)
#define ARENA_CAPABILITIES_V4_OFFSET_SEMANTIC_PREVIEW_BYTES UINT32_C(28)
#define ARENA_CAPABILITIES_V4_OFFSET_RESERVED UINT32_C(32)
#define ARENA_CAPABILITIES_V4_OFFSET_RESERVED_PADDING UINT32_C(36)

#define ARENA_CAPABILITIES_V5_SIZE UINT32_C(40)
#define ARENA_CAPABILITIES_V5_ALIGN UINT32_C(8)
#define ARENA_CAPABILITIES_V5_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_CAPABILITIES_V5_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_ABI_VERSION UINT32_C(8)
#define ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION UINT32_C(12)
#define ARENA_CAPABILITIES_V5_OFFSET_FEATURE_FLAGS UINT32_C(16)
#define ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_ARTIFACT_BYTES UINT32_C(24)
#define ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_REPLAY_TICKS UINT32_C(28)
#define ARENA_CAPABILITIES_V5_OFFSET_RESERVED UINT32_C(32)
#define ARENA_CAPABILITIES_V5_OFFSET_RESERVED_PADDING UINT32_C(36)

#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_SIZE UINT32_C(48)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_ALIGN UINT32_C(8)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_ARTIFACT_KIND UINT32_C(8)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_RESTORED UINT32_C(12)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_TICK UINT32_C(16)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_CANONICAL_HASH UINT32_C(24)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_ARTIFACT_BYTES UINT32_C(32)
#define ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_NEXT_ISSUER0_SEQUENCE UINT32_C(40)

#define ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_SIZE UINT32_C(16)
#define ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_ALIGN UINT32_C(8)
#define ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_OFFSET_STRUCT_SIZE UINT32_C(0)
#define ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_OFFSET_ABI_VERSION UINT32_C(4)
#define ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_OFFSET_EXPECTED_HASH UINT32_C(8)

#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_SIZE UINT32_C(168)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_ALIGN UINT32_C(8)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_STATUS UINT32_C(8)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_POLICY_IDENTITY UINT32_C(16)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_SOURCE_HASH UINT32_C(32)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_CALLER_COMMAND_COUNT UINT32_C(72)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_TICK_COMMITTED UINT32_C(88)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_TICK_COMMITTED_TICK UINT32_C(96)
#define ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_TICK_PHASES UINT32_C(116)

#define ARENA_CAPABILITIES_V6_SIZE UINT32_C(48)
#define ARENA_CAPABILITIES_V6_ALIGN UINT32_C(8)
#define ARENA_CAPABILITIES_V6_OFFSET_FEATURE_FLAGS UINT32_C(16)
#define ARENA_CAPABILITIES_V6_OFFSET_MAXIMUM_WORK_BUDGET UINT32_C(32)

#define ARENA_D5_CUTOVER_REQUEST_V7_SIZE UINT32_C(24)
#define ARENA_D5_CUTOVER_REQUEST_V7_ALIGN UINT32_C(8)
#define ARENA_D5_CUTOVER_RECEIPT_V7_SIZE UINT32_C(56)
#define ARENA_D5_CUTOVER_RECEIPT_V7_ALIGN UINT32_C(8)
#define ARENA_D5_CAMPAIGN_SNAPSHOT_V7_SIZE UINT32_C(160)
#define ARENA_D5_CAMPAIGN_SNAPSHOT_V7_ALIGN UINT32_C(8)
#define ARENA_D5_ROUTE_PREVIEW_V7_SIZE UINT32_C(88)
#define ARENA_D5_ROUTE_PREVIEW_V7_ALIGN UINT32_C(8)
#define ARENA_D5_ROUTE_PREVIEWS_V7_SIZE UINT32_C(192)
#define ARENA_D5_ROUTE_PREVIEWS_V7_ALIGN UINT32_C(8)
#define ARENA_D5_ROUTE_STEP_PREVIEW_V7_SIZE UINT32_C(152)
#define ARENA_D5_ROUTE_STEP_PREVIEW_V7_ALIGN UINT32_C(8)
#define ARENA_D5_SEAM_PREVIEW_V7_SIZE UINT32_C(128)
#define ARENA_D5_SEAM_PREVIEW_V7_ALIGN UINT32_C(8)
#define ARENA_D5_INTENT_V7_SIZE UINT32_C(48)
#define ARENA_D5_INTENT_V7_ALIGN UINT32_C(8)
#define ARENA_D5_INTENT_RECEIPT_V7_SIZE UINT32_C(48)
#define ARENA_D5_INTENT_RECEIPT_V7_ALIGN UINT32_C(8)
#define ARENA_CAPABILITIES_V7_SIZE UINT32_C(40)
#define ARENA_CAPABILITIES_V7_ALIGN UINT32_C(8)

#ifdef __cplusplus
#define ARENA_SIMULATION_STATIC_ASSERT(condition, message) static_assert((condition), message)
#define ARENA_SIMULATION_ALIGNOF(type) alignof(type)
#else
#define ARENA_SIMULATION_STATIC_ASSERT(condition, message) _Static_assert((condition), message)
#define ARENA_SIMULATION_ALIGNOF(type) _Alignof(type)
#endif

ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_result) == 4, "result width");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_action_kind_v1) == 2, "action width");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_command_rejection_v1) == 4, "rejection width");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_action_kind_v2) == 4, "v2 action width");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d4_rejection_v2) == 4, "v2 D4 rejection width");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_action_kind_v4) == 4, "v4 action width");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_simulation_config_v1) == ARENA_SIMULATION_CONFIG_V1_SIZE, "config size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_simulation_config_v1) == ARENA_SIMULATION_CONFIG_V1_ALIGN, "config alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_simulation_config_v1, session_id) == ARENA_SIMULATION_CONFIG_V1_OFFSET_SESSION_ID, "config session offset");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_simulation_config_v1, tick_pipeline_version) == ARENA_SIMULATION_CONFIG_V1_OFFSET_TICK_PIPELINE_VERSION, "config pipeline offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_command_v1) == ARENA_COMMAND_V1_SIZE, "command size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_command_v1) == ARENA_COMMAND_V1_ALIGN, "command alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_command_v1, target_tick) == ARENA_COMMAND_V1_OFFSET_TARGET_TICK, "command tick offset");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_command_v1, payload) == ARENA_COMMAND_V1_OFFSET_PAYLOAD, "command payload offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_tick_receipt_v1) == ARENA_TICK_RECEIPT_V1_SIZE, "receipt size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_tick_receipt_v1) == ARENA_TICK_RECEIPT_V1_ALIGN, "receipt alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_tick_receipt_v1, phases) == ARENA_TICK_RECEIPT_V1_OFFSET_PHASES, "receipt phases offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_snapshot_v1) == ARENA_SNAPSHOT_V1_SIZE, "snapshot size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_snapshot_v1) == ARENA_SNAPSHOT_V1_ALIGN, "snapshot alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_snapshot_v1, canonical_hash) == ARENA_SNAPSHOT_V1_OFFSET_CANONICAL_HASH, "snapshot hash offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_capabilities_v1) == ARENA_CAPABILITIES_V1_SIZE, "capabilities size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_capabilities_v1) == ARENA_CAPABILITIES_V1_ALIGN, "capabilities alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_capabilities_v1, supports_caller_owned_buffers) == ARENA_CAPABILITIES_V1_OFFSET_CALLER_OWNED_BUFFERS, "capabilities buffer offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_command_v2) == ARENA_COMMAND_V2_SIZE, "v2 command size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_command_v2) == ARENA_COMMAND_V2_ALIGN, "v2 command alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_command_v2, action_kind) == ARENA_COMMAND_V2_OFFSET_ACTION_KIND, "v2 command action offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d4_transition_preview_v2) == ARENA_D4_TRANSITION_PREVIEW_V2_SIZE, "D4 preview size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d4_transition_preview_v2) == ARENA_D4_TRANSITION_PREVIEW_V2_ALIGN, "D4 preview alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_d4_transition_preview_v2, destination_axes) == ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_DESTINATION_AXES, "D4 preview destination offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_tick_receipt_v2) == ARENA_TICK_RECEIPT_V2_SIZE, "v2 receipt size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_tick_receipt_v2) == ARENA_TICK_RECEIPT_V2_ALIGN, "v2 receipt alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_tick_receipt_v2, d4_rejection) == ARENA_TICK_RECEIPT_V2_OFFSET_D4_REJECTION, "v2 receipt D4 rejection offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_snapshot_v2) == ARENA_SNAPSHOT_V2_SIZE, "v2 snapshot size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_snapshot_v2) == ARENA_SNAPSHOT_V2_ALIGN, "v2 snapshot alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_snapshot_v2, disclosure_flags) == ARENA_SNAPSHOT_V2_OFFSET_DISCLOSURE_FLAGS, "v2 snapshot disclosure offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d4_projection_v2) == ARENA_D4_PROJECTION_V2_SIZE, "D4 projection size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d4_projection_v2) == ARENA_D4_PROJECTION_V2_ALIGN, "D4 projection alignment");
ARENA_SIMULATION_STATIC_ASSERT(offsetof(arena_d4_projection_v2, disclosure_flags) == ARENA_D4_PROJECTION_V2_OFFSET_DISCLOSURE_FLAGS, "D4 projection disclosure offset");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_capabilities_v2) == ARENA_CAPABILITIES_V2_SIZE, "v2 capabilities size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_capabilities_v2) == ARENA_CAPABILITIES_V2_ALIGN, "v2 capabilities alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d4_render_request_v3) == ARENA_D4_RENDER_REQUEST_V3_SIZE, "v3 render request size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d4_render_request_v3) == ARENA_D4_RENDER_REQUEST_V3_ALIGN, "v3 render request alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d4_render_receipt_v3) == ARENA_D4_RENDER_RECEIPT_V3_SIZE, "v3 render receipt size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d4_render_receipt_v3) == ARENA_D4_RENDER_RECEIPT_V3_ALIGN, "v3 render receipt alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_capabilities_v3) == ARENA_CAPABILITIES_V3_SIZE, "v3 capabilities size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_capabilities_v3) == ARENA_CAPABILITIES_V3_ALIGN, "v3 capabilities alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_semantic_command_v4) == ARENA_SEMANTIC_COMMAND_V4_SIZE, "v4 semantic command size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_semantic_command_v4) == ARENA_SEMANTIC_COMMAND_V4_ALIGN, "v4 semantic command alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_semantic_action_preview_v4) == ARENA_SEMANTIC_ACTION_PREVIEW_V4_SIZE, "v4 semantic preview size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_semantic_action_preview_v4) == ARENA_SEMANTIC_ACTION_PREVIEW_V4_ALIGN, "v4 semantic preview alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_capabilities_v4) == ARENA_CAPABILITIES_V4_SIZE, "v4 capabilities size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_capabilities_v4) == ARENA_CAPABILITIES_V4_ALIGN, "v4 capabilities alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_capabilities_v5) == ARENA_CAPABILITIES_V5_SIZE, "v5 capabilities size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_capabilities_v5) == ARENA_CAPABILITIES_V5_ALIGN, "v5 capabilities alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_simulation_restore_receipt_v5) == ARENA_SIMULATION_RESTORE_RECEIPT_V5_SIZE, "v5 restore receipt size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_simulation_restore_receipt_v5) == ARENA_SIMULATION_RESTORE_RECEIPT_V5_ALIGN, "v5 restore receipt alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_live_ghost_ai_tick_status_v6) == 4, "v6 ghost AI status width");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_live_ghost_ai_tick_request_v6) == ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_SIZE, "v6 ghost AI request size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_live_ghost_ai_tick_request_v6) == ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_ALIGN, "v6 ghost AI request alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_live_ghost_ai_tick_receipt_v6) == ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_SIZE, "v6 ghost AI receipt size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_live_ghost_ai_tick_receipt_v6) == ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_ALIGN, "v6 ghost AI receipt alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_capabilities_v6) == ARENA_CAPABILITIES_V6_SIZE, "v6 capabilities size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_capabilities_v6) == ARENA_CAPABILITIES_V6_ALIGN, "v6 capabilities alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_cutover_request_v7) == ARENA_D5_CUTOVER_REQUEST_V7_SIZE, "v7 cutover request size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_cutover_request_v7) == ARENA_D5_CUTOVER_REQUEST_V7_ALIGN, "v7 cutover request alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_cutover_receipt_v7) == ARENA_D5_CUTOVER_RECEIPT_V7_SIZE, "v7 cutover receipt size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_cutover_receipt_v7) == ARENA_D5_CUTOVER_RECEIPT_V7_ALIGN, "v7 cutover receipt alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_campaign_snapshot_v7) == ARENA_D5_CAMPAIGN_SNAPSHOT_V7_SIZE, "v7 campaign snapshot size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_campaign_snapshot_v7) == ARENA_D5_CAMPAIGN_SNAPSHOT_V7_ALIGN, "v7 campaign snapshot alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_route_preview_v7) == ARENA_D5_ROUTE_PREVIEW_V7_SIZE, "v7 route preview size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_route_preview_v7) == ARENA_D5_ROUTE_PREVIEW_V7_ALIGN, "v7 route preview alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_route_previews_v7) == ARENA_D5_ROUTE_PREVIEWS_V7_SIZE, "v7 route previews size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_route_previews_v7) == ARENA_D5_ROUTE_PREVIEWS_V7_ALIGN, "v7 route previews alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_route_step_preview_v7) == ARENA_D5_ROUTE_STEP_PREVIEW_V7_SIZE, "v7 route step preview size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_route_step_preview_v7) == ARENA_D5_ROUTE_STEP_PREVIEW_V7_ALIGN, "v7 route step preview alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_seam_preview_v7) == ARENA_D5_SEAM_PREVIEW_V7_SIZE, "v7 seam preview size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_seam_preview_v7) == ARENA_D5_SEAM_PREVIEW_V7_ALIGN, "v7 seam preview alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_intent_v7) == ARENA_D5_INTENT_V7_SIZE, "v7 intent size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_intent_v7) == ARENA_D5_INTENT_V7_ALIGN, "v7 intent alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_d5_intent_receipt_v7) == ARENA_D5_INTENT_RECEIPT_V7_SIZE, "v7 intent receipt size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_d5_intent_receipt_v7) == ARENA_D5_INTENT_RECEIPT_V7_ALIGN, "v7 intent receipt alignment");
ARENA_SIMULATION_STATIC_ASSERT(sizeof(arena_capabilities_v7) == ARENA_CAPABILITIES_V7_SIZE, "v7 capabilities size");
ARENA_SIMULATION_STATIC_ASSERT(ARENA_SIMULATION_ALIGNOF(arena_capabilities_v7) == ARENA_CAPABILITIES_V7_ALIGN, "v7 capabilities alignment");
/* v2 is frozen field-for-field just like v1.  Keep these assertions adjacent
 * to the public structs so an ABI-affecting compiler or edit fails locally. */
#define ARENA_SIMULATION_ASSERT_OFFSET(type, field, value) \
  ARENA_SIMULATION_STATIC_ASSERT(offsetof(type, field) == (value), #type " " #field " offset")
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, struct_size, ARENA_COMMAND_V2_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, abi_version, ARENA_COMMAND_V2_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, session_id, ARENA_COMMAND_V2_OFFSET_SESSION_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, target_tick, ARENA_COMMAND_V2_OFFSET_TARGET_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, issuer_id, ARENA_COMMAND_V2_OFFSET_ISSUER_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, actor_id, ARENA_COMMAND_V2_OFFSET_ACTOR_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, issuer_sequence, ARENA_COMMAND_V2_OFFSET_ISSUER_SEQUENCE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, action_kind, ARENA_COMMAND_V2_OFFSET_ACTION_KIND);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, tick_pipeline_version, ARENA_COMMAND_V2_OFFSET_TICK_PIPELINE_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, ruleset_generation, ARENA_COMMAND_V2_OFFSET_RULESET_GENERATION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_command_v2, content_compatibility_generation, ARENA_COMMAND_V2_OFFSET_CONTENT_COMPATIBILITY_GENERATION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, struct_size, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, abi_version, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, session_id, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_SESSION_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, observation_tick, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_OBSERVATION_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, canonical_hash, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_CANONICAL_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, seam_id, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_SEAM_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, actor_state_head, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_ACTOR_STATE_HEAD);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, expires_at_tick, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_EXPIRES_AT_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, arrival_tick, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_ARRIVAL_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, destination_axes, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_DESTINATION_AXES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, dimension, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_DIMENSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, player_phase, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_PLAYER_PHASE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, ready, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_READY);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_transition_preview_v2, reserved_must_be_zero, ARENA_D4_TRANSITION_PREVIEW_V2_OFFSET_RESERVED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, struct_size, ARENA_TICK_RECEIPT_V2_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, abi_version, ARENA_TICK_RECEIPT_V2_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, committed, ARENA_TICK_RECEIPT_V2_OFFSET_COMMITTED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, command_rejection, ARENA_TICK_RECEIPT_V2_OFFSET_COMMAND_REJECTION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, committed_tick, ARENA_TICK_RECEIPT_V2_OFFSET_COMMITTED_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, canonical_hash, ARENA_TICK_RECEIPT_V2_OFFSET_CANONICAL_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, phase_count, ARENA_TICK_RECEIPT_V2_OFFSET_PHASE_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, phases, ARENA_TICK_RECEIPT_V2_OFFSET_PHASES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, d4_rejection, ARENA_TICK_RECEIPT_V2_OFFSET_D4_REJECTION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_tick_receipt_v2, reserved_must_be_zero, ARENA_TICK_RECEIPT_V2_OFFSET_RESERVED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, struct_size, ARENA_SNAPSHOT_V2_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, abi_version, ARENA_SNAPSHOT_V2_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, tick, ARENA_SNAPSHOT_V2_OFFSET_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, canonical_hash, ARENA_SNAPSHOT_V2_OFFSET_CANONICAL_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, dimension, ARENA_SNAPSHOT_V2_OFFSET_DIMENSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, player_phase, ARENA_SNAPSHOT_V2_OFFSET_PLAYER_PHASE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, player_axes, ARENA_SNAPSHOT_V2_OFFSET_PLAYER_AXES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, ghost_axes, ARENA_SNAPSHOT_V2_OFFSET_GHOST_AXES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, ghost_vitality_milliunits, ARENA_SNAPSHOT_V2_OFFSET_GHOST_VITALITY);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, ghost_status_count, ARENA_SNAPSHOT_V2_OFFSET_GHOST_STATUS_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, combat_event_count, ARENA_SNAPSHOT_V2_OFFSET_COMBAT_EVENT_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, causal_event_count, ARENA_SNAPSHOT_V2_OFFSET_CAUSAL_EVENT_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, disclosure_flags, ARENA_SNAPSHOT_V2_OFFSET_DISCLOSURE_FLAGS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, universe_ticks, ARENA_SNAPSHOT_V2_OFFSET_UNIVERSE_TICKS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, proper_subticks, ARENA_SNAPSHOT_V2_OFFSET_PROPER_SUBTICKS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_snapshot_v2, last_causal_observation_tick, ARENA_SNAPSHOT_V2_OFFSET_LAST_CAUSAL_OBSERVATION_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, struct_size, ARENA_D4_PROJECTION_V2_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, abi_version, ARENA_D4_PROJECTION_V2_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, observation_tick, ARENA_D4_PROJECTION_V2_OFFSET_OBSERVATION_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, canonical_hash, ARENA_D4_PROJECTION_V2_OFFSET_CANONICAL_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, dimension, ARENA_D4_PROJECTION_V2_OFFSET_DIMENSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, visible_actor_count, ARENA_D4_PROJECTION_V2_OFFSET_VISIBLE_ACTOR_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, player_spatial_axes, ARENA_D4_PROJECTION_V2_OFFSET_PLAYER_SPATIAL_AXES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, ghost_spatial_axes, ARENA_D4_PROJECTION_V2_OFFSET_GHOST_SPATIAL_AXES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, player_hidden_axis, ARENA_D4_PROJECTION_V2_OFFSET_PLAYER_HIDDEN_AXIS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, ghost_hidden_axis, ARENA_D4_PROJECTION_V2_OFFSET_GHOST_HIDDEN_AXIS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_projection_v2, disclosure_flags, ARENA_D4_PROJECTION_V2_OFFSET_DISCLOSURE_FLAGS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v2, struct_size, ARENA_CAPABILITIES_V2_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v2, abi_version, ARENA_CAPABILITIES_V2_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v2, maximum_abi_version, ARENA_CAPABILITIES_V2_OFFSET_MAXIMUM_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v2, maximum_operational_dimension, ARENA_CAPABILITIES_V2_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v2, feature_flags, ARENA_CAPABILITIES_V2_OFFSET_FEATURE_FLAGS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v2, maximum_commands_per_tick, ARENA_CAPABILITIES_V2_OFFSET_MAXIMUM_COMMANDS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v2, reserved_must_be_zero, ARENA_CAPABILITIES_V2_OFFSET_RESERVED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, struct_size, ARENA_D4_RENDER_REQUEST_V3_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, abi_version, ARENA_D4_RENDER_REQUEST_V3_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, width, ARENA_D4_RENDER_REQUEST_V3_OFFSET_WIDTH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, height, ARENA_D4_RENDER_REQUEST_V3_OFFSET_HEIGHT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, row_stride_bytes, ARENA_D4_RENDER_REQUEST_V3_OFFSET_ROW_STRIDE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, cancellation_requested, ARENA_D4_RENDER_REQUEST_V3_OFFSET_CANCELLATION_REQUESTED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, camera_id, ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, camera_revision, ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_REVISION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, camera_axes, ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_AXES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, camera_signs, ARENA_D4_RENDER_REQUEST_V3_OFFSET_CAMERA_SIGNS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_request_v3, reserved_must_be_zero, ARENA_D4_RENDER_REQUEST_V3_OFFSET_RESERVED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, struct_size, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, abi_version, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, source_generation, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_SOURCE_GENERATION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, simulation_tick, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_SIMULATION_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, canonical_hash, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_CANONICAL_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, projection_hash, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_PROJECTION_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, rgba_hash, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_RGBA_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, width, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_WIDTH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, height, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_HEIGHT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, row_stride_bytes, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_ROW_STRIDE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, segment_count, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_SEGMENT_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, actor_count, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_ACTOR_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, portal_preview_count, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_PORTAL_PREVIEW_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_d4_render_receipt_v3, draw_record_count, ARENA_D4_RENDER_RECEIPT_V3_OFFSET_DRAW_RECORD_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, struct_size, ARENA_CAPABILITIES_V3_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, abi_version, ARENA_CAPABILITIES_V3_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, maximum_abi_version, ARENA_CAPABILITIES_V3_OFFSET_MAXIMUM_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, maximum_operational_dimension, ARENA_CAPABILITIES_V3_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, feature_flags, ARENA_CAPABILITIES_V3_OFFSET_FEATURE_FLAGS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, safe_width, ARENA_CAPABILITIES_V3_OFFSET_SAFE_WIDTH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, safe_height, ARENA_CAPABILITIES_V3_OFFSET_SAFE_HEIGHT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, safe_row_bytes, ARENA_CAPABILITIES_V3_OFFSET_SAFE_ROW_BYTES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v3, safe_rgba_bytes, ARENA_CAPABILITIES_V3_OFFSET_SAFE_RGBA_BYTES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, struct_size, ARENA_SEMANTIC_COMMAND_V4_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, abi_version, ARENA_SEMANTIC_COMMAND_V4_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, session_id, ARENA_SEMANTIC_COMMAND_V4_OFFSET_SESSION_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, target_tick, ARENA_SEMANTIC_COMMAND_V4_OFFSET_TARGET_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, issuer_id, ARENA_SEMANTIC_COMMAND_V4_OFFSET_ISSUER_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, actor_id, ARENA_SEMANTIC_COMMAND_V4_OFFSET_ACTOR_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, issuer_sequence, ARENA_SEMANTIC_COMMAND_V4_OFFSET_ISSUER_SEQUENCE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, action_kind, ARENA_SEMANTIC_COMMAND_V4_OFFSET_ACTION_KIND);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, tick_pipeline_version, ARENA_SEMANTIC_COMMAND_V4_OFFSET_TICK_PIPELINE_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, ruleset_generation, ARENA_SEMANTIC_COMMAND_V4_OFFSET_RULESET_GENERATION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_command_v4, content_compatibility_generation, ARENA_SEMANTIC_COMMAND_V4_OFFSET_CONTENT_COMPATIBILITY_GENERATION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, struct_size, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, abi_version, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, session_id, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_SESSION_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, observation_tick, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_OBSERVATION_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, canonical_hash, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_CANONICAL_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, action_kind, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_ACTION_KIND);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, ready, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_READY);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, primary_id, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_PRIMARY_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, secondary_id, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_SECONDARY_ID);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, reserved_must_be_zero, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_RESERVED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_semantic_action_preview_v4, reserved_padding_must_be_zero, ARENA_SEMANTIC_ACTION_PREVIEW_V4_OFFSET_RESERVED_PADDING);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, struct_size, ARENA_CAPABILITIES_V4_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, abi_version, ARENA_CAPABILITIES_V4_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, maximum_abi_version, ARENA_CAPABILITIES_V4_OFFSET_MAXIMUM_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, maximum_operational_dimension, ARENA_CAPABILITIES_V4_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, feature_flags, ARENA_CAPABILITIES_V4_OFFSET_FEATURE_FLAGS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, maximum_commands_per_tick, ARENA_CAPABILITIES_V4_OFFSET_MAXIMUM_COMMANDS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, semantic_preview_bytes, ARENA_CAPABILITIES_V4_OFFSET_SEMANTIC_PREVIEW_BYTES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, reserved_must_be_zero, ARENA_CAPABILITIES_V4_OFFSET_RESERVED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v4, reserved_padding_must_be_zero, ARENA_CAPABILITIES_V4_OFFSET_RESERVED_PADDING);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, struct_size, ARENA_CAPABILITIES_V5_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, abi_version, ARENA_CAPABILITIES_V5_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, maximum_abi_version, ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, maximum_operational_dimension, ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_OPERATIONAL_DIMENSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, feature_flags, ARENA_CAPABILITIES_V5_OFFSET_FEATURE_FLAGS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, maximum_artifact_bytes, ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_ARTIFACT_BYTES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, maximum_replay_ticks, ARENA_CAPABILITIES_V5_OFFSET_MAXIMUM_REPLAY_TICKS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, reserved_must_be_zero, ARENA_CAPABILITIES_V5_OFFSET_RESERVED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v5, reserved_padding_must_be_zero, ARENA_CAPABILITIES_V5_OFFSET_RESERVED_PADDING);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, struct_size, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, abi_version, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, artifact_kind, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_ARTIFACT_KIND);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, restored, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_RESTORED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, tick, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, canonical_hash, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_CANONICAL_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, artifact_bytes, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_ARTIFACT_BYTES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_simulation_restore_receipt_v5, next_issuer0_sequence, ARENA_SIMULATION_RESTORE_RECEIPT_V5_OFFSET_NEXT_ISSUER0_SEQUENCE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_request_v6, struct_size, ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_OFFSET_STRUCT_SIZE);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_request_v6, abi_version, ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_OFFSET_ABI_VERSION);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_request_v6, expected_canonical_hash, ARENA_LIVE_GHOST_AI_TICK_REQUEST_V6_OFFSET_EXPECTED_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_receipt_v6, status, ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_STATUS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_receipt_v6, policy_identity, ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_POLICY_IDENTITY);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_receipt_v6, source_canonical_hash, ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_SOURCE_HASH);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_receipt_v6, caller_command_count, ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_CALLER_COMMAND_COUNT);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_receipt_v6, tick_committed, ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_TICK_COMMITTED);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_receipt_v6, tick_committed_tick, ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_TICK_COMMITTED_TICK);
ARENA_SIMULATION_ASSERT_OFFSET(arena_live_ghost_ai_tick_receipt_v6, tick_phases, ARENA_LIVE_GHOST_AI_TICK_RECEIPT_V6_OFFSET_TICK_PHASES);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v6, feature_flags, ARENA_CAPABILITIES_V6_OFFSET_FEATURE_FLAGS);
ARENA_SIMULATION_ASSERT_OFFSET(arena_capabilities_v6, maximum_work_budget_units, ARENA_CAPABILITIES_V6_OFFSET_MAXIMUM_WORK_BUDGET);
#undef ARENA_SIMULATION_ASSERT_OFFSET

/* Returns the ABI header/implementation version supported by this binary. */
uint32_t arena_simulation_abi_version(void);

/* Query/copy convention: out_required is mandatory; buffer may be NULL only
 * when buffer_bytes is zero.  buffer and out_required must not overlap, even
 * partially.  On OVERLAP, neither destination range changes.  On
 * BUFFER_TOO_SMALL, buffer stays unchanged and out_required receives size.
 */
arena_result arena_simulation_get_capabilities(arena_capabilities_v1* buffer,
                                               uint32_t buffer_bytes,
                                               uint32_t* out_required);

arena_result arena_simulation_create(const arena_simulation_config_v1* config,
                                    arena_simulation_handle* out_handle);
arena_result arena_simulation_destroy(arena_simulation_handle handle);

/* Commands are copied into the handle's bounded next-tick queue.  A successful
 * call does not mutate canonical simulation state; advance_one_tick does.
 */
arena_result arena_simulation_submit_commands(arena_simulation_handle handle,
                                              const arena_command_v1* commands,
                                              uint32_t command_count);

/* Preflight output capacity is checked before the authoritative tick. */
arena_result arena_simulation_advance_one_tick(arena_simulation_handle handle,
                                               arena_tick_receipt_v1* buffer,
                                               uint32_t buffer_bytes,
                                               uint32_t* out_required);

arena_result arena_simulation_copy_snapshot(arena_simulation_handle handle,
                                            arena_snapshot_v1* buffer,
                                            uint32_t buffer_bytes,
                                            uint32_t* out_required);

/* v2 follows the v1 query/copy convention: out_required is mandatory, output
 * ranges may not overlap it, and a failed size/overlap check writes no output.
 * Calls are serialized with the v1 handle operations and invoke no callbacks. */
arena_result arena_simulation_get_capabilities_v2(arena_capabilities_v2* buffer,
                                                  uint32_t buffer_bytes,
                                                  uint32_t* out_required);
arena_result arena_simulation_submit_commands_v2(arena_simulation_handle handle,
                                                 const arena_command_v2* commands,
                                                 uint32_t command_count);
arena_result arena_simulation_acquire_d4_transition_preview_v2(
    arena_simulation_handle handle, arena_d4_transition_preview_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required);
/* The preview is re-derived and compared while the handle lock is held; stale,
 * tampered, wrong-session, or wrong-head receipts enqueue nothing and leave
 * canonical state untouched. */
arena_result arena_simulation_submit_d4_transition_v2(
    arena_simulation_handle handle, const arena_command_v2* command,
    const arena_d4_transition_preview_v2* preview);
arena_result arena_simulation_advance_one_tick_v2(arena_simulation_handle handle,
                                                  arena_tick_receipt_v2* buffer,
                                                  uint32_t buffer_bytes,
                                                  uint32_t* out_required);
arena_result arena_simulation_copy_snapshot_v2(arena_simulation_handle handle,
                                               arena_snapshot_v2* buffer,
                                               uint32_t buffer_bytes,
                                               uint32_t* out_required);
arena_result arena_simulation_copy_d4_projection_v2(
    arena_simulation_handle handle, arena_d4_projection_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required);

/* v3 has two caller-owned output ranges.  Both required-size pointers are
 * mandatory and every output range (including the two required-size words)
 * must be disjoint.  On BUFFER_TOO_SMALL, pixel and receipt ranges remain
 * unchanged while both required sizes are copied.  On every other failure all
 * output ranges remain unchanged.  `row_stride_bytes` may exceed the packed
 * Safe row width; required RGBA bytes then includes the final row span.
 *
 * The cancellation bit is sampled from the request before rendering.  There
 * are intentionally no ABI callbacks or retained input/output pointers.
 */
arena_result arena_simulation_get_capabilities_v3(
    arena_capabilities_v3* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_render_d4_slice_v3(
    arena_simulation_handle handle, const arena_d4_render_request_v3* request,
    uint8_t* rgba_buffer, uint32_t rgba_buffer_bytes,
    arena_d4_render_receipt_v3* receipt_buffer, uint32_t receipt_buffer_bytes,
    uint32_t* out_required_rgba_bytes, uint32_t* out_required_receipt_bytes);

/* v4 semantic commands never take an action payload.  For a no-fact action
 * (Wait or Route Pulse), submit directly.  For observed-edge, acquired seam,
 * targeted Q, and Causal Bandage, acquire then submit the matching preview.
 * Preview validation/re-encoding and queue admission are one handle-locked
 * operation; no callback is invoked and no input pointer is retained.
 *
 * Preview/capability copies use the established size-negotiation rule: the
 * required-size word is mandatory and must not overlap the output range.
 * On BUFFER_TOO_SMALL it alone is written; all other failures write neither.
 */
arena_result arena_simulation_get_capabilities_v4(
    arena_capabilities_v4* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_acquire_semantic_action_preview_v4(
    arena_simulation_handle handle, arena_action_kind_v4 action_kind,
    arena_semantic_action_preview_v4* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_submit_semantic_action_v4(
    arena_simulation_handle handle, const arena_semantic_command_v4* command,
    const arena_semantic_action_preview_v4* preview_or_null);
/* Cancels no canonical state: it verifies that an acquired seam preview is
 * still the current pure preview, then invokes the simulation's preview-only
 * cancellation check under the handle lock. */
arena_result arena_simulation_cancel_semantic_seam_preview_v4(
    arena_simulation_handle handle,
    const arena_semantic_action_preview_v4* preview);

#ifdef __cplusplus
}  /* extern "C" */
#endif

/* The detailed v5 consumer PODs remain owned by their respective headers.
 * These incomplete declarations support the include cycle where Scene3D's
 * header includes simulation.h first; direct simulation consumers receive the
 * complete definitions immediately below. */
struct arena_persistence_restore_receipt_v5;
struct arena_scene3d_capabilities_v5;
struct arena_scene3d_render_request_v5;
struct arena_scene3d_render_receipt_v5;

#include "arena/persistence_v5.h"
#include "arena/scene3d_v5.h"

#ifdef __cplusplus
extern "C" {
#endif

arena_result arena_simulation_get_capabilities_v5(
    arena_capabilities_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);

/* The handle lock spans canonical base-state export and artifact encoding;
 * copies never alias Simulation storage. Climate-enabled save export fails
 * closed until the simulation exposes pointer-free climate setup material. */
arena_result arena_simulation_export_resumable_v5(
    arena_simulation_handle handle, uint8_t* byte_buffer,
    uint32_t byte_buffer_bytes, uint32_t* out_required_bytes);

/* The bridge cold-decodes a private save and atomically imports it under the
 * handle lock. Rejection preserves both canonical state and pending commands;
 * a successful replacement clears commands admitted for the former state. */
arena_result arena_simulation_replace_from_resumable_v5(
    arena_simulation_handle handle, const uint8_t* bytes, uint32_t byte_count,
    arena_simulation_restore_receipt_v5* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);

/* Replay exports the bounded admitted-tick witness. Climate-enabled handles
 * fail closed: Replay has no climate setup wire material. */
arena_result arena_simulation_export_replay_v5(
    arena_simulation_handle handle, uint8_t* byte_buffer,
    uint32_t byte_buffer_bytes, uint32_t* out_required_bytes);

/* Scene3D types retain their owning header layouts and caller-owned output
 * contract. The bridge builds a fresh immutable ProjectionFrameV1 through the
 * D4 adapter while the handle lock is held, publishes an exact generation
 * copy into the sibling Scene3D session, then returns only copied RGBA/receipt
 * data. No C ABI observation is reverse-engineered into geometry. */
arena_result arena_simulation_get_scene3d_capabilities_v5(
    struct arena_scene3d_capabilities_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_render_scene3d_v5(
    arena_simulation_handle handle,
    const struct arena_scene3d_render_request_v5* request,
    uint8_t* rgba_buffer, uint32_t rgba_buffer_bytes,
    struct arena_scene3d_render_receipt_v5* receipt_buffer,
    uint32_t receipt_buffer_bytes,
    uint32_t* out_required_rgba_bytes,
    uint32_t* out_required_receipt_bytes);

/* v6 advances the canonical simulation exactly once via its native-owned
 * ghost policy/fallback. The operation serializes itself on the handle lock;
 * callers must not separately submit a ghost command for this tick. Output
 * follows the regular copied size-negotiation convention. */
arena_result arena_simulation_get_capabilities_v6(
    arena_capabilities_v6* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_advance_live_ghost_ai_tick_v6(
    arena_simulation_handle handle,
    const arena_live_ghost_ai_tick_request_v6* request,
    arena_live_ghost_ai_tick_receipt_v6* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);

/* v7 advances no D4 tick and creates no second handle.  It builds the one
 * admitted D5 product-worldgen witness privately while holding the handle
 * lock, then asks the same Simulation to perform the atomic campaign cutover.
 * A cancelled or rejected request leaves canonical state unchanged. */
arena_result arena_simulation_get_capabilities_v7(
    arena_capabilities_v7* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_cut_over_to_d5_v7(
    arena_simulation_handle handle, const arena_d5_cutover_request_v7* request,
    arena_d5_cutover_receipt_v7* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);
arena_result arena_simulation_copy_d5_campaign_snapshot_v7(
    arena_simulation_handle handle, arena_d5_campaign_snapshot_v7* buffer,
    uint32_t buffer_bytes, uint32_t* out_required);
arena_result arena_simulation_copy_d5_route_previews_v7(
    arena_simulation_handle handle, arena_d5_route_previews_v7* buffer,
    uint32_t buffer_bytes, uint32_t* out_required);
/* Returns the one legal ordinary edge at `step_index` only when it is the
 * selected route's current step. The copied preview is stamped with the
 * exact authority head expected by TraverseOrdinaryEdge. */
arena_result arena_simulation_acquire_d5_route_step_preview_v7(
    arena_simulation_handle handle, uint64_t route_id, uint32_t step_index,
    arena_d5_route_step_preview_v7* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_acquire_d5_seam_preview_v7(
    arena_simulation_handle handle, uint64_t route_id,
    arena_d5_seam_preview_v7* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
/* CommitSeam requires the exact copied seam preview acquired from this
 * handle. Other intent kinds require preview_or_null == NULL. */
arena_result arena_simulation_submit_d5_intent_v7(
    arena_simulation_handle handle, const arena_d5_intent_v7* intent,
    const arena_d5_seam_preview_v7* preview_or_null,
    arena_d5_intent_receipt_v7* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes);

#ifdef __cplusplus
}  /* extern "C" */

namespace latticewake::sim {
class Simulation;
}

namespace latticewake::interop {
/* C++-only production admission seam. The bootstrap factory owns candidate
 * construction and validation; this registry owns opaque handle allocation.
 * On failure `out_handle` is untouched and `simulation` remains usable unless
 * a successful return transfers it into the sole live HandleRecord. */
[[nodiscard]] arena_result publish_bootstrapped_simulation_v6(
    sim::Simulation&& simulation, arena_simulation_handle* out_handle) noexcept;
}  // namespace latticewake::interop
#endif

#endif  /* ARENA_SIMULATION_H */
