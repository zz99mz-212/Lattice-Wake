#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::quantum {

// Source-local semantic contract. Native object layout is neither an ABI nor a
// save format; canonical sizes and hashes below encode fields explicitly.
constexpr std::uint32_t kQuantumContractVersion = 1;
constexpr std::uint64_t kProbabilityScaleNano = 1'000'000'000ULL;
constexpr std::uint64_t kMaximumNormalizationToleranceNano = 1'000'000ULL;
constexpr std::size_t kQuantumStratumCount = 8;
constexpr std::size_t kMaximumUnits = 8;
constexpr std::size_t kMaximumModels = 16;
constexpr std::size_t kMaximumObservables = 32;
constexpr std::size_t kMaximumInstruments = 16;
constexpr std::size_t kMaximumOutcomesPerInstrument = 16;
constexpr std::size_t kMaximumSparseEntries = 64;
constexpr std::size_t kMaximumReducedOutcomes = 16;
constexpr std::uint32_t kMaximumCanonicalManifestBytes = 64U * 1024U;

enum class QuantumTier : std::uint8_t {
  Q0ClassicalFallback = 0,
  Q1FewStateEffective = 1,
  Q2WaveMechanics = 2,
  Q3OpenQuantum = 3,
  Q4EffectiveManyBody = 4,
  Q5ScopedQuantumField = 5,
};

enum class QuantumStratum : std::uint8_t {
  Geometry = 0,
  Time = 1,
  Causality = 2,
  CelestialDynamics = 3,
  MatterAndFields = 4,
  Boundaries = 5,
  Actors = 6,
  Observation = 7,
};

enum class Applicability : std::uint8_t {
  Active = 0,
  CoarseGrained = 1,
  Negligible = 2,
  Unsupported = 3,
};

enum class NormalizationRule : std::uint8_t {
  Exact = 0,
  AbsoluteTolerance = 1,
};

enum class QuantumContractStatus : std::uint8_t {
  Ready = 0,
  UnsupportedContractVersion,
  NonCanonicalSize,
  NonCanonicalHash,
  ReservedNonZero,
  CapacityExceeded,
  InvalidEnum,
  InvalidIdentifier,
  DuplicateOrUnsorted,
  UnknownReference,
  StaleLaw,
  InvalidFallback,
  InvalidBudget,
  InvalidUnit,
  InvalidObservable,
  InvalidInstrument,
  IncompletePartition,
  OverlappingPartition,
  InvalidStateDimension,
  InvalidStateEntry,
  ProbabilityOutOfBounds,
  NormalizationFailed,
  CausalOrderViolation,
  InvalidRandomIdentity,
  InvalidSample,
  NoSignallingViolation,
};

struct UnitDefinitionV1 final {
  std::uint32_t unit_id = 0;
  std::uint32_t version = 0;
  std::uint64_t source_receipt_id = 0;
  std::int64_t scale_numerator = 0;
  std::uint64_t scale_denominator = 0;
  // SI base-dimension order: time, length, mass, current, temperature,
  // amount, luminous intensity.
  std::array<std::int8_t, 7> si_exponents{};
  std::uint8_t reserved0 = 0;
};

struct ModelBudgetV1 final {
  std::uint16_t basis_dimension_cap = 0;
  std::uint16_t sparse_entry_cap = 0;
  std::uint32_t retained_bytes_cap = 0;
  std::uint32_t scratch_bytes_cap = 0;
  std::uint64_t work_units_cap = 0;
};

struct QuantumModelDefinitionV1 final {
  std::uint32_t model_id = 0;
  std::uint32_t model_version = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t source_receipt_id = 0;
  std::uint64_t oracle_receipt_id = 0;
  std::uint32_t primary_unit_id = 0;
  std::uint32_t fallback_model_id = 0;
  QuantumTier tier = QuantumTier::Q0ClassicalFallback;
  NormalizationRule normalization_rule = NormalizationRule::Exact;
  std::array<Applicability, kQuantumStratumCount> applicability{};
  std::uint64_t normalization_tolerance_nano = 0;
  ModelBudgetV1 budget{};
  std::array<std::uint8_t, 6> reserved{};
};

struct ObservableDefinitionV1 final {
  std::uint32_t observable_id = 0;
  std::uint32_t observable_version = 0;
  std::uint32_t model_id = 0;
  std::uint32_t unit_id = 0;
  std::uint64_t law_generation_head = 0;
  // V1 instruments require declared Hermitian projective observables.
  std::uint8_t hermitian = 0;
  std::array<std::uint8_t, 7> reserved{};
};

