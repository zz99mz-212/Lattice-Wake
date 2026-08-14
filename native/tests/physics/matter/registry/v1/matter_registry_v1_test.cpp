#include "physics/matter/registry/v1/matter_registry_v1.hpp"

#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <type_traits>

namespace matter = latticewake::physics::matter::registry::v1;

namespace {

void expect(bool condition, const char *message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

matter::DigestV1 digest(std::uint64_t seed) {
  matter::DigestV1 result{};
  for (std::size_t index = 0; index < result.bytes.size(); ++index)
    result.bytes[index] = static_cast<std::uint8_t>(
        (seed + static_cast<std::uint64_t>(index)) & UINT64_C(0xff));
  return result;
}

matter::RationalV1 rational(std::int64_t numerator,
                            std::uint64_t denominator = 1U) {
  return {.numerator = numerator, .denominator = denominator};
}

std::array<std::int8_t, 7> dimensions(matter::QuantityKindV1 quantity) {
  std::array<std::int8_t, 7> result{};
  switch (quantity) {
    case matter::QuantityKindV1::Mass:
      result[1] = 1;
      break;
    case matter::QuantityKindV1::Energy:
      result = {2, 1, -2, 0, 0, 0, 0};
      break;
    case matter::QuantityKindV1::Temperature:
      result[3] = 1;
      break;
    case matter::QuantityKindV1::Length:
      result[0] = 1;
      break;
    case matter::QuantityKindV1::Pressure:
      result = {-1, 1, -2, 0, 0, 0, 0};
      break;
    case matter::QuantityKindV1::Charge:
      result[5] = 1;
      break;
    default:
      break;
  }
  return result;
}

matter::UnitDefinitionV1 unit(std::uint32_t id,
                              matter::QuantityKindV1 quantity) {
  matter::UnitDefinitionV1 result{};
  result.unit_id = id;
  result.version = 1;
  result.review_receipt_id = 10U + id;
  result.scale_numerator = 1;
  result.scale_denominator = 1;
  result.quantity = quantity;
  result.dimensions = dimensions(quantity);
  result.source_digest = digest(100U + id);
  return result;
}

matter::PropertyReferenceV1 property(std::uint64_t id,
                                     matter::PropertyKindV1 kind,
                                     matter::QuantityKindV1 value_quantity,
                                     std::uint32_t value_unit_id) {
  matter::PropertyReferenceV1 result{};
  result.property_id = id;
  result.version = 1;
  result.kind = kind;
  result.value_quantity = value_quantity;
  result.range_count = 1;
  result.value_unit_id = value_unit_id;
  result.model_id = 9000U + id;
  result.review_receipt_id = 10000U + id;
  result.source_digest = digest(20000U + id);
  result.uncertainty.absolute = rational(1, 100);
  result.uncertainty.confidence_per_mille = 950;
  result.ranges[0].condition = matter::ConditionKindV1::Temperature;
  result.ranges[0].lower_inclusive = 1;
  result.ranges[0].upper_inclusive = 1;
  result.ranges[0].unit_id = 3;
  result.ranges[0].lower = rational(0);
  result.ranges[0].upper = rational(1000);
  return result;
}

void fill_reference_properties(
    std::array<matter::PropertyReferenceV1,
               matter::kMaximumPropertyReferencesV1> &properties,
    std::uint16_t &count, std::uint64_t seed) {
  constexpr std::array<matter::PropertyKindV1, 6> kinds = {
      matter::PropertyKindV1::Electronic, matter::PropertyKindV1::Spectral,
      matter::PropertyKindV1::Thermal, matter::PropertyKindV1::Mechanical,
      matter::PropertyKindV1::Nuclear,
      matter::PropertyKindV1::Electromagnetic};
  constexpr std::array<matter::QuantityKindV1, 6> quantities = {
      matter::QuantityKindV1::Energy, matter::QuantityKindV1::Length,
      matter::QuantityKindV1::Temperature, matter::QuantityKindV1::Pressure,
      matter::QuantityKindV1::Energy, matter::QuantityKindV1::Charge};
  constexpr std::array<std::uint32_t, 6> unit_ids = {2, 4, 3, 5, 2, 6};
  count = static_cast<std::uint16_t>(kinds.size());
  for (std::size_t index = 0; index < kinds.size(); ++index)
    properties[index] =
        property(seed + index, kinds[index], quantities[index], unit_ids[index]);
}

matter::ElementRecordV1 element(std::uint16_t atomic_number,
                                bool with_properties) {
  matter::ElementRecordV1 result{};
  result.atomic_number = atomic_number;
  result.revision = 1;
  result.review_receipt_id = 30000U + atomic_number;
  result.atomic_weight_unit_id = 1;
  result.standard_atomic_weight = rational(atomic_number);
  result.atomic_weight_uncertainty.absolute = rational(1, 100);
  result.atomic_weight_uncertainty.confidence_per_mille = 900;
  result.source_digest = digest(40000U + atomic_number);
  if (with_properties)
    fill_reference_properties(result.properties, result.property_count,
                              50000U + atomic_number * 10U);
  return result;
}

matter::IsotopeRecordV1 isotope(std::uint64_t id, std::uint16_t atomic_number,
                                std::uint16_t mass_number) {
  matter::IsotopeRecordV1 result{};
  result.isotope_id = id;
  result.atomic_number = atomic_number;
  result.mass_number = mass_number;
  result.revision = 1;
  result.review_receipt_id = 60000U + id;
  result.mass_unit_id = 1;
  result.abundance_context = matter::IsotopeAbundanceContextV1::Terrestrial;
  result.stable = 1;
  result.mass = rational(mass_number);
  result.mass_uncertainty.absolute = rational(1, 1000);
  result.mass_uncertainty.confidence_per_mille = 900;
  result.abundance = rational(1, 2);
  result.source_digest = digest(70000U + id);
  fill_reference_properties(result.properties, result.property_count,
                            71000U + id * 10U);
  return result;
}

matter::PhaseRecordV1 phase(std::uint64_t id) {
  matter::PhaseRecordV1 result{};
  result.phase_id = id;
  result.kind = matter::PhaseKindV1::Solid;
  result.condition_count = 1;
  result.review_receipt_id = 80000U + id;
  result.source_digest = digest(81000U + id);
  result.conditions[0].condition = matter::ConditionKindV1::Temperature;
  result.conditions[0].lower_inclusive = 1;
  result.conditions[0].upper_inclusive = 1;
  result.conditions[0].unit_id = 3;
  result.conditions[0].lower = rational(0);
  result.conditions[0].upper = rational(1000);
  return result;
}

matter::CompositionEntryV1 composition(matter::CompositionKindV1 kind,
                                       std::uint16_t atomic_number,
                                       std::uint16_t isotope_mass_number,
                                       std::uint64_t species_id,
                                       std::int64_t numerator,
                                       std::uint64_t denominator = 1U) {
  matter::CompositionEntryV1 result{};
  result.kind = kind;
  result.atomic_number = atomic_number;
  result.isotope_mass_number = isotope_mass_number;
  result.species_id = species_id;
  result.stoichiometric_amount = rational(numerator, denominator);
  return result;
}

matter::MaterialRecordV1 material(
    std::uint64_t id, matter::MaterialKindV1 kind,
    std::initializer_list<matter::CompositionEntryV1> components) {
  matter::MaterialRecordV1 result{};
  result.material_id = id;
  result.kind = kind;
  result.composition_count = static_cast<std::uint16_t>(components.size());
  result.phase_count = 1;
  result.review_receipt_id = 82000U + id;
  result.source_digest = digest(83000U + id);
  result.phases[0] = phase(id + 1000U);
  std::size_t index = 0;
  for (const auto &component : components) result.composition[index++] = component;
  return result;
}

void make_registry(matter::MatterRegistryV1 &result) {
  result = {};
  result.registry_id = 1;
  result.generation = 1;
  result.dataset_scope = matter::DatasetScopeV1::PinnedSubset;
  result.established_element_count = 2;
  result.reviewed_date_yyyymmdd = 20260814;
  result.dataset_source_digest = digest(1);
  result.unit_count = 6;
  result.units[0] = unit(1, matter::QuantityKindV1::Mass);
  result.units[1] = unit(2, matter::QuantityKindV1::Energy);
  result.units[2] = unit(3, matter::QuantityKindV1::Temperature);
  result.units[3] = unit(4, matter::QuantityKindV1::Length);
  result.units[4] = unit(5, matter::QuantityKindV1::Pressure);
  result.units[5] = unit(6, matter::QuantityKindV1::Charge);
  result.element_count = 2;
  result.elements[0] = element(1, true);
  result.elements[1] = element(8, false);
  result.isotope_count = 2;
  result.isotopes[0] = isotope(1001, 1, 1);
  result.isotopes[1] = isotope(1008, 8, 16);
  result.ion_count = 1;
  result.ions[0].ion_id = 2001;
  result.ions[0].atomic_number = 1;
  result.ions[0].charge_e = 1;
  result.ions[0].electron_count = 0;
  result.ions[0].revision = 1;
  result.ions[0].review_receipt_id = 90001;
  result.ions[0].source_digest = digest(90002);
  fill_reference_properties(result.ions[0].properties, result.ions[0].property_count,
                            91000);
  result.law_extension_count = 1;
  result.law_extensions[0].extension_id = 77;
  result.law_extensions[0].version = 1;
  result.law_extensions[0].law_head = 78;
  result.law_extensions[0].conservation_policy =
      matter::ConservationPolicyV1::StrictAtomicAndCharge;
  result.law_extensions[0].preserves_element_identity = 1;
  result.law_extensions[0].preserves_charge = 1;
  result.law_extensions[0].review_receipt_id = 94000;
  result.law_extensions[0].source_digest = digest(94001);
  result.material_count = 3;
  result.materials[0] = material(
      100, matter::MaterialKindV1::Elemental,
      {composition(matter::CompositionKindV1::Element, 1, 0, 1, 1)});
  result.materials[1] = material(
      101, matter::MaterialKindV1::Elemental,
      {composition(matter::CompositionKindV1::Element, 8, 0, 8, 1)});
  result.materials[2] = material(
      102, matter::MaterialKindV1::Compound,
      {composition(matter::CompositionKindV1::Element, 1, 0, 1, 2),
       composition(matter::CompositionKindV1::Element, 8, 0, 8, 1)});
  result.transformation_count = 1;
  auto &transformation = result.transformations[0];
  transformation.transformation_id = 300;
  transformation.version = 1;
  transformation.kind = matter::ReactionKindV1::Chemical;
  transformation.reactant_count = 2;
  transformation.product_count = 1;
  transformation.reactants[0] = {100, rational(2)};
  transformation.reactants[1] = {101, rational(1)};
  transformation.products[0] = {102, rational(1)};
  transformation.review_receipt_id = 93000;
  transformation.source_digest = digest(93001);
  matter::seal_registry_v1(result);
}

void test_valid_records_and_property_references() {
  static matter::MatterRegistryV1 registry{};
  make_registry(registry);
  expect(matter::validate_registry_structure_v1(registry) ==
             matter::MatterRegistryStatusV1::ProposalOnly,
         "pinned subset remains a structurally valid, non-authoritative proposal");
  expect(registry.elements[0].property_count >= 5U,
         "fixture exercises electronic/spectral/thermal/mechanical/nuclear references");
  expect(matter::canonical_registry_size_v1(registry) == registry.canonical_size &&
             matter::canonical_registry_digest_v1(registry) == registry.canonical_digest,
         "canonical size and digest are sealed over active records only");
}

void test_all_established_identity_coverage_without_dataset() {
  static matter::MatterRegistryV1 registry{};
  registry = {};
  registry.registry_id = 2;
  registry.generation = 2;
  registry.dataset_scope = matter::DatasetScopeV1::AllEstablished;
  registry.established_element_count =
      matter::kMaximumEstablishedElementIdentitiesV1;
  registry.reviewed_date_yyyymmdd = 20260814;
  registry.dataset_source_digest = digest(2);
  registry.unit_count = 2;
  registry.units[0] = unit(1, matter::QuantityKindV1::Mass);
  registry.units[1] = unit(3, matter::QuantityKindV1::Temperature);
  registry.element_count = matter::kMaximumEstablishedElementIdentitiesV1;
  for (std::uint16_t atomic_number = 1;
       atomic_number <= matter::kMaximumEstablishedElementIdentitiesV1;
       ++atomic_number)
    registry.elements[atomic_number - 1U] = element(atomic_number, false);
  registry.material_count = 1;
  registry.materials[0] = material(
      400, matter::MaterialKindV1::Elemental,
      {composition(matter::CompositionKindV1::Element, 1, 0, 1, 1)});
  matter::seal_registry_v1(registry);
  expect(matter::validate_registry_structure_v1(registry) ==
             matter::MatterRegistryStatusV1::ProposalOnly,
         "all established identities form a proposal only when caller supplies every record");
  static matter::MatterRegistryV1 incomplete{};
  incomplete = registry;
  incomplete.element_count = 117;
  matter::seal_registry_v1(incomplete);
  expect(matter::validate_registry_structure_v1(incomplete) ==
             matter::MatterRegistryStatusV1::IncompleteEstablishedDataset,
         "all-established scope rejects missing caller-supplied identity");
}

void test_negative_controls_and_transaction() {
  static matter::MatterRegistryV1 registry{};
  make_registry(registry);
  static matter::MatterRegistryV1 bad{};
  bad = registry;
  bad.materials[2].composition[1].stoichiometric_amount = rational(2);
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::ConservationViolation,
         "reaction stoichiometry mismatch rejects");

  bad = registry;
  bad.materials[2].composition[0] =
      composition(matter::CompositionKindV1::Element, 8, 0, 8, 1);
  bad.materials[2].composition[1] =
      composition(matter::CompositionKindV1::Ion, 1, 0, 2001, 2);
  bad.materials[2].declared_charge_e = rational(1);
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::ChargeViolation,
         "composition charge mismatch rejects");

