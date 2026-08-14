#include "physics/matter/registry/v1/matter_registry_v1.hpp"

#include <limits>

namespace latticewake::physics::matter::registry::v1 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct Encoder final {
  std::uint64_t hash = kFnvOffset;
  std::uint32_t size = 0;

  void byte(std::uint8_t value) noexcept {
    hash ^= value;
    hash *= kFnvPrime;
    ++size;
  }
  void u16(std::uint16_t value) noexcept {
    byte(static_cast<std::uint8_t>(value));
    byte(static_cast<std::uint8_t>(value >> 8U));
  }
  void i16(std::int16_t value) noexcept { u16(static_cast<std::uint16_t>(value)); }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void i8(std::int8_t value) noexcept { byte(static_cast<std::uint8_t>(value)); }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void i64(std::int64_t value) noexcept { u64(static_cast<std::uint64_t>(value)); }
};

constexpr std::size_t kMaximumLedgerEntriesV1 =
    kMaximumReactionTermsV1 * kMaximumCompositionEntriesV1;

bool is_zero(const DigestV1 &value) noexcept {
  for (const auto byte : value.bytes)
    if (byte != 0U) return false;
  return true;
}

void encode_digest(Encoder &encoder, const DigestV1 &value) noexcept {
  for (const auto byte : value.bytes) encoder.byte(byte);
}

void encode_rational(Encoder &encoder, const RationalV1 &value) noexcept {
  encoder.i64(value.numerator);
  encoder.u64(value.denominator);
}

void encode_uncertainty(Encoder &encoder, const UncertaintyV1 &value) noexcept {
  encode_rational(encoder, value.absolute);
  encoder.u16(value.confidence_per_mille);
}

void encode_range(Encoder &encoder, const ApplicabilityRangeV1 &value) noexcept {
  encoder.byte(static_cast<std::uint8_t>(value.condition));
  encoder.byte(value.lower_inclusive);
  encoder.byte(value.upper_inclusive);
  encoder.u32(value.unit_id);
  encode_rational(encoder, value.lower);
  encode_rational(encoder, value.upper);
}

void encode_property(Encoder &encoder, const PropertyReferenceV1 &value) noexcept {
  encoder.u64(value.property_id);
  encoder.u32(value.version);
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.byte(static_cast<std::uint8_t>(value.value_quantity));
  encoder.u16(value.range_count);
  encoder.u32(value.value_unit_id);
  encoder.u64(value.model_id);
  encoder.u64(value.review_receipt_id);
  encode_digest(encoder, value.source_digest);
  encode_uncertainty(encoder, value.uncertainty);
  for (std::size_t i = 0; i < value.range_count; ++i)
    encode_range(encoder, value.ranges[i]);
}

void encode_unit(Encoder &encoder, const UnitDefinitionV1 &value) noexcept {
  encoder.u32(value.unit_id);
  encoder.u32(value.version);
  encoder.u64(value.review_receipt_id);
  encoder.u64(value.scale_numerator);
  encoder.u64(value.scale_denominator);
  encoder.byte(static_cast<std::uint8_t>(value.quantity));
  for (const auto dimension : value.dimensions) encoder.i8(dimension);
  encode_digest(encoder, value.source_digest);
}

void encode_element(Encoder &encoder, const ElementRecordV1 &value) noexcept {
  encoder.u16(value.atomic_number);
  encoder.u32(value.revision);
  encoder.u64(value.review_receipt_id);
  encoder.u32(value.atomic_weight_unit_id);
  encoder.u16(value.property_count);
  encoder.byte(value.fictional);
  encode_rational(encoder, value.standard_atomic_weight);
  encode_uncertainty(encoder, value.atomic_weight_uncertainty);
  encode_digest(encoder, value.source_digest);
  for (std::size_t i = 0; i < value.property_count; ++i)
    encode_property(encoder, value.properties[i]);
}

void encode_isotope(Encoder &encoder, const IsotopeRecordV1 &value) noexcept {
  encoder.u64(value.isotope_id);
  encoder.u16(value.atomic_number);
  encoder.u16(value.mass_number);
  encoder.u32(value.revision);
  encoder.u64(value.review_receipt_id);
  encoder.u32(value.mass_unit_id);
  encoder.u16(value.property_count);
  encoder.byte(static_cast<std::uint8_t>(value.abundance_context));
  encoder.byte(value.stable);
  encode_rational(encoder, value.mass);
  encode_uncertainty(encoder, value.mass_uncertainty);
  encode_rational(encoder, value.abundance);
  encode_digest(encoder, value.source_digest);
  for (std::size_t i = 0; i < value.property_count; ++i)
    encode_property(encoder, value.properties[i]);
}

void encode_ion(Encoder &encoder, const IonRecordV1 &value) noexcept {
  encoder.u64(value.ion_id);
  encoder.u16(value.atomic_number);
  encoder.u16(value.isotope_mass_number);
  encoder.i16(value.charge_e);
  encoder.u16(value.electron_count);
  encoder.u32(value.revision);
  encoder.u64(value.review_receipt_id);
  encoder.u16(value.property_count);
  encode_digest(encoder, value.source_digest);
  for (std::size_t i = 0; i < value.property_count; ++i)
    encode_property(encoder, value.properties[i]);
}

void encode_extension(Encoder &encoder, const LawExtensionV1 &value) noexcept {
  encoder.u64(value.extension_id);
  encoder.u32(value.version);
  encoder.u64(value.law_head);
  encoder.byte(static_cast<std::uint8_t>(value.conservation_policy));
  encoder.byte(value.preserves_element_identity);
  encoder.byte(value.preserves_charge);
  encoder.u64(value.review_receipt_id);
  encode_digest(encoder, value.source_digest);
}

void encode_component(Encoder &encoder, const CompositionEntryV1 &value) noexcept {
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.u16(value.atomic_number);
  encoder.u16(value.isotope_mass_number);
  encoder.u64(value.species_id);
  encode_rational(encoder, value.stoichiometric_amount);
}

void encode_phase(Encoder &encoder, const PhaseRecordV1 &value) noexcept {
  encoder.u64(value.phase_id);
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.u16(value.condition_count);
  encoder.u16(value.property_count);
  encoder.u64(value.review_receipt_id);
  encode_digest(encoder, value.source_digest);
  for (std::size_t i = 0; i < value.condition_count; ++i)
    encode_range(encoder, value.conditions[i]);
  for (std::size_t i = 0; i < value.property_count; ++i)
    encode_property(encoder, value.properties[i]);
}

void encode_material(Encoder &encoder, const MaterialRecordV1 &value) noexcept {
  encoder.u64(value.material_id);
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.byte(value.fictional);
  encoder.u16(value.composition_count);
  encoder.u16(value.phase_count);
  encoder.u16(value.property_count);
  encoder.u64(value.law_extension_id);
  encoder.u64(value.review_receipt_id);
  encode_rational(encoder, value.declared_charge_e);
  encode_digest(encoder, value.source_digest);
  for (std::size_t i = 0; i < value.composition_count; ++i)
    encode_component(encoder, value.composition[i]);
  for (std::size_t i = 0; i < value.phase_count; ++i)
    encode_phase(encoder, value.phases[i]);
  for (std::size_t i = 0; i < value.property_count; ++i)
    encode_property(encoder, value.properties[i]);
}

void encode_term(Encoder &encoder, const ReactionTermV1 &value) noexcept {
  encoder.u64(value.material_id);
  encode_rational(encoder, value.coefficient);
}

void encode_transformation(Encoder &encoder,
                           const TransformationRecordV1 &value) noexcept {
  encoder.u64(value.transformation_id);
  encoder.u32(value.version);
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.u16(value.reactant_count);
  encoder.u16(value.product_count);
  encoder.u64(value.law_extension_id);
  encoder.u64(value.review_receipt_id);
  encode_digest(encoder, value.source_digest);
  for (std::size_t i = 0; i < value.reactant_count; ++i)
    encode_term(encoder, value.reactants[i]);
  for (std::size_t i = 0; i < value.product_count; ++i)
    encode_term(encoder, value.products[i]);
}

