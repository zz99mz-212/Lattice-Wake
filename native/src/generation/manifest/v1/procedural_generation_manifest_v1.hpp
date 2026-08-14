#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "content/catalog/catalog.hpp"

// This contract is the deterministic proposal boundary for the procedural
// foundry. It emits seeds and unverified declarations, not world entities or
// admission evidence. A downstream generator must pass its executed candidate
// through external catalog, legal, gameplay, and execution validators before
// anything can become canonical state.
namespace latticewake::generation::manifest::v1 {

// E1 intentionally has no issuer. These deleted capability types reserve the
// validator-owned seam without giving callers a constructible token or a
// callback they can replace. Both validation entry points fail closed until a
// later integration version is implemented by the validator owner.
namespace authority {
class ValidatorAdmissionCapabilityV1 final {
public:
  ValidatorAdmissionCapabilityV1() = delete;
  ValidatorAdmissionCapabilityV1(const ValidatorAdmissionCapabilityV1 &) =
      delete;
};

class GeneratorExecutionVerifierCapabilityV1 final {
public:
  GeneratorExecutionVerifierCapabilityV1() = delete;
  GeneratorExecutionVerifierCapabilityV1(
      const GeneratorExecutionVerifierCapabilityV1 &) = delete;
};
} // namespace authority

constexpr std::uint32_t kProceduralGenerationManifestVersionV1 = 1U;
constexpr std::size_t kProceduralDomainCountV1 = 40U;
constexpr std::size_t kMaximumSparseItemsV1 = 4'096U;
constexpr std::size_t kMaximumEmittedItemsV1 = 4'096U;
constexpr std::size_t kMaximumSparseRelationsV1 = 8'192U;
constexpr std::uint16_t kMaximumObservedFanoutV1 = 64U;
constexpr std::uint64_t kMaximumDeclaredWorkUnitsV1 = 16'384U;
constexpr std::uint64_t kSparseComplexityOverheadV1 = 1'024U;
constexpr std::size_t kMaximumCanonicalManifestBytesV1 = 16U * 1024U;

enum class DimensionV1 : std::uint8_t {
  D4 = 4U,
  D5 = 5U,
  D6 = 6U,
  D7 = 7U,
  D8 = 8U,
  D9 = 9U,
  D10 = 10U,
  D11 = 11U,
  D12 = 12U,
};

// The numeric order is a wire-format identity.  Do not insert an item in the
// middle; append a new version if the procedural namespace must change.
enum class ProceduralDomainV1 : std::uint8_t {
  WorldD4 = 0U,
  WorldD5 = 1U,
  WorldD6 = 2U,
  WorldD7 = 3U,
  WorldD8 = 4U,
  WorldD9 = 5U,
  WorldD10 = 6U,
  WorldD11 = 7U,
  WorldD12 = 8U,
  Topology = 9U,
  Habitats = 10U,
  Resources = 11U,
  Climate = 12U,
  Materials = 13U,
  MobiusColorField = 14U,
  AudioTimbre = 15U,
  ActorsEmbodiments = 16U,
  Factions = 17U,
  LoreEvents = 18U,
  Bosses = 19U,
  Loot = 20U,
  AccessibilityVariants = 21U,
  CelestialSystems = 22U,
  Terrain = 23U,
  HydrologyAtmosphere = 24U,
  Ecology = 25U,
  SettlementsCultures = 26U,
  Quests = 27U,
  RouteNetworks = 28U,
  PortalsFountains = 29U,
  Abilities = 30U,
  Encounters = 31U,
  Relationships = 32U,
  Scars = 33U,
  DialogueFacts = 34U,
  MusicAcoustics = 35U,
  AnimationVariants = 36U,
  TrainingCurricula = 37U,
  Observation = 38U,
  TimeCausality = 39U,
  Count = kProceduralDomainCountV1,
};

enum class SparseComplexityV1 : std::uint8_t {
  SublinearSparse = 1U,
  LinearSparse = 2U,
};

enum class ManifestStatusV1 : std::uint8_t {
  Ready = 0U,
  Cancelled,
  InvalidRequest,
  InvalidCatalog,
  CatalogDigestMismatch,
  MissingValidation,
  InvalidDomain,
  ComplexityRejected,
  CapacityExceeded,
  MobiusBindingRejected,
  NonCanonicalDigest,
  InvalidHardwareVariant,
};

[[nodiscard]] constexpr bool is_dimension_v1(std::uint8_t value) noexcept {
  return value >= 4U && value <= 12U;
}

[[nodiscard]] constexpr bool is_world_domain_v1(
    ProceduralDomainV1 domain) noexcept {
  return static_cast<std::uint8_t>(domain) <=
         static_cast<std::uint8_t>(ProceduralDomainV1::WorldD12);
}

[[nodiscard]] constexpr ProceduralDomainV1 world_domain_for_dimension_v1(
    DimensionV1 dimension) noexcept {
  switch (dimension) {
  case DimensionV1::D4:
    return ProceduralDomainV1::WorldD4;
  case DimensionV1::D5:
    return ProceduralDomainV1::WorldD5;
  case DimensionV1::D6:
    return ProceduralDomainV1::WorldD6;
  case DimensionV1::D7:
    return ProceduralDomainV1::WorldD7;
  case DimensionV1::D8:
    return ProceduralDomainV1::WorldD8;
  case DimensionV1::D9:
    return ProceduralDomainV1::WorldD9;
  case DimensionV1::D10:
    return ProceduralDomainV1::WorldD10;
  case DimensionV1::D11:
    return ProceduralDomainV1::WorldD11;
  case DimensionV1::D12:
    return ProceduralDomainV1::WorldD12;
  }
  return ProceduralDomainV1::Count;
}

[[nodiscard]] constexpr std::size_t domain_index_v1(
    ProceduralDomainV1 domain) noexcept {
  return static_cast<std::size_t>(domain);
}

// A declaration is untrusted proposal telemetry supplied by each foundry
// generator. These values receive bounded consistency checks only; they are
// not evidence that a generator avoided dense D-dimensional enumeration.
struct DomainDeclarationV1 final {
  std::uint32_t declared_active_sparse_item_count = 0U;
  std::uint32_t declared_visited_sparse_item_count = 0U;
  std::uint32_t declared_emitted_item_count = 0U;
  std::uint32_t declared_emitted_relation_count = 0U;
  std::uint64_t declared_work_units = 0U;
  std::uint64_t topology_generation = 0U;
  std::uint64_t child_generation = 0U;
  // Only the Möbius color field has two child streams.  They identify the
  // spectral and spatial codec children independently.
  std::uint64_t spectral_generation = 0U;
  std::uint64_t spatial_generation = 0U;
  // AudioTimbre has separate child generations for spectral and spatial
  // synthesis.  They are not aliases of the color-field children above.
  std::uint64_t audio_spectral_generation = 0U;
  std::uint64_t audio_spatial_generation = 0U;
  SparseComplexityV1 complexity = SparseComplexityV1::LinearSparse;
  std::uint16_t declared_maximum_observed_fanout = 0U;
  std::uint8_t reserved = 0U;

