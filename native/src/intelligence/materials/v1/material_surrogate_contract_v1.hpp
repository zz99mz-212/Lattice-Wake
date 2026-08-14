#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Physics-informed material surrogates are proposal producers.  This contract
// owns neither Simulation state nor a model allocator, and it never treats a
// generated candidate as a law. Receipt provenance below is structurally
// checked but remains untrusted: v1 has no public authentication capability and
// can produce only UnverifiedProposal outputs. The reference implementation is
// an integer-only, fixed-capacity CPU stub; trained weights and device execution
// are deliberately outside this boundary.
namespace latticewake::intelligence::materials::v1 {

constexpr std::uint32_t kContractVersionV1 = 1U;
constexpr std::size_t kMaximumElementsV1 = 32U;
constexpr std::size_t kMaximumPhasesV1 = 16U;
constexpr std::size_t kMaximumUnitsV1 = 16U;
constexpr std::size_t kMaximumPropertiesV1 = 16U;
constexpr std::size_t kMaximumOracleBoundsV1 = 16U;
constexpr std::size_t kMaximumOraclePointsV1 = 8U;
constexpr std::uint32_t kMaximumDatasetSamplesV1 = 1'000'000'000U;
constexpr std::uint16_t kMaximumDatasetFeaturesV1 = 256U;
constexpr std::uint32_t kCompositionScalePpmV1 = 1'000'000U;
constexpr std::uint32_t kMaximumUncertaintyPpmV1 = 250'000U;
constexpr std::int64_t kMaximumEncodedMagnitudeV1 = 1'000'000'000LL;
constexpr std::uint64_t kReferenceWorkUnitsV1 = 4'096U;
constexpr std::uint32_t kReferenceScratchBytesV1 = 16U * 1024U;
constexpr std::uint16_t kReferenceWorkerCountV1 = 1U;
constexpr std::uint32_t kReferenceScratchBytesUsedV1 = 4U * 1024U;
constexpr std::uint32_t kReferenceRetainedBytesUsedV1 = 2U * 1024U;
constexpr std::size_t kMaximumCanonicalWireBytesV1 = 4U * 1024U;
// Pinned identity of the only fallback executable in this source version:
// oracle midpoint with table-endpoint clamping.
constexpr std::uint64_t kReferenceFallbackAlgorithmIdV1 =
    UINT64_C(0x4c574d4642310001);
constexpr std::uint32_t kReferenceFallbackAlgorithmVersionV1 = 1U;
constexpr std::uint64_t kReferenceFallbackContractDigestV1 =
    UINT64_C(0x8f64dca2e51b7903);

enum class StatusV1 : std::uint8_t {
  Ready = 0U,
  UnsupportedContractVersion,
  NonCanonicalSize,
  NonCanonicalHash,
  ReservedNonZero,
  CapacityExceeded,
  UnauthenticatedReceipt,
  InvalidReceipt,
  ReceiptKindMismatch,
  InvalidIdentifier,
  DuplicateOrUnsorted,
  UnknownElement,
  UnknownPhase,
  UnknownUnit,
  InvalidUnit,
  InvalidComposition,
  InvalidPhase,
  InvalidQuantity,
  InvalidApplicability,
  OutOfDomain,
  InvalidOracle,
  MissingOracleBound,
  InvalidFallback,
  InvalidRequest,
  Cancelled,
  DeadlineExceeded,
  InvalidResourceReceipt,
  ResourceExceeded,
  PropertyOutOfBounds,
  ConservationResidualExceeded,
  SymmetryResidualExceeded,
  ProposalReady,
  ExternalTrustRequired,
  FallbackRevoked,
  UncertaintyExceeded,
  MalformedWire,
  TrailingBytes,
};

enum class ReceiptAuthSchemeV1 : std::uint8_t {
  Unauthenticated = 0U,
  RegistryAttestationV1 = 1U,
};

enum class UnitDimensionV1 : std::uint8_t {
  Unknown = 0U,
  FractionPpm = 1U,
  TemperatureMicroKelvin = 2U,
  PressureMicroPascal = 3U,
  DensityMicroKilogramPerMetre3 = 4U,
  SpecificEnergyNanoJoulePerKilogram = 5U,
  GenericScalar = 6U,
};

enum class PhaseKindV1 : std::uint8_t {
  Solid = 1U,
  Liquid = 2U,
  Gas = 3U,
  Plasma = 4U,
  Mixed = 5U,
  Metastable = 6U,
};

enum class PropertyKindV1 : std::uint8_t {
  Density = 1U,
  Enthalpy = 2U,
  HeatCapacity = 3U,
  BulkModulus = 4U,
  ThermalConductivity = 5U,
  RefractiveIndex = 6U,
  AcousticImpedance = 7U,
  Emissivity = 8U,
};

enum class ThermodynamicAxisV1 : std::uint8_t {
  Temperature = 1U,
  Pressure = 2U,
  Density = 3U,
};

enum class OracleBoundKindV1 : std::uint8_t {
  Scalar = 1U,
  Table = 2U,
};

enum class InferencePathV1 : std::uint8_t {
  None = 0U,
  SurrogateStub = 1U,
  DeterministicFallback = 2U,
};

enum class TrustStateV1 : std::uint8_t {
  UnverifiedProposal = 0U,
  ExternallyVerified = 1U,
};

enum class ConservationInvariantKindV1 : std::uint8_t {
  CompositionClosurePpm = 1U,
};

enum class SymmetryInvariantKindV1 : std::uint8_t {
  OracleIntervalMidpointReflection = 1U,
};

struct ReceiptAuthV1 final {
  // Claimed provenance copied from an external registry envelope. Shape and
  // cross-pins are checked here; no field is authentication authority.
  ReceiptAuthSchemeV1 scheme = ReceiptAuthSchemeV1::Unauthenticated;
  std::array<std::uint8_t, 7U> reserved{};
  std::uint64_t trust_domain_id = 0U;
  std::uint64_t issuer_key_id = 0U;
  std::uint64_t verification_revision = 0U;
  std::uint64_t attestation_digest = 0U;
};

struct UnitDefinitionV1 final {
  std::uint32_t unit_id = 0U;
  std::uint32_t version = 0U;
  UnitDimensionV1 dimension = UnitDimensionV1::Unknown;
  std::array<std::uint8_t, 3U> reserved{};
  std::int64_t scale_numerator = 0;
  std::uint64_t scale_denominator = 0U;
};

struct SourceRegistryReceiptV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t law_generation = 0U;
  std::uint16_t element_count = 0U;
  std::uint16_t phase_count = 0U;
  std::uint16_t unit_count = 0U;
  std::uint16_t reserved0 = 0U;
  std::uint64_t source_digest = 0U;
  std::uint64_t law_digest = 0U;
  ReceiptAuthV1 auth{};
  std::array<std::uint32_t, kMaximumElementsV1> element_ids{};
  std::array<std::uint32_t, kMaximumPhasesV1> phase_ids{};
  std::array<UnitDefinitionV1, kMaximumUnitsV1> units{};
  std::array<std::uint64_t, 2U> reserved{};
};