Encoder encode_registry(const MatterRegistryV1 &value) noexcept {
  Encoder encoder{};
  encoder.u32(value.contract_version);
  encoder.u64(value.registry_id);
  encoder.u64(value.generation);
  encoder.byte(static_cast<std::uint8_t>(value.dataset_scope));
  encoder.u16(value.established_element_count);
  encoder.u32(value.reviewed_date_yyyymmdd);
  encode_digest(encoder, value.dataset_source_digest);
  encoder.u16(value.unit_count);
  encoder.u16(value.element_count);
  encoder.u16(value.isotope_count);
  encoder.u16(value.ion_count);
  encoder.u16(value.law_extension_count);
  encoder.u16(value.material_count);
  encoder.u16(value.transformation_count);
  for (std::size_t i = 0; i < value.unit_count; ++i)
    encode_unit(encoder, value.units[i]);
  for (std::size_t i = 0; i < value.element_count; ++i)
    encode_element(encoder, value.elements[i]);
  for (std::size_t i = 0; i < value.isotope_count; ++i)
    encode_isotope(encoder, value.isotopes[i]);
  for (std::size_t i = 0; i < value.ion_count; ++i)
    encode_ion(encoder, value.ions[i]);
  for (std::size_t i = 0; i < value.law_extension_count; ++i)
    encode_extension(encoder, value.law_extensions[i]);
  for (std::size_t i = 0; i < value.material_count; ++i)
    encode_material(encoder, value.materials[i]);
  for (std::size_t i = 0; i < value.transformation_count; ++i)
    encode_transformation(encoder, value.transformations[i]);
  return encoder;
}

bool valid_dataset_scope(DatasetScopeV1 value) noexcept {
  return value == DatasetScopeV1::PinnedSubset ||
         value == DatasetScopeV1::AllEstablished;
}

bool valid_property_kind(PropertyKindV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(PropertyKindV1::Electronic) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(PropertyKindV1::Chemistry);
}

bool valid_condition_kind(ConditionKindV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(ConditionKindV1::Temperature) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(ConditionKindV1::Dimensionless);
}

bool valid_abundance_context(IsotopeAbundanceContextV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(IsotopeAbundanceContextV1::Unspecified) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(IsotopeAbundanceContextV1::Synthetic);
}

bool valid_material_kind(MaterialKindV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(MaterialKindV1::Elemental) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(MaterialKindV1::Engineered);
}

bool valid_phase_kind(PhaseKindV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(PhaseKindV1::Solid) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(PhaseKindV1::Crystalline);
}

bool valid_composition_kind(CompositionKindV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(CompositionKindV1::Element) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(CompositionKindV1::Ion);
}

bool valid_reaction_kind(ReactionKindV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(ReactionKindV1::Chemical) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(ReactionKindV1::FictionalLawBound);
}

bool valid_policy(ConservationPolicyV1 value) noexcept {
  return value == ConservationPolicyV1::StrictAtomicAndCharge ||
         value == ConservationPolicyV1::DeclaredBoundedExtension;
}

std::uint64_t abs_value(std::int64_t value) noexcept {
  if (value >= 0) return static_cast<std::uint64_t>(value);
  return static_cast<std::uint64_t>(-(value + 1)) + 1U;
}

std::uint64_t gcd_value(std::uint64_t left, std::uint64_t right) noexcept {
  while (right != 0U) {
    const auto remainder = left % right;
    left = right;
    right = remainder;
  }
  return left;
}

bool valid_rational(const RationalV1 &value, bool nonnegative,
                    bool positive) noexcept {
  if (value.denominator == 0U ||
      value.denominator > kMaximumRationalDenominatorV1 ||
      value.numerator == std::numeric_limits<std::int64_t>::min() ||
      abs_value(value.numerator) >
          static_cast<std::uint64_t>(kMaximumRationalNumeratorV1))
    return false;
  if (nonnegative && value.numerator < 0) return false;
  if (positive && value.numerator <= 0) return false;
  return gcd_value(abs_value(value.numerator), value.denominator) == 1U;
}

bool rational_equal(const RationalV1 &left, const RationalV1 &right,
                    MatterRegistryStatusV1 &status) noexcept {
  const auto left_abs = abs_value(left.numerator);
  const auto right_abs = abs_value(right.numerator);
  // Rational admission bounds make these products at most 10^18.  Keep the
  // check explicit so a future bound change cannot silently wrap.
  if ((left_abs != 0U && right.denominator >
                              std::numeric_limits<std::uint64_t>::max() /
                                  left_abs) ||
      (right_abs != 0U && left.denominator >
                               std::numeric_limits<std::uint64_t>::max() /
                                   right_abs)) {
    status = MatterRegistryStatusV1::ArithmeticOverflow;
    return false;
  }
  const auto left_product = left_abs * right.denominator;
  const auto right_product = right_abs * left.denominator;
  if ((left.numerator < 0) != (right.numerator < 0)) return false;
  return left_product == right_product;
}

bool rational_add(const RationalV1 &left, const RationalV1 &right,
                  RationalV1 &output) noexcept {
  const auto common = gcd_value(left.denominator, right.denominator);
  const auto left_factor = right.denominator / common;
  const auto right_factor = left.denominator / common;
  const auto left_abs = abs_value(left.numerator);
  const auto right_abs = abs_value(right.numerator);
  if ((left_abs != 0U && left_factor >
                             static_cast<std::uint64_t>(
                                 std::numeric_limits<std::int64_t>::max()) /
                                 left_abs) ||
      (right_abs != 0U && right_factor >
                              static_cast<std::uint64_t>(
                                  std::numeric_limits<std::int64_t>::max()) /
                                  right_abs) ||
      left.denominator > std::numeric_limits<std::uint64_t>::max() /
                              right_factor)
    return false;
  const auto left_term = left.numerator * static_cast<std::int64_t>(left_factor);
  const auto right_term =
      right.numerator * static_cast<std::int64_t>(right_factor);
  if ((right_term > 0 && left_term > std::numeric_limits<std::int64_t>::max() - right_term) ||
      (right_term < 0 && left_term < std::numeric_limits<std::int64_t>::min() - right_term))
    return false;
  output.numerator = left_term + right_term;
  output.denominator = left.denominator * right_factor;
  const auto divisor = gcd_value(abs_value(output.numerator), output.denominator);
  output.numerator /= static_cast<std::int64_t>(divisor);
  output.denominator /= divisor;
  return abs_value(output.numerator) <=
             static_cast<std::uint64_t>(kMaximumRationalNumeratorV1) &&
         output.denominator <= kMaximumRationalDenominatorV1;
}

bool rational_multiply(const RationalV1 &left, const RationalV1 &right,
                       RationalV1 &output) noexcept {
  const auto left_abs = abs_value(left.numerator);
  const auto right_abs = abs_value(right.numerator);
  if (left_abs != 0U && right_abs >
                             static_cast<std::uint64_t>(
                                 std::numeric_limits<std::int64_t>::max()) /
                                 left_abs)
    return false;
  if (left.denominator > std::numeric_limits<std::uint64_t>::max() /
                              right.denominator)
    return false;
  const auto product = left_abs * right_abs;
  output.numerator = ((left.numerator < 0) != (right.numerator < 0))
                         ? -static_cast<std::int64_t>(product)
                         : static_cast<std::int64_t>(product);
  output.denominator = left.denominator * right.denominator;
  const auto divisor = gcd_value(abs_value(output.numerator), output.denominator);
  output.numerator /= static_cast<std::int64_t>(divisor);
  output.denominator /= divisor;
  return abs_value(output.numerator) <=
             static_cast<std::uint64_t>(kMaximumRationalNumeratorV1) &&
         output.denominator <= kMaximumRationalDenominatorV1;
}

bool rational_multiply_integer(const RationalV1 &value, std::int16_t integer,
                               RationalV1 &output) noexcept {
  RationalV1 factor{static_cast<std::int64_t>(integer), 1U};
  return rational_multiply(value, factor, output);
}

