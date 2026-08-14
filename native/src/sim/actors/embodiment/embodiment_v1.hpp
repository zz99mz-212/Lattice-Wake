#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::actors::embodiment {

// Source-local, fixed-capacity candidate contract. It is intentionally not a
// Simulation authority, public ABI, save format, or content catalog. A future
// population/encounter authority may consume only an admitted manifest.
constexpr std::uint32_t kEmbodimentContractVersion = 1;
constexpr std::size_t kMaximumResidentEmbodiments = 16;
constexpr std::size_t kMaximumSegments = 32;
constexpr std::size_t kMaximumJointsOrInterfaces = 32;
constexpr std::size_t kMaximumSenses = 16;
constexpr std::size_t kMaximumEquipmentInterfaces = 16;
constexpr std::size_t kMaximumLocomotionModes = 8;
constexpr std::size_t kMaximumBossComponents = 8;
constexpr std::size_t kMaximumBossLinks = 32;

enum class EmbodimentStatus : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidIdentity,
  InvalidVersion,
  InvalidEnum,
  InvalidCount,
  ReservedNonZero,
  NonCanonicalDigest,
  DisconnectedTopology,
  InvalidAttachment,
  UnsupportedMedium,
  InvalidLocomotion,
  InvalidSurvival,
  InvalidSense,
  InvalidEquipment,
  InvalidDimensionalAccess,
  NearCloneRejected,
  InvalidBossGraph,
  InvalidBossAction,
};

// Sixteen materially different grammar roots. Cosmetic fields are deliberately
// absent from their identity/distance calculation.
enum class MorphologySuperfamilyV1 : std::uint8_t {
  Bipedal = 0,
  Quadrupedal,
  Insectoid,
  Arachnid,
  Myriapod,
  Crustacean,
  Serpentine,
  Burrowing,
  Radial,
  MolluscanCephalopod,
  ColonialFungal,
  AquaticAmphibious,
  AerialAvian,
  CrystallineMineral,
  SyntheticRobotic,
  FieldFluidHybrid,
};

enum class SupportMediumV1 : std::uint8_t {
  Solid = 0,
  Canopy,
  Soil,
  FreshWater,
  SaltWater,
  Atmosphere,
  Vacuum,
  FieldLattice,
};

enum class LocomotionModeV1 : std::uint8_t {
  Walk = 0,
  Climb,
  Swim,
  Dive,
  Fly,
  Glide,
  Burrow,
  Adhesion,
  Jet,
  Roll,
  Anchor,
  PhaseCompatibleTransit,
};

enum class RespirationModeV1 : std::uint8_t {
  OxygenExchange = 0,
  DissolvedGasExchange,
  ChemicalReactant,
  ClosedCycle,
  PhotosyntheticAssist,
  ThermalGradient,
  ElectricalStorage,
  FieldSustained,
};

enum class OriginGrammarV1 : std::uint8_t {
  Gestation = 0,
  Egg,
  Metamorphosis,
  Budding,
  Spore,
  Fission,
  ColonialAccretion,
  Fabrication,
  Assembly,
  Crystallization,
  FluidAggregation,
  FieldCondensation,
};

enum class BossLinkKindV1 : std::uint8_t {
  Energy = 0,
  Heat,
  Coolant,
  Command,
  Damage,
  Coherence,
};

struct LawHabitatReceiptV1 final {
  std::uint64_t law_generation_head = 0;
  std::uint64_t habitat_receipt_id = 0;
  std::uint64_t material_receipt_id = 0;
  std::uint64_t climate_receipt_id = 0;
};

struct SegmentV1 final {
  std::uint32_t stable_segment_id = 0;
  // The root uses parent_segment_id == stable_segment_id.
  std::uint32_t parent_segment_id = 0;
  std::uint16_t attachment_load_units = 0;
  std::uint16_t reachable_manipulation_units = 0;
};

struct DimensionalAccessV1 final {
  std::uint16_t supported_axis_mask = 0;
  std::uint16_t stable_plane_mask = 0;
  std::uint16_t hidden_axis_sense_mask = 0;
  std::uint8_t transit_posture_id = 0;
  std::uint8_t equipment_retention = 0;
  std::array<std::uint8_t, 2> reserved{};
};

