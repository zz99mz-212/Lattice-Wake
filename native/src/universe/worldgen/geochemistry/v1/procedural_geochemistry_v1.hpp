#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::universe::worldgen::geochemistry::v1 {

// GCH-V1 is a deterministic, source-local material proposal seam. It is not
// canonical universe state and it does not admit a material into Simulation.
// A later authority must recheck laws, topology, ownership, and resource
// accounting before any proposal can become resident gameplay state.
constexpr std::uint32_t kSchemaVersionV1 = 1U;
constexpr std::uint64_t kGeneratorIdentityV1 =
    UINT64_C(0x4743482d50524f31); // "GCH-PRO1"
constexpr std::uint32_t kGeneratorVersionV1 = 1U;

// These are per-proposal resident capacities. They bound one streamed
// candidate packet and never cap the number of worlds, chunks, or materials a
// better machine may retain or generate over time.
constexpr std::size_t kMaximumElementsV1 = 64U;
constexpr std::size_t kMaximumMaterialsV1 = 64U;
constexpr std::size_t kMaximumReactionsV1 = 96U;
constexpr std::size_t kMaximumCelestialHistoryV1 = 16U;
constexpr std::size_t kMaximumCompositionTermsV1 = 8U;
constexpr std::size_t kMaximumCandidatesV1 = 32U;
constexpr std::size_t kMaximumPhaseEntriesV1 = 6U;
constexpr std::uint32_t kMaximumCanonicalPacketBytesV1 = 128U * 1024U;

enum class GeochemistryStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidRequest,
  InvalidRegistry,
  InvalidHistory,
  InvalidLaw,
  InvalidEnvironment,
  UnsupportedDimension,
  StaleAuthority,
  CapacityExceeded,
  DuplicateOrUnsorted,
  InvalidReference,
  InvalidPhase,
  ArithmeticOverflow,
  WorkBudgetExceeded,
  NoSolvableCandidate,
  CandidateInvariantViolation,
  NonCanonicalDigest,
};

enum class PhaseV1 : std::uint8_t {
  Solid = 1,
  Liquid = 2,
  Gas = 3,
  Plasma = 4,
  Supercritical = 5,
  Exotic = 6,
};

constexpr std::uint16_t phase_bit_v1(PhaseV1 phase) noexcept {
  const auto value = static_cast<std::uint8_t>(phase);
  return value >= 1U && value <= kMaximumPhaseEntriesV1
             ? static_cast<std::uint16_t>(UINT16_C(1) << (value - 1U))
             : 0U;
}

enum class SolventClassV1 : std::uint8_t {
  Vacuum = 1,
  Aqueous = 2,
  Hydrocarbon = 3,
  Ionic = 4,
  Supercritical = 5,
  Exotic = 6,
};

constexpr std::uint32_t solvent_bit_v1(SolventClassV1 solvent) noexcept {
  const auto value = static_cast<std::uint8_t>(solvent);
  return value >= 1U && value <= 6U ? UINT32_C(1) << (value - 1U) : 0U;
}

enum ElementFlagV1 : std::uint32_t {
  ElementResourceBearingV1 = UINT32_C(1) << 0U,
  ElementConductiveV1 = UINT32_C(1) << 1U,
  ElementCatalyticV1 = UINT32_C(1) << 2U,
  ElementOpticalV1 = UINT32_C(1) << 3U,
  ElementAcousticV1 = UINT32_C(1) << 4U,
  ElementRadioactiveV1 = UINT32_C(1) << 5U,
  ElementVolatileV1 = UINT32_C(1) << 6U,
  ElementCorrosiveV1 = UINT32_C(1) << 7U,
  ElementToxicV1 = UINT32_C(1) << 8U,
  ElementSolventAffinityV1 = UINT32_C(1) << 9U,
};

enum MaterialFlagV1 : std::uint32_t {
  MaterialResourceBearingV1 = UINT32_C(1) << 0U,
  MaterialConductiveV1 = UINT32_C(1) << 1U,
  MaterialCatalyticV1 = UINT32_C(1) << 2U,
  MaterialOpticalV1 = UINT32_C(1) << 3U,
  MaterialAcousticV1 = UINT32_C(1) << 4U,
  MaterialRadioactiveV1 = UINT32_C(1) << 5U,
  MaterialVolatileV1 = UINT32_C(1) << 6U,
  MaterialCorrosiveV1 = UINT32_C(1) << 7U,
  MaterialToxicV1 = UINT32_C(1) << 8U,
  MaterialSolventAffinityV1 = UINT32_C(1) << 9U,
};

