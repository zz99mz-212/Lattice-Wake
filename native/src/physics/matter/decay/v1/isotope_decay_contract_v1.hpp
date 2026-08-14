#pragma once

// Isolated, data-driven isotope decay contract.
//
// This file intentionally contains no isotope database.  A caller supplies a
// reviewed catalog whose provenance and digest are pinned into the canonical
// state.  The contract is a bounded sparse observation/evolution lane; it does
// not own universe state and must be admitted by a simulation boundary before
// it can affect gameplay.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::physics::matter::decay::v1 {

inline constexpr std::uint32_t kIsotopeDecayContractVersionV1 = 1;
inline constexpr std::uint64_t kBranchScaleV1 = 1'000'000'000ULL;
inline constexpr std::uint64_t kPopulationScaleV1 = 1'000'000'000'000ULL;
inline constexpr std::uint64_t kAttosecondsPerSecondV1 = 1'000'000'000'000'000'000ULL;
inline constexpr std::size_t kMaximumCatalogRecordsV1 = 256;
inline constexpr std::size_t kMaximumDecayModesV1 = 8;
inline constexpr std::size_t kMaximumDaughtersV1 = 2;
inline constexpr std::size_t kMaximumEmissionsV1 = 8;
inline constexpr std::size_t kMaximumActiveIsotopesV1 = 128;
inline constexpr std::size_t kMaximumChainDepthV1 = 64;
inline constexpr std::uint64_t kDefaultWorkUnitsV1 = 1'000'000ULL;
inline constexpr std::uint64_t kMaximumSampleAtomsV1 = 1'000'000ULL;
inline constexpr std::size_t kSha256DigestBytesV1 = 32;
inline constexpr std::size_t kMaximumSourceLexicalBytesV1 = 64;
inline constexpr std::uint64_t kFixedPointScaleQ32V1 = 1ULL << 32U;
// Q63 keeps a complete [0,1] interval representable in uint64_t while all
// arithmetic remains portable integer arithmetic.
inline constexpr std::uint64_t kFixedPointScaleQ63V1 = 1ULL << 63U;
inline constexpr std::uint64_t kLnTwoQ63V1 = 6'393'154'322'601'327'829ULL;

enum class IsotopeStabilityStatusV1 : std::uint8_t {
  Stable = 1,
  Unstable = 2,
  Metastable = 3,
  Unknown = 4,
};

enum class DecayModeKindV1 : std::uint8_t {
  Alpha = 1,
  BetaMinus = 2,
  BetaPlus = 3,
  ElectronCapture = 4,
  IsomericTransition = 5,
  SpontaneousFission = 6,
  NeutronEmission = 7,
  ProtonEmission = 8,
  ClusterEmission = 9,
  Unknown = 10,
};

enum class EmissionKindV1 : std::uint8_t {
  Photon = 1,
  Electron = 2,
  Positron = 3,
  Neutrino = 4,
  Antineutrino = 5,
  Neutron = 6,
  Proton = 7,
  Alpha = 8,
  Recoil = 9,
  Unknown = 10,
};

enum class DecayEvaluationModeV1 : std::uint8_t {
  Expectation = 1,
  DeterministicSampled = 2,
  CoarseExpectation = 3,
};

enum class LifetimeOperatorV1 : std::uint8_t {
  Exact = 1,
  Approximate = 2,
  LowerBound = 3,
  UpperBound = 4,
  Interval = 5,
  Unknown = 6,
};

enum class LifetimeSourceKindV1 : std::uint8_t {
  HalfLife = 1,
  WidthDerived = 2,
  Unknown = 3,
};

enum class WidthRoundingModeV1 : std::uint8_t {
  Unspecified = 0,
  Exact = 1,
  Floor = 2,
  Ceiling = 3,
  Nearest = 4,
};

enum class NuclearExcitationKindV1 : std::uint8_t {
  Ground = 1,
  Metastable = 2,
  Excited = 3,
  Unknown = 4,
};

enum class NuclearEvidenceStatusV1 : std::uint8_t {
  Evaluated = 1,
  Estimated = 2,
  Bounded = 3,
  Unknown = 4,
};