struct EmbodimentManifestV1 final {
  std::uint32_t contract_version = kEmbodimentContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t stable_identity = 0;
  std::uint64_t generation_seed = 0;
  LawHabitatReceiptV1 receipts{};
  MorphologySuperfamilyV1 superfamily = MorphologySuperfamilyV1::Bipedal;
  SupportMediumV1 support_medium = SupportMediumV1::Solid;
  RespirationModeV1 respiration = RespirationModeV1::OxygenExchange;
  OriginGrammarV1 origin = OriginGrammarV1::Gestation;
  std::uint8_t segment_count = 0;
  std::uint8_t joint_or_interface_count = 0;
  std::uint8_t sense_count = 0;
  std::uint8_t equipment_interface_count = 0;
  std::uint8_t locomotion_count = 0;
  std::uint8_t hydration_required = 0;
  std::uint8_t thermal_regulation = 0;
  std::uint8_t metabolism_or_power = 0;
  std::uint8_t manipulation_capability = 0;
  std::uint8_t damage_repair_capability = 0;
  std::uint8_t observation_limit = 0;
  std::array<std::uint8_t, 5> reserved0{};
  // Culture, faction, role and morality are deliberately independent inputs;
  // candidate admission does not derive one from body morphology.
  std::uint64_t culture_receipt_id = 0;
  std::uint64_t faction_receipt_id = 0;
  std::uint64_t role_receipt_id = 0;
  std::uint64_t ethical_disposition_receipt_id = 0;
  DimensionalAccessV1 dimensional_access{};
  std::array<SegmentV1, kMaximumSegments> segments{};
  std::array<LocomotionModeV1, kMaximumLocomotionModes> locomotion{};
  std::array<std::uint8_t, kMaximumSenses> senses{};
  std::array<std::uint8_t, kMaximumEquipmentInterfaces> equipment_interfaces{};
  std::array<std::uint64_t, 4> reserved1{};
};

struct EmbodimentAdmissionReceiptV1 final {
  std::uint32_t contract_version = kEmbodimentContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t manifest_digest = 0;
  std::uint64_t stable_identity = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t habitat_receipt_id = 0;
  std::uint16_t mechanical_domain_count = 0;
  std::uint16_t retained_bytes = 0;
  std::uint32_t scratch_bytes = 0;
  std::uint64_t candidate_work_units = 0;
};

struct BossComponentV1 final {
  std::uint64_t stable_component_identity = 0;
  std::uint64_t parent_encounter_identity = 0;
  std::uint32_t topology_location = 0;
  std::uint16_t legal_action_mask = 0;
  std::uint8_t retired = 0;
  std::array<std::uint8_t, 5> reserved{};
};

struct BossLinkV1 final {
  std::uint8_t from_component_index = 0;
  std::uint8_t to_component_index = 0;
  BossLinkKindV1 kind = BossLinkKindV1::Energy;
  std::uint8_t reserved0 = 0;
  std::uint16_t transfer_cap_units = 0;
  std::uint16_t reserved1 = 0;
};

struct MultiBodyBossGraphV1 final {
  std::uint32_t contract_version = kEmbodimentContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t encounter_identity = 0;
  std::uint8_t component_count = 0;
  std::uint8_t link_count = 0;
  std::array<std::uint8_t, 6> reserved0{};
  std::array<BossComponentV1, kMaximumBossComponents> components{};
  std::array<BossLinkV1, kMaximumBossLinks> links{};
  std::array<std::uint64_t, 2> reserved1{};
};

[[nodiscard]] EmbodimentStatus validate_embodiment(
    const EmbodimentManifestV1 &manifest) noexcept;
void seal_embodiment(EmbodimentManifestV1 &manifest) noexcept;
[[nodiscard]] EmbodimentStatus admit_embodiment(
    const EmbodimentManifestV1 &manifest,
    EmbodimentAdmissionReceiptV1 &output) noexcept;
[[nodiscard]] std::uint16_t mechanical_distance(
    const EmbodimentManifestV1 &left,
    const EmbodimentManifestV1 &right) noexcept;
[[nodiscard]] EmbodimentStatus reject_near_clone(
    const EmbodimentManifestV1 &candidate,
    const EmbodimentManifestV1 *admitted,
    std::size_t admitted_count, std::uint16_t minimum_distance) noexcept;

void seal_multi_body_boss(MultiBodyBossGraphV1 &graph) noexcept;
[[nodiscard]] EmbodimentStatus validate_multi_body_boss(
    const MultiBodyBossGraphV1 &graph) noexcept;
[[nodiscard]] EmbodimentStatus admit_boss_component_action(
    const MultiBodyBossGraphV1 &graph, std::uint8_t component_index,
    std::uint16_t action_mask) noexcept;

static_assert(std::is_trivially_copyable_v<EmbodimentManifestV1>);
static_assert(std::is_trivially_copyable_v<EmbodimentAdmissionReceiptV1>);
static_assert(std::is_trivially_copyable_v<MultiBodyBossGraphV1>);

} // namespace latticewake::sim::actors::embodiment
