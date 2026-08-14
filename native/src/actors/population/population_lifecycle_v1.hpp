#pragma once

#include "sim/actors/embodiment/embodiment_v1.hpp"
#include "sim/encounter/generation/enemy_roster_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::actors::population {

// UNV-007 E1 is a source-local, fixed-cap candidate contract.  It is neither
// canonical simulation authority nor a save, ABI, content, AI, or encounter
// format.  A later owner may promote only a separately versioned subset.
constexpr std::uint32_t kPopulationLifecycleContractVersion = 1;
constexpr std::size_t kMaximumRefinedResidents = 16;
constexpr std::size_t kMaximumAggregatePopulationCells = 8;

enum class PopulationStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidVersion,
  InvalidIdentity,
  InvalidCount,
  InvalidEnum,
  ReservedNonZero,
  NonCanonicalDigest,
  InvalidReceipt,
  InvalidEmbodiment,
  InvalidEmbodimentAdmission,
  InvalidEnemyRosterReceipt,
  DuplicateIdentity,
  OrphanedEvent,
  DuplicateEvent,
  BackdatedEvent,
  InvalidTransition,
  InstantMaturity,
  ResourceNegative,
  RefinementDrift,
  RetiredResurrection,
  CapacityReached,
  AggregateUnavailable,
};

enum class ResidentRoleV1 : std::uint8_t {
  Civilian = 0,
  WayfarerChampion,
  OrdinaryEnemy,
  EliteEnemy,
  EnemyChampion,
  Echo,
  Rival,
  Miniboss,
  BossComponent,
};

enum class ResidentLifecycleV1 : std::uint8_t {
  Developing = 0,
  Active,
  Injured,
  Dormant,
  Migrating,
  Retired,
  Coarsened,
};

enum class PopulationEventKindV1 : std::uint8_t {
  BeginOrigin = 0,
  BeginReplacementOrigin,
  Mature,
  Injury,
  Repair,
  EnterDormancy,
  Wake,
  Migrate,
  Retire,
  RefineAggregate,
  CoarsenResident,
};

struct PopulationLawReceiptsV1 final {
  std::uint64_t law_generation_head = 0;
  std::uint64_t habitat_receipt_id = 0;
  std::uint64_t economy_receipt_id = 0;
  std::uint64_t campaign_receipt_id = 0;
  std::array<std::uint64_t, 2> reserved{};
};

// An enemy resident records the already-admitted roster receipt it belongs to.
// This is intentionally a receipt binding, rather than embedding a whole
// encounter roster in every resident record.
struct EnemyRosterBindingV1 final {
  // The exact sealed roster makes membership and admission independently
  // re-checkable; a receipt alone cannot be forged into a resident binding.
  sim::encounter::generation::EnemyRosterV1 roster{};
  sim::encounter::generation::EnemyRosterAdmissionReceiptV1 admission{};
  std::array<std::uint64_t, 2> reserved{};
};

struct OriginReceiptV1 final {
  sim::actors::embodiment::OriginGrammarV1 grammar =
      sim::actors::embodiment::OriginGrammarV1::Gestation;
  std::array<std::uint8_t, 7> reserved0{};
  std::uint64_t causal_event_identity = 0;
  std::uint64_t parent_or_predecessor_identity = 0;
  std::uint64_t habitat_receipt_id = 0;
  std::uint64_t commenced_proper_time = 0;
  std::uint64_t mature_after_proper_time = 0;
  std::uint32_t matter_cost_units = 0;
  std::uint32_t energy_cost_units = 0;
  std::array<std::uint64_t, 2> reserved1{};
};

struct ResidentCandidateV1 final {
  std::uint64_t stable_identity = 0;
  sim::actors::embodiment::EmbodimentManifestV1 embodiment{};
  sim::actors::embodiment::EmbodimentAdmissionReceiptV1 embodiment_admission{};
  EnemyRosterBindingV1 enemy_roster{};
  OriginReceiptV1 origin{};
  std::uint64_t culture_receipt_id = 0;
  std::uint64_t faction_receipt_id = 0;
  std::uint64_t role_receipt_id = 0;
  std::uint64_t ethical_disposition_receipt_id = 0;
  ResidentRoleV1 role = ResidentRoleV1::Civilian;
  std::array<std::uint8_t, 7> reserved{};
};

struct ResidentRecordV1 final {
  ResidentCandidateV1 candidate{};
  ResidentLifecycleV1 lifecycle = ResidentLifecycleV1::Developing;
  std::array<std::uint8_t, 7> reserved0{};
  std::uint64_t current_habitat_receipt_id = 0;
  std::uint64_t lifecycle_proper_time = 0;
  std::uint32_t vitality_units = 0;
  std::uint32_t maximum_vitality_units = 0;
  std::uint32_t carried_matter_units = 0;
  std::uint32_t carried_energy_units = 0;
  std::array<std::uint32_t, 2> reserved1{};
};