struct DatasetRegistryReceiptV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t source_receipt_id = 0U;
  std::uint64_t source_receipt_revision = 0U;
  std::uint64_t source_receipt_hash = 0U;
  std::uint64_t source_content_digest = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t dataset_digest = 0U;
  std::uint64_t schema_digest = 0U;
  std::uint32_t sample_count = 0U;
  std::uint16_t feature_count = 0U;
  std::uint16_t reserved0 = 0U;
  ReceiptAuthV1 auth{};
  std::array<std::uint64_t, 2U> reserved{};
};

struct ApplicabilityDomainV1 final {
  std::uint8_t minimum_dimension = 0U;
  std::uint8_t maximum_dimension = 0U;
  std::array<std::uint8_t, 2U> reserved{};
  std::int64_t minimum_temperature = 0;
  std::int64_t maximum_temperature = 0;
  std::int64_t minimum_pressure = 0;
  std::int64_t maximum_pressure = 0;
  std::int64_t minimum_density = 0;
  std::int64_t maximum_density = 0;
};

struct PropertyDefinitionV1 final {
  std::uint32_t property_id = 0U;
  std::uint32_t unit_id = 0U;
  std::uint64_t maximum_property_uncertainty = 0U;
  PropertyKindV1 kind = PropertyKindV1::Density;
  std::uint8_t required = 0U;
  std::array<std::uint8_t, 2U> reserved{};
};