bool valid_date(std::uint32_t date) noexcept {
  const auto year = date / 10000U;
  const auto month = (date / 100U) % 100U;
  const auto day = date % 100U;
  if (year < 1900U || month == 0U || month > 12U || day == 0U || day > 31U)
    return false;
  const std::array<std::uint8_t, 12> month_days =
      {31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U};
  auto maximum = month_days[month - 1U];
  if (month == 2U && ((year % 4U == 0U && year % 100U != 0U) || year % 400U == 0U))
    maximum = 29U;
  return day <= maximum;
}

bool cancelled(CancellationTokenV1 cancellation) noexcept {
  return cancellation.poll != nullptr && cancellation.poll(cancellation.context);
}

const UnitDefinitionV1 *find_unit(const MatterRegistryV1 &registry,
                                  std::uint32_t id) noexcept {
  for (std::size_t index = 0; index < registry.unit_count; ++index)
    if (registry.units[index].unit_id == id) return &registry.units[index];
  return nullptr;
}

const ElementRecordV1 *find_element(const MatterRegistryV1 &registry,
                                    std::uint16_t atomic_number) noexcept {
  for (std::size_t index = 0; index < registry.element_count; ++index)
    if (registry.elements[index].atomic_number == atomic_number)
      return &registry.elements[index];
  return nullptr;
}

const IsotopeRecordV1 *find_isotope(const MatterRegistryV1 &registry,
                                    std::uint64_t isotope_id) noexcept {
  for (std::size_t index = 0; index < registry.isotope_count; ++index)
    if (registry.isotopes[index].isotope_id == isotope_id)
      return &registry.isotopes[index];
  return nullptr;
}

const IsotopeRecordV1 *find_isotope_identity(
    const MatterRegistryV1 &registry, std::uint16_t atomic_number,
    std::uint16_t mass_number) noexcept {
  for (std::size_t index = 0; index < registry.isotope_count; ++index)
    if (registry.isotopes[index].atomic_number == atomic_number &&
        registry.isotopes[index].mass_number == mass_number)
      return &registry.isotopes[index];
  return nullptr;
}

const IonRecordV1 *find_ion(const MatterRegistryV1 &registry,
                            std::uint64_t ion_id) noexcept {
  for (std::size_t index = 0; index < registry.ion_count; ++index)
    if (registry.ions[index].ion_id == ion_id) return &registry.ions[index];
  return nullptr;
}

const LawExtensionV1 *find_extension(const MatterRegistryV1 &registry,
                                     std::uint64_t extension_id) noexcept {
  for (std::size_t index = 0; index < registry.law_extension_count; ++index)
    if (registry.law_extensions[index].extension_id == extension_id)
      return &registry.law_extensions[index];
  return nullptr;
}

const MaterialRecordV1 *find_material(const MatterRegistryV1 &registry,
                                      std::uint64_t material_id) noexcept {
  for (std::size_t index = 0; index < registry.material_count; ++index)
    if (registry.materials[index].material_id == material_id)
      return &registry.materials[index];
  return nullptr;
}

bool valid_dimensions(const std::array<std::int8_t, 7> &dimensions) noexcept {
  for (const auto value : dimensions)
    if (value < -18 || value > 18) return false;
  return true;
}

bool valid_quantity_kind(QuantityKindV1 value) noexcept {
  return static_cast<std::uint8_t>(value) >=
             static_cast<std::uint8_t>(QuantityKindV1::Dimensionless) &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(QuantityKindV1::ThermalConductivity);
}

std::array<std::int8_t, 7>
expected_dimensions(QuantityKindV1 quantity) noexcept {
  std::array<std::int8_t, 7> result{};
  switch (quantity) {
    case QuantityKindV1::Dimensionless:
      break;
    case QuantityKindV1::Length:
      result[0] = 1;
      break;
    case QuantityKindV1::Mass:
      result[1] = 1;
      break;
    case QuantityKindV1::Time:
      result[2] = 1;
      break;
    case QuantityKindV1::Temperature:
      result[3] = 1;
      break;
    case QuantityKindV1::Amount:
      result[4] = 1;
      break;
    case QuantityKindV1::Charge:
      result[5] = 1;
      break;
    case QuantityKindV1::Pressure:
      result = {-1, 1, -2, 0, 0, 0, 0};
      break;
    case QuantityKindV1::Density:
      result = {-3, 1, 0, 0, 0, 0, 0};
      break;
    case QuantityKindV1::Energy:
      result = {2, 1, -2, 0, 0, 0, 0};
      break;
    case QuantityKindV1::Frequency:
    case QuantityKindV1::StrainRate:
      result[2] = -1;
      break;
    case QuantityKindV1::Velocity:
      result = {1, 0, -1, 0, 0, 0, 0};
      break;
    case QuantityKindV1::HeatCapacity:
      result = {2, 1, -2, -1, 0, 0, 0};
      break;
    case QuantityKindV1::ThermalConductivity:
      result = {1, 1, -3, -1, 0, 0, 0};
      break;
    default:
      break;
  }
  return result;
}

