#pragma once

#include "sim/actors/actor.hpp"
#include "sim/encounter/generation/d4_mixed_encounter_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::encounter::runtime {

// POP-D4-005C is a startup-only, candidate-to-runtime witness.  It proves a
// sealed seven-role proposal is bound to the current ActorRoster; it neither
// creates actors nor becomes a second owner of mutable actor or combat facts.
constexpr std::uint32_t kD4MixedRuntimeAdmissionContractVersion = 1;
constexpr std::size_t kD4MixedRuntimeResidentCapacity = 8;
constexpr std::size_t kD4MixedRuntimeActiveResidentCount = 7;
constexpr std::size_t kD4MixedRuntimeBossComponentCount = 2;
constexpr std::size_t kD4MixedRuntimeTellCapacity = 8;

enum class D4MixedRuntimeAdmissionStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidArgument,
  InvalidPlan,
  StaleSource,
  InvalidRolePlan,
  InvalidActor,
  InvalidIdentity,
  InvalidSlot,
  InvalidLane,
  ReboundLane,
  DuplicateBinding,
  MissingTell,
  MissingCounter,
  InvalidBossWitness,
  RetiredBossComponent,
  ResourceLimit,
  ReservedNonZero,
  NonCanonicalDigest,
};

// This is synchronous input only.  No pointer is retained in the admitted
// value.  The heads are monotonic source witnesses, not a command sequence.
struct D4MixedRuntimeBindingSourceV1 final {
  actors::ActorId actor_id{};
  actors::StableActorIdentity stable_actor_identity{};
  std::uint64_t transit_state_head = 0;
  std::uint64_t issuer_sequence_head = 0;
  std::uint8_t roster_slot = 0;
  std::uint8_t transit_lane = 0;
  std::uint8_t issuer_lane = 0;
  std::array<std::uint8_t, 5> reserved{};
};

struct D4MixedRuntimeAdmissionRequestV1 final {
  const generation::D4MixedEncounterPlanV1 *plan = nullptr;
  const actors::ActorRoster *actor_roster = nullptr;
  std::array<D4MixedRuntimeBindingSourceV1, kD4MixedRuntimeResidentCapacity>
      bindings{};
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 7> reserved{};
};

// A plain-data, immutable mapping only.  In particular, no ActorView,
// resource, inventory, status, position, cooldown, or combat field is copied.
struct D4MixedRuntimeBindingV1 final {
  std::uint32_t contract_version = kD4MixedRuntimeAdmissionContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t source_plan_digest = 0;
  std::uint64_t encounter_identity = 0;
  std::uint64_t source_stable_identity = 0;
  std::uint64_t transit_state_head = 0;
  std::uint64_t issuer_sequence_head = 0;
  actors::StableActorIdentity stable_actor_identity{};
  actors::ActorId actor_id{};
  std::uint16_t readable_tell_mask = 0;
  std::uint8_t roster_slot = 0;
  std::uint8_t transit_lane = 0;
  std::uint8_t issuer_lane = 0;
  actors::population::D4MixedRoleV1 role =
      actors::population::D4MixedRoleV1::Wayfarer;
  std::uint8_t counter_class = 0;
  std::array<std::uint8_t, 3> reserved{};
};

struct D4MixedRuntimeAdmissionReceiptV1 final {
  std::uint32_t contract_version = kD4MixedRuntimeAdmissionContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t source_plan_digest = 0;
  std::uint64_t encounter_identity = 0;
  std::uint64_t boss_graph_digest = 0;
  std::uint16_t retained_bytes = 0;
  std::uint16_t scratch_bytes = 0;
  std::uint16_t candidate_work_units = 0;
  std::uint8_t active_binding_count = 0;
  std::uint8_t unique_tell_count = 0;
  std::uint8_t boss_component_count = 0;
  std::array<std::uint8_t, 5> reserved{};
};

struct D4MixedRuntimeAdmissionResultV1 final {
  std::array<D4MixedRuntimeBindingV1, kD4MixedRuntimeResidentCapacity>
      bindings{};
  std::array<generation::D4BossComponentWitnessV1,
             kD4MixedRuntimeBossComponentCount>
      boss_components{};
  D4MixedRuntimeAdmissionReceiptV1 receipt{};
};

[[nodiscard]] D4MixedRuntimeAdmissionStatusV1 admit_d4_mixed_runtime(
    const D4MixedRuntimeAdmissionRequestV1 &request,
    D4MixedRuntimeAdmissionResultV1 &output) noexcept;
[[nodiscard]] D4MixedRuntimeAdmissionStatusV1
validate_d4_mixed_runtime_admission(
    const D4MixedRuntimeAdmissionResultV1 &result) noexcept;

static_assert(std::is_trivially_copyable_v<D4MixedRuntimeBindingSourceV1>);
static_assert(std::is_trivially_copyable_v<D4MixedRuntimeAdmissionRequestV1>);
static_assert(std::is_trivially_copyable_v<D4MixedRuntimeBindingV1>);
static_assert(std::is_trivially_copyable_v<D4MixedRuntimeAdmissionReceiptV1>);
static_assert(std::is_trivially_copyable_v<D4MixedRuntimeAdmissionResultV1>);
static_assert(sizeof(D4MixedRuntimeAdmissionResultV1) <= 8U * 1024U);

} // namespace latticewake::sim::encounter::runtime
