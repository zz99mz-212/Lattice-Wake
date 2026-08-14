#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::matter::registry::v1 {

// This is an E1, source-local ontology contract.  It deliberately contains
// no periodic-table data and no parser.  A reviewed scientific data migration
// supplies the records and their source digests; this contract only checks
// identity, provenance, units, references, composition, and conservation.
constexpr std::uint32_t kMatterRegistryContractVersionV1 = 1U;
constexpr std::uint16_t kMaximumEstablishedElementIdentitiesV1 = 118U;
constexpr std::size_t kMaximumElementsV1 =
    kMaximumEstablishedElementIdentitiesV1;
constexpr std::size_t kMaximumUnitsV1 = 32U;
constexpr std::size_t kMaximumIsotopesV1 = 256U;
constexpr std::size_t kMaximumIonsV1 = 64U;
constexpr std::size_t kMaximumLawExtensionsV1 = 16U;
constexpr std::size_t kMaximumMaterialsV1 = 32U;
constexpr std::size_t kMaximumTransformationsV1 = 64U;
constexpr std::size_t kMaximumPropertyReferencesV1 = 8U;
constexpr std::size_t kMaximumCompositionEntriesV1 = 16U;
constexpr std::size_t kMaximumPhaseRecordsV1 = 4U;
constexpr std::size_t kMaximumApplicabilityRangesV1 = 4U;
constexpr std::size_t kMaximumReactionTermsV1 = 16U;
constexpr std::int64_t kMaximumRationalNumeratorV1 = INT64_C(1'000'000'000);
constexpr std::uint64_t kMaximumRationalDenominatorV1 = UINT64_C(1'000'000'000);
constexpr std::size_t kMaximumRegistryRetainedBytesV1 = 2U * 1024U * 1024U;
constexpr std::size_t kMaximumValidationScratchBytesV1 = 32U * 1024U;

// DigestV1 carries an exact SHA-256 byte string.  This contract never invents,
// computes, or self-verifies those bytes; a future verifier-owned data lane
// must compare them against the exact imported source bytes.
struct DigestV1 final {
  std::array<std::uint8_t, 32> bytes{};
};

struct RationalV1 final {
  std::int64_t numerator = 0;
  std::uint64_t denominator = 1;
};

struct UncertaintyV1 final {
  RationalV1 absolute{};
  std::uint16_t confidence_per_mille = 0;
  std::uint16_t reserved0 = 0;
};

enum class DatasetScopeV1 : std::uint8_t {
  PinnedSubset = 1,
  AllEstablished = 2,
};

enum class UnitDimensionV1 : std::uint8_t {
  Length = 0,
  Mass = 1,
  Time = 2,
  Temperature = 3,
  Amount = 4,
  Charge = 5,
  LuminousIntensity = 6,
};

// QuantityKindV1 gives a unit its canonical dimensional meaning.  The
// dimension-vector validator rejects a name-only claim such as a mass or
// temperature unit whose SI exponent vector is dimensionless.
enum class QuantityKindV1 : std::uint8_t {
  Dimensionless = 1,
  Length = 2,
  Mass = 3,
  Time = 4,
  Temperature = 5,
  Amount = 6,
  Charge = 7,
  Pressure = 8,
  Density = 9,
  Energy = 10,
  Frequency = 11,
  StrainRate = 12,
  Velocity = 13,
  HeatCapacity = 14,
  ThermalConductivity = 15,
};

enum class PropertyKindV1 : std::uint8_t {
  Electronic = 1,
  Spectral = 2,
  Thermal = 3,
  Mechanical = 4,
  Nuclear = 5,
  Electromagnetic = 6,
  Biological = 7,
  Chemistry = 8,
};

enum class ConditionKindV1 : std::uint8_t {
  Temperature = 1,
  Pressure = 2,
  Density = 3,
  Energy = 4,
  Wavelength = 5,
  Frequency = 6,
  StrainRate = 7,
  Dimensionless = 8,
};

enum class IsotopeAbundanceContextV1 : std::uint8_t {
  Unspecified = 1,
  Terrestrial = 2,
  Cosmochemical = 3,
  SampleSpecific = 4,
  Synthetic = 5,
};

enum class MaterialKindV1 : std::uint8_t {
  Elemental = 1,
  Isotopic = 2,
  Molecule = 3,
  Compound = 4,
  Alloy = 5,
  Ceramic = 6,
  Polymer = 7,
  Solution = 8,
  Plasma = 9,
  Crystal = 10,
  Composite = 11,
  Biological = 12,
  Engineered = 13,
};

enum class PhaseKindV1 : std::uint8_t {
  Solid = 1,
  Liquid = 2,
  Gas = 3,
  Plasma = 4,
  Supercritical = 5,
  Amorphous = 6,
  Crystalline = 7,
};

enum class CompositionKindV1 : std::uint8_t {
  Element = 1,
  Isotope = 2,
  Ion = 3,
};

enum class ReactionKindV1 : std::uint8_t {
  Chemical = 1,
  PhaseChange = 2,
  Nuclear = 3,
  FictionalLawBound = 4,
};

enum class ConservationPolicyV1 : std::uint8_t {
  StrictAtomicAndCharge = 1,
  DeclaredBoundedExtension = 2,
};

enum class MatterRegistryStatusV1 : std::uint8_t {
  Ready = 0,
  UnsupportedContractVersion,
  ReservedNonZero,
  CapacityExceeded,
  InvalidIdentifier,
  InvalidEnum,
  InvalidDatasetDescriptor,
  IncompleteEstablishedDataset,
  MissingSourceDigest,
  MissingReviewReceipt,
  InvalidCanonicalSize,
  InvalidCanonicalDigest,
  DuplicateOrUnsorted,
  InvalidRational,
  InvalidUncertainty,
  UnknownUnit,
  InvalidUnit,
  UnknownElement,
  InvalidElement,
  UnknownIsotope,
  InvalidIsotope,
  UnknownIon,
  InvalidIon,
  InvalidCharge,
  InvalidPropertyReference,
  InvalidApplicabilityRange,
  UnknownLawExtension,
  InvalidLawExtension,
  InvalidMaterial,
  InvalidPhase,
  InvalidComposition,
  StoichiometryViolation,
  ChargeViolation,
  UnknownMaterial,
  InvalidTransformation,
  ConservationViolation,
  ArithmeticOverflow,
  ProposalOnly,
  ProvenanceUnverified,
  Cancelled,
};

struct UnitDefinitionV1 final {
  std::uint32_t unit_id = 0;
  std::uint32_t version = 0;
  std::uint64_t review_receipt_id = 0;
  std::uint64_t scale_numerator = 0;
  std::uint64_t scale_denominator = 0;
  QuantityKindV1 quantity = static_cast<QuantityKindV1>(0);
  // Exponent order is exactly UnitDimensionV1's seven base dimensions.
  // Dimensionless quantities have all-zero exponents.
  std::array<std::int8_t, 7> dimensions{};
  std::array<std::uint8_t, 7> reserved0{};
  DigestV1 source_digest{};
  std::array<std::uint8_t, 8> reserved1{};
};

struct ApplicabilityRangeV1 final {
  ConditionKindV1 condition = static_cast<ConditionKindV1>(0);
  std::uint8_t lower_inclusive = 0;
  std::uint8_t upper_inclusive = 0;
  std::uint8_t reserved0 = 0;
  std::uint32_t unit_id = 0;
  RationalV1 lower{};
  RationalV1 upper{};
};

struct PropertyReferenceV1 final {
  std::uint64_t property_id = 0;
  std::uint32_t version = 0;
  PropertyKindV1 kind = static_cast<PropertyKindV1>(0);
  QuantityKindV1 value_quantity = static_cast<QuantityKindV1>(0);
  std::uint16_t range_count = 0;
  std::uint32_t value_unit_id = 0;
  std::uint64_t model_id = 0;
  std::uint64_t review_receipt_id = 0;
  DigestV1 source_digest{};
  UncertaintyV1 uncertainty{};
  std::array<ApplicabilityRangeV1, kMaximumApplicabilityRangesV1> ranges{};
  std::array<std::uint8_t, 8> reserved1{};
};

struct ElementRecordV1 final {
  std::uint16_t atomic_number = 0;
  std::uint16_t reserved0 = 0;
  std::uint32_t revision = 0;
  std::uint64_t review_receipt_id = 0;
  std::uint32_t atomic_weight_unit_id = 0;
  std::uint16_t property_count = 0;
  std::uint8_t fictional = 0;
  std::uint8_t reserved1 = 0;
  RationalV1 standard_atomic_weight{};
  UncertaintyV1 atomic_weight_uncertainty{};
  DigestV1 source_digest{};
  std::array<PropertyReferenceV1, kMaximumPropertyReferencesV1> properties{};
  std::array<std::uint8_t, 8> reserved2{};
};

struct IsotopeRecordV1 final {
  std::uint64_t isotope_id = 0;
  std::uint16_t atomic_number = 0;
  std::uint16_t mass_number = 0;
  std::uint32_t revision = 0;
  std::uint64_t review_receipt_id = 0;
  std::uint32_t mass_unit_id = 0;
  std::uint16_t property_count = 0;
  IsotopeAbundanceContextV1 abundance_context =
      IsotopeAbundanceContextV1::Unspecified;
  std::uint8_t stable = 0;
  RationalV1 mass{};
  UncertaintyV1 mass_uncertainty{};
  RationalV1 abundance{};
  DigestV1 source_digest{};
  std::array<PropertyReferenceV1, kMaximumPropertyReferencesV1> properties{};
  std::array<std::uint8_t, 8> reserved{};
};

struct IonRecordV1 final {
  std::uint64_t ion_id = 0;
  std::uint16_t atomic_number = 0;
  std::uint16_t isotope_mass_number = 0;
  std::int16_t charge_e = 0;
  std::uint16_t electron_count = 0;
  std::uint32_t revision = 0;
  std::uint64_t review_receipt_id = 0;
  std::uint16_t property_count = 0;
  std::uint16_t reserved0 = 0;
  DigestV1 source_digest{};
  std::array<PropertyReferenceV1, kMaximumPropertyReferencesV1> properties{};
  std::array<std::uint8_t, 8> reserved1{};
};

struct LawExtensionV1 final {
  std::uint64_t extension_id = 0;
  std::uint32_t version = 0;
  std::uint64_t law_head = 0;
  ConservationPolicyV1 conservation_policy =
      static_cast<ConservationPolicyV1>(0);
  std::uint8_t preserves_element_identity = 0;
  std::uint8_t preserves_charge = 0;
  std::uint16_t reserved0 = 0;
  std::uint64_t review_receipt_id = 0;
  DigestV1 source_digest{};
  std::array<std::uint8_t, 8> reserved1{};
};

struct CompositionEntryV1 final {
  CompositionKindV1 kind = static_cast<CompositionKindV1>(0);
  std::uint8_t reserved0 = 0;
  std::uint16_t atomic_number = 0;
  std::uint16_t isotope_mass_number = 0;
  std::uint16_t reserved1 = 0;
  std::uint64_t species_id = 0;
  RationalV1 stoichiometric_amount{};
};

struct PhaseRecordV1 final {
  std::uint64_t phase_id = 0;
  PhaseKindV1 kind = static_cast<PhaseKindV1>(0);
  std::uint8_t reserved0 = 0;
  std::uint16_t condition_count = 0;
  std::uint16_t property_count = 0;
  std::uint64_t review_receipt_id = 0;
  DigestV1 source_digest{};
  std::array<ApplicabilityRangeV1, kMaximumApplicabilityRangesV1> conditions{};
  std::array<PropertyReferenceV1, kMaximumPropertyReferencesV1> properties{};
  std::array<std::uint8_t, 8> reserved1{};
};

struct MaterialRecordV1 final {
  std::uint64_t material_id = 0;
  MaterialKindV1 kind = static_cast<MaterialKindV1>(0);
  std::uint8_t fictional = 0;
  std::uint16_t composition_count = 0;
  std::uint16_t phase_count = 0;
  std::uint16_t property_count = 0;
  std::uint16_t reserved0 = 0;
  std::uint64_t law_extension_id = 0;
  std::uint64_t review_receipt_id = 0;
  RationalV1 declared_charge_e{};
  DigestV1 source_digest{};
  std::array<CompositionEntryV1, kMaximumCompositionEntriesV1> composition{};
  std::array<PhaseRecordV1, kMaximumPhaseRecordsV1> phases{};
  std::array<PropertyReferenceV1, kMaximumPropertyReferencesV1> properties{};
  std::array<std::uint8_t, 8> reserved1{};
};

struct ReactionTermV1 final {
  std::uint64_t material_id = 0;
  RationalV1 coefficient{};
};

struct TransformationRecordV1 final {
  std::uint64_t transformation_id = 0;
  std::uint32_t version = 0;
  ReactionKindV1 kind = static_cast<ReactionKindV1>(0);
  std::uint8_t reserved0 = 0;
  std::uint16_t reactant_count = 0;
  std::uint16_t product_count = 0;
  std::uint64_t law_extension_id = 0;
  std::uint64_t review_receipt_id = 0;
  DigestV1 source_digest{};
  std::array<ReactionTermV1, kMaximumReactionTermsV1> reactants{};
  std::array<ReactionTermV1, kMaximumReactionTermsV1> products{};
  std::array<std::uint8_t, 8> reserved1{};
};

// MatterRegistryV1 is caller-owned retained storage, not validation scratch.
// Production integration should allocate long-lived candidate/output objects
// from its bounded content arena.  admit_registry_v1 does not make a complete
// automatic-storage copy.
struct MatterRegistryV1 final {
  std::uint32_t contract_version = kMatterRegistryContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t registry_id = 0;
  std::uint64_t generation = 0;
  DatasetScopeV1 dataset_scope = static_cast<DatasetScopeV1>(0);
  std::uint8_t reserved0 = 0;
  std::uint16_t established_element_count = 0;
  std::uint32_t reviewed_date_yyyymmdd = 0;
  DigestV1 dataset_source_digest{};
  std::uint16_t unit_count = 0;
  std::uint16_t element_count = 0;
  std::uint16_t isotope_count = 0;
  std::uint16_t ion_count = 0;
  std::uint16_t law_extension_count = 0;
  std::uint16_t material_count = 0;
  std::uint16_t transformation_count = 0;
  std::uint16_t reserved1 = 0;
  std::array<UnitDefinitionV1, kMaximumUnitsV1> units{};
  std::array<ElementRecordV1, kMaximumElementsV1> elements{};
  std::array<IsotopeRecordV1, kMaximumIsotopesV1> isotopes{};
  std::array<IonRecordV1, kMaximumIonsV1> ions{};
  std::array<LawExtensionV1, kMaximumLawExtensionsV1> law_extensions{};
  std::array<MaterialRecordV1, kMaximumMaterialsV1> materials{};
  std::array<TransformationRecordV1, kMaximumTransformationsV1>
      transformations{};
  std::array<std::uint64_t, 4> reserved2{};
};

inline constexpr std::size_t kMatterRegistryRetainedBytesV1 =
    sizeof(MatterRegistryV1);

using CancellationPollV1 = bool (*)(void *context) noexcept;

struct CancellationTokenV1 final {
  CancellationPollV1 poll = nullptr;
  void *context = nullptr;
};

// A future verifier-owned module may issue this receipt only after hashing the
// exact canonical registry bytes and source manifest.  No function in this E1
// proposal contract creates, accepts, or promotes this receipt.
struct VerifiedRegistryReceiptV1 final {
  std::uint32_t contract_version = kMatterRegistryContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t registry_id = 0;
  std::uint64_t generation = 0;
  std::uint32_t reviewed_date_yyyymmdd = 0;
  std::uint32_t reserved0 = 0;
  DigestV1 registry_bytes_sha256{};
  DigestV1 dataset_source_sha256{};
  DigestV1 source_manifest_sha256{};
  std::uint64_t issuer_id = 0;
  std::uint64_t issuer_generation = 0;
  DigestV1 trust_root_sha256{};
  DigestV1 receipt_sha256{};
  std::array<std::uint8_t, 16> reserved1{};
};

[[nodiscard]] std::uint32_t
canonical_registry_size_v1(const MatterRegistryV1 &registry) noexcept;
// A deterministic FNV-1a corruption/index key, never provenance or trust.
[[nodiscard]] std::uint64_t
canonical_registry_digest_v1(const MatterRegistryV1 &registry) noexcept;
void seal_registry_v1(MatterRegistryV1 &registry) noexcept;

// Structural/scientific proposal validation does not claim that provenance
// was externally reviewed.  A fully valid proposal returns ProposalOnly, not
// Ready.  No caller-supplied receipt, callback, issuer, domain, or trust root
// can promote it through this API.
[[nodiscard]] MatterRegistryStatusV1 validate_registry_structure_v1(
    const MatterRegistryV1 &registry,
    CancellationTokenV1 cancellation = {}) noexcept;

// Fail-closed admission placeholder.  A valid proposal returns
// ProvenanceUnverified and output remains byte-for-byte unchanged.  A future
// verifier-owned module must perform SHA-256/source/trust verification and own
// any successful copy-commit API; ordinary callers cannot inject that seam.
[[nodiscard]] MatterRegistryStatusV1 admit_registry_v1(
    const MatterRegistryV1 &candidate, CancellationTokenV1 cancellation,
    MatterRegistryV1 &output) noexcept;

static_assert(std::is_standard_layout_v<DigestV1>);
static_assert(std::is_trivially_copyable_v<DigestV1>);
static_assert(sizeof(DigestV1) == 32U);
static_assert(std::is_standard_layout_v<MatterRegistryV1>);
static_assert(std::is_trivially_copyable_v<MatterRegistryV1>);
static_assert(sizeof(MatterRegistryV1) <= kMaximumRegistryRetainedBytesV1);

} // namespace latticewake::physics::matter::registry::v1
