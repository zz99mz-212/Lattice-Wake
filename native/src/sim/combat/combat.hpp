#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sim/actors/actor.hpp"

namespace latticewake::sim {
class Simulation;
}

namespace latticewake::sim::combat {

constexpr std::size_t kMaximumTrailEvents = 32;
constexpr std::uint16_t kMaximumMitigationPermille = 1000;
constexpr std::uint64_t kNoPredecessorEvent = 0;

namespace detail {
// Kept narrow for focused overflow tests.  Production event allocation goes
// through CombatResolver and never exposes mutable ledger storage.
[[nodiscard]] bool try_reserve_event_ids(std::uint64_t first, std::size_t count,
                                         std::uint64_t& next) noexcept;
}

enum class DamageType : std::uint8_t {
  Contact = 1,
  Spectral = 2,
  SeamStress = 3,
};

enum class CombatTimeBasis : std::uint8_t {
  ProperTime = 1,
  UniverseTime = 2,
};

enum class TrailEventKind : std::uint8_t {
  Damage = 1,
  BleedingStarted = 2,
  BleedingAdvanced = 3,
  Healing = 4,
};

struct BleedingAdmission {
  actors::FixedResource intensity{};
  std::uint32_t duration_ticks = 0;
  CombatTimeBasis time_basis = CombatTimeBasis::ProperTime;
};

struct DamageRequest {
  // Causation IDs are admitted once and make replay inputs duplicate-safe;
  // generated trail-event IDs are allocated in canonical resolution order.
  std::uint64_t causation_id = 0;
  std::uint64_t predecessor_event_id = kNoPredecessorEvent;
  actors::ActorId source{};
  actors::ActorId target{};
  DamageType type = DamageType::Contact;
  CombatTimeBasis time_basis = CombatTimeBasis::ProperTime;
  actors::FixedResource vitality_damage{};
  actors::FixedResource stability_damage{};
  std::uint16_t mitigation_permille = 0;
  BleedingAdmission bleeding{};
};

struct HealingRequest {
  std::uint64_t causation_id = 0;
  std::uint64_t predecessor_event_id = kNoPredecessorEvent;
  actors::ActorId source{};
  actors::ActorId target{};
  CombatTimeBasis time_basis = CombatTimeBasis::ProperTime;
  actors::FixedResource vitality_healing{};
};

struct TimeAdvanceRequest {
  std::uint64_t causation_id = 0;
  std::uint64_t predecessor_event_id = kNoPredecessorEvent;
  actors::ActorId target{};
  CombatTimeBasis time_basis = CombatTimeBasis::ProperTime;
  std::uint32_t elapsed_ticks = 0;
};

struct CombatTrailEvent {
  std::uint64_t event_id = 0;
  std::uint64_t causation_id = 0;
  std::uint64_t predecessor_event_id = kNoPredecessorEvent;
  TrailEventKind kind = TrailEventKind::Damage;
  actors::ActorId source{};
  actors::ActorId target{};
  DamageType damage_type = DamageType::Contact;
  CombatTimeBasis time_basis = CombatTimeBasis::ProperTime;
  actors::FixedResource vitality_effect{};
  actors::FixedResource stability_effect{};
  actors::FixedResource bleeding_intensity{};
  std::uint32_t remaining_ticks = 0;
  bool target_defeated = false;

  [[nodiscard]] constexpr bool operator==(const CombatTrailEvent&) const noexcept = default;
};

class CombatLedger final {
 public:
  [[nodiscard]] std::size_t event_count() const noexcept { return count_; }
  [[nodiscard]] std::uint64_t next_event_id() const noexcept { return next_event_id_; }
  [[nodiscard]] bool try_event(std::size_t index, CombatTrailEvent& event) const noexcept;

 private:
  friend class CombatResolver;
  friend class ::latticewake::sim::Simulation;
  std::array<CombatTrailEvent, kMaximumTrailEvents> events_{};
  std::size_t count_ = 0;
  std::uint64_t next_event_id_ = 1;
};

enum class CombatRejection : std::uint8_t {
  None = 0,
  InvalidCausationId,
  DuplicateCausationId,
  InvalidPredecessor,
  InvalidActor,
  SameSourceAndTarget,
  InvalidDamageType,
  InvalidTimeBasis,
  InvalidAmount,
  InvalidMitigation,
  InvalidBleeding,
  DuplicateStatus,
  StatusCapacityExhausted,
  TrailCapacityExhausted,
  TargetDefeated,
  NoBleedingStatus,
};

struct CombatReceipt {
  bool committed = false;
  CombatRejection rejection = CombatRejection::None;
  std::uint64_t primary_event_id = 0;
  std::uint64_t secondary_event_id = 0;
};

class CombatResolver final {
 public:
  // Requests are resolved atomically: every rejected request leaves both the
  // actor roster and the trail ledger byte-for-byte unchanged.
  [[nodiscard]] CombatReceipt apply_damage(actors::ActorRoster& roster,
                                           CombatLedger& ledger,
                                           const DamageRequest& request) noexcept;
  [[nodiscard]] CombatReceipt apply_healing(actors::ActorRoster& roster,
                                            CombatLedger& ledger,
                                            const HealingRequest& request) noexcept;
  [[nodiscard]] CombatReceipt advance_time(actors::ActorRoster& roster,
                                           CombatLedger& ledger,
                                           const TimeAdvanceRequest& request) noexcept;

 private:
  [[nodiscard]] static bool has_event(const CombatLedger& ledger, std::uint64_t event_id) noexcept;
  [[nodiscard]] static bool has_causation(const CombatLedger& ledger,
                                          std::uint64_t causation_id) noexcept;
  [[nodiscard]] static bool valid_damage_type(DamageType type) noexcept;
  [[nodiscard]] static bool valid_time_basis(CombatTimeBasis basis) noexcept;
  [[nodiscard]] static bool can_append(const CombatLedger& ledger, std::size_t count) noexcept;
  static void append(CombatLedger& ledger, CombatTrailEvent event) noexcept;
};

}  // namespace latticewake::sim::combat
