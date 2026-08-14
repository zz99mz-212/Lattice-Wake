#include "generation/manifest/v1/procedural_generation_manifest_v1.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <algorithm>
#include <type_traits>

#include "content/catalog/d4_fixture.hpp"

namespace manifest = latticewake::generation::manifest::v1;
namespace catalog = latticewake::content::catalog;

// A hostile caller may define types bearing the old token names, but no v1
// request or validation API accepts them as authority.
namespace latticewake::generation::manifest::v1::authority {
struct CatalogAdmissionTokenV1 final { std::uint64_t witness = 0U; };
struct LegalValidationTokenV1 final { std::uint64_t witness = 0U; };
struct GameplayValidationTokenV1 final { std::uint64_t witness = 0U; };
} // namespace latticewake::generation::manifest::v1::authority

namespace {

static_assert(!std::is_default_constructible_v<
              manifest::authority::ValidatorAdmissionCapabilityV1>);
static_assert(!std::is_default_constructible_v<
              manifest::authority::GeneratorExecutionVerifierCapabilityV1>);

[[noreturn]] void fail(const char *label) {
  std::cerr << "FAILED: " << label << '\n';
  std::exit(1);
}

void check(bool condition, const char *label) {
  if (!condition) fail(label);
}

struct Fixture final {
  catalog::Catalog catalog_image{};
  manifest::ProceduralGenerationManifestRequestV1 request{};