enum ResourceKindV1 : std::uint16_t {
  ResourceNoneV1 = 0,
  ResourceRawMatterV1 = UINT16_C(1) << 0U,
  ResourceEnergyStorageV1 = UINT16_C(1) << 1U,
  ResourceCatalystV1 = UINT16_C(1) << 2U,
  ResourceStructuralV1 = UINT16_C(1) << 3U,
  ResourceSolventV1 = UINT16_C(1) << 4U,
  ResourceOpticalV1 = UINT16_C(1) << 5U,
  ResourceAcousticV1 = UINT16_C(1) << 6U,
};

enum HazardKindV1 : std::uint16_t {
  HazardNoneV1 = 0,
  HazardThermalV1 = UINT16_C(1) << 0U,
  HazardPressureV1 = UINT16_C(1) << 1U,
  HazardRadiationV1 = UINT16_C(1) << 2U,
  HazardRedoxV1 = UINT16_C(1) << 3U,
  HazardCorrosiveV1 = UINT16_C(1) << 4U,
  HazardToxicV1 = UINT16_C(1) << 5U,
  HazardVolatileV1 = UINT16_C(1) << 6U,
  HazardExoticPhaseV1 = UINT16_C(1) << 7U,
};

enum IndustryKindV1 : std::uint16_t {
  IndustryNoneV1 = 0,
  IndustryFabricationV1 = UINT16_C(1) << 0U,
  IndustryEnergyV1 = UINT16_C(1) << 1U,
  IndustryCatalysisV1 = UINT16_C(1) << 2U,
  IndustryShieldingV1 = UINT16_C(1) << 3U,
  IndustryMedicineV1 = UINT16_C(1) << 4U,
  IndustrySpectralV1 = UINT16_C(1) << 5U,
  IndustryAcousticV1 = UINT16_C(1) << 6U,
};

enum class CandidateSourceKindV1 : std::uint8_t {
  Element = 1,
  Material = 2,
  ReactionProduct = 3,
};

struct ElementRecordV1 final {
  std::uint64_t identity = 0;
  std::uint64_t admission_receipt = 0;
  std::uint16_t atomic_number = 0;
  std::uint8_t admitted = 0;
  std::uint8_t oxidation_state_count = 0;
  std::array<std::int16_t, 8U> oxidation_states_milli_electrons{};
  std::uint64_t mass_nano_u = 0;
  std::uint32_t abundance_permille = 0;
  std::uint32_t solidus_temperature_mk = 0;
  std::uint32_t liquidus_temperature_mk = 0;
  std::uint32_t vaporization_temperature_mk = 0;
  std::uint32_t plasma_temperature_mk = 0;
  std::uint32_t critical_pressure_milli_atm = 0;
  std::uint16_t allowed_phase_mask = 0;
  std::uint16_t solvent_affinity_mask = 0;
  std::int16_t preferred_redox_millivolts = 0;
  std::uint16_t charge_capacity_milli_electrons = 0;
  std::uint32_t flags = 0;

  friend constexpr bool operator==(const ElementRecordV1 &,
                                   const ElementRecordV1 &) = default;
};

struct CompositionTermV1 final {
  std::uint64_t element_identity = 0;
  std::uint16_t atom_count = 0;
  std::int16_t formal_charge_milli_electrons = 0;

  friend constexpr bool operator==(const CompositionTermV1 &,
                                   const CompositionTermV1 &) = default;
};

struct MaterialRecordV1 final {
  std::uint64_t identity = 0;
  std::uint64_t admission_receipt = 0;
  std::uint8_t admitted = 0;
  std::uint8_t term_count = 0;
  std::uint16_t allowed_phase_mask = 0;
  std::uint16_t solvent_affinity_mask = 0;
  std::uint16_t reserved = 0;
  std::array<CompositionTermV1, kMaximumCompositionTermsV1> terms{};
  std::uint32_t minimum_temperature_mk = 0;
  std::uint32_t maximum_temperature_mk = 0;
  std::uint32_t minimum_pressure_milli_atm = 0;
  std::uint32_t maximum_pressure_milli_atm = 0;
  std::uint32_t flags = 0;
  std::uint16_t resource_mask = ResourceNoneV1;
  std::uint16_t industry_mask = IndustryNoneV1;
  std::uint16_t hazard_mask = HazardNoneV1;
  std::uint16_t minimum_accessibility_permille = 0;

