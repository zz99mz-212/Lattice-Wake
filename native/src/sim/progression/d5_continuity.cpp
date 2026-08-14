#include "sim/progression/d5_continuity.hpp"

#include <algorithm>

namespace latticewake::sim::progression {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kContinuityDomain = UINT64_C(0x4435434f4e543031); // D5CONT01

class Writer final {
public:
  void u8(std::uint8_t input) noexcept { value_ = (value_ ^ input) * kFnvPrime; }
  void u32(std::uint32_t input) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U) u8(static_cast<std::uint8_t>(input >> shift));
  }
  void u64(std::uint64_t input) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U) u8(static_cast<std::uint8_t>(input >> shift));
  }
  void boolean(bool input) noexcept { u8(input ? 1U : 0U); }
  [[nodiscard]] std::uint64_t finish() const noexcept { return value_; }
private:
  std::uint64_t value_ = kFnvOffset;
};

void actor_id(Writer &writer, actors::ActorId value) noexcept {
  writer.u32(value.slot); writer.u32(value.generation);
}
void resource(Writer &writer, actors::FixedResource value) noexcept {
  writer.u32(static_cast<std::uint32_t>(value.milli_units));
}
void pool(Writer &writer, const actors::ResourcePool &value) noexcept {
  resource(writer, value.current); resource(writer, value.maximum);
}
void actor(Writer &writer, const actors::ActorView &value) noexcept {
  actor_id(writer, value.id);
  writer.u64(value.identity.universe_generation); writer.u64(value.identity.spawn_serial);
  writer.u64(value.content_generation); writer.u8(static_cast<std::uint8_t>(value.archetype.classification));
  writer.u32(value.archetype.stable_id); writer.u64(value.archetype.generation);
  writer.u8(static_cast<std::uint8_t>(value.team));
  pool(writer, value.resources.vitality); pool(writer, value.resources.stability);
  pool(writer, value.resources.lattice_energy); pool(writer, value.resources.supplies);
  writer.u64(value.inventory_count);
  for (const auto &item : value.inventory) { writer.u32(item.item_id); writer.u64(item.content_generation); }
  writer.u64(value.status_count);
  for (const auto &status : value.statuses) {
    writer.u8(static_cast<std::uint8_t>(status.kind)); writer.u8(static_cast<std::uint8_t>(status.time_basis));
    resource(writer, status.intensity); writer.u32(status.remaining_ticks);
  }
  writer.boolean(value.defeated);
}
void combat(Writer &writer, const checkpoint::CombatLedgerImage &value) noexcept {
  writer.u64(value.event_count); writer.u64(value.next_event_id);
  for (const auto &event : value.events) {
    writer.u64(event.event_id); writer.u64(event.causation_id); writer.u64(event.predecessor_event_id);
    writer.u8(static_cast<std::uint8_t>(event.kind)); actor_id(writer, event.source); actor_id(writer, event.target);
    writer.u8(static_cast<std::uint8_t>(event.damage_type)); writer.u8(static_cast<std::uint8_t>(event.time_basis));
    resource(writer, event.vitality_effect); resource(writer, event.stability_effect);
    resource(writer, event.bleeding_intensity); writer.u32(event.remaining_ticks); writer.boolean(event.target_defeated);
  }
}
void causal(Writer &writer, const physics::CausalEventLedger &value) noexcept {
  writer.u64(value.count);
  for (const auto &event : value.events) { writer.u64(event.id); writer.u64(event.predecessor_id); writer.u64(event.node_id); writer.u64(event.observation_tick); }
}
[[nodiscard]] bool zero_identity(const actors::StableActorIdentity &value) noexcept {
  return value == actors::StableActorIdentity{};
}
[[nodiscard]] bool valid_actor(const actors::ActorView &value, std::size_t slot,
                               std::uint32_t generation, std::uint64_t content_generation) noexcept {
  if (value.id.slot != slot || value.id.generation != generation ||
      value.identity.universe_generation == 0U || value.identity.spawn_serial == 0U ||
      value.content_generation != content_generation || value.archetype.stable_id == 0U ||
      value.archetype.generation == 0U ||
      (value.team != actors::Team::Player && value.team != actors::Team::Allied && value.team != actors::Team::Hostile) ||
      value.inventory_count > value.inventory.size() || value.status_count > value.statuses.size()) return false;
  const auto valid_pool = [](const actors::ResourcePool &pool) noexcept {
    return pool.current.milli_units >= 0 && pool.maximum.milli_units >= 0 && pool.current.milli_units <= pool.maximum.milli_units;
  };
  if (!valid_pool(value.resources.vitality) || !valid_pool(value.resources.stability) ||
      !valid_pool(value.resources.lattice_energy) || !valid_pool(value.resources.supplies)) return false;
  for (std::size_t index = 0; index < value.inventory.size(); ++index) {
    const auto &item = value.inventory[index];
    if (index < value.inventory_count) {
      if (item.item_id == 0U || item.content_generation != content_generation) return false;
      for (std::size_t previous = 0; previous < index; ++previous)
        if (value.inventory[previous].item_id == item.item_id) return false;
    } else if (item != actors::InventoryEntry{}) return false;
  }
  for (std::size_t index = 0; index < value.statuses.size(); ++index) {
    const auto &status = value.statuses[index];
    if (index < value.status_count) {
      if (status.kind != actors::StatusKind::Bleeding ||
          (status.time_basis != actors::StatusTimeBasis::ProperTime && status.time_basis != actors::StatusTimeBasis::UniverseTime) ||
          status.intensity.milli_units <= 0 || status.remaining_ticks == 0U) return false;
    } else if (status != actors::StatusEffect{}) return false;
  }
  return true;
}
[[nodiscard]] bool roster_contains(const checkpoint::ActorRosterImage &roster,
                                   actors::ActorId id) noexcept {
  return id.slot < roster.slots.size() && roster.slots[id.slot].occupied &&
         roster.slots[id.slot].generation == id.generation;
}
[[nodiscard]] bool valid_roster(const checkpoint::ActorRosterImage &roster,
                                std::uint64_t expected_generation) noexcept {
  if (roster.content_generation == 0U || roster.content_generation != expected_generation ||
      roster.active_count > roster.slots.size() || roster.identity_history_count > roster.identity_history.size()) return false;
  std::size_t active = 0;
  for (std::size_t index = 0; index < roster.slots.size(); ++index) {
    const auto &slot = roster.slots[index];
    if (slot.generation == 0U) return false;
    if (!slot.occupied) {
      if (slot.actor != actors::ActorView{}) return false;
      continue;
    }
    ++active;
    if (!valid_actor(slot.actor, index, slot.generation, roster.content_generation)) return false;
    for (std::size_t previous = 0; previous < index; ++previous)
      if (roster.slots[previous].occupied && roster.slots[previous].actor.identity == slot.actor.identity) return false;
  }
  if (active != roster.active_count) return false;
  for (std::size_t index = 0; index < roster.identity_history.size(); ++index) {
    const auto &identity = roster.identity_history[index];
    if (index >= roster.identity_history_count) { if (!zero_identity(identity)) return false; continue; }
    if (zero_identity(identity)) return false;
    for (std::size_t previous = 0; previous < index; ++previous)
      if (roster.identity_history[previous] == identity) return false;
  }
  return true;
}
[[nodiscard]] bool same_roster(const checkpoint::ActorRosterImage &left,
                               const checkpoint::ActorRosterImage &right) noexcept {
  return left.content_generation == right.content_generation &&
         left.slots == right.slots && left.identity_history == right.identity_history &&
         left.identity_history_count == right.identity_history_count && left.active_count == right.active_count;
}
[[nodiscard]] bool same_combat(const checkpoint::CombatLedgerImage &left,
                               const checkpoint::CombatLedgerImage &right) noexcept {
  return left.events == right.events && left.event_count == right.event_count &&
         left.next_event_id == right.next_event_id;
}
[[nodiscard]] bool valid_combat(const checkpoint::CombatLedgerImage &ledger,
                                const checkpoint::ActorRosterImage &roster) noexcept {
  if (ledger.event_count > ledger.events.size() || ledger.next_event_id != ledger.event_count + 1U) return false;
  for (std::size_t index = 0; index < ledger.events.size(); ++index) {
    const auto &event = ledger.events[index];
    if (index >= ledger.event_count) { if (event != combat::CombatTrailEvent{}) return false; continue; }
    if (event.event_id != index + 1U || event.causation_id == 0U || event.predecessor_event_id >= event.event_id ||
        !roster_contains(roster, event.source) || !roster_contains(roster, event.target)) return false;
  }
  return true;
}
[[nodiscard]] bool valid_causal(const physics::CausalEventLedger &ledger) noexcept {
  if (ledger.count == 0U || ledger.count > ledger.events.size()) return false;
  for (std::size_t index = 0; index < ledger.events.size(); ++index) {
    const auto &event = ledger.events[index];
    if (index >= ledger.count) { if (event != physics::CausalEvent{}) return false; continue; }
    if (event.id != index + 1U || event.node_id == 0U || event.observation_tick == UINT64_MAX || event.predecessor_id >= event.id ||
        (index == 0U ? event.predecessor_id != 0U : event.predecessor_id == 0U)) return false;
  }
  return true;
}
[[nodiscard]] bool valid_anchor(const checkpoint::CanonicalBaseState &anchor,
                                const D4CompletionAttestation &completion) noexcept {
  return validate_d4_completion_attestation(anchor, completion) == D4CompletionValidationStatus::Valid &&
         valid_roster(anchor.d4.roster, anchor.configuration.content_compatibility_generation) &&
         valid_combat(anchor.d4.combat, anchor.d4.roster) && valid_causal(anchor.d4.causal) &&
         anchor.d4.encounter.content_head != 0U && anchor.d4.encounter.boss_id != 0U &&
         anchor.d4.encounter.objective_id == anchor.d4.completion.objective_id &&
         anchor.d4.encounter.objective_head == anchor.d4.completion.objective_head &&
         anchor.d4.encounter.boss_strike_count == anchor.d4.completion.boss_strike_count &&
         anchor.d4.encounter.objective_guard_count == anchor.d4.completion.objective_guard_count;
}
void derived_factions(const checkpoint::D4EncounterImage &encounter,
                      std::array<D5FactionContinuity, kD5ContinuityFactionCapacity> &output,
                      std::size_t &count) noexcept {
  const std::array<std::uint64_t, 4> ids{encounter.player_champion_id, encounter.ghost_id,
                                         encounter.enemy_champion_id, encounter.boss_id};
  count = 0U;
  for (const auto id : ids) {
    bool seen = false;
    for (std::size_t index = 0; index < count; ++index) seen = seen || output[index].content_id == id;
    if (!seen && id != 0U) output[count++] = {.content_id = id, .source_content_head = encounter.content_head};
  }
}
} // namespace

