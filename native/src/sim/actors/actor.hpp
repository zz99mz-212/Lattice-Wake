#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace latticewake::sim::combat {
class CombatResolver;
}

namespace latticewake::sim {
class Simulation;
}

namespace latticewake::sim::actors {

// This source-local C++ contract is intentionally not a C ABI or a save wire
// format.  Consumers receive value snapshots; canonical mutation remains in
// the simulation/combat admission path.
constexpr std::size_t kMaximumActors = 16;
constexpr std::size_t kMaximumActorIdentityHistory = 32;
constexpr std::size_t kMaximumInventoryEntries = 4;
constexpr std::size_t kMaximumStatuses = 8;
constexpr std::int32_t kMinimumResourceMilliUnits = 0;

struct ActorId {
  std::uint32_t slot = 0;
  std::uint32_t generation = 0;

  [[nodiscard]] constexpr bool operator==(const ActorId&) const noexcept = default;
};

constexpr ActorId kInvalidActorId{};

// An actor's intended identity is a content-independent grammar, rather than
// a display name or archetype ID.  A universe generation plus spawn serial is
// unique for the resident roster lifetime and can be encoded deterministically.
struct StableActorIdentity {
  std::uint64_t universe_generation = 0;
  std::uint64_t spawn_serial = 0;

  [[nodiscard]] constexpr bool operator==(const StableActorIdentity&) const noexcept = default;
};

enum class Team : std::uint8_t {
  Neutral = 0,
  Player = 1,
  Allied = 2,
  Hostile = 3,
};

// Values classify a definition; they are not a content catalog.  Catalog
// ownership will supply stable IDs and generation-pinned definitions later.
enum class ArchetypeClass : std::uint8_t {
  Player = 1,
  Ghost = 2,
  Champion = 3,
  Boss = 4,
};

struct ArchetypeIdentity {
  ArchetypeClass classification = ArchetypeClass::Player;
  std::uint32_t stable_id = 0;
  std::uint64_t generation = 0;

  [[nodiscard]] constexpr bool operator==(const ArchetypeIdentity&) const noexcept = default;
};

// Integer milli-units are the fixed-point scalar used by this initial actor
// contract.  The public API rejects negative values and checked combat code
// never performs arithmetic in this narrow type without a wider intermediate.
struct FixedResource {
  std::int32_t milli_units = 0;

  [[nodiscard]] constexpr bool operator==(const FixedResource&) const noexcept = default;
};

struct ResourcePool {
  FixedResource current{};
  FixedResource maximum{};

  [[nodiscard]] constexpr bool operator==(const ResourcePool&) const noexcept = default;
};

struct ActorResources {
  ResourcePool vitality{};
  ResourcePool stability{};
  ResourcePool lattice_energy{};
  ResourcePool supplies{};

  [[nodiscard]] constexpr bool operator==(const ActorResources&) const noexcept = default;
};

struct InventoryEntry {
  std::uint32_t item_id = 0;
  std::uint64_t content_generation = 0;

  [[nodiscard]] constexpr bool operator==(const InventoryEntry&) const noexcept = default;
};

enum class StatusKind : std::uint8_t {
  Bleeding = 1,
};

enum class StatusTimeBasis : std::uint8_t {
  ProperTime = 1,
  UniverseTime = 2,
};

struct StatusEffect {
  StatusKind kind = StatusKind::Bleeding;
  StatusTimeBasis time_basis = StatusTimeBasis::ProperTime;
  FixedResource intensity{};
  std::uint32_t remaining_ticks = 0;

  [[nodiscard]] constexpr bool operator==(const StatusEffect&) const noexcept = default;
};

struct ActorDefinition {
  std::uint64_t content_generation = 0;
  StableActorIdentity identity{};
  ArchetypeIdentity archetype{};
  Team team = Team::Neutral;
  ActorResources resources{};
};

struct ActorView {
  ActorId id{};
  StableActorIdentity identity{};
  std::uint64_t content_generation = 0;
  ArchetypeIdentity archetype{};
  Team team = Team::Neutral;
  ActorResources resources{};
  std::array<InventoryEntry, kMaximumInventoryEntries> inventory{};
  std::size_t inventory_count = 0;
  std::array<StatusEffect, kMaximumStatuses> statuses{};
  std::size_t status_count = 0;
  bool defeated = false;

