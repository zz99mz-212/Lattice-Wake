#pragma once

#include "sim/actors/embodiment/d4_embodiment_admission_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::actors::population {

// POP-D4-005B: immutable startup staging, deliberately separate from the
// current two-resident D4 admission and from canonical ActorRoster mutation.
constexpr std::uint32_t kD4PopulationAdmissionV2ContractVersion = 2;
constexpr std::size_t kD4MixedEncounterCapacity = 8;
constexpr std::size_t kD4MixedEncounterRoleCount = 7;

enum class D4MixedRoleV1 : std::uint8_t {
  Wayfarer = 0, AlliedChampion, OrdinaryHostile, EnemyChampion, Echo,
  BossComponentA, BossComponentB,
};
enum class D4PopulationAdmissionStatusV2 : std::uint8_t {
  Ready = 0, Cancelled, InvalidCancellation, InvalidCount, InvalidHeads,
  InvalidRole, DuplicateIdentity, DuplicateSlot, ReboundLane, InvalidBody,
  MissingTell, MissingCounter, InvalidBoss, InsufficientDiversity,
  ReservedNonZero, NonCanonicalDigest,
};

struct D4MixedEncounterHeadsV1 final {
  std::uint64_t content_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t habitat_head = 0;
  std::uint64_t faction_head = 0;
  std::uint64_t doctrine_head = 0;
};

struct D4MixedPopulationEntryV1 final {
  actors::embodiment::D4EmbodimentWitnessV1 body{};
  std::uint64_t stable_identity = 0;
  std::uint64_t boss_parent_identity = 0;
  std::uint16_t readable_tell_mask = 0;
  std::uint8_t roster_slot = 0;
  std::uint8_t issuer_lane = 0;
  D4MixedRoleV1 role = D4MixedRoleV1::Wayfarer;
  std::uint8_t doctrine_role = 0;
  std::uint8_t sensory_profile = 0;
  std::uint8_t counter_class = 0;
  std::array<std::uint8_t, 3> reserved{};
};

struct D4PopulationAdmissionRequestV2 final {
  D4MixedEncounterHeadsV1 heads{};
  std::uint64_t encounter_identity = 0;
  std::array<D4MixedPopulationEntryV1, kD4MixedEncounterCapacity> entries{};
  std::uint8_t entry_count = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 6> reserved{};
};

// Under 2 KiB, plain-data and pointer-free. It is an import proposal only;
// it does not own or encode mutable actor state, combat, position, save or replay.
struct D4PopulationStartupPlanV2 final {
  std::uint32_t contract_version = kD4PopulationAdmissionV2ContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  D4MixedEncounterHeadsV1 heads{};
  std::uint64_t encounter_identity = 0;
  std::array<D4MixedPopulationEntryV1, kD4MixedEncounterCapacity> entries{};
  std::uint8_t entry_count = 0;
  std::uint8_t mechanical_signature_count = 0;
  std::uint8_t doctrine_role_count = 0;
  std::uint8_t sensory_profile_count = 0;
  std::uint8_t counter_class_count = 0;
  std::array<std::uint8_t, 3> reserved{};
};

[[nodiscard]] D4PopulationAdmissionStatusV2 admit_d4_population_v2(
    const D4PopulationAdmissionRequestV2 &request,
    D4PopulationStartupPlanV2 &output) noexcept;
[[nodiscard]] D4PopulationAdmissionStatusV2 validate_d4_population_plan_v2(
    const D4PopulationStartupPlanV2 &plan) noexcept;

static_assert(std::is_trivially_copyable_v<D4MixedPopulationEntryV1>);
static_assert(std::is_trivially_copyable_v<D4PopulationStartupPlanV2>);
static_assert(sizeof(D4PopulationStartupPlanV2) <= 2048U);

} // namespace latticewake::sim::actors::population