struct ProjectiveOutcomeV1 final {
  std::uint32_t outcome_id = 0;
  std::uint32_t reserved0 = 0;
  // Bit i selects basis index i. The masks form a complete, disjoint
  // partition over the instrument's declared basis dimension.
  std::uint64_t basis_mask = 0;
};

struct ProjectiveInstrumentV1 final {
  std::uint32_t instrument_id = 0;
  std::uint32_t instrument_version = 0;
  std::uint32_t model_id = 0;
  std::uint32_t observable_id = 0;
  std::uint64_t law_generation_head = 0;
  std::uint16_t basis_dimension = 0;
  std::uint16_t outcome_count = 0;
  std::uint32_t reserved0 = 0;
  std::array<ProjectiveOutcomeV1, kMaximumOutcomesPerInstrument> outcomes{};
};

struct QuantumLawManifestV1 final {
  std::uint32_t contract_version = kQuantumContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_hash = 0;
  std::uint16_t unit_count = 0;
  std::uint16_t model_count = 0;
  std::uint16_t observable_count = 0;
  std::uint16_t instrument_count = 0;
  std::uint64_t manifest_generation_head = 0;
  std::array<UnitDefinitionV1, kMaximumUnits> units{};
  std::array<QuantumModelDefinitionV1, kMaximumModels> models{};
  std::array<ObservableDefinitionV1, kMaximumObservables> observables{};
  std::array<ProjectiveInstrumentV1, kMaximumInstruments> instruments{};
  std::array<std::uint64_t, 4> reserved{};
};

struct SparseProbabilityEntryV1 final {
  std::uint16_t basis_index = 0;
  std::uint16_t reserved0 = 0;
  std::uint32_t reserved1 = 0;
  std::uint64_t probability_nano = 0;
};

struct SparseProbabilityStateV1 final {
  std::uint32_t contract_version = kQuantumContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_hash = 0;
  std::uint32_t model_id = 0;
  std::uint32_t model_version = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t canonical_tick = 0;
  std::uint16_t basis_dimension = 0;
  std::uint16_t active_entry_count = 0;
  std::uint32_t retained_bytes = 0;
  std::uint32_t scratch_bytes = 0;
  std::uint32_t fallback_model_id = 0;
  std::uint64_t declared_work_units = 0;
  std::uint64_t precision_scale = kProbabilityScaleNano;
  std::array<SparseProbabilityEntryV1, kMaximumSparseEntries> entries{};
  std::array<std::uint64_t, 2> reserved{};
};

struct DeterministicSampleIdentityV1 final {
  std::uint64_t domain_id = 0;
  std::uint64_t stream_sequence = 0;
  std::uint64_t draw_index = 0;
  // Already supplied by the canonical random-stream owner. This contract does
  // not create, advance, or reroll random state.
  std::uint64_t draw_nano = 0;
};

struct MeasurementRequestV1 final {
  std::uint32_t contract_version = kQuantumContractVersion;
  std::uint32_t model_id = 0;
  std::uint32_t model_version = 0;
  std::uint32_t instrument_id = 0;
  std::uint32_t instrument_version = 0;
  std::uint32_t reserved0 = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t pre_state_hash = 0;
  std::uint64_t interaction_tick = 0;
  std::uint64_t causal_delivery_tick = 0;
  std::uint64_t measurement_event_id = 0;
  std::uint64_t apparatus_record_id = 0;
  DeterministicSampleIdentityV1 sample{};
  std::array<std::uint64_t, 2> reserved{};
};

struct MeasurementReceiptV1 final {
  std::uint32_t contract_version = kQuantumContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_hash = 0;
  std::uint32_t model_id = 0;
  std::uint32_t model_version = 0;
  std::uint32_t instrument_id = 0;
  std::uint32_t instrument_version = 0;
  std::uint32_t outcome_id = 0;
  std::uint32_t reserved0 = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t pre_state_hash = 0;
  std::uint64_t post_state_hash = 0;
  std::uint64_t outcome_probability_nano = 0;
  std::uint64_t interaction_tick = 0;
  std::uint64_t causal_delivery_tick = 0;
  std::uint64_t measurement_event_id = 0;
  std::uint64_t apparatus_record_id = 0;
  DeterministicSampleIdentityV1 sample{};
  std::array<std::uint64_t, 2> reserved{};
};