  friend constexpr bool operator==(const DomainDeclarationV1 &,
                                   const DomainDeclarationV1 &) = default;
};

// Catalog bytes are structurally checked and digested for proposal identity.
// This is not catalog/legal/gameplay admission.
struct CatalogProposalSourceV1 final {
  const content::catalog::Catalog *catalog = nullptr;
  std::uint64_t expected_catalog_digest = 0U;
  std::uint32_t expected_content_generation = 0U;
  std::uint8_t reserved = 0U;
};

struct ProceduralGenerationManifestRequestV1 final {
  std::uint32_t version = kProceduralGenerationManifestVersionV1;
  DimensionV1 active_dimension = DimensionV1::D4;
  std::uint8_t reserved0 = 0U;
  std::uint16_t reserved1 = 0U;
  std::uint64_t universe_seed = 0U;
  std::uint64_t universe_identity = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t generator_identity = 0U;
  std::uint64_t generator_version = 0U;
  std::uint64_t accepted_candidate_index = 0U;
  CatalogProposalSourceV1 catalog_source{};
  std::array<DomainDeclarationV1, kProceduralDomainCountV1> domains{};
  const std::atomic_bool *cancel_requested = nullptr;
};

struct DomainSeedReceiptV1 final {
  ProceduralDomainV1 domain = ProceduralDomainV1::WorldD4;
  SparseComplexityV1 complexity = SparseComplexityV1::LinearSparse;
  std::uint16_t declared_maximum_observed_fanout = 0U;
  std::uint8_t reserved = 0U;
  std::uint32_t declared_active_sparse_item_count = 0U;
  std::uint32_t declared_visited_sparse_item_count = 0U;
  std::uint32_t declared_emitted_item_count = 0U;
  std::uint32_t declared_emitted_relation_count = 0U;
  std::uint64_t declared_work_units = 0U;
  std::uint64_t topology_generation = 0U;
  std::uint64_t child_generation = 0U;
  std::uint64_t spectral_generation = 0U;
  std::uint64_t spatial_generation = 0U;
  std::uint64_t audio_spectral_generation = 0U;
  std::uint64_t audio_spatial_generation = 0U;
  std::uint64_t domain_seed = 0U;
  std::uint64_t source_namespace_digest = 0U;
  std::uint64_t receipt_digest = 0U;
};

struct ProposalReceiptV1 final {
  std::uint64_t catalog_digest = 0U;
  std::uint32_t content_generation = 0U;
  std::uint8_t catalog_shape_validated = 0U;
  std::uint8_t execution_telemetry_unverified = 1U;
  std::uint8_t proposal_only = 1U;
  std::uint8_t reserved = 0U;
  std::uint64_t proposal_digest = 0U;
};

// The Möbius binding is a presentation/codec child contract.  It has one
// half-twist and a seam orientation reversal in both the spectral and spatial
// parameterizations.  It never changes canonical world topology or gameplay.
struct MobiusCodecBindingV1 final {
  std::uint32_t version = kProceduralGenerationManifestVersionV1;
  std::uint8_t half_twist_count = 1U;
  std::uint8_t orientation_reversal = 1U;
  std::uint8_t seam_identification = 1U;
  std::uint8_t reserved = 0U;
  std::uint64_t topology_generation = 0U;
  std::uint64_t color_generation = 0U;
  std::uint64_t spectral_generation = 0U;
  std::uint64_t spatial_generation = 0U;
  std::uint64_t audio_spectral_generation = 0U;
  std::uint64_t audio_spatial_generation = 0U;
  std::uint64_t audio_timbre_generation = 0U;
  std::uint64_t video_spectral_seed = 0U;
  std::uint64_t video_spatial_seed = 0U;
  std::uint64_t audio_spectral_seed = 0U;
  std::uint64_t audio_spatial_seed = 0U;
  // Aliases retained in the receipt for consumers that treat the video
  // spectral/spatial streams as the primary colour-field pair.
  std::uint64_t spectral_seed = 0U;
  std::uint64_t spatial_seed = 0U;
  std::uint64_t audio_timbre_seed = 0U;
  std::uint64_t binding_digest = 0U;
};

struct ProceduralGenerationManifestV1 final {
  std::uint32_t version = kProceduralGenerationManifestVersionV1;
  DimensionV1 active_dimension = DimensionV1::D4;
  std::uint8_t proposal_only = 1U;
  std::uint8_t canonical_state = 0U;
  std::uint8_t runtime_asset = 0U;
  std::uint8_t catalog_promotion = 0U;
  std::uint16_t reserved = 0U;
  std::uint64_t universe_seed = 0U;
  std::uint64_t universe_identity = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t generator_identity = 0U;
  std::uint64_t generator_version = 0U;
  std::uint64_t accepted_candidate_index = 0U;
  ProposalReceiptV1 proposal{};
  std::array<DomainSeedReceiptV1, kProceduralDomainCountV1> domains{};
  MobiusCodecBindingV1 mobius{};
  std::uint64_t manifest_digest = 0U;
};

// Canonical bytes are an explicit little-endian field stream. Padding and
// pointer values are never serialized or compared. The final u64 is the
// self-authenticating digest over the preceding body.
struct CanonicalManifestBytesV1 final {
  std::array<std::byte, kMaximumCanonicalManifestBytesV1> bytes{};
  std::size_t size = 0U;
};

// Hardware capacity is a noncanonical presentation request.  It can change
// density and LOD only; it is intentionally not a field of the generation
// key or manifest digest.
struct HardwareScalingRequestV1 final {
  std::uint32_t density_permyriad = 0U;
  std::uint8_t lod_level = 0U;
  std::uint8_t reserved = 0U;
  std::uint16_t reserved2 = 0U;
  std::uint64_t hardware_identity = 0U;
  const std::atomic_bool *cancel_requested = nullptr;
};

struct HardwarePresentationVariantV1 final {
  std::uint32_t density_permyriad = 0U;
  std::uint8_t lod_level = 0U;
  std::uint8_t reserved = 0U;
  std::uint16_t reserved2 = 0U;
  std::uint64_t source_manifest_digest = 0U;
  std::uint64_t hardware_identity = 0U;
  std::uint64_t variant_digest = 0U;
};

[[nodiscard]] DomainDeclarationV1 default_domain_declaration_v1() noexcept;

[[nodiscard]] std::uint64_t compute_proposal_receipt_digest_v1(
    const ProposalReceiptV1 &receipt) noexcept;
[[nodiscard]] std::uint64_t compute_domain_receipt_digest_v1(
    const DomainSeedReceiptV1 &receipt) noexcept;
[[nodiscard]] std::uint64_t compute_mobius_binding_digest_v1(
    const MobiusCodecBindingV1 &binding) noexcept;
[[nodiscard]] std::uint64_t compute_procedural_manifest_digest_v1(
    const ProceduralGenerationManifestV1 &manifest) noexcept;
[[nodiscard]] std::uint64_t compute_hardware_variant_digest_v1(
    const HardwarePresentationVariantV1 &variant) noexcept;
[[nodiscard]] ManifestStatusV1 encode_procedural_manifest_canonical_v1(
    const ProceduralGenerationManifestV1 &manifest,
    CanonicalManifestBytesV1 &output) noexcept;
[[nodiscard]] std::uint64_t canonical_manifest_digest_v1(
    const CanonicalManifestBytesV1 &bytes) noexcept;

[[nodiscard]] ManifestStatusV1 build_procedural_generation_manifest_v1(
    const ProceduralGenerationManifestRequestV1 &request,
    ProceduralGenerationManifestV1 &output) noexcept;

// Structural/deterministic proposal validation only. Ready is not admission.
[[nodiscard]] ManifestStatusV1 validate_procedural_generation_manifest_v1(
    const ProceduralGenerationManifestV1 &manifest) noexcept;

// Confirms proposal byte identity only; does not perform catalog admission.
[[nodiscard]] ManifestStatusV1 validate_procedural_manifest_catalog_binding_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const content::catalog::Catalog &catalog) noexcept;

[[nodiscard]] ManifestStatusV1 validate_procedural_manifest_authority_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const authority::ValidatorAdmissionCapabilityV1 *capability) noexcept;

[[nodiscard]] ManifestStatusV1 validate_procedural_manifest_execution_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const authority::GeneratorExecutionVerifierCapabilityV1 *capability) noexcept;

[[nodiscard]] ManifestStatusV1 derive_hardware_presentation_variant_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const HardwareScalingRequestV1 &request,
    HardwarePresentationVariantV1 &output) noexcept;

[[nodiscard]] ManifestStatusV1 validate_hardware_presentation_variant_v1(
    const HardwarePresentationVariantV1 &variant) noexcept;

static_assert(kProceduralDomainCountV1 ==
              static_cast<std::size_t>(ProceduralDomainV1::Count));
static_assert(sizeof(ProceduralGenerationManifestV1) <= 16U * 1024U,
              "procedural manifest must remain a fixed bounded receipt");

} // namespace latticewake::generation::manifest::v1