  bad = registry;
  bad.elements[0].source_digest = {};
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::InvalidElement,
         "missing reviewed source digest rejects");

  bad = registry;
  bad.materials[1].composition[0].stoichiometric_amount = rational(1, 2);
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::StoichiometryViolation,
         "elemental material rejects fractional stoichiometry");

  static matter::MatterRegistryV1 output{};
  output = {};
  const auto sentinel = output.canonical_digest;
  struct Cancellation final {
    unsigned calls = 0;
  } cancellation_state;
  const matter::CancellationTokenV1 cancellation{
      [](void *context) noexcept {
        auto &state = *static_cast<Cancellation *>(context);
        ++state.calls;
        return state.calls >= 2U;
      },
      &cancellation_state};
  expect(matter::admit_registry_v1(registry, cancellation, output) ==
             matter::MatterRegistryStatusV1::Cancelled &&
             output.canonical_digest == sentinel,
         "cancellation leaves copy-commit output unchanged");
  expect(matter::admit_registry_v1(registry, {}, output) ==
             matter::MatterRegistryStatusV1::ProvenanceUnverified &&
             output.canonical_digest == sentinel,
         "proposal cannot self-promote and leaves output unchanged");
}

void test_unit_semantics_reserved_matrix_and_provenance_binding() {
  static matter::MatterRegistryV1 registry{};
  static matter::MatterRegistryV1 bad{};
  make_registry(registry);

  bad = registry;
  bad.units[0].quantity = matter::QuantityKindV1::Dimensionless;
  bad.units[0].dimensions = {};
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::InvalidElement,
         "dimensionless unit cannot satisfy element or isotope mass");

  bad = registry;
  bad.units[0].dimensions = {};
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::InvalidUnit,
         "mass label with dimensionless exponent vector rejects");

  bad = registry;
  bad.elements[0].properties[0].value_quantity =
      matter::QuantityKindV1::Temperature;
  bad.elements[0].properties[0].value_unit_id = 3;
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::InvalidPropertyReference,
         "electronic property cannot silently use a temperature quantity");

  bad = registry;
  bad.elements[0].properties[0].ranges[0].unit_id = 1;
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::InvalidPropertyReference,
         "temperature applicability range cannot use a mass unit");

  struct ReservedCase final {
    const char *name;
    void (*mutate)(matter::MatterRegistryV1 &) noexcept;
  };
  const std::array<ReservedCase, 24> cases = {{
      {"registry reserved0", [](auto &value) noexcept { value.reserved0 = 1; }},
      {"registry reserved1", [](auto &value) noexcept { value.reserved1 = 1; }},
      {"registry reserved2", [](auto &value) noexcept { value.reserved2[0] = 1; }},
      {"unit reserved0", [](auto &value) noexcept { value.units[0].reserved0[0] = 1; }},
      {"unit reserved1", [](auto &value) noexcept { value.units[0].reserved1[0] = 1; }},
      {"range reserved0", [](auto &value) noexcept {
         value.elements[0].properties[0].ranges[0].reserved0 = 1;
       }},
      {"property reserved1", [](auto &value) noexcept {
         value.elements[0].properties[0].reserved1[0] = 1;
       }},
      {"uncertainty reserved0", [](auto &value) noexcept {
         value.elements[0].properties[0].uncertainty.reserved0 = 1;
       }},
      {"element reserved0", [](auto &value) noexcept { value.elements[0].reserved0 = 1; }},
      {"element reserved1", [](auto &value) noexcept { value.elements[0].reserved1 = 1; }},
      {"element reserved2", [](auto &value) noexcept { value.elements[0].reserved2[0] = 1; }},
      {"isotope reserved", [](auto &value) noexcept { value.isotopes[0].reserved[0] = 1; }},
      {"ion reserved0", [](auto &value) noexcept { value.ions[0].reserved0 = 1; }},
      {"ion reserved1", [](auto &value) noexcept { value.ions[0].reserved1[0] = 1; }},
      {"extension reserved0", [](auto &value) noexcept {
         value.law_extensions[0].reserved0 = 1;
       }},
      {"extension reserved1", [](auto &value) noexcept {
         value.law_extensions[0].reserved1[0] = 1;
       }},
      {"composition reserved0", [](auto &value) noexcept {
         value.materials[0].composition[0].reserved0 = 1;
       }},
      {"composition reserved1", [](auto &value) noexcept {
         value.materials[0].composition[0].reserved1 = 1;
       }},
      {"phase reserved0", [](auto &value) noexcept { value.materials[0].phases[0].reserved0 = 1; }},
      {"phase reserved1", [](auto &value) noexcept {
         value.materials[0].phases[0].reserved1[0] = 1;
       }},
      {"material reserved0", [](auto &value) noexcept { value.materials[0].reserved0 = 1; }},
      {"material reserved1", [](auto &value) noexcept { value.materials[0].reserved1[0] = 1; }},
      {"transformation reserved0", [](auto &value) noexcept {
         value.transformations[0].reserved0 = 1;
       }},
      {"transformation reserved1", [](auto &value) noexcept {
         value.transformations[0].reserved1[0] = 1;
       }},
  }};
  for (const auto &entry : cases) {
    bad = registry;
    entry.mutate(bad);
    matter::seal_registry_v1(bad);
    if (matter::validate_registry_structure_v1(bad) ==
        matter::MatterRegistryStatusV1::ProposalOnly) {
      std::cerr << "FAILED: active " << entry.name << " was accepted\n";
      std::exit(1);
    }
  }

  bad = registry;
  const auto first_property = bad.elements[0].properties[0];
  bad.elements[0].properties[0] = bad.elements[0].properties[1];
  bad.elements[0].properties[1] = first_property;
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::DuplicateOrUnsorted,
         "property permutation rejects unless ordered by kind then property id");

  bad = registry;
  bad.elements[0].properties[1].property_id =
      bad.elements[0].properties[0].property_id;
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::DuplicateOrUnsorted,
         "duplicate property id rejects even when property kinds differ");

  bad = registry;
  bad.elements[0].properties[1] = property(
      bad.elements[0].properties[0].property_id + 1U,
      matter::PropertyKindV1::Electronic, matter::QuantityKindV1::Energy, 2);
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::ProposalOnly,
         "same-kind properties admit in ascending property-id order");
  const auto ordered_first = bad.elements[0].properties[0];
  bad.elements[0].properties[0] = bad.elements[0].properties[1];
  bad.elements[0].properties[1] = ordered_first;
  matter::seal_registry_v1(bad);
  expect(matter::validate_registry_structure_v1(bad) ==
             matter::MatterRegistryStatusV1::DuplicateOrUnsorted,
         "same-kind property-id permutation rejects");

  using AdmissionSignature = matter::MatterRegistryStatusV1 (*)(
      const matter::MatterRegistryV1 &, matter::CancellationTokenV1,
      matter::MatterRegistryV1 &) noexcept;
  static_assert(std::is_same_v<decltype(&matter::admit_registry_v1),
                               AdmissionSignature>);
  static_assert(sizeof(matter::DigestV1) == 32U);
  const auto accept_all = [](const matter::MatterRegistryV1 &) noexcept {
    return true;
  };
  static_assert(!std::is_invocable_v<AdmissionSignature,
                                     const matter::MatterRegistryV1 &,
                                     decltype(accept_all),
                                     matter::CancellationTokenV1,
                                     matter::MatterRegistryV1 &>);

  matter::VerifiedRegistryReceiptV1 untrusted_receipt{};
  untrusted_receipt.registry_bytes_sha256 = digest(97000);
  untrusted_receipt.dataset_source_sha256 = registry.dataset_source_digest;
  untrusted_receipt.source_manifest_sha256 = digest(97001);
  untrusted_receipt.issuer_id = 1;
  untrusted_receipt.issuer_generation = 1;
  untrusted_receipt.trust_root_sha256 = digest(97002);
  untrusted_receipt.receipt_sha256 = digest(97003);
  (void)untrusted_receipt;
  static matter::MatterRegistryV1 output{};
  output = {};
  expect(accept_all(registry) &&
             matter::admit_registry_v1(registry, {}, output) ==
                 matter::MatterRegistryStatusV1::ProvenanceUnverified &&
             output.canonical_digest == 0U,
         "arbitrary accept-all callback and self-authored SHA-256 receipt have no admission path");

  static_assert(sizeof(matter::MatterRegistryV1) <=
                matter::kMaximumRegistryRetainedBytesV1);
  expect(sizeof(matter::MatterRegistryV1) <=
             matter::kMaximumRegistryRetainedBytesV1,
         "caller-owned resident registry remains inside explicit two MiB budget");
}