struct MeasurementCommitV1 final {
  SparseProbabilityStateV1 post_state{};
  MeasurementReceiptV1 receipt{};
};

struct ReducedProbabilityEntryV1 final {
  std::uint32_t outcome_id = 0;
  std::uint32_t reserved0 = 0;
  std::uint64_t probability_nano = 0;
};

struct ReducedDistributionV1 final {
  std::uint32_t contract_version = kQuantumContractVersion;
  std::uint32_t model_id = 0;
  std::uint32_t model_version = 0;
  std::uint32_t instrument_id = 0;
  std::uint64_t law_generation_head = 0;
  std::uint64_t observed_subsystem_id = 0;
  std::uint64_t canonical_tick = 0;
  std::uint16_t outcome_count = 0;
  std::array<std::uint8_t, 6> reserved0{};
  std::array<ReducedProbabilityEntryV1, kMaximumReducedOutcomes> outcomes{};
  std::array<std::uint64_t, 2> reserved{};
};

[[nodiscard]] std::uint32_t
canonical_manifest_size(const QuantumLawManifestV1 &manifest) noexcept;
[[nodiscard]] std::uint64_t
canonical_manifest_hash(const QuantumLawManifestV1 &manifest) noexcept;
void seal_manifest(QuantumLawManifestV1 &manifest) noexcept;

[[nodiscard]] std::uint32_t
canonical_state_size(const SparseProbabilityStateV1 &state) noexcept;
[[nodiscard]] std::uint64_t
canonical_state_hash(const SparseProbabilityStateV1 &state) noexcept;
void seal_state(SparseProbabilityStateV1 &state) noexcept;

[[nodiscard]] std::uint32_t
canonical_receipt_size(const MeasurementReceiptV1 &receipt) noexcept;
[[nodiscard]] std::uint64_t
canonical_receipt_hash(const MeasurementReceiptV1 &receipt) noexcept;
void seal_receipt(MeasurementReceiptV1 &receipt) noexcept;

[[nodiscard]] QuantumContractStatus
validate_manifest(const QuantumLawManifestV1 &manifest) noexcept;
[[nodiscard]] QuantumContractStatus
validate_state(const QuantumLawManifestV1 &manifest,
               const SparseProbabilityStateV1 &state) noexcept;
[[nodiscard]] QuantumContractStatus validate_measurement_request(
    const QuantumLawManifestV1 &manifest,
    const SparseProbabilityStateV1 &pre_state,
    const MeasurementRequestV1 &request) noexcept;
[[nodiscard]] QuantumContractStatus validate_measurement_receipt(
    const QuantumLawManifestV1 &manifest,
    const SparseProbabilityStateV1 &pre_state,
    const SparseProbabilityStateV1 &post_state,
    const MeasurementRequestV1 &request,
    const MeasurementReceiptV1 &receipt) noexcept;

// Transactional: output is assigned only after every validation, selection,
// post-state normalization, and receipt check succeeds.
[[nodiscard]] QuantumContractStatus commit_measurement(
    const QuantumLawManifestV1 &manifest,
    const SparseProbabilityStateV1 &pre_state,
    const MeasurementRequestV1 &request, MeasurementCommitV1 &output) noexcept;

[[nodiscard]] QuantumContractStatus validate_reduced_distribution(
    const QuantumLawManifestV1 &manifest,
    const ReducedDistributionV1 &distribution) noexcept;
[[nodiscard]] QuantumContractStatus validate_no_signalling(
    const QuantumLawManifestV1 &manifest,
    const ReducedDistributionV1 &before_remote_operation,
    const ReducedDistributionV1 &after_remote_operation) noexcept;

static_assert(sizeof(QuantumLawManifestV1) <= kMaximumCanonicalManifestBytes);
static_assert(std::is_standard_layout_v<QuantumLawManifestV1>);
static_assert(std::is_trivially_copyable_v<QuantumLawManifestV1>);
static_assert(std::is_standard_layout_v<SparseProbabilityStateV1>);
static_assert(std::is_trivially_copyable_v<SparseProbabilityStateV1>);
static_assert(std::is_standard_layout_v<MeasurementCommitV1>);
static_assert(std::is_trivially_copyable_v<MeasurementCommitV1>);

} // namespace latticewake::physics::quantum
