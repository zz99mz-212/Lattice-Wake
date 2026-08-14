#include "generation/manifest/v1/procedural_generation_manifest_v1.hpp"

#include <algorithm>
#include <type_traits>

namespace latticewake::generation::manifest::v1 {
namespace {

constexpr std::uint64_t kHashOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kHashPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kNamespaceTag = UINT64_C(0x4c57474d414e4946);
constexpr std::uint64_t kDomainSeedTag = UINT64_C(0x444f4d41494e5344);
constexpr std::uint64_t kNamespaceDigestTag = UINT64_C(0x4e53444947455354);
constexpr std::uint64_t kMobiusSpectralTag = UINT64_C(0x4d4f425350454354);
constexpr std::uint64_t kMobiusSpatialTag = UINT64_C(0x4d4f425350415449);
constexpr std::uint64_t kMobiusAudioTag = UINT64_C(0x4d4f42415544494f);
constexpr std::uint64_t kMobiusAudioSpectralTag =
    UINT64_C(0x4d4f424155445350);
constexpr std::uint64_t kMobiusAudioSpatialTag =
    UINT64_C(0x4d4f424155445441);
constexpr std::uint64_t kVariantTag = UINT64_C(0x4841524456415254);
constexpr std::uint64_t kMaximumDensityPermyriad = 10'000U;

// Tags are explicit wire values, not enum addresses.  Their order and
// values are part of the v1 generator namespace and must never depend on
// compiler layout or locale.
constexpr std::array<std::uint64_t, kProceduralDomainCountV1> kDomainTags = {
    UINT64_C(0x574f524c443034), UINT64_C(0x574f524c443035),
    UINT64_C(0x574f524c443036), UINT64_C(0x574f524c443037),
    UINT64_C(0x574f524c443038), UINT64_C(0x574f524c443039),
    UINT64_C(0x574f524c443130), UINT64_C(0x574f524c443131),
    UINT64_C(0x574f524c443132), UINT64_C(0x544f504f4c4f4759),
    UINT64_C(0x4841424954415453), UINT64_C(0x5245534f55524345),
    UINT64_C(0x434c494d415445), UINT64_C(0x4d4154455249414c),
    UINT64_C(0x4d4f42495553434f), UINT64_C(0x415544494f54494d),
    UINT64_C(0x4143544f5253454d), UINT64_C(0x46414354494f4e53),
    UINT64_C(0x4c4f52454556454e), UINT64_C(0x424f53534553),
    UINT64_C(0x4c4f4f54), UINT64_C(0x4143434553534942),
    UINT64_C(0x43454c4553544941), UINT64_C(0x5445525241494e),
    UINT64_C(0x485944524f41544d), UINT64_C(0x45434f4c4f4759),
    UINT64_C(0x534554544c454d54), UINT64_C(0x515545535453),
    UINT64_C(0x524f555445534e), UINT64_C(0x504f5254414c53),
    UINT64_C(0x4142494c49544945), UINT64_C(0x454e434f554e5452),
    UINT64_C(0x52454c4154494f4e), UINT64_C(0x5343415253),
    UINT64_C(0x4449414c4f475545), UINT64_C(0x4d5553494341434f),
    UINT64_C(0x414e494d4154494f), UINT64_C(0x545241494e494e47),
    UINT64_C(0x4f42534552564154), UINT64_C(0x54494d4543415553),
};

[[nodiscard]] constexpr bool domain_tags_are_unique() noexcept {
  for (std::size_t index = 0U; index < kDomainTags.size(); ++index)
    for (std::size_t prior = 0U; prior < index; ++prior)
      if (kDomainTags[index] == kDomainTags[prior]) return false;
  return true;
}

static_assert(domain_tags_are_unique(), "v1 domain tags must be unique");

class HashWriter final {
public:
  void u8(std::uint8_t value) noexcept {
    hash_ ^= value;
    hash_ *= kHashPrime;
  }

  void u16(std::uint16_t value) noexcept {
    u8(static_cast<std::uint8_t>(value & UINT16_C(0xff)));
    u8(static_cast<std::uint8_t>(value >> 8U));
  }

  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0U; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  [[nodiscard]] std::uint64_t finish() const noexcept {
    return hash_ == 0U ? 1U : hash_;
  }

private:
  std::uint64_t hash_ = kHashOffset;
};

class CanonicalWriter final {
public:
  explicit CanonicalWriter(CanonicalManifestBytesV1 &output) noexcept
      : output_(output) {}

  void u8(const std::uint8_t value) noexcept {
    if (output_.size >= output_.bytes.size()) {
      valid_ = false;
      return;
    }
    output_.bytes[output_.size++] = static_cast<std::byte>(value);
  }

