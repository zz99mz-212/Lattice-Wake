#include "sim/checkpoint/canonical_state.hpp"

namespace latticewake::sim::checkpoint {
namespace {

class Writer final {
public:
  void u8(std::uint8_t value) noexcept {
    value_ ^= value;
    value_ *= UINT64_C(1099511628211);
  }
  void u32(std::uint32_t value) noexcept {
    for (int shift = 24; shift >= 0; shift -= 8) {
      u8(static_cast<std::uint8_t>(value >> static_cast<unsigned>(shift)));
    }
  }
  void u64(std::uint64_t value) noexcept {
    for (int shift = 56; shift >= 0; shift -= 8) {
      u8(static_cast<std::uint8_t>(value >> static_cast<unsigned>(shift)));
    }
  }
  void boolean(bool value) noexcept { u8(value ? 1U : 0U); }
  [[nodiscard]] std::uint64_t finish() const noexcept { return value_; }

private:
  std::uint64_t value_ = UINT64_C(14695981039346656037);
};

void coordinate(Writer &writer, const universe::Coordinate &value) noexcept {
  writer.u8(value.dimension);
  writer.u64(value.schema_digest);
  writer.u64(value.universe_id);
  writer.u64(value.world_id);
  writer.u64(value.topology_epoch);
  for (const auto axis : value.axes) {
    writer.u64(static_cast<std::uint64_t>(axis));
  }
  writer.u64(value.edge_progress.edge_id);
  writer.u64(value.edge_progress.units);
}

void resource(Writer &writer, actors::FixedResource value) noexcept {
  writer.u32(static_cast<std::uint32_t>(value.milli_units));
}

void pool(Writer &writer, const actors::ResourcePool &value) noexcept {
  resource(writer, value.current);
  resource(writer, value.maximum);
}

void actor_id(Writer &writer, actors::ActorId value) noexcept {
  writer.u32(value.slot);
  writer.u32(value.generation);
}

void actor(Writer &writer, const actors::ActorView &value) noexcept {
  actor_id(writer, value.id);
  writer.u64(value.identity.universe_generation);
  writer.u64(value.identity.spawn_serial);
  writer.u64(value.content_generation);
  writer.u8(static_cast<std::uint8_t>(value.archetype.classification));
  writer.u32(value.archetype.stable_id);
  writer.u64(value.archetype.generation);
  writer.u8(static_cast<std::uint8_t>(value.team));
  pool(writer, value.resources.vitality);
  pool(writer, value.resources.stability);
  pool(writer, value.resources.lattice_energy);
  pool(writer, value.resources.supplies);
  writer.u64(value.inventory_count);
  const std::size_t inventory_count =
      value.inventory_count < value.inventory.size() ? value.inventory_count
                                                     : value.inventory.size();
  for (std::size_t index = 0; index < inventory_count; ++index) {
    const auto &entry = value.inventory[index];
    writer.u32(entry.item_id);
    writer.u64(entry.content_generation);
  }
  writer.u64(value.status_count);
  const std::size_t status_count = value.status_count < value.statuses.size()
                                       ? value.status_count
                                       : value.statuses.size();
  for (std::size_t index = 0; index < status_count; ++index) {
    const auto &status = value.statuses[index];
    writer.u8(static_cast<std::uint8_t>(status.kind));
    writer.u8(static_cast<std::uint8_t>(status.time_basis));
    resource(writer, status.intensity);
    writer.u32(status.remaining_ticks);
  }
  writer.boolean(value.defeated);
}

void transit(Writer &writer,
             const universe::ActorTransitState &value) noexcept {
  writer.u64(value.actor_id);
  writer.u8(value.actor_class);
  coordinate(writer, value.position);
  writer.u64(value.node_id);
  writer.u8(static_cast<std::uint8_t>(value.phase));
  writer.u64(value.energy);
  writer.u64(value.cooldown_until_tick);
  writer.u64(value.state_head);
  writer.u64(value.active_seam_id);
  coordinate(writer, value.transit_origin);
  writer.u64(value.origin_node_id);
  coordinate(writer, value.pending_destination);
  writer.u64(value.pending_destination_node_id);
  writer.u64(value.departure_tick);
  writer.u64(value.arrival_tick);
  writer.u8(static_cast<std::uint8_t>(value.pending_occupancy_policy));
}

void combat_event(Writer &writer,
                  const combat::CombatTrailEvent &value) noexcept {
  writer.u64(value.event_id);
  writer.u64(value.causation_id);
  writer.u64(value.predecessor_event_id);
  writer.u8(static_cast<std::uint8_t>(value.kind));
  actor_id(writer, value.source);
  actor_id(writer, value.target);
  writer.u8(static_cast<std::uint8_t>(value.damage_type));
  writer.u8(static_cast<std::uint8_t>(value.time_basis));
  resource(writer, value.vitality_effect);
  resource(writer, value.stability_effect);
  resource(writer, value.bleeding_intensity);
  writer.u32(value.remaining_ticks);
  writer.boolean(value.target_defeated);
}

void population_admission(
    Writer &writer,
    const actors::population::D4PopulationAdmissionResultV1 &result) noexcept {
  const auto &receipt = result.receipt;
  writer.u32(receipt.contract_version); writer.u32(receipt.canonical_size);
  writer.u64(receipt.canonical_digest); writer.u64(receipt.population_identity);
  writer.u64(receipt.population_state_digest); writer.u64(receipt.enemy_roster_digest);
  writer.u64(receipt.event_head); writer.u64(receipt.pending_event_identity);
  writer.u64(receipt.pending_event_sequence); writer.u32(receipt.retained_bytes);
  writer.u32(receipt.scratch_bytes); writer.u32(receipt.candidate_work_units);
  writer.u8(receipt.binding_count); writer.u8(receipt.pending_event_count);
  for (const auto byte : receipt.reserved) writer.u8(byte);
  for (const auto &binding : result.bindings) {
    writer.u32(binding.contract_version); writer.u32(binding.canonical_size);
    writer.u64(binding.canonical_digest); writer.u64(binding.population_identity);
    writer.u64(binding.population_state_digest); writer.u64(binding.enemy_roster_identity);
    writer.u64(binding.enemy_roster_digest); writer.u64(binding.resident_identity);
    writer.u64(binding.law_generation_head); writer.u64(binding.habitat_receipt_id);
    writer.u64(binding.faction_receipt_id); writer.u64(binding.doctrine_receipt_id);
    writer.u64(binding.event_head); writer.u64(binding.lifecycle_proper_time);
    writer.u64(binding.transit_state_head); writer.u64(binding.issuer_sequence_head);
    writer.u64(binding.stable_actor_identity.universe_generation);
    writer.u64(binding.stable_actor_identity.spawn_serial);
    writer.u32(binding.actor_id.slot); writer.u32(binding.actor_id.generation);
    writer.u8(binding.resident_index); writer.u8(binding.roster_entry_index);
    writer.u8(binding.transit_lane); writer.u8(binding.issuer_lane);
    writer.u8(static_cast<std::uint8_t>(binding.resident_role));
    writer.u8(static_cast<std::uint8_t>(binding.roster_tier));
    writer.u8(static_cast<std::uint8_t>(binding.lifecycle)); writer.u8(binding.doctrine);
    for (const auto byte : binding.reserved) writer.u8(byte);
  }
}

void resident_binding(
    Writer &writer,
    const D4ResidentBindingImageV10 &value) noexcept {
  writer.u32(value.version);
  writer.u32(value.canonical_size);
  writer.u64(value.canonical_digest);
  writer.u64(value.heads.configuration_head);
  writer.u64(value.heads.content_catalog_head);
  writer.u64(value.heads.faction_catalog_head);
  writer.u64(value.heads.doctrine_catalog_head);
  writer.u64(value.heads.embodiment_catalog_head);
  writer.u64(value.heads.status_catalog_head);
  writer.u64(value.universe_id);
  writer.u64(value.world_id);
  writer.u64(value.axis_schema_digest);
  writer.u64(value.actor_content_generation);
  writer.u8(value.active_lane_count);
  for (const auto byte : value.reserved) writer.u8(byte);
  for (const auto &lane : value.lanes) {
    actor_id(writer, lane.actor);
    writer.u64(lane.stable_identity.universe_generation);
    writer.u64(lane.stable_identity.spawn_serial);
    writer.u64(lane.faction_binding_identity);
    writer.u64(lane.content_binding_head);
    writer.u64(lane.faction_binding_head);
    writer.u64(lane.doctrine_binding_head);
    writer.u64(lane.embodiment_binding_head);
    writer.u64(lane.boss_parent_identity);
    writer.u64(lane.boss_phase_head);
    writer.u32(lane.boss_phase_generation);
    writer.u8(static_cast<std::uint8_t>(lane.role));
    writer.u8(static_cast<std::uint8_t>(lane.team));
    writer.u8(lane.lane);
    writer.u8(lane.transit_slot);
    writer.u8(lane.boss_component_ordinal);
    for (const auto byte : lane.reserved) writer.u8(byte);
  }
}

void resident_binding_receipt(
    Writer &writer,
    const state::mixed_resident::D4ResidentBindingReceiptV2 &value) noexcept {
  writer.u32(value.version);
  writer.u32(value.canonical_size);
  writer.u64(value.canonical_digest);
  writer.u8(static_cast<std::uint8_t>(value.status));
  for (const auto byte : value.reserved) writer.u8(byte);
  writer.u64(value.binding_digest);
  writer.u64(value.roster_digest);
  writer.u32(value.work_units);
  for (const auto byte : value.reserved1) writer.u8(byte);
}

} // namespace

std::uint64_t
compute_base_state_digest(const CanonicalBaseState &state) noexcept {
  Writer writer;
  // The historical digest-domain identifier did not match every wire state:
  // v5 used 5 while v6/v7 used the v7 domain. Retain those frozen domains for
  // decode-time verification; every resident image emits v8.
  writer.u32(state.version == 5U ? 5U
             : state.version == 10U ? kCanonicalBaseStateSingleAuthorityDigestVersion
             : state.version == 9U ? kCanonicalBaseStateMixedSevenDigestVersion
             : state.version >= 8U ? kCanonicalBaseStateLegacyPairVersion : 7U);
  writer.u32(state.version);
  writer.u64(state.configuration.session_id);
  writer.u64(state.configuration.master_seed);
  writer.u64(state.configuration.ruleset_generation);
  writer.u64(state.configuration.content_compatibility_generation);
  writer.u32(state.configuration.tick_pipeline_version);
  if (state.version >= 8U)
    writer.u8(static_cast<std::uint8_t>(state.configuration.resident_profile));
  writer.u32(state.configuration.content_setup.contract_version);
  writer.u64(state.configuration.content_setup.catalog_digest);
  writer.u32(state.configuration.content_setup.content_generation);
  writer.u32(state.configuration.content_setup.canonical_bytes);
  for (const auto &binding : state.configuration.content_setup.active_controls) {
    writer.u8(static_cast<std::uint8_t>(binding.control));
    writer.u32(static_cast<std::uint16_t>(binding.action));
    writer.u8(binding.content_entry);
  }

  writer.u8(state.environment.dimension);
  writer.u64(state.environment.universe_id);
  writer.u64(state.environment.world_id);
  writer.u64(state.environment.topology_epoch);
  writer.u64(state.environment.schema_digest);
  writer.u64(state.environment.law_generation);
  writer.u64(state.environment.law_head);
  writer.u64(state.environment.law_receipt_digest);
  writer.u64(state.environment.seam_id);
  writer.u64(state.environment.seam_topology_head);
  writer.u64(state.environment.seam_destination_head);
  writer.u64(state.environment.environment_digest);
  writer.u32(state.environment.d4_canonical_encoding_version);
  writer.u32(state.environment.actor_roster_encoding_version);
  writer.u32(state.environment.combat_encoding_version);
  writer.u32(state.environment.climate_gameplay_contract_version);
  writer.u32(state.environment.climate_manifest_schema_version);
  writer.u64(state.environment.climate_manifest_digest);
  writer.u32(state.environment.content_setup.contract_version);
  writer.u64(state.environment.content_setup.catalog_digest);
  writer.u32(state.environment.content_setup.content_generation);
  writer.u32(state.environment.content_setup.canonical_bytes);
  for (const auto &binding : state.environment.content_setup.active_controls) {
    writer.u8(static_cast<std::uint8_t>(binding.control));
    writer.u32(static_cast<std::uint16_t>(binding.action));
    writer.u8(binding.content_entry);
  }

  writer.u64(state.canonical.tick);
  writer.u64(state.canonical.session_id);
  writer.u64(state.canonical.ruleset_generation);
  writer.u64(state.canonical.content_compatibility_generation);
  writer.u32(state.canonical.tick_pipeline_version);
  writer.u64(static_cast<std::uint64_t>(state.canonical.actor0_axis0));
  writer.u64(state.canonical.combat_entropy);
  writer.u64(state.canonical.accepted_command_count);
  writer.u64(state.canonical.last_issuer_sequence);
  for (const auto random_state : state.random_domain_states) {
    writer.u64(random_state);
  }
  const std::size_t issuer_count = state.version < 8U ? 4U
                                                      : state.issuer_sequences.size();
  for (std::size_t index = 0; index < issuer_count; ++index)
    writer.u64(state.issuer_sequences[index]);

  writer.u64(state.d4.roster.content_generation);
  writer.u64(state.d4.roster.identity_history_count);
  writer.u64(state.d4.roster.active_count);
  for (const auto &slot : state.d4.roster.slots) {
    writer.u32(slot.generation);
    writer.boolean(slot.occupied);
    if (slot.occupied)
      actor(writer, slot.actor);
  }
  const std::size_t history_count =
      state.d4.roster.identity_history_count <
              state.d4.roster.identity_history.size()
          ? state.d4.roster.identity_history_count
          : state.d4.roster.identity_history.size();
  for (std::size_t index = 0; index < history_count; ++index) {
    const auto &identity = state.d4.roster.identity_history[index];
    writer.u64(identity.universe_generation);
    writer.u64(identity.spawn_serial);
  }
  actor_id(writer, state.d4.player);
  actor_id(writer, state.d4.ghost);
  // Versions 5 and 6 predate the compact population witness. Preserve their
  // exact historical digest domains so old artifacts remain verifiable;
  // version 7 is the first encoding that binds population admission.
  if (state.version >= 7U) {
    writer.boolean(state.d4.population_admitted);
    if (state.d4.population_admitted)
      population_admission(writer, state.d4.population_admission);
  }
  const std::size_t transit_count =
      state.version >= kCanonicalBaseStateSingleAuthorityVersion
          ? integration::kD4ResidentTransitCapacityV10
          : integration::kD4ResidentActorCount;
  if (state.version >= kCanonicalBaseStateSingleAuthorityVersion)
    writer.u64(state.d4.active_transit_count);
  for (std::size_t slot = 0U; slot < transit_count; ++slot)
    transit(writer, state.d4.transit[slot]);
  writer.u64(state.d4.combat.event_count);
  writer.u64(state.d4.combat.next_event_id);
  const std::size_t combat_count =
      state.d4.combat.event_count < state.d4.combat.events.size()
          ? state.d4.combat.event_count
          : state.d4.combat.events.size();
  for (std::size_t index = 0; index < combat_count; ++index) {
    combat_event(writer, state.d4.combat.events[index]);
  }
  writer.u64(state.d4.time.universe_ticks);
  writer.u64(state.d4.time.proper_subticks);
  writer.u64(state.d4.causal.count);
  const std::size_t causal_count =
      state.d4.causal.count < state.d4.causal.events.size()
          ? state.d4.causal.count
          : state.d4.causal.events.size();
  for (std::size_t index = 0; index < causal_count; ++index) {
    const auto &event = state.d4.causal.events[index];
    writer.u64(event.id);
    writer.u64(event.predecessor_id);
    writer.u64(event.node_id);
    writer.u64(event.observation_tick);
  }
  writer.u64(state.d4.next_combat_causation_id);
  const auto &encounter = state.d4.encounter;
  writer.u32(encounter.version);
  writer.u64(encounter.encounter_id);
  writer.u64(encounter.content_head);
  writer.u64(encounter.roster_head);
  writer.u64(encounter.player_champion_id);
  writer.u64(encounter.ghost_id);
  writer.u64(encounter.enemy_champion_id);
  writer.u64(encounter.boss_id);
  writer.u64(encounter.objective_id);
  writer.u64(encounter.objective_head);
  writer.u64(encounter.fountain_id);
  writer.u64(encounter.telegraph_tick);
  writer.u64(encounter.guard_tick);
  writer.u32(encounter.fountain_stock);
  writer.u32(encounter.boss_strike_count);
  writer.u32(encounter.objective_guard_count);
  writer.u8(encounter.boss_phase);
  const auto &completion = state.d4.completion;
  writer.u32(completion.version);
  writer.u8(completion.event_count);
  writer.u64(completion.event_identity);
  writer.u32(completion.event_version);
  writer.u64(completion.committed_tick);
  writer.u64(completion.objective_id);
  writer.u64(completion.objective_head);
  writer.u32(completion.objective_guard_count);
  writer.u32(completion.boss_strike_count);
  writer.u64(completion.facts_digest);
  if (state.version >= 6U) {
    const auto &return_vow = state.d4.return_vow;
    writer.boolean(return_vow.forward_settled);
    writer.boolean(return_vow.return_settled);
    writer.u64(return_vow.forward_arrival_tick);
    writer.u64(return_vow.return_arrival_tick);
    coordinate(writer, return_vow.origin);
    coordinate(writer, return_vow.folded_destination);
  }
  writer.boolean(state.d4.climate.enabled);
  writer.u64(state.d4.climate.state_id);
  writer.u64(state.d4.climate.generation);
  writer.u64(state.d4.climate.output_digest);
  writer.u64(state.d4.climate.seed);
  writer.u64(state.d4.climate.context.universe_id);
  writer.u64(state.d4.climate.context.world_id);
  writer.u64(state.d4.climate.context.world_head);
  writer.u64(state.d4.climate.context.universe_law_head);
  writer.u64(state.d4.climate.context.celestial_solution_head);
  writer.u64(state.d4.climate.context.topology_head);
  writer.u64(state.d4.climate.context.material_head);
  writer.u64(state.d4.climate.context.field_head);
  writer.u64(state.d4.climate.event_count);
  const std::size_t climate_count = state.d4.climate.event_count <
                                            state.d4.climate.events.size()
                                        ? state.d4.climate.event_count
                                        : state.d4.climate.events.size();
  for (std::size_t index = 0; index < climate_count; ++index) {
    const auto event = universe::climate::encode_weather_event_canonical(
        state.d4.climate.events[index]);
    writer.u64(event.size);
    for (std::size_t byte = 0; byte < event.size; ++byte)
      writer.u8(std::to_integer<std::uint8_t>(event.bytes[byte]));
  }
  if (state.version == kCanonicalBaseStateMixedSevenVersion) {
    writer.boolean(state.d4.mixed_resident_admitted);
    if (state.d4.mixed_resident_admitted) {
      writer.u32(state.d4.mixed_resident.contract_version);
      writer.u32(state.d4.mixed_resident.canonical_size);
      writer.u64(state.d4.mixed_resident.canonical_digest);
      writer.u64(state.d4.mixed_resident.state_tick);
      writer.u32(state.d4.mixed_receipt.contract_version);
      writer.u32(state.d4.mixed_receipt.canonical_size);
      writer.u64(state.d4.mixed_receipt.canonical_digest);
      writer.u8(static_cast<std::uint8_t>(state.d4.mixed_receipt.status));
      writer.u64(state.d4.mixed_receipt.state_digest);
      writer.u64(state.d4.mixed_receipt.context_digest);
      writer.u32(state.d4.mixed_receipt.work_units);
      writer.u64(state.d4.mixed_bootstrap_identity);
      writer.u64(state.d4.mixed_bootstrap_receipt_digest);
    }
  } else if (state.version == kCanonicalBaseStateSingleAuthorityVersion) {
    writer.boolean(state.d4.mixed_single_authority_admitted);
    if (state.d4.mixed_single_authority_admitted) {
      resident_binding(writer, state.d4.mixed_binding);
      resident_binding_receipt(writer, state.d4.mixed_binding_receipt);
      writer.u64(state.d4.mixed_bootstrap_identity);
      writer.u64(state.d4.mixed_bootstrap_receipt_digest);
    }
  }
  return writer.finish();
}

} // namespace latticewake::sim::checkpoint