enum class BranchMeasureV1 : std::uint8_t {
  NormalizedProbability = 1,
  RelativeEmissionIntensity = 2,
};

enum class DecaySolverKindV1 : std::uint8_t {
  None = 0,
  PortableSparseStep = 1,
  PortableContinuousEvent = 2,
};

enum class DecayStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  UnsupportedContractVersion,
  MissingIdentity,
  InvalidEnum,
  CapacityExceeded,
  InvalidProvenance,
  InvalidHalfLife,
  InvalidUncertainty,
  InvalidBranching,
  InvalidMode,
  InvalidDaughter,
  UnknownReference,
  ConservationViolation,
  InvalidEnergy,
  DuplicateOrUnsorted,
  NonCanonicalSize,
  NonCanonicalDigest,
  ReservedNonZero,
  InvalidCatalog,
  InvalidPopulation,
  ForeignCatalog,
  ForeignUniverse,
  ForeignWorld,
  StaleLaw,
  InvalidTimeInterval,
  TimeOverflow,
  WorkBudgetExceeded,
  SamplePopulationUnsupported,
  ArithmeticOverflow,
  EnergyBudgetMissing,
  EnergyBudgetExceeded,
  InvalidRandomIdentity,
  InvalidNuclearState,
  InvalidLifetimeReceipt,
  InvalidSourceCompleteness,
  MissingFissionYield,
  EventStorageExhausted,
  EventQueueOverflow,
  ChainDepthExceeded,
  SolverToleranceExceeded,
  CoarseReconciliationRequired,
  UnsupportedFissionDistribution,
};

// A duration is an exact non-negative decimal in SI seconds.  It is large
// enough for cosmological intervals while keeping conversion and overflow
// checks explicit.  It is not a host wall-clock duration.
struct DurationV1 final {
  std::uint64_t whole_seconds = 0;
  std::uint64_t attoseconds = 0;

  friend constexpr bool operator==(const DurationV1&, const DurationV1&) = default;
};

struct Sha256DigestV1 final {
  std::array<std::uint8_t, kSha256DigestBytesV1> bytes{};

  friend constexpr bool operator==(const Sha256DigestV1&, const Sha256DigestV1&) = default;
};

struct ProvenanceV1 final {
  // These values identify a reviewed external record, not a bundled dataset.
  std::uint64_t source_receipt_id = 0;
  std::uint32_t source_version = 0;
  std::uint64_t source_digest = 0;
  std::uint64_t review_receipt_id = 0;
  std::uint32_t review_version = 0;
  Sha256DigestV1 source_sha256{};
  Sha256DigestV1 legal_sha256{};
  Sha256DigestV1 parser_sha256{};
  Sha256DigestV1 review_sha256{};
  // V1 is explicitly a reviewed subset/chunk, never a completeness claim.
  std::uint64_t subset_id = 0;
  std::uint64_t chunk_id = 0;
  std::uint8_t completeness = 0;
  std::uint8_t rights_decision = 0;
  std::array<std::uint8_t, 6> reserved{};

  friend constexpr bool operator==(const ProvenanceV1&, const ProvenanceV1&) = default;
};

struct NuclearStateKeyV1 final {
  std::uint16_t atomic_number = 0;
  std::uint16_t nucleon_number = 0;
  NuclearExcitationKindV1 excitation_kind = static_cast<NuclearExcitationKindV1>(0);
  std::uint8_t metastable_ordinal = 0;
  NuclearEvidenceStatusV1 evidence = static_cast<NuclearEvidenceStatusV1>(0);
  std::int16_t spin_twice = 0;
  std::int8_t parity = 0;
  std::int8_t ionization_charge = 0;
  std::uint32_t excitation_energy_nev = 0;
  std::uint32_t excitation_lower_uncertainty_nev = 0;
  std::uint32_t excitation_upper_uncertainty_nev = 0;
  std::uint8_t source_lexical_length = 0;
  std::array<char, kMaximumSourceLexicalBytesV1> source_lexical_value{};
  std::uint64_t source_lexical_digest = 0;
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const NuclearStateKeyV1&,
                                   const NuclearStateKeyV1&) = default;
};

