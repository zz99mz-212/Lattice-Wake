#include "physics/matter/decay/runtime/v1/material_decay_runtime_v1.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>

namespace runtime = latticewake::physics::matter::decay::runtime::v1;
namespace decay = latticewake::physics::matter::decay::v1;
namespace registry = latticewake::physics::matter::registry::v1;

namespace {

void expect(const bool value, const char* message) {
  if (!value) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

bool same_state(const runtime::RuntimeStateV1& left,
                const runtime::RuntimeStateV1& right) {
  return left.canonical_size == right.canonical_size &&
         left.canonical_digest == right.canonical_digest;
}

registry::DigestV1 digest(const std::uint64_t seed) {
  registry::DigestV1 value{};
  for (std::size_t index = 0U; index < value.bytes.size(); ++index)
    value.bytes[index] = static_cast<std::uint8_t>(seed + index);
  return value;
}

registry::RationalV1 rational(const std::int64_t numerator,
                              const std::uint64_t denominator = 1U) {
  return {.numerator = numerator, .denominator = denominator};
}

registry::UnitDefinitionV1 unit(const std::uint32_t id,
                                const registry::QuantityKindV1 quantity) {
  registry::UnitDefinitionV1 value{};
  value.unit_id = id;
  value.version = 1U;
  value.review_receipt_id = 100U + id;
  value.scale_numerator = 1U;
  value.scale_denominator = 1U;
  value.quantity = quantity;
  if (quantity == registry::QuantityKindV1::Mass) value.dimensions[1] = 1;
  if (quantity == registry::QuantityKindV1::Energy) value.dimensions = {2, 1, -2, 0, 0, 0, 0};
  if (quantity == registry::QuantityKindV1::Temperature) value.dimensions[3] = 1;
  value.source_digest = digest(10U + id);
  return value;
}

registry::PropertyReferenceV1 property() {
  registry::PropertyReferenceV1 value{};
  value.property_id = 700U;
  value.version = 1U;
  value.kind = registry::PropertyKindV1::Nuclear;
  value.value_quantity = registry::QuantityKindV1::Energy;
  value.range_count = 1U;
  value.value_unit_id = 2U;
  value.model_id = 701U;
  value.review_receipt_id = 702U;
  value.source_digest = digest(703U);
  value.uncertainty.absolute = rational(1, 100U);
  value.uncertainty.confidence_per_mille = 950U;
  value.ranges[0].condition = registry::ConditionKindV1::Temperature;
  value.ranges[0].lower_inclusive = 1U;
  value.ranges[0].upper_inclusive = 1U;
  value.ranges[0].unit_id = 3U;
  value.ranges[0].lower = rational(0);
  value.ranges[0].upper = rational(1000);
  return value;
}

registry::ElementRecordV1 element(const std::uint16_t atomic_number) {
  registry::ElementRecordV1 value{};
  value.atomic_number = atomic_number;
  value.revision = 1U;
  value.review_receipt_id = 200U + atomic_number;
  value.atomic_weight_unit_id = 1U;
  value.standard_atomic_weight = rational(atomic_number);
  value.atomic_weight_uncertainty.absolute = rational(1, 100U);
  value.atomic_weight_uncertainty.confidence_per_mille = 900U;
  value.source_digest = digest(210U + atomic_number);
  return value;
}

registry::IsotopeRecordV1 isotope(const std::uint64_t id, const std::uint16_t z,
                                  const std::uint16_t a, const std::uint8_t stable) {
  registry::IsotopeRecordV1 value{};
  value.isotope_id = id;
  value.atomic_number = z;
  value.mass_number = a;
  value.revision = 1U;
  value.review_receipt_id = 300U + id;
  value.mass_unit_id = 1U;
  value.abundance_context = registry::IsotopeAbundanceContextV1::Synthetic;
  value.stable = stable;
  value.mass = rational(a);
  value.mass_uncertainty.absolute = rational(1, 1000U);
  value.mass_uncertainty.confidence_per_mille = 900U;
  value.abundance = rational(1);
  value.source_digest = digest(310U + id);
  return value;
}

registry::PhaseRecordV1 phase() {
  registry::PhaseRecordV1 value{};
  value.phase_id = 800U;
  value.kind = registry::PhaseKindV1::Solid;
  value.condition_count = 1U;
  value.review_receipt_id = 801U;
  value.source_digest = digest(802U);
  value.conditions[0].condition = registry::ConditionKindV1::Temperature;
  value.conditions[0].lower_inclusive = 1U;
  value.conditions[0].upper_inclusive = 1U;
  value.conditions[0].unit_id = 3U;
  value.conditions[0].lower = rational(0);
  value.conditions[0].upper = rational(1000);
  return value;
}

std::unique_ptr<registry::MatterRegistryV1> make_registry() {
  auto value = std::make_unique<registry::MatterRegistryV1>();
  value->registry_id = 11U;
  value->generation = 12U;
  value->dataset_scope = registry::DatasetScopeV1::PinnedSubset;
  value->established_element_count = 2U;
  value->reviewed_date_yyyymmdd = 20260814U;
  value->dataset_source_digest = digest(1U);
  value->unit_count = 3U;
  value->units[0] = unit(1U, registry::QuantityKindV1::Mass);
  value->units[1] = unit(2U, registry::QuantityKindV1::Energy);
  value->units[2] = unit(3U, registry::QuantityKindV1::Temperature);
  value->element_count = 2U;
  value->elements[0] = element(6U);
  value->elements[1] = element(7U);
  value->isotope_count = 2U;
  value->isotopes[0] = isotope(1006U, 6U, 14U, 0U);
  value->isotopes[1] = isotope(1007U, 7U, 14U, 1U);
  value->material_count = 1U;
  auto& material = value->materials[0];
  material.material_id = 900U;
  material.kind = registry::MaterialKindV1::Isotopic;
  material.composition_count = 1U;
  material.phase_count = 1U;
  material.property_count = 1U;
  material.review_receipt_id = 901U;
  material.source_digest = digest(902U);
  material.declared_charge_e = rational(0);
  material.composition[0] = {.kind = registry::CompositionKindV1::Isotope,
                             .atomic_number = 6U,
                             .isotope_mass_number = 14U,
                             .species_id = 1006U,
                             .stoichiometric_amount = rational(1)};
  material.phases[0] = phase();
  material.properties[0] = property();
  registry::seal_registry_v1(*value);
  return value;
}

decay::ProvenanceV1 provenance(const std::uint64_t seed) {
  decay::ProvenanceV1 value{.source_receipt_id = seed,
                            .source_version = 1U,
                            .source_digest = seed + 1U,
                            .review_receipt_id = seed + 2U,
                            .review_version = 1U,
                            .subset_id = seed + 3U,
                            .chunk_id = seed + 4U,
                            .rights_decision = 1U};
  for (std::size_t index = 0U; index < decay::kSha256DigestBytesV1; ++index) {
    value.source_sha256.bytes[index] = static_cast<std::uint8_t>(seed + index + 1U);
    value.legal_sha256.bytes[index] = static_cast<std::uint8_t>(seed + index + 2U);
    value.parser_sha256.bytes[index] = static_cast<std::uint8_t>(seed + index + 3U);
    value.review_sha256.bytes[index] = static_cast<std::uint8_t>(seed + index + 4U);
  }
  return value;
}

decay::NuclearStateKeyV1 key(const std::uint16_t z, const std::uint16_t a) {
  decay::NuclearStateKeyV1 value{};
  value.atomic_number = z;
  value.nucleon_number = a;
  value.excitation_kind = decay::NuclearExcitationKindV1::Ground;
  value.evidence = decay::NuclearEvidenceStatusV1::Evaluated;
  value.source_lexical_length = 2U;
  value.source_lexical_value[0] = 'g';
  value.source_lexical_value[1] = '1';
  value.source_lexical_digest = 99U + z;
  return value;
}

decay::IsotopeRecordV1 stable(const std::uint32_t id, const std::uint16_t z) {
  decay::IsotopeRecordV1 value{};
  value.isotope_id = id;
  value.atomic_number = z;
  value.nucleon_number = 14U;
  value.stability = decay::IsotopeStabilityStatusV1::Stable;
  value.state_key = key(z, 14U);
  value.lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Exact;
  value.lifetime.source_kind = decay::LifetimeSourceKindV1::HalfLife;
  value.provenance = provenance(id);
  decay::seal_isotope(value);
  return value;
}

decay::IsotopeRecordV1 unstable() {
  decay::IsotopeRecordV1 value{};
  value.isotope_id = 1U;
  value.atomic_number = 6U;
  value.nucleon_number = 14U;
  value.stability = decay::IsotopeStabilityStatusV1::Unstable;
  value.state_key = key(6U, 14U);
  value.half_life = {.whole_seconds = 10U};
  value.half_life_uncertainty = {.attoseconds = 1U};
  value.lifetime.nominal = value.half_life;
  value.lifetime.lower_uncertainty = value.half_life_uncertainty;
  value.lifetime.upper_uncertainty = value.half_life_uncertainty;
  value.lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Interval;
  value.lifetime.source_kind = decay::LifetimeSourceKindV1::HalfLife;
  value.provenance = provenance(1U);
  value.decay_mode_count = 1U;
  auto& mode = value.modes[0];
  mode.mode_id = 1U;
  mode.kind = decay::DecayModeKindV1::BetaMinus;
  mode.daughter_count = 1U;
  mode.emission_count = 1U;
  mode.branch_nano = decay::kBranchScaleV1;
  mode.daughter_isotope_ids[0] = 2U;
  mode.q_value_nev = 10U;
  mode.emissions[0] = {.kind = decay::EmissionKindV1::Electron,
                       .charge_units = -1,
                       .energy_nev = 10U,
                       .spectrum = {.spectrum_id = 1U,
                                    .spectrum_version = 1U,
                                    .spectrum_digest = 2U}};
  decay::seal_isotope(value);
  return value;
}

std::unique_ptr<decay::IsotopeCatalogV1> make_catalog() {
  auto value = std::make_unique<decay::IsotopeCatalogV1>();
  value->provenance = provenance(500U);
  value->record_count = 2U;
  value->records[0] = unstable();
  value->records[1] = stable(2U, 7U);
  decay::seal_catalog(*value);
  return value;
}

runtime::RuntimeStateV1 make_state(const registry::MatterRegistryV1& registry_value,
                                   const decay::IsotopeCatalogV1& catalog) {
  runtime::RuntimeStateV1 value{};
  const auto& material = registry_value.materials[0];
  const auto& property_value = material.properties[0];
  value.identity = {.registry_id = registry_value.registry_id,
                    .registry_generation = registry_value.generation,
                    .registry_digest = registry_value.canonical_digest,
                    .material_id = material.material_id,
                    .material_review_receipt_id = material.review_receipt_id,
                    .material_source_digest = material.source_digest,
                    .source_registry_isotope_id = 1006U,
                    .property_id = property_value.property_id,
                    .property_version = property_value.version,
                    .property_value_unit_id = property_value.value_unit_id,
                    .property_model_id = property_value.model_id,
                    .property_review_receipt_id = property_value.review_receipt_id,
                    .property_source_digest = property_value.source_digest};
  value.catalog_digest = catalog.canonical_digest;
  value.isotope_binding_count = 2U;
  value.isotope_bindings[0] = {.decay_isotope_id = 1U, .registry_isotope_id = 1006U};
  value.isotope_bindings[1] = {.decay_isotope_id = 2U, .registry_isotope_id = 1007U};
  value.population.catalog_digest = catalog.canonical_digest;
  value.population.universe_id = 41U;
  value.population.world_id = 42U;
  value.population.law_id = 43U;
  value.population.law_generation = 44U;
  value.population.declared_energy_budget_nev = 1'000'000U;
  value.population.entry_count = 1U;
  value.population.entries[0] = {.isotope_id = 1U,
                                 .population_units = 100U * decay::kPopulationScaleV1};
  decay::seal_population(value.population);
  const auto composition = runtime::composition_digest_v1(value.population);
  value.composition = {.material_id = material.material_id,
                       .isotope_population_digest = composition,
                       .isotope_count = value.population.entry_count};
  value.energy = {.declared_energy_budget_nev = value.population.declared_energy_budget_nev};
  value.products = {.isotope_population_digest = composition,
                    .product_isotope_count = value.population.entry_count};
  value.consequence = {.material_id = material.material_id,
                       .property_id = property_value.property_id,
                       .property_model_id = property_value.model_id,
                       .composition_before_digest = composition,
                       .composition_after_digest = composition};
  runtime::seal_runtime_state_v1(value);
  return value;
}

decay::CanonicalTimeIntervalV1 interval() {
  return {.universe_id = 41U,
          .world_id = 42U,
          .law_id = 43U,
          .law_generation = 44U,
          .universe_tick_start = 0U,
          .universe_tick_end = 1U,
          .proper_time_delta = {.whole_seconds = 10U},
          .time_receipt_id = 45U,
          .time_receipt_digest = 46U};
}

decay::CanonicalTimeIntervalV1 next_interval() {
  auto value = interval();
  value.universe_tick_start = 1U;
  value.universe_tick_end = 2U;
  return value;
}

runtime::RuntimeAdvanceOptionsV1 options() {
  runtime::RuntimeAdvanceOptionsV1 value{};
  value.decay_options.mode = decay::DecayEvaluationModeV1::Expectation;
  value.decay_options.budget.maximum_work_units = 100'000U;
  return value;
}

void expect_resealed_tamper_rejected(
    const registry::MatterRegistryV1& registry_value,
    const decay::IsotopeCatalogV1& catalog, const runtime::RuntimeStateV1& tampered,
    const runtime::RuntimeStateV1& sentinel, const char* message) {
  auto output = sentinel;
  runtime::RuntimeStateV1 candidate{};
  const auto result = runtime::advance_material_decay_v1(
      registry_value, catalog, tampered, next_interval(), options(),
      {.candidate = &candidate, .candidate_bytes = sizeof(candidate)}, output);
  expect(result.status != runtime::RuntimeStatusV1::Ready && same_state(output, sentinel),
         message);
}

void test_proposal_binding_and_replay() {
  const auto registry_value = make_registry();
  const auto catalog = make_catalog();
  auto input = make_state(*registry_value, *catalog);
  expect(registry::validate_registry_structure_v1(*registry_value) ==
             registry::MatterRegistryStatusV1::ProposalOnly,
         "fixture remains proposal-only registry data");
  expect(runtime::validate_runtime_state_v1(*registry_value, *catalog, input) ==
             runtime::RuntimeStatusV1::Ready,
         "cross-pinned proposal state validates");
  auto output = input;
  runtime::RuntimeStateV1 candidate{};
  const auto result = runtime::advance_material_decay_v1(
      *registry_value, *catalog, input, interval(), options(),
      {.candidate = &candidate, .candidate_bytes = sizeof(candidate)}, output);
  expect(result.status == runtime::RuntimeStatusV1::Ready, "proposal evolution commits");
  expect(output.identity.material_id == input.identity.material_id,
         "material identity remains immutable");
  expect(output.composition.isotope_population_digest !=
             input.composition.isotope_population_digest,
         "composition ledger records products");
  expect(output.energy.emitted_energy_nev > input.energy.emitted_energy_nev,
         "energy ledger follows decay result");
  expect(output.consequence.recomputation_required == 1U,
         "property witness requests a real consumer recomputation only");
  expect(output.last_receipt.decay_receipt == result.receipt.decay_receipt,
         "runtime receipt carries exact decay solver receipt");
  expect(output.last_receipt.emitted_energy_after_nev == output.energy.emitted_energy_nev &&
             output.last_receipt.emitted_nucleon_after_units ==
                 output.energy.emitted_nucleon_units &&
             output.last_receipt.emitted_charge_after_units ==
                 output.energy.emitted_charge_units,
         "receipt ledger endpoints reconcile to canonical state");

  auto replay_options = options();
  replay_options.require_exact_receipt = 1U;
  replay_options.expected_receipt = result.receipt;
  auto replay_output = input;
  runtime::RuntimeStateV1 replay_candidate{};
  const auto replay = runtime::advance_material_decay_v1(
      *registry_value, *catalog, input, interval(), replay_options,
      {.candidate = &replay_candidate, .candidate_bytes = sizeof(replay_candidate)}, replay_output);
  expect(replay.status == runtime::RuntimeStatusV1::Ready && same_state(replay_output, output),
         "exact receipt verifies deterministic replay");

  replay_options.expected_receipt.emitted_energy_delta_nev += 1U;
  runtime::seal_receipt_v1(replay_options.expected_receipt);
  const auto untouched = replay_output;
  const auto mismatch = runtime::advance_material_decay_v1(
      *registry_value, *catalog, input, interval(), replay_options,
      {.candidate = &replay_candidate, .candidate_bytes = sizeof(replay_candidate)}, replay_output);
  expect(mismatch.status == runtime::RuntimeStatusV1::ReceiptMismatch &&
             same_state(replay_output, untouched),
         "tampered replay receipt cannot publish");
}

void test_resealed_witness_and_ledger_tampering_reject_atomically() {
  const auto registry_value = make_registry();
  const auto catalog = make_catalog();
  const auto input = make_state(*registry_value, *catalog);
  auto committed = input;
  runtime::RuntimeStateV1 candidate{};
  const auto advance = runtime::advance_material_decay_v1(
      *registry_value, *catalog, input, interval(), options(),
      {.candidate = &candidate, .candidate_bytes = sizeof(candidate)}, committed);
  expect(advance.status == runtime::RuntimeStatusV1::Ready,
         "tamper fixture commits a pinned receipt first");

  auto mismatched_before = committed;
  mismatched_before.consequence.composition_before_digest ^= UINT64_C(0x1);
  runtime::seal_runtime_state_v1(mismatched_before);
  expect(runtime::validate_runtime_state_v1(*registry_value, *catalog, mismatched_before) !=
             runtime::RuntimeStatusV1::Ready,
         "re-sealed consequence before digest must equal receipt");
  expect_resealed_tamper_rejected(*registry_value, *catalog, mismatched_before, committed,
                                  "before-digest tamper cannot publish a next tick");

  auto suppressed_witness = committed;
  suppressed_witness.consequence.recomputation_required = 0U;
  runtime::seal_runtime_state_v1(suppressed_witness);
  expect(runtime::validate_runtime_state_v1(*registry_value, *catalog, suppressed_witness) ==
             runtime::RuntimeStatusV1::PropertyWitnessInvalid,
         "re-sealed witness cannot suppress a composition consequence");
  expect_resealed_tamper_rejected(*registry_value, *catalog, suppressed_witness, committed,
                                  "suppressed witness cannot publish a next tick");

  auto coherent_energy = committed;
  coherent_energy.population.emitted_energy_nev += 1U;
  decay::seal_population(coherent_energy.population);
  coherent_energy.energy.emitted_energy_nev = coherent_energy.population.emitted_energy_nev;
  runtime::seal_runtime_state_v1(coherent_energy);
  expect(runtime::validate_runtime_state_v1(*registry_value, *catalog, coherent_energy) !=
             runtime::RuntimeStatusV1::Ready,
         "re-sealed energy ledger must match receipt endpoint and delta");
  expect_resealed_tamper_rejected(*registry_value, *catalog, coherent_energy, committed,
                                  "coherently increased energy cannot publish a next tick");
}

void test_fail_closed_authority_tamper_and_cancellation() {
  const auto registry_value = make_registry();
  const auto catalog = make_catalog();
  const auto input = make_state(*registry_value, *catalog);
  auto output = input;
  runtime::RuntimeStateV1 candidate{};
  auto production = options();
  production.mode = runtime::RuntimeModeV1::Production;
  const auto production_result = runtime::advance_material_decay_v1(
      *registry_value, *catalog, input, interval(), production,
      {.candidate = &candidate, .candidate_bytes = sizeof(candidate)}, output);
  expect(production_result.status == runtime::RuntimeStatusV1::TrustedDataPackAdmissionRequired &&
             same_state(output, input),
         "caller cannot mint production data-pack authority");

  auto forged = input;
  forged.identity.registry_digest += 1U;
  runtime::seal_runtime_state_v1(forged);
  expect(runtime::validate_runtime_state_v1(*registry_value, *catalog, forged) ==
             runtime::RuntimeStatusV1::IdentityPinMismatch,
         "forged registry pin is rejected");

  auto stable_registry = std::make_unique<registry::MatterRegistryV1>(*registry_value);
  stable_registry->isotopes[0].stable = 1U;
  registry::seal_registry_v1(*stable_registry);
  auto unknown = make_state(*stable_registry, *catalog);
  auto unknown_catalog = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  unknown_catalog->records[0].stability = decay::IsotopeStabilityStatusV1::Unknown;
  unknown_catalog->records[0].decay_mode_count = 0U;
  unknown_catalog->records[0].modes = {};
  unknown_catalog->records[0].half_life = {};
  unknown_catalog->records[0].half_life_uncertainty = {};
  unknown_catalog->records[0].lifetime = {};
  unknown_catalog->records[0].lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Unknown;
  unknown_catalog->records[0].lifetime.source_kind = decay::LifetimeSourceKindV1::Unknown;
  unknown_catalog->records[0].state_key.excitation_kind = decay::NuclearExcitationKindV1::Unknown;
  unknown_catalog->records[0].state_key.evidence = decay::NuclearEvidenceStatusV1::Unknown;
  decay::seal_isotope(unknown_catalog->records[0]);
  decay::seal_catalog(*unknown_catalog);
  unknown.catalog_digest = unknown_catalog->canonical_digest;
  unknown.population.catalog_digest = unknown_catalog->canonical_digest;
  decay::seal_population(unknown.population);
  runtime::seal_runtime_state_v1(unknown);
  const auto unknown_status = runtime::validate_runtime_state_v1(*stable_registry, *unknown_catalog, unknown);
  expect(unknown_status ==
             runtime::RuntimeStatusV1::IsotopeBindingInvalid,
         "unknown is not silently treated as registry-stable");

  std::atomic_bool cancelled{true};
  auto cancelled_options = options();
  cancelled_options.decay_options.cancellation = &cancelled;
  const auto before = output;
  const auto cancellation = runtime::advance_material_decay_v1(
      *registry_value, *catalog, input, interval(), cancelled_options,
      {.candidate = &candidate, .candidate_bytes = sizeof(candidate)}, output);
  expect(cancellation.status == runtime::RuntimeStatusV1::Cancelled &&
             same_state(output, before),
         "cancellation has copy-commit atomicity");
  const auto scratch_alias = runtime::advance_material_decay_v1(
      *registry_value, *catalog, input, interval(), options(),
      {.candidate = &output, .candidate_bytes = sizeof(output)}, output);
  expect(scratch_alias.status == runtime::RuntimeStatusV1::ScratchInvalid,
         "output cannot be used as caller scratch");
}

}  // namespace

int main() {
  test_proposal_binding_and_replay();
  test_resealed_witness_and_ledger_tampering_reject_atomically();
  test_fail_closed_authority_tamper_and_cancellation();
  return 0;
}