  [[nodiscard]] constexpr bool operator==(const ActorView&) const noexcept = default;
};

struct ActorSlotView {
  std::uint32_t generation = 1;
  bool occupied = false;
  ActorView actor{};
};

enum class ActorAdmission : std::uint8_t {
  None = 0,
  InvalidDefinition,
  IncompatibleContentGeneration,
  DuplicateStableIdentity,
  IdentityHistoryExhausted,
  CapacityExhausted,
  InvalidActorId,
  InventoryCapacityExhausted,
  DuplicateInventoryItem,
  InvalidInventoryItem,
  GenerationExhausted,
};

class ActorRoster final {
 public:
  explicit ActorRoster(std::uint64_t content_generation) noexcept;

  [[nodiscard]] ActorAdmission try_create(const ActorDefinition& definition,
                                          ActorId& created) noexcept;
  [[nodiscard]] ActorAdmission try_retire(ActorId actor) noexcept;
  [[nodiscard]] ActorAdmission try_add_inventory(ActorId actor,
                                                 InventoryEntry entry) noexcept;
  [[nodiscard]] bool contains(ActorId actor) const noexcept;
  [[nodiscard]] bool try_view(ActorId actor, ActorView& view) const noexcept;
  [[nodiscard]] bool try_slot_view(std::size_t slot,
                                   ActorSlotView& view) const noexcept;
  [[nodiscard]] bool try_identity_history(
      std::size_t index, StableActorIdentity& identity) const noexcept;
  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] std::size_t identity_history_count() const noexcept {
    return identity_history_count_;
  }
  [[nodiscard]] std::uint64_t content_generation() const noexcept {
    return content_generation_;
  }

 private:
  struct Slot {
    std::uint32_t generation = 1;
    bool occupied = false;
    ActorView actor{};
  };

  [[nodiscard]] Slot* find_slot(ActorId actor) noexcept;
  [[nodiscard]] const Slot* find_slot(ActorId actor) const noexcept;
  [[nodiscard]] static bool valid_definition(const ActorDefinition& definition) noexcept;
  [[nodiscard]] bool has_seen_identity(StableActorIdentity identity) const noexcept;

  // Combat is the sole authority that may alter vitality, stability, defeat,
  // or status state.  Presentation and other consumers only receive views.
  friend class latticewake::sim::combat::CombatResolver;
  friend class ::latticewake::sim::Simulation;
  [[nodiscard]] bool combat_apply_damage(ActorId target, FixedResource vitality_loss,
                                         FixedResource stability_loss) noexcept;
  [[nodiscard]] bool combat_apply_healing(ActorId target, FixedResource vitality_gain) noexcept;
  [[nodiscard]] bool combat_has_status(ActorId target, StatusKind kind) const noexcept;
  [[nodiscard]] bool combat_has_status(ActorId target, StatusKind kind,
                                       StatusTimeBasis basis) const noexcept;
  [[nodiscard]] bool combat_can_add_status(ActorId target) const noexcept;
  [[nodiscard]] bool combat_add_status(ActorId target, StatusEffect status) noexcept;
  [[nodiscard]] bool combat_advance_time(ActorId target, StatusTimeBasis basis,
                                         std::uint32_t ticks,
                                                StatusEffect& advanced) noexcept;

  std::uint64_t content_generation_ = 0;
  std::array<Slot, kMaximumActors> slots_{};
  std::array<StableActorIdentity, kMaximumActorIdentityHistory> identity_history_{};
  std::size_t identity_history_count_ = 0;
  std::size_t size_ = 0;
};

}  // namespace latticewake::sim::actors
