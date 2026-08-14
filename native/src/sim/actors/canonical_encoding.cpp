#include "sim/actors/canonical_encoding.hpp"

namespace latticewake::sim::actors {
namespace {

template <std::size_t Capacity>
class Writer final {
 public:
  [[nodiscard]] bool u8(std::uint8_t value) noexcept {
    if (size_ == bytes_.size()) return false;
    bytes_[size_++] = static_cast<std::byte>(value);
    return true;
  }
  [[nodiscard]] bool u32(std::uint32_t value) noexcept {
    return u8(static_cast<std::uint8_t>(value >> 24U)) && u8(static_cast<std::uint8_t>(value >> 16U)) &&
           u8(static_cast<std::uint8_t>(value >> 8U)) && u8(static_cast<std::uint8_t>(value));
  }
  [[nodiscard]] bool u64(std::uint64_t value) noexcept {
    return u32(static_cast<std::uint32_t>(value >> 32U)) && u32(static_cast<std::uint32_t>(value));
  }
  [[nodiscard]] bool resource(FixedResource value) noexcept {
    return u32(static_cast<std::uint32_t>(value.milli_units));
  }
  [[nodiscard]] bool pool(const ResourcePool& value) noexcept {
    return resource(value.current) && resource(value.maximum);
  }
  template <typename Output>
  void finish(Output& output) noexcept {
    output.bytes = bytes_;
    output.size = size_;
  }

 private:
  std::array<std::byte, Capacity> bytes_{};
  std::size_t size_ = 0;
};

[[nodiscard]] bool valid_basis(StatusTimeBasis basis) noexcept {
  return basis == StatusTimeBasis::ProperTime || basis == StatusTimeBasis::UniverseTime;
}

class IdentitySet final {
 public:
  [[nodiscard]] bool insert(StableActorIdentity identity) noexcept {
    std::size_t slot = hash(identity) % entries_.size();
    for (std::size_t probe = 0; probe < entries_.size(); ++probe) {
      if (!occupied_[slot]) {
        occupied_[slot] = true;
        entries_[slot] = identity;
        return true;
      }
      if (entries_[slot] == identity) return false;
      slot = (slot + 1U) % entries_.size();
    }
    return false;
  }

  [[nodiscard]] bool contains(StableActorIdentity identity) const noexcept {
    std::size_t slot = hash(identity) % entries_.size();
    for (std::size_t probe = 0; probe < entries_.size(); ++probe) {
      if (!occupied_[slot]) return false;
      if (entries_[slot] == identity) return true;
      slot = (slot + 1U) % entries_.size();
    }
    return false;
  }

 private:
  [[nodiscard]] static std::size_t hash(
      StableActorIdentity identity) noexcept {
    std::uint64_t value = identity.universe_generation;
    value ^= identity.spawn_serial + UINT64_C(0x9e3779b97f4a7c15) +
             (value << 6U) + (value >> 2U);
    value ^= value >> 30U;
    return static_cast<std::size_t>(value);
  }