struct ModelRegistryReceiptV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t source_receipt_id = 0U;
  std::uint64_t source_receipt_revision = 0U;
  std::uint64_t source_receipt_hash = 0U;
  std::uint64_t source_content_digest = 0U;
  std::uint64_t dataset_receipt_id = 0U;
  std::uint64_t dataset_receipt_revision = 0U;
  std::uint64_t dataset_receipt_hash = 0U;
  std::uint64_t dataset_content_digest = 0U;
  std::uint64_t oracle_receipt_id = 0U;
  std::uint64_t oracle_receipt_revision = 0U;
  std::uint64_t oracle_receipt_hash = 0U;
  std::uint64_t oracle_content_digest = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t model_id = 0U;
  std::uint32_t model_version = 0U;
  std::uint64_t model_digest = 0U;
  std::uint64_t fallback_receipt_id = 0U;
  std::uint64_t fallback_receipt_revision = 0U;
  std::uint64_t fallback_receipt_hash = 0U;
  std::uint64_t fallback_algorithm_id = 0U;
  std::uint32_t fallback_algorithm_version = 0U;
  std::uint32_t reserved_fallback = 0U;
  std::uint64_t fallback_algorithm_digest = 0U;
  std::uint16_t property_count = 0U;
  std::uint16_t reserved0 = 0U;
  ConservationInvariantKindV1 conservation_kind =
      ConservationInvariantKindV1::CompositionClosurePpm;
  SymmetryInvariantKindV1 symmetry_kind =
      SymmetryInvariantKindV1::OracleIntervalMidpointReflection;
  std::uint32_t conservation_unit_id = 0U;
  std::uint32_t conservation_tolerance_ppm = 0U;
  std::uint32_t symmetry_property_id = 0U;
  std::uint32_t symmetry_unit_id = 0U;
  std::uint64_t symmetry_tolerance = 0U;
  ApplicabilityDomainV1 domain{};
  ReceiptAuthV1 auth{};
  std::array<PropertyDefinitionV1, kMaximumPropertiesV1> properties{};
  std::array<std::uint64_t, 2U> reserved{};
};

struct FallbackRegistryReceiptV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t source_receipt_id = 0U;
  std::uint64_t source_receipt_revision = 0U;
  std::uint64_t source_receipt_hash = 0U;
  std::uint64_t source_content_digest = 0U;
  std::uint64_t oracle_receipt_id = 0U;
  std::uint64_t oracle_receipt_revision = 0U;
  std::uint64_t oracle_receipt_hash = 0U;
  std::uint64_t oracle_content_digest = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t algorithm_id = 0U;
  std::uint32_t algorithm_version = 0U;
  std::uint32_t reserved0 = 0U;
  std::uint64_t algorithm_digest = 0U;
  std::uint64_t removal_generation = 0U;
  std::uint8_t available = 0U;
  std::uint8_t revoked = 0U;
  std::array<std::uint8_t, 6U> reserved1{};
  ReceiptAuthV1 auth{};
  std::array<std::uint64_t, 2U> reserved{};
};

struct OraclePointV1 final {
  std::int64_t coordinate = 0;
  std::int64_t lower = 0;
  std::int64_t upper = 0;
};

struct OracleBoundV1 final {
  std::uint32_t property_id = 0U;
  std::uint32_t unit_id = 0U;
  ThermodynamicAxisV1 axis = ThermodynamicAxisV1::Temperature;
  OracleBoundKindV1 kind = OracleBoundKindV1::Scalar;
  std::uint16_t point_count = 0U;
  std::array<std::uint8_t, 2U> reserved{};
  std::int64_t domain_lower = 0;
  std::int64_t domain_upper = 0;
  std::int64_t scalar_lower = 0;
  std::int64_t scalar_upper = 0;
  std::array<OraclePointV1, kMaximumOraclePointsV1> points{};
};

struct OracleRegistryReceiptV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t source_receipt_id = 0U;
  std::uint64_t source_receipt_revision = 0U;
  std::uint64_t source_receipt_hash = 0U;
  std::uint64_t source_content_digest = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t oracle_digest = 0U;
  std::uint16_t bound_count = 0U;
  std::uint16_t reserved0 = 0U;
  ReceiptAuthV1 auth{};
  std::array<OracleBoundV1, kMaximumOracleBoundsV1> bounds{};
  std::array<std::uint64_t, 2U> reserved{};
};

