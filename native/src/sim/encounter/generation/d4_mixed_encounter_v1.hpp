#pragma once

#include "sim/actors/embodiment/embodiment_v1.hpp"
#include "sim/actors/population/d4_population_admission_v2.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::encounter::generation {

// POP-D4-005B source-local deterministic search.  The result is only an
// immutable startup proposal for later root integration; ActorRoster/combat
// remain authoritative for every mutable actor fact.
constexpr std::uint32_t kD4MixedEncounterContractVersion = 1;
constexpr std::size_t kD4MixedCandidateLimitPerRole = 64;

enum class D4MixedEncounterStatusV1 : std::uint8_t {
  Ready = 0, Cancelled, InvalidCancellation, InvalidRequest, InvalidHeads,
  InvalidCandidate, CandidateSearchExhausted, InvalidBossGraph,
  InsufficientChampionDiversity, NearCloneRejected, InvalidBossAction,
  ResourceLimit, NonCanonicalDigest,
};

struct D4MixedCandidateV1 final {
  actors::embodiment::EmbodimentManifestV1 embodiment{};
  actors::population::D4MixedEncounterHeadsV1 heads{};
  std::uint64_t stable_identity = 0;
  std::uint16_t permitted_support_media_mask = 0;
  std::uint16_t readable_tell_mask = 0;
  std::uint8_t doctrine_role = 0;
  std::uint8_t sensory_profile = 0;
  std::uint8_t counter_class = 0;
  std::uint8_t mobility_domain = 0;
  std::uint8_t field_domain = 0;
  std::uint8_t tactical_domain = 0;
  std::array<std::uint8_t, 2> reserved{};
};

struct D4BossComponentWitnessV1 final {
  std::uint64_t stable_identity = 0;
  std::uint64_t parent_encounter_identity = 0;
  std::uint16_t legal_action_mask = 0;
  std::uint8_t retired = 0;
  std::array<std::uint8_t, 5> reserved{};
};

struct D4MixedEncounterRequestV1 final {
  actors::population::D4MixedEncounterHeadsV1 heads{};
  std::uint64_t encounter_identity = 0;
  std::uint64_t explicit_seed = 0;
  actors::embodiment::MultiBodyBossGraphV1 boss_graph{};
  std::array<std::array<D4MixedCandidateV1, kD4MixedCandidateLimitPerRole>,
             actors::population::kD4MixedEncounterRoleCount> candidates{};
  std::array<std::uint8_t, actors::population::kD4MixedEncounterRoleCount> candidate_counts{};
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 7> reserved{};
};

struct D4MixedEncounterPlanV1 final {
  std::uint32_t contract_version = kD4MixedEncounterContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t explicit_seed = 0;
  std::uint64_t boss_graph_digest = 0;
  actors::population::D4PopulationStartupPlanV2 population{};
  std::array<std::uint8_t, actors::population::kD4MixedEncounterRoleCount> selected_candidate_indices{};
  std::array<D4BossComponentWitnessV1, 2> boss_components{};
  std::uint16_t retained_bytes = 0;
  std::uint16_t candidate_work_units = 0;
  std::array<std::uint8_t, 4> reserved{};
};

[[nodiscard]] D4MixedEncounterStatusV1 generate_d4_mixed_encounter(
    const D4MixedEncounterRequestV1 &request, D4MixedEncounterPlanV1 &output) noexcept;
[[nodiscard]] D4MixedEncounterStatusV1 validate_d4_mixed_encounter_plan(
    const D4MixedEncounterPlanV1 &plan) noexcept;
[[nodiscard]] D4MixedEncounterStatusV1 admit_d4_mixed_boss_component_action(
    const D4BossComponentWitnessV1 &component, std::uint16_t action_mask) noexcept;

static_assert(std::is_trivially_copyable_v<D4MixedCandidateV1>);
static_assert(std::is_trivially_copyable_v<D4MixedEncounterPlanV1>);
static_assert(sizeof(D4MixedEncounterPlanV1) <= 2048U);
static_assert(sizeof(D4MixedEncounterRequestV1) <= 1024U * 1024U);

} // namespace latticewake::sim::encounter::generation
