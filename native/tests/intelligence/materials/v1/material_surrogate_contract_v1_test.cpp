#include "intelligence/materials/v1/material_surrogate_contract_v1.hpp"

#include <cstdlib>
#include <iostream>
#include <span>

namespace material = latticewake::intelligence::materials::v1;

namespace {

[[noreturn]] void fail(const char *label, const material::StatusV1 actual,
                       const material::StatusV1 expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, const material::StatusV1 actual,
            const material::StatusV1 expected = material::StatusV1::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

material::ReceiptAuthV1 auth(const std::uint64_t issuer = 7001U) {
  return {.scheme = material::ReceiptAuthSchemeV1::RegistryAttestationV1,
          .reserved = {},
          .trust_domain_id = 6001U,
          .issuer_key_id = issuer,
          .verification_revision = 3U,
          .attestation_digest = 7002U + issuer};
}

material::SourceRegistryReceiptV1 make_source() {
  material::SourceRegistryReceiptV1 source{};
  source.receipt_id = 101U;
  source.revision = 2U;
  source.law_generation = 44U;
  source.element_count = 3U;
  source.element_ids[0] = 6U;
  source.element_ids[1] = 8U;
  source.element_ids[2] = 14U;
  source.phase_count = 2U;
  source.phase_ids[0] = 501U;
  source.phase_ids[1] = 502U;
  source.unit_count = 4U;
  source.units[0] = {1U, 1U, material::UnitDimensionV1::FractionPpm,
                     {}, 1, 1U};
  source.units[1] = {2U, 1U, material::UnitDimensionV1::TemperatureMicroKelvin,
                     {}, 1, 1U};
  source.units[2] = {3U, 1U, material::UnitDimensionV1::PressureMicroPascal,
                     {}, 1, 1U};
  source.units[3] = {
      4U, 1U, material::UnitDimensionV1::DensityMicroKilogramPerMetre3,
      {}, 1, 1U};
  source.source_digest = 8001U;
  source.law_digest = 8002U;
  source.auth = auth();
  material::seal_source_receipt(source);
  return source;
}

material::DatasetRegistryReceiptV1 make_dataset(
    const material::SourceRegistryReceiptV1 &source) {
  material::DatasetRegistryReceiptV1 dataset{};
  dataset.receipt_id = 201U;
  dataset.revision = 3U;
  dataset.source_receipt_id = source.receipt_id;
  dataset.source_receipt_revision = source.revision;
  dataset.source_receipt_hash = source.canonical_hash;
  dataset.source_content_digest = source.source_digest;
  dataset.law_generation = source.law_generation;
  dataset.law_digest = source.law_digest;
  dataset.dataset_digest = 8101U;
  dataset.schema_digest = 8102U;
  dataset.sample_count = 128U;
  dataset.feature_count = 7U;
  dataset.auth = auth();
  material::seal_dataset_receipt(dataset);
  return dataset;
}

material::OracleRegistryReceiptV1 make_oracle(
    const material::SourceRegistryReceiptV1 &source) {
  material::OracleRegistryReceiptV1 oracle{};
  oracle.receipt_id = 401U;
  oracle.revision = 5U;
  oracle.source_receipt_id = source.receipt_id;
  oracle.source_receipt_revision = source.revision;
  oracle.source_receipt_hash = source.canonical_hash;
  oracle.source_content_digest = source.source_digest;
  oracle.law_generation = source.law_generation;
  oracle.law_digest = source.law_digest;
  oracle.oracle_digest = 8301U;
  oracle.bound_count = 2U;
  oracle.bounds[0] = {
      .property_id = 1001U,
      .unit_id = 4U,
      .axis = material::ThermodynamicAxisV1::Temperature,
      .kind = material::OracleBoundKindV1::Scalar,
      .point_count = 0U,
      .reserved = {},
      .domain_lower = 200'000,
      .domain_upper = 1'000'000,
      .scalar_lower = 10'000,
      .scalar_upper = 400'000,
      .points = {}};
  oracle.bounds[1] = {
      .property_id = 1002U,
      .unit_id = 3U,
      .axis = material::ThermodynamicAxisV1::Pressure,
      .kind = material::OracleBoundKindV1::Table,
      .point_count = 3U,
      .reserved = {},
      .domain_lower = 1'000,
      .domain_upper = 900'000,
      .scalar_lower = 0,
      .scalar_upper = 0,
      .points = {material::OraclePointV1{1'000, 100, 200},
                 material::OraclePointV1{450'000, 200, 500},
                 material::OraclePointV1{900'000, 400, 900}}};
  oracle.auth = auth();
  material::seal_oracle_receipt(oracle);
  return oracle;
}

material::FallbackRegistryReceiptV1 make_fallback(
    const material::SourceRegistryReceiptV1 &source,
    const material::OracleRegistryReceiptV1 &oracle) {
  material::FallbackRegistryReceiptV1 fallback{};
  fallback.receipt_id = 501U;
  fallback.revision = 7U;
  fallback.source_receipt_id = source.receipt_id;
  fallback.source_receipt_revision = source.revision;
  fallback.source_receipt_hash = source.canonical_hash;
  fallback.source_content_digest = source.source_digest;
  fallback.oracle_receipt_id = oracle.receipt_id;
  fallback.oracle_receipt_revision = oracle.revision;
  fallback.oracle_receipt_hash = oracle.canonical_hash;
  fallback.oracle_content_digest = oracle.oracle_digest;
  fallback.law_generation = source.law_generation;
  fallback.law_digest = source.law_digest;
  fallback.algorithm_id = material::kReferenceFallbackAlgorithmIdV1;
  fallback.algorithm_version = material::kReferenceFallbackAlgorithmVersionV1;
  fallback.algorithm_digest = material::kReferenceFallbackContractDigestV1;
  fallback.available = 1U;
  fallback.auth = auth();
  material::seal_fallback_receipt(fallback);
  return fallback;
}

material::ModelRegistryReceiptV1 make_model(
    const material::SourceRegistryReceiptV1 &source,
    const material::DatasetRegistryReceiptV1 &dataset,
    const material::OracleRegistryReceiptV1 &oracle,
    const material::FallbackRegistryReceiptV1 &fallback) {
  material::ModelRegistryReceiptV1 model{};
  model.receipt_id = 301U;
  model.revision = 4U;
  model.source_receipt_id = source.receipt_id;
  model.source_receipt_revision = source.revision;
  model.source_receipt_hash = source.canonical_hash;
  model.source_content_digest = source.source_digest;
  model.dataset_receipt_id = dataset.receipt_id;
  model.dataset_receipt_revision = dataset.revision;
  model.dataset_receipt_hash = dataset.canonical_hash;
  model.dataset_content_digest = dataset.dataset_digest;
  model.oracle_receipt_id = oracle.receipt_id;
  model.oracle_receipt_revision = oracle.revision;
  model.oracle_receipt_hash = oracle.canonical_hash;
  model.oracle_content_digest = oracle.oracle_digest;
  model.law_generation = source.law_generation;
  model.law_digest = source.law_digest;
  model.model_id = 9001U;
  model.model_version = 1U;
  model.model_digest = 8202U;
  model.fallback_receipt_id = fallback.receipt_id;
  model.fallback_receipt_revision = fallback.revision;
  model.fallback_receipt_hash = fallback.canonical_hash;
  model.fallback_algorithm_id = fallback.algorithm_id;
  model.fallback_algorithm_version = fallback.algorithm_version;
  model.fallback_algorithm_digest = fallback.algorithm_digest;
  model.property_count = 2U;
  model.conservation_unit_id = 1U;
  model.conservation_tolerance_ppm = 16U;
  model.symmetry_property_id = 1001U;
  model.symmetry_unit_id = 4U;
  model.symmetry_tolerance = 500'000U;
  model.domain = {.minimum_dimension = 4U,
                  .maximum_dimension = 12U,
                  .reserved = {},
                  .minimum_temperature = 200'000,
                  .maximum_temperature = 1'000'000,
                  .minimum_pressure = 1'000,
                  .maximum_pressure = 900'000,
                  .minimum_density = 1'000,
                  .maximum_density = 900'000};
  model.properties[0] = {.property_id = 1001U,
                         .unit_id = 4U,
                         .maximum_property_uncertainty = 100'000'000U,
                         .kind = material::PropertyKindV1::Density,
                         .required = 1U,
                         .reserved = {}};
  model.properties[1] = {.property_id = 1002U,
                         .unit_id = 3U,
                         .maximum_property_uncertainty = 100'000'000U,
                         .kind = material::PropertyKindV1::BulkModulus,
                         .required = 1U,
                         .reserved = {}};
  model.auth = auth();
  material::seal_model_receipt(model);
  return model;
}

material::MaterialInputV1 make_input() {
  material::MaterialInputV1 input{};
  input.composition.fraction_unit_id = 1U;
  input.composition.component_count = 3U;
  input.composition.components[0] = {6U, 500'000U, 10U, 0U};
  input.composition.components[1] = {8U, 300'000U, 12U, 0U};
  input.composition.components[2] = {14U, 200'000U, 8U, 0U};
  input.phase = {.phase_id = 501U,
                 .fraction_unit_id = 1U,
                 .kind = material::PhaseKindV1::Solid,
                 .reserved = {},
                 .law_generation = 44U,
                 .fraction_ppm = material::kCompositionScalePpmV1,
                 .uncertainty_ppm = 4U};
  input.thermodynamics.dimension = 5U;
  input.thermodynamics.temperature = {2U, {}, 300'000, 100U};
  input.thermodynamics.pressure = {3U, {}, 300'000, 200U};
  input.thermodynamics.density = {4U, {}, 10'000, 50U};
  return input;
}

material::InferenceRequestV1 make_request() {
  material::InferenceRequestV1 request{};
  request.request_id = 700U;
  request.logical_tick = 9U;
  request.allow_fallback = 1U;
  request.cancellation = {.receipt_id = 710U,
                          .revision = 1U,
                          .receipt_digest = 711U,
                          .trust_domain_id = 6001U,
                          .authority_id = 900U,
                          .token_epoch = 1U,
                          .cancelled = 0U,
                          .reserved = {}};
  request.deadline = {.receipt_id = 720U,
                      .revision = 1U,
                      .receipt_digest = 721U,
                      .trust_domain_id = 6001U,
                      .authority_id = 901U,
                      .deadline_tick = 10U,
                      .active = 1U,
                      .reserved = {}};
  request.resources = {.receipt_id = 730U,
                       .revision = 1U,
                       .receipt_digest = 731U,
                       .trust_domain_id = 6001U,
                       .authority_id = 902U,
                       .work_units_cap = 8'000U,
                       .scratch_bytes_cap = 32U * 1024U,
                       .retained_bytes_cap = 32U * 1024U,
                       .worker_count = 1U,
                       .reserved = {}};
  return request;
}

void receipt_and_trust_controls(
    const material::SourceRegistryReceiptV1 &source,
    const material::DatasetRegistryReceiptV1 &dataset,
    const material::ModelRegistryReceiptV1 &model,
    const material::OracleRegistryReceiptV1 &oracle,
    const material::FallbackRegistryReceiptV1 &fallback) {
  expect("source structure", material::validate_source_receipt(source),
         material::StatusV1::ProposalReady);
  expect("dataset structure", material::validate_dataset_receipt(dataset),
         material::StatusV1::ProposalReady);
  expect("model structure", material::validate_model_receipt(model),
         material::StatusV1::ProposalReady);
  expect("oracle structure", material::validate_oracle_receipt(oracle),
         material::StatusV1::ProposalReady);
  expect("fallback structure", material::validate_fallback_receipt(fallback),
         material::StatusV1::ProposalReady);
  expect("registry bundle", material::validate_registry_bundle(
                                source, dataset, model, oracle, fallback),
         material::StatusV1::ProposalReady);

  material::AdmissionReceiptV1 admission{};
  expect("proposal-only bundle admission",
         material::admit_registry_bundle(source, dataset, model, oracle,
                                          fallback, admission),
         material::StatusV1::ProposalReady);
  expect("proposal cannot self-promote",
         material::validate_admission_receipt(admission),
         material::StatusV1::ExternalTrustRequired);
  if (admission.identity.source.revision != source.revision ||
      admission.identity.dataset.canonical_hash != dataset.canonical_hash ||
      admission.identity.model.content_digest != model.model_digest ||
      admission.identity.oracle.receipt_id != oracle.receipt_id ||
      admission.identity.fallback.canonical_hash != fallback.canonical_hash)
    std::exit(2);
  auto forged = admission;
  forged.trust_state = material::TrustStateV1::ExternallyVerified;
  forged.canonical_size = material::canonical_admission_size(forged);
  forged.canonical_hash = material::canonical_admission_hash(forged);
  expect("public fields cannot mint external trust",
         material::validate_admission_receipt(forged),
         material::StatusV1::InvalidReceipt);

  auto bad_law = dataset;
  bad_law.law_digest = 9999U;
  material::seal_dataset_receipt(bad_law);
  expect("cross-receipt law digest",
         material::validate_registry_bundle(source, bad_law, model, oracle,
                                              fallback),
         material::StatusV1::ReceiptKindMismatch);
  auto missing_provenance = source;
  missing_provenance.auth.scheme =
      material::ReceiptAuthSchemeV1::Unauthenticated;
  material::seal_source_receipt(missing_provenance);
  expect("missing registry provenance",
         material::validate_source_receipt(missing_provenance),
         material::StatusV1::UnauthenticatedReceipt);
  auto foreign_trust = oracle;
  foreign_trust.auth.trust_domain_id = 6002U;
  material::seal_oracle_receipt(foreign_trust);
  expect("foreign issuer trust domain",
         material::validate_registry_bundle(source, dataset, model,
                                              foreign_trust, fallback),
         material::StatusV1::ReceiptKindMismatch);
  auto removed = fallback;
  removed.available = 0U;
  removed.revoked = 1U;
  removed.removal_generation = 8U;
  material::seal_fallback_receipt(removed);
  expect("revoked fallback", material::validate_fallback_receipt(removed),
         material::StatusV1::FallbackRevoked);
  auto revised = fallback;
  ++revised.revision;
  material::seal_fallback_receipt(revised);
  expect("fallback revision and hash are exact",
         material::validate_registry_bundle(source, dataset, model, oracle,
                                              revised),
         material::StatusV1::ReceiptKindMismatch);
  auto replacement_source = source;
  ++replacement_source.revision;
  ++replacement_source.source_digest;
  material::seal_source_receipt(replacement_source);
  expect("same-id replacement source rejected",
         material::validate_registry_bundle(replacement_source, dataset, model,
                                              oracle, fallback),
         material::StatusV1::ReceiptKindMismatch);
  auto replacement_dataset = dataset;
  ++replacement_dataset.revision;
  ++replacement_dataset.dataset_digest;
  material::seal_dataset_receipt(replacement_dataset);
  expect("same-id replacement dataset rejected",
         material::validate_registry_bundle(source, replacement_dataset, model,
                                              oracle, fallback),
         material::StatusV1::ReceiptKindMismatch);
  auto replacement_oracle = oracle;
  ++replacement_oracle.revision;
  ++replacement_oracle.oracle_digest;
  material::seal_oracle_receipt(replacement_oracle);
  expect("same-id replacement oracle rejected",
         material::validate_registry_bundle(source, dataset, model,
                                              replacement_oracle, fallback),
         material::StatusV1::ReceiptKindMismatch);
  auto unknown_algorithm = fallback;
  ++unknown_algorithm.algorithm_id;
  material::seal_fallback_receipt(unknown_algorithm);
  expect("unknown fallback executable identity",
         material::validate_fallback_receipt(unknown_algorithm),
         material::StatusV1::InvalidFallback);
}

void input_controls(const material::SourceRegistryReceiptV1 &source,
                    const material::ModelRegistryReceiptV1 &model) {
  const auto valid = make_input();
  expect("material input", material::validate_material_input(source, model, valid));
  auto bad = valid;
  bad.composition.components[0].element_id = 999U;
  expect("unknown element", material::validate_material_input(source, model, bad),
         material::StatusV1::UnknownElement);
  bad = valid;
  bad.composition.components[0].fraction_ppm = 500'100U;
  expect("closure exceeds uncertainty",
         material::validate_material_input(source, model, bad),
         material::StatusV1::InvalidComposition);
  bad = valid;
  bad.thermodynamics.temperature.unit_id = 3U;
  expect("wrong quantity unit", material::validate_material_input(source, model,
                                                                   bad),
         material::StatusV1::InvalidUnit);
}

material::InferenceOutputV1 make_output(
    const material::SourceRegistryReceiptV1 &source,
    const material::DatasetRegistryReceiptV1 &dataset,
    const material::ModelRegistryReceiptV1 &model,
    const material::OracleRegistryReceiptV1 &oracle,
    const material::FallbackRegistryReceiptV1 &fallback) {
  material::InferenceOutputV1 output{};
  expect("surrogate proposal",
         material::infer_material_candidate(source, dataset, model, oracle,
                                              fallback, make_input(),
                                              make_request(), output),
         material::StatusV1::ProposalReady);
  expect("proposal validates", material::validate_output(output),
         material::StatusV1::ProposalReady);
  return output;
}

void inference_controls(const material::SourceRegistryReceiptV1 &source,
                        const material::DatasetRegistryReceiptV1 &dataset,
                        const material::ModelRegistryReceiptV1 &model,
                        const material::OracleRegistryReceiptV1 &oracle,
                        const material::FallbackRegistryReceiptV1 &fallback) {
  const auto output = make_output(source, dataset, model, oracle, fallback);
  if (output.trust_state != material::TrustStateV1::UnverifiedProposal ||
      output.input_hash !=
          material::canonical_material_input_hash(make_input()) ||
      output.property_count != 2U ||
      output.invariants.conservation_residual_ppm != 0U ||
      output.identity.dataset.content_digest != dataset.dataset_digest ||
      output.identity.model.canonical_hash != model.canonical_hash ||
      output.identity.oracle.revision != oracle.revision ||
      output.execution.resource_digest != make_request().resources.receipt_digest ||
      output.execution.work_units_cap !=
          make_request().resources.work_units_cap ||
      output.execution.scratch_bytes_used !=
          material::kReferenceScratchBytesUsedV1 ||
      output.properties[0].property_uncertainty != 24'375U ||
      output.properties[0].composition_uncertainty_ppm != 30U ||
      output.properties[0].phase_uncertainty_ppm != 4U ||
      output.properties[0].axis_uncertainty_unit_id != 2U)
    std::exit(3);
  const auto &symmetry_property = output.properties[0];
  const auto reflected_value = symmetry_property.value * 2;
  const auto oracle_centre =
      symmetry_property.oracle_lower + symmetry_property.oracle_upper;
  const auto expected_symmetry = reflected_value >= oracle_centre
                                     ? reflected_value - oracle_centre
                                     : oracle_centre - reflected_value;
  if (output.invariants.symmetry_property_id !=
          symmetry_property.property_id ||
      output.invariants.symmetry_unit_id != symmetry_property.unit_id ||
      output.invariants.symmetry_residual !=
          static_cast<std::uint64_t>(expected_symmetry))
    std::exit(11);

  auto uncertain_closure = make_input();
  uncertain_closure.composition.components[0].fraction_ppm = 499'999U;
  material::InferenceOutputV1 closure{};
  expect("typed nonzero closure residual",
         material::infer_material_candidate(source, dataset, model, oracle,
                                              fallback, uncertain_closure,
                                              make_request(), closure),
         material::StatusV1::ProposalReady);
  if (closure.invariants.conservation_residual_ppm != 1U ||
      closure.invariants.conservation_unit_id != 1U)
    std::exit(4);

  auto outside = make_input();
  outside.thermodynamics.temperature.value = 1'500'000;
  material::InferenceOutputV1 fallback_output{};
  expect("exact deterministic fallback",
         material::infer_material_candidate(source, dataset, model, oracle,
                                              fallback, outside, make_request(),
                                              fallback_output),
         material::StatusV1::ProposalReady);
  if (fallback_output.path !=
          material::InferencePathV1::DeterministicFallback ||
      fallback_output.identity.fallback.receipt_id != fallback.receipt_id)
    std::exit(5);

  auto cancelled = make_request();
  cancelled.cancellation.cancelled = 1U;
  material::InferenceOutputV1 unchanged{};
  unchanged.request_id = 88U;
  expect("cancellation",
         material::infer_material_candidate(source, dataset, model, oracle,
                                              fallback, make_input(), cancelled,
                                              unchanged),
         material::StatusV1::Cancelled);
  if (unchanged.request_id != 88U) std::exit(6);
  auto expired = make_request();
  expired.logical_tick = 11U;
  expect("deadline",
         material::infer_material_candidate(source, dataset, model, oracle,
                                              fallback, make_input(), expired,
                                              unchanged),
         material::StatusV1::DeadlineExceeded);
  auto foreign_resources = make_request();
  foreign_resources.resources.trust_domain_id = 999U;
  expect("resource trust domain",
         material::infer_material_candidate(source, dataset, model, oracle,
                                              fallback, make_input(),
                                              foreign_resources, unchanged),
         material::StatusV1::InvalidResourceReceipt);

  auto narrow_model = model;
  narrow_model.properties[0].maximum_property_uncertainty = 1U;
  material::seal_model_receipt(narrow_model);
  expect("uncertainty is never clamped downward",
         material::infer_material_candidate(source, dataset, narrow_model,
                                              oracle, fallback, make_input(),
                                              make_request(), unchanged),
         material::StatusV1::UncertaintyExceeded);
  if (unchanged.request_id != 88U) std::exit(7);

  auto removed = fallback;
  removed.revoked = 1U;
  removed.available = 0U;
  removed.removal_generation = 9U;
  material::seal_fallback_receipt(removed);
  expect("removed fallback blocks all inference",
         material::infer_material_candidate(source, dataset, model, oracle,
                                              removed, make_input(),
                                              make_request(), unchanged),
         material::StatusV1::FallbackRevoked);
}

void wire_controls(const material::SourceRegistryReceiptV1 &source,
                   const material::DatasetRegistryReceiptV1 &dataset,
                   const material::ModelRegistryReceiptV1 &model,
                   const material::OracleRegistryReceiptV1 &oracle,
                   const material::FallbackRegistryReceiptV1 &fallback) {
  material::AdmissionReceiptV1 admission{};
  expect("admission proposal for wire",
         material::admit_registry_bundle(source, dataset, model, oracle,
                                          fallback, admission),
         material::StatusV1::ProposalReady);
  material::CanonicalWireImageV1 admission_wire{};
  expect("encode admission LE wire",
         material::encode_admission_wire(admission, admission_wire),
         material::StatusV1::ProposalReady);
  material::AdmissionReceiptV1 admission_cold{};
  expect("decode admission LE wire",
         material::decode_admission_wire(
             std::span<const std::uint8_t>(admission_wire.bytes.data(),
                                           admission_wire.size),
             admission_cold),
         material::StatusV1::ProposalReady);
  if (admission_cold.canonical_hash != admission.canonical_hash) std::exit(8);

  const auto output = make_output(source, dataset, model, oracle, fallback);
  material::CanonicalWireImageV1 wire{};
  expect("encode output LE wire", material::encode_output_wire(output, wire),
         material::StatusV1::ProposalReady);
  material::InferenceOutputV1 cold{};
  expect("decode output LE wire",
         material::decode_output_wire(
             std::span<const std::uint8_t>(wire.bytes.data(), wire.size), cold),
         material::StatusV1::ProposalReady);
  if (cold.canonical_hash != output.canonical_hash ||
      cold.identity.dataset.revision != dataset.revision)
    std::exit(9);

  material::InferenceOutputV1 sentinel{};
  sentinel.request_id = 1234U;
  expect("truncated wire",
         material::decode_output_wire(
             std::span<const std::uint8_t>(wire.bytes.data(), wire.size - 1U),
             sentinel),
         material::StatusV1::MalformedWire);
  expect("trailing wire",
         material::decode_output_wire(
             std::span<const std::uint8_t>(wire.bytes.data(), wire.size + 1U),
             sentinel),
         material::StatusV1::TrailingBytes);
  auto hostile = wire;
  constexpr std::size_t kOutputPropertyCountOffset = 54U;
  hostile.bytes[kOutputPropertyCountOffset] = 0xffU;
  expect("hostile property count",
         material::decode_output_wire(
             std::span<const std::uint8_t>(hostile.bytes.data(), hostile.size),
             sentinel),
         material::StatusV1::MalformedWire);
  hostile = wire;
  hostile.bytes[0] ^= 1U;
  expect("hostile magic",
         material::decode_output_wire(
             std::span<const std::uint8_t>(hostile.bytes.data(), hostile.size),
             sentinel),
         material::StatusV1::MalformedWire);
  hostile = wire;
  constexpr std::size_t kOutputCanonicalHashOffset = 20U;
  hostile.bytes[kOutputCanonicalHashOffset] ^= 1U;
  expect("tampered canonical payload",
         material::decode_output_wire(
             std::span<const std::uint8_t>(hostile.bytes.data(), hostile.size),
             sentinel),
         material::StatusV1::InvalidReceipt);
  if (sentinel.request_id != 1234U) std::exit(10);
}

} // namespace

int main() {
  const auto source = make_source();
  const auto dataset = make_dataset(source);
  const auto oracle = make_oracle(source);
  const auto fallback = make_fallback(source, oracle);
  const auto model = make_model(source, dataset, oracle, fallback);
  receipt_and_trust_controls(source, dataset, model, oracle, fallback);
  input_controls(source, model);
  inference_controls(source, dataset, model, oracle, fallback);
  wire_controls(source, dataset, model, oracle, fallback);
  std::cout << "material surrogate contract v1 tests passed\n";
  return 0;
}
