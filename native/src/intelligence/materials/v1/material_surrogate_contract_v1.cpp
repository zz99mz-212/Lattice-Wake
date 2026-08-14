#include "intelligence/materials/v1/material_surrogate_contract_v1.hpp"

#include <bit>
#include <limits>

namespace latticewake::intelligence::materials::v1 {
namespace {

constexpr std::uint64_t kFnvOffsetV1 = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrimeV1 = UINT64_C(1099511628211);

struct HashV1 final {
  std::uint64_t value = kFnvOffsetV1;
  std::uint32_t size = 0U;

  void byte(const std::uint8_t value_in) noexcept {
    value ^= value_in;
    value *= kFnvPrimeV1;
    ++size;
  }
  void u16(const std::uint16_t value_in) noexcept {
    for (std::uint32_t shift = 0U; shift < 16U; shift += 8U)
      byte(static_cast<std::uint8_t>(value_in >> shift));
  }
  void u32(const std::uint32_t value_in) noexcept {
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value_in >> shift));
  }
  void u64(const std::uint64_t value_in) noexcept {
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value_in >> shift));
  }
  void i64(const std::int64_t value_in) noexcept {
    u64(std::bit_cast<std::uint64_t>(value_in));
  }
};

constexpr std::uint32_t kWireMagicV1 = UINT32_C(0x31534d4c); // "LMS1" LE
constexpr std::uint16_t kWireVersionV1 = 1U;
constexpr std::uint16_t kAdmissionWireKindV1 = 1U;
constexpr std::uint16_t kOutputWireKindV1 = 2U;
constexpr std::size_t kWireHeaderBytesV1 = 12U;

struct WireWriterV1 final {
  CanonicalWireImageV1 image{};
  std::size_t position = 0U;
  bool failed = false;