  friend constexpr bool operator==(const MaterialRecordV1 &,
                                   const MaterialRecordV1 &) = default;
};

struct ReactionRecordV1 final {
  std::uint64_t identity = 0;
  std::uint64_t admission_receipt = 0;
  std::uint8_t admitted = 0;
  std::uint8_t minimum_dimension = 4;
  std::uint16_t solvent_mask = 0;
  std::uint64_t reactant_material_identity = 0;
  std::uint64_t product_material_identity = 0;
  std::uint64_t catalyst_element_identity = 0;
  std::int32_t minimum_temperature_mk = 0;
  std::int32_t maximum_temperature_mk = 0;
  std::int32_t minimum_redox_millivolts = 0;
  std::int32_t maximum_redox_millivolts = 0;
  std::uint32_t minimum_energy_milli = 0;
  std::uint32_t maximum_radiation_milli = 0;
  std::uint16_t output_hazard_mask = HazardNoneV1;
  std::uint16_t output_industry_mask = IndustryNoneV1;
  std::uint32_t activation_bias_permille = 0;

  friend constexpr bool operator==(const ReactionRecordV1 &,
                                   const ReactionRecordV1 &) = default;
};

struct RegistryV1 final {
  std::uint32_t version = kSchemaVersionV1;
  std::uint64_t registry_identity = 0;
  std::uint64_t admission_generation = 0;
  std::uint64_t registry_admission_receipt = 0;
  std::uint16_t element_count = 0;
  std::uint16_t material_count = 0;
  std::uint16_t reaction_count = 0;
  std::uint16_t reserved = 0;
  std::array<ElementRecordV1, kMaximumElementsV1> elements{};
  std::array<MaterialRecordV1, kMaximumMaterialsV1> materials{};
  std::array<ReactionRecordV1, kMaximumReactionsV1> reactions{};
  std::uint64_t registry_digest = 0;

  friend constexpr bool operator==(const RegistryV1 &, const RegistryV1 &) =
      default;
};

enum class CelestialEventKindV1 : std::uint8_t {
  Formation = 1,
  StellarPulse = 2,
  Collision = 3,
  TidalPass = 4,
  Eclipse = 5,
  RadiationBurst = 6,
  DimensionalFold = 7,
};

struct CelestialHistoryRecordV1 final {
  std::uint64_t identity = 0;
  std::uint64_t provenance_receipt = 0;
  std::uint64_t sequence = 0;
  std::uint64_t source_body_identity = 0;
  CelestialEventKindV1 kind = CelestialEventKindV1::Formation;
  std::int32_t temperature_delta_mk = 0;
  std::int32_t pressure_delta_milli_atm = 0;
  std::int32_t redox_delta_millivolts = 0;
  std::int32_t radiation_delta_milli = 0;
  std::int32_t solvent_delta_permille = 0;
  std::int32_t energy_delta_milli = 0;

  friend constexpr bool operator==(const CelestialHistoryRecordV1 &,
                                   const CelestialHistoryRecordV1 &) = default;
};

struct CelestialHistoryV1 final {
  std::uint32_t version = kSchemaVersionV1;
  std::uint16_t record_count = 0;
  std::uint16_t reserved = 0;
  std::uint64_t history_head = 0;
  std::array<CelestialHistoryRecordV1, kMaximumCelestialHistoryV1> records{};
  std::uint64_t history_digest = 0;

  friend constexpr bool operator==(const CelestialHistoryV1 &,
                                   const CelestialHistoryV1 &) = default;
};

struct EnvironmentV1 final {
  std::uint64_t environment_identity = 0;
  std::uint64_t solvent_identity = 0;
  SolventClassV1 solvent_class = SolventClassV1::Vacuum;
  std::uint8_t reserved0 = 0;
  std::uint16_t reserved1 = 0;
  std::uint64_t temperature_mk = 0;
  std::uint64_t pressure_milli_atm = 0;
  std::int32_t redox_millivolts = 0;
  std::uint32_t radiation_milli = 0;
  std::uint32_t energy_milli = 0;
  std::uint32_t distance_milli_cells = 0;
  std::uint32_t gravity_milli_g = 0;