std::uint64_t compute_d5_continuity_digest(const D5ContinuityState &state) noexcept {
  Writer writer; writer.u64(kContinuityDomain); writer.u32(state.version);
  writer.u64(state.d4_anchor_digest); writer.u64(state.d4_canonical_hash); writer.u64(state.completion_attestation_digest); writer.u64(state.content_generation);
  writer.u64(state.roster.content_generation); writer.u64(state.roster.identity_history_count); writer.u64(state.roster.active_count);
  for (const auto &slot : state.roster.slots) { writer.u32(slot.generation); writer.boolean(slot.occupied); actor(writer, slot.actor); }
  for (const auto &identity : state.roster.identity_history) { writer.u64(identity.universe_generation); writer.u64(identity.spawn_serial); }
  for (const auto condition : state.actor_conditions) writer.u8(static_cast<std::uint8_t>(condition));
  combat(writer, state.combat); causal(writer, state.causal); writer.u64(state.causal_predecessor_head);
  writer.u64(state.boss_aftermath.boss_content_id); writer.u64(state.boss_aftermath.objective_id); writer.u64(state.boss_aftermath.objective_head);
  writer.u64(state.boss_aftermath.completion_facts_digest); writer.u64(state.boss_aftermath.completion_tick);
  writer.u32(state.boss_aftermath.objective_guard_count); writer.u32(state.boss_aftermath.boss_strike_count); writer.boolean(state.boss_aftermath.aftermath_choice_recorded);
  writer.u64(state.faction_count);
  for (const auto &faction : state.factions) { writer.u64(faction.content_id); writer.u64(faction.source_content_head); writer.u8(static_cast<std::uint8_t>(faction.relation)); }
  writer.boolean(state.climate_predecessor.active); writer.u64(state.climate_predecessor.manifest_digest);
  writer.u64(state.climate_predecessor.predecessor_digest); writer.u64(state.climate_predecessor.source_generation); writer.u64(state.climate_predecessor.source_event_count);
  return writer.finish();
}