  void byte(const std::uint8_t value) noexcept {
    if (position >= image.bytes.size()) {
      failed = true;
      return;
    }
    image.bytes[position++] = value;
  }
  void u16(const std::uint16_t value) noexcept {
    for (std::uint32_t shift = 0U; shift < 16U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u32(const std::uint32_t value) noexcept {
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(const std::uint64_t value) noexcept {
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void i64(const std::int64_t value) noexcept {
    u64(std::bit_cast<std::uint64_t>(value));
  }
};

struct WireReaderV1 final {
  std::span<const std::uint8_t> bytes{};
  std::size_t position = 0U;
  bool failed = false;

  [[nodiscard]] std::uint8_t byte() noexcept {
    if (position >= bytes.size()) {
      failed = true;
      return 0U;
    }
    return bytes[position++];
  }
  [[nodiscard]] std::uint16_t u16() noexcept {
    std::uint16_t value = 0U;
    for (std::uint32_t shift = 0U; shift < 16U; shift += 8U)
      value = static_cast<std::uint16_t>(
          value | static_cast<std::uint16_t>(
                      static_cast<std::uint16_t>(byte()) << shift));
    return value;
  }
  [[nodiscard]] std::uint32_t u32() noexcept {
    std::uint32_t value = 0U;
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U)
      value |= static_cast<std::uint32_t>(byte()) << shift;
    return value;
  }
  [[nodiscard]] std::uint64_t u64() noexcept {
    std::uint64_t value = 0U;
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U)
      value |= static_cast<std::uint64_t>(byte()) << shift;
    return value;
  }
  [[nodiscard]] std::int64_t i64() noexcept {
    return std::bit_cast<std::int64_t>(u64());
  }
};

template <std::size_t Count>
[[nodiscard]] bool zero_bytes(
    const std::array<std::uint8_t, Count> &values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

template <std::size_t Count>
[[nodiscard]] bool zero_u64(
    const std::array<std::uint64_t, Count> &values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

[[nodiscard]] bool valid_unit_dimension(const UnitDimensionV1 dimension) noexcept {
  return dimension >= UnitDimensionV1::FractionPpm &&
         dimension <= UnitDimensionV1::GenericScalar;
}

[[nodiscard]] bool valid_phase_kind(const PhaseKindV1 kind) noexcept {
  return kind >= PhaseKindV1::Solid && kind <= PhaseKindV1::Metastable;
}

[[nodiscard]] bool valid_property_kind(const PropertyKindV1 kind) noexcept {
  return kind >= PropertyKindV1::Density &&
         kind <= PropertyKindV1::Emissivity;
}

[[nodiscard]] bool valid_axis(const ThermodynamicAxisV1 axis) noexcept {
  return axis >= ThermodynamicAxisV1::Temperature &&
         axis <= ThermodynamicAxisV1::Density;
}

[[nodiscard]] bool valid_bound_kind(const OracleBoundKindV1 kind) noexcept {
  return kind == OracleBoundKindV1::Scalar || kind == OracleBoundKindV1::Table;
}

[[nodiscard]] bool valid_path(const InferencePathV1 path) noexcept {
  return path == InferencePathV1::SurrogateStub ||
         path == InferencePathV1::DeterministicFallback;
}

[[nodiscard]] bool valid_magnitude(const std::int64_t value) noexcept {
  return value >= -kMaximumEncodedMagnitudeV1 &&
         value <= kMaximumEncodedMagnitudeV1;
}

[[nodiscard]] std::uint64_t magnitude(const std::int64_t value) noexcept {
  if (value >= 0) return static_cast<std::uint64_t>(value);
  // Avoid negating INT64_MIN.  Validation bounds make this branch small, but
  // the implementation remains total for callers that use the helper.
  return static_cast<std::uint64_t>(-(value + 1)) + 1U;
}

[[nodiscard]] bool add_i64(const std::int64_t left, const std::int64_t right,
                           std::int64_t &output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right))
    return false;
  output = left + right;
  return true;
}

[[nodiscard]] bool mul_i64(const std::int64_t left, const std::int64_t right,
                           std::int64_t &output) noexcept {
  if (left == 0 || right == 0) {
    output = 0;
    return true;
  }
  if (left == -1) {
    if (right == std::numeric_limits<std::int64_t>::min()) return false;
    output = -right;
    return true;
  }
  if (right == -1) {
    if (left == std::numeric_limits<std::int64_t>::min()) return false;
    output = -left;
    return true;
  }
  if (left > 0) {
    if (right > 0) {
      if (left > std::numeric_limits<std::int64_t>::max() / right) return false;
    } else if (right < std::numeric_limits<std::int64_t>::min() / left) {
      return false;
    }
  } else if (right > 0) {
    if (left < std::numeric_limits<std::int64_t>::min() / right) return false;
  } else if (left < std::numeric_limits<std::int64_t>::max() / right) {
    return false;
  }
  output = left * right;
  return true;
}

void hash_auth(HashV1 &hash, const ReceiptAuthV1 &auth) noexcept {
  hash.byte(static_cast<std::uint8_t>(auth.scheme));
  for (const auto value : auth.reserved) hash.byte(value);
  hash.u64(auth.trust_domain_id);
  hash.u64(auth.issuer_key_id);
  hash.u64(auth.verification_revision);
  hash.u64(auth.attestation_digest);
}

void hash_unit(HashV1 &hash, const UnitDefinitionV1 &unit) noexcept {
  hash.u32(unit.unit_id);
  hash.u32(unit.version);
  hash.byte(static_cast<std::uint8_t>(unit.dimension));
  for (const auto value : unit.reserved) hash.byte(value);
  hash.i64(unit.scale_numerator);
  hash.u64(unit.scale_denominator);
}

void hash_domain(HashV1 &hash, const ApplicabilityDomainV1 &domain) noexcept {
  hash.byte(domain.minimum_dimension);
  hash.byte(domain.maximum_dimension);
  for (const auto value : domain.reserved) hash.byte(value);
  hash.i64(domain.minimum_temperature);
  hash.i64(domain.maximum_temperature);
  hash.i64(domain.minimum_pressure);
  hash.i64(domain.maximum_pressure);
  hash.i64(domain.minimum_density);
  hash.i64(domain.maximum_density);
}

void hash_property(HashV1 &hash, const PropertyDefinitionV1 &property) noexcept {
  hash.u32(property.property_id);
  hash.u32(property.unit_id);
  hash.u64(property.maximum_property_uncertainty);
  hash.byte(static_cast<std::uint8_t>(property.kind));
  hash.byte(property.required);
  for (const auto value : property.reserved) hash.byte(value);
}

void hash_point(HashV1 &hash, const OraclePointV1 &point) noexcept {
  hash.i64(point.coordinate);
  hash.i64(point.lower);
  hash.i64(point.upper);
}

void hash_bound(HashV1 &hash, const OracleBoundV1 &bound) noexcept {
  hash.u32(bound.property_id);
  hash.u32(bound.unit_id);
  hash.byte(static_cast<std::uint8_t>(bound.axis));
  hash.byte(static_cast<std::uint8_t>(bound.kind));
  hash.u16(bound.point_count);
  for (const auto value : bound.reserved) hash.byte(value);
  hash.i64(bound.domain_lower);
  hash.i64(bound.domain_upper);
  hash.i64(bound.scalar_lower);
  hash.i64(bound.scalar_upper);
  for (std::size_t i = 0U; i < bound.point_count && i < kMaximumOraclePointsV1;
       ++i)
    hash_point(hash, bound.points[i]);
}

HashV1 encode_source(const SourceRegistryReceiptV1 &receipt) noexcept {
  HashV1 hash{};
  hash.u32(receipt.contract_version);
  hash.u64(receipt.receipt_id);
  hash.u64(receipt.revision);
  hash.u64(receipt.law_generation);
  hash.u16(receipt.element_count);
  hash.u16(receipt.phase_count);
  hash.u16(receipt.unit_count);
  hash.u16(receipt.reserved0);
  hash.u64(receipt.source_digest);
  hash.u64(receipt.law_digest);
  hash_auth(hash, receipt.auth);
  for (std::size_t i = 0U; i < receipt.element_count && i < kMaximumElementsV1;
       ++i)
    hash.u32(receipt.element_ids[i]);
  for (std::size_t i = 0U; i < receipt.phase_count && i < kMaximumPhasesV1;
       ++i)
    hash.u32(receipt.phase_ids[i]);
  for (std::size_t i = 0U; i < receipt.unit_count && i < kMaximumUnitsV1; ++i)
    hash_unit(hash, receipt.units[i]);
  for (const auto value : receipt.reserved) hash.u64(value);
  return hash;
}

HashV1 encode_dataset(const DatasetRegistryReceiptV1 &receipt) noexcept {
  HashV1 hash{};
  hash.u32(receipt.contract_version);
  hash.u64(receipt.receipt_id);
  hash.u64(receipt.revision);
  hash.u64(receipt.source_receipt_id);
  hash.u64(receipt.source_receipt_revision);
  hash.u64(receipt.source_receipt_hash);
  hash.u64(receipt.source_content_digest);
  hash.u64(receipt.law_generation);
  hash.u64(receipt.law_digest);
  hash.u64(receipt.dataset_digest);
  hash.u64(receipt.schema_digest);
  hash.u32(receipt.sample_count);
  hash.u16(receipt.feature_count);
  hash.u16(receipt.reserved0);
  hash_auth(hash, receipt.auth);
  for (const auto value : receipt.reserved) hash.u64(value);
  return hash;
}

HashV1 encode_model(const ModelRegistryReceiptV1 &receipt) noexcept {
  HashV1 hash{};
  hash.u32(receipt.contract_version);
  hash.u64(receipt.receipt_id);
  hash.u64(receipt.revision);
  hash.u64(receipt.source_receipt_id);
  hash.u64(receipt.source_receipt_revision);
  hash.u64(receipt.source_receipt_hash);
  hash.u64(receipt.source_content_digest);
  hash.u64(receipt.dataset_receipt_id);
  hash.u64(receipt.dataset_receipt_revision);
  hash.u64(receipt.dataset_receipt_hash);
  hash.u64(receipt.dataset_content_digest);
  hash.u64(receipt.oracle_receipt_id);
  hash.u64(receipt.oracle_receipt_revision);
  hash.u64(receipt.oracle_receipt_hash);
  hash.u64(receipt.oracle_content_digest);
  hash.u64(receipt.law_generation);
  hash.u64(receipt.law_digest);
  hash.u64(receipt.model_id);
  hash.u32(receipt.model_version);
  hash.u64(receipt.model_digest);
  hash.u64(receipt.fallback_receipt_id);
  hash.u64(receipt.fallback_receipt_revision);
  hash.u64(receipt.fallback_receipt_hash);
  hash.u64(receipt.fallback_algorithm_id);
  hash.u32(receipt.fallback_algorithm_version);
  hash.u32(receipt.reserved_fallback);
  hash.u64(receipt.fallback_algorithm_digest);
  hash.u16(receipt.property_count);
  hash.u16(receipt.reserved0);
  hash.byte(static_cast<std::uint8_t>(receipt.conservation_kind));
  hash.byte(static_cast<std::uint8_t>(receipt.symmetry_kind));
  hash.u32(receipt.conservation_unit_id);
  hash.u32(receipt.conservation_tolerance_ppm);
  hash.u32(receipt.symmetry_property_id);
  hash.u32(receipt.symmetry_unit_id);
  hash.u64(receipt.symmetry_tolerance);
  hash_domain(hash, receipt.domain);
  hash_auth(hash, receipt.auth);
  for (std::size_t i = 0U;
       i < receipt.property_count && i < kMaximumPropertiesV1; ++i)
    hash_property(hash, receipt.properties[i]);
  for (const auto value : receipt.reserved) hash.u64(value);
  return hash;
}

HashV1 encode_oracle(const OracleRegistryReceiptV1 &receipt) noexcept {
  HashV1 hash{};
  hash.u32(receipt.contract_version);
  hash.u64(receipt.receipt_id);
  hash.u64(receipt.revision);
  hash.u64(receipt.source_receipt_id);
  hash.u64(receipt.source_receipt_revision);
  hash.u64(receipt.source_receipt_hash);
  hash.u64(receipt.source_content_digest);
  hash.u64(receipt.law_generation);
  hash.u64(receipt.law_digest);
  hash.u64(receipt.oracle_digest);
  hash.u16(receipt.bound_count);
  hash.u16(receipt.reserved0);
  hash_auth(hash, receipt.auth);
  for (std::size_t i = 0U;
       i < receipt.bound_count && i < kMaximumOracleBoundsV1; ++i)
    hash_bound(hash, receipt.bounds[i]);
  for (const auto value : receipt.reserved) hash.u64(value);
  return hash;
}

HashV1 encode_fallback(const FallbackRegistryReceiptV1 &receipt) noexcept {
  HashV1 hash{};
  hash.u32(receipt.contract_version);
  hash.u64(receipt.receipt_id);
  hash.u64(receipt.revision);
  hash.u64(receipt.source_receipt_id);
  hash.u64(receipt.source_receipt_revision);
  hash.u64(receipt.source_receipt_hash);
  hash.u64(receipt.source_content_digest);
  hash.u64(receipt.oracle_receipt_id);
  hash.u64(receipt.oracle_receipt_revision);
  hash.u64(receipt.oracle_receipt_hash);
  hash.u64(receipt.oracle_content_digest);
  hash.u64(receipt.law_generation);
  hash.u64(receipt.law_digest);
  hash.u64(receipt.algorithm_id);
  hash.u32(receipt.algorithm_version);
  hash.u32(receipt.reserved0);
  hash.u64(receipt.algorithm_digest);
  hash.u64(receipt.removal_generation);
  hash.byte(receipt.available);
  hash.byte(receipt.revoked);
  for (const auto value : receipt.reserved1) hash.byte(value);
  hash_auth(hash, receipt.auth);
  for (const auto value : receipt.reserved) hash.u64(value);
  return hash;
}

void hash_quantity(HashV1 &hash, const QuantityV1 &quantity) noexcept {
  hash.u32(quantity.unit_id);
  for (const auto value : quantity.reserved) hash.byte(value);
  hash.i64(quantity.value);
  hash.u64(quantity.uncertainty);
}

void hash_input(HashV1 &hash, const MaterialInputV1 &input) noexcept {
  hash.u32(input.composition.fraction_unit_id);
  hash.u16(input.composition.component_count);
  hash.u16(input.composition.reserved0);
  for (std::size_t i = 0U; i < input.composition.component_count &&
                          i < kMaximumElementsV1;
       ++i) {
    hash.u32(input.composition.components[i].element_id);
    hash.u32(input.composition.components[i].fraction_ppm);
    hash.u32(input.composition.components[i].uncertainty_ppm);
    hash.u32(input.composition.components[i].reserved);
  }
  hash.u32(input.phase.phase_id);
  hash.u32(input.phase.fraction_unit_id);
  hash.byte(static_cast<std::uint8_t>(input.phase.kind));
  for (const auto value : input.phase.reserved) hash.byte(value);
  hash.u64(input.phase.law_generation);
  hash.u32(input.phase.fraction_ppm);
  hash.u32(input.phase.uncertainty_ppm);
  hash.byte(input.thermodynamics.dimension);
  for (const auto value : input.thermodynamics.reserved) hash.byte(value);
  hash_quantity(hash, input.thermodynamics.temperature);
  hash_quantity(hash, input.thermodynamics.pressure);
  hash_quantity(hash, input.thermodynamics.density);
}

void hash_exact_identity(HashV1 &hash,
                         const ExactReceiptIdentityV1 &identity) noexcept {
  hash.u64(identity.receipt_id);
  hash.u64(identity.revision);
  hash.u64(identity.canonical_hash);
  hash.u64(identity.content_digest);
  hash.u64(identity.trust_domain_id);
  hash.u64(identity.issuer_key_id);
}

void hash_bundle_identity(HashV1 &hash,
                          const BundleIdentityV1 &identity) noexcept {
  hash_exact_identity(hash, identity.source);
  hash_exact_identity(hash, identity.dataset);
  hash_exact_identity(hash, identity.model);
  hash_exact_identity(hash, identity.oracle);
  hash_exact_identity(hash, identity.fallback);
  hash.u64(identity.model_id);
  hash.u32(identity.model_version);
  hash.u32(identity.fallback_algorithm_version);
  hash.u64(identity.fallback_algorithm_id);
  hash.u64(identity.law_generation);
  hash.u64(identity.law_digest);
}

void write_exact_identity(WireWriterV1 &writer,
                          const ExactReceiptIdentityV1 &identity) noexcept {
  writer.u64(identity.receipt_id);
  writer.u64(identity.revision);
  writer.u64(identity.canonical_hash);
  writer.u64(identity.content_digest);
  writer.u64(identity.trust_domain_id);
  writer.u64(identity.issuer_key_id);
}

void read_exact_identity(WireReaderV1 &reader,
                         ExactReceiptIdentityV1 &identity) noexcept {
  identity.receipt_id = reader.u64();
  identity.revision = reader.u64();
  identity.canonical_hash = reader.u64();
  identity.content_digest = reader.u64();
  identity.trust_domain_id = reader.u64();
  identity.issuer_key_id = reader.u64();
}

void write_bundle_identity(WireWriterV1 &writer,
                           const BundleIdentityV1 &identity) noexcept {
  write_exact_identity(writer, identity.source);
  write_exact_identity(writer, identity.dataset);
  write_exact_identity(writer, identity.model);
  write_exact_identity(writer, identity.oracle);
  write_exact_identity(writer, identity.fallback);
  writer.u64(identity.model_id);
  writer.u32(identity.model_version);
  writer.u32(identity.fallback_algorithm_version);
  writer.u64(identity.fallback_algorithm_id);
  writer.u64(identity.law_generation);
  writer.u64(identity.law_digest);
}

void read_bundle_identity(WireReaderV1 &reader,
                          BundleIdentityV1 &identity) noexcept {
  read_exact_identity(reader, identity.source);
  read_exact_identity(reader, identity.dataset);
  read_exact_identity(reader, identity.model);
  read_exact_identity(reader, identity.oracle);
  read_exact_identity(reader, identity.fallback);
  identity.model_id = reader.u64();
  identity.model_version = reader.u32();
  identity.fallback_algorithm_version = reader.u32();
  identity.fallback_algorithm_id = reader.u64();
  identity.law_generation = reader.u64();
  identity.law_digest = reader.u64();
}

void write_wire_header(WireWriterV1 &writer, const std::uint16_t kind) noexcept {
  writer.u32(kWireMagicV1);
  writer.u16(kWireVersionV1);
  writer.u16(kind);
  writer.u32(0U);
}

void seal_wire_size(WireWriterV1 &writer) noexcept {
  if (writer.failed || writer.position > std::numeric_limits<std::uint32_t>::max()) {
    writer.failed = true;
    return;
  }
  const auto size = static_cast<std::uint32_t>(writer.position);
  for (std::uint32_t byte = 0U; byte < 4U; ++byte)
    writer.image.bytes[8U + byte] =
        static_cast<std::uint8_t>(size >> (byte * 8U));
  writer.image.size = size;
}

[[nodiscard]] StatusV1 read_wire_header(WireReaderV1 &reader,
                                        const std::uint16_t kind) noexcept {
  if (reader.bytes.size() < kWireHeaderBytesV1 ||
      reader.bytes.size() > kMaximumCanonicalWireBytesV1)
    return StatusV1::MalformedWire;
  if (reader.u32() != kWireMagicV1 || reader.u16() != kWireVersionV1 ||
      reader.u16() != kind)
    return StatusV1::MalformedWire;
  const auto declared = reader.u32();
  if (reader.failed || declared < kWireHeaderBytesV1)
    return StatusV1::MalformedWire;
  if (declared < reader.bytes.size()) return StatusV1::TrailingBytes;
  if (declared != reader.bytes.size()) return StatusV1::MalformedWire;
  return StatusV1::Ready;
}

HashV1 encode_output(const InferenceOutputV1 &output) noexcept {
  HashV1 hash{};
  hash.u32(output.contract_version);
  hash.u64(output.request_id);
  hash.u64(output.input_hash);
  hash.u64(output.composition_sum_ppm);
  hash.byte(static_cast<std::uint8_t>(output.trust_state));
  hash.byte(static_cast<std::uint8_t>(output.path));
  hash.byte(output.property_count);
  for (const auto value : output.reserved0) hash.byte(value);
  hash_bundle_identity(hash, output.identity);
  hash.byte(static_cast<std::uint8_t>(output.invariants.conservation_kind));
  hash.byte(static_cast<std::uint8_t>(output.invariants.symmetry_kind));
  for (const auto value : output.invariants.reserved) hash.byte(value);
  hash.u32(output.invariants.conservation_unit_id);
  hash.u32(output.invariants.conservation_residual_ppm);
  hash.u32(output.invariants.symmetry_property_id);
  hash.u32(output.invariants.symmetry_unit_id);
  hash.u64(output.invariants.symmetry_residual);
  hash.u64(output.execution.cancellation_receipt_id);
  hash.u64(output.execution.cancellation_revision);
  hash.u64(output.execution.cancellation_digest);
  hash.u64(output.execution.cancellation_trust_domain_id);
  hash.u64(output.execution.cancellation_authority_id);
  hash.u64(output.execution.cancellation_token_epoch);
  hash.byte(output.execution.admission_cancelled);
  hash.u64(output.execution.deadline_receipt_id);
  hash.u64(output.execution.deadline_revision);
  hash.u64(output.execution.deadline_digest);
  hash.u64(output.execution.deadline_trust_domain_id);
  hash.u64(output.execution.deadline_authority_id);
  hash.u64(output.execution.deadline_tick);
  hash.byte(output.execution.admission_deadline_active);
  hash.u64(output.execution.admission_logical_tick);
  hash.u64(output.execution.resource_receipt_id);
  hash.u64(output.execution.resource_revision);
  hash.u64(output.execution.resource_digest);
  hash.u64(output.execution.resource_trust_domain_id);
  hash.u64(output.execution.resource_authority_id);
  hash.u64(output.execution.work_units_cap);
  hash.u32(output.execution.scratch_bytes_cap);
  hash.u32(output.execution.retained_bytes_cap);
  hash.u64(output.execution.work_units_used);
  hash.u32(output.execution.scratch_bytes_used);
  hash.u32(output.execution.retained_bytes_used);
  hash.u16(output.execution.worker_count);
  for (const auto value : output.execution.reserved) hash.byte(value);
  for (std::size_t i = 0U; i < output.property_count &&
                          i < kMaximumPropertiesV1;
       ++i) {
    const auto &property = output.properties[i];
    hash.u32(property.property_id);
    hash.u32(property.unit_id);
    hash.i64(property.value);
    hash.u64(property.property_uncertainty);
    hash.u32(property.composition_uncertainty_ppm);
    hash.u32(property.phase_uncertainty_ppm);
    hash.u32(property.axis_uncertainty_unit_id);
    hash.u32(property.reserved0);
    hash.u64(property.axis_uncertainty);
    hash.i64(property.oracle_lower);
    hash.i64(property.oracle_upper);
    for (const auto value : property.reserved) hash.byte(value);
  }
  for (const auto value : output.reserved) hash.u64(value);
  return hash;
}

HashV1 encode_admission(const AdmissionReceiptV1 &receipt) noexcept {
  HashV1 hash{};
  hash.u32(receipt.contract_version);
  hash.byte(static_cast<std::uint8_t>(receipt.trust_state));
  for (const auto value : receipt.reserved_trust) hash.byte(value);
  hash_bundle_identity(hash, receipt.identity);
  hash.u16(receipt.property_count);
  hash.u16(receipt.reserved0);
  for (const auto value : receipt.reserved) hash.u64(value);
  return hash;
}

template <typename Receipt>
[[nodiscard]] StatusV1 validate_receipt_header(const Receipt &receipt) noexcept {
  if (receipt.contract_version != kContractVersionV1)
    return StatusV1::UnsupportedContractVersion;
  if (receipt.canonical_size == 0U) return StatusV1::NonCanonicalSize;
  if (receipt.receipt_id == 0U || receipt.revision == 0U)
    return StatusV1::InvalidIdentifier;
  return StatusV1::Ready;
}

[[nodiscard]] StatusV1 validate_auth(const ReceiptAuthV1 &auth) noexcept {
  // This validates only the shape of externally supplied provenance.  No
  // public field in this source-local contract can upgrade it to trusted.
  if (auth.scheme != ReceiptAuthSchemeV1::RegistryAttestationV1)
    return StatusV1::UnauthenticatedReceipt;
  if (!zero_bytes(auth.reserved) || auth.trust_domain_id == 0U ||
      auth.issuer_key_id == 0U || auth.verification_revision == 0U ||
      auth.attestation_digest == 0U)
    return StatusV1::InvalidReceipt;
  return StatusV1::Ready;
}

[[nodiscard]] bool empty_unit(const UnitDefinitionV1 &unit) noexcept {
  return unit.unit_id == 0U && unit.version == 0U &&
         unit.dimension == UnitDimensionV1::Unknown && zero_bytes(unit.reserved) &&
         unit.scale_numerator == 0 && unit.scale_denominator == 0U;
}

[[nodiscard]] bool empty_property(
    const PropertyDefinitionV1 &property) noexcept {
  return property.property_id == 0U && property.unit_id == 0U &&
         property.maximum_property_uncertainty == 0U &&
         property.kind == PropertyKindV1::Density && property.required == 0U &&
         zero_bytes(property.reserved);
}

[[nodiscard]] bool empty_point(const OraclePointV1 &point) noexcept {
  return point.coordinate == 0 && point.lower == 0 && point.upper == 0;
}

[[nodiscard]] bool empty_bound(const OracleBoundV1 &bound) noexcept {
  if (bound.property_id != 0U || bound.unit_id != 0U ||
      bound.axis != ThermodynamicAxisV1::Temperature ||
      bound.kind != OracleBoundKindV1::Scalar || bound.point_count != 0U ||
      !zero_bytes(bound.reserved) || bound.domain_lower != 0 ||
      bound.domain_upper != 0 || bound.scalar_lower != 0 ||
      bound.scalar_upper != 0)
    return false;
  for (const auto &point : bound.points)
    if (!empty_point(point)) return false;
  return true;
}

[[nodiscard]] const UnitDefinitionV1 *find_unit(
    const SourceRegistryReceiptV1 &source, const std::uint32_t id) noexcept {
  for (std::size_t i = 0U; i < source.unit_count; ++i)
    if (source.units[i].unit_id == id) return &source.units[i];
  return nullptr;
}

[[nodiscard]] const PropertyDefinitionV1 *find_property(
    const ModelRegistryReceiptV1 &model, const std::uint32_t id) noexcept {
  for (std::size_t i = 0U; i < model.property_count; ++i)
    if (model.properties[i].property_id == id) return &model.properties[i];
  return nullptr;
}

[[nodiscard]] const OracleBoundV1 *find_bound(
    const OracleRegistryReceiptV1 &oracle, const std::uint32_t id) noexcept {
  for (std::size_t i = 0U; i < oracle.bound_count; ++i)
    if (oracle.bounds[i].property_id == id) return &oracle.bounds[i];
  return nullptr;
}

template <typename Receipt>
[[nodiscard]] ExactReceiptIdentityV1 exact_identity(
    const Receipt &receipt, const std::uint64_t content_digest) noexcept {
  return {.receipt_id = receipt.receipt_id,
          .revision = receipt.revision,
          .canonical_hash = receipt.canonical_hash,
          .content_digest = content_digest,
          .trust_domain_id = receipt.auth.trust_domain_id,
          .issuer_key_id = receipt.auth.issuer_key_id};
}

[[nodiscard]] BundleIdentityV1 bundle_identity(
    const SourceRegistryReceiptV1 &source,
    const DatasetRegistryReceiptV1 &dataset,
    const ModelRegistryReceiptV1 &model,
    const OracleRegistryReceiptV1 &oracle,
    const FallbackRegistryReceiptV1 &fallback) noexcept {
  return {.source = exact_identity(source, source.source_digest),
          .dataset = exact_identity(dataset, dataset.dataset_digest),
          .model = exact_identity(model, model.model_digest),
          .oracle = exact_identity(oracle, oracle.oracle_digest),
          .fallback = exact_identity(fallback, fallback.algorithm_digest),
          .model_id = model.model_id,
          .model_version = model.model_version,
          .fallback_algorithm_version = fallback.algorithm_version,
          .fallback_algorithm_id = fallback.algorithm_id,
          .law_generation = source.law_generation,
          .law_digest = source.law_digest};
}

[[nodiscard]] bool valid_exact_identity(
    const ExactReceiptIdentityV1 &identity) noexcept {
  return identity.receipt_id != 0U && identity.revision != 0U &&
         identity.canonical_hash != 0U && identity.content_digest != 0U &&
         identity.trust_domain_id != 0U && identity.issuer_key_id != 0U;
}

[[nodiscard]] bool valid_bundle_identity(
    const BundleIdentityV1 &identity) noexcept {
  if (!valid_exact_identity(identity.source) ||
      !valid_exact_identity(identity.dataset) ||
      !valid_exact_identity(identity.model) ||
      !valid_exact_identity(identity.oracle) ||
      !valid_exact_identity(identity.fallback) || identity.model_id == 0U ||
      identity.model_version == 0U || identity.fallback_algorithm_id == 0U ||
      identity.fallback_algorithm_version == 0U ||
      identity.law_generation == 0U || identity.law_digest == 0U)
    return false;
  const auto trust_domain = identity.source.trust_domain_id;
  if (identity.dataset.trust_domain_id != trust_domain ||
      identity.model.trust_domain_id != trust_domain ||
      identity.oracle.trust_domain_id != trust_domain ||
      identity.fallback.trust_domain_id != trust_domain)
    return false;
  const std::array<std::uint64_t, 5U> ids{
      identity.source.receipt_id, identity.dataset.receipt_id,
      identity.model.receipt_id, identity.oracle.receipt_id,
      identity.fallback.receipt_id};
  for (std::size_t i = 0U; i < ids.size(); ++i)
    for (std::size_t prior = 0U; prior < i; ++prior)
      if (ids[i] == ids[prior]) return false;
  return true;
}

[[nodiscard]] bool contains_element(
    const SourceRegistryReceiptV1 &source, const std::uint32_t id) noexcept {
  for (std::size_t i = 0U; i < source.element_count; ++i)
    if (source.element_ids[i] == id) return true;
  return false;
}

[[nodiscard]] bool contains_phase(const SourceRegistryReceiptV1 &source,
                                  const std::uint32_t id) noexcept {
  for (std::size_t i = 0U; i < source.phase_count; ++i)
    if (source.phase_ids[i] == id) return true;
  return false;
}

[[nodiscard]] StatusV1 validate_domain(
    const ApplicabilityDomainV1 &domain) noexcept {
  if (!zero_bytes(domain.reserved) || domain.minimum_dimension < 4U ||
      domain.maximum_dimension > 12U ||
      domain.minimum_dimension > domain.maximum_dimension ||
      domain.minimum_temperature > domain.maximum_temperature ||
      domain.minimum_pressure > domain.maximum_pressure ||
      domain.minimum_density > domain.maximum_density)
    return StatusV1::InvalidApplicability;
  if (!valid_magnitude(domain.minimum_temperature) ||
      !valid_magnitude(domain.maximum_temperature) ||
      !valid_magnitude(domain.minimum_pressure) ||
      !valid_magnitude(domain.maximum_pressure) ||
      !valid_magnitude(domain.minimum_density) ||
      !valid_magnitude(domain.maximum_density))
    return StatusV1::InvalidApplicability;
  return StatusV1::Ready;
}

[[nodiscard]] bool in_range(const std::int64_t value, const std::int64_t lower,
                            const std::int64_t upper) noexcept {
  return value >= lower && value <= upper;
}

[[nodiscard]] const QuantityV1 &quantity_for_axis(
    const ThermodynamicStateV1 &thermodynamics,
    const ThermodynamicAxisV1 axis) noexcept {
  switch (axis) {
    case ThermodynamicAxisV1::Temperature: return thermodynamics.temperature;
    case ThermodynamicAxisV1::Pressure: return thermodynamics.pressure;
    case ThermodynamicAxisV1::Density: return thermodynamics.density;
  }
  return thermodynamics.temperature;
}

[[nodiscard]] bool model_domain_contains(const ApplicabilityDomainV1 &domain,
                                         const MaterialInputV1 &input) noexcept {
  return input.thermodynamics.dimension >= domain.minimum_dimension &&
         input.thermodynamics.dimension <= domain.maximum_dimension &&
         in_range(input.thermodynamics.temperature.value,
                  domain.minimum_temperature, domain.maximum_temperature) &&
         in_range(input.thermodynamics.pressure.value,
                  domain.minimum_pressure, domain.maximum_pressure) &&
         in_range(input.thermodynamics.density.value, domain.minimum_density,
                  domain.maximum_density);
}

[[nodiscard]] std::uint64_t input_digest(const MaterialInputV1 &input) noexcept {
  HashV1 hash{};
  hash_input(hash, input);
  return hash.value;
}

[[nodiscard]] bool interpolate(const std::int64_t start_value,
                               const std::int64_t end_value,
                               const std::int64_t offset,
                               const std::int64_t span,
                               std::int64_t &output) noexcept {
  if (span <= 0 || offset < 0 || offset > span) return false;
  const auto delta = end_value - start_value;
  const auto quotient = delta / span;
  const auto remainder = delta % span;
  std::int64_t first = 0;
  std::int64_t second_product = 0;
  if (!mul_i64(quotient, offset, first) ||
      !mul_i64(remainder, offset, second_product))
    return false;
  const auto second = second_product / span;
  std::int64_t scaled = 0;
  if (!add_i64(first, second, scaled) || !add_i64(start_value, scaled, output))
    return false;
  return valid_magnitude(output);
}

[[nodiscard]] bool evaluate_bound(const OracleBoundV1 &bound,
                                  const std::int64_t axis_value,
                                  const bool clamp_to_table,
                                  std::int64_t &lower,
                                  std::int64_t &upper) noexcept {
  if (bound.kind == OracleBoundKindV1::Scalar) {
    if (!clamp_to_table &&
        !in_range(axis_value, bound.domain_lower, bound.domain_upper))
      return false;
    lower = bound.scalar_lower;
    upper = bound.scalar_upper;
    return true;
  }
  if (bound.point_count < 2U) return false;
  std::int64_t coordinate = axis_value;
  if (clamp_to_table) {
    if (coordinate < bound.points[0].coordinate)
      coordinate = bound.points[0].coordinate;
    if (coordinate > bound.points[bound.point_count - 1U].coordinate)
      coordinate = bound.points[bound.point_count - 1U].coordinate;
  } else if (!in_range(coordinate, bound.domain_lower, bound.domain_upper)) {
    return false;
  }
  std::size_t right = 1U;
  while (right < bound.point_count &&
         coordinate > bound.points[right].coordinate)
    ++right;
  if (right >= bound.point_count) return false;
  const std::size_t left = right - 1U;
  const auto &first = bound.points[left];
  const auto &second = bound.points[right];
  const auto span = second.coordinate - first.coordinate;
  const auto offset = coordinate - first.coordinate;
  if (!interpolate(first.lower, second.lower, offset, span, lower) ||
      !interpolate(first.upper, second.upper, offset, span, upper))
    return false;
  return lower <= upper;
}

[[nodiscard]] std::uint64_t symmetry_residual_units(
    const std::int64_t value, const std::int64_t lower,
    const std::int64_t upper) noexcept {
  const auto midpoint_twice = lower + upper;
  const auto value_twice = value * 2;
  const auto delta = value_twice >= midpoint_twice
                         ? value_twice - midpoint_twice
                         : midpoint_twice - value_twice;
  return magnitude(delta);
}

[[nodiscard]] bool valid_request(const InferenceRequestV1 &request) noexcept {
  return request.contract_version == kContractVersionV1 &&
         request.reserved0 == 0U && request.request_id != 0U &&
         request.logical_tick != 0U && request.allow_fallback <= 1U &&
         zero_bytes(request.reserved) &&
         request.cancellation.receipt_id != 0U &&
         request.cancellation.revision != 0U &&
         request.cancellation.receipt_digest != 0U &&
         request.cancellation.trust_domain_id != 0U &&
         request.cancellation.authority_id != 0U &&
         request.cancellation.token_epoch != 0U &&
         request.cancellation.cancelled <= 1U &&
         zero_bytes(request.cancellation.reserved) &&
         request.deadline.receipt_id != 0U &&
         request.deadline.revision != 0U &&
         request.deadline.receipt_digest != 0U &&
         request.deadline.trust_domain_id != 0U &&
         request.deadline.authority_id != 0U && request.deadline.active <= 1U &&
         zero_bytes(request.deadline.reserved) &&
         ((request.deadline.active == 0U && request.deadline.deadline_tick == 0U) ||
          (request.deadline.active == 1U && request.deadline.deadline_tick != 0U)) &&
         request.resources.receipt_id != 0U &&
         request.resources.revision != 0U &&
         request.resources.receipt_digest != 0U &&
         request.resources.trust_domain_id != 0U &&
         request.resources.authority_id != 0U &&
         request.resources.work_units_cap >= kReferenceWorkUnitsV1 &&
         request.resources.scratch_bytes_cap >= kReferenceScratchBytesV1 &&
         request.resources.retained_bytes_cap >= kReferenceScratchBytesV1 &&
         request.resources.worker_count == kReferenceWorkerCountV1 &&
         zero_bytes(request.resources.reserved);
}

[[nodiscard]] StatusV1 validate_quantity(
    const SourceRegistryReceiptV1 &source, const QuantityV1 &quantity,
    const UnitDimensionV1 expected) noexcept {
  if (!zero_bytes(quantity.reserved) || !valid_magnitude(quantity.value) ||
      quantity.uncertainty > static_cast<std::uint64_t>(
                                kMaximumEncodedMagnitudeV1))
    return StatusV1::InvalidQuantity;
  const auto *unit = find_unit(source, quantity.unit_id);
  if (unit == nullptr) return StatusV1::UnknownUnit;
  if (unit->dimension != expected || unit->scale_denominator == 0U ||
      unit->scale_numerator == 0)
    return StatusV1::InvalidUnit;
  return StatusV1::Ready;
}

} // namespace

std::uint32_t canonical_source_size(
    const SourceRegistryReceiptV1 &receipt) noexcept {
  return encode_source(receipt).size;
}

std::uint64_t canonical_source_hash(
    const SourceRegistryReceiptV1 &receipt) noexcept {
  return encode_source(receipt).value;
}

void seal_source_receipt(SourceRegistryReceiptV1 &receipt) noexcept {
  receipt.canonical_size = canonical_source_size(receipt);
  receipt.canonical_hash = canonical_source_hash(receipt);
}

StatusV1 validate_source_receipt(
    const SourceRegistryReceiptV1 &receipt) noexcept {
  const auto header = validate_receipt_header(receipt);
  if (header != StatusV1::Ready) return header;
  if (receipt.element_count == 0U || receipt.phase_count == 0U ||
      receipt.unit_count == 0U || receipt.element_count > kMaximumElementsV1 ||
      receipt.phase_count > kMaximumPhasesV1 || receipt.unit_count > kMaximumUnitsV1)
    return StatusV1::CapacityExceeded;
  if (receipt.reserved0 != 0U || !zero_u64(receipt.reserved))
    return StatusV1::ReservedNonZero;
  if (receipt.source_digest == 0U || receipt.law_digest == 0U ||
      receipt.law_generation == 0U)
    return StatusV1::InvalidIdentifier;
  const auto auth = validate_auth(receipt.auth);
  if (auth != StatusV1::Ready) return auth;
  if (receipt.canonical_size != canonical_source_size(receipt) ||
      receipt.canonical_size == 0U)
    return StatusV1::NonCanonicalSize;
  if (receipt.canonical_hash != canonical_source_hash(receipt))
    return StatusV1::NonCanonicalHash;
  for (std::size_t i = 0U; i < receipt.element_count; ++i) {
    if (receipt.element_ids[i] == 0U ||
        (i > 0U && receipt.element_ids[i - 1U] >= receipt.element_ids[i]))
      return StatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t i = receipt.element_count; i < kMaximumElementsV1; ++i)
    if (receipt.element_ids[i] != 0U) return StatusV1::ReservedNonZero;
  for (std::size_t i = 0U; i < receipt.phase_count; ++i) {
    if (receipt.phase_ids[i] == 0U ||
        (i > 0U && receipt.phase_ids[i - 1U] >= receipt.phase_ids[i]))
      return StatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t i = receipt.phase_count; i < kMaximumPhasesV1; ++i)
    if (receipt.phase_ids[i] != 0U) return StatusV1::ReservedNonZero;
  for (std::size_t i = 0U; i < receipt.unit_count; ++i) {
    const auto &unit = receipt.units[i];
    if (unit.unit_id == 0U || unit.version == 0U ||
        (i > 0U && receipt.units[i - 1U].unit_id >= unit.unit_id) ||
        !valid_unit_dimension(unit.dimension) || !zero_bytes(unit.reserved) ||
        unit.scale_numerator <= 0 || unit.scale_denominator == 0U)
      return StatusV1::InvalidUnit;
  }
  for (std::size_t i = receipt.unit_count; i < kMaximumUnitsV1; ++i)
    if (!empty_unit(receipt.units[i])) return StatusV1::ReservedNonZero;
  return StatusV1::ProposalReady;
}

std::uint32_t canonical_dataset_size(
    const DatasetRegistryReceiptV1 &receipt) noexcept {
  return encode_dataset(receipt).size;
}

std::uint64_t canonical_dataset_hash(
    const DatasetRegistryReceiptV1 &receipt) noexcept {
  return encode_dataset(receipt).value;
}

void seal_dataset_receipt(DatasetRegistryReceiptV1 &receipt) noexcept {
  receipt.canonical_size = canonical_dataset_size(receipt);
  receipt.canonical_hash = canonical_dataset_hash(receipt);
}

StatusV1 validate_dataset_receipt(
    const DatasetRegistryReceiptV1 &receipt) noexcept {
  const auto header = validate_receipt_header(receipt);
  if (header != StatusV1::Ready) return header;
  if (receipt.source_receipt_id == 0U || receipt.source_receipt_revision == 0U ||
      receipt.source_receipt_hash == 0U || receipt.source_content_digest == 0U ||
      receipt.law_generation == 0U ||
      receipt.law_digest == 0U || receipt.dataset_digest == 0U ||
      receipt.schema_digest == 0U ||
      receipt.sample_count == 0U || receipt.sample_count > kMaximumDatasetSamplesV1 ||
      receipt.feature_count == 0U ||
      receipt.feature_count > kMaximumDatasetFeaturesV1)
    return StatusV1::InvalidReceipt;
  if (receipt.reserved0 != 0U || !zero_u64(receipt.reserved))
    return StatusV1::ReservedNonZero;
  const auto auth = validate_auth(receipt.auth);
  if (auth != StatusV1::Ready) return auth;
  if (receipt.canonical_size != canonical_dataset_size(receipt))
    return StatusV1::NonCanonicalSize;
  if (receipt.canonical_hash != canonical_dataset_hash(receipt))
    return StatusV1::NonCanonicalHash;
  return StatusV1::ProposalReady;
}

std::uint32_t canonical_model_size(
    const ModelRegistryReceiptV1 &receipt) noexcept {
  return encode_model(receipt).size;
}

std::uint64_t canonical_model_hash(
    const ModelRegistryReceiptV1 &receipt) noexcept {
  return encode_model(receipt).value;
}

void seal_model_receipt(ModelRegistryReceiptV1 &receipt) noexcept {
  receipt.canonical_size = canonical_model_size(receipt);
  receipt.canonical_hash = canonical_model_hash(receipt);
}

StatusV1 validate_model_receipt(
    const ModelRegistryReceiptV1 &receipt) noexcept {
  const auto header = validate_receipt_header(receipt);
  if (header != StatusV1::Ready) return header;
  if (receipt.source_receipt_id == 0U || receipt.source_receipt_revision == 0U ||
      receipt.source_receipt_hash == 0U || receipt.source_content_digest == 0U ||
      receipt.dataset_receipt_id == 0U || receipt.dataset_receipt_revision == 0U ||
      receipt.dataset_receipt_hash == 0U || receipt.dataset_content_digest == 0U ||
      receipt.oracle_receipt_id == 0U || receipt.oracle_receipt_revision == 0U ||
      receipt.oracle_receipt_hash == 0U || receipt.oracle_content_digest == 0U ||
      receipt.law_generation == 0U ||
      receipt.law_digest == 0U || receipt.model_id == 0U ||
      receipt.model_version == 0U || receipt.model_digest == 0U ||
      receipt.fallback_receipt_id == 0U ||
      receipt.fallback_receipt_revision == 0U ||
      receipt.fallback_receipt_hash == 0U ||
      receipt.fallback_algorithm_id == 0U ||
      receipt.fallback_algorithm_version == 0U ||
      receipt.fallback_algorithm_digest == 0U)
    return StatusV1::InvalidIdentifier;
  if (receipt.property_count == 0U ||
      receipt.property_count > kMaximumPropertiesV1 ||
      receipt.conservation_kind !=
          ConservationInvariantKindV1::CompositionClosurePpm ||
      receipt.symmetry_kind !=
          SymmetryInvariantKindV1::OracleIntervalMidpointReflection ||
      receipt.conservation_unit_id == 0U ||
      receipt.conservation_tolerance_ppm > kCompositionScalePpmV1 ||
      receipt.symmetry_property_id == 0U || receipt.symmetry_unit_id == 0U ||
      receipt.symmetry_tolerance >
          static_cast<std::uint64_t>(kMaximumEncodedMagnitudeV1) ||
      receipt.reserved_fallback != 0U || receipt.reserved0 != 0U ||
      !zero_u64(receipt.reserved))
    return StatusV1::InvalidReceipt;
  const auto domain = validate_domain(receipt.domain);
  if (domain != StatusV1::Ready) return domain;
  const auto auth = validate_auth(receipt.auth);
  if (auth != StatusV1::Ready) return auth;
  if (receipt.canonical_size != canonical_model_size(receipt))
    return StatusV1::NonCanonicalSize;
  if (receipt.canonical_hash != canonical_model_hash(receipt))
    return StatusV1::NonCanonicalHash;
  for (std::size_t i = 0U; i < receipt.property_count; ++i) {
    const auto &property = receipt.properties[i];
    if (property.property_id == 0U || property.unit_id == 0U ||
        property.maximum_property_uncertainty == 0U ||
        property.maximum_property_uncertainty >
            static_cast<std::uint64_t>(kMaximumEncodedMagnitudeV1) ||
        (i > 0U && receipt.properties[i - 1U].property_id >=
                        property.property_id) ||
        !valid_property_kind(property.kind) || property.required != 1U ||
        !zero_bytes(property.reserved))
      return StatusV1::InvalidReceipt;
  }
  const auto *symmetry = find_property(receipt, receipt.symmetry_property_id);
  if (symmetry == nullptr || symmetry->unit_id != receipt.symmetry_unit_id)
    return StatusV1::InvalidReceipt;
  for (std::size_t i = receipt.property_count; i < kMaximumPropertiesV1; ++i)
    if (!empty_property(receipt.properties[i])) return StatusV1::ReservedNonZero;
  return StatusV1::ProposalReady;
}

std::uint32_t canonical_oracle_size(
    const OracleRegistryReceiptV1 &receipt) noexcept {
  return encode_oracle(receipt).size;
}

std::uint64_t canonical_oracle_hash(
    const OracleRegistryReceiptV1 &receipt) noexcept {
  return encode_oracle(receipt).value;
}

void seal_oracle_receipt(OracleRegistryReceiptV1 &receipt) noexcept {
  receipt.canonical_size = canonical_oracle_size(receipt);
  receipt.canonical_hash = canonical_oracle_hash(receipt);
}

StatusV1 validate_oracle_receipt(
    const OracleRegistryReceiptV1 &receipt) noexcept {
  const auto header = validate_receipt_header(receipt);
  if (header != StatusV1::Ready) return header;
  if (receipt.source_receipt_id == 0U || receipt.source_receipt_revision == 0U ||
      receipt.source_receipt_hash == 0U || receipt.source_content_digest == 0U ||
      receipt.law_generation == 0U ||
      receipt.law_digest == 0U || receipt.oracle_digest == 0U ||
      receipt.bound_count == 0U ||
      receipt.bound_count > kMaximumOracleBoundsV1 || receipt.reserved0 != 0U ||
      !zero_u64(receipt.reserved))
    return StatusV1::InvalidOracle;
  const auto auth = validate_auth(receipt.auth);
  if (auth != StatusV1::Ready) return auth;
  if (receipt.canonical_size != canonical_oracle_size(receipt))
    return StatusV1::NonCanonicalSize;
  if (receipt.canonical_hash != canonical_oracle_hash(receipt))
    return StatusV1::NonCanonicalHash;
  bool has_scalar = false;
  bool has_table = false;
  for (std::size_t i = 0U; i < receipt.bound_count; ++i) {
    const auto &bound = receipt.bounds[i];
    if (bound.property_id == 0U || bound.unit_id == 0U ||
        (i > 0U && receipt.bounds[i - 1U].property_id >= bound.property_id) ||
        !valid_axis(bound.axis) || !valid_bound_kind(bound.kind) ||
        !zero_bytes(bound.reserved) || bound.domain_lower > bound.domain_upper)
      return StatusV1::InvalidOracle;
    if (!valid_magnitude(bound.domain_lower) ||
        !valid_magnitude(bound.domain_upper))
      return StatusV1::InvalidOracle;
    if (bound.kind == OracleBoundKindV1::Scalar) {
      has_scalar = true;
      if (bound.point_count != 0U || bound.scalar_lower > bound.scalar_upper ||
          !valid_magnitude(bound.scalar_lower) ||
          !valid_magnitude(bound.scalar_upper))
        return StatusV1::InvalidOracle;
      for (const auto &point : bound.points)
        if (!empty_point(point)) return StatusV1::ReservedNonZero;
    } else {
      has_table = true;
      if (bound.point_count < 2U || bound.point_count > kMaximumOraclePointsV1 ||
          bound.scalar_lower != 0 || bound.scalar_upper != 0 ||
          bound.points[0].coordinate != bound.domain_lower ||
          bound.points[bound.point_count - 1U].coordinate != bound.domain_upper)
        return StatusV1::InvalidOracle;
      for (std::size_t point = 0U; point < bound.point_count; ++point) {
        const auto &value = bound.points[point];
        if (!valid_magnitude(value.coordinate) || !valid_magnitude(value.lower) ||
            !valid_magnitude(value.upper) || value.lower > value.upper ||
            (point > 0U && bound.points[point - 1U].coordinate >=
                               value.coordinate))
          return StatusV1::InvalidOracle;
      }
      for (std::size_t point = bound.point_count; point < kMaximumOraclePointsV1;
           ++point)
        if (!empty_point(bound.points[point])) return StatusV1::ReservedNonZero;
    }
  }
  for (std::size_t i = receipt.bound_count; i < kMaximumOracleBoundsV1; ++i)
    if (!empty_bound(receipt.bounds[i])) return StatusV1::ReservedNonZero;
  if (!has_scalar || !has_table) return StatusV1::MissingOracleBound;
  return StatusV1::ProposalReady;
}

std::uint32_t canonical_fallback_size(
    const FallbackRegistryReceiptV1 &receipt) noexcept {
  return encode_fallback(receipt).size;
}

std::uint64_t canonical_fallback_hash(
    const FallbackRegistryReceiptV1 &receipt) noexcept {
  return encode_fallback(receipt).value;
}

void seal_fallback_receipt(FallbackRegistryReceiptV1 &receipt) noexcept {
  receipt.canonical_size = canonical_fallback_size(receipt);
  receipt.canonical_hash = canonical_fallback_hash(receipt);
}

StatusV1 validate_fallback_receipt(
    const FallbackRegistryReceiptV1 &receipt) noexcept {
  const auto header = validate_receipt_header(receipt);
  if (header != StatusV1::Ready) return header;
  if (receipt.source_receipt_id == 0U || receipt.source_receipt_revision == 0U ||
      receipt.source_receipt_hash == 0U || receipt.source_content_digest == 0U ||
      receipt.oracle_receipt_id == 0U || receipt.oracle_receipt_revision == 0U ||
      receipt.oracle_receipt_hash == 0U || receipt.oracle_content_digest == 0U ||
      receipt.law_generation == 0U || receipt.law_digest == 0U ||
      receipt.algorithm_id == 0U || receipt.algorithm_version == 0U ||
      receipt.algorithm_digest == 0U || receipt.reserved0 != 0U ||
      !zero_bytes(receipt.reserved1) || !zero_u64(receipt.reserved) ||
      receipt.available > 1U || receipt.revoked > 1U)
    return StatusV1::InvalidFallback;
  if (receipt.algorithm_id != kReferenceFallbackAlgorithmIdV1 ||
      receipt.algorithm_version != kReferenceFallbackAlgorithmVersionV1 ||
      receipt.algorithm_digest != kReferenceFallbackContractDigestV1)
    return StatusV1::InvalidFallback;
  const auto auth = validate_auth(receipt.auth);
  if (auth != StatusV1::Ready) return auth;
  if (receipt.canonical_size != canonical_fallback_size(receipt))
    return StatusV1::NonCanonicalSize;
  if (receipt.canonical_hash != canonical_fallback_hash(receipt))
    return StatusV1::NonCanonicalHash;
  if (receipt.available != 1U || receipt.revoked != 0U ||
      receipt.removal_generation != 0U)
    return StatusV1::FallbackRevoked;
  return StatusV1::ProposalReady;
}

StatusV1 validate_registry_bundle(
    const SourceRegistryReceiptV1 &source,
    const DatasetRegistryReceiptV1 &dataset,
    const ModelRegistryReceiptV1 &model,
    const OracleRegistryReceiptV1 &oracle,
    const FallbackRegistryReceiptV1 &fallback) noexcept {
  const auto source_status = validate_source_receipt(source);
  if (source_status != StatusV1::ProposalReady) return source_status;
  const auto dataset_status = validate_dataset_receipt(dataset);
  if (dataset_status != StatusV1::ProposalReady) return dataset_status;
  const auto model_status = validate_model_receipt(model);
  if (model_status != StatusV1::ProposalReady) return model_status;
  const auto oracle_status = validate_oracle_receipt(oracle);
  if (oracle_status != StatusV1::ProposalReady) return oracle_status;
  const auto fallback_status = validate_fallback_receipt(fallback);
  if (fallback_status != StatusV1::ProposalReady) return fallback_status;
  if (dataset.source_receipt_id != source.receipt_id ||
      dataset.source_receipt_revision != source.revision ||
      dataset.source_receipt_hash != source.canonical_hash ||
      dataset.source_content_digest != source.source_digest ||
      model.source_receipt_id != source.receipt_id ||
      model.source_receipt_revision != source.revision ||
      model.source_receipt_hash != source.canonical_hash ||
      model.source_content_digest != source.source_digest ||
      model.dataset_receipt_id != dataset.receipt_id ||
      model.dataset_receipt_revision != dataset.revision ||
      model.dataset_receipt_hash != dataset.canonical_hash ||
      model.dataset_content_digest != dataset.dataset_digest ||
      model.oracle_receipt_id != oracle.receipt_id ||
      model.oracle_receipt_revision != oracle.revision ||
      model.oracle_receipt_hash != oracle.canonical_hash ||
      model.oracle_content_digest != oracle.oracle_digest ||
      dataset.law_generation != source.law_generation ||
      model.law_generation != source.law_generation ||
      dataset.law_digest != source.law_digest ||
      model.law_digest != source.law_digest ||
      oracle.source_receipt_id != source.receipt_id ||
      oracle.source_receipt_revision != source.revision ||
      oracle.source_receipt_hash != source.canonical_hash ||
      oracle.source_content_digest != source.source_digest ||
      oracle.law_generation != source.law_generation ||
      oracle.law_digest != source.law_digest ||
      fallback.source_receipt_id != source.receipt_id ||
      fallback.source_receipt_revision != source.revision ||
      fallback.source_receipt_hash != source.canonical_hash ||
      fallback.source_content_digest != source.source_digest ||
      fallback.oracle_receipt_id != oracle.receipt_id ||
      fallback.oracle_receipt_revision != oracle.revision ||
      fallback.oracle_receipt_hash != oracle.canonical_hash ||
      fallback.oracle_content_digest != oracle.oracle_digest ||
      fallback.law_generation != source.law_generation ||
      fallback.law_digest != source.law_digest ||
      model.fallback_receipt_id != fallback.receipt_id ||
      model.fallback_receipt_revision != fallback.revision ||
      model.fallback_receipt_hash != fallback.canonical_hash ||
      model.fallback_algorithm_id != fallback.algorithm_id ||
      model.fallback_algorithm_version != fallback.algorithm_version ||
      model.fallback_algorithm_digest != fallback.algorithm_digest)
    return StatusV1::ReceiptKindMismatch;
  const auto trust_domain = source.auth.trust_domain_id;
  if (dataset.auth.trust_domain_id != trust_domain ||
      model.auth.trust_domain_id != trust_domain ||
      oracle.auth.trust_domain_id != trust_domain ||
      fallback.auth.trust_domain_id != trust_domain)
    return StatusV1::ReceiptKindMismatch;
  if (!valid_bundle_identity(
          bundle_identity(source, dataset, model, oracle, fallback)))
    return StatusV1::ReceiptKindMismatch;
  for (std::size_t i = 0U; i < model.property_count; ++i) {
    const auto &property = model.properties[i];
    const auto *unit = find_unit(source, property.unit_id);
    const auto *bound = find_bound(oracle, property.property_id);
    if (unit == nullptr || bound == nullptr) return StatusV1::MissingOracleBound;
    if (bound->unit_id != property.unit_id) return StatusV1::InvalidOracle;
  }
  const auto *conservation_unit = find_unit(source, model.conservation_unit_id);
  if (conservation_unit == nullptr ||
      conservation_unit->dimension != UnitDimensionV1::FractionPpm)
    return StatusV1::InvalidUnit;
  for (std::size_t i = 0U; i < oracle.bound_count; ++i)
    if (find_property(model, oracle.bounds[i].property_id) == nullptr)
      return StatusV1::InvalidOracle;
  return StatusV1::ProposalReady;
}

std::uint32_t canonical_admission_size(
    const AdmissionReceiptV1 &receipt) noexcept {
  return encode_admission(receipt).size;
}

std::uint64_t canonical_admission_hash(
    const AdmissionReceiptV1 &receipt) noexcept {
  return encode_admission(receipt).value;
}

StatusV1 validate_admission_receipt(
    const AdmissionReceiptV1 &receipt) noexcept {
  if (receipt.contract_version != kContractVersionV1)
    return StatusV1::UnsupportedContractVersion;
  if (receipt.trust_state != TrustStateV1::UnverifiedProposal ||
      !zero_bytes(receipt.reserved_trust) ||
      !valid_bundle_identity(receipt.identity) || receipt.property_count == 0U ||
      receipt.property_count > kMaximumPropertiesV1 || receipt.reserved0 != 0U ||
      !zero_u64(receipt.reserved))
    return StatusV1::InvalidReceipt;
  if (receipt.canonical_size != canonical_admission_size(receipt))
    return StatusV1::NonCanonicalSize;
  if (receipt.canonical_hash != canonical_admission_hash(receipt))
    return StatusV1::NonCanonicalHash;
  return StatusV1::ExternalTrustRequired;
}

StatusV1 admit_registry_bundle(
    const SourceRegistryReceiptV1 &source,
    const DatasetRegistryReceiptV1 &dataset,
    const ModelRegistryReceiptV1 &model,
    const OracleRegistryReceiptV1 &oracle,
    const FallbackRegistryReceiptV1 &fallback,
    AdmissionReceiptV1 &output) noexcept {
  const auto status =
      validate_registry_bundle(source, dataset, model, oracle, fallback);
  if (status != StatusV1::ProposalReady) return status;
  AdmissionReceiptV1 candidate{};
  candidate.trust_state = TrustStateV1::UnverifiedProposal;
  candidate.identity = bundle_identity(source, dataset, model, oracle, fallback);
  candidate.property_count = model.property_count;
  candidate.canonical_size = canonical_admission_size(candidate);
  candidate.canonical_hash = canonical_admission_hash(candidate);
  output = candidate;
  return StatusV1::ProposalReady;
}

StatusV1 validate_material_input(const SourceRegistryReceiptV1 &source,
                                 const ModelRegistryReceiptV1 &model,
                                 const MaterialInputV1 &input) noexcept {
  const auto source_status = validate_source_receipt(source);
  if (source_status != StatusV1::ProposalReady) return source_status;
  const auto model_status = validate_model_receipt(model);
  if (model_status != StatusV1::ProposalReady) return model_status;
  if (model.source_receipt_id != source.receipt_id ||
      model.law_generation != source.law_generation ||
      model.law_digest != source.law_digest)
    return StatusV1::ReceiptKindMismatch;
  for (std::size_t property = 0U; property < model.property_count; ++property)
    if (find_unit(source, model.properties[property].unit_id) == nullptr)
      return StatusV1::UnknownUnit;
  if (input.composition.component_count == 0U ||
      input.composition.component_count > kMaximumElementsV1 ||
      input.composition.reserved0 != 0U)
    return StatusV1::InvalidComposition;
  const auto *composition_unit = find_unit(source, input.composition.fraction_unit_id);
  if (composition_unit == nullptr) return StatusV1::UnknownUnit;
  if (composition_unit->dimension != UnitDimensionV1::FractionPpm)
    return StatusV1::InvalidUnit;
  std::uint64_t fraction_sum = 0U;
  std::uint64_t fraction_uncertainty_sum = 0U;
  for (std::size_t i = 0U; i < input.composition.component_count; ++i) {
    const auto &component = input.composition.components[i];
    if (component.element_id == 0U ||
        (i > 0U && input.composition.components[i - 1U].element_id >=
                       component.element_id) ||
        !contains_element(source, component.element_id) ||
        component.fraction_ppm == 0U ||
        component.fraction_ppm > kCompositionScalePpmV1 ||
        component.uncertainty_ppm > kMaximumUncertaintyPpmV1 ||
        component.reserved != 0U)
      return contains_element(source, component.element_id)
                     ? StatusV1::InvalidComposition
                     : StatusV1::UnknownElement;
    fraction_sum += component.fraction_ppm;
    fraction_uncertainty_sum += component.uncertainty_ppm;
  }
  for (std::size_t i = input.composition.component_count;
       i < kMaximumElementsV1; ++i) {
    const auto &component = input.composition.components[i];
    if (component.element_id != 0U || component.fraction_ppm != 0U ||
        component.uncertainty_ppm != 0U || component.reserved != 0U)
      return StatusV1::ReservedNonZero;
  }
  const auto composition_residual =
      fraction_sum >= kCompositionScalePpmV1
          ? fraction_sum - kCompositionScalePpmV1
          : kCompositionScalePpmV1 - fraction_sum;
  if (composition_residual > fraction_uncertainty_sum ||
      composition_residual > model.conservation_tolerance_ppm)
    return StatusV1::InvalidComposition;
  const auto *phase_unit = find_unit(source, input.phase.fraction_unit_id);
  if (phase_unit == nullptr || phase_unit->dimension != UnitDimensionV1::FractionPpm)
    return StatusV1::InvalidUnit;
  if (!valid_phase_kind(input.phase.kind) || input.phase.phase_id == 0U ||
      !contains_phase(source, input.phase.phase_id) ||
      input.phase.law_generation != source.law_generation ||
      input.phase.fraction_ppm != kCompositionScalePpmV1 ||
      input.phase.uncertainty_ppm > kMaximumUncertaintyPpmV1 ||
      !zero_bytes(input.phase.reserved))
    return contains_phase(source, input.phase.phase_id)
               ? StatusV1::InvalidPhase
               : StatusV1::UnknownPhase;
  if (input.thermodynamics.dimension < 4U ||
      input.thermodynamics.dimension > 12U ||
      !zero_bytes(input.thermodynamics.reserved))
    return StatusV1::InvalidQuantity;
  const auto temperature = validate_quantity(
      source, input.thermodynamics.temperature,
      UnitDimensionV1::TemperatureMicroKelvin);
  if (temperature != StatusV1::Ready) return temperature;
  const auto pressure = validate_quantity(
      source, input.thermodynamics.pressure,
      UnitDimensionV1::PressureMicroPascal);
  if (pressure != StatusV1::Ready) return pressure;
  return validate_quantity(source, input.thermodynamics.density,
                           UnitDimensionV1::DensityMicroKilogramPerMetre3);
}

std::uint64_t canonical_material_input_hash(
    const MaterialInputV1 &input) noexcept {
  return input_digest(input);
}

StatusV1 infer_material_candidate(
    const SourceRegistryReceiptV1 &source,
    const DatasetRegistryReceiptV1 &dataset,
    const ModelRegistryReceiptV1 &model,
    const OracleRegistryReceiptV1 &oracle,
    const FallbackRegistryReceiptV1 &fallback,
    const MaterialInputV1 &input,
    const InferenceRequestV1 &request, InferenceOutputV1 &output) noexcept {
  if (request.contract_version != kContractVersionV1)
    return StatusV1::UnsupportedContractVersion;
  if (!valid_request(request)) return StatusV1::InvalidRequest;
  if (request.cancellation.cancelled != 0U) return StatusV1::Cancelled;
  if (request.deadline.active != 0U &&
      request.logical_tick > request.deadline.deadline_tick)
    return StatusV1::DeadlineExceeded;
  const auto bundle =
      validate_registry_bundle(source, dataset, model, oracle, fallback);
  if (bundle != StatusV1::ProposalReady) return bundle;
  const auto trust_domain = source.auth.trust_domain_id;
  if (request.cancellation.trust_domain_id != trust_domain ||
      request.deadline.trust_domain_id != trust_domain ||
      request.resources.trust_domain_id != trust_domain)
    return StatusV1::InvalidResourceReceipt;
  const auto input_status = validate_material_input(source, model, input);
  if (input_status != StatusV1::Ready) return input_status;
  const auto required_work =
      kReferenceWorkUnitsV1 + static_cast<std::uint64_t>(model.property_count) *
                                 128U;
  if (required_work > request.resources.work_units_cap)
    return StatusV1::ResourceExceeded;
  if (kReferenceScratchBytesUsedV1 > request.resources.scratch_bytes_cap ||
      kReferenceRetainedBytesUsedV1 > request.resources.retained_bytes_cap)
    return StatusV1::ResourceExceeded;

  InferenceOutputV1 candidate{};
  candidate.request_id = request.request_id;
  candidate.input_hash = input_digest(input);
  candidate.trust_state = TrustStateV1::UnverifiedProposal;
  candidate.property_count = static_cast<std::uint8_t>(model.property_count);
  candidate.identity = bundle_identity(source, dataset, model, oracle, fallback);
  candidate.execution = {
      .cancellation_receipt_id = request.cancellation.receipt_id,
      .cancellation_revision = request.cancellation.revision,
      .cancellation_digest = request.cancellation.receipt_digest,
      .cancellation_trust_domain_id = request.cancellation.trust_domain_id,
      .cancellation_authority_id = request.cancellation.authority_id,
      .cancellation_token_epoch = request.cancellation.token_epoch,
      .admission_cancelled = request.cancellation.cancelled,
      .deadline_receipt_id = request.deadline.receipt_id,
      .deadline_revision = request.deadline.revision,
      .deadline_digest = request.deadline.receipt_digest,
      .deadline_trust_domain_id = request.deadline.trust_domain_id,
      .deadline_authority_id = request.deadline.authority_id,
      .deadline_tick = request.deadline.deadline_tick,
      .admission_deadline_active = request.deadline.active,
      .admission_logical_tick = request.logical_tick,
      .resource_receipt_id = request.resources.receipt_id,
      .resource_revision = request.resources.revision,
      .resource_digest = request.resources.receipt_digest,
      .resource_trust_domain_id = request.resources.trust_domain_id,
      .resource_authority_id = request.resources.authority_id,
      .work_units_cap = request.resources.work_units_cap,
      .scratch_bytes_cap = request.resources.scratch_bytes_cap,
      .retained_bytes_cap = request.resources.retained_bytes_cap,
      .work_units_used = required_work,
      .scratch_bytes_used = kReferenceScratchBytesUsedV1,
      .retained_bytes_used = kReferenceRetainedBytesUsedV1,
      .worker_count = kReferenceWorkerCountV1,
      .reserved = {}};
  const auto digest = input_digest(input);
  bool use_fallback = !model_domain_contains(model.domain, input);
  if (use_fallback && request.allow_fallback == 0U)
    return StatusV1::OutOfDomain;
  std::uint64_t composition_uncertainty = 0U;
  std::uint64_t composition_sum = 0U;
  for (std::size_t i = 0U; i < input.composition.component_count; ++i)
  {
    composition_uncertainty +=
        input.composition.components[i].uncertainty_ppm;
    composition_sum += input.composition.components[i].fraction_ppm;
  }
  const auto composition_residual =
      composition_sum >= kCompositionScalePpmV1
          ? composition_sum - kCompositionScalePpmV1
          : kCompositionScalePpmV1 - composition_sum;
  candidate.composition_sum_ppm = composition_sum;
  std::uint64_t symmetry_residual = 0U;
  for (std::size_t i = 0U; i < model.property_count; ++i) {
    const auto &definition = model.properties[i];
    const auto *bound = find_bound(oracle, definition.property_id);
    if (bound == nullptr) return StatusV1::MissingOracleBound;
    const auto &axis_quantity =
        quantity_for_axis(input.thermodynamics, bound->axis);
    std::int64_t lower = 0;
    std::int64_t upper = 0;
    if (!evaluate_bound(*bound, axis_quantity.value, use_fallback, lower,
                        upper)) {
      if (request.allow_fallback == 0U) return StatusV1::OutOfDomain;
      use_fallback = true;
      if (!evaluate_bound(*bound, axis_quantity.value, true, lower, upper))
        return StatusV1::OutOfDomain;
    }
    if (lower > upper) return StatusV1::InvalidOracle;
    const auto width = upper - lower;
    const auto midpoint = lower + width / 2;
    std::int64_t value = midpoint;
    if (!use_fallback) {
      const auto quantum = width / 8;
      const auto selector = static_cast<std::int64_t>((digest +
                                                       definition.property_id) %
                                                      5U);
      const auto signed_selector = selector - 2;
      std::int64_t offset = 0;
      if (!mul_i64(quantum, signed_selector, offset) ||
          !add_i64(midpoint, offset, value))
        return StatusV1::InvalidOracle;
      if (value < lower) value = lower;
      if (value > upper) value = upper;
    }
    if (definition.property_id == model.symmetry_property_id)
      symmetry_residual = symmetry_residual_units(value, lower, upper);
    std::uint64_t property_uncertainty = magnitude(width) / 16U;
    if (property_uncertainty == 0U) property_uncertainty = 1U;
    if (property_uncertainty > definition.maximum_property_uncertainty)
      return StatusV1::UncertaintyExceeded;
    candidate.properties[i] = {
        .property_id = definition.property_id,
        .unit_id = definition.unit_id,
        .value = value,
        .property_uncertainty = property_uncertainty,
        .composition_uncertainty_ppm =
            static_cast<std::uint32_t>(composition_uncertainty),
        .phase_uncertainty_ppm = input.phase.uncertainty_ppm,
        .axis_uncertainty_unit_id = axis_quantity.unit_id,
        .reserved0 = 0U,
        .axis_uncertainty = axis_quantity.uncertainty,
        .oracle_lower = lower,
        .oracle_upper = upper,
        .reserved = {}};
  }
  candidate.path = use_fallback ? InferencePathV1::DeterministicFallback
                                : InferencePathV1::SurrogateStub;
  candidate.invariants = {
      .conservation_kind = model.conservation_kind,
      .symmetry_kind = model.symmetry_kind,
      .reserved = {},
      .conservation_unit_id = model.conservation_unit_id,
      .conservation_residual_ppm =
          static_cast<std::uint32_t>(composition_residual),
      .symmetry_property_id = model.symmetry_property_id,
      .symmetry_unit_id = model.symmetry_unit_id,
      .symmetry_residual = symmetry_residual};
  if (composition_residual > model.conservation_tolerance_ppm)
    return StatusV1::ConservationResidualExceeded;
  if (symmetry_residual > model.symmetry_tolerance)
    return StatusV1::SymmetryResidualExceeded;
  candidate.canonical_size = canonical_output_size(candidate);
  candidate.canonical_hash = canonical_output_hash(candidate);
  const auto output_status = validate_output(candidate);
  if (output_status != StatusV1::ProposalReady) return output_status;
  output = candidate;
  return StatusV1::ProposalReady;
}

std::uint32_t canonical_output_size(
    const InferenceOutputV1 &output) noexcept {
  return encode_output(output).size;
}

std::uint64_t canonical_output_hash(
    const InferenceOutputV1 &output) noexcept {
  return encode_output(output).value;
}

StatusV1 validate_output(const InferenceOutputV1 &output) noexcept {
  if (output.contract_version != kContractVersionV1)
    return StatusV1::UnsupportedContractVersion;
  if (output.request_id == 0U || output.input_hash == 0U ||
      output.composition_sum_ppm == 0U ||
      output.trust_state != TrustStateV1::UnverifiedProposal ||
      !valid_path(output.path) || output.property_count == 0U ||
      output.property_count > kMaximumPropertiesV1 ||
      !valid_bundle_identity(output.identity) ||
      output.invariants.conservation_kind !=
          ConservationInvariantKindV1::CompositionClosurePpm ||
      output.invariants.symmetry_kind !=
          SymmetryInvariantKindV1::OracleIntervalMidpointReflection ||
      !zero_bytes(output.invariants.reserved) ||
      output.invariants.conservation_unit_id == 0U ||
      output.invariants.conservation_residual_ppm > kCompositionScalePpmV1 ||
      output.invariants.symmetry_property_id == 0U ||
      output.invariants.symmetry_unit_id == 0U ||
      output.invariants.symmetry_residual >
          static_cast<std::uint64_t>(kMaximumEncodedMagnitudeV1) ||
      output.execution.cancellation_receipt_id == 0U ||
      output.execution.cancellation_revision == 0U ||
      output.execution.cancellation_digest == 0U ||
      output.execution.cancellation_trust_domain_id == 0U ||
      output.execution.cancellation_authority_id == 0U ||
      output.execution.cancellation_token_epoch == 0U ||
      output.execution.admission_cancelled != 0U ||
      output.execution.deadline_receipt_id == 0U ||
      output.execution.deadline_revision == 0U ||
      output.execution.deadline_digest == 0U ||
      output.execution.deadline_trust_domain_id == 0U ||
      output.execution.deadline_authority_id == 0U ||
      output.execution.admission_deadline_active > 1U ||
      output.execution.admission_logical_tick == 0U ||
      output.execution.resource_receipt_id == 0U ||
      output.execution.resource_revision == 0U ||
      output.execution.resource_digest == 0U ||
      output.execution.resource_trust_domain_id == 0U ||
      output.execution.resource_authority_id == 0U ||
      output.execution.work_units_cap < output.execution.work_units_used ||
      output.execution.scratch_bytes_cap < output.execution.scratch_bytes_used ||
      output.execution.retained_bytes_cap <
          output.execution.retained_bytes_used ||
      output.execution.work_units_used < kReferenceWorkUnitsV1 ||
      output.execution.scratch_bytes_used != kReferenceScratchBytesUsedV1 ||
      output.execution.retained_bytes_used != kReferenceRetainedBytesUsedV1 ||
      output.execution.worker_count != kReferenceWorkerCountV1 ||
      !zero_bytes(output.execution.reserved) || !zero_bytes(output.reserved0) ||
      !zero_u64(output.reserved))
    return StatusV1::InvalidReceipt;
  const auto output_trust_domain = output.identity.source.trust_domain_id;
  if (output.execution.cancellation_trust_domain_id != output_trust_domain ||
      output.execution.deadline_trust_domain_id != output_trust_domain ||
      output.execution.resource_trust_domain_id != output_trust_domain)
    return StatusV1::InvalidResourceReceipt;
  const auto expected_conservation =
      output.composition_sum_ppm >= kCompositionScalePpmV1
          ? output.composition_sum_ppm - kCompositionScalePpmV1
          : kCompositionScalePpmV1 - output.composition_sum_ppm;
  if (expected_conservation !=
      output.invariants.conservation_residual_ppm)
    return StatusV1::ConservationResidualExceeded;
  if (output.execution.deadline_tick != 0U &&
      output.execution.admission_logical_tick > output.execution.deadline_tick)
    return StatusV1::DeadlineExceeded;
  if ((output.execution.admission_deadline_active == 0U &&
       output.execution.deadline_tick != 0U) ||
      (output.execution.admission_deadline_active == 1U &&
       output.execution.deadline_tick == 0U))
    return StatusV1::InvalidReceipt;
  if (output.canonical_size != canonical_output_size(output))
    return StatusV1::NonCanonicalSize;
  if (output.canonical_hash != canonical_output_hash(output))
    return StatusV1::NonCanonicalHash;
  bool symmetry_property_found = false;
  std::uint32_t composition_uncertainty = 0U;
  std::uint32_t phase_uncertainty = 0U;
  for (std::size_t i = 0U; i < output.property_count; ++i) {
    const auto &property = output.properties[i];
    if (property.property_id == 0U || property.unit_id == 0U ||
        (i > 0U && output.properties[i - 1U].property_id >=
                       property.property_id) ||
        !valid_magnitude(property.value) ||
        property.property_uncertainty == 0U ||
        property.property_uncertainty >
            static_cast<std::uint64_t>(kMaximumEncodedMagnitudeV1) ||
        property.composition_uncertainty_ppm >
            kMaximumElementsV1 * kMaximumUncertaintyPpmV1 ||
        property.phase_uncertainty_ppm > kMaximumUncertaintyPpmV1 ||
        property.axis_uncertainty_unit_id == 0U ||
        property.reserved0 != 0U ||
        property.axis_uncertainty >
            static_cast<std::uint64_t>(kMaximumEncodedMagnitudeV1) ||
        property.oracle_lower > property.oracle_upper ||
        property.value < property.oracle_lower ||
        property.value > property.oracle_upper ||
        !valid_magnitude(property.oracle_lower) ||
        !valid_magnitude(property.oracle_upper) || !zero_bytes(property.reserved))
      return StatusV1::PropertyOutOfBounds;
    if (i == 0U) {
      composition_uncertainty = property.composition_uncertainty_ppm;
      phase_uncertainty = property.phase_uncertainty_ppm;
    } else if (property.composition_uncertainty_ppm !=
                   composition_uncertainty ||
               property.phase_uncertainty_ppm != phase_uncertainty) {
      return StatusV1::InvalidQuantity;
    }
    if (property.property_id == output.invariants.symmetry_property_id) {
      if (property.unit_id != output.invariants.symmetry_unit_id)
        return StatusV1::InvalidUnit;
      if (output.invariants.symmetry_residual != symmetry_residual_units(
              property.value, property.oracle_lower, property.oracle_upper))
        return StatusV1::SymmetryResidualExceeded;
      symmetry_property_found = true;
    }
  }
  if (!symmetry_property_found) return StatusV1::InvalidReceipt;
  if (expected_conservation > composition_uncertainty)
    return StatusV1::ConservationResidualExceeded;
  for (std::size_t i = output.property_count; i < kMaximumPropertiesV1; ++i) {
    const auto &property = output.properties[i];
    if (property.property_id != 0U || property.unit_id != 0U ||
        property.value != 0 || property.property_uncertainty != 0U ||
        property.composition_uncertainty_ppm != 0U ||
        property.phase_uncertainty_ppm != 0U ||
        property.axis_uncertainty_unit_id != 0U || property.reserved0 != 0U ||
        property.axis_uncertainty != 0U ||
        property.oracle_lower != 0 || property.oracle_upper != 0 ||
        !zero_bytes(property.reserved))
      return StatusV1::ReservedNonZero;
  }
  return StatusV1::ProposalReady;
}

StatusV1 encode_admission_wire(const AdmissionReceiptV1 &receipt,
                               CanonicalWireImageV1 &output) noexcept {
  if (validate_admission_receipt(receipt) != StatusV1::ExternalTrustRequired)
    return StatusV1::InvalidReceipt;
  WireWriterV1 writer{};
  write_wire_header(writer, kAdmissionWireKindV1);
  writer.u32(receipt.contract_version);
  writer.u32(receipt.canonical_size);
  writer.u64(receipt.canonical_hash);
  writer.byte(static_cast<std::uint8_t>(receipt.trust_state));
  for (const auto value : receipt.reserved_trust) writer.byte(value);
  write_bundle_identity(writer, receipt.identity);
  writer.u16(receipt.property_count);
  writer.u16(receipt.reserved0);
  for (const auto value : receipt.reserved) writer.u64(value);
  seal_wire_size(writer);
  if (writer.failed) return StatusV1::CapacityExceeded;
  output = writer.image;
  return StatusV1::ProposalReady;
}

StatusV1 decode_admission_wire(const std::span<const std::uint8_t> bytes,
                               AdmissionReceiptV1 &output) noexcept {
  WireReaderV1 reader{bytes};
  const auto header = read_wire_header(reader, kAdmissionWireKindV1);
  if (header != StatusV1::Ready) return header;
  AdmissionReceiptV1 candidate{};
  candidate.contract_version = reader.u32();
  candidate.canonical_size = reader.u32();
  candidate.canonical_hash = reader.u64();
  candidate.trust_state = static_cast<TrustStateV1>(reader.byte());
  for (auto &value : candidate.reserved_trust) value = reader.byte();
  read_bundle_identity(reader, candidate.identity);
  candidate.property_count = reader.u16();
  candidate.reserved0 = reader.u16();
  for (auto &value : candidate.reserved) value = reader.u64();
  if (reader.failed || reader.position != bytes.size())
    return StatusV1::MalformedWire;
  if (validate_admission_receipt(candidate) != StatusV1::ExternalTrustRequired)
    return StatusV1::InvalidReceipt;
  output = candidate;
  return StatusV1::ProposalReady;
}

StatusV1 encode_output_wire(const InferenceOutputV1 &receipt,
                            CanonicalWireImageV1 &output) noexcept {
  if (validate_output(receipt) != StatusV1::ProposalReady)
    return StatusV1::InvalidReceipt;
  WireWriterV1 writer{};
  write_wire_header(writer, kOutputWireKindV1);
  writer.u32(receipt.contract_version);
  writer.u32(receipt.canonical_size);
  writer.u64(receipt.canonical_hash);
  writer.u64(receipt.request_id);
  writer.u64(receipt.input_hash);
  writer.u64(receipt.composition_sum_ppm);
  writer.byte(static_cast<std::uint8_t>(receipt.trust_state));
  writer.byte(static_cast<std::uint8_t>(receipt.path));
  writer.byte(receipt.property_count);
  for (const auto value : receipt.reserved0) writer.byte(value);
  write_bundle_identity(writer, receipt.identity);
  writer.byte(static_cast<std::uint8_t>(receipt.invariants.conservation_kind));
  writer.byte(static_cast<std::uint8_t>(receipt.invariants.symmetry_kind));
  for (const auto value : receipt.invariants.reserved) writer.byte(value);
  writer.u32(receipt.invariants.conservation_unit_id);
  writer.u32(receipt.invariants.conservation_residual_ppm);
  writer.u32(receipt.invariants.symmetry_property_id);
  writer.u32(receipt.invariants.symmetry_unit_id);
  writer.u64(receipt.invariants.symmetry_residual);
  writer.u64(receipt.execution.cancellation_receipt_id);
  writer.u64(receipt.execution.cancellation_revision);
  writer.u64(receipt.execution.cancellation_digest);
  writer.u64(receipt.execution.cancellation_trust_domain_id);
  writer.u64(receipt.execution.cancellation_authority_id);
  writer.u64(receipt.execution.cancellation_token_epoch);
  writer.byte(receipt.execution.admission_cancelled);
  writer.u64(receipt.execution.deadline_receipt_id);
  writer.u64(receipt.execution.deadline_revision);
  writer.u64(receipt.execution.deadline_digest);
  writer.u64(receipt.execution.deadline_trust_domain_id);
  writer.u64(receipt.execution.deadline_authority_id);
  writer.u64(receipt.execution.deadline_tick);
  writer.byte(receipt.execution.admission_deadline_active);
  writer.u64(receipt.execution.admission_logical_tick);
  writer.u64(receipt.execution.resource_receipt_id);
  writer.u64(receipt.execution.resource_revision);
  writer.u64(receipt.execution.resource_digest);
  writer.u64(receipt.execution.resource_trust_domain_id);
  writer.u64(receipt.execution.resource_authority_id);
  writer.u64(receipt.execution.work_units_cap);
  writer.u32(receipt.execution.scratch_bytes_cap);
  writer.u32(receipt.execution.retained_bytes_cap);
  writer.u64(receipt.execution.work_units_used);
  writer.u32(receipt.execution.scratch_bytes_used);
  writer.u32(receipt.execution.retained_bytes_used);
  writer.u16(receipt.execution.worker_count);
  for (const auto value : receipt.execution.reserved) writer.byte(value);
  for (std::size_t i = 0U; i < receipt.property_count; ++i) {
    const auto &property = receipt.properties[i];
    writer.u32(property.property_id);
    writer.u32(property.unit_id);
    writer.i64(property.value);
    writer.u64(property.property_uncertainty);
    writer.u32(property.composition_uncertainty_ppm);
    writer.u32(property.phase_uncertainty_ppm);
    writer.u32(property.axis_uncertainty_unit_id);
    writer.u32(property.reserved0);
    writer.u64(property.axis_uncertainty);
    writer.i64(property.oracle_lower);
    writer.i64(property.oracle_upper);
    for (const auto value : property.reserved) writer.byte(value);
  }
  for (const auto value : receipt.reserved) writer.u64(value);
  seal_wire_size(writer);
  if (writer.failed) return StatusV1::CapacityExceeded;
  output = writer.image;
  return StatusV1::ProposalReady;
}

StatusV1 decode_output_wire(const std::span<const std::uint8_t> bytes,
                            InferenceOutputV1 &output) noexcept {
  WireReaderV1 reader{bytes};
  const auto header = read_wire_header(reader, kOutputWireKindV1);
  if (header != StatusV1::Ready) return header;
  InferenceOutputV1 candidate{};
  candidate.contract_version = reader.u32();
  candidate.canonical_size = reader.u32();
  candidate.canonical_hash = reader.u64();
  candidate.request_id = reader.u64();
  candidate.input_hash = reader.u64();
  candidate.composition_sum_ppm = reader.u64();
  candidate.trust_state = static_cast<TrustStateV1>(reader.byte());
  candidate.path = static_cast<InferencePathV1>(reader.byte());
  candidate.property_count = reader.byte();
  for (auto &value : candidate.reserved0) value = reader.byte();
  if (reader.failed || candidate.property_count == 0U ||
      candidate.property_count > kMaximumPropertiesV1)
    return StatusV1::MalformedWire;
  read_bundle_identity(reader, candidate.identity);
  candidate.invariants.conservation_kind =
      static_cast<ConservationInvariantKindV1>(reader.byte());
  candidate.invariants.symmetry_kind =
      static_cast<SymmetryInvariantKindV1>(reader.byte());
  for (auto &value : candidate.invariants.reserved) value = reader.byte();
  candidate.invariants.conservation_unit_id = reader.u32();
  candidate.invariants.conservation_residual_ppm = reader.u32();
  candidate.invariants.symmetry_property_id = reader.u32();
  candidate.invariants.symmetry_unit_id = reader.u32();
  candidate.invariants.symmetry_residual = reader.u64();
  candidate.execution.cancellation_receipt_id = reader.u64();
  candidate.execution.cancellation_revision = reader.u64();
  candidate.execution.cancellation_digest = reader.u64();
  candidate.execution.cancellation_trust_domain_id = reader.u64();
  candidate.execution.cancellation_authority_id = reader.u64();
  candidate.execution.cancellation_token_epoch = reader.u64();
  candidate.execution.admission_cancelled = reader.byte();
  candidate.execution.deadline_receipt_id = reader.u64();
  candidate.execution.deadline_revision = reader.u64();
  candidate.execution.deadline_digest = reader.u64();
  candidate.execution.deadline_trust_domain_id = reader.u64();
  candidate.execution.deadline_authority_id = reader.u64();
  candidate.execution.deadline_tick = reader.u64();
  candidate.execution.admission_deadline_active = reader.byte();
  candidate.execution.admission_logical_tick = reader.u64();
  candidate.execution.resource_receipt_id = reader.u64();
  candidate.execution.resource_revision = reader.u64();
  candidate.execution.resource_digest = reader.u64();
  candidate.execution.resource_trust_domain_id = reader.u64();
  candidate.execution.resource_authority_id = reader.u64();
  candidate.execution.work_units_cap = reader.u64();
  candidate.execution.scratch_bytes_cap = reader.u32();
  candidate.execution.retained_bytes_cap = reader.u32();
  candidate.execution.work_units_used = reader.u64();
  candidate.execution.scratch_bytes_used = reader.u32();
  candidate.execution.retained_bytes_used = reader.u32();
  candidate.execution.worker_count = reader.u16();
  for (auto &value : candidate.execution.reserved) value = reader.byte();
  for (std::size_t i = 0U; i < candidate.property_count; ++i) {
    auto &property = candidate.properties[i];
    property.property_id = reader.u32();
    property.unit_id = reader.u32();
    property.value = reader.i64();
    property.property_uncertainty = reader.u64();
    property.composition_uncertainty_ppm = reader.u32();
    property.phase_uncertainty_ppm = reader.u32();
    property.axis_uncertainty_unit_id = reader.u32();
    property.reserved0 = reader.u32();
    property.axis_uncertainty = reader.u64();
    property.oracle_lower = reader.i64();
    property.oracle_upper = reader.i64();
    for (auto &value : property.reserved) value = reader.byte();
  }
  for (auto &value : candidate.reserved) value = reader.u64();
  if (reader.failed || reader.position != bytes.size())
    return StatusV1::MalformedWire;
  if (validate_output(candidate) != StatusV1::ProposalReady)
    return StatusV1::InvalidReceipt;
  output = candidate;
  return StatusV1::ProposalReady;
}

} // namespace latticewake::intelligence::materials::v1