struct ComponentFractionV1 final {
  std::uint32_t element_id = 0U;
  std::uint32_t fraction_ppm = 0U;
  std::uint32_t uncertainty_ppm = 0U;
  std::uint32_t reserved = 0U;
};

struct CompositionV1 final {
  std::uint32_t fraction_unit_id = 0U;
  std::uint16_t component_count = 0U;
  std::uint16_t reserved0 = 0U;
  std::array<ComponentFractionV1, kMaximumElementsV1> components{};
};

struct PhaseStateV1 final {
  std::uint32_t phase_id = 0U;
  std::uint32_t fraction_unit_id = 0U;
  PhaseKindV1 kind = PhaseKindV1::Solid;
  std::array<std::uint8_t, 3U> reserved{};
  std::uint64_t law_generation = 0U;
  std::uint32_t fraction_ppm = 0U;
  std::uint32_t uncertainty_ppm = 0U;
};

struct QuantityV1 final {
  std::uint32_t unit_id = 0U;
  std::array<std::uint8_t, 4U> reserved{};
  std::int64_t value = 0;
  std::uint64_t uncertainty = 0U;
};

struct ThermodynamicStateV1 final {
  std::uint8_t dimension = 0U;
  std::array<std::uint8_t, 7U> reserved{};
  QuantityV1 temperature{};
  QuantityV1 pressure{};
  QuantityV1 density{};
};

struct MaterialInputV1 final {
  CompositionV1 composition{};
  PhaseStateV1 phase{};
  ThermodynamicStateV1 thermodynamics{};
};

struct ExactReceiptIdentityV1 final {
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t content_digest = 0U;
  std::uint64_t trust_domain_id = 0U;
  std::uint64_t issuer_key_id = 0U;
};

struct BundleIdentityV1 final {
  ExactReceiptIdentityV1 source{};
  ExactReceiptIdentityV1 dataset{};
  ExactReceiptIdentityV1 model{};
  ExactReceiptIdentityV1 oracle{};
  ExactReceiptIdentityV1 fallback{};
  std::uint64_t model_id = 0U;
  std::uint32_t model_version = 0U;
  std::uint32_t fallback_algorithm_version = 0U;
  std::uint64_t fallback_algorithm_id = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t law_digest = 0U;
};

// A successful bundle admission is an immutable copy of the four registry
// pins.  It is an evidence receipt for a future consumer, not a law or a
// Simulation handle.
struct AdmissionReceiptV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_hash = 0U;
  TrustStateV1 trust_state = TrustStateV1::UnverifiedProposal;
  std::array<std::uint8_t, 7U> reserved_trust{};
  BundleIdentityV1 identity{};
  std::uint16_t property_count = 0U;
  std::uint16_t reserved0 = 0U;
  std::array<std::uint64_t, 2U> reserved{};
};

struct AdmissionCancellationSnapshotV1 final {
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t receipt_digest = 0U;
  std::uint64_t trust_domain_id = 0U;
  std::uint64_t authority_id = 0U;
  std::uint64_t token_epoch = 0U;
  std::uint8_t cancelled = 0U;
  std::array<std::uint8_t, 7U> reserved{};
};

struct AdmissionDeadlineSnapshotV1 final {
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t receipt_digest = 0U;
  std::uint64_t trust_domain_id = 0U;
  std::uint64_t authority_id = 0U;
  std::uint64_t deadline_tick = 0U;
  std::uint8_t active = 0U;
  std::array<std::uint8_t, 7U> reserved{};
};

struct ResourceReceiptV1 final {
  std::uint64_t receipt_id = 0U;
  std::uint64_t revision = 0U;
  std::uint64_t receipt_digest = 0U;
  std::uint64_t trust_domain_id = 0U;
  std::uint64_t authority_id = 0U;
  std::uint64_t work_units_cap = 0U;
  std::uint32_t scratch_bytes_cap = 0U;
  std::uint32_t retained_bytes_cap = 0U;
  std::uint16_t worker_count = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

struct InferenceRequestV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t reserved0 = 0U;
  std::uint64_t request_id = 0U;
  std::uint64_t logical_tick = 0U;
  std::uint8_t allow_fallback = 0U;
  std::array<std::uint8_t, 7U> reserved{};
  AdmissionCancellationSnapshotV1 cancellation{};
  AdmissionDeadlineSnapshotV1 deadline{};
  ResourceReceiptV1 resources{};
};