  std::array<StableActorIdentity,
             2U * kMaximumActorIdentityHistory> entries_{};
  std::array<bool, 2U * kMaximumActorIdentityHistory> occupied_{};
};

[[nodiscard]] bool valid_view(const ActorView& view) noexcept {
  if (view.id.generation == 0 || view.identity.universe_generation == 0 ||
      view.identity.spawn_serial == 0 || view.inventory_count > view.inventory.size() ||
      view.status_count > view.statuses.size()) {
    return false;
  }
  const auto valid_pool = [](const ResourcePool& pool) noexcept {
    return pool.maximum.milli_units >= kMinimumResourceMilliUnits &&
           pool.current.milli_units >= kMinimumResourceMilliUnits &&
           pool.current.milli_units <= pool.maximum.milli_units;
  };
  const auto valid_class = [](ArchetypeClass value) noexcept {
    return value == ArchetypeClass::Player || value == ArchetypeClass::Ghost ||
           value == ArchetypeClass::Champion || value == ArchetypeClass::Boss;
  };
  const auto valid_team = [](Team value) noexcept {
    return value == Team::Neutral || value == Team::Player ||
           value == Team::Allied || value == Team::Hostile;
  };
  if (view.content_generation == 0 || view.archetype.stable_id == 0 ||
      view.archetype.generation == 0 ||
      !valid_class(view.archetype.classification) || !valid_team(view.team) ||
      !valid_pool(view.resources.vitality) ||
      !valid_pool(view.resources.stability) ||
      !valid_pool(view.resources.lattice_energy) ||
      !valid_pool(view.resources.supplies) ||
      view.defeated !=
          (view.resources.vitality.current.milli_units == 0)) {
    return false;
  }
  for (std::size_t index = 0; index < view.inventory_count; ++index) {
    if (view.inventory[index].item_id == 0 ||
        view.inventory[index].content_generation != view.content_generation) {
      return false;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      if (view.inventory[prior].item_id == view.inventory[index].item_id) {
        return false;
      }
    }
  }
  for (std::size_t index = view.inventory_count;
       index < view.inventory.size(); ++index) {
    if (view.inventory[index] != InventoryEntry{}) return false;
  }
  for (std::size_t index = 0; index < view.status_count; ++index) {
    const StatusEffect& status = view.statuses[index];
    if (status.kind != StatusKind::Bleeding || !valid_basis(status.time_basis) ||
        status.intensity.milli_units <= 0 || status.remaining_ticks == 0) return false;
    for (std::size_t prior = 0; prior < index; ++prior) {
      if (view.statuses[prior].kind == status.kind &&
          view.statuses[prior].time_basis == status.time_basis) return false;
    }
  }
  for (std::size_t index = view.status_count; index < view.statuses.size(); ++index) {
    if (view.statuses[index] != StatusEffect{}) return false;
  }
  return true;
}

}  // namespace

bool try_encode_actor_view(const ActorView& view, ActorCanonicalBytes& encoded) noexcept {
  if (!valid_view(view)) return false;
  Writer<kMaximumActorCanonicalBytes> writer;
  bool complete = writer.u32(kActorCanonicalEncodingVersion) && writer.u32(view.id.slot) &&
                  writer.u32(view.id.generation) && writer.u64(view.identity.universe_generation) &&
                  writer.u64(view.identity.spawn_serial) && writer.u64(view.content_generation) &&
                  writer.u8(static_cast<std::uint8_t>(view.archetype.classification)) &&
                  writer.u32(view.archetype.stable_id) && writer.u64(view.archetype.generation) &&
                  writer.u8(static_cast<std::uint8_t>(view.team)) && writer.pool(view.resources.vitality) &&
                  writer.pool(view.resources.stability) && writer.pool(view.resources.lattice_energy) &&
                  writer.pool(view.resources.supplies) && writer.u32(static_cast<std::uint32_t>(view.inventory_count));
  for (std::size_t index = 0; complete && index < view.inventory_count; ++index) {
    complete = writer.u32(view.inventory[index].item_id) && writer.u64(view.inventory[index].content_generation);
  }
  complete = complete && writer.u32(static_cast<std::uint32_t>(view.status_count));
  for (std::size_t index = 0; complete && index < view.status_count; ++index) {
    const StatusEffect& status = view.statuses[index];
    complete = writer.u8(static_cast<std::uint8_t>(status.kind)) &&
               writer.u8(static_cast<std::uint8_t>(status.time_basis)) && writer.resource(status.intensity) &&
               writer.u32(status.remaining_ticks);
  }
  complete = complete && writer.u8(view.defeated ? 1U : 0U);
  if (!complete) return false;
  writer.finish(encoded);
  return true;
}

bool try_encode_actor_roster(const ActorRoster& roster,
                             ActorRosterCanonicalBytes& encoded) noexcept {
  if (roster.content_generation() == 0 ||
      roster.identity_history_count() > kMaximumActorIdentityHistory ||
      roster.size() > kMaximumActors) {
    return false;
  }
  Writer<kMaximumActorRosterCanonicalBytes> writer;
  bool complete = writer.u32(kActorRosterCanonicalEncodingVersion) &&
                  writer.u64(roster.content_generation()) &&
                  writer.u32(static_cast<std::uint32_t>(kMaximumActors)) &&
                  writer.u32(static_cast<std::uint32_t>(roster.size())) &&
                  writer.u32(static_cast<std::uint32_t>(
                      roster.identity_history_count()));

  std::array<StableActorIdentity, kMaximumActorIdentityHistory> history{};
  IdentitySet history_set;
  for (std::size_t index = 0;
       complete && index < roster.identity_history_count(); ++index) {
    complete = roster.try_identity_history(index, history[index]) &&
               history[index].universe_generation != 0 &&
               history[index].spawn_serial != 0 &&
               history_set.insert(history[index]);
    complete = complete && writer.u64(history[index].universe_generation) &&
               writer.u64(history[index].spawn_serial);
  }

  std::size_t occupied = 0;
  IdentitySet live_set;
  for (std::size_t index = 0; complete && index < kMaximumActors; ++index) {
    ActorSlotView slot;
    complete = roster.try_slot_view(index, slot) && slot.generation != 0 &&
               writer.u32(slot.generation) && writer.u8(slot.occupied ? 1U : 0U);
    if (!complete || !slot.occupied) continue;
    ++occupied;
    if (slot.actor.id.slot != index ||
        slot.actor.id.generation != slot.generation ||
        slot.actor.content_generation != roster.content_generation()) {
      return false;
    }
    ActorCanonicalBytes actor_bytes;
    if (!history_set.contains(slot.actor.identity) ||
        !live_set.insert(slot.actor.identity) ||
        !try_encode_actor_view(slot.actor, actor_bytes)) {
      return false;
    }
    complete = writer.u32(static_cast<std::uint32_t>(actor_bytes.size));
    for (std::size_t byte = 0; complete && byte < actor_bytes.size; ++byte) {
      complete = writer.u8(std::to_integer<std::uint8_t>(actor_bytes.bytes[byte]));
    }
  }
  if (!complete || occupied != roster.size()) return false;
  writer.finish(encoded);
  return true;
}

}  // namespace latticewake::sim::actors