D5ContinuityStatus validate_d5_continuity_state(const checkpoint::CanonicalBaseState &anchor,
                                                 const D4CompletionAttestation &completion,
                                                 const D5ContinuityState &state) noexcept {
  if (!valid_anchor(anchor, completion)) return D5ContinuityStatus::InvalidAnchor;
  if (state.version != kD5ContinuityVersion || state.d4_anchor_digest != anchor.state_digest ||
      state.d4_canonical_hash != anchor.canonical_hash || state.completion_attestation_digest != completion.attestation_digest ||
      state.content_generation != anchor.d4.roster.content_generation || !same_roster(state.roster, anchor.d4.roster)) return D5ContinuityStatus::InvalidState;
  for (std::size_t index = 0; index < state.actor_conditions.size(); ++index) {
    const auto expected = !anchor.d4.roster.slots[index].occupied ? D5ContinuityActorCondition::Dormant :
        (anchor.d4.roster.slots[index].actor.defeated ? D5ContinuityActorCondition::Defeated : D5ContinuityActorCondition::Active);
    if (state.actor_conditions[index] != expected) return D5ContinuityStatus::InvalidState;
  }
  if (!same_combat(state.combat, anchor.d4.combat)) return D5ContinuityStatus::InvalidCombat;
  if (state.causal != anchor.d4.causal || state.causal_predecessor_head != anchor.d4.causal.events[anchor.d4.causal.count - 1U].id) return D5ContinuityStatus::InvalidCausality;
  const D5BossAftermath expected_aftermath{.boss_content_id = anchor.d4.encounter.boss_id,
      .objective_id = anchor.d4.completion.objective_id, .objective_head = anchor.d4.completion.objective_head,
      .completion_facts_digest = anchor.d4.completion.facts_digest, .completion_tick = anchor.d4.completion.committed_tick,
      .objective_guard_count = anchor.d4.completion.objective_guard_count, .boss_strike_count = anchor.d4.completion.boss_strike_count};
  if (state.boss_aftermath != expected_aftermath) return D5ContinuityStatus::InvalidEncounter;
  std::array<D5FactionContinuity, kD5ContinuityFactionCapacity> factions{}; std::size_t count = 0U;
  derived_factions(anchor.d4.encounter, factions, count);
  if (state.faction_count != count || state.factions != factions) return D5ContinuityStatus::InvalidEncounter;
  const D5ClimatePredecessor expected_climate{.manifest_digest = anchor.environment.climate_manifest_digest,
      .predecessor_digest = anchor.d4.climate.output_digest, .source_generation = anchor.d4.climate.generation,
      .source_event_count = anchor.d4.climate.event_count};
  if (state.climate_predecessor != expected_climate || state.continuity_digest == 0U ||
      state.continuity_digest != compute_d5_continuity_digest(state)) return D5ContinuityStatus::InvalidState;
  return D5ContinuityStatus::Derived;
}