struct PropertyCandidateV1 final {
  std::uint32_t property_id = 0U;
  std::uint32_t unit_id = 0U;
  std::int64_t value = 0;
  // These channels are dimensionally distinct and are never summed.
  std::uint64_t property_uncertainty = 0U;
  std::uint32_t composition_uncertainty_ppm = 0U;
  std::uint32_t phase_uncertainty_ppm = 0U;
  std::uint32_t axis_uncertainty_unit_id = 0U;
  std::uint32_t reserved0 = 0U;
  std::uint64_t axis_uncertainty = 0U;
  std::int64_t oracle_lower = 0;
  std::int64_t oracle_upper = 0;
  std::array<std::uint8_t, 8U> reserved{};
};

struct InvariantResidualV1 final {
  ConservationInvariantKindV1 conservation_kind =
      ConservationInvariantKindV1::CompositionClosurePpm;
  SymmetryInvariantKindV1 symmetry_kind =
      SymmetryInvariantKindV1::OracleIntervalMidpointReflection;
  std::array<std::uint8_t, 6U> reserved{};
  std::uint32_t conservation_unit_id = 0U;
  std::uint32_t conservation_residual_ppm = 0U;
  std::uint32_t symmetry_property_id = 0U;
  std::uint32_t symmetry_unit_id = 0U;
  std::uint64_t symmetry_residual = 0U;
};

struct ExecutionReceiptV1 final {
  std::uint64_t cancellation_receipt_id = 0U;
  std::uint64_t cancellation_revision = 0U;
  std::uint64_t cancellation_digest = 0U;
  std::uint64_t cancellation_trust_domain_id = 0U;
  std::uint64_t cancellation_authority_id = 0U;
  std::uint64_t cancellation_token_epoch = 0U;
  std::uint8_t admission_cancelled = 0U;
  std::uint64_t deadline_receipt_id = 0U;
  std::uint64_t deadline_revision = 0U;
  std::uint64_t deadline_digest = 0U;
  std::uint64_t deadline_trust_domain_id = 0U;
  std::uint64_t deadline_authority_id = 0U;
  std::uint64_t deadline_tick = 0U;
  std::uint8_t admission_deadline_active = 0U;
  std::uint64_t admission_logical_tick = 0U;
  std::uint64_t resource_receipt_id = 0U;
  std::uint64_t resource_revision = 0U;
  std::uint64_t resource_digest = 0U;
  std::uint64_t resource_trust_domain_id = 0U;
  std::uint64_t resource_authority_id = 0U;
  std::uint64_t work_units_cap = 0U;
  std::uint32_t scratch_bytes_cap = 0U;
  std::uint32_t retained_bytes_cap = 0U;
  std::uint64_t work_units_used = 0U;
  std::uint32_t scratch_bytes_used = 0U;
  std::uint32_t retained_bytes_used = 0U;
  std::uint16_t worker_count = 0U;
  std::array<std::uint8_t, 4U> reserved{};
};

struct InferenceOutputV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_hash = 0U;
  std::uint64_t request_id = 0U;
  std::uint64_t input_hash = 0U;
  std::uint64_t composition_sum_ppm = 0U;
  TrustStateV1 trust_state = TrustStateV1::UnverifiedProposal;
  InferencePathV1 path = InferencePathV1::None;
  std::uint8_t property_count = 0U;
  std::array<std::uint8_t, 5U> reserved0{};
  BundleIdentityV1 identity{};
  InvariantResidualV1 invariants{};
  ExecutionReceiptV1 execution{};
  std::array<PropertyCandidateV1, kMaximumPropertiesV1> properties{};
  std::array<std::uint64_t, 2U> reserved{};
};

struct CanonicalWireImageV1 final {
  std::uint32_t size = 0U;
  std::array<std::uint8_t, kMaximumCanonicalWireBytesV1> bytes{};
};

