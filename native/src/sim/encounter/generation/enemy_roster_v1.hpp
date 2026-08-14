#pragma once

#include "sim/actors/embodiment/embodiment_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::encounter::generation {

// E1 source-local candidate contract for ENEMY-001.  It is deliberately not a
// simulation authority, content catalog, save format, public ABI, policy
// runtime, or encounter executor.  It validates bounded prospective rosters
// for a future canonical encounter consumer.
constexpr std::uint32_t kEnemyRosterContractVersion = 1;
constexpr std::size_t kMaximumRosterEntries = 16;
constexpr std::size_t kMaximumCoordinatedSquads = 4;

enum class EnemyRosterStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidIdentity,
  InvalidVersion,
  InvalidCount,
  InvalidEnum,
  ReservedNonZero,
  InvalidReceipt,
  InvalidEmbodiment,
  InvalidAdmission,
  InvalidBossGraph,
  DuplicateEntry,
  NearCloneRejected,
  InsufficientRosterDiversity,
  InsufficientEliteChampionDiversity,
  InvalidBossAction,
  NonCanonicalDigest,
};

enum class EnemyTierV1 : std::uint8_t {
  Ordinary = 0,
  Elite,
  EnemyChampion,
  Echo,
  RivalSquad,
  Miniboss,
  MultiBodyBoss,
};

// Doctrine and team role are explicit encounter inputs rather than consequences
// of an embodiment, culture, faction, or ethical-disposition receipt.
enum class EnemyDoctrineV1 : std::uint8_t {
  Pursuit = 0,
  Interception,
  Guard,
  Ambush,
  Siege,
  Harrier,
  Control,
  Support,
  Reconnaissance,
  Denial,
  Extraction,
  Adaptation,
  Herding,
  Disruption,
  SanctuaryDefense,
  ObjectivePressure,
};

enum class EnemyTeamRoleV1 : std::uint8_t {
  Vanguard = 0,
  Flanker,
  Anchor,
  Scout,
  Controller,
  Striker,
  Artillery,
  Defender,
  Healer,
  Saboteur,
  Navigator,
  Collector,
  Warden,
  Summoner,
  Commander,
  Specialist,
};

enum class SensoryProfileV1 : std::uint8_t {
  Optical = 0,
  Acoustic,
  Chemical,
  Thermal,
  Electromagnetic,
  PressureCurrent,
  Vibration,
  FieldResonance,
};

// A counter is a readable player strategy class, not a scalar health or damage
// modifier.  At least three different classes are required for a four-entry
// roster.
enum class PlayerCounterClassV1 : std::uint8_t {
  CoverAndOcclusion = 0,
  MobilityAndPositioning,
  TimingAndInterrupt,
  ResourceDenial,
  EnvironmentalAdaptation,
  TeamCoordination,
  ObservationAndDeception,
  FieldStabilization,
};

enum class FieldInteractionV1 : std::uint8_t {
  None = 0,
  Thermal,
  Fluid,
  Electric,
  Magnetic,
  Acoustic,
  Chemical,
  Resonant,
};

enum class DimensionalStrategyV1 : std::uint8_t {
  LocalRoute = 0,
  PlaneGate,
  AxisFlank,
  PhaseAnchor,
  CausalScreen,
  ProjectionMask,
  TopologySplit,
  CrossStratumPressure,
};

struct EnemyRosterLawReceiptsV1 final {
  std::uint64_t law_generation_head = 0;
  std::uint64_t habitat_receipt_id = 0;
  std::uint64_t faction_receipt_id = 0;
  std::uint64_t objective_receipt_id = 0;
  std::uint64_t doctrine_receipt_id = 0;
  std::uint64_t dimensional_receipt_id = 0;
  std::array<std::uint64_t, 2> reserved{};
};