  friend constexpr bool operator==(const EnvironmentV1 &,
                                   const EnvironmentV1 &) = default;
};

struct GeochemistryLawV1 final {
  std::uint32_t version = kSchemaVersionV1;
  std::uint64_t law_identity = 0;
  std::uint64_t generation_head = 0;
  std::uint64_t material_law_head = 0;
  std::uint8_t minimum_dimension = 4;
  std::uint8_t maximum_dimension = 12;
  std::uint16_t allowed_phase_mask = 0;
  std::array<std::uint16_t, 9U> phase_mask_by_dimension{};
  std::uint64_t maximum_mass_nano_u = 0;
  std::uint64_t maximum_absolute_charge_milli_electrons = 0;
  std::uint32_t maximum_stoichiometric_atoms = 0;
  std::uint16_t maximum_candidates = 0;
  std::uint16_t minimum_accessibility_permille = 0;
  std::uint32_t maximum_work_units = 0;
  std::uint32_t maximum_total_resource_yield_permille = 0;
  std::uint8_t require_resource_path = 1;
  std::uint8_t require_accessibility_cues = 1;
  std::uint16_t reserved = 0;

  friend constexpr bool operator==(const GeochemistryLawV1 &,
                                   const GeochemistryLawV1 &) = default;
};

struct GenerationKeyV1 final {
  std::uint32_t version = kSchemaVersionV1;
  std::uint64_t world_seed = 0;
  std::uint64_t domain_key = 0;
  std::uint64_t world_identity = 0;
  std::uint64_t chunk_identity = 0;
  std::uint8_t dimension = 0;
  std::uint8_t reserved0 = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint64_t registry_digest = 0;
  std::uint64_t history_digest = 0;
  std::uint64_t law_identity = 0;
  std::uint64_t law_generation = 0;

  friend constexpr bool operator==(const GenerationKeyV1 &,
                                   const GenerationKeyV1 &) = default;
};

struct CompositionCandidateV1 final {
  std::uint64_t identity = 0;
  std::uint64_t source_identity = 0;
  std::uint64_t material_identity = 0;
  std::uint64_t provenance_receipt = 0;
  CandidateSourceKindV1 source_kind = CandidateSourceKindV1::Element;
  PhaseV1 phase = PhaseV1::Solid;
  std::uint8_t term_count = 0;
  std::uint8_t hazard_severity = 0;
  std::uint16_t resource_mask = ResourceNoneV1;
  std::uint16_t hazard_mask = HazardNoneV1;
  std::uint16_t industry_mask = IndustryNoneV1;
  std::uint16_t accessibility_cue_mask = 0;
  std::array<CompositionTermV1, kMaximumCompositionTermsV1> terms{};
  std::uint64_t mass_nano_u = 0;
  std::int64_t net_charge_milli_electrons = 0;
  std::uint32_t stoichiometric_atom_count = 0;
  std::uint32_t resource_yield_permille = 0;
  std::uint16_t accessibility_permille = 0;
  std::uint16_t solvability_permille = 0;
  std::uint32_t rank_score_permille = 0;
  std::uint32_t reserved = 0;

  friend constexpr bool operator==(const CompositionCandidateV1 &,
                                   const CompositionCandidateV1 &) = default;
};

struct GenerationProvenanceV1 final {
  std::uint64_t generator_identity = kGeneratorIdentityV1;
  std::uint32_t generator_version = kGeneratorVersionV1;
  std::uint32_t schema_version = kSchemaVersionV1;
  GenerationKeyV1 key{};
  std::uint64_t environment_digest = 0;
  std::uint64_t history_head = 0;
  std::uint64_t registry_admission_receipt = 0;
  std::uint64_t material_law_head = 0;
  std::uint64_t seed_diversity_digest = 0;
  std::uint64_t provenance_digest = 0;

  friend constexpr bool operator==(const GenerationProvenanceV1 &,
                                   const GenerationProvenanceV1 &) = default;
};