template <std::size_t Count>
bool all_zero(const std::array<std::uint8_t, Count> &values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

bool valid_unit(const UnitDefinitionV1 &value) noexcept {
  return value.unit_id != 0U && value.version != 0U &&
         value.review_receipt_id != 0U && value.scale_numerator != 0U &&
         value.scale_denominator != 0U &&
         gcd_value(value.scale_numerator, value.scale_denominator) == 1U &&
         valid_quantity_kind(value.quantity) &&
         is_zero(value.source_digest) == false && valid_dimensions(value.dimensions) &&
         value.dimensions == expected_dimensions(value.quantity) &&
         all_zero(value.reserved0) && all_zero(value.reserved1);
}

bool unit_has_quantity(const MatterRegistryV1 &registry, std::uint32_t unit_id,
                       QuantityKindV1 quantity) noexcept {
  const auto *unit = find_unit(registry, unit_id);
  return unit != nullptr && unit->quantity == quantity &&
         unit->dimensions == expected_dimensions(quantity);
}

QuantityKindV1 expected_condition_quantity(ConditionKindV1 condition) noexcept {
  switch (condition) {
    case ConditionKindV1::Temperature:
      return QuantityKindV1::Temperature;
    case ConditionKindV1::Pressure:
      return QuantityKindV1::Pressure;
    case ConditionKindV1::Density:
      return QuantityKindV1::Density;
    case ConditionKindV1::Energy:
      return QuantityKindV1::Energy;
    case ConditionKindV1::Wavelength:
      return QuantityKindV1::Length;
    case ConditionKindV1::Frequency:
      return QuantityKindV1::Frequency;
    case ConditionKindV1::StrainRate:
      return QuantityKindV1::StrainRate;
    case ConditionKindV1::Dimensionless:
      return QuantityKindV1::Dimensionless;
    default:
      return static_cast<QuantityKindV1>(0);
  }
}

bool property_accepts_quantity(PropertyKindV1 property,
                               QuantityKindV1 quantity) noexcept {
  switch (property) {
    case PropertyKindV1::Electronic:
      return quantity == QuantityKindV1::Energy ||
             quantity == QuantityKindV1::Charge ||
             quantity == QuantityKindV1::Frequency ||
             quantity == QuantityKindV1::Dimensionless;
    case PropertyKindV1::Spectral:
      return quantity == QuantityKindV1::Length ||
             quantity == QuantityKindV1::Frequency ||
             quantity == QuantityKindV1::Energy ||
             quantity == QuantityKindV1::Dimensionless;
    case PropertyKindV1::Thermal:
      return quantity == QuantityKindV1::Temperature ||
             quantity == QuantityKindV1::Energy ||
             quantity == QuantityKindV1::HeatCapacity ||
             quantity == QuantityKindV1::ThermalConductivity;
    case PropertyKindV1::Mechanical:
      return quantity == QuantityKindV1::Pressure ||
             quantity == QuantityKindV1::Density ||
             quantity == QuantityKindV1::Velocity ||
             quantity == QuantityKindV1::Dimensionless;
    case PropertyKindV1::Nuclear:
      return quantity == QuantityKindV1::Mass ||
             quantity == QuantityKindV1::Energy ||
             quantity == QuantityKindV1::Frequency ||
             quantity == QuantityKindV1::Dimensionless;
    case PropertyKindV1::Electromagnetic:
      return quantity == QuantityKindV1::Charge ||
             quantity == QuantityKindV1::Energy ||
             quantity == QuantityKindV1::Frequency ||
             quantity == QuantityKindV1::Dimensionless;
    case PropertyKindV1::Biological:
      return quantity == QuantityKindV1::Dimensionless ||
             quantity == QuantityKindV1::Mass ||
             quantity == QuantityKindV1::Energy ||
             quantity == QuantityKindV1::Temperature;
    case PropertyKindV1::Chemistry:
      return quantity == QuantityKindV1::Energy ||
             quantity == QuantityKindV1::Temperature ||
             quantity == QuantityKindV1::Pressure ||
             quantity == QuantityKindV1::Dimensionless;
    default:
      return false;
  }
}

bool rational_less_equal(const RationalV1 &left, const RationalV1 &right,
                         MatterRegistryStatusV1 &status) noexcept {
  if ((left.numerator < 0) != (right.numerator < 0))
    return left.numerator < 0;
  const auto left_abs = abs_value(left.numerator);
  const auto right_abs = abs_value(right.numerator);
  if ((left_abs != 0U && right.denominator >
                              std::numeric_limits<std::uint64_t>::max() /
                                  left_abs) ||
      (right_abs != 0U && left.denominator >
                               std::numeric_limits<std::uint64_t>::max() /
                                   right_abs)) {
    status = MatterRegistryStatusV1::ArithmeticOverflow;
    return false;
  }
  const auto left_product = left_abs * right.denominator;
  const auto right_product = right_abs * left.denominator;
  return left.numerator < 0 ? left_product >= right_product
                            : left_product <= right_product;
}

bool valid_range(const MatterRegistryV1 &registry,
                 const ApplicabilityRangeV1 &value) noexcept {
  if (!valid_condition_kind(value.condition) ||
      (value.lower_inclusive != 0U && value.lower_inclusive != 1U) ||
      (value.upper_inclusive != 0U && value.upper_inclusive != 1U) ||
      value.reserved0 != 0U || value.unit_id == 0U ||
      !unit_has_quantity(registry, value.unit_id,
                         expected_condition_quantity(value.condition)) ||
      !valid_rational(value.lower, false, false) ||
      !valid_rational(value.upper, false, false))
    return false;
  MatterRegistryStatusV1 status = MatterRegistryStatusV1::Ready;
  return rational_less_equal(value.lower, value.upper, status) &&
         status == MatterRegistryStatusV1::Ready;
}

bool empty_rational(const RationalV1 &value) noexcept {
  return value.numerator == 0 && value.denominator == 1U;
}

bool empty_digest(const DigestV1 &value) noexcept { return is_zero(value); }

bool empty_range(const ApplicabilityRangeV1 &value) noexcept {
  return static_cast<std::uint8_t>(value.condition) == 0U &&
         value.lower_inclusive == 0U && value.upper_inclusive == 0U &&
         value.reserved0 == 0U && value.unit_id == 0U &&
         empty_rational(value.lower) && empty_rational(value.upper);
}

bool empty_uncertainty(const UncertaintyV1 &value) noexcept {
  return empty_rational(value.absolute) && value.confidence_per_mille == 0U &&
         value.reserved0 == 0U;
}

bool empty_property(const PropertyReferenceV1 &value) noexcept {
  if (value.property_id != 0U || value.version != 0U ||
      static_cast<std::uint8_t>(value.kind) != 0U ||
      static_cast<std::uint8_t>(value.value_quantity) != 0U ||
      value.range_count != 0U || value.value_unit_id != 0U ||
      value.model_id != 0U || value.review_receipt_id != 0U ||
      !empty_digest(value.source_digest) || !empty_uncertainty(value.uncertainty))
    return false;
  for (const auto &range : value.ranges)
    if (!empty_range(range)) return false;
  for (const auto byte : value.reserved1)
    if (byte != 0U) return false;
  return true;
}

bool empty_unit(const UnitDefinitionV1 &value) noexcept {
  if (value.unit_id != 0U || value.version != 0U ||
      value.review_receipt_id != 0U || value.scale_numerator != 0U ||
      value.scale_denominator != 0U ||
      static_cast<std::uint8_t>(value.quantity) != 0U ||
      !empty_digest(value.source_digest))
    return false;
  for (const auto value_dimension : value.dimensions)
    if (value_dimension != 0) return false;
  return all_zero(value.reserved0) && all_zero(value.reserved1);
}

bool empty_element(const ElementRecordV1 &value) noexcept {
  if (value.atomic_number != 0U || value.reserved0 != 0U || value.revision != 0U ||
      value.review_receipt_id != 0U || value.atomic_weight_unit_id != 0U ||
      value.property_count != 0U || value.fictional != 0U || value.reserved1 != 0U ||
      !empty_rational(value.standard_atomic_weight) ||
      !empty_uncertainty(value.atomic_weight_uncertainty) ||
      !empty_digest(value.source_digest))
    return false;
  for (const auto &property : value.properties)
    if (!empty_property(property)) return false;
  for (const auto byte : value.reserved2)
    if (byte != 0U) return false;
  return true;
}

bool empty_isotope(const IsotopeRecordV1 &value) noexcept {
  if (value.isotope_id != 0U || value.atomic_number != 0U ||
      value.mass_number != 0U || value.revision != 0U ||
      value.review_receipt_id != 0U || value.mass_unit_id != 0U ||
      value.property_count != 0U ||
      value.abundance_context != IsotopeAbundanceContextV1::Unspecified ||
      value.stable != 0U || !empty_rational(value.mass) ||
      !empty_uncertainty(value.mass_uncertainty) ||
      !empty_rational(value.abundance) || !empty_digest(value.source_digest))
    return false;
  for (const auto &property : value.properties)
    if (!empty_property(property)) return false;
  for (const auto byte : value.reserved)
    if (byte != 0U) return false;
  return true;
}

bool empty_ion(const IonRecordV1 &value) noexcept {
  if (value.ion_id != 0U || value.atomic_number != 0U ||
      value.isotope_mass_number != 0U || value.charge_e != 0 ||
      value.electron_count != 0U || value.revision != 0U ||
      value.review_receipt_id != 0U || value.property_count != 0U ||
      value.reserved0 != 0U || !empty_digest(value.source_digest))
    return false;
  for (const auto &property : value.properties)
    if (!empty_property(property)) return false;
  for (const auto byte : value.reserved1)
    if (byte != 0U) return false;
  return true;
}

bool empty_extension(const LawExtensionV1 &value) noexcept {
  if (value.extension_id != 0U || value.version != 0U || value.law_head != 0U ||
      static_cast<std::uint8_t>(value.conservation_policy) != 0U ||
      value.preserves_element_identity != 0U || value.preserves_charge != 0U ||
      value.reserved0 != 0U || value.review_receipt_id != 0U ||
      !empty_digest(value.source_digest))
    return false;
  for (const auto byte : value.reserved1)
    if (byte != 0U) return false;
  return true;
}

bool empty_component(const CompositionEntryV1 &value) noexcept {
  return static_cast<std::uint8_t>(value.kind) == 0U && value.reserved0 == 0U &&
         value.atomic_number == 0U && value.isotope_mass_number == 0U &&
         value.reserved1 == 0U && value.species_id == 0U &&
         empty_rational(value.stoichiometric_amount);
}

bool empty_phase(const PhaseRecordV1 &value) noexcept {
  if (value.phase_id != 0U || static_cast<std::uint8_t>(value.kind) != 0U ||
      value.reserved0 != 0U || value.condition_count != 0U ||
      value.property_count != 0U || value.review_receipt_id != 0U ||
      !empty_digest(value.source_digest))
    return false;
  for (const auto &condition : value.conditions)
    if (!empty_range(condition)) return false;
  for (const auto &property : value.properties)
    if (!empty_property(property)) return false;
  for (const auto byte : value.reserved1)
    if (byte != 0U) return false;
  return true;
}

bool empty_material(const MaterialRecordV1 &value) noexcept {
  if (value.material_id != 0U || static_cast<std::uint8_t>(value.kind) != 0U ||
      value.fictional != 0U || value.composition_count != 0U ||
      value.phase_count != 0U || value.property_count != 0U ||
      value.reserved0 != 0U || value.law_extension_id != 0U ||
      value.review_receipt_id != 0U || !empty_rational(value.declared_charge_e) ||
      !empty_digest(value.source_digest))
    return false;
  for (const auto &component : value.composition)
    if (!empty_component(component)) return false;
  for (const auto &phase : value.phases)
    if (!empty_phase(phase)) return false;
  for (const auto &property : value.properties)
    if (!empty_property(property)) return false;
  for (const auto byte : value.reserved1)
    if (byte != 0U) return false;
  return true;
}

bool empty_term(const ReactionTermV1 &value) noexcept {
  return value.material_id == 0U && empty_rational(value.coefficient);
}

bool empty_transformation(const TransformationRecordV1 &value) noexcept {
  if (value.transformation_id != 0U || value.version != 0U ||
      static_cast<std::uint8_t>(value.kind) != 0U || value.reserved0 != 0U ||
      value.reactant_count != 0U || value.product_count != 0U ||
      value.law_extension_id != 0U || value.review_receipt_id != 0U ||
      !empty_digest(value.source_digest))
    return false;
  for (const auto &term : value.reactants)
    if (!empty_term(term)) return false;
  for (const auto &term : value.products)
    if (!empty_term(term)) return false;
  for (const auto byte : value.reserved1)
    if (byte != 0U) return false;
  return true;
}

bool valid_property(const MatterRegistryV1 &registry,
                    const PropertyReferenceV1 &value) noexcept {
  if (value.property_id == 0U || value.version == 0U ||
      !valid_property_kind(value.kind) ||
      !valid_quantity_kind(value.value_quantity) ||
      !property_accepts_quantity(value.kind, value.value_quantity) ||
      value.range_count == 0U ||
      value.range_count > kMaximumApplicabilityRangesV1 ||
      value.value_unit_id == 0U || value.model_id == 0U ||
      value.review_receipt_id == 0U || is_zero(value.source_digest) ||
      !unit_has_quantity(registry, value.value_unit_id, value.value_quantity) ||
      value.uncertainty.reserved0 != 0U ||
      !valid_rational(value.uncertainty.absolute, true, false) ||
      value.uncertainty.confidence_per_mille > 1000U)
    return false;
  for (std::size_t index = 0; index < value.range_count; ++index) {
    const auto &range = value.ranges[index];
    if (!valid_range(registry, range))
      return false;
    if (index > 0U && static_cast<std::uint8_t>(range.condition) <=
                          static_cast<std::uint8_t>(value.ranges[index - 1U].condition))
      return false;
  }
  for (std::size_t index = value.range_count; index < value.ranges.size(); ++index)
    if (!empty_range(value.ranges[index])) return false;
  for (std::size_t index = 0; index < value.range_count; ++index)
    for (std::size_t other = index + 1U; other < value.range_count; ++other)
      if (value.ranges[index].condition == value.ranges[other].condition)
        return false;
  for (const auto byte : value.reserved1)
    if (byte != 0U) return false;
  return true;
}

MatterRegistryStatusV1 validate_properties(
    const MatterRegistryV1 &registry, std::uint16_t count,
    const std::array<PropertyReferenceV1, kMaximumPropertyReferencesV1> &properties,
    CancellationTokenV1 cancellation) noexcept {
  if (count > kMaximumPropertyReferencesV1)
    return MatterRegistryStatusV1::CapacityExceeded;
  for (std::size_t index = 0; index < count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    if (!valid_property(registry, properties[index]))
      return MatterRegistryStatusV1::InvalidPropertyReference;
    if (index > 0U) {
      const auto &previous = properties[index - 1U];
      const auto previous_kind = static_cast<std::uint8_t>(previous.kind);
      const auto current_kind = static_cast<std::uint8_t>(properties[index].kind);
      if (previous_kind > current_kind ||
          (previous_kind == current_kind &&
           previous.property_id >= properties[index].property_id))
        return MatterRegistryStatusV1::DuplicateOrUnsorted;
    }
    for (std::size_t previous = 0; previous < index; ++previous)
      if (properties[previous].property_id == properties[index].property_id)
        return MatterRegistryStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t index = count; index < properties.size(); ++index)
    if (!empty_property(properties[index]))
      return MatterRegistryStatusV1::ReservedNonZero;
  return MatterRegistryStatusV1::Ready;
}

struct ResolvedComponentV1 final {
  std::uint16_t atomic_number = 0;
  std::uint16_t mass_number = 0;
  std::int16_t charge_e = 0;
};

MatterRegistryStatusV1 resolve_component(
    const MatterRegistryV1 &registry, const CompositionEntryV1 &value,
    ResolvedComponentV1 &output) noexcept {
  if (!valid_composition_kind(value.kind) || value.reserved0 != 0U ||
      value.reserved1 != 0U || !valid_rational(value.stoichiometric_amount, true, true))
    return MatterRegistryStatusV1::InvalidComposition;
  if (value.kind == CompositionKindV1::Element) {
    if (value.species_id != value.atomic_number || value.atomic_number == 0U ||
        value.isotope_mass_number != 0U ||
        find_element(registry, value.atomic_number) == nullptr)
      return find_element(registry, value.atomic_number) == nullptr
                 ? MatterRegistryStatusV1::UnknownElement
                 : MatterRegistryStatusV1::InvalidComposition;
    output.atomic_number = value.atomic_number;
    return MatterRegistryStatusV1::Ready;
  }
  if (value.kind == CompositionKindV1::Isotope) {
    const auto *isotope = find_isotope(registry, value.species_id);
    if (isotope == nullptr) return MatterRegistryStatusV1::UnknownIsotope;
    if (value.atomic_number != isotope->atomic_number ||
        value.isotope_mass_number != isotope->mass_number)
      return MatterRegistryStatusV1::InvalidComposition;
    output.atomic_number = isotope->atomic_number;
    output.mass_number = isotope->mass_number;
    return MatterRegistryStatusV1::Ready;
  }
  const auto *ion = find_ion(registry, value.species_id);
  if (ion == nullptr) return MatterRegistryStatusV1::UnknownIon;
  if (value.atomic_number != ion->atomic_number ||
      value.isotope_mass_number != ion->isotope_mass_number)
    return MatterRegistryStatusV1::InvalidComposition;
  output.atomic_number = ion->atomic_number;
  output.mass_number = ion->isotope_mass_number;
  output.charge_e = ion->charge_e;
  return MatterRegistryStatusV1::Ready;
}

bool component_before(const CompositionEntryV1 &left,
                      const CompositionEntryV1 &right) noexcept {
  const auto left_kind = static_cast<std::uint8_t>(left.kind);
  const auto right_kind = static_cast<std::uint8_t>(right.kind);
  if (left_kind != right_kind) return left_kind < right_kind;
  return left.species_id < right.species_id;
}

MatterRegistryStatusV1 validate_phase(
    const MatterRegistryV1 &registry, const PhaseRecordV1 &value,
    CancellationTokenV1 cancellation) noexcept {
  if (value.phase_id == 0U || !valid_phase_kind(value.kind) ||
      value.reserved0 != 0U || value.condition_count == 0U ||
      value.condition_count > kMaximumApplicabilityRangesV1 ||
      value.review_receipt_id == 0U || is_zero(value.source_digest) ||
      !all_zero(value.reserved1))
    return MatterRegistryStatusV1::InvalidPhase;
  for (std::size_t index = 0; index < value.condition_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &condition = value.conditions[index];
    if (!valid_range(registry, condition))
      return MatterRegistryStatusV1::InvalidApplicabilityRange;
    if (index > 0U && static_cast<std::uint8_t>(condition.condition) <=
                          static_cast<std::uint8_t>(value.conditions[index - 1U].condition))
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t index = value.condition_count;
       index < value.conditions.size(); ++index)
    if (!empty_range(value.conditions[index]))
      return MatterRegistryStatusV1::ReservedNonZero;
  const auto property_status =
      validate_properties(registry, value.property_count, value.properties, cancellation);
  if (property_status != MatterRegistryStatusV1::Ready) return property_status;
  return MatterRegistryStatusV1::Ready;
}

struct LedgerKeyV1 final {
  std::uint16_t atomic_number = 0;
  std::uint16_t mass_number = 0;
};

bool operator==(const LedgerKeyV1 &left, const LedgerKeyV1 &right) noexcept {
  return left.atomic_number == right.atomic_number &&
         left.mass_number == right.mass_number;
}

bool operator<(const LedgerKeyV1 &left, const LedgerKeyV1 &right) noexcept {
  return left.atomic_number < right.atomic_number ||
         (left.atomic_number == right.atomic_number &&
          left.mass_number < right.mass_number);
}

struct LedgerEntryV1 final {
  LedgerKeyV1 key{};
  RationalV1 amount{};
};

struct LedgerV1 final {
  std::array<LedgerEntryV1, kMaximumLedgerEntriesV1> entries{};
  std::size_t count = 0;
  RationalV1 charge{};
};

static_assert(sizeof(LedgerV1) * 2U <= kMaximumValidationScratchBytesV1,
              "two-sided conservation validation exceeds scratch budget");

MatterRegistryStatusV1 add_ledger_entry(LedgerV1 &ledger, LedgerKeyV1 key,
                                         RationalV1 amount) noexcept {
  for (std::size_t index = 0; index < ledger.count; ++index) {
    if (!(ledger.entries[index].key == key)) continue;
    RationalV1 sum{};
    if (!rational_add(ledger.entries[index].amount, amount, sum))
      return MatterRegistryStatusV1::ArithmeticOverflow;
    ledger.entries[index].amount = sum;
    return MatterRegistryStatusV1::Ready;
  }
  if (ledger.count >= ledger.entries.size())
    return MatterRegistryStatusV1::CapacityExceeded;
  std::size_t position = ledger.count;
  while (position > 0U && key < ledger.entries[position - 1U].key) {
    ledger.entries[position] = ledger.entries[position - 1U];
    --position;
  }
  ledger.entries[position] = {key, amount};
  ++ledger.count;
  return MatterRegistryStatusV1::Ready;
}

MatterRegistryStatusV1 validate_material(
    const MatterRegistryV1 &registry, const MaterialRecordV1 &value,
    CancellationTokenV1 cancellation) noexcept {
  if (value.material_id == 0U || !valid_material_kind(value.kind) ||
      value.fictional > 1U || value.composition_count == 0U ||
      value.composition_count > kMaximumCompositionEntriesV1 ||
      value.phase_count == 0U || value.phase_count > kMaximumPhaseRecordsV1 ||
      value.reserved0 != 0U || value.review_receipt_id == 0U ||
      is_zero(value.source_digest) || !all_zero(value.reserved1) ||
      !valid_rational(value.declared_charge_e, false, false))
    return MatterRegistryStatusV1::InvalidMaterial;
  const auto *extension = find_extension(registry, value.law_extension_id);
  if (value.fictional != 0U &&
      (value.law_extension_id == 0U || extension == nullptr))
    return MatterRegistryStatusV1::UnknownLawExtension;
  if (value.fictional == 0U && value.law_extension_id != 0U)
    return MatterRegistryStatusV1::InvalidMaterial;
  if (value.fictional != 0U && extension != nullptr &&
      extension->preserves_element_identity == 0U)
    return MatterRegistryStatusV1::InvalidLawExtension;
  for (std::size_t index = 0; index < value.composition_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    ResolvedComponentV1 resolved{};
    const auto status = resolve_component(registry, value.composition[index], resolved);
    if (status != MatterRegistryStatusV1::Ready) return status;
    if (index > 0U && !component_before(value.composition[index - 1U],
                                         value.composition[index]))
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t index = value.composition_count;
       index < value.composition.size(); ++index)
    if (!empty_component(value.composition[index]))
      return MatterRegistryStatusV1::ReservedNonZero;
  if (value.kind == MaterialKindV1::Elemental) {
    if (value.composition_count != 1U ||
        value.composition[0].kind != CompositionKindV1::Element ||
        value.composition[0].stoichiometric_amount.numerator != 1 ||
        value.composition[0].stoichiometric_amount.denominator != 1U)
      return MatterRegistryStatusV1::StoichiometryViolation;
  }
  if (value.kind == MaterialKindV1::Isotopic) {
    if (value.composition_count != 1U ||
        value.composition[0].kind != CompositionKindV1::Isotope ||
        value.composition[0].stoichiometric_amount.numerator != 1 ||
        value.composition[0].stoichiometric_amount.denominator != 1U)
      return MatterRegistryStatusV1::StoichiometryViolation;
  }
  RationalV1 charge{};
  for (std::size_t index = 0; index < value.composition_count; ++index) {
    ResolvedComponentV1 resolved{};
    const auto status = resolve_component(registry, value.composition[index], resolved);
    if (status != MatterRegistryStatusV1::Ready) return status;
    RationalV1 contribution{};
    if (!rational_multiply_integer(value.composition[index].stoichiometric_amount,
                                   resolved.charge_e, contribution) ||
        !rational_add(charge, contribution, charge))
      return MatterRegistryStatusV1::ArithmeticOverflow;
  }
  MatterRegistryStatusV1 compare_status = MatterRegistryStatusV1::Ready;
  if (!rational_equal(charge, value.declared_charge_e, compare_status))
    return compare_status == MatterRegistryStatusV1::ArithmeticOverflow
               ? compare_status
               : MatterRegistryStatusV1::ChargeViolation;
  for (std::size_t index = 0; index < value.phase_count; ++index) {
    const auto status = validate_phase(registry, value.phases[index], cancellation);
    if (status != MatterRegistryStatusV1::Ready) return status;
    if (index > 0U && value.phases[index - 1U].phase_id >= value.phases[index].phase_id)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t index = value.phase_count; index < value.phases.size(); ++index)
    if (!empty_phase(value.phases[index])) return MatterRegistryStatusV1::ReservedNonZero;
  return validate_properties(registry, value.property_count, value.properties,
                             cancellation);
}

MatterRegistryStatusV1 append_material_to_ledger(
    const MatterRegistryV1 &registry, const MaterialRecordV1 &material,
    RationalV1 coefficient, LedgerV1 &ledger,
    CancellationTokenV1 cancellation) noexcept {
  for (std::size_t index = 0; index < material.composition_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &component = material.composition[index];
    ResolvedComponentV1 resolved{};
    const auto status = resolve_component(registry, component, resolved);
    if (status != MatterRegistryStatusV1::Ready) return status;
    RationalV1 amount{};
    if (!rational_multiply(coefficient, component.stoichiometric_amount, amount))
      return MatterRegistryStatusV1::ArithmeticOverflow;
    const auto ledger_status = add_ledger_entry(
        ledger, {resolved.atomic_number, resolved.mass_number}, amount);
    if (ledger_status != MatterRegistryStatusV1::Ready) return ledger_status;
    RationalV1 charge{};
    if (!rational_multiply_integer(amount, resolved.charge_e, charge) ||
        !rational_add(ledger.charge, charge, ledger.charge))
      return MatterRegistryStatusV1::ArithmeticOverflow;
  }
  return MatterRegistryStatusV1::Ready;
}

MatterRegistryStatusV1 validate_terms(
    const MatterRegistryV1 &registry,
    const std::array<ReactionTermV1, kMaximumReactionTermsV1> &terms,
    std::uint16_t count, LedgerV1 &ledger, bool &fictional,
    std::uint64_t expected_extension, CancellationTokenV1 cancellation) noexcept {
  if (count == 0U || count > kMaximumReactionTermsV1)
    return MatterRegistryStatusV1::InvalidTransformation;
  for (std::size_t index = 0; index < count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &term = terms[index];
    const auto *material = find_material(registry, term.material_id);
    if (material == nullptr) return MatterRegistryStatusV1::UnknownMaterial;
    if (!valid_rational(term.coefficient, true, true))
      return MatterRegistryStatusV1::InvalidTransformation;
    if (index > 0U && terms[index - 1U].material_id >= term.material_id)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
    if (material->fictional != 0U) {
      fictional = true;
      if (expected_extension == 0U || material->law_extension_id != expected_extension)
        return MatterRegistryStatusV1::InvalidLawExtension;
    }
    const auto status = append_material_to_ledger(
        registry, *material, term.coefficient, ledger, cancellation);
    if (status != MatterRegistryStatusV1::Ready) return status;
  }
  for (std::size_t index = count; index < terms.size(); ++index)
    if (!empty_term(terms[index])) return MatterRegistryStatusV1::ReservedNonZero;
  return MatterRegistryStatusV1::Ready;
}

MatterRegistryStatusV1 validate_transformation(
    const MatterRegistryV1 &registry, const TransformationRecordV1 &value,
    CancellationTokenV1 cancellation) noexcept {
  if (value.transformation_id == 0U || value.version == 0U ||
      !valid_reaction_kind(value.kind) || value.reserved0 != 0U ||
      value.reactant_count == 0U || value.product_count == 0U ||
      value.reactant_count > kMaximumReactionTermsV1 ||
      value.product_count > kMaximumReactionTermsV1 || value.review_receipt_id == 0U ||
      is_zero(value.source_digest) || !all_zero(value.reserved1))
    return MatterRegistryStatusV1::InvalidTransformation;
  const auto *extension = find_extension(registry, value.law_extension_id);
  if (value.kind == ReactionKindV1::FictionalLawBound &&
      (value.law_extension_id == 0U || extension == nullptr))
    return MatterRegistryStatusV1::UnknownLawExtension;
  if (value.law_extension_id != 0U && extension == nullptr)
    return MatterRegistryStatusV1::UnknownLawExtension;
  if (extension != nullptr && !valid_policy(extension->conservation_policy))
    return MatterRegistryStatusV1::InvalidLawExtension;
  LedgerV1 reactants{};
  LedgerV1 products{};
  bool fictional = false;
  auto status = validate_terms(registry, value.reactants, value.reactant_count,
                               reactants, fictional, value.law_extension_id,
                               cancellation);
  if (status != MatterRegistryStatusV1::Ready) return status;
  status = validate_terms(registry, value.products, value.product_count, products,
                          fictional, value.law_extension_id, cancellation);
  if (status != MatterRegistryStatusV1::Ready) return status;
  if (fictional && value.law_extension_id == 0U)
    return MatterRegistryStatusV1::InvalidLawExtension;
  if (reactants.count != products.count)
    return MatterRegistryStatusV1::ConservationViolation;
  for (std::size_t index = 0; index < reactants.count; ++index) {
    if (!(reactants.entries[index].key == products.entries[index].key))
      return MatterRegistryStatusV1::ConservationViolation;
    MatterRegistryStatusV1 compare_status = MatterRegistryStatusV1::Ready;
    if (!rational_equal(reactants.entries[index].amount,
                        products.entries[index].amount, compare_status))
      return compare_status == MatterRegistryStatusV1::ArithmeticOverflow
                 ? compare_status
                 : MatterRegistryStatusV1::ConservationViolation;
  }
  MatterRegistryStatusV1 compare_status = MatterRegistryStatusV1::Ready;
  if (!rational_equal(reactants.charge, products.charge, compare_status))
    return compare_status == MatterRegistryStatusV1::ArithmeticOverflow
               ? compare_status
               : MatterRegistryStatusV1::ChargeViolation;
  for (std::size_t index = value.reactant_count; index < value.reactants.size(); ++index)
    if (!empty_term(value.reactants[index])) return MatterRegistryStatusV1::ReservedNonZero;
  for (std::size_t index = value.product_count; index < value.products.size(); ++index)
    if (!empty_term(value.products[index])) return MatterRegistryStatusV1::ReservedNonZero;
  return MatterRegistryStatusV1::Ready;
}

} // namespace