  Fixture() {
    check(catalog::admit(catalog::make_d4_fixture(), catalog_image) ==
              catalog::AdmissionStatus::Valid,
          "catalog admission");
    catalog::CanonicalBytes bytes{};
    check(catalog::encode_canonical(catalog_image, bytes) ==
              catalog::AdmissionStatus::Valid,
          "catalog encoding");
    const auto catalog_digest = catalog::canonical_digest(bytes);
    check(catalog_digest != 0U, "catalog digest");

    request.version = manifest::kProceduralGenerationManifestVersionV1;
    request.active_dimension = manifest::DimensionV1::D4;
    request.universe_seed = UINT64_C(0x1020304050607080);
    request.universe_identity = UINT64_C(0x8877665544332211);
    request.law_generation = UINT64_C(0x1111222233334444);
    request.generator_identity = UINT64_C(0xaaaabbbbccccdddd);
    request.generator_version = UINT64_C(0x0102030405060708);
    request.accepted_candidate_index = 0U;
    request.catalog_source.catalog = &catalog_image;
    request.catalog_source.expected_catalog_digest = catalog_digest;
    request.catalog_source.expected_content_generation =
        catalog_image.header.content_generation;

    for (auto &declaration : request.domains)
      declaration = manifest::default_domain_declaration_v1();
    const auto topology_generation = UINT64_C(0x9000000000000001);
    for (std::size_t index = 0U; index < request.domains.size(); ++index) {
      auto &declaration = request.domains[index];
      declaration.declared_active_sparse_item_count =
          static_cast<std::uint32_t>(index + 3U);
      declaration.declared_visited_sparse_item_count =
          declaration.declared_active_sparse_item_count;
      declaration.declared_emitted_item_count =
          static_cast<std::uint32_t>(index + 2U);
      declaration.declared_emitted_relation_count =
          static_cast<std::uint32_t>(index + 2U);
      declaration.declared_maximum_observed_fanout = 1U;
      declaration.declared_work_units = static_cast<std::uint64_t>(
          declaration.declared_visited_sparse_item_count) +
          declaration.declared_emitted_item_count +
          declaration.declared_emitted_relation_count;
      declaration.topology_generation = topology_generation;
      declaration.child_generation = static_cast<std::uint64_t>(index + 1U);
    }
    auto &color = request.domains[manifest::domain_index_v1(
        manifest::ProceduralDomainV1::MobiusColorField)];
    color.spectral_generation = UINT64_C(0x7000000000000001);
    color.spatial_generation = UINT64_C(0x7000000000000002);
    auto &audio = request.domains[manifest::domain_index_v1(
        manifest::ProceduralDomainV1::AudioTimbre)];
    audio.audio_spectral_generation = UINT64_C(0x7100000000000001);
    audio.audio_spatial_generation = UINT64_C(0x7100000000000002);
  }
};

manifest::ProceduralGenerationManifestV1 build(const Fixture &fixture) {
  manifest::ProceduralGenerationManifestV1 output{};
  auto request = fixture.request;
  check(manifest::build_procedural_generation_manifest_v1(request, output) ==
            manifest::ManifestStatusV1::Ready,
        "manifest build");
  return output;
}

bool canonical_equal(const manifest::ProceduralGenerationManifestV1 &left,
                     const manifest::ProceduralGenerationManifestV1 &right) {
  manifest::CanonicalManifestBytesV1 left_bytes{};
  manifest::CanonicalManifestBytesV1 right_bytes{};
  check(manifest::encode_procedural_manifest_canonical_v1(left, left_bytes) ==
            manifest::ManifestStatusV1::Ready,
        "left canonical encoding");
  check(manifest::encode_procedural_manifest_canonical_v1(right, right_bytes) ==
            manifest::ManifestStatusV1::Ready,
        "right canonical encoding");
  return left_bytes.size == right_bytes.size &&
         std::equal(left_bytes.bytes.begin(),
                    left_bytes.bytes.begin() +
                        static_cast<std::ptrdiff_t>(left_bytes.size),
                    right_bytes.bytes.begin());
}

void positive_is_domain_separated_and_stable() {
  Fixture fixture{};
  const auto first = build(fixture);
  check(manifest::validate_procedural_generation_manifest_v1(first) ==
            manifest::ManifestStatusV1::Ready,
        "manifest validation");
  check(manifest::validate_procedural_manifest_catalog_binding_v1(
            first, fixture.catalog_image) ==
            manifest::ManifestStatusV1::Ready,
        "catalog validation");
  check(first.proposal.execution_telemetry_unverified == 1U,
        "execution telemetry is explicitly unverified");
  check(manifest::validate_procedural_manifest_authority_v1(first, nullptr) ==
            manifest::ManifestStatusV1::MissingValidation,
        "E1 authority fails closed");
  check(manifest::validate_procedural_manifest_execution_v1(first, nullptr) ==
            manifest::ManifestStatusV1::MissingValidation,
        "E1 execution verification fails closed");
  manifest::CanonicalManifestBytesV1 canonical{};
  check(manifest::encode_procedural_manifest_canonical_v1(first, canonical) ==
            manifest::ManifestStatusV1::Ready &&
            manifest::canonical_manifest_digest_v1(canonical) ==
                first.manifest_digest &&
            canonical.size > 12U &&
            std::to_integer<std::uint8_t>(canonical.bytes[8]) == 1U &&
            std::to_integer<std::uint8_t>(canonical.bytes[9]) == 0U &&
            std::to_integer<std::uint8_t>(canonical.bytes[10]) == 0U &&
            std::to_integer<std::uint8_t>(canonical.bytes[11]) == 0U,
        "canonical little endian bytes");

  std::array<std::uint64_t, manifest::kProceduralDomainCountV1> seeds{};
  for (std::size_t index = 0U; index < first.domains.size(); ++index) {
    const auto &domain = first.domains[index];
    check(domain.domain == static_cast<manifest::ProceduralDomainV1>(index),
          "stable domain order");
    check(domain.domain_seed != 0U && domain.receipt_digest != 0U,
          "domain receipt");
    seeds[index] = domain.domain_seed;
    for (std::size_t prior = 0U; prior < index; ++prior)
      check(seeds[prior] != seeds[index], "domain separation");
  }
  for (std::uint8_t dimension = 4U; dimension <= 12U; ++dimension) {
    const auto domain = manifest::world_domain_for_dimension_v1(
        static_cast<manifest::DimensionV1>(dimension));
    check(manifest::is_world_domain_v1(domain), "world domain coverage");
    check(first.domains[manifest::domain_index_v1(domain)].domain_seed != 0U,
          "world seed receipt");
  }

  const auto &mobius = first.mobius;
  check(mobius.half_twist_count == 1U && mobius.orientation_reversal == 1U &&
            mobius.seam_identification == 1U,
        "mobius orientation");
  check(mobius.spectral_seed != 0U && mobius.spatial_seed != 0U &&
            mobius.video_spectral_seed != 0U &&
            mobius.video_spatial_seed != 0U &&
            mobius.audio_spectral_seed != 0U &&
            mobius.audio_spatial_seed != 0U &&
            mobius.audio_timbre_seed != 0U &&
            mobius.spectral_seed != mobius.spatial_seed &&
            mobius.spatial_seed != mobius.audio_timbre_seed &&
            mobius.audio_spectral_seed != mobius.audio_spatial_seed,
        "mobius child streams");

  manifest::ProceduralGenerationManifestV1 second{};
  auto request = fixture.request;
  check(manifest::build_procedural_generation_manifest_v1(request, second) ==
            manifest::ManifestStatusV1::Ready,
        "second manifest build");
  check(canonical_equal(first, second), "canonical stable manifest");
}

void validation_is_required_and_atomic() {
  Fixture fixture{};
  const auto baseline = build(fixture);
  auto output = baseline;

  auto invalid = fixture.request;
  invalid.catalog_source.catalog = nullptr;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::MissingValidation,
        "catalog proposal source required");
  check(canonical_equal(output, baseline),
        "catalog proposal source atomic");

