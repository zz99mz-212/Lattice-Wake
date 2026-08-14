#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/checkpoint/canonical_state.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "sim/progression/d4_to_d5_cutover.hpp"

#include <array>
#include <cstdlib>

namespace {

namespace integration = latticewake::sim::integration;
namespace mixed = latticewake::sim::state::mixed_resident;
namespace checkpoint = latticewake::sim::checkpoint;
namespace progression = latticewake::sim::progression;

[[noreturn]] void fail() { std::abort(); }
void expect(bool condition) {
  if (!condition) fail();
}

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void mix_u8(std::uint64_t& hash, std::uint8_t value) {
  hash = (hash ^ value) * kFnvPrime;
}
void mix_u16(std::uint64_t& hash, std::uint16_t value) {
  mix_u8(hash, static_cast<std::uint8_t>(value));
  mix_u8(hash, static_cast<std::uint8_t>(value >> 8U));
}
void mix_u32(std::uint64_t& hash, std::uint32_t value) {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    mix_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void mix_u64(std::uint64_t& hash, std::uint64_t value) {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    mix_u8(hash, static_cast<std::uint8_t>(value >> shift));
}

[[nodiscard]] std::uint64_t image_roster_digest(
    const mixed::D4ResidentBindingSetV2& binding,
    const checkpoint::ActorRosterImage& roster) {
  std::uint64_t hash = kFnvOffset;
  mix_u64(hash, roster.content_generation);
  mix_u64(hash, static_cast<std::uint64_t>(roster.active_count));
  for (std::size_t lane = 0U; lane < binding.active_lane_count; ++lane) {
    const auto& actor = roster.slots[binding.lanes[lane].actor.slot].actor;
    mix_u32(hash, actor.id.slot); mix_u32(hash, actor.id.generation);
    mix_u64(hash, actor.identity.universe_generation);
    mix_u64(hash, actor.identity.spawn_serial);
    mix_u64(hash, actor.content_generation);
    mix_u8(hash, static_cast<std::uint8_t>(actor.archetype.classification));
    mix_u32(hash, actor.archetype.stable_id);
    mix_u64(hash, actor.archetype.generation);
    mix_u8(hash, static_cast<std::uint8_t>(actor.team));
  }
  return hash;
}

void reseal_receipt(mixed::D4ResidentBindingReceiptV2& receipt) {
  std::uint64_t hash = kFnvOffset;
  mix_u32(hash, receipt.version); mix_u32(hash, 0U);
  mix_u8(hash, static_cast<std::uint8_t>(receipt.status));
  for (const auto value : receipt.reserved) mix_u8(hash, value);
  mix_u64(hash, receipt.binding_digest); mix_u64(hash, receipt.roster_digest);
  mix_u16(hash, receipt.work_units);
  for (const auto value : receipt.reserved1) mix_u8(hash, value);
  receipt.canonical_size = 40U;
  receipt.canonical_digest = hash;
}

[[nodiscard]] checkpoint::CanonicalBaseState completion_anchor(
    const integration::D4Environment& environment,
    const integration::D4State& state,
    const mixed::D4ResidentBindingSetV2& binding,
    const mixed::D4ResidentBindingReceiptV2& receipt) {
  checkpoint::CanonicalBaseState image{};
  image.version = checkpoint::kCanonicalBaseStateSingleAuthorityVersion;
  image.configuration = {.session_id = 44U,
                         .master_seed = 45U,
                         .ruleset_generation = 1U,
                         .content_compatibility_generation = 1U,
                         .tick_pipeline_version =
                             latticewake::sim::kInitialTickPipelineVersion,
                         .resident_profile =
                             latticewake::sim::D4ResidentProfile::MixedSeven};
  image.environment.dimension = environment.schema.dimension;
  image.environment.universe_id = environment.schema.universe_id;
  image.environment.world_id = environment.schema.world_id;
  image.environment.topology_epoch = environment.schema.topology_epoch;
  image.environment.schema_digest = environment.schema.schema_digest;
  image.canonical = {.tick = 1U,
                     .session_id = image.configuration.session_id,
                     .ruleset_generation = 1U,
                     .content_compatibility_generation = 1U,
                     .tick_pipeline_version =
                         latticewake::sim::kInitialTickPipelineVersion};
  image.d4.roster.content_generation = state.roster.content_generation();
  image.d4.roster.active_count = state.roster.size();
  for (std::size_t lane = 0U; lane < binding.active_lane_count; ++lane) {
    latticewake::sim::actors::ActorView actor{};
    expect(state.roster.try_view(binding.lanes[lane].actor, actor));
    auto& slot = image.d4.roster.slots[actor.id.slot];
    slot.generation = actor.id.generation;
    slot.occupied = true;
    slot.actor = actor;
  }
  image.d4.player = state.player;
  image.d4.ghost = state.ghost;
  image.d4.transit = state.transit;
  image.d4.active_transit_count = state.active_transit_count;
  image.d4.completion = {.event_count = 1U,
                         .event_identity = progression::kD4CompletionEventIdentity,
                         .event_version = progression::kD4CompletionEventVersion,
                         .committed_tick = 1U,
                         .objective_id = 2U,
                         .objective_head = 3U,
                         .objective_guard_count = 1U,
                         .boss_strike_count = 1U};
  image.d4.completion.facts_digest =
      progression::compute_d4_completion_facts_digest(image.d4.completion);
  image.d4.mixed_single_authority_admitted = true;
  image.d4.mixed_binding.version = binding.version;
  image.d4.mixed_binding.canonical_size = binding.canonical_size;
  image.d4.mixed_binding.canonical_digest = binding.canonical_digest;
  image.d4.mixed_binding.heads = binding.heads;
  image.d4.mixed_binding.universe_id = binding.universe_id;
  image.d4.mixed_binding.world_id = binding.world_id;
  image.d4.mixed_binding.axis_schema_digest = binding.axis_schema_digest;
  image.d4.mixed_binding.actor_content_generation =
      binding.actor_content_generation;
  image.d4.mixed_binding.active_lane_count = binding.active_lane_count;
  image.d4.mixed_binding.reserved = binding.reserved;
  for (std::size_t lane = 0U; lane < image.d4.mixed_binding.lanes.size(); ++lane)
    image.d4.mixed_binding.lanes[lane] = binding.lanes[lane];
  image.d4.mixed_binding_receipt = receipt;
  image.d4.mixed_bootstrap_identity = 10U;
  image.d4.mixed_bootstrap_receipt_digest = 11U;
  image.canonical_hash = 12U;
  image.state_digest = checkpoint::compute_base_state_digest(image);
  return image;
}

[[nodiscard]] progression::D4CompletionAttestation attestation_for(
    const checkpoint::CanonicalBaseState& image) {
  const auto& completion = image.d4.completion;
  progression::D4CompletionAttestation result{
      .session_id = image.configuration.session_id,
      .committed_tick = image.canonical.tick,
      .d4_state_digest = image.state_digest,
      .d4_canonical_hash = image.canonical_hash,
      .d4_schema_digest = image.environment.schema_digest,
      .source_document_digest = completion.facts_digest,
      .completion_event_identity = completion.event_identity,
      .completion_event_version = completion.event_version,
      .completion_facts_digest = completion.facts_digest,
      .objective_id = completion.objective_id,
      .objective_head = completion.objective_head,
      .objective_guard_count = completion.objective_guard_count,
      .boss_strike_count = completion.boss_strike_count};
  result.attestation_digest =
      progression::compute_d4_completion_attestation_digest(result);
  return result;
}

[[nodiscard]] mixed::MixedResidentStateV1 source_for(
    const integration::D4Environment& environment) {
  mixed::MixedResidentStateV1 source{};
  source.heads = {.configuration_head = 101U,
                  .content_catalog_head = 102U,
                  .faction_catalog_head = 103U,
                  .doctrine_catalog_head = 104U,
                  .embodiment_catalog_head = 105U,
                  .status_catalog_head = 106U};
  source.universe_id = environment.schema.universe_id;
  source.world_id = environment.schema.world_id;
  source.axis_schema_digest = environment.schema.schema_digest;
  source.dimension = mixed::kMixedResidentDimensionV1;
  source.active_lane_count = mixed::kMixedResidentActiveCountV1;
  const auto* player_node =
      environment.topology.find_node(integration::kD4PlayerNode);
  expect(player_node != nullptr);
  for (std::size_t lane = 0U; lane < mixed::kMixedResidentActiveCountV1;
       ++lane) {
    auto& value = source.lanes[lane];
    value.stable_identity = 1000U + lane;
    value.faction_binding_identity = 2000U + lane;
    value.content_binding_head = source.heads.content_catalog_head;
    value.faction_binding_head = source.heads.faction_catalog_head;
    value.doctrine_binding_head = source.heads.doctrine_catalog_head;
    value.embodiment_binding_head = source.heads.embodiment_catalog_head;
    value.issuer_sequence_head = 3000U + lane;
    value.coordinate.coordinate_head = 4000U + lane;
    value.coordinate.reference_frame_id = environment.schema.reference_frame_id;
    for (std::size_t axis = 0U; axis < value.coordinate.axes.size(); ++axis)
      value.coordinate.axes[axis] = player_node->coordinate.axes[axis];
    if (lane != 0U)
      value.coordinate.axes[lane % environment.schema.dimension] +=
          static_cast<std::int64_t>((lane % 3U) + 2U);
    value.health_status = {
        .current_health = lane == 0U ? 1000U : 200U,
        .maximum_health = lane == 0U ? 1000U : 200U,
        .status_head = source.heads.status_catalog_head};
    value.role = static_cast<mixed::ResidentRoleV1>(lane);
    value.team = lane == 0U ? mixed::ResidentTeamV1::Wayfarer
                 : lane == 1U ? mixed::ResidentTeamV1::Allied
                 : lane < 5U ? mixed::ResidentTeamV1::Hostile
                             : mixed::ResidentTeamV1::Boss;
    value.lane = static_cast<std::uint8_t>(lane);
  }
  for (std::size_t lane = 5U; lane < 7U; ++lane) {
    source.lanes[lane].boss = {
        .parent_identity = 9000U,
        .phase_head = 9001U,
        .phase_generation = 1U,
        .component_ordinal = static_cast<std::uint8_t>(lane - 5U),
        .active = 1U};
  }
  mixed::seal_mixed_resident_state_v1(source);
  expect(mixed::validate_mixed_resident_state_v1(
             source, {.expected_heads = source.heads,
                      .universe_id = source.universe_id,
                      .world_id = source.world_id,
                      .axis_schema_digest = source.axis_schema_digest}) ==
         mixed::MixedResidentStateStatusV1::Ready);
  return source;
}

}  // namespace

int main() {
  integration::D4Environment environment(1U, {});
  integration::D4State state(1U, environment);
  const auto source = source_for(environment);
  mixed::D4ResidentBindingSetV2 binding{};
  mixed::D4ResidentBindingReceiptV2 receipt{};
  expect(integration::admit_mixed_resident_core_v10(
             environment, source, state, binding, receipt) ==
         integration::D4ResidentCoreStatusV10::Ready);
  expect(integration::validate_mixed_resident_core_v10(
      environment, state, binding, receipt));
  expect(state.roster.size() == 7U && state.active_transit_count == 7U);
  expect(integration::kD4ResidentTransitSlotByLaneV10 ==
         std::array<std::uint8_t, 7U>{0U, 2U, 1U, 3U, 4U, 5U, 6U});
  std::array<bool, 7U> seen{};
  for (std::size_t lane = 0U; lane < 7U; ++lane) {
    const auto slot = binding.lanes[lane].transit_slot;
    expect(slot < seen.size() && !seen[slot]);
    seen[slot] = true;
    for (std::size_t axis = 0U; axis < source.lanes[lane].coordinate.axes.size();
         ++axis) {
      expect(state.transit[slot].position.axes[axis] ==
             source.lanes[lane].coordinate.axes[axis]);
    }
    if (state.transit[slot].phase ==
        latticewake::universe::ActorTransitState::Phase::Displaced) {
      expect(state.transit[slot].node_id == 0U &&
             state.transit[slot].active_seam_id == 0U &&
             state.transit[slot].pending_destination_node_id == 0U);
    }
  }

  std::array<std::uint64_t, 8U> issuers{};
  mixed::MixedResidentStateV1 semantic{};
  expect(integration::derive_mixed_resident_semantic_v10(
      environment, state, binding, issuers, semantic));
  const auto hash_before = integration::canonical_hash_mixed_v10(
      77U, environment, state, issuers, binding, receipt);
  semantic.lanes[0U].health_status.current_health = 1U;
  const auto hash_after = integration::canonical_hash_mixed_v10(
      77U, environment, state, issuers, binding, receipt);
  expect(hash_before.encoded && hash_before.value == hash_after.value);

  const auto target = binding.lanes[2U].stable_identity;
  expect(integration::apply_targeted_q(environment, state, 1U, 9U, target) ==
         integration::D4Rejection::None);
  latticewake::sim::combat::CombatTrailEvent event{};
  expect(state.combat_ledger.event_count() >= 1U &&
         state.combat_ledger.try_event(0U, event) &&
         event.target == binding.lanes[2U].actor);
  const auto updated_receipt =
      mixed::validate_d4_resident_binding_against_roster_v2(binding,
                                                             state.roster);
  expect(updated_receipt.status == mixed::D4ResidentBindingStatusV2::Ready &&
         integration::validate_mixed_resident_core_v10(
             environment, state, binding, updated_receipt));

  const auto anchor = completion_anchor(environment, state, binding,
                                        updated_receipt);
  const auto attestation = attestation_for(anchor);
  expect(progression::validate_d4_completion_attestation(anchor, attestation) ==
         progression::D4CompletionValidationStatus::Valid);
  auto defeated_anchor = anchor;
  auto& defeated_actor = defeated_anchor.d4.roster
                             .slots[binding.lanes[5U].actor.slot]
                             .actor;
  defeated_actor.defeated = true;
  defeated_actor.resources.vitality.current.milli_units = 0;
  defeated_anchor.state_digest =
      checkpoint::compute_base_state_digest(defeated_anchor);
  const auto defeated_attestation = attestation_for(defeated_anchor);
  expect(progression::validate_d4_completion_attestation(
             defeated_anchor, defeated_attestation) ==
         progression::D4CompletionValidationStatus::Valid);
  auto retired_anchor = anchor;
  retired_anchor.d4.roster.slots[binding.lanes[5U].actor.slot] = {};
  retired_anchor.state_digest = checkpoint::compute_base_state_digest(retired_anchor);
  const auto retired_attestation = attestation_for(retired_anchor);
  expect(progression::validate_d4_completion_attestation(
             retired_anchor, retired_attestation) ==
         progression::D4CompletionValidationStatus::InvalidBaseState);
  auto coherent_archetype_tamper = anchor;
  auto& tampered_actor = coherent_archetype_tamper.d4.roster
                             .slots[binding.lanes[3U].actor.slot]
                             .actor;
  ++tampered_actor.archetype.stable_id;
  ++tampered_actor.archetype.generation;
  auto& tampered_receipt =
      coherent_archetype_tamper.d4.mixed_binding_receipt;
  tampered_receipt.roster_digest =
      image_roster_digest(binding, coherent_archetype_tamper.d4.roster);
  reseal_receipt(tampered_receipt);
  coherent_archetype_tamper.state_digest =
      checkpoint::compute_base_state_digest(coherent_archetype_tamper);
  const auto tampered_attestation = attestation_for(coherent_archetype_tamper);
  expect(progression::validate_d4_completion_attestation(
             coherent_archetype_tamper, tampered_attestation) ==
         progression::D4CompletionValidationStatus::InvalidBaseState);
  progression::D4ToD5CampaignCutover archetype_campaign{};
  expect(archetype_campaign.cut_over(coherent_archetype_tamper,
                                     tampered_attestation, {}) ==
             progression::D4ToD5CutoverStatus::InvalidCompletion &&
         archetype_campaign.phase() == progression::CampaignPhase::D4 &&
         archetype_campaign.campaign_hash() == 0U);
  auto coherent_slot_tamper = anchor;
  auto moved_binding = binding;
  constexpr std::uint32_t moved_slot = 7U;
  const auto old_slot = moved_binding.lanes[3U].actor.slot;
  auto moved_actor = coherent_slot_tamper.d4.roster.slots[old_slot].actor;
  moved_actor.id.slot = moved_slot;
  coherent_slot_tamper.d4.roster.slots[old_slot] = {};
  coherent_slot_tamper.d4.roster.slots[moved_slot] = {
      .generation = moved_actor.id.generation,
      .occupied = true,
      .actor = moved_actor};
  moved_binding.lanes[3U].actor.slot = moved_slot;
  mixed::seal_d4_resident_binding_v2(moved_binding);
  coherent_slot_tamper.d4.mixed_binding.canonical_size =
      moved_binding.canonical_size;
  coherent_slot_tamper.d4.mixed_binding.canonical_digest =
      moved_binding.canonical_digest;
  coherent_slot_tamper.d4.mixed_binding.lanes[3U].actor.slot = moved_slot;
  auto& moved_receipt = coherent_slot_tamper.d4.mixed_binding_receipt;
  moved_receipt.binding_digest = moved_binding.canonical_digest;
  moved_receipt.roster_digest =
      image_roster_digest(moved_binding, coherent_slot_tamper.d4.roster);
  reseal_receipt(moved_receipt);
  coherent_slot_tamper.state_digest =
      checkpoint::compute_base_state_digest(coherent_slot_tamper);
  const auto moved_attestation = attestation_for(coherent_slot_tamper);
  expect(progression::validate_d4_completion_attestation(
             coherent_slot_tamper, moved_attestation) ==
         progression::D4CompletionValidationStatus::InvalidBaseState);
  progression::D4ToD5CampaignCutover moved_slot_campaign{};
  expect(moved_slot_campaign.cut_over(coherent_slot_tamper,
                                      moved_attestation, {}) ==
             progression::D4ToD5CutoverStatus::InvalidCompletion &&
         moved_slot_campaign.phase() == progression::CampaignPhase::D4 &&
         moved_slot_campaign.campaign_hash() == 0U);

  auto contradictory = binding;
  contradictory.lanes[1U].transit_slot = contradictory.lanes[0U].transit_slot;
  mixed::seal_d4_resident_binding_v2(contradictory);
  const auto hostile_receipt =
      mixed::validate_d4_resident_binding_against_roster_v2(contradictory,
                                                             state.roster);
  expect(hostile_receipt.status ==
             mixed::D4ResidentBindingStatusV2::DuplicateTransitSlot &&
         !integration::validate_mixed_resident_core_v10(
             environment, state, contradictory, hostile_receipt));

  auto forged_receipt = updated_receipt;
  forged_receipt.roster_digest ^= UINT64_C(1);
  expect(!integration::validate_mixed_resident_core_v10(
      environment, state, binding, forged_receipt));

  auto wrong_roster_slot = binding;
  std::swap(wrong_roster_slot.lanes[1U].actor,
            wrong_roster_slot.lanes[3U].actor);
  std::swap(wrong_roster_slot.lanes[1U].stable_identity,
            wrong_roster_slot.lanes[3U].stable_identity);
  mixed::seal_d4_resident_binding_v2(wrong_roster_slot);
  expect(mixed::validate_d4_resident_binding_v2(wrong_roster_slot) ==
             mixed::D4ResidentBindingStatusV2::Ready &&
         mixed::validate_d4_resident_binding_against_roster_v2(
             wrong_roster_slot, state.roster)
                 .status == mixed::D4ResidentBindingStatusV2::RosterMismatch);
  return 0;
}