D5ContinuityStatus derive_d5_continuity(const checkpoint::CanonicalBaseState &anchor,
                                         const D4CompletionAttestation &completion,
                                         D5ContinuityState &output) noexcept {
  if (!valid_anchor(anchor, completion)) return D5ContinuityStatus::InvalidAnchor;
  D5ContinuityState candidate{};
  candidate.d4_anchor_digest = anchor.state_digest; candidate.d4_canonical_hash = anchor.canonical_hash;
  candidate.completion_attestation_digest = completion.attestation_digest; candidate.content_generation = anchor.d4.roster.content_generation;
  candidate.roster = anchor.d4.roster; candidate.combat = anchor.d4.combat; candidate.causal = anchor.d4.causal;
  candidate.causal_predecessor_head = anchor.d4.causal.events[anchor.d4.causal.count - 1U].id;
  for (std::size_t index = 0; index < candidate.actor_conditions.size(); ++index)
    candidate.actor_conditions[index] = !anchor.d4.roster.slots[index].occupied ? D5ContinuityActorCondition::Dormant :
        (anchor.d4.roster.slots[index].actor.defeated ? D5ContinuityActorCondition::Defeated : D5ContinuityActorCondition::Active);
  candidate.boss_aftermath = {.boss_content_id = anchor.d4.encounter.boss_id,
      .objective_id = anchor.d4.completion.objective_id, .objective_head = anchor.d4.completion.objective_head,
      .completion_facts_digest = anchor.d4.completion.facts_digest, .completion_tick = anchor.d4.completion.committed_tick,
      .objective_guard_count = anchor.d4.completion.objective_guard_count, .boss_strike_count = anchor.d4.completion.boss_strike_count};
  derived_factions(anchor.d4.encounter, candidate.factions, candidate.faction_count);
  candidate.climate_predecessor = {.manifest_digest = anchor.environment.climate_manifest_digest,
      .predecessor_digest = anchor.d4.climate.output_digest, .source_generation = anchor.d4.climate.generation,
      .source_event_count = anchor.d4.climate.event_count};
  candidate.continuity_digest = compute_d5_continuity_digest(candidate);
  if (candidate.continuity_digest == 0U || validate_d5_continuity_state(anchor, completion, candidate) != D5ContinuityStatus::Derived)
    return D5ContinuityStatus::InvalidState;
  output = candidate;
  return D5ContinuityStatus::Derived;
}

} // namespace latticewake::sim::progression
