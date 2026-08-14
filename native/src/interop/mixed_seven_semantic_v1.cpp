#include "interop/mixed_seven_semantic_v1.hpp"

#include <array>
#include <cstddef>
#include <limits>

namespace latticewake::interop::mixed_seven::v1 {
namespace resident = sim::state::mixed_resident;
namespace {
constexpr std::array<std::uint16_t, ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1>
    kContent{ARENA_MIXED_SEVEN_CONTENT_PATHFINDER_V1,
             ARENA_MIXED_SEVEN_CONTENT_ORA_V1,
             ARENA_MIXED_SEVEN_CONTENT_GARDEN_RAIDER_V1,
             ARENA_MIXED_SEVEN_CONTENT_PRISM_HERALD_V1,
             ARENA_MIXED_SEVEN_CONTENT_COUNTERFOLD_V1,
             ARENA_MIXED_SEVEN_CONTENT_JUDGE_FORECAST_DAIS_V1,
             ARENA_MIXED_SEVEN_CONTENT_JUDGE_RETURN_WARD_V1};
constexpr std::array<std::uint16_t, ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1>
    kFaction{ARENA_MIXED_SEVEN_FACTION_ROUTE_SONG_V1,
             ARENA_MIXED_SEVEN_FACTION_FOLDWARDENS_V1,
             ARENA_MIXED_SEVEN_FACTION_UNMOORED_COURT_V1,
             ARENA_MIXED_SEVEN_FACTION_PRISM_COURT_V1,
             ARENA_MIXED_SEVEN_FACTION_FOLDWARDENS_V1,
             ARENA_MIXED_SEVEN_FACTION_PRISM_COURT_V1,
             ARENA_MIXED_SEVEN_FACTION_FOLDWARDENS_V1};
constexpr std::array<std::uint16_t, ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1>
    kDoctrine{ARENA_MIXED_SEVEN_DOCTRINE_PUBLIC_RISK_WITNESS_V1,
              ARENA_MIXED_SEVEN_DOCTRINE_RETURN_DEBT_V1,
              ARENA_MIXED_SEVEN_DOCTRINE_ANCHOR_EXCLUSION_V1,
              ARENA_MIXED_SEVEN_DOCTRINE_FORECAST_OWNERSHIP_V1,
              ARENA_MIXED_SEVEN_DOCTRINE_RETURN_WITNESS_V1,
              ARENA_MIXED_SEVEN_DOCTRINE_FORECAST_AUDIT_V1,
              ARENA_MIXED_SEVEN_DOCTRINE_RETURN_VERDICT_V1};
constexpr std::array<std::uint16_t, ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1>
    kAction{ARENA_MIXED_SEVEN_ACTION_SPECTRAL_STRIKE_V1,
            ARENA_MIXED_SEVEN_ACTION_RETURN_WARD_V1,
            ARENA_MIXED_SEVEN_ACTION_GARDEN_PRESS_V1,
            ARENA_MIXED_SEVEN_ACTION_PRISM_SHEAR_V1,
            ARENA_MIXED_SEVEN_ACTION_RETURN_WARD_V1,
            ARENA_MIXED_SEVEN_ACTION_PRISM_SHEAR_V1,
            ARENA_MIXED_SEVEN_ACTION_RETURN_WARD_V1};
constexpr std::array<std::uint16_t, ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1>
    kTell{ARENA_MIXED_SEVEN_TELL_SPECTRAL_STRIKE_V1,
          ARENA_MIXED_SEVEN_TELL_RETURN_WARD_V1,
          ARENA_MIXED_SEVEN_TELL_GARDEN_PRESS_V1,
          ARENA_MIXED_SEVEN_TELL_PRISM_SHEAR_V1,
          ARENA_MIXED_SEVEN_TELL_RETURN_WARD_V1,
          ARENA_MIXED_SEVEN_TELL_PRISM_SHEAR_V1,
          ARENA_MIXED_SEVEN_TELL_RETURN_WARD_V1};
constexpr std::array<std::uint16_t, ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1>
    kCounter{ARENA_MIXED_SEVEN_COUNTER_NAME_RISK_V1,
             ARENA_MIXED_SEVEN_COUNTER_PRESERVE_RETURN_V1,
             ARENA_MIXED_SEVEN_COUNTER_LEAVE_FOUNTAIN_RING_V1,
             ARENA_MIXED_SEVEN_COUNTER_VERIFY_FORECAST_V1,
             ARENA_MIXED_SEVEN_COUNTER_INSPECT_RETURN_EDGE_V1,
             ARENA_MIXED_SEVEN_COUNTER_INTERRUPT_FORECAST_DAIS_V1,
             ARENA_MIXED_SEVEN_COUNTER_CHALLENGE_RETURN_VERDICT_V1};
constexpr std::array<std::uint16_t, ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1>
    kTension{ARENA_MIXED_SEVEN_TENSION_WITNESS_EXCLUSION_V1,
             ARENA_MIXED_SEVEN_TENSION_RETREAT_ABANDONMENT_V1,
             ARENA_MIXED_SEVEN_TENSION_ANCHOR_OUTSIDER_COST_V1,
             ARENA_MIXED_SEVEN_TENSION_WITHHELD_FORECAST_V1,
             ARENA_MIXED_SEVEN_TENSION_RETURN_DEBT_V1,
             ARENA_MIXED_SEVEN_TENSION_FORECAST_AS_LAW_V1,
             ARENA_MIXED_SEVEN_TENSION_ABANDONED_BEYOND_RETURN_V1};
}  // namespace

arena_result export_semantic(
    const sim::tick::mixed_resident::MixedResidentSemanticSourceV1& source,
    arena_mixed_seven_semantic_v1& output) noexcept {
  if (source.canonical_hash == 0U || source.bootstrap_proposal_digest == 0U ||
      source.bootstrap_receipt_digest == 0U || source.law_identity == 0U ||
      source.state.state_tick == std::numeric_limits<std::uint64_t>::max() ||
      source.state.active_lane_count != ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1 ||
      source.state.canonical_digest == 0U ||
      resident::validate_mixed_resident_state_v1(
          source.state,
          {.expected_heads = source.state.heads,
           .universe_id = source.state.universe_id,
           .world_id = source.state.world_id,
           .axis_schema_digest = source.state.axis_schema_digest}) !=
          resident::MixedResidentStateStatusV1::Ready) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }

  arena_mixed_seven_semantic_v1 candidate{};
  candidate.struct_size = sizeof(candidate);
  candidate.abi_version = ARENA_MIXED_SEVEN_SEMANTIC_ABI_VERSION_V1;
  candidate.source_generation = source.state.state_tick + 1U;
  candidate.canonical_hash = source.canonical_hash;
  candidate.tick = source.state.state_tick;
  candidate.resident_state_digest = source.state.canonical_digest;
  candidate.bootstrap_proposal_digest = source.bootstrap_proposal_digest;
  candidate.bootstrap_receipt_digest = source.bootstrap_receipt_digest;
  candidate.law_identity = source.law_identity;
  candidate.active_lane_count = source.state.active_lane_count;
  for (std::size_t index = 0U; index < candidate.active_lane_count; ++index) {
    const auto& lane = source.state.lanes[index];
    auto& target = candidate.lanes[index];
    target.stable_identity = lane.stable_identity;
    target.faction_binding_identity = lane.faction_binding_identity;
    target.content_binding_head = lane.content_binding_head;
    target.faction_binding_head = lane.faction_binding_head;
    target.doctrine_binding_head = lane.doctrine_binding_head;
    target.embodiment_binding_head = lane.embodiment_binding_head;
    target.issuer_sequence = lane.issuer_sequence;
    target.issuer_sequence_head = lane.issuer_sequence_head;
    target.coordinate_head = lane.coordinate.coordinate_head;
    target.reference_frame_id = lane.coordinate.reference_frame_id;
    for (std::size_t axis = 0U; axis < lane.coordinate.axes.size(); ++axis)
      target.axes[axis] = lane.coordinate.axes[axis];
    target.current_health = lane.health_status.current_health;
    target.maximum_health = lane.health_status.maximum_health;
    target.status_mask = lane.health_status.status_mask;
    target.role = static_cast<std::uint8_t>(lane.role);
    target.team = static_cast<std::uint8_t>(lane.team);
    target.lane = lane.lane;
    target.boss_component_ordinal = lane.boss.component_ordinal;
    target.boss_parent_identity = lane.boss.parent_identity;
    target.boss_phase_head = lane.boss.phase_head;
    target.boss_phase_generation = lane.boss.phase_generation;
    target.boss_active = lane.boss.active;
    target.boss_retired = lane.boss.retired;
    target.content_semantic_id = kContent[index];
    target.faction_semantic_id = kFaction[index];
    target.doctrine_semantic_id = kDoctrine[index];
    target.primary_action_semantic_id = kAction[index];
    target.primary_tell_semantic_id = kTell[index];
    target.counterplay_semantic_id = kCounter[index];
    target.moral_tension_semantic_id = kTension[index];
  }
  output = candidate;
  return ARENA_RESULT_OK;
}

}  // namespace latticewake::interop::mixed_seven::v1