struct GeochemistryCandidatePacketV1 final {
  std::uint32_t version = kSchemaVersionV1;
  std::uint8_t dimension = 0;
  std::uint8_t candidate_count = 0;
  std::uint16_t reserved = 0;
  std::uint16_t active_element_count = 0;
  std::uint16_t active_material_count = 0;
  std::uint16_t active_reaction_count = 0;
  std::uint16_t accessible_candidate_count = 0;
  std::uint16_t solvable_candidate_count = 0;
  std::uint16_t resource_candidate_count = 0;
  std::uint32_t sparse_element_visits = 0;
  std::uint32_t sparse_material_visits = 0;
  std::uint32_t sparse_reaction_visits = 0;
  std::uint32_t dense_reaction_pair_evaluations = 0;
  std::uint32_t work_units = 0;
  std::uint64_t mass_budget_used_nano_u = 0;
  std::uint64_t absolute_charge_budget_used_milli_electrons = 0;
  std::uint32_t stoichiometry_budget_used_atoms = 0;
  std::uint32_t resource_budget_used_permille = 0;
  std::uint16_t aggregate_accessibility_permille = 0;
  std::uint16_t aggregate_solvability_permille = 0;
  GenerationProvenanceV1 provenance{};
  std::array<CompositionCandidateV1, kMaximumCandidatesV1> candidates{};
  std::uint64_t packet_digest = 0;

  friend constexpr bool operator==(const GeochemistryCandidatePacketV1 &,
                                   const GeochemistryCandidatePacketV1 &) =
      default;
};

struct GenerationControlV1 final {
  const std::atomic_bool *cancel_requested = nullptr;
  std::uint32_t maximum_work_units = 0;
};

struct GeochemistryGenerationRequestV1 final {
  GenerationKeyV1 key{};
  const RegistryV1 *registry = nullptr;
  const CelestialHistoryV1 *history = nullptr;
  const EnvironmentV1 *environment = nullptr;
  const GeochemistryLawV1 *law = nullptr;
  GenerationControlV1 control{};
};

[[nodiscard]] std::uint64_t compute_registry_digest_v1(
    const RegistryV1 &registry) noexcept;
[[nodiscard]] std::uint64_t compute_history_digest_v1(
    const CelestialHistoryV1 &history) noexcept;
[[nodiscard]] std::uint64_t compute_environment_digest_v1(
    const EnvironmentV1 &environment) noexcept;
[[nodiscard]] std::uint64_t compute_generation_provenance_digest_v1(
    const GenerationProvenanceV1 &provenance) noexcept;
[[nodiscard]] std::uint64_t compute_packet_digest_v1(
    const GeochemistryCandidatePacketV1 &packet) noexcept;

void seal_registry_v1(RegistryV1 &registry) noexcept;
void seal_history_v1(CelestialHistoryV1 &history) noexcept;

[[nodiscard]] GeochemistryStatusV1 validate_registry_v1(
    const RegistryV1 &registry) noexcept;
[[nodiscard]] GeochemistryStatusV1 validate_history_v1(
    const CelestialHistoryV1 &history) noexcept;
[[nodiscard]] GeochemistryStatusV1 validate_law_v1(
    const GeochemistryLawV1 &law, std::uint8_t dimension) noexcept;
[[nodiscard]] GeochemistryStatusV1 validate_environment_v1(
    const EnvironmentV1 &environment) noexcept;
[[nodiscard]] GeochemistryStatusV1 validate_packet_v1(
    const GeochemistryCandidatePacketV1 &packet,
    const GeochemistryLawV1 &law) noexcept;

// Generation builds an entirely private packet and publishes it only after
// every invariant, budget, digest, accessibility, and solvability check has
// succeeded. On every non-Ready return, output is byte-for-byte unchanged.
[[nodiscard]] GeochemistryStatusV1 generate_candidates_v1(
    const GeochemistryGenerationRequestV1 &request,
    GeochemistryCandidatePacketV1 &output) noexcept;

static_assert(std::is_trivially_copyable_v<ElementRecordV1>);
static_assert(std::is_trivially_copyable_v<MaterialRecordV1>);
static_assert(std::is_trivially_copyable_v<ReactionRecordV1>);
static_assert(std::is_trivially_copyable_v<GeochemistryCandidatePacketV1>);
static_assert(sizeof(GeochemistryCandidatePacketV1) <=
              kMaximumCanonicalPacketBytesV1);

} // namespace latticewake::universe::worldgen::geochemistry::v1