std::uint32_t canonical_registry_size_v1(
    const MatterRegistryV1 &registry) noexcept {
  return encode_registry(registry).size;
}

std::uint64_t canonical_registry_digest_v1(
    const MatterRegistryV1 &registry) noexcept {
  return encode_registry(registry).hash;
}

void seal_registry_v1(MatterRegistryV1 &registry) noexcept {
  registry.canonical_size = canonical_registry_size_v1(registry);
  registry.canonical_digest = canonical_registry_digest_v1(registry);
}

MatterRegistryStatusV1 validate_registry_structure_v1(
    const MatterRegistryV1 &registry,
    CancellationTokenV1 cancellation) noexcept {
  if (registry.contract_version != kMatterRegistryContractVersionV1)
    return MatterRegistryStatusV1::UnsupportedContractVersion;
  if (registry.reserved0 != 0U || registry.reserved1 != 0U)
    return MatterRegistryStatusV1::ReservedNonZero;
  for (const auto value : registry.reserved2)
    if (value != 0U) return MatterRegistryStatusV1::ReservedNonZero;
  if (registry.registry_id == 0U || registry.generation == 0U ||
      !valid_dataset_scope(registry.dataset_scope) ||
      registry.established_element_count == 0U ||
      registry.established_element_count > kMaximumEstablishedElementIdentitiesV1 ||
      !valid_date(registry.reviewed_date_yyyymmdd) ||
      is_zero(registry.dataset_source_digest))
    return MatterRegistryStatusV1::InvalidDatasetDescriptor;
  if (registry.unit_count > kMaximumUnitsV1 ||
      registry.element_count > kMaximumElementsV1 ||
      registry.isotope_count > kMaximumIsotopesV1 ||
      registry.ion_count > kMaximumIonsV1 ||
      registry.law_extension_count > kMaximumLawExtensionsV1 ||
      registry.material_count > kMaximumMaterialsV1 ||
      registry.transformation_count > kMaximumTransformationsV1)
    return MatterRegistryStatusV1::CapacityExceeded;
  if (registry.element_count == 0U || registry.material_count == 0U)
    return MatterRegistryStatusV1::InvalidDatasetDescriptor;
  if (registry.dataset_scope == DatasetScopeV1::AllEstablished &&
      (registry.established_element_count != kMaximumEstablishedElementIdentitiesV1 ||
       registry.element_count != kMaximumEstablishedElementIdentitiesV1))
    return MatterRegistryStatusV1::IncompleteEstablishedDataset;
  if (registry.dataset_scope == DatasetScopeV1::PinnedSubset &&
      registry.established_element_count != registry.element_count)
    return MatterRegistryStatusV1::InvalidDatasetDescriptor;
  if (registry.canonical_size != canonical_registry_size_v1(registry))
    return MatterRegistryStatusV1::InvalidCanonicalSize;
  if (registry.canonical_digest != canonical_registry_digest_v1(registry))
    return MatterRegistryStatusV1::InvalidCanonicalDigest;

  for (std::size_t index = 0; index < registry.unit_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &unit = registry.units[index];
    if (!valid_unit(unit)) return MatterRegistryStatusV1::InvalidUnit;
    if (index > 0U && registry.units[index - 1U].unit_id >= unit.unit_id)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t index = registry.unit_count; index < registry.units.size(); ++index)
    if (!empty_unit(registry.units[index])) return MatterRegistryStatusV1::ReservedNonZero;

  for (std::size_t index = 0; index < registry.element_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &element = registry.elements[index];
    if (element.atomic_number == 0U ||
        element.atomic_number > kMaximumEstablishedElementIdentitiesV1 ||
        element.reserved0 != 0U || element.revision == 0U ||
        element.review_receipt_id == 0U || element.fictional != 0U ||
        element.reserved1 != 0U || !all_zero(element.reserved2) ||
        is_zero(element.source_digest) ||
        !unit_has_quantity(registry, element.atomic_weight_unit_id,
                           QuantityKindV1::Mass) ||
        !valid_rational(element.standard_atomic_weight, true, true) ||
        element.atomic_weight_uncertainty.reserved0 != 0U ||
        !valid_rational(element.atomic_weight_uncertainty.absolute, true, false) ||
        element.atomic_weight_uncertainty.confidence_per_mille > 1000U)
      return MatterRegistryStatusV1::InvalidElement;
    if (index > 0U && registry.elements[index - 1U].atomic_number >= element.atomic_number)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
    const auto property_status = validate_properties(
        registry, element.property_count, element.properties, cancellation);
    if (property_status != MatterRegistryStatusV1::Ready) return property_status;
    if (registry.dataset_scope == DatasetScopeV1::AllEstablished &&
        element.atomic_number != static_cast<std::uint16_t>(index + 1U))
      return MatterRegistryStatusV1::IncompleteEstablishedDataset;
  }
  for (std::size_t index = registry.element_count; index < registry.elements.size(); ++index)
    if (!empty_element(registry.elements[index])) return MatterRegistryStatusV1::ReservedNonZero;

  for (std::size_t index = 0; index < registry.isotope_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &isotope = registry.isotopes[index];
    if (isotope.isotope_id == 0U || isotope.atomic_number == 0U ||
        isotope.mass_number < isotope.atomic_number || isotope.mass_number == 0U ||
        isotope.revision == 0U || isotope.review_receipt_id == 0U ||
        isotope.property_count > kMaximumPropertyReferencesV1 ||
        !valid_abundance_context(isotope.abundance_context) || isotope.stable > 1U ||
        is_zero(isotope.source_digest) || !all_zero(isotope.reserved) ||
        !find_element(registry, isotope.atomic_number) ||
        !unit_has_quantity(registry, isotope.mass_unit_id,
                           QuantityKindV1::Mass) ||
        !valid_rational(isotope.mass, true, true) ||
        isotope.mass_uncertainty.reserved0 != 0U ||
        !valid_rational(isotope.mass_uncertainty.absolute, true, false) ||
        isotope.mass_uncertainty.confidence_per_mille > 1000U ||
        !valid_rational(isotope.abundance, true, false))
      return MatterRegistryStatusV1::InvalidIsotope;
    if (static_cast<std::uint64_t>(isotope.abundance.numerator) >
        isotope.abundance.denominator)
      return MatterRegistryStatusV1::InvalidIsotope;
    RationalV1 abundance_sum = isotope.abundance;
    for (std::size_t other = 0; other < index; ++other) {
      const auto &previous = registry.isotopes[other];
      if (previous.atomic_number != isotope.atomic_number ||
          previous.abundance_context != isotope.abundance_context)
        continue;
      if (!rational_add(abundance_sum, previous.abundance, abundance_sum))
        return MatterRegistryStatusV1::ArithmeticOverflow;
    }
    MatterRegistryStatusV1 abundance_status = MatterRegistryStatusV1::Ready;
    const auto abundance_is_bounded = rational_less_equal(
        abundance_sum, RationalV1{1, 1}, abundance_status);
    if (abundance_status == MatterRegistryStatusV1::ArithmeticOverflow)
      return abundance_status;
    if (!abundance_is_bounded) return MatterRegistryStatusV1::InvalidIsotope;
    if (index > 0U &&
        (registry.isotopes[index - 1U].atomic_number > isotope.atomic_number ||
         (registry.isotopes[index - 1U].atomic_number == isotope.atomic_number &&
          registry.isotopes[index - 1U].mass_number >= isotope.mass_number)))
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
    for (std::size_t other = 0; other < index; ++other)
      if (registry.isotopes[other].isotope_id == isotope.isotope_id)
        return MatterRegistryStatusV1::DuplicateOrUnsorted;
    const auto property_status = validate_properties(
        registry, isotope.property_count, isotope.properties, cancellation);
    if (property_status != MatterRegistryStatusV1::Ready) return property_status;
  }
  for (std::size_t index = registry.isotope_count; index < registry.isotopes.size(); ++index)
    if (!empty_isotope(registry.isotopes[index])) return MatterRegistryStatusV1::ReservedNonZero;

  for (std::size_t index = 0; index < registry.ion_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &ion = registry.ions[index];
    const auto *element = find_element(registry, ion.atomic_number);
    const auto *isotope = ion.isotope_mass_number == 0U
                              ? nullptr
                              : find_isotope_identity(registry, ion.atomic_number,
                                                      ion.isotope_mass_number);
    if (ion.ion_id == 0U || ion.atomic_number == 0U || element == nullptr ||
        ion.revision == 0U || ion.review_receipt_id == 0U ||
        ion.property_count > kMaximumPropertyReferencesV1 || ion.reserved0 != 0U ||
        is_zero(ion.source_digest) || !all_zero(ion.reserved1) ||
        (ion.isotope_mass_number != 0U && isotope == nullptr) ||
        (isotope != nullptr && isotope->atomic_number != ion.atomic_number) ||
        ion.charge_e < -static_cast<std::int16_t>(kMaximumEstablishedElementIdentitiesV1) ||
        ion.charge_e > static_cast<std::int16_t>(kMaximumEstablishedElementIdentitiesV1))
      return MatterRegistryStatusV1::InvalidIon;
    const auto expected_electrons = static_cast<std::int32_t>(ion.atomic_number) -
                                    static_cast<std::int32_t>(ion.charge_e);
    if (expected_electrons < 0 || expected_electrons >
                                     static_cast<std::int32_t>(std::numeric_limits<std::uint16_t>::max()) ||
        ion.electron_count != static_cast<std::uint16_t>(expected_electrons))
      return MatterRegistryStatusV1::InvalidCharge;
    if (index > 0U && registry.ions[index - 1U].ion_id >= ion.ion_id)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
    const auto property_status = validate_properties(
        registry, ion.property_count, ion.properties, cancellation);
    if (property_status != MatterRegistryStatusV1::Ready) return property_status;
  }
  for (std::size_t index = registry.ion_count; index < registry.ions.size(); ++index)
    if (!empty_ion(registry.ions[index])) return MatterRegistryStatusV1::ReservedNonZero;

  for (std::size_t index = 0; index < registry.law_extension_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto &extension = registry.law_extensions[index];
    if (extension.extension_id == 0U || extension.version == 0U || extension.law_head == 0U ||
        !valid_policy(extension.conservation_policy) ||
        extension.preserves_element_identity == 0U || extension.preserves_charge == 0U ||
        extension.reserved0 != 0U || extension.review_receipt_id == 0U ||
        is_zero(extension.source_digest))
      return MatterRegistryStatusV1::InvalidLawExtension;
    if (index > 0U && registry.law_extensions[index - 1U].extension_id >=
                          extension.extension_id)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
    for (const auto byte : extension.reserved1)
      if (byte != 0U) return MatterRegistryStatusV1::ReservedNonZero;
  }
  for (std::size_t index = registry.law_extension_count;
       index < registry.law_extensions.size(); ++index)
    if (!empty_extension(registry.law_extensions[index]))
      return MatterRegistryStatusV1::ReservedNonZero;

  for (std::size_t index = 0; index < registry.material_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto status = validate_material(registry, registry.materials[index], cancellation);
    if (status != MatterRegistryStatusV1::Ready) return status;
    if (index > 0U && registry.materials[index - 1U].material_id >=
                          registry.materials[index].material_id)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t index = registry.material_count; index < registry.materials.size(); ++index)
    if (!empty_material(registry.materials[index])) return MatterRegistryStatusV1::ReservedNonZero;

  for (std::size_t index = 0; index < registry.transformation_count; ++index) {
    if (cancelled(cancellation)) return MatterRegistryStatusV1::Cancelled;
    const auto status = validate_transformation(registry, registry.transformations[index],
                                                cancellation);
    if (status != MatterRegistryStatusV1::Ready) return status;
    if (index > 0U && registry.transformations[index - 1U].transformation_id >=
                          registry.transformations[index].transformation_id)
      return MatterRegistryStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t index = registry.transformation_count;
       index < registry.transformations.size(); ++index)
    if (!empty_transformation(registry.transformations[index]))
      return MatterRegistryStatusV1::ReservedNonZero;
  return MatterRegistryStatusV1::ProposalOnly;
}

MatterRegistryStatusV1 admit_registry_v1(
    const MatterRegistryV1 &candidate, CancellationTokenV1 cancellation,
    MatterRegistryV1 &output) noexcept {
  const auto status = validate_registry_structure_v1(candidate, cancellation);
  if (status != MatterRegistryStatusV1::ProposalOnly) return status;
  (void)output;
  return MatterRegistryStatusV1::ProvenanceUnverified;
}

} // namespace latticewake::physics::matter::registry::v1