struct AggregatePopulationCellV1 final {
  std::uint64_t cell_identity = 0;
  std::uint64_t habitat_receipt_id = 0;
  std::uint64_t culture_receipt_id = 0;
  std::uint64_t faction_receipt_id = 0;
  // The only predecessor identity available once detailed residents are
  // coarsened. Refinement must cite it; no individual history is invented.
  std::uint64_t causal_provenance_event_identity = 0;
  std::uint32_t aggregate_count = 0;
  std::uint32_t matter_units = 0;
  std::uint32_t energy_units = 0;
  std::array<std::uint32_t, 3> reserved{};
};

struct PopulationLifecycleStateV1 final {
  std::uint32_t contract_version = kPopulationLifecycleContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t population_identity = 0;
  PopulationLawReceiptsV1 receipts{};
  std::uint64_t proper_time = 0;
  std::uint64_t last_event_identity = 0;
  std::uint64_t last_event_sequence = 0;
  std::uint64_t total_matter_units = 0;
  std::uint64_t total_energy_units = 0;
  std::uint64_t available_matter_units = 0;
  std::uint64_t available_energy_units = 0;
  std::uint8_t resident_record_count = 0;
  std::uint8_t aggregate_cell_count = 0;
  std::array<std::uint8_t, 6> reserved0{};
  std::array<ResidentRecordV1, kMaximumRefinedResidents> residents{};
  std::array<AggregatePopulationCellV1, kMaximumAggregatePopulationCells> aggregates{};
  std::array<std::uint64_t, 2> reserved1{};
};

struct PopulationInitializeRequestV1 final {
  std::uint64_t population_identity = 0;
  PopulationLawReceiptsV1 receipts{};
  std::uint64_t initial_matter_units = 0;
  std::uint64_t initial_energy_units = 0;
  std::uint8_t aggregate_cell_count = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 6> reserved0{};
  std::array<AggregatePopulationCellV1, kMaximumAggregatePopulationCells> aggregates{};
  std::array<std::uint64_t, 2> reserved1{};
};

struct PopulationEventV1 final {
  std::uint64_t event_identity = 0;
  std::uint64_t event_sequence = 0;
  std::uint64_t proper_time = 0;
  std::uint64_t target_resident_identity = 0;
  std::uint64_t destination_habitat_receipt_id = 0;
  PopulationEventKindV1 kind = PopulationEventKindV1::BeginOrigin;
  std::uint8_t aggregate_cell_index = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 5> reserved0{};
  std::uint32_t vitality_delta_units = 0;
  std::uint32_t repair_matter_units = 0;
  std::uint32_t repair_energy_units = 0;
  std::array<std::uint32_t, 1> reserved1{};
  ResidentCandidateV1 candidate{};
  std::array<std::uint64_t, 2> reserved2{};
};

struct PopulationEventReceiptV1 final {
  std::uint32_t contract_version = kPopulationLifecycleContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t population_identity = 0;
  std::uint64_t event_identity = 0;
  std::uint64_t event_sequence = 0;
  std::uint64_t prior_state_digest = 0;
  std::uint64_t resulting_state_digest = 0;
  std::uint32_t retained_bytes = 0;
  std::uint32_t scratch_bytes = 0;
  std::uint32_t candidate_work_units = 0;
  std::array<std::uint32_t, 1> reserved{};
};

void seal_population_state(PopulationLifecycleStateV1 &state) noexcept;
[[nodiscard]] PopulationStatusV1 validate_population_state(
    const PopulationLifecycleStateV1 &state) noexcept;
[[nodiscard]] PopulationStatusV1 initialize_population(
    const PopulationInitializeRequestV1 &request,
    PopulationLifecycleStateV1 &output) noexcept;
[[nodiscard]] PopulationStatusV1 apply_population_event(
    const PopulationLifecycleStateV1 &state, const PopulationEventV1 &event,
    PopulationLifecycleStateV1 &output, PopulationEventReceiptV1 &receipt) noexcept;

static_assert(std::is_trivially_copyable_v<ResidentCandidateV1>);
static_assert(std::is_trivially_copyable_v<PopulationLifecycleStateV1>);
static_assert(std::is_trivially_copyable_v<PopulationEventV1>);
static_assert(std::is_trivially_copyable_v<PopulationEventReceiptV1>);

} // namespace latticewake::actors::population
