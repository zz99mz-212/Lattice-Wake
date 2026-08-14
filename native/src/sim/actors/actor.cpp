#include "sim/actors/actor.hpp"

#include <limits>

namespace latticewake::sim::actors {
namespace {

[[nodiscard]] bool valid_pool(const ResourcePool& pool) noexcept {
  return pool.maximum.milli_units >= kMinimumResourceMilliUnits &&
         pool.current.milli_units >= kMinimumResourceMilliUnits &&
         pool.current.milli_units <= pool.maximum.milli_units;
}

[[nodiscard]] bool valid_team(Team team) noexcept {
  return team == Team::Neutral || team == Team::Player || team == Team::Allied ||
         team == Team::Hostile;
}

[[nodiscard]] bool valid_archetype(ArchetypeClass archetype) noexcept {
  return archetype == ArchetypeClass::Player || archetype == ArchetypeClass::Ghost ||
         archetype == ArchetypeClass::Champion || archetype == ArchetypeClass::Boss;
}

}  // namespace

ActorRoster::ActorRoster(std::uint64_t content_generation) noexcept
    : content_generation_(content_generation) {}

bool ActorRoster::valid_definition(const ActorDefinition& definition) noexcept {
  return definition.content_generation != 0 && definition.identity.universe_generation != 0 &&
         definition.identity.spawn_serial != 0 && definition.archetype.stable_id != 0 &&
         definition.archetype.generation != 0 &&
         valid_archetype(definition.archetype.classification) && valid_team(definition.team) &&
         valid_pool(definition.resources.vitality) && valid_pool(definition.resources.stability) &&
         valid_pool(definition.resources.lattice_energy) && valid_pool(definition.resources.supplies);
}

ActorAdmission ActorRoster::try_create(const ActorDefinition& definition, ActorId& created) noexcept {
  if (!valid_definition(definition)) return ActorAdmission::InvalidDefinition;
  if (definition.content_generation != content_generation_) {
    return ActorAdmission::IncompatibleContentGeneration;
  }
  if (has_seen_identity(definition.identity)) return ActorAdmission::DuplicateStableIdentity;
  if (identity_history_count_ == identity_history_.size()) return ActorAdmission::IdentityHistoryExhausted;
  for (std::size_t index = 0; index < slots_.size(); ++index) {
    Slot& slot = slots_[index];
    if (slot.occupied) continue;
    slot.occupied = true;
    slot.actor = ActorView{.id = ActorId{.slot = static_cast<std::uint32_t>(index),
                                         .generation = slot.generation},
                           .identity = definition.identity,
                           .content_generation = definition.content_generation,
                           .archetype = definition.archetype,
                           .team = definition.team,
                           .resources = definition.resources};
    slot.actor.defeated =
        slot.actor.resources.vitality.current.milli_units == 0;
    created = slot.actor.id;
    identity_history_[identity_history_count_++] = definition.identity;
    ++size_;
    return ActorAdmission::None;
  }
  return ActorAdmission::CapacityExhausted;
}

ActorAdmission ActorRoster::try_retire(ActorId actor) noexcept {
  Slot* slot = find_slot(actor);
  if (slot == nullptr) return ActorAdmission::InvalidActorId;
  if (slot->generation == std::numeric_limits<std::uint32_t>::max()) {
    return ActorAdmission::GenerationExhausted;
  }
  slot->occupied = false;
  slot->actor = {};
  ++slot->generation;
  --size_;
  return ActorAdmission::None;
}

ActorAdmission ActorRoster::try_add_inventory(ActorId actor, InventoryEntry entry) noexcept {
  Slot* slot = find_slot(actor);
  if (slot == nullptr) return ActorAdmission::InvalidActorId;
  if (entry.item_id == 0 || entry.content_generation != content_generation_) {
    return ActorAdmission::InvalidInventoryItem;
  }
  for (std::size_t index = 0; index < slot->actor.inventory_count; ++index) {
    if (slot->actor.inventory[index].item_id == entry.item_id) {
      return ActorAdmission::DuplicateInventoryItem;
    }
  }
  if (slot->actor.inventory_count == slot->actor.inventory.size()) {
    return ActorAdmission::InventoryCapacityExhausted;
  }
  slot->actor.inventory[slot->actor.inventory_count++] = entry;
  return ActorAdmission::None;
}

bool ActorRoster::contains(ActorId actor) const noexcept { return find_slot(actor) != nullptr; }

bool ActorRoster::try_view(ActorId actor, ActorView& view) const noexcept {
  const Slot* slot = find_slot(actor);
  if (slot == nullptr) return false;
  view = slot->actor;
  return true;
}

bool ActorRoster::try_slot_view(std::size_t slot,
                                ActorSlotView& view) const noexcept {
  if (slot >= slots_.size()) return false;
  const Slot& source = slots_[slot];
  view = {.generation = source.generation,
          .occupied = source.occupied,
          .actor = source.actor};
  return true;
}

bool ActorRoster::try_identity_history(
    std::size_t index, StableActorIdentity& identity) const noexcept {
  if (index >= identity_history_count_) return false;
  identity = identity_history_[index];
  return true;
}

ActorRoster::Slot* ActorRoster::find_slot(ActorId actor) noexcept {
  if (actor.generation == 0 || actor.slot >= slots_.size()) return nullptr;
  Slot& slot = slots_[actor.slot];
  return slot.occupied && slot.generation == actor.generation ? &slot : nullptr;
}

const ActorRoster::Slot* ActorRoster::find_slot(ActorId actor) const noexcept {
  if (actor.generation == 0 || actor.slot >= slots_.size()) return nullptr;
  const Slot& slot = slots_[actor.slot];
  return slot.occupied && slot.generation == actor.generation ? &slot : nullptr;
}

bool ActorRoster::has_seen_identity(StableActorIdentity identity) const noexcept {
  for (std::size_t index = 0; index < identity_history_count_; ++index) {
    if (identity_history_[index] == identity) return true;
  }
  return false;
}

bool ActorRoster::combat_apply_damage(ActorId target, FixedResource vitality_loss,
                                      FixedResource stability_loss) noexcept {
  Slot* slot = find_slot(target);
  if (slot == nullptr || vitality_loss.milli_units < 0 || stability_loss.milli_units < 0 ||
      slot->actor.defeated) {
    return false;
  }
  const auto reduce = [](ResourcePool& pool, std::int32_t loss) noexcept {
    pool.current.milli_units = loss >= pool.current.milli_units ? 0 : pool.current.milli_units - loss;
  };
  reduce(slot->actor.resources.vitality, vitality_loss.milli_units);
  reduce(slot->actor.resources.stability, stability_loss.milli_units);
  slot->actor.defeated = slot->actor.resources.vitality.current.milli_units == 0;
  return true;
}

bool ActorRoster::combat_apply_healing(ActorId target, FixedResource vitality_gain) noexcept {
  Slot* slot = find_slot(target);
  if (slot == nullptr || vitality_gain.milli_units <= 0 || slot->actor.defeated) return false;
  const std::int64_t healed = static_cast<std::int64_t>(slot->actor.resources.vitality.current.milli_units) +
                               vitality_gain.milli_units;
  const std::int64_t maximum = slot->actor.resources.vitality.maximum.milli_units;
  slot->actor.resources.vitality.current.milli_units =
      static_cast<std::int32_t>(healed > maximum ? maximum : healed);
  return true;
}

bool ActorRoster::combat_has_status(ActorId target, StatusKind kind) const noexcept {
  const Slot* slot = find_slot(target);
  if (slot == nullptr) return false;
  for (std::size_t index = 0; index < slot->actor.status_count; ++index) {
    if (slot->actor.statuses[index].kind == kind) return true;
  }
  return false;
}

bool ActorRoster::combat_has_status(ActorId target, StatusKind kind, StatusTimeBasis basis) const noexcept {
  const Slot* slot = find_slot(target);
  if (slot == nullptr) return false;
  for (std::size_t index = 0; index < slot->actor.status_count; ++index) {
    const StatusEffect& status = slot->actor.statuses[index];
    if (status.kind == kind && status.time_basis == basis) return true;
  }
  return false;
}

bool ActorRoster::combat_can_add_status(ActorId target) const noexcept {
  const Slot* slot = find_slot(target);
  return slot != nullptr && slot->actor.status_count < slot->actor.statuses.size();
}

bool ActorRoster::combat_add_status(ActorId target, StatusEffect status) noexcept {
  Slot* slot = find_slot(target);
  if (slot == nullptr || status.intensity.milli_units <= 0 || status.remaining_ticks == 0 ||
      (status.time_basis != StatusTimeBasis::ProperTime && status.time_basis != StatusTimeBasis::UniverseTime) ||
      combat_has_status(target, status.kind, status.time_basis) ||
      !combat_can_add_status(target)) {
    return false;
  }
  slot->actor.statuses[slot->actor.status_count++] = status;
  return true;
}

bool ActorRoster::combat_advance_time(ActorId target, StatusTimeBasis basis, std::uint32_t ticks,
                                             StatusEffect& advanced) noexcept {
  Slot* slot = find_slot(target);
  if (slot == nullptr || ticks == 0) return false;
  for (std::size_t index = 0; index < slot->actor.status_count; ++index) {
    StatusEffect& status = slot->actor.statuses[index];
    if (status.kind != StatusKind::Bleeding || status.time_basis != basis) continue;
    advanced = status;
    if (ticks >= status.remaining_ticks) {
      for (std::size_t move = index + 1; move < slot->actor.status_count; ++move) {
        slot->actor.statuses[move - 1] = slot->actor.statuses[move];
      }
      --slot->actor.status_count;
      slot->actor.statuses[slot->actor.status_count] = {};
      advanced.remaining_ticks = 0;
    } else {
      status.remaining_ticks -= ticks;
      advanced.remaining_ticks = status.remaining_ticks;
    }
    return true;
  }
  return false;
}

}  // namespace latticewake::sim::actors