[[nodiscard]] std::uint32_t canonical_source_size(
    const SourceRegistryReceiptV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_source_hash(
    const SourceRegistryReceiptV1 &) noexcept;
void seal_source_receipt(SourceRegistryReceiptV1 &) noexcept;
[[nodiscard]] StatusV1 validate_source_receipt(
    const SourceRegistryReceiptV1 &) noexcept;

[[nodiscard]] std::uint32_t canonical_dataset_size(
    const DatasetRegistryReceiptV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_dataset_hash(
    const DatasetRegistryReceiptV1 &) noexcept;
void seal_dataset_receipt(DatasetRegistryReceiptV1 &) noexcept;
[[nodiscard]] StatusV1 validate_dataset_receipt(
    const DatasetRegistryReceiptV1 &) noexcept;

[[nodiscard]] std::uint32_t canonical_model_size(
    const ModelRegistryReceiptV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_model_hash(
    const ModelRegistryReceiptV1 &) noexcept;
void seal_model_receipt(ModelRegistryReceiptV1 &) noexcept;
[[nodiscard]] StatusV1 validate_model_receipt(
    const ModelRegistryReceiptV1 &) noexcept;

[[nodiscard]] std::uint32_t canonical_oracle_size(
    const OracleRegistryReceiptV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_oracle_hash(
    const OracleRegistryReceiptV1 &) noexcept;
void seal_oracle_receipt(OracleRegistryReceiptV1 &) noexcept;
[[nodiscard]] StatusV1 validate_oracle_receipt(
    const OracleRegistryReceiptV1 &) noexcept;

[[nodiscard]] std::uint32_t canonical_fallback_size(
    const FallbackRegistryReceiptV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_fallback_hash(
    const FallbackRegistryReceiptV1 &) noexcept;
void seal_fallback_receipt(FallbackRegistryReceiptV1 &) noexcept;
[[nodiscard]] StatusV1 validate_fallback_receipt(
    const FallbackRegistryReceiptV1 &) noexcept;

[[nodiscard]] StatusV1 validate_registry_bundle(
    const SourceRegistryReceiptV1 &, const DatasetRegistryReceiptV1 &,
    const ModelRegistryReceiptV1 &, const OracleRegistryReceiptV1 &,
    const FallbackRegistryReceiptV1 &) noexcept;

[[nodiscard]] std::uint32_t canonical_admission_size(
    const AdmissionReceiptV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_admission_hash(
    const AdmissionReceiptV1 &) noexcept;
[[nodiscard]] StatusV1 validate_admission_receipt(
    const AdmissionReceiptV1 &) noexcept;
// V1 emits an UnverifiedProposal and returns ProposalReady. It cannot return a
// trusted admission; validate_admission_receipt returns ExternalTrustRequired.
[[nodiscard]] StatusV1 admit_registry_bundle(
    const SourceRegistryReceiptV1 &, const DatasetRegistryReceiptV1 &,
    const ModelRegistryReceiptV1 &, const OracleRegistryReceiptV1 &,
    const FallbackRegistryReceiptV1 &, AdmissionReceiptV1 &) noexcept;

[[nodiscard]] StatusV1 validate_material_input(
    const SourceRegistryReceiptV1 &, const ModelRegistryReceiptV1 &,
    const MaterialInputV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_material_input_hash(
    const MaterialInputV1 &) noexcept;

[[nodiscard]] StatusV1 infer_material_candidate(
    const SourceRegistryReceiptV1 &, const DatasetRegistryReceiptV1 &,
    const ModelRegistryReceiptV1 &, const OracleRegistryReceiptV1 &,
    const FallbackRegistryReceiptV1 &, const MaterialInputV1 &,
    const InferenceRequestV1 &,
    InferenceOutputV1 &) noexcept;

[[nodiscard]] std::uint32_t canonical_output_size(
    const InferenceOutputV1 &) noexcept;
[[nodiscard]] std::uint64_t canonical_output_hash(
    const InferenceOutputV1 &) noexcept;
[[nodiscard]] StatusV1 validate_output(const InferenceOutputV1 &) noexcept;

[[nodiscard]] StatusV1 encode_admission_wire(
    const AdmissionReceiptV1 &, CanonicalWireImageV1 &) noexcept;
[[nodiscard]] StatusV1 decode_admission_wire(
    std::span<const std::uint8_t>, AdmissionReceiptV1 &) noexcept;
[[nodiscard]] StatusV1 encode_output_wire(
    const InferenceOutputV1 &, CanonicalWireImageV1 &) noexcept;
[[nodiscard]] StatusV1 decode_output_wire(
    std::span<const std::uint8_t>, InferenceOutputV1 &) noexcept;

} // namespace latticewake::intelligence::materials::v1