struct WidthLifetimeReceiptV1 final {
  std::uint64_t width_nev = 0;
  std::uint64_t planck_hbar_nev_attoseconds = 0;
  // Γ gives mean lifetime τ=ħ/Γ.  The canonical half-life used by the decay
  // solver is H=τ ln(2)=ħ ln(2)/Γ, with ln(2) pinned below.
  std::uint64_t ln2_q63 = 0;
  DurationV1 derived_half_life{};
  std::uint64_t unit_receipt_id = 0;
  std::uint64_t derivation_receipt_id = 0;
  std::uint64_t derivation_digest = 0;
  WidthRoundingModeV1 rounding_mode = WidthRoundingModeV1::Unspecified;
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const WidthLifetimeReceiptV1&,
                                   const WidthLifetimeReceiptV1&) = default;
};

struct LifetimeQuantityV1 final {
  DurationV1 nominal{};
  DurationV1 lower_uncertainty{};
  DurationV1 upper_uncertainty{};
  LifetimeOperatorV1 uncertainty_operator = static_cast<LifetimeOperatorV1>(0);
  LifetimeSourceKindV1 source_kind = static_cast<LifetimeSourceKindV1>(0);
  WidthLifetimeReceiptV1 width_receipt{};
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const LifetimeQuantityV1&,
                                   const LifetimeQuantityV1&) = default;
};

struct EmissionSpectrumReferenceV1 final {
  std::uint64_t spectrum_id = 0;
  std::uint32_t spectrum_version = 0;
  std::uint64_t spectrum_digest = 0;
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const EmissionSpectrumReferenceV1&,
                                   const EmissionSpectrumReferenceV1&) = default;
};

struct EmissionProductV1 final {
  EmissionKindV1 kind = static_cast<EmissionKindV1>(0);
  std::int16_t charge_units = 0;
  std::uint16_t nucleon_units = 0;
  std::uint32_t reserved0 = 0;
  // Nano-electron-volts are the canonical energy unit in V1.  The mode's
  // q-value equals the sum of these energies plus residual energy.
  std::uint64_t energy_nev = 0;
  // Relative line intensity is an observation weight only.  It is never
  // interpreted as a mode branch probability by this contract.
  std::uint32_t relative_intensity_nano = 0;
  EmissionSpectrumReferenceV1 spectrum{};

  friend constexpr bool operator==(const EmissionProductV1&,
                                   const EmissionProductV1&) = default;
};

struct FissionYieldReferenceV1 final {
  std::uint64_t distribution_id = 0;
  std::uint32_t distribution_version = 0;
  Sha256DigestV1 distribution_sha256{};
  std::uint16_t maximum_fragments = 0;
  std::uint16_t expected_fragment_charge_units = 0;
  std::uint32_t expected_fragment_nucleon_units = 0;
  std::uint64_t conservation_receipt_id = 0;
  std::uint8_t completeness = 0;
  std::array<std::uint8_t, 7> reserved{};

  friend constexpr bool operator==(const FissionYieldReferenceV1&,
                                   const FissionYieldReferenceV1&) = default;
};

struct DecayModeV1 final {
  std::uint32_t mode_id = 0;
  DecayModeKindV1 kind = static_cast<DecayModeKindV1>(0);
  std::uint8_t daughter_count = 0;
  std::uint8_t emission_count = 0;
  BranchMeasureV1 branch_measure = BranchMeasureV1::NormalizedProbability;
  std::uint8_t reserved_measure = 0;
  std::uint32_t branch_nano = 0;
  std::uint32_t relative_intensity_nano = 0;
  std::uint64_t branch_normalization_receipt_id = 0;
  std::array<std::uint32_t, kMaximumDaughtersV1> daughter_isotope_ids{};
  std::array<EmissionProductV1, kMaximumEmissionsV1> emissions{};
  FissionYieldReferenceV1 fission_yield{};
  std::uint64_t q_value_nev = 0;
  std::uint64_t residual_energy_nev = 0;
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const DecayModeV1&, const DecayModeV1&) = default;
};