  invalid = fixture.request;
  invalid.catalog_source.expected_catalog_digest ^= UINT64_C(1);
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::CatalogDigestMismatch,
        "catalog gate");
  check(canonical_equal(output, baseline),
        "catalog gate atomic");

  manifest::authority::CatalogAdmissionTokenV1 forged_catalog_token{91U};
  manifest::authority::LegalValidationTokenV1 forged_legal_token{92U};
  manifest::authority::GameplayValidationTokenV1 forged_gameplay_token{93U};
  static_cast<void>(forged_catalog_token);
  static_cast<void>(forged_gameplay_token);
  const auto *forged_authority = reinterpret_cast<const
      manifest::authority::ValidatorAdmissionCapabilityV1 *>(
      &forged_legal_token);
  const auto *forged_execution = reinterpret_cast<const
      manifest::authority::GeneratorExecutionVerifierCapabilityV1 *>(
      &forged_gameplay_token);
  check(manifest::validate_procedural_manifest_authority_v1(
            baseline, forged_authority) ==
            manifest::ManifestStatusV1::MissingValidation,
        "same-named forged token cannot gain authority");
  check(manifest::validate_procedural_manifest_execution_v1(
            baseline, forged_execution) ==
            manifest::ManifestStatusV1::MissingValidation,
        "pointer-shaped forged execution verifier fails closed");

  std::atomic_bool cancelled{true};
  invalid = fixture.request;
  invalid.cancel_requested = &cancelled;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::Cancelled,
        "cancelled build");
  check(canonical_equal(output, baseline),
        "cancel atomic");

  auto promoted = baseline;
  promoted.proposal_only = 0U;
  promoted.manifest_digest =
      manifest::compute_procedural_manifest_digest_v1(promoted);
  check(manifest::validate_procedural_generation_manifest_v1(promoted) ==
            manifest::ManifestStatusV1::InvalidRequest,
        "promotion is forbidden");

  auto falsely_verified = baseline;
  falsely_verified.proposal.execution_telemetry_unverified = 0U;
  falsely_verified.proposal.proposal_digest =
      manifest::compute_proposal_receipt_digest_v1(falsely_verified.proposal);
  falsely_verified.manifest_digest =
      manifest::compute_procedural_manifest_digest_v1(falsely_verified);
  check(manifest::validate_procedural_generation_manifest_v1(
            falsely_verified) == manifest::ManifestStatusV1::MissingValidation,
        "caller cannot upgrade telemetry to verified");

  auto forged_seed = baseline;
  forged_seed.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::WorldD8)]
      .domain_seed ^= UINT64_C(1);
  forged_seed.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::WorldD8)]
      .receipt_digest = manifest::compute_domain_receipt_digest_v1(
          forged_seed.domains[manifest::domain_index_v1(
              manifest::ProceduralDomainV1::WorldD8)]);
  forged_seed.manifest_digest =
      manifest::compute_procedural_manifest_digest_v1(forged_seed);
  check(manifest::validate_procedural_generation_manifest_v1(forged_seed) ==
            manifest::ManifestStatusV1::NonCanonicalDigest,
        "forged seed derivation");
}

void malformed_catalog_is_rejected_before_encoding() {
  Fixture fixture{};
  const auto baseline = build(fixture);
  auto output = baseline;

  auto malformed = fixture.catalog_image;
  malformed.entries[0].reference_count = 0xffU;
  auto request = fixture.request;
  request.catalog_source.catalog = &malformed;
  check(manifest::build_procedural_generation_manifest_v1(request, output) ==
            manifest::ManifestStatusV1::InvalidCatalog,
        "reference count bounds");
  check(canonical_equal(output, baseline), "reference count atomic");

  malformed = fixture.catalog_image;
  malformed.by_identity[0] =
      static_cast<std::uint8_t>(malformed.entry_count);
  request = fixture.request;
  request.catalog_source.catalog = &malformed;
  check(manifest::build_procedural_generation_manifest_v1(request, output) ==
            manifest::ManifestStatusV1::InvalidCatalog,
        "identity index bounds");
  check(canonical_equal(output, baseline), "identity index atomic");

  malformed = fixture.catalog_image;
  malformed.entries[0].id.size = 0xffU;
  request = fixture.request;
  request.catalog_source.catalog = &malformed;
  check(manifest::build_procedural_generation_manifest_v1(request, output) ==
            manifest::ManifestStatusV1::InvalidCatalog,
        "text size bounds");
  check(canonical_equal(output, baseline), "text size atomic");
}