void test_isotope_ions_and_explicit_fictional_law_extension() {
  static matter::MatterRegistryV1 registry{};
  make_registry(registry);
  registry.ions[0].isotope_mass_number = 1;
  registry.material_count = 4;
  registry.materials[3] = material(
      103, matter::MaterialKindV1::Engineered,
      {composition(matter::CompositionKindV1::Isotope, 1, 1, 1001, 1)});
  registry.materials[3].fictional = 1;
  registry.materials[3].law_extension_id = 77;
  matter::seal_registry_v1(registry);
  expect(matter::validate_registry_structure_v1(registry) ==
             matter::MatterRegistryStatusV1::ProposalOnly,
         "isotope-linked ion and fictional material form a valid proposal with explicit extension");

  registry.materials[3].law_extension_id = 0;
  matter::seal_registry_v1(registry);
  expect(matter::validate_registry_structure_v1(registry) ==
             matter::MatterRegistryStatusV1::UnknownLawExtension,
         "fictional material without an explicit law extension rejects");
}

} // namespace

int main() {
  test_valid_records_and_property_references();
  test_all_established_identity_coverage_without_dataset();
  test_negative_controls_and_transaction();
  test_unit_semantics_reserved_matrix_and_provenance_binding();
  test_isotope_ions_and_explicit_fictional_law_extension();
  std::cout << "matter_registry_v1_test: PASS retained_bytes="
            << matter::kMatterRegistryRetainedBytesV1
            << " scratch_budget_bytes="
            << matter::kMaximumValidationScratchBytesV1 << '\n';
  return 0;
}