struct IsotopeRecordV1 final {
  std::uint32_t isotope_id = 0;
  // Z and A are the nucleus' proton and nucleon counts.  They are deliberately
  // explicit so conservation does not depend on a periodic-table lookup.
  std::uint16_t atomic_number = 0;
  std::uint16_t nucleon_number = 0;
  IsotopeStabilityStatusV1 stability = static_cast<IsotopeStabilityStatusV1>(0);
  std::uint8_t decay_mode_count = 0;
  NuclearStateKeyV1 state_key{};
  DurationV1 half_life{};
  DurationV1 half_life_uncertainty{};
  LifetimeQuantityV1 lifetime{};
  ProvenanceV1 provenance{};
  std::array<DecayModeV1, kMaximumDecayModesV1> modes{};
  std::uint64_t record_digest = 0;
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const IsotopeRecordV1&, const IsotopeRecordV1&) = default;
};

struct IsotopeCatalogV1 final {
  std::uint32_t contract_version = kIsotopeDecayContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint16_t record_count = 0;
  std::uint16_t reserved0 = 0;
  ProvenanceV1 provenance{};
  std::array<IsotopeRecordV1, kMaximumCatalogRecordsV1> records{};
  std::array<std::uint64_t, 2> reserved{};
};

struct PopulationEntryV1 final {
  std::uint32_t isotope_id = 0;
  std::uint32_t reserved0 = 0;
  // Amount is atoms multiplied by kPopulationScaleV1.  Sampled mode requires
  // an integral atom count; expectation modes may retain fractional atoms.
  std::uint64_t population_units = 0;

  friend constexpr bool operator==(const PopulationEntryV1&,
                                   const PopulationEntryV1&) = default;
};

struct DecaySolverReceiptV1 final {
  std::uint32_t solver_version = kIsotopeDecayContractVersionV1;
  DecaySolverKindV1 solver_kind = DecaySolverKindV1::None;
  std::uint8_t repeated_root_handled = 0;
  std::uint8_t reconciliation_required = 0;
  std::uint32_t reachable_isotope_count = 0;
  std::uint64_t work_units = 0;
  // Population units are the canonical error/tolerance unit.  A zero bound
  // is reserved for an exact event result, not an omitted estimate.
  std::uint64_t error_bound_units = 0;
  std::uint64_t tolerance_units = 0;
  std::uint64_t receipt_digest = 0;

  friend constexpr bool operator==(const DecaySolverReceiptV1&,
                                   const DecaySolverReceiptV1&) = default;
};

struct DecayEventV1 final {
  DurationV1 elapsed{};
  std::uint32_t isotope_id = 0;
  // Root events start at depth zero.  Child scheduling is rejected once the
  // caller's maximum_chain_depth is crossed.
  std::uint16_t chain_depth = 0;
  std::uint16_t reserved1 = 0;
  std::uint32_t reserved0 = 0;
  std::uint64_t lineage_id = 0;
  std::uint64_t parent_event_id = 0;
  std::uint64_t event_id = 0;
  std::uint64_t purpose_id = 0;

  friend constexpr bool operator==(const DecayEventV1&, const DecayEventV1&) = default;
};

struct DecayEventStorageV1 final {
  std::span<DecayEventV1> events{};
};

struct PopulationStateV1 final {
  std::uint32_t contract_version = kIsotopeDecayContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t catalog_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t law_id = 0;
  std::uint64_t law_generation = 0;
  std::uint64_t universe_tick = 0;
  DurationV1 proper_time_elapsed{};
  std::uint16_t entry_count = 0;
  std::uint16_t reserved0 = 0;
  std::uint64_t declared_energy_budget_nev = 0;
  std::uint64_t emitted_energy_nev = 0;
  std::int64_t emitted_charge_units = 0;
  std::uint64_t emitted_nucleon_units = 0;
  DecaySolverReceiptV1 solver_receipt{};
  std::array<PopulationEntryV1, kMaximumActiveIsotopesV1> entries{};
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const PopulationStateV1&,
                                   const PopulationStateV1&) = default;
};

