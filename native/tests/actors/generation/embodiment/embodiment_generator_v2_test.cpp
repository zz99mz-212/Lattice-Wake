#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "actors/generation/embodiment/embodiment_generator_v2.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace body = latticewake::sim::actors::embodiment;
namespace generator = latticewake::actors::generation::embodiment;

namespace {

[[noreturn]] void fail(const char *label) {
  std::cerr << label << '\n';
  std::exit(1);
}

void expect(const char *label, const generator::D4GenerationStatusV2 actual,
            const generator::D4GenerationStatusV2 expected =
                generator::D4GenerationStatusV2::Ready) {
  if (actual != expected) {
    std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
              << " expected=" << static_cast<unsigned>(expected) << '\n';
    std::exit(2);
  }
}

body::SupportMediumV1 medium_for(
    const body::MorphologySuperfamilyV1 morphology) {
  switch (morphology) {
  case body::MorphologySuperfamilyV1::Crustacean:
  case body::MorphologySuperfamilyV1::MolluscanCephalopod:
  case body::MorphologySuperfamilyV1::AquaticAmphibious:
    return body::SupportMediumV1::SaltWater;
  case body::MorphologySuperfamilyV1::AerialAvian:
    return body::SupportMediumV1::Atmosphere;
  case body::MorphologySuperfamilyV1::Burrowing:
    return body::SupportMediumV1::Soil;
  case body::MorphologySuperfamilyV1::FieldFluidHybrid:
    return body::SupportMediumV1::FieldLattice;
  default:
    return body::SupportMediumV1::Solid;
  }
}

generator::D4GenerationRequestV2 request(
    const body::MorphologySuperfamilyV1 morphology =
        body::MorphologySuperfamilyV1::Bipedal) {
  generator::D4GenerationRequestV2 value{};
  value.stable_identity = 101U + static_cast<std::uint64_t>(morphology);
  value.explicit_seed = 211U + static_cast<std::uint64_t>(morphology);
  value.d4_habitat_head = 307U;
  value.catalog_generation_head = 401U;
  value.habitat = {293U, value.d4_habitat_head, 311U, 313U};
  value.morphology = morphology;
  value.support_medium = medium_for(morphology);
  value.culture_receipt_id = 317U;
  value.faction = {value.catalog_generation_head, 419U, 421U};
  value.role_receipt_id = 431U;
  value.ethical_disposition_receipt_id = 433U;
  return value;
}

body::D4EmbodimentAdmissionStatusV1 admit_d4(
    const generator::D4GenerationRequestV2 &source,
    const generator::D4GenerationResultV2 &generated,
    const std::uint64_t faction_head) {
  body::D4EmbodimentAdmissionRequestV1 admission{};
  admission.manifest = &generated.manifest;
  admission.heads = {source.catalog_generation_head,
                     source.habitat.law_generation_head,
                     source.d4_habitat_head, faction_head, 439U};
  const auto medium = static_cast<unsigned>(generated.manifest.support_medium);
  admission.permitted_support_media_mask =
      static_cast<std::uint16_t>(std::uint16_t{1U} << medium);
  body::D4EmbodimentWitnessV1 witness{};
  return body::admit_d4_embodiment(admission, witness);
}

void direct_d4_generation_and_admission() {
  const auto source = request();
  generator::D4GenerationResultV2 generated{};
  expect("generate D4", generator::generate_d4_embodiment(source, generated));
  expect("validate result",
         generator::validate_d4_generation_result(source, generated));

  const auto &access = generated.manifest.dimensional_access;
  if (access.supported_axis_mask != body::kD4AxisMask ||
      access.stable_plane_mask != body::kD4AxisMask ||
      access.hidden_axis_sense_mask != 0U ||
      generated.manifest.superfamily != source.morphology ||
      generated.manifest.receipts.habitat_receipt_id !=
          source.d4_habitat_head ||
      generated.manifest.faction_receipt_id !=
          source.faction.faction_receipt_id ||
      generated.receipt.catalog_generation_head !=
          source.catalog_generation_head ||
      generated.receipt.faction_identity != source.faction.faction_identity ||
      generated.receipt.candidate_work_units >
          generator::kD4GenerationMaximumCandidateWorkUnitsV2 ||
      generated.receipt.retained_bytes != sizeof(generated)) {
    fail("D4 generation binding mismatch");
  }
  if (admit_d4(source, generated, source.faction.faction_receipt_id) !=
      body::D4EmbodimentAdmissionStatusV1::Ready) {
    fail("generated body rejected by D4 admission");
  }

  const auto digest = generated.manifest.canonical_digest;
  body::seal_embodiment(generated.manifest);
  if (generated.manifest.canonical_digest != digest) {
    fail("deterministic reseal changed digest");
  }
  expect("validate reseal",
         generator::validate_d4_generation_result(source, generated));
}

void all_morphology_families() {
  for (unsigned index = 0U; index <= static_cast<unsigned>(
           body::MorphologySuperfamilyV1::FieldFluidHybrid); ++index) {
    const auto morphology =
        static_cast<body::MorphologySuperfamilyV1>(index);
    const auto source = request(morphology);
    generator::D4GenerationResultV2 generated{};
    expect("morphology family",
           generator::generate_d4_embodiment(source, generated));
    if (generated.manifest.superfamily != morphology ||
        generated.manifest.support_medium != medium_for(morphology) ||
        admit_d4(source, generated, source.faction.faction_receipt_id) !=
            body::D4EmbodimentAdmissionStatusV1::Ready) {
      fail("morphology family is not D4-admissible");
    }
  }
}

void deterministic_authority_digest() {
  const auto source = request(body::MorphologySuperfamilyV1::SyntheticRobotic);
  generator::D4GenerationResultV2 first{};
  generator::D4GenerationResultV2 second{};
  expect("deterministic first",
         generator::generate_d4_embodiment(source, first));
  expect("deterministic second",
         generator::generate_d4_embodiment(source, second));
  if (std::memcmp(&first, &second, sizeof(first)) != 0) {
    fail("same authority request produced different bytes");
  }

  auto another_catalog = source;
  another_catalog.catalog_generation_head = 443U;
  another_catalog.faction.catalog_generation_head = 443U;
  generator::D4GenerationResultV2 rebound{};
  expect("catalog rebound",
         generator::generate_d4_embodiment(another_catalog, rebound));
  if (first.manifest.canonical_digest != rebound.manifest.canonical_digest ||
      first.receipt.request_digest == rebound.receipt.request_digest ||
      first.receipt.canonical_digest == rebound.receipt.canonical_digest) {
    fail("catalog authority is absent from deterministic receipt");
  }

  auto another_role = source;
  another_role.role_receipt_id = 449U;
  expect("role rebound",
         generator::generate_d4_embodiment(another_role, rebound));
  if (first.manifest.canonical_digest == rebound.manifest.canonical_digest ||
      first.receipt.request_digest == rebound.receipt.request_digest) {
    fail("role authority is absent from deterministic digest");
  }
}

void request_negative_controls() {
  const auto valid = request();
  generator::D4GenerationResultV2 output{};
  expect("negative sentinel", generator::generate_d4_embodiment(valid, output));
  const auto sentinel = output;

  auto bad = valid;
  bad.operational_dimension = 5U;
  expect("D5 on D4 route", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidDimension);

  bad = valid;
  bad.axis_schema = static_cast<generator::OperationalAxisSchemaV2>(2U);
  expect("foreign axis schema", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidAxisSchema);

  bad = valid;
  bad.operational_axis_mask = 0x001FU;
  expect("wide axis mask", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidAxisMask);

  bad = valid;
  bad.d4_habitat_head += 1U;
  expect("foreign habitat", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidHabitat);

  bad = valid;
  bad.support_medium = body::SupportMediumV1::Atmosphere;
  expect("incompatible morphology habitat",
         generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidHabitat);

  bad = valid;
  bad.faction.catalog_generation_head += 1U;
  expect("foreign faction catalog",
         generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidFactionBinding);

  bad = valid;
  bad.morphology = static_cast<body::MorphologySuperfamilyV1>(255U);
  expect("invalid morphology", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidMorphology);

  bad = valid;
  bad.reserved1[0] = 1U;
  expect("reserved nonzero", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::ReservedNonZero);

  bad = valid;
  bad.cancellation_requested = 1U;
  expect("cancelled", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::Cancelled);
  if (std::memcmp(&output, &sentinel, sizeof(output)) != 0) {
    fail("cancellation changed output");
  }
  bad.cancellation_requested = 2U;
  expect("invalid cancellation", generator::generate_d4_embodiment(bad, output),
         generator::D4GenerationStatusV2::InvalidCancellation);
  if (std::memcmp(&output, &sentinel, sizeof(output)) != 0) {
    fail("invalid cancellation changed output");
  }

  if (admit_d4(valid, sentinel, valid.faction.faction_receipt_id + 1U) !=
      body::D4EmbodimentAdmissionStatusV1::InvalidHeads) {
    fail("foreign faction passed D4 admission");
  }
}

void v1_regression() {
  generator::GenerationRequestV1 legacy{};
  legacy.stable_identity = 503U;
  legacy.explicit_seed = 509U;
  legacy.receipts = {521U, 523U, 541U, 547U};
  legacy.faction_receipt_id = 557U;
  generator::GenerationResultV1 generated{};
  if (generator::generate_embodiment(legacy, generated) !=
          body::EmbodimentStatus::Ready ||
      generated.manifest.dimensional_access.supported_axis_mask != 0x001FU ||
      generated.manifest.dimensional_access.stable_plane_mask != 0x000FU ||
      generated.manifest.dimensional_access.hidden_axis_sense_mask != 0x0010U) {
    fail("v1 generation behavior regressed");
  }
}

} // namespace

int main() {
  direct_d4_generation_and_admission();
  all_morphology_families();
  deterministic_authority_digest();
  request_negative_controls();
  v1_regression();
  return 0;
}