  void u16(const std::uint16_t value) noexcept {
    for (unsigned shift = 0U; shift < 16U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void u32(const std::uint32_t value) noexcept {
    for (unsigned shift = 0U; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void u64(const std::uint64_t value) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  [[nodiscard]] bool valid() const noexcept { return valid_; }

private:
  CanonicalManifestBytesV1 &output_;
  bool valid_ = true;
};

[[nodiscard]] constexpr bool is_complexity_v1(
    SparseComplexityV1 value) noexcept {
  return value == SparseComplexityV1::SublinearSparse ||
         value == SparseComplexityV1::LinearSparse;
}

[[nodiscard]] bool cancelled(const std::atomic_bool *flag) noexcept {
  return flag != nullptr && flag->load(std::memory_order_relaxed);
}

[[nodiscard]] std::uint64_t avalanche(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  value ^= value >> 31U;
  return value == 0U ? UINT64_C(1) : value;
}

[[nodiscard]] std::uint64_t hash_proposal_without_digest(
    const ProposalReceiptV1 &receipt) noexcept {
  HashWriter writer{};
  writer.u64(kNamespaceTag);
  writer.u64(receipt.catalog_digest);
  writer.u32(receipt.content_generation);
  writer.u8(receipt.catalog_shape_validated);
  writer.u8(receipt.execution_telemetry_unverified);
  writer.u8(receipt.proposal_only);
  writer.u8(receipt.reserved);
  return writer.finish();
}

[[nodiscard]] std::uint64_t hash_domain_without_digest(
    const DomainSeedReceiptV1 &receipt) noexcept {
  HashWriter writer{};
  writer.u64(kDomainSeedTag);
  writer.u8(static_cast<std::uint8_t>(receipt.domain));
  writer.u8(static_cast<std::uint8_t>(receipt.complexity));
  writer.u16(receipt.declared_maximum_observed_fanout);
  writer.u8(receipt.reserved);
  writer.u32(receipt.declared_active_sparse_item_count);
  writer.u32(receipt.declared_visited_sparse_item_count);
  writer.u32(receipt.declared_emitted_item_count);
  writer.u32(receipt.declared_emitted_relation_count);
  writer.u64(receipt.declared_work_units);
  writer.u64(receipt.topology_generation);
  writer.u64(receipt.child_generation);
  writer.u64(receipt.spectral_generation);
  writer.u64(receipt.spatial_generation);
  writer.u64(receipt.audio_spectral_generation);
  writer.u64(receipt.audio_spatial_generation);
  writer.u64(receipt.domain_seed);
  writer.u64(receipt.source_namespace_digest);
  return writer.finish();
}

[[nodiscard]] std::uint64_t hash_mobius_without_digest(
    const MobiusCodecBindingV1 &binding) noexcept {
  HashWriter writer{};
  writer.u64(kMobiusSpectralTag);
  writer.u32(binding.version);
  writer.u8(binding.half_twist_count);
  writer.u8(binding.orientation_reversal);
  writer.u8(binding.seam_identification);
  writer.u8(binding.reserved);
  writer.u64(binding.topology_generation);
  writer.u64(binding.color_generation);
  writer.u64(binding.spectral_generation);
  writer.u64(binding.spatial_generation);
  writer.u64(binding.audio_spectral_generation);
  writer.u64(binding.audio_spatial_generation);
  writer.u64(binding.audio_timbre_generation);
  writer.u64(binding.video_spectral_seed);
  writer.u64(binding.video_spatial_seed);
  writer.u64(binding.audio_spectral_seed);
  writer.u64(binding.audio_spatial_seed);
  writer.u64(binding.spectral_seed);
  writer.u64(binding.spatial_seed);
  writer.u64(binding.audio_timbre_seed);
  return writer.finish();
}

[[nodiscard]] bool valid_fixed_text_shape(
    const content::catalog::FixedText &text, const bool required) noexcept {
  if (!required && text.size == 0U) return text == content::catalog::FixedText{};
  if (text.size == 0U || text.size > content::catalog::kMaximumIdBytes)
    return false;
  if (text.bytes[text.size] != '\0') return false;
  for (std::size_t index = static_cast<std::size_t>(text.size) + 1U;
       index < text.bytes.size(); ++index) {
    if (text.bytes[index] != '\0') return false;
  }
  return true;
}

[[nodiscard]] bool valid_catalog_structure(
    const content::catalog::Catalog &catalog) noexcept {
  using content::catalog::EntryCategory;
  if (catalog.entry_count == 0U ||
      catalog.entry_count > content::catalog::kMaximumEntries ||
      catalog.header.schema_generation == 0U ||
      catalog.header.content_generation == 0U ||
      catalog.header.dimension < 4U || catalog.header.dimension > 12U ||
      catalog.header.budget.max_entries == 0U ||
      catalog.header.budget.max_entries > content::catalog::kMaximumEntries ||
      catalog.header.budget.max_references_per_entry == 0U ||
      catalog.header.budget.max_references_per_entry >
          content::catalog::kMaximumReferencesPerEntry ||
      !catalog.header.budget.linear_admission ||
      !valid_fixed_text_shape(catalog.header.schema_id, true) ||
      !valid_fixed_text_shape(catalog.header.catalog_id, true) ||
      !valid_fixed_text_shape(catalog.header.root_origin_id, true))
    return false;
  for (const auto &axis : catalog.header.axis_ids)
    if (!valid_fixed_text_shape(axis, true)) return false;
  for (const auto &plane : catalog.header.plane_ids)
    if (!valid_fixed_text_shape(plane, true)) return false;

  // Validate every active record before looking through either sorted index.
  // Otherwise a malformed FixedText length could make the ordering check read
  // beyond its fixed byte array before the later shape check gets a chance to
  // reject it.
  for (std::size_t index = 0U; index < catalog.entry_count; ++index) {
    const auto &entry = catalog.entries[index];
    if (entry.category >= content::catalog::EntryCategory::Count ||
        !valid_fixed_text_shape(entry.id, true) ||
        !valid_fixed_text_shape(entry.origin_id, true) ||
        entry.reference_count > content::catalog::kMaximumReferencesPerEntry)
      return false;
    for (std::size_t reference = 0U; reference < entry.reference_count;
         ++reference) {
      if (entry.references[reference] >= catalog.entry_count) return false;
    }
    for (std::size_t reference = entry.reference_count;
         reference < entry.references.size(); ++reference) {
      if (entry.references[reference] != 0U) return false;
    }
  }

  std::array<bool, content::catalog::kMaximumEntries> identity_seen{};
  std::array<bool, content::catalog::kMaximumEntries> category_seen{};
  for (std::size_t order = 0U; order < catalog.entry_count; ++order) {
    const auto identity_index = catalog.by_identity[order];
    const auto category_index = catalog.by_category_then_identity[order];
    if (identity_index >= catalog.entry_count ||
        category_index >= catalog.entry_count || identity_seen[identity_index] ||
        category_seen[category_index])
      return false;
    identity_seen[identity_index] = true;
    category_seen[category_index] = true;
    if (order != 0U) {
      const auto prior_identity = catalog.by_identity[order - 1U];
      const auto prior_category = catalog.by_category_then_identity[order - 1U];
      if (catalog.entries[prior_identity].id.view() >=
          catalog.entries[identity_index].id.view())
        return false;
      const auto &prior_entry = catalog.entries[prior_category];
      const auto &category_entry = catalog.entries[category_index];
      if (prior_entry.category > category_entry.category ||
          (prior_entry.category == category_entry.category &&
           prior_entry.id.view() >= category_entry.id.view()))
        return false;
    }
  }
  for (std::size_t order = catalog.entry_count;
       order < catalog.by_identity.size(); ++order) {
    if (catalog.by_identity[order] != 0U ||
        catalog.by_category_then_identity[order] != 0U)
      return false;
  }

  for (std::size_t index = 0U; index < catalog.entry_count; ++index) {
    const auto &entry = catalog.entries[index];
    if (entry.category >= EntryCategory::Count ||
        !valid_fixed_text_shape(entry.id, true) ||
        !valid_fixed_text_shape(entry.origin_id, true) ||
        entry.reference_count > content::catalog::kMaximumReferencesPerEntry)
      return false;
    for (std::size_t reference = 0U; reference < entry.reference_count;
         ++reference) {
      if (entry.references[reference] >= catalog.entry_count) return false;
    }
    for (std::size_t reference = entry.reference_count;
         reference < entry.references.size(); ++reference) {
      if (entry.references[reference] != 0U) return false;
    }
  }
  return true;
}

[[nodiscard]] std::uint64_t actual_catalog_digest(
    const content::catalog::Catalog &catalog,
    ManifestStatusV1 &status) noexcept {
  if (!valid_catalog_structure(catalog)) {
    status = ManifestStatusV1::InvalidCatalog;
    return 0U;
  }
  content::catalog::CanonicalBytes canonical{};
  if (content::catalog::encode_canonical(catalog, canonical) !=
      content::catalog::AdmissionStatus::Valid) {
    status = ManifestStatusV1::InvalidCatalog;
    return 0U;
  }
  const auto digest = content::catalog::canonical_digest(canonical);
  if (digest == 0U) {
    status = ManifestStatusV1::InvalidCatalog;
    return 0U;
  }
  status = ManifestStatusV1::Ready;
  return digest;
}

[[nodiscard]] ManifestStatusV1 validate_catalog_proposal_source(
    const CatalogProposalSourceV1 &source,
    std::uint64_t &catalog_digest,
    std::uint32_t &content_generation) noexcept {
  if (source.catalog == nullptr || source.reserved != 0U ||
      source.expected_catalog_digest == 0U ||
      source.expected_content_generation == 0U) {
    return ManifestStatusV1::MissingValidation;
  }
  ManifestStatusV1 status = ManifestStatusV1::Ready;
  catalog_digest = actual_catalog_digest(*source.catalog, status);
  if (status != ManifestStatusV1::Ready) return status;
  if (catalog_digest != source.expected_catalog_digest)
    return ManifestStatusV1::CatalogDigestMismatch;
  if (source.catalog->header.content_generation !=
      source.expected_content_generation)
    return ManifestStatusV1::CatalogDigestMismatch;
  content_generation = source.expected_content_generation;
  return ManifestStatusV1::Ready;
}

[[nodiscard]] ManifestStatusV1 validate_declaration(
    const DomainDeclarationV1 &declaration,
    ProceduralDomainV1 domain) noexcept {
  if (!is_complexity_v1(declaration.complexity) ||
      declaration.reserved != 0U ||
      declaration.declared_active_sparse_item_count == 0U ||
      declaration.declared_visited_sparse_item_count == 0U ||
      declaration.declared_emitted_item_count == 0U ||
      declaration.declared_work_units == 0U ||
      declaration.topology_generation == 0U ||
      declaration.child_generation == 0U) {
    return ManifestStatusV1::InvalidDomain;
  }
  if (declaration.declared_active_sparse_item_count > kMaximumSparseItemsV1 ||
      declaration.declared_visited_sparse_item_count > kMaximumSparseItemsV1 ||
      declaration.declared_emitted_item_count > kMaximumEmittedItemsV1 ||
      declaration.declared_emitted_relation_count > kMaximumSparseRelationsV1 ||
      declaration.declared_maximum_observed_fanout >
          kMaximumObservedFanoutV1 ||
      declaration.declared_work_units > kMaximumDeclaredWorkUnitsV1)
    return ManifestStatusV1::CapacityExceeded;
  if (domain == ProceduralDomainV1::MobiusColorField) {
    if (declaration.spectral_generation == 0U ||
        declaration.spatial_generation == 0U ||
        declaration.spectral_generation == declaration.spatial_generation ||
        declaration.audio_spectral_generation != 0U ||
        declaration.audio_spatial_generation != 0U)
      return ManifestStatusV1::MobiusBindingRejected;
  } else if (domain == ProceduralDomainV1::AudioTimbre) {
    if (declaration.audio_spectral_generation == 0U ||
        declaration.audio_spatial_generation == 0U ||
        declaration.audio_spectral_generation ==
            declaration.audio_spatial_generation ||
        declaration.spectral_generation != 0U ||
        declaration.spatial_generation != 0U)
      return ManifestStatusV1::MobiusBindingRejected;
  } else if (declaration.spectral_generation != 0U ||
             declaration.spatial_generation != 0U ||
             declaration.audio_spectral_generation != 0U ||
             declaration.audio_spatial_generation != 0U) {
    return ManifestStatusV1::InvalidDomain;
  }

  const auto active = static_cast<std::uint64_t>(
      declaration.declared_active_sparse_item_count);
  const auto visited = static_cast<std::uint64_t>(
      declaration.declared_visited_sparse_item_count);
  const auto emitted =
      static_cast<std::uint64_t>(declaration.declared_emitted_item_count);
  const auto relations =
      static_cast<std::uint64_t>(declaration.declared_emitted_relation_count);
  const auto fanout =
      static_cast<std::uint64_t>(declaration.declared_maximum_observed_fanout);
  if (visited < active || emitted > visited ||
      ((relations == 0U) != (fanout == 0U)) ||
      relations > active * fanout)
    return ManifestStatusV1::ComplexityRejected;
  const auto declared_minimum_work = visited + emitted + relations;
  if (declaration.declared_work_units < declared_minimum_work)
    return ManifestStatusV1::ComplexityRejected;
  const auto bound = declaration.complexity == SparseComplexityV1::SublinearSparse
                         ? kSparseComplexityOverheadV1 +
                               std::max({visited, emitted, relations})
                         : kSparseComplexityOverheadV1 + declared_minimum_work;
  if (declaration.declared_work_units > bound)
    return ManifestStatusV1::ComplexityRejected;
  return ManifestStatusV1::Ready;
}

template <typename DomainArray>
[[nodiscard]] ManifestStatusV1 validate_active_dimension_closure(
    const DomainArray &domains, const DimensionV1 active_dimension) noexcept {
  const auto topology_index = domain_index_v1(ProceduralDomainV1::Topology);
  const auto topology_generation = domains[topology_index].topology_generation;
  if (topology_generation == 0U) return ManifestStatusV1::InvalidDomain;

  // Every emitted receipt, including future-dimension world seeds above the
  // current progression frontier, is authored against one topology version.
  for (std::size_t index = 0U; index < kProceduralDomainCountV1; ++index) {
    if (domains[index].topology_generation != topology_generation)
      return ManifestStatusV1::InvalidDomain;
  }

  const auto active = static_cast<std::uint8_t>(active_dimension);
  if (!is_dimension_v1(active)) return ManifestStatusV1::InvalidRequest;
  for (std::uint8_t dimension = 4U; dimension <= active; ++dimension) {
    const auto world = world_domain_for_dimension_v1(
        static_cast<DimensionV1>(dimension));
    const auto index = domain_index_v1(world);
    if (index >= kProceduralDomainCountV1 ||
        domains[index].topology_generation != topology_generation ||
        domains[index].child_generation == 0U)
      return ManifestStatusV1::InvalidDomain;
  }
  return ManifestStatusV1::Ready;
}

[[nodiscard]] std::uint64_t derive_domain_seed(
    const ProceduralGenerationManifestRequestV1 &request,
    std::size_t domain_index) noexcept {
  HashWriter writer{};
  writer.u64(kNamespaceTag);
  writer.u64(request.universe_seed);
  writer.u64(request.universe_identity);
  writer.u64(request.law_generation);
  writer.u64(request.generator_identity);
  writer.u64(request.generator_version);
  writer.u64(request.accepted_candidate_index);
  writer.u64(request.catalog_source.expected_catalog_digest);
  writer.u8(static_cast<std::uint8_t>(request.active_dimension));
  writer.u64(kDomainTags[domain_index]);
  writer.u64(kDomainSeedTag);
  return avalanche(writer.finish());
}

[[nodiscard]] std::uint64_t derive_namespace_digest(
    const ProceduralGenerationManifestRequestV1 &request,
    std::size_t domain_index, std::uint64_t catalog_digest) noexcept {
  HashWriter writer{};
  writer.u64(kNamespaceDigestTag);
  writer.u64(catalog_digest);
  writer.u64(request.universe_seed);
  writer.u64(request.universe_identity);
  writer.u64(request.law_generation);
  writer.u64(request.generator_identity);
  writer.u64(request.generator_version);
  writer.u64(request.accepted_candidate_index);
  writer.u8(static_cast<std::uint8_t>(request.active_dimension));
  writer.u8(static_cast<std::uint8_t>(domain_index));
  writer.u64(kDomainTags[domain_index]);
  return avalanche(writer.finish());
}

[[nodiscard]] std::uint64_t derive_domain_seed_from_manifest(
    const ProceduralGenerationManifestV1 &manifest,
    std::size_t domain_index) noexcept {
  HashWriter writer{};
  writer.u64(kNamespaceTag);
  writer.u64(manifest.universe_seed);
  writer.u64(manifest.universe_identity);
  writer.u64(manifest.law_generation);
  writer.u64(manifest.generator_identity);
  writer.u64(manifest.generator_version);
  writer.u64(manifest.accepted_candidate_index);
  writer.u64(manifest.proposal.catalog_digest);
  writer.u8(static_cast<std::uint8_t>(manifest.active_dimension));
  writer.u64(kDomainTags[domain_index]);
  writer.u64(kDomainSeedTag);
  return avalanche(writer.finish());
}

[[nodiscard]] std::uint64_t derive_namespace_digest_from_manifest(
    const ProceduralGenerationManifestV1 &manifest,
    std::size_t domain_index) noexcept {
  HashWriter writer{};
  writer.u64(kNamespaceDigestTag);
  writer.u64(manifest.proposal.catalog_digest);
  writer.u64(manifest.universe_seed);
  writer.u64(manifest.universe_identity);
  writer.u64(manifest.law_generation);
  writer.u64(manifest.generator_identity);
  writer.u64(manifest.generator_version);
  writer.u64(manifest.accepted_candidate_index);
  writer.u8(static_cast<std::uint8_t>(manifest.active_dimension));
  writer.u8(static_cast<std::uint8_t>(domain_index));
  writer.u64(kDomainTags[domain_index]);
  return avalanche(writer.finish());
}

[[nodiscard]] std::uint64_t derive_child_seed(std::uint64_t parent,
                                               std::uint64_t tag,
                                               std::uint64_t generation) noexcept {
  HashWriter writer{};
  writer.u64(tag);
  writer.u64(parent);
  writer.u64(generation);
  return avalanche(writer.finish());
}

[[nodiscard]] ManifestStatusV1 validate_mobius_binding(
    const ProceduralGenerationManifestV1 &manifest) noexcept {
  const auto &binding = manifest.mobius;
  if (binding.version != kProceduralGenerationManifestVersionV1 ||
      binding.half_twist_count != 1U || binding.orientation_reversal != 1U ||
      binding.seam_identification != 1U || binding.reserved != 0U ||
      binding.topology_generation == 0U || binding.color_generation == 0U ||
      binding.spectral_generation == 0U || binding.spatial_generation == 0U ||
      binding.audio_spectral_generation == 0U ||
      binding.audio_spatial_generation == 0U ||
      binding.audio_timbre_generation == 0U || binding.spectral_seed == 0U ||
      binding.spatial_seed == 0U || binding.video_spectral_seed == 0U ||
      binding.video_spatial_seed == 0U || binding.audio_spectral_seed == 0U ||
      binding.audio_spatial_seed == 0U || binding.audio_timbre_seed == 0U)
    return ManifestStatusV1::MobiusBindingRejected;
  if (binding.binding_digest != compute_mobius_binding_digest_v1(binding))
    return ManifestStatusV1::NonCanonicalDigest;
  const auto topology_index = domain_index_v1(ProceduralDomainV1::Topology);
  const auto color_index = domain_index_v1(ProceduralDomainV1::MobiusColorField);
  const auto audio_index = domain_index_v1(ProceduralDomainV1::AudioTimbre);
  const auto &topology = manifest.domains[topology_index];
  const auto &color = manifest.domains[color_index];
  const auto &audio = manifest.domains[audio_index];
  if (topology.topology_generation != binding.topology_generation ||
      color.topology_generation != binding.topology_generation ||
      audio.topology_generation != binding.topology_generation ||
      color.child_generation != binding.color_generation ||
      color.spectral_generation != binding.spectral_generation ||
      color.spatial_generation != binding.spatial_generation ||
      audio.audio_spectral_generation != binding.audio_spectral_generation ||
      audio.audio_spatial_generation != binding.audio_spatial_generation ||
      audio.child_generation != binding.audio_timbre_generation ||
      binding.spectral_seed != binding.video_spectral_seed ||
      binding.spatial_seed != binding.video_spatial_seed ||
      binding.spectral_seed !=
          derive_child_seed(color.domain_seed, kMobiusSpectralTag,
                            color.spectral_generation) ||
      binding.spatial_seed !=
          derive_child_seed(color.domain_seed, kMobiusSpatialTag,
                            color.spatial_generation) ||
      binding.audio_spectral_seed !=
          derive_child_seed(audio.domain_seed, kMobiusAudioSpectralTag,
                            audio.audio_spectral_generation) ||
      binding.audio_spatial_seed !=
          derive_child_seed(audio.domain_seed, kMobiusAudioSpatialTag,
                            audio.audio_spatial_generation) ||
      binding.audio_timbre_seed !=
          derive_child_seed(audio.domain_seed, kMobiusAudioTag,
                            audio.child_generation))
    return ManifestStatusV1::MobiusBindingRejected;
  return ManifestStatusV1::Ready;
}

} // namespace

DomainDeclarationV1 default_domain_declaration_v1() noexcept {
  return DomainDeclarationV1{.declared_active_sparse_item_count = 1U,
                             .declared_visited_sparse_item_count = 1U,
                             .declared_emitted_item_count = 1U,
                             .declared_emitted_relation_count = 0U,
                             .declared_work_units = 2U,
                             .topology_generation = 1U,
                             .child_generation = 1U,
                             .spectral_generation = 0U,
                             .spatial_generation = 0U,
                             .complexity = SparseComplexityV1::LinearSparse,
                             .declared_maximum_observed_fanout = 0U,
                             .reserved = 0U};
}

std::uint64_t compute_proposal_receipt_digest_v1(
    const ProposalReceiptV1 &receipt) noexcept {
  return hash_proposal_without_digest(receipt);
}

std::uint64_t compute_domain_receipt_digest_v1(
    const DomainSeedReceiptV1 &receipt) noexcept {
  return hash_domain_without_digest(receipt);
}

std::uint64_t compute_mobius_binding_digest_v1(
    const MobiusCodecBindingV1 &binding) noexcept {
  return hash_mobius_without_digest(binding);
}

void encode_manifest_body(CanonicalWriter &writer,
                          const ProceduralGenerationManifestV1 &manifest) noexcept {
  writer.u64(kNamespaceTag);
  writer.u32(manifest.version);
  writer.u8(static_cast<std::uint8_t>(manifest.active_dimension));
  writer.u8(manifest.proposal_only);
  writer.u8(manifest.canonical_state);
  writer.u8(manifest.runtime_asset);
  writer.u8(manifest.catalog_promotion);
  writer.u16(manifest.reserved);
  writer.u64(manifest.universe_seed);
  writer.u64(manifest.universe_identity);
  writer.u64(manifest.law_generation);
  writer.u64(manifest.generator_identity);
  writer.u64(manifest.generator_version);
  writer.u64(manifest.accepted_candidate_index);
  const auto &proposal = manifest.proposal;
  writer.u64(proposal.catalog_digest);
  writer.u32(proposal.content_generation);
  writer.u8(proposal.catalog_shape_validated);
  writer.u8(proposal.execution_telemetry_unverified);
  writer.u8(proposal.proposal_only);
  writer.u8(proposal.reserved);
  writer.u64(proposal.proposal_digest);
  for (const auto &domain : manifest.domains) {
    writer.u8(static_cast<std::uint8_t>(domain.domain));
    writer.u8(static_cast<std::uint8_t>(domain.complexity));
    writer.u16(domain.declared_maximum_observed_fanout);
    writer.u8(domain.reserved);
    writer.u32(domain.declared_active_sparse_item_count);
    writer.u32(domain.declared_visited_sparse_item_count);
    writer.u32(domain.declared_emitted_item_count);
    writer.u32(domain.declared_emitted_relation_count);
    writer.u64(domain.declared_work_units);
    writer.u64(domain.topology_generation);
    writer.u64(domain.child_generation);
    writer.u64(domain.spectral_generation);
    writer.u64(domain.spatial_generation);
    writer.u64(domain.audio_spectral_generation);
    writer.u64(domain.audio_spatial_generation);
    writer.u64(domain.domain_seed);
    writer.u64(domain.source_namespace_digest);
    writer.u64(domain.receipt_digest);
  }
  const auto &mobius = manifest.mobius;
  writer.u32(mobius.version);
  writer.u8(mobius.half_twist_count);
  writer.u8(mobius.orientation_reversal);
  writer.u8(mobius.seam_identification);
  writer.u8(mobius.reserved);
  writer.u64(mobius.topology_generation);
  writer.u64(mobius.color_generation);
  writer.u64(mobius.spectral_generation);
  writer.u64(mobius.spatial_generation);
  writer.u64(mobius.audio_spectral_generation);
  writer.u64(mobius.audio_spatial_generation);
  writer.u64(mobius.audio_timbre_generation);
  writer.u64(mobius.video_spectral_seed);
  writer.u64(mobius.video_spatial_seed);
  writer.u64(mobius.audio_spectral_seed);
  writer.u64(mobius.audio_spatial_seed);
  writer.u64(mobius.spectral_seed);
  writer.u64(mobius.spatial_seed);
  writer.u64(mobius.audio_timbre_seed);
  writer.u64(mobius.binding_digest);
}

[[nodiscard]] std::uint64_t digest_manifest_body(
    const CanonicalManifestBytesV1 &bytes,
    const std::size_t byte_count) noexcept {
  std::uint64_t digest = kHashOffset;
  for (std::size_t index = 0U; index < byte_count; ++index) {
    digest ^= std::to_integer<std::uint8_t>(bytes.bytes[index]);
    digest *= kHashPrime;
  }
  return digest == 0U ? 1U : digest;
}

std::uint64_t compute_procedural_manifest_digest_v1(
    const ProceduralGenerationManifestV1 &manifest) noexcept {
  CanonicalManifestBytesV1 bytes{};
  CanonicalWriter writer{bytes};
  encode_manifest_body(writer, manifest);
  return writer.valid() ? digest_manifest_body(bytes, bytes.size) : 0U;
}

ManifestStatusV1 encode_procedural_manifest_canonical_v1(
    const ProceduralGenerationManifestV1 &manifest,
    CanonicalManifestBytesV1 &output) noexcept {
  CanonicalManifestBytesV1 candidate{};
  CanonicalWriter writer{candidate};
  encode_manifest_body(writer, manifest);
  writer.u64(manifest.manifest_digest);
  if (!writer.valid()) return ManifestStatusV1::CapacityExceeded;
  output = candidate;
  return ManifestStatusV1::Ready;
}

std::uint64_t canonical_manifest_digest_v1(
    const CanonicalManifestBytesV1 &bytes) noexcept {
  if (bytes.size < sizeof(std::uint64_t) ||
      bytes.size > bytes.bytes.size())
    return 0U;
  return digest_manifest_body(bytes, bytes.size - sizeof(std::uint64_t));
}

std::uint64_t compute_hardware_variant_digest_v1(
    const HardwarePresentationVariantV1 &variant) noexcept {
  HashWriter writer{};
  writer.u64(kVariantTag);
  writer.u32(variant.density_permyriad);
  writer.u8(variant.lod_level);
  writer.u8(variant.reserved);
  writer.u16(variant.reserved2);
  writer.u64(variant.source_manifest_digest);
  writer.u64(variant.hardware_identity);
  return writer.finish();
}

ManifestStatusV1 build_procedural_generation_manifest_v1(
    const ProceduralGenerationManifestRequestV1 &request,
    ProceduralGenerationManifestV1 &output) noexcept {
  if (cancelled(request.cancel_requested)) return ManifestStatusV1::Cancelled;
  if (request.version != kProceduralGenerationManifestVersionV1 ||
      request.reserved0 != 0U || request.reserved1 != 0U ||
      !is_dimension_v1(static_cast<std::uint8_t>(request.active_dimension)) ||
      request.universe_seed == 0U || request.universe_identity == 0U ||
      request.law_generation == 0U || request.generator_identity == 0U ||
      request.generator_version == 0U)
    return ManifestStatusV1::InvalidRequest;

  std::uint64_t catalog_digest = 0U;
  std::uint32_t content_generation = 0U;
  const auto catalog_status = validate_catalog_proposal_source(
      request.catalog_source, catalog_digest, content_generation);
  if (catalog_status != ManifestStatusV1::Ready) return catalog_status;

  for (std::size_t index = 0U; index < kProceduralDomainCountV1; ++index) {
    if (cancelled(request.cancel_requested)) return ManifestStatusV1::Cancelled;
    const auto status = validate_declaration(
        request.domains[index], static_cast<ProceduralDomainV1>(index));
    if (status != ManifestStatusV1::Ready) return status;
  }
  const auto closure_status = validate_active_dimension_closure(
      request.domains, request.active_dimension);
  if (closure_status != ManifestStatusV1::Ready) return closure_status;

  ProceduralGenerationManifestV1 candidate{};
  candidate.active_dimension = request.active_dimension;
  candidate.universe_seed = request.universe_seed;
  candidate.universe_identity = request.universe_identity;
  candidate.law_generation = request.law_generation;
  candidate.generator_identity = request.generator_identity;
  candidate.generator_version = request.generator_version;
  candidate.accepted_candidate_index = request.accepted_candidate_index;
  candidate.proposal.catalog_digest = catalog_digest;
  candidate.proposal.content_generation = content_generation;
  candidate.proposal.catalog_shape_validated = 1U;
  candidate.proposal.execution_telemetry_unverified = 1U;
  candidate.proposal.proposal_only = 1U;
  candidate.proposal.proposal_digest =
      compute_proposal_receipt_digest_v1(candidate.proposal);

  for (std::size_t index = 0U; index < kProceduralDomainCountV1; ++index) {
    if (cancelled(request.cancel_requested)) return ManifestStatusV1::Cancelled;
    const auto domain = static_cast<ProceduralDomainV1>(index);
    const auto &declaration = request.domains[index];
    auto &receipt = candidate.domains[index];
    receipt.domain = domain;
    receipt.complexity = declaration.complexity;
    receipt.declared_maximum_observed_fanout =
        declaration.declared_maximum_observed_fanout;
    receipt.declared_active_sparse_item_count =
        declaration.declared_active_sparse_item_count;
    receipt.declared_visited_sparse_item_count =
        declaration.declared_visited_sparse_item_count;
    receipt.declared_emitted_item_count =
        declaration.declared_emitted_item_count;
    receipt.declared_emitted_relation_count =
        declaration.declared_emitted_relation_count;
    receipt.declared_work_units = declaration.declared_work_units;
    receipt.topology_generation = declaration.topology_generation;
    receipt.child_generation = declaration.child_generation;
    receipt.spectral_generation = declaration.spectral_generation;
    receipt.spatial_generation = declaration.spatial_generation;
    receipt.audio_spectral_generation = declaration.audio_spectral_generation;
    receipt.audio_spatial_generation = declaration.audio_spatial_generation;
    receipt.domain_seed = derive_domain_seed(request, index);
    receipt.source_namespace_digest =
        derive_namespace_digest(request, index, catalog_digest);
    receipt.receipt_digest = compute_domain_receipt_digest_v1(receipt);
  }

  const auto topology_index = domain_index_v1(ProceduralDomainV1::Topology);
  const auto color_index = domain_index_v1(ProceduralDomainV1::MobiusColorField);
  const auto audio_index = domain_index_v1(ProceduralDomainV1::AudioTimbre);
  const auto &topology = candidate.domains[topology_index];
  const auto &color = candidate.domains[color_index];
  const auto &audio = candidate.domains[audio_index];
  candidate.mobius.topology_generation = topology.topology_generation;
  candidate.mobius.color_generation = color.child_generation;
  candidate.mobius.spectral_generation = color.spectral_generation;
  candidate.mobius.spatial_generation = color.spatial_generation;
  candidate.mobius.audio_spectral_generation =
      audio.audio_spectral_generation;
  candidate.mobius.audio_spatial_generation = audio.audio_spatial_generation;
  candidate.mobius.audio_timbre_generation = audio.child_generation;
  candidate.mobius.video_spectral_seed =
      derive_child_seed(color.domain_seed, kMobiusSpectralTag,
                        color.spectral_generation);
  candidate.mobius.video_spatial_seed =
      derive_child_seed(color.domain_seed, kMobiusSpatialTag,
                        color.spatial_generation);
  candidate.mobius.audio_spectral_seed =
      derive_child_seed(audio.domain_seed, kMobiusAudioSpectralTag,
                        audio.audio_spectral_generation);
  candidate.mobius.audio_spatial_seed =
      derive_child_seed(audio.domain_seed, kMobiusAudioSpatialTag,
                        audio.audio_spatial_generation);
  candidate.mobius.spectral_seed = candidate.mobius.video_spectral_seed;
  candidate.mobius.spatial_seed = candidate.mobius.video_spatial_seed;
  candidate.mobius.audio_timbre_seed =
      derive_child_seed(audio.domain_seed, kMobiusAudioTag,
                        audio.child_generation);
  candidate.mobius.binding_digest =
      compute_mobius_binding_digest_v1(candidate.mobius);

  if (validate_mobius_binding(candidate) != ManifestStatusV1::Ready)
    return ManifestStatusV1::MobiusBindingRejected;
  if (cancelled(request.cancel_requested)) return ManifestStatusV1::Cancelled;
  candidate.manifest_digest = compute_procedural_manifest_digest_v1(candidate);
  if (candidate.manifest_digest == 0U) return ManifestStatusV1::NonCanonicalDigest;
  if (validate_procedural_generation_manifest_v1(candidate) !=
      ManifestStatusV1::Ready)
    return ManifestStatusV1::NonCanonicalDigest;
  if (cancelled(request.cancel_requested)) return ManifestStatusV1::Cancelled;
  output = candidate;
  return ManifestStatusV1::Ready;
}

ManifestStatusV1 validate_procedural_generation_manifest_v1(
    const ProceduralGenerationManifestV1 &manifest) noexcept {
  if (manifest.version != kProceduralGenerationManifestVersionV1 ||
      !is_dimension_v1(static_cast<std::uint8_t>(manifest.active_dimension)) ||
      manifest.proposal_only != 1U || manifest.canonical_state != 0U ||
      manifest.runtime_asset != 0U || manifest.catalog_promotion != 0U ||
      manifest.reserved != 0U || manifest.universe_seed == 0U ||
      manifest.universe_identity == 0U || manifest.law_generation == 0U ||
      manifest.generator_identity == 0U || manifest.generator_version == 0U)
    return ManifestStatusV1::InvalidRequest;

  const auto &proposal = manifest.proposal;
  if (proposal.catalog_digest == 0U || proposal.content_generation == 0U ||
      proposal.catalog_shape_validated != 1U ||
      proposal.execution_telemetry_unverified != 1U ||
      proposal.proposal_only != 1U || proposal.reserved != 0U ||
      proposal.proposal_digest != compute_proposal_receipt_digest_v1(proposal))
    return ManifestStatusV1::MissingValidation;

  for (std::size_t index = 0U; index < kProceduralDomainCountV1; ++index) {
    const auto &receipt = manifest.domains[index];
    const DomainDeclarationV1 declaration{
        .declared_active_sparse_item_count =
            receipt.declared_active_sparse_item_count,
        .declared_visited_sparse_item_count =
            receipt.declared_visited_sparse_item_count,
        .declared_emitted_item_count = receipt.declared_emitted_item_count,
        .declared_emitted_relation_count =
            receipt.declared_emitted_relation_count,
        .declared_work_units = receipt.declared_work_units,
        .topology_generation = receipt.topology_generation,
        .child_generation = receipt.child_generation,
        .spectral_generation = receipt.spectral_generation,
        .spatial_generation = receipt.spatial_generation,
        .audio_spectral_generation = receipt.audio_spectral_generation,
        .audio_spatial_generation = receipt.audio_spatial_generation,
        .complexity = receipt.complexity,
        .declared_maximum_observed_fanout =
            receipt.declared_maximum_observed_fanout,
        .reserved = receipt.reserved};
    const auto declaration_status = validate_declaration(
        declaration, static_cast<ProceduralDomainV1>(index));
    if (receipt.domain != static_cast<ProceduralDomainV1>(index))
      return ManifestStatusV1::InvalidDomain;
    if (receipt.reserved != 0U || declaration_status != ManifestStatusV1::Ready)
      return declaration_status;
    if (receipt.domain_seed == 0U || receipt.source_namespace_digest == 0U ||
        receipt.domain_seed != derive_domain_seed_from_manifest(manifest, index) ||
        receipt.source_namespace_digest !=
            derive_namespace_digest_from_manifest(manifest, index) ||
        receipt.receipt_digest != compute_domain_receipt_digest_v1(receipt))
      return ManifestStatusV1::NonCanonicalDigest;
  }

  const auto closure_status = validate_active_dimension_closure(
      manifest.domains, manifest.active_dimension);
  if (closure_status != ManifestStatusV1::Ready) return closure_status;

  const auto mobius_status = validate_mobius_binding(manifest);
  if (mobius_status != ManifestStatusV1::Ready) return mobius_status;
  if (manifest.manifest_digest !=
      compute_procedural_manifest_digest_v1(manifest))
    return ManifestStatusV1::NonCanonicalDigest;
  return ManifestStatusV1::Ready;
}

ManifestStatusV1 validate_procedural_manifest_catalog_binding_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const content::catalog::Catalog &catalog) noexcept {
  const auto manifest_status =
      validate_procedural_generation_manifest_v1(manifest);
  if (manifest_status != ManifestStatusV1::Ready) return manifest_status;
  ManifestStatusV1 status = ManifestStatusV1::Ready;
  const auto digest = actual_catalog_digest(catalog, status);
  if (status != ManifestStatusV1::Ready) return status;
  return digest == manifest.proposal.catalog_digest &&
                 catalog.header.content_generation ==
                     manifest.proposal.content_generation
             ? ManifestStatusV1::Ready
             : ManifestStatusV1::CatalogDigestMismatch;
}

ManifestStatusV1 validate_procedural_manifest_authority_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const authority::ValidatorAdmissionCapabilityV1 *capability) noexcept {
  const auto manifest_status =
      validate_procedural_generation_manifest_v1(manifest);
  if (manifest_status != ManifestStatusV1::Ready) return manifest_status;
  static_cast<void>(capability);
  // E1 has no issuer or verifier registry. Never treat pointer shape or
  // caller-selected metadata as authority.
  return ManifestStatusV1::MissingValidation;
}

ManifestStatusV1 validate_procedural_manifest_execution_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const authority::GeneratorExecutionVerifierCapabilityV1 *capability) noexcept {
  const auto manifest_status =
      validate_procedural_generation_manifest_v1(manifest);
  if (manifest_status != ManifestStatusV1::Ready) return manifest_status;
  static_cast<void>(capability);
  // Proposal telemetry cannot prove the executed generator's asymptotics.
  return ManifestStatusV1::MissingValidation;
}

ManifestStatusV1 derive_hardware_presentation_variant_v1(
    const ProceduralGenerationManifestV1 &manifest,
    const HardwareScalingRequestV1 &request,
    HardwarePresentationVariantV1 &output) noexcept {
  if (cancelled(request.cancel_requested)) return ManifestStatusV1::Cancelled;
  if (validate_procedural_generation_manifest_v1(manifest) !=
          ManifestStatusV1::Ready ||
      request.density_permyriad == 0U ||
      request.density_permyriad > kMaximumDensityPermyriad ||
      request.reserved != 0U || request.reserved2 != 0U ||
      request.hardware_identity == 0U)
    return ManifestStatusV1::InvalidHardwareVariant;
  HardwarePresentationVariantV1 candidate{};
  candidate.density_permyriad = request.density_permyriad;
  candidate.lod_level = request.lod_level;
  candidate.source_manifest_digest = manifest.manifest_digest;
  candidate.hardware_identity = request.hardware_identity;
  candidate.variant_digest = compute_hardware_variant_digest_v1(candidate);
  if (cancelled(request.cancel_requested)) return ManifestStatusV1::Cancelled;
  output = candidate;
  return ManifestStatusV1::Ready;
}

ManifestStatusV1 validate_hardware_presentation_variant_v1(
    const HardwarePresentationVariantV1 &variant) noexcept {
  if (variant.density_permyriad == 0U ||
      variant.density_permyriad > kMaximumDensityPermyriad ||
      variant.reserved != 0U || variant.reserved2 != 0U ||
      variant.source_manifest_digest == 0U || variant.hardware_identity == 0U)
    return ManifestStatusV1::InvalidHardwareVariant;
  return variant.variant_digest == compute_hardware_variant_digest_v1(variant)
             ? ManifestStatusV1::Ready
             : ManifestStatusV1::NonCanonicalDigest;
}

static_assert(std::is_trivially_copyable_v<ProceduralGenerationManifestV1>);
static_assert(std::is_trivially_copyable_v<DomainSeedReceiptV1>);

} // namespace latticewake::generation::manifest::v1