struct EnemyRosterEntryV1 final {
  std::uint64_t stable_enemy_identity = 0;
  actors::embodiment::EmbodimentManifestV1 embodiment{};
  actors::embodiment::EmbodimentAdmissionReceiptV1 embodiment_admission{};
  EnemyTierV1 tier = EnemyTierV1::Ordinary;
  EnemyDoctrineV1 doctrine = EnemyDoctrineV1::Pursuit;
  EnemyTeamRoleV1 team_role = EnemyTeamRoleV1::Vanguard;
  SensoryProfileV1 sensory_profile = SensoryProfileV1::Optical;
  PlayerCounterClassV1 primary_counter = PlayerCounterClassV1::CoverAndOcclusion;
  PlayerCounterClassV1 secondary_counter = PlayerCounterClassV1::MobilityAndPositioning;
  FieldInteractionV1 field_interaction = FieldInteractionV1::None;
  DimensionalStrategyV1 dimensional_strategy = DimensionalStrategyV1::LocalRoute;
  std::uint8_t squad_index = 0;
  std::uint8_t has_multi_body_graph = 0;
  std::array<std::uint8_t, 6> reserved0{};
  // Only meaningful when has_multi_body_graph is one.  The graph is still
  // sealed into this candidate so a caller cannot swap it after admission.
  actors::embodiment::MultiBodyBossGraphV1 multi_body_graph{};
  std::array<std::uint64_t, 2> reserved1{};
};

struct EnemyRosterRequestV1 final {
  std::uint64_t roster_identity = 0;
  std::uint64_t explicit_seed = 0;
  EnemyRosterLawReceiptsV1 receipts{};
  std::uint8_t entry_count = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 6> reserved0{};
  std::array<EnemyRosterEntryV1, kMaximumRosterEntries> entries{};
  std::array<std::uint64_t, 2> reserved1{};
};

struct EnemyRosterV1 final {
  std::uint32_t contract_version = kEnemyRosterContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t roster_identity = 0;
  std::uint64_t explicit_seed = 0;
  EnemyRosterLawReceiptsV1 receipts{};
  std::uint8_t entry_count = 0;
  std::uint8_t mechanical_signature_count = 0;
  std::uint8_t doctrine_role_count = 0;
  std::uint8_t sensory_profile_count = 0;
  std::uint8_t counter_class_count = 0;
  std::array<std::uint8_t, 3> reserved0{};
  std::array<EnemyRosterEntryV1, kMaximumRosterEntries> entries{};
  std::array<std::uint64_t, 2> reserved1{};
};

struct EnemyRosterAdmissionReceiptV1 final {
  std::uint32_t contract_version = kEnemyRosterContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t roster_digest = 0;
  std::uint64_t roster_identity = 0;
  std::uint64_t law_generation_head = 0;
  std::uint16_t retained_bytes = 0;
  std::uint16_t scratch_bytes = 0;
  std::uint32_t candidate_work_units = 0;
  std::uint8_t entry_count = 0;
  std::uint8_t boss_count = 0;
  std::array<std::uint8_t, 6> reserved{};
};

struct EnemyRosterGenerationResultV1 final {
  EnemyRosterV1 roster{};
  EnemyRosterAdmissionReceiptV1 admission{};
};

void seal_enemy_roster(EnemyRosterV1 &roster) noexcept;
[[nodiscard]] EnemyRosterStatusV1 validate_enemy_roster(
    const EnemyRosterV1 &roster) noexcept;
[[nodiscard]] EnemyRosterStatusV1 generate_enemy_roster(
    const EnemyRosterRequestV1 &request,
    EnemyRosterGenerationResultV1 &output) noexcept;
[[nodiscard]] EnemyRosterStatusV1 admit_enemy_roster_boss_action(
    const EnemyRosterV1 &roster, std::uint8_t entry_index,
    std::uint8_t component_index, std::uint16_t action_mask) noexcept;

static_assert(std::is_trivially_copyable_v<EnemyRosterEntryV1>);
static_assert(std::is_trivially_copyable_v<EnemyRosterV1>);
static_assert(std::is_trivially_copyable_v<EnemyRosterAdmissionReceiptV1>);

} // namespace latticewake::sim::encounter::generation