void declared_sparse_telemetry_and_ablation_are_fail_closed() {
  Fixture fixture{};
  const auto baseline = build(fixture);
  auto output = baseline;

  auto invalid = fixture.request;
  auto &topology = invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::Topology)];
  topology.declared_active_sparse_item_count = 3000U;
  topology.declared_visited_sparse_item_count = 3000U;
  topology.declared_emitted_item_count = 2000U;
  topology.declared_emitted_relation_count = 2000U;
  topology.declared_maximum_observed_fanout = 1U;
  topology.declared_work_units = 10000U;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::ComplexityRejected,
        "superlinear declaration");
  check(canonical_equal(output, baseline),
        "complexity atomic");

  invalid = fixture.request;
  auto &forged_structure = invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::Terrain)];
  forged_structure.declared_emitted_relation_count =
      forged_structure.declared_active_sparse_item_count + 1U;
  forged_structure.declared_work_units += 1U;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::ComplexityRejected,
        "relation fanout witness forgery");

  invalid = fixture.request;
  auto &underreported_work = invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::Ecology)];
  underreported_work.declared_work_units--;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::ComplexityRejected,
        "declared work consistency");

  invalid = fixture.request;
  invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::WorldD7)]
      .declared_visited_sparse_item_count = static_cast<std::uint32_t>(
          manifest::kMaximumSparseItemsV1 + 1U);
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::CapacityExceeded,
        "bounded sparse-visit ablation");

  invalid = fixture.request;
  invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::WorldD12)]
      .declared_active_sparse_item_count = 0U;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::InvalidDomain,
        "world ablation");

  invalid = fixture.request;
  invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::AudioTimbre)]
      .topology_generation++;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::InvalidDomain,
        "codec topology mismatch");

  invalid = fixture.request;
  invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::WorldD12)]
      .topology_generation++;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::InvalidDomain,
        "future world topology closure");

  invalid = fixture.request;
  auto &audio = invalid.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::AudioTimbre)];
  audio.audio_spatial_generation = audio.audio_spectral_generation;
  check(manifest::build_procedural_generation_manifest_v1(invalid, output) ==
            manifest::ManifestStatusV1::MobiusBindingRejected,
        "separate audio child generations");
}

void hardware_only_changes_presentation_variant() {
  Fixture fixture{};
  const auto manifest_image = build(fixture);
  manifest::HardwarePresentationVariantV1 low{};
  const manifest::HardwareScalingRequestV1 low_request{
      .density_permyriad = 1'500U,
      .lod_level = 3U,
      .reserved = 0U,
      .reserved2 = 0U,
      .hardware_identity = UINT64_C(0x1001),
      .cancel_requested = nullptr};
  check(manifest::derive_hardware_presentation_variant_v1(
            manifest_image, low_request, low) == manifest::ManifestStatusV1::Ready,
        "low presentation variant");
  check(manifest::validate_hardware_presentation_variant_v1(low) ==
            manifest::ManifestStatusV1::Ready,
        "low variant validation");

  manifest::HardwarePresentationVariantV1 high{};
  const manifest::HardwareScalingRequestV1 high_request{
      .density_permyriad = 9'500U,
      .lod_level = 200U,
      .reserved = 0U,
      .reserved2 = 0U,
      .hardware_identity = UINT64_C(0x2002),
      .cancel_requested = nullptr};
  check(manifest::derive_hardware_presentation_variant_v1(
            manifest_image, high_request, high) ==
            manifest::ManifestStatusV1::Ready,
        "high presentation variant");
  check(low.variant_digest != high.variant_digest &&
            low.source_manifest_digest == manifest_image.manifest_digest &&
            high.source_manifest_digest == manifest_image.manifest_digest,
        "presentation-only scaling");
  check(manifest::validate_procedural_generation_manifest_v1(manifest_image) ==
            manifest::ManifestStatusV1::Ready,
        "canonical manifest unchanged");

  const auto sentinel = high;
  const manifest::HardwareScalingRequestV1 invalid_request{
      .density_permyriad = 0U,
      .lod_level = 0U,
      .reserved = 0U,
      .reserved2 = 0U,
      .hardware_identity = UINT64_C(0x2002),
      .cancel_requested = nullptr};
  check(manifest::derive_hardware_presentation_variant_v1(
            manifest_image, invalid_request, high) ==
            manifest::ManifestStatusV1::InvalidHardwareVariant,
        "invalid hardware scaling");
  check(sentinel.density_permyriad == high.density_permyriad &&
            sentinel.lod_level == high.lod_level &&
            sentinel.source_manifest_digest == high.source_manifest_digest &&
            sentinel.hardware_identity == high.hardware_identity &&
            sentinel.variant_digest == high.variant_digest,
        "hardware variant atomic");
}

} // namespace

int main() {
  positive_is_domain_separated_and_stable();
  validation_is_required_and_atomic();
  malformed_catalog_is_rejected_before_encoding();
  declared_sparse_telemetry_and_ablation_are_fail_closed();
  hardware_only_changes_presentation_variant();
  std::cout << "procedural_generation_manifest_v1_test: ok\n";
}
