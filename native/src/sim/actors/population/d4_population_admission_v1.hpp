#pragma once

#include "actors/population/population_lifecycle_v1.hpp"
#include "sim/actors/actor.hpp"
#include "sim/encounter/generation/enemy_roster_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::actors::population {

// POP-D4-001 is a deliberately narrow bridge between the source-local UNV-007
// population candidate and the two-resident D4 staging roster.  It owns no
// ActorRoster mutation, transit resolution, command admission, combat state,
// persistence, ABI, or Simulation authority.  Its output is a compact,
// immutable admission candidate for a future canonical owner.
constexpr std::uint32_t kD4PopulationAdmissionContractVersion = 1;
constexpr std::size_t kD4PopulationAdmissionMaximumBindings = 2;
constexpr std::size_t kD4PopulationAdmissionMaximumGeneratedHostiles = 1;
constexpr std::size_t kD4PopulationAdmissionMaximumPendingEvents = 1;

enum class D4PopulationAdmissionStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidArgument,
  InvalidCount,
  InvalidIdentity,
  InvalidPopulation,
  InvalidRoster,
  InvalidRosterReceipt,
  InvalidResident,
  InvalidEmbodiment,
  InvalidRole,
  InvalidLifecycle,
  InvalidActor,
  InvalidLane,
  ReboundLane,
  DuplicateMapping,
  StaleReceipt,
  InvalidPendingEvent,
  ReservedNonZero,
  NonCanonicalDigest,
};

// D4 owns two compact lanes.  The caller must bind the same currently-live
// roster actor to both lane records and the resident selector; lanes cannot be
// caller-renumbered or rebound across a later roster generation.
struct D4PopulationLaneV1 final {
  ActorId actor_id{};
  StableActorIdentity stable_actor_identity{};
  std::uint64_t transit_state_head = 0;
  std::uint64_t issuer_sequence_head = 0;
  std::array<std::uint64_t, 1> reserved{};
};

struct D4PopulationBindingSelectorV1 final {
  std::uint8_t resident_index = 0;
  std::uint8_t roster_entry_index = 0;
  std::uint8_t transit_lane = 0;
  std::uint8_t issuer_lane = 0;
  std::array<std::uint8_t, 4> reserved{};
};

// References are consumed synchronously by admit_d4_population.  They are
// never retained or encoded in the result, and no dynamic allocation occurs.
struct D4PopulationAdmissionRequestV1 final {
  const ::latticewake::actors::population::PopulationLifecycleStateV1 *population = nullptr;
  const ::latticewake::sim::encounter::generation::EnemyRosterV1 *roster = nullptr;
  const ::latticewake::sim::encounter::generation::EnemyRosterAdmissionReceiptV1 *roster_receipt = nullptr;
  const ActorRoster *actor_roster = nullptr;
  std::array<D4PopulationLaneV1, kD4PopulationAdmissionMaximumBindings> lanes{};
  std::array<D4PopulationBindingSelectorV1, kD4PopulationAdmissionMaximumBindings> bindings{};
  std::uint64_t pending_event_identity = 0;
  std::uint64_t pending_event_sequence = 0;
  std::uint8_t binding_count = 0;
  std::uint8_t pending_event_count = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 5> reserved{};
};

// This compact form intentionally excludes vitality, inventory, status,
// position, combat ledger state, and presentation data.  ActorRoster and the
// future simulation remain the sole owners of those mutable facts.
struct D4PopulationResidentBindingV1 final {
  std::uint32_t contract_version = kD4PopulationAdmissionContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t population_identity = 0;
  std::uint64_t population_state_digest = 0;
  std::uint64_t enemy_roster_identity = 0;
  std::uint64_t enemy_roster_digest = 0;
  std::uint64_t resident_identity = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t habitat_receipt_id = 0;
  std::uint64_t faction_receipt_id = 0;
  std::uint64_t doctrine_receipt_id = 0;
  std::uint64_t event_head = 0;
  std::uint64_t lifecycle_proper_time = 0;
  std::uint64_t transit_state_head = 0;
  std::uint64_t issuer_sequence_head = 0;
  StableActorIdentity stable_actor_identity{};
  ActorId actor_id{};
  std::uint8_t resident_index = 0;
  std::uint8_t roster_entry_index = 0;
  std::uint8_t transit_lane = 0;
  std::uint8_t issuer_lane = 0;
  ::latticewake::actors::population::ResidentRoleV1 resident_role =
      ::latticewake::actors::population::ResidentRoleV1::Civilian;
  ::latticewake::sim::encounter::generation::EnemyTierV1 roster_tier =
      ::latticewake::sim::encounter::generation::EnemyTierV1::Ordinary;
  ::latticewake::actors::population::ResidentLifecycleV1 lifecycle =
      ::latticewake::actors::population::ResidentLifecycleV1::Developing;
  std::uint8_t doctrine = 0;
  std::array<std::uint8_t, 5> reserved{};
};

struct D4PopulationAdmissionReceiptV1 final {
  std::uint32_t contract_version = kD4PopulationAdmissionContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t population_identity = 0;
  std::uint64_t population_state_digest = 0;
  std::uint64_t enemy_roster_digest = 0;
  std::uint64_t event_head = 0;
  std::uint64_t pending_event_identity = 0;
  std::uint64_t pending_event_sequence = 0;
  std::uint16_t retained_bytes = 0;
  std::uint16_t scratch_bytes = 0;
  std::uint16_t candidate_work_units = 0;
  std::uint8_t binding_count = 0;
  std::uint8_t pending_event_count = 0;
  std::array<std::uint8_t, 4> reserved{};
};

struct D4PopulationAdmissionResultV1 final {
  std::array<D4PopulationResidentBindingV1,
             kD4PopulationAdmissionMaximumBindings>
      bindings{};
  D4PopulationAdmissionReceiptV1 receipt{};
};

[[nodiscard]] D4PopulationAdmissionStatusV1 admit_d4_population(
    const D4PopulationAdmissionRequestV1 &request,
    D4PopulationAdmissionResultV1 &output) noexcept;
[[nodiscard]] D4PopulationAdmissionStatusV1 validate_d4_population_result(
    const D4PopulationAdmissionResultV1 &result) noexcept;

static_assert(std::is_trivially_copyable_v<D4PopulationLaneV1>);
static_assert(std::is_trivially_copyable_v<D4PopulationAdmissionRequestV1>);
static_assert(std::is_trivially_copyable_v<D4PopulationResidentBindingV1>);
static_assert(std::is_trivially_copyable_v<D4PopulationAdmissionReceiptV1>);
static_assert(std::is_trivially_copyable_v<D4PopulationAdmissionResultV1>);
static_assert(sizeof(D4PopulationResidentBindingV1) <= 256U);
static_assert(sizeof(D4PopulationAdmissionResultV1) <= 1024U);

} // namespace latticewake::sim::actors::population