struct CanonicalTimeIntervalV1 final {
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t law_id = 0;
  std::uint64_t law_generation = 0;
  std::uint64_t universe_tick_start = 0;
  std::uint64_t universe_tick_end = 0;
  DurationV1 proper_time_delta{};
  std::uint64_t time_receipt_id = 0;
  std::uint64_t time_receipt_digest = 0;
  std::array<std::uint64_t, 2> reserved{};
};

struct DecayWorkBudgetV1 final {
  std::uint16_t maximum_active_isotopes = kMaximumActiveIsotopesV1;
  std::uint16_t maximum_chain_depth = kMaximumChainDepthV1;
  std::uint32_t reserved0 = 0;
  std::uint64_t maximum_work_units = kDefaultWorkUnitsV1;
  std::uint64_t maximum_sample_atoms = kMaximumSampleAtomsV1;
};

struct DecayAdvanceOptionsV1 final {
  DecayEvaluationModeV1 mode = DecayEvaluationModeV1::Expectation;
  std::uint8_t reserved0 = 0;
  std::uint16_t reserved1 = 0;
  DecayWorkBudgetV1 budget{};
  std::uint64_t random_domain_id = 0;
  std::uint64_t random_sequence = 0;
  // Coarse mode must declare an error envelope and reconciles against the
  // receipt digest supplied by the caller.  Zero tolerance is fail-closed.
  std::uint64_t requested_error_tolerance_units = 0;
  std::uint64_t expected_solver_receipt_digest = 0;
  DecayEventStorageV1 event_storage{};
  const std::atomic_bool* cancellation = nullptr;
};

struct DecayAdvanceResultV1 final {
  DecayStatusV1 status = DecayStatusV1::InvalidCatalog;
  std::uint64_t work_units = 0;
  std::uint64_t decayed_population_units = 0;
  std::uint64_t emitted_energy_nev = 0;
  std::uint64_t output_digest = 0;
  DecaySolverReceiptV1 solver_receipt{};
};

// Canonical field encoders are deliberately exposed so a content loader can
// pin the exact reviewed bytes without depending on native object layout.
[[nodiscard]] std::uint32_t canonical_isotope_size(const IsotopeRecordV1&) noexcept;
[[nodiscard]] std::uint64_t canonical_isotope_digest(const IsotopeRecordV1&) noexcept;
void seal_isotope(IsotopeRecordV1&) noexcept;

[[nodiscard]] std::uint32_t canonical_catalog_size(const IsotopeCatalogV1&) noexcept;
[[nodiscard]] std::uint64_t canonical_catalog_digest(const IsotopeCatalogV1&) noexcept;
void seal_catalog(IsotopeCatalogV1&) noexcept;

[[nodiscard]] std::uint32_t canonical_population_size(const PopulationStateV1&) noexcept;
[[nodiscard]] std::uint64_t canonical_population_digest(const PopulationStateV1&) noexcept;
void seal_population(PopulationStateV1&) noexcept;

[[nodiscard]] DecayStatusV1 validate_catalog(const IsotopeCatalogV1&) noexcept;
[[nodiscard]] DecayStatusV1 validate_population(const IsotopeCatalogV1&,
                                                 const PopulationStateV1&) noexcept;

// Computes a candidate entirely in bounded scratch storage and copies it to
// output only after all validation, conservation, and budget checks pass.  A
// cancellation flag is sampled at deterministic slice boundaries; it cannot
// publish a partially evolved state.
[[nodiscard]] DecayAdvanceResultV1 advance_decay(
    const IsotopeCatalogV1&, const PopulationStateV1&, const CanonicalTimeIntervalV1&,
    const DecayAdvanceOptionsV1&, PopulationStateV1& output) noexcept;

// Convenience overload for a non-racing admission decision.
[[nodiscard]] DecayAdvanceResultV1 advance_decay(
    const IsotopeCatalogV1&, const PopulationStateV1&, const CanonicalTimeIntervalV1&,
    DecayAdvanceOptionsV1 options, bool cancellation_requested,
    PopulationStateV1& output) noexcept;

}  // namespace latticewake::physics::matter::decay::v1
