#include "physics/matter/decay/v1/isotope_decay_contract_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::physics::matter::decay::v1 {
namespace {

constexpr std::uint64_t kFnvOffsetV1 = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrimeV1 = 1099511628211ULL;
constexpr std::size_t kNoIndexV1 = std::numeric_limits<std::size_t>::max();

// Portable two-limb arithmetic.  V1 deliberately avoids compiler-specific
// 128-bit integer types so the same canonical law builds on MSVC, GCC, and
// Clang.  All operations below are unsigned or signed-magnitude and have
// explicit overflow results.
struct UInt128V1 final {
  std::uint64_t high = 0;
  std::uint64_t low = 0;
};

struct SignedMagnitude128V1 final {
  bool negative = false;
  UInt128V1 magnitude{};
};

[[nodiscard]] constexpr UInt128V1 u128(std::uint64_t value) noexcept {
  return {.high = 0, .low = value};
}

[[nodiscard]] constexpr bool u128_zero(UInt128V1 value) noexcept {
  return value.high == 0 && value.low == 0;
}

[[nodiscard]] constexpr int u128_compare(UInt128V1 left,
                                         UInt128V1 right) noexcept {
  if (left.high != right.high) return left.high < right.high ? -1 : 1;
  if (left.low != right.low) return left.low < right.low ? -1 : 1;
  return 0;
}

[[nodiscard]] bool u128_add(UInt128V1 left, UInt128V1 right,
                            UInt128V1& result) noexcept {
  result.low = left.low + right.low;
  const std::uint64_t carry = result.low < left.low ? 1U : 0U;
  result.high = left.high + right.high;
  if (result.high < left.high) return false;
  const std::uint64_t before_carry = result.high;
  result.high += carry;
  return result.high >= before_carry;
}

[[nodiscard]] constexpr UInt128V1 u128_subtract(UInt128V1 left,
                                                UInt128V1 right) noexcept {
  const std::uint64_t borrow = left.low < right.low ? 1U : 0U;
  return {.high = left.high - right.high - borrow,
          .low = left.low - right.low};
}

[[nodiscard]] constexpr bool u128_bit(UInt128V1 value,
                                      unsigned bit) noexcept {
  return bit < 64U ? ((value.low >> bit) & 1U) != 0
                   : ((value.high >> (bit - 64U)) & 1U) != 0;
}

void u128_set_bit(UInt128V1& value, unsigned bit) noexcept {
  if (bit < 64U)
    value.low |= std::uint64_t{1} << bit;
  else
    value.high |= std::uint64_t{1} << (bit - 64U);
}

[[nodiscard]] constexpr UInt128V1 u128_multiply_u64(
    std::uint64_t left, std::uint64_t right) noexcept {
  constexpr std::uint64_t kMask32 = 0xffff'ffffULL;
  const std::uint64_t left_low = left & kMask32;
  const std::uint64_t left_high = left >> 32U;
  const std::uint64_t right_low = right & kMask32;
  const std::uint64_t right_high = right >> 32U;
  const std::uint64_t product_low = left_low * right_low;
  const std::uint64_t product_cross_a = left_low * right_high;
  const std::uint64_t product_cross_b = left_high * right_low;
  const std::uint64_t product_high = left_high * right_high;
  const std::uint64_t middle = (product_low >> 32U) +
                               (product_cross_a & kMask32) +
                               (product_cross_b & kMask32);
  return {
      .high = product_high + (product_cross_a >> 32U) +
              (product_cross_b >> 32U) + (middle >> 32U),
      .low = (middle << 32U) | (product_low & kMask32)};
}

[[nodiscard]] bool u128_multiply_u64(UInt128V1 left, std::uint64_t right,
                                     UInt128V1& result) noexcept {
  const UInt128V1 low_product = u128_multiply_u64(left.low, right);
  const UInt128V1 high_product = u128_multiply_u64(left.high, right);
  if (high_product.high != 0) return false;
  result.low = low_product.low;
  result.high = low_product.high + high_product.low;
  return result.high >= low_product.high;
}

[[nodiscard]] bool u128_divmod(UInt128V1 numerator, UInt128V1 denominator,
                               UInt128V1& quotient,
                               UInt128V1& remainder) noexcept {
  if (u128_zero(denominator)) return false;
  quotient = {};
  remainder = {};
  for (unsigned remaining = 128U; remaining != 0; --remaining) {
    const unsigned bit = remaining - 1U;
    const bool overflow = (remainder.high >> 63U) != 0;
    remainder.high = (remainder.high << 1U) | (remainder.low >> 63U);
    remainder.low = (remainder.low << 1U) |
                    (u128_bit(numerator, bit) ? 1U : 0U);
    if (overflow || u128_compare(remainder, denominator) >= 0) {
      remainder = u128_subtract(remainder, denominator);
      u128_set_bit(quotient, bit);
    }
  }
  return true;
}

[[nodiscard]] bool u128_divmod_u64(UInt128V1 numerator,
                                   std::uint64_t denominator,
                                   UInt128V1& quotient,
                                   std::uint64_t& remainder) noexcept {
  UInt128V1 wide_remainder{};
  if (!u128_divmod(numerator, u128(denominator), quotient, wide_remainder) ||
      wide_remainder.high != 0)
    return false;
  remainder = wide_remainder.low;
  return true;
}

[[nodiscard]] constexpr UInt128V1 u128_shift_right(UInt128V1 value,
                                                   unsigned bits) noexcept {
  if (bits == 0) return value;
  if (bits < 64U)
    return {.high = value.high >> bits,
            .low = (value.low >> bits) | (value.high << (64U - bits))};
  if (bits < 128U) return {.high = 0, .low = value.high >> (bits - 64U)};
  return {};
}

[[nodiscard]] constexpr std::uint64_t u128_to_u64_saturating(
    UInt128V1 value) noexcept {
  return value.high == 0 ? value.low
                         : std::numeric_limits<std::uint64_t>::max();
}

[[nodiscard]] bool signed_magnitude_add_product(
    SignedMagnitude128V1& accumulator, std::uint64_t amount,
    std::int16_t signed_units) noexcept {
  if (signed_units == 0 || amount == 0) return true;
  const bool negative = signed_units < 0;
  const std::int32_t widened = signed_units;
  const std::uint64_t magnitude_units = static_cast<std::uint64_t>(
      negative ? -widened : widened);
  const UInt128V1 product = u128_multiply_u64(amount, magnitude_units);
  if (u128_zero(accumulator.magnitude)) {
    accumulator.negative = negative;
    accumulator.magnitude = product;
    return true;
  }
  if (accumulator.negative == negative) {
    UInt128V1 sum{};
    if (!u128_add(accumulator.magnitude, product, sum)) return false;
    accumulator.magnitude = sum;
    return true;
  }
  const int comparison = u128_compare(accumulator.magnitude, product);
  if (comparison == 0) {
    accumulator = {};
  } else if (comparison > 0) {
    accumulator.magnitude =
        u128_subtract(accumulator.magnitude, product);
  } else {
    accumulator.negative = negative;
    accumulator.magnitude =
        u128_subtract(product, accumulator.magnitude);
  }
  return true;
}

void seal_solver_receipt(DecaySolverReceiptV1&) noexcept;
[[nodiscard]] bool duration_from_attoseconds(UInt128V1, DurationV1&) noexcept;

struct EncoderV1 final {
  std::uint64_t digest = kFnvOffsetV1;
  std::uint32_t size = 0;

  void byte(std::uint8_t value) noexcept {
    digest ^= value;
    digest *= kFnvPrimeV1;
    if (size != std::numeric_limits<std::uint32_t>::max()) ++size;
  }
  void u16(std::uint16_t value) noexcept {
    byte(static_cast<std::uint8_t>(value));
    byte(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void i16(std::int16_t value) noexcept { u16(static_cast<std::uint16_t>(value)); }
  void i64(std::int64_t value) noexcept { u64(static_cast<std::uint64_t>(value)); }
};

template <typename T, std::size_t N>
[[nodiscard]] bool all_zero(const std::array<T, N>& values) noexcept {
  for (const auto value : values)
    if (value != T{}) return false;
  return true;
}

[[nodiscard]] bool digest_nonzero(const Sha256DigestV1& digest) noexcept {
  for (const auto byte : digest.bytes)
    if (byte != 0) return true;
  return false;
}

[[nodiscard]] bool duration_valid(const DurationV1& duration) noexcept {
  return duration.attoseconds < kAttosecondsPerSecondV1;
}

[[nodiscard]] bool duration_zero(const DurationV1& duration) noexcept {
  return duration.whole_seconds == 0 && duration.attoseconds == 0;
}

[[nodiscard]] bool provenance_valid(const ProvenanceV1& provenance) noexcept {
  return provenance.source_receipt_id != 0 && provenance.source_version != 0 &&
         provenance.source_digest != 0 && provenance.review_receipt_id != 0 &&
         provenance.review_version != 0 && digest_nonzero(provenance.source_sha256) &&
         digest_nonzero(provenance.legal_sha256) && digest_nonzero(provenance.parser_sha256) &&
         digest_nonzero(provenance.review_sha256) && provenance.subset_id != 0 &&
         provenance.chunk_id != 0 && provenance.completeness == 0 &&
         provenance.rights_decision != 0 && all_zero(provenance.reserved);
}

[[nodiscard]] bool nuclear_key_valid(const NuclearStateKeyV1& key,
                                     std::uint16_t atomic_number,
                                     std::uint16_t nucleon_number) noexcept {
  if (key.atomic_number != atomic_number || key.nucleon_number != nucleon_number ||
      key.excitation_kind < NuclearExcitationKindV1::Ground ||
      key.excitation_kind > NuclearExcitationKindV1::Unknown ||
      key.evidence < NuclearEvidenceStatusV1::Evaluated ||
      key.evidence > NuclearEvidenceStatusV1::Unknown ||
      key.source_lexical_length == 0 ||
      key.source_lexical_length > kMaximumSourceLexicalBytesV1 ||
      key.source_lexical_digest == 0 || !all_zero(key.reserved))
    return false;
  if (key.excitation_lower_uncertainty_nev > key.excitation_energy_nev ||
      key.excitation_upper_uncertainty_nev >
          std::numeric_limits<std::uint32_t>::max() - key.excitation_energy_nev)
    return false;
  if (key.spin_twice < 0) return false;
  if (key.parity != -1 && key.parity != 0 && key.parity != 1) return false;
  for (std::size_t i = 0; i < key.source_lexical_length; ++i) {
    const unsigned char value = static_cast<unsigned char>(key.source_lexical_value[i]);
    if (value < 0x20U || value > 0x7eU) return false;
  }
  for (std::size_t i = key.source_lexical_length; i < kMaximumSourceLexicalBytesV1; ++i)
    if (key.source_lexical_value[i] != '\0') return false;
  if (key.excitation_kind == NuclearExcitationKindV1::Ground &&
      (key.excitation_energy_nev != 0 || key.metastable_ordinal != 0))
    return false;
  if (key.excitation_kind == NuclearExcitationKindV1::Metastable &&
      key.metastable_ordinal == 0)
    return false;
  return true;
}

[[nodiscard]] bool width_receipt_valid(const WidthLifetimeReceiptV1& receipt) noexcept {
  if (receipt.width_nev == 0 || receipt.planck_hbar_nev_attoseconds == 0 ||
      receipt.ln2_q63 != kLnTwoQ63V1 ||
      !duration_valid(receipt.derived_half_life) ||
      duration_zero(receipt.derived_half_life) || receipt.unit_receipt_id == 0 ||
      receipt.derivation_receipt_id == 0 || receipt.derivation_digest == 0 ||
      receipt.rounding_mode < WidthRoundingModeV1::Exact ||
      receipt.rounding_mode > WidthRoundingModeV1::Nearest ||
      !all_zero(receipt.reserved))
    return false;
  const UInt128V1 numerator = u128_multiply_u64(
      receipt.planck_hbar_nev_attoseconds, receipt.ln2_q63);
  const UInt128V1 denominator =
      u128_multiply_u64(receipt.width_nev, kFixedPointScaleQ63V1);
  UInt128V1 expected_attoseconds{};
  UInt128V1 remainder{};
  if (!u128_divmod(numerator, denominator, expected_attoseconds, remainder))
    return false;
  switch (receipt.rounding_mode) {
    case WidthRoundingModeV1::Exact:
      if (!u128_zero(remainder)) return false;
      break;
    case WidthRoundingModeV1::Floor:
      break;
    case WidthRoundingModeV1::Ceiling:
      if (!u128_zero(remainder) &&
          !u128_add(expected_attoseconds, u128(1), expected_attoseconds))
        return false;
      break;
    case WidthRoundingModeV1::Nearest: {
      UInt128V1 twice_remainder{};
      if (!u128_add(remainder, remainder, twice_remainder)) return false;
      if (u128_compare(twice_remainder, denominator) >= 0 &&
          !u128_add(expected_attoseconds, u128(1), expected_attoseconds))
        return false;
      break;
    }
    default:
      return false;
  }
  DurationV1 expected{};
  return duration_from_attoseconds(expected_attoseconds, expected) &&
         expected == receipt.derived_half_life;
}

[[nodiscard]] bool lifetime_valid(const LifetimeQuantityV1& lifetime) noexcept {
  if (!duration_valid(lifetime.nominal) || !duration_valid(lifetime.lower_uncertainty) ||
      !duration_valid(lifetime.upper_uncertainty) ||
      lifetime.uncertainty_operator < LifetimeOperatorV1::Exact ||
      lifetime.uncertainty_operator > LifetimeOperatorV1::Unknown ||
      lifetime.source_kind < LifetimeSourceKindV1::HalfLife ||
      lifetime.source_kind > LifetimeSourceKindV1::Unknown ||
      !all_zero(lifetime.reserved))
    return false;
  if (lifetime.source_kind == LifetimeSourceKindV1::WidthDerived &&
      !width_receipt_valid(lifetime.width_receipt))
    return false;
  if (lifetime.source_kind != LifetimeSourceKindV1::WidthDerived &&
      lifetime.width_receipt != WidthLifetimeReceiptV1{})
    return false;
  if (lifetime.uncertainty_operator == LifetimeOperatorV1::Exact &&
      (!duration_zero(lifetime.lower_uncertainty) ||
       !duration_zero(lifetime.upper_uncertainty)))
    return false;
  // Lower/upper uncertainty fields are non-negative magnitudes.  They are
  // intentionally independent of the nominal range so reviewed measurements
  // can represent very broad or asymmetric confidence envelopes.
  return true;
}

[[nodiscard]] bool spectrum_valid(const EmissionSpectrumReferenceV1& spectrum) noexcept {
  return spectrum.spectrum_id != 0 && spectrum.spectrum_version != 0 &&
         spectrum.spectrum_digest != 0 && all_zero(spectrum.reserved);
}

[[nodiscard]] bool fission_reference_valid(const FissionYieldReferenceV1& reference) noexcept {
  return reference.distribution_id != 0 && reference.distribution_version != 0 &&
         digest_nonzero(reference.distribution_sha256) && reference.maximum_fragments >= 2 &&
         reference.conservation_receipt_id != 0 && reference.completeness == 0 &&
         all_zero(reference.reserved);
}

[[nodiscard]] bool known_stability(IsotopeStabilityStatusV1 status) noexcept {
  return status == IsotopeStabilityStatusV1::Stable ||
         status == IsotopeStabilityStatusV1::Unstable ||
         status == IsotopeStabilityStatusV1::Metastable ||
         status == IsotopeStabilityStatusV1::Unknown;
}

[[nodiscard]] bool known_mode(DecayModeKindV1 kind) noexcept {
  return kind >= DecayModeKindV1::Alpha && kind <= DecayModeKindV1::ClusterEmission;
}

[[nodiscard]] bool known_emission(EmissionKindV1 kind) noexcept {
  return kind >= EmissionKindV1::Photon && kind <= EmissionKindV1::Recoil;
}

[[nodiscard]] bool empty_emission(const EmissionProductV1& emission) noexcept {
  return emission == EmissionProductV1{};
}

[[nodiscard]] bool empty_mode(const DecayModeV1& mode) noexcept {
  return mode == DecayModeV1{};
}

[[nodiscard]] bool empty_record(const IsotopeRecordV1& record) noexcept {
  return record == IsotopeRecordV1{};
}

[[nodiscard]] bool solver_receipt_valid(const DecaySolverReceiptV1& receipt) noexcept {
  if (receipt.solver_kind == DecaySolverKindV1::None)
    return receipt.solver_version == kIsotopeDecayContractVersionV1 &&
           receipt.receipt_digest == 0 && receipt.work_units == 0 &&
           receipt.error_bound_units == 0 && receipt.tolerance_units == 0 &&
           receipt.reachable_isotope_count == 0 && receipt.repeated_root_handled == 0 &&
           receipt.reconciliation_required == 0;
  if (!(receipt.solver_version == kIsotopeDecayContractVersionV1 &&
         receipt.solver_kind >= DecaySolverKindV1::PortableSparseStep &&
         receipt.solver_kind <= DecaySolverKindV1::PortableContinuousEvent &&
         receipt.receipt_digest != 0 && receipt.repeated_root_handled <= 1U &&
         receipt.reconciliation_required <= 1U &&
         receipt.reachable_isotope_count != 0 &&
         receipt.reachable_isotope_count <= kMaximumCatalogRecordsV1 &&
         receipt.work_units != 0))
    return false;
  if (receipt.solver_kind == DecaySolverKindV1::PortableContinuousEvent &&
      (receipt.error_bound_units != 0 || receipt.tolerance_units != 0 ||
       receipt.reconciliation_required != 0 ||
       receipt.repeated_root_handled != 0))
    return false;
  if (receipt.solver_kind == DecaySolverKindV1::PortableSparseStep &&
      receipt.error_bound_units == 0)
    return false;
  if (receipt.reconciliation_required != 0 &&
      (receipt.error_bound_units == 0 || receipt.tolerance_units == 0))
    return false;
  DecaySolverReceiptV1 copy = receipt;
  copy.receipt_digest = 0;
  seal_solver_receipt(copy);
  return copy.receipt_digest == receipt.receipt_digest;
}

void encode_duration(EncoderV1& encoder, const DurationV1& duration) noexcept {
  encoder.u64(duration.whole_seconds);
  encoder.u64(duration.attoseconds);
}

void encode_sha256(EncoderV1& encoder, const Sha256DigestV1& digest) noexcept {
  for (const auto byte : digest.bytes) encoder.byte(byte);
}

void encode_provenance(EncoderV1& encoder, const ProvenanceV1& provenance) noexcept {
  encoder.u64(provenance.source_receipt_id);
  encoder.u32(provenance.source_version);
  encoder.u64(provenance.source_digest);
  encoder.u64(provenance.review_receipt_id);
  encoder.u32(provenance.review_version);
  encode_sha256(encoder, provenance.source_sha256);
  encode_sha256(encoder, provenance.legal_sha256);
  encode_sha256(encoder, provenance.parser_sha256);
  encode_sha256(encoder, provenance.review_sha256);
  encoder.u64(provenance.subset_id);
  encoder.u64(provenance.chunk_id);
  encoder.byte(provenance.completeness);
  encoder.byte(provenance.rights_decision);
}

void encode_state_key(EncoderV1& encoder, const NuclearStateKeyV1& key) noexcept {
  encoder.u16(key.atomic_number);
  encoder.u16(key.nucleon_number);
  encoder.byte(static_cast<std::uint8_t>(key.excitation_kind));
  encoder.byte(key.metastable_ordinal);
  encoder.byte(static_cast<std::uint8_t>(key.evidence));
  encoder.i16(key.spin_twice);
  encoder.byte(static_cast<std::uint8_t>(key.parity));
  encoder.byte(static_cast<std::uint8_t>(key.ionization_charge));
  encoder.u32(key.excitation_energy_nev);
  encoder.u32(key.excitation_lower_uncertainty_nev);
  encoder.u32(key.excitation_upper_uncertainty_nev);
  encoder.byte(key.source_lexical_length);
  for (const auto value : key.source_lexical_value)
    encoder.byte(static_cast<std::uint8_t>(value));
  encoder.u64(key.source_lexical_digest);
}

void encode_width_receipt(EncoderV1& encoder,
                          const WidthLifetimeReceiptV1& receipt) noexcept {
  encoder.u64(receipt.width_nev);
  encoder.u64(receipt.planck_hbar_nev_attoseconds);
  encoder.u64(receipt.ln2_q63);
  encode_duration(encoder, receipt.derived_half_life);
  encoder.u64(receipt.unit_receipt_id);
  encoder.u64(receipt.derivation_receipt_id);
  encoder.u64(receipt.derivation_digest);
  encoder.byte(static_cast<std::uint8_t>(receipt.rounding_mode));
}

void encode_lifetime(EncoderV1& encoder, const LifetimeQuantityV1& lifetime) noexcept {
  encode_duration(encoder, lifetime.nominal);
  encode_duration(encoder, lifetime.lower_uncertainty);
  encode_duration(encoder, lifetime.upper_uncertainty);
  encoder.byte(static_cast<std::uint8_t>(lifetime.uncertainty_operator));
  encoder.byte(static_cast<std::uint8_t>(lifetime.source_kind));
  encode_width_receipt(encoder, lifetime.width_receipt);
}

void encode_spectrum(EncoderV1& encoder,
                     const EmissionSpectrumReferenceV1& spectrum) noexcept {
  encoder.u64(spectrum.spectrum_id);
  encoder.u32(spectrum.spectrum_version);
  encoder.u64(spectrum.spectrum_digest);
}

void encode_emission(EncoderV1& encoder, const EmissionProductV1& emission) noexcept {
  encoder.byte(static_cast<std::uint8_t>(emission.kind));
  encoder.i16(emission.charge_units);
  encoder.u16(emission.nucleon_units);
  encoder.u64(emission.energy_nev);
  encoder.u32(emission.relative_intensity_nano);
  encode_spectrum(encoder, emission.spectrum);
}

void encode_fission(EncoderV1& encoder,
                    const FissionYieldReferenceV1& fission) noexcept {
  encoder.u64(fission.distribution_id);
  encoder.u32(fission.distribution_version);
  encode_sha256(encoder, fission.distribution_sha256);
  encoder.u16(fission.maximum_fragments);
  encoder.u16(fission.expected_fragment_charge_units);
  encoder.u32(fission.expected_fragment_nucleon_units);
  encoder.u64(fission.conservation_receipt_id);
  encoder.byte(fission.completeness);
}

void encode_mode(EncoderV1& encoder, const DecayModeV1& mode) noexcept {
  encoder.u32(mode.mode_id);
  encoder.byte(static_cast<std::uint8_t>(mode.kind));
  encoder.byte(mode.daughter_count);
  encoder.byte(mode.emission_count);
  encoder.byte(static_cast<std::uint8_t>(mode.branch_measure));
  encoder.byte(mode.reserved_measure);
  encoder.u32(mode.branch_nano);
  encoder.u32(mode.relative_intensity_nano);
  encoder.u64(mode.branch_normalization_receipt_id);
  for (std::size_t i = 0; i < kMaximumDaughtersV1; ++i)
    encoder.u32(mode.daughter_isotope_ids[i]);
  for (std::size_t i = 0; i < kMaximumEmissionsV1; ++i)
    encode_emission(encoder, mode.emissions[i]);
  encode_fission(encoder, mode.fission_yield);
  encoder.u64(mode.q_value_nev);
  encoder.u64(mode.residual_energy_nev);
}

void encode_isotope_body(EncoderV1& encoder, const IsotopeRecordV1& record) noexcept {
  encoder.u32(record.isotope_id);
  encoder.u16(record.atomic_number);
  encoder.u16(record.nucleon_number);
  encoder.byte(static_cast<std::uint8_t>(record.stability));
  encoder.byte(record.decay_mode_count);
  encode_state_key(encoder, record.state_key);
  encode_duration(encoder, record.half_life);
  encode_duration(encoder, record.half_life_uncertainty);
  encode_lifetime(encoder, record.lifetime);
  encode_provenance(encoder, record.provenance);
  for (std::size_t i = 0; i < record.decay_mode_count && i < kMaximumDecayModesV1; ++i)
    encode_mode(encoder, record.modes[i]);
}

void encode_catalog_body(EncoderV1& encoder, const IsotopeCatalogV1& catalog) noexcept {
  encoder.u32(catalog.contract_version);
  encoder.u16(catalog.record_count);
  encode_provenance(encoder, catalog.provenance);
  for (std::size_t i = 0; i < catalog.record_count && i < kMaximumCatalogRecordsV1; ++i)
    encode_isotope_body(encoder, catalog.records[i]);
}

void encode_population_body(EncoderV1& encoder, const PopulationStateV1& state) noexcept {
  encoder.u32(state.contract_version);
  encoder.u64(state.catalog_digest);
  encoder.u64(state.universe_id);
  encoder.u64(state.world_id);
  encoder.u64(state.law_id);
  encoder.u64(state.law_generation);
  encoder.u64(state.universe_tick);
  encode_duration(encoder, state.proper_time_elapsed);
  encoder.u16(state.entry_count);
  encoder.u64(state.declared_energy_budget_nev);
  encoder.u64(state.emitted_energy_nev);
  encoder.i64(state.emitted_charge_units);
  encoder.u64(state.emitted_nucleon_units);
  encoder.u32(state.solver_receipt.solver_version);
  encoder.byte(static_cast<std::uint8_t>(state.solver_receipt.solver_kind));
  encoder.byte(state.solver_receipt.repeated_root_handled);
  encoder.byte(state.solver_receipt.reconciliation_required);
  encoder.u32(state.solver_receipt.reachable_isotope_count);
  encoder.u64(state.solver_receipt.work_units);
  encoder.u64(state.solver_receipt.error_bound_units);
  encoder.u64(state.solver_receipt.tolerance_units);
  encoder.u64(state.solver_receipt.receipt_digest);
  for (std::size_t i = 0; i < state.entry_count && i < kMaximumActiveIsotopesV1; ++i) {
    encoder.u32(state.entries[i].isotope_id);
    encoder.u64(state.entries[i].population_units);
  }
}

[[nodiscard]] const IsotopeRecordV1* find_record(const IsotopeCatalogV1& catalog,
                                                  std::uint32_t id) noexcept {
  std::size_t first = 0;
  std::size_t last = catalog.record_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2U;
    if (catalog.records[middle].isotope_id < id)
      first = middle + 1U;
    else
      last = middle;
  }
  if (first < catalog.record_count && catalog.records[first].isotope_id == id)
    return &catalog.records[first];
  return nullptr;
}

[[nodiscard]] std::size_t find_record_index(const IsotopeCatalogV1& catalog,
                                             std::uint32_t id) noexcept {
  std::size_t first = 0;
  std::size_t last = catalog.record_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2U;
    if (catalog.records[middle].isotope_id < id)
      first = middle + 1U;
    else
      last = middle;
  }
  return first < catalog.record_count && catalog.records[first].isotope_id == id
             ? first
             : kNoIndexV1;
}

[[nodiscard]] std::size_t find_population(const std::array<PopulationEntryV1,
                                                            kMaximumActiveIsotopesV1>& entries,
                                          std::size_t count,
                                          std::uint32_t id) noexcept {
  std::size_t first = 0;
  std::size_t last = count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2U;
    if (entries[middle].isotope_id < id)
      first = middle + 1U;
    else
      last = middle;
  }
  return first < count && entries[first].isotope_id == id ? first : kNoIndexV1;
}

[[nodiscard]] bool checked_add_u64(std::uint64_t left, std::uint64_t right,
                                   std::uint64_t& output) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  output = left + right;
  return true;
}

[[nodiscard]] bool checked_add_duration(const DurationV1& left, const DurationV1& right,
                                        DurationV1& output) noexcept {
  if (!duration_valid(left) || !duration_valid(right)) return false;
  output.whole_seconds = 0;
  if (!checked_add_u64(left.whole_seconds, right.whole_seconds, output.whole_seconds))
    return false;
  output.attoseconds = left.attoseconds + right.attoseconds;
  if (output.attoseconds >= kAttosecondsPerSecondV1) {
    output.attoseconds -= kAttosecondsPerSecondV1;
    if (output.whole_seconds == std::numeric_limits<std::uint64_t>::max()) return false;
    ++output.whole_seconds;
  }
  return true;
}

[[nodiscard]] bool duration_total_attoseconds(const DurationV1& duration,
                                              UInt128V1& total) noexcept {
  if (!duration_valid(duration)) return false;
  const UInt128V1 seconds =
      u128_multiply_u64(duration.whole_seconds, kAttosecondsPerSecondV1);
  return u128_add(seconds, u128(duration.attoseconds), total);
}

[[nodiscard]] bool duration_from_attoseconds(UInt128V1 total,
                                             DurationV1& duration) noexcept {
  UInt128V1 seconds{};
  std::uint64_t attoseconds = 0;
  if (!u128_divmod_u64(total, kAttosecondsPerSecondV1, seconds, attoseconds) ||
      seconds.high != 0)
    return false;
  duration.whole_seconds = seconds.low;
  duration.attoseconds = attoseconds;
  return true;
}

[[nodiscard]] bool partition_duration(const DurationV1& duration,
                                       std::uint64_t partitions,
                                       std::uint64_t index,
                                       DurationV1& result) noexcept {
  if (partitions == 0 || index >= partitions) return false;
  UInt128V1 total{};
  if (!duration_total_attoseconds(duration, total)) return false;
  UInt128V1 slice{};
  std::uint64_t remainder = 0;
  if (!u128_divmod_u64(total, partitions, slice, remainder)) return false;
  if (index < remainder && !u128_add(slice, u128(1), slice)) return false;
  return duration_from_attoseconds(slice, result);
}

[[nodiscard]] std::uint64_t divide_remainder_q32(UInt128V1 numerator,
                                                 UInt128V1 denominator) noexcept {
  if (u128_zero(denominator)) return std::numeric_limits<std::uint64_t>::max();
  UInt128V1 whole{};
  UInt128V1 remainder{};
  if (!u128_divmod(numerator, denominator, whole, remainder) ||
      whole.high != 0 ||
      whole.low > (std::numeric_limits<std::uint64_t>::max() >> 32U))
    return std::numeric_limits<std::uint64_t>::max();
  std::uint64_t fraction = 0;
  for (unsigned bit = 0; bit < 32U; ++bit) {
    // This computes 2*remainder without requiring a 129th bit.
    const UInt128V1 complement = u128_subtract(denominator, remainder);
    if (u128_compare(remainder, complement) >= 0) {
      remainder = u128_subtract(remainder, complement);
      fraction = (fraction << 1U) | 1U;
    } else {
      if (!u128_add(remainder, remainder, remainder))
        return std::numeric_limits<std::uint64_t>::max();
      fraction <<= 1U;
    }
  }
  return (whole.low << 32U) | fraction;
}

[[nodiscard]] std::uint64_t duration_ratio_q32(const DurationV1& numerator,
                                                const DurationV1& denominator) noexcept {
  UInt128V1 numerator_total{};
  UInt128V1 denominator_total{};
  if (!duration_total_attoseconds(numerator, numerator_total) ||
      !duration_total_attoseconds(denominator, denominator_total) ||
      u128_zero(denominator_total))
    return 0;
  return divide_remainder_q32(numerator_total, denominator_total);
}

[[nodiscard]] bool multiply_duration_q32(const DurationV1& duration,
                                         std::uint64_t ratio_q32,
                                         DurationV1& result) noexcept {
  UInt128V1 total{};
  if (!duration_total_attoseconds(duration, total)) return false;
  UInt128V1 product{};
  if (!u128_multiply_u64(total, ratio_q32, product)) {
    result = {.whole_seconds = std::numeric_limits<std::uint64_t>::max(),
              .attoseconds = kAttosecondsPerSecondV1 - 1U};
    return true;
  }
  UInt128V1 scaled{};
  std::uint64_t remainder = 0;
  return u128_divmod_u64(product, kFixedPointScaleQ32V1, scaled, remainder) &&
         duration_from_attoseconds(scaled, result);
}

[[nodiscard]] bool mul_div_u64(std::uint64_t left, std::uint64_t right,
                               std::uint64_t divisor, std::uint64_t& output,
                               bool round) noexcept {
  if (divisor == 0) return false;
  UInt128V1 product = u128_multiply_u64(left, right);
  if (round && !u128_add(product, u128(divisor / 2U), product)) return false;
  UInt128V1 quotient{};
  std::uint64_t remainder = 0;
  if (!u128_divmod_u64(product, divisor, quotient, remainder) ||
      quotient.high != 0)
    return false;
  output = quotient.low;
  return true;
}

[[nodiscard]] std::uint64_t mul_q63(std::uint64_t left, std::uint64_t right) noexcept {
  return u128_to_u64_saturating(
      u128_shift_right(u128_multiply_u64(left, right), 63U));
}

[[nodiscard]] std::uint64_t divide_q63(std::uint64_t numerator,
                                       std::uint64_t denominator) noexcept {
  if (denominator == 0) return std::numeric_limits<std::uint64_t>::max();
  const UInt128V1 product =
      u128_multiply_u64(numerator, kFixedPointScaleQ63V1);
  UInt128V1 quotient{};
  std::uint64_t remainder = 0;
  if (!u128_divmod_u64(product, denominator, quotient, remainder))
    return std::numeric_limits<std::uint64_t>::max();
  return u128_to_u64_saturating(quotient);
}

[[nodiscard]] std::uint64_t divide_q63_wide(std::uint64_t numerator,
                                            UInt128V1 denominator) noexcept {
  if (u128_zero(denominator)) return std::numeric_limits<std::uint64_t>::max();
  const UInt128V1 product =
      u128_multiply_u64(numerator, kFixedPointScaleQ63V1);
  UInt128V1 quotient{};
  UInt128V1 remainder{};
  if (!u128_divmod(product, denominator, quotient, remainder))
    return std::numeric_limits<std::uint64_t>::max();
  return u128_to_u64_saturating(quotient);
}

// Portable integer approximation of exp(-y) for 0 <= y <= ln(2).  It is
// intentionally not a host libm call and is used only for the scalar reference
// probability contract.  Q63 rounding is part of the V1 law.
[[nodiscard]] std::uint64_t exp_negative_unit_q63(std::uint64_t y) noexcept {
  if (y >= kLnTwoQ63V1) y = kLnTwoQ63V1;
  std::uint64_t term = kFixedPointScaleQ63V1;
  std::uint64_t sum = term;
  for (std::uint64_t n = 1; n <= 24U; ++n) {
    term = mul_q63(term, y) / n;
    if ((n & 1U) != 0U) {
      if (sum < term) return 0;
      sum -= term;
    } else {
      if (sum > std::numeric_limits<std::uint64_t>::max() - term) return 0;
      sum += term;
    }
  }
  return sum;
}

[[nodiscard]] std::uint64_t survival_probability_q63(std::uint64_t ratio_q32) noexcept {
  const std::uint64_t integer = ratio_q32 >> 32U;
  if (integer >= 64U) return 0;
  const std::uint64_t fraction_q63 = (ratio_q32 & 0xffff'ffffULL) << 31U;
  const std::uint64_t y = mul_q63(kLnTwoQ63V1, fraction_q63);
  const std::uint64_t unit = exp_negative_unit_q63(y);
  return unit >> integer;
}

[[nodiscard]] std::uint64_t decay_probability_units(const IsotopeRecordV1& record,
                                                     const DurationV1& interval) noexcept {
  const DurationV1& lifetime = record.lifetime.nominal == DurationV1{}
                                   ? record.half_life
                                   : record.lifetime.nominal;
  const std::uint64_t ratio = duration_ratio_q32(interval, lifetime);
  const std::uint64_t survival = survival_probability_q63(ratio);
  const std::uint64_t loss = kFixedPointScaleQ63V1 - survival;
  std::uint64_t probability = 0;
  if (!mul_div_u64(loss, kPopulationScaleV1, kFixedPointScaleQ63V1,
                   probability, true))
    return kPopulationScaleV1;
  return probability > kPopulationScaleV1 ? kPopulationScaleV1 : probability;
}

[[nodiscard]] bool add_signed(std::int64_t left, std::int64_t right,
                              std::int64_t& output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right))
    return false;
  output = left + right;
  return true;
}

[[nodiscard]] bool add_amount(
    std::array<PopulationEntryV1, kMaximumActiveIsotopesV1>& entries,
    std::size_t& count, std::uint32_t id, std::uint64_t amount) noexcept {
  if (amount == 0) return true;
  const std::size_t index = find_population(entries, count, id);
  if (index != kNoIndexV1) return checked_add_u64(entries[index].population_units, amount,
                                                   entries[index].population_units);
  if (count >= kMaximumActiveIsotopesV1) return false;
  std::size_t insert = 0;
  while (insert < count && entries[insert].isotope_id < id) ++insert;
  for (std::size_t i = count; i > insert; --i) entries[i] = entries[i - 1U];
  entries[insert] = {.isotope_id = id, .population_units = amount};
  ++count;
  return true;
}

struct EmissionTotalsV1 final {
  std::uint64_t energy_nev = 0;
  std::int64_t charge_units = 0;
  std::uint64_t nucleon_units = 0;
  UInt128V1 energy_accumulator{};
  SignedMagnitude128V1 charge_accumulator{};
  UInt128V1 nucleon_accumulator{};
};

[[nodiscard]] bool add_emission_totals(EmissionTotalsV1& totals,
                                       std::uint64_t decay_units,
                                       const EmissionProductV1& emission) noexcept {
  const UInt128V1 energy_product =
      u128_multiply_u64(decay_units, emission.energy_nev);
  const UInt128V1 nucleon_product =
      u128_multiply_u64(decay_units, emission.nucleon_units);
  UInt128V1 energy_sum{};
  UInt128V1 nucleon_sum{};
  if (!u128_add(totals.energy_accumulator, energy_product, energy_sum) ||
      !u128_add(totals.nucleon_accumulator, nucleon_product, nucleon_sum) ||
      !signed_magnitude_add_product(totals.charge_accumulator, decay_units,
                                    emission.charge_units))
    return false;
  totals.energy_accumulator = energy_sum;
  totals.nucleon_accumulator = nucleon_sum;
  return true;
}

[[nodiscard]] bool add_mode_emissions(EmissionTotalsV1& totals,
                                       std::uint64_t decay_units,
                                       const DecayModeV1& mode) noexcept {
  for (std::size_t i = 0; i < mode.emission_count; ++i)
    if (!add_emission_totals(totals, decay_units, mode.emissions[i])) return false;
  return true;
}

[[nodiscard]] bool finalize_emission_totals(EmissionTotalsV1& totals) noexcept {
  UInt128V1 rounded_energy{};
  UInt128V1 rounded_nucleons{};
  UInt128V1 rounded_charge{};
  if (!u128_add(totals.energy_accumulator, u128(kPopulationScaleV1 / 2U),
                rounded_energy) ||
      !u128_add(totals.nucleon_accumulator, u128(kPopulationScaleV1 / 2U),
                rounded_nucleons) ||
      !u128_add(totals.charge_accumulator.magnitude,
                u128(kPopulationScaleV1 / 2U), rounded_charge))
    return false;
  UInt128V1 energy{};
  UInt128V1 nucleons{};
  UInt128V1 charge{};
  std::uint64_t remainder = 0;
  if (!u128_divmod_u64(rounded_energy, kPopulationScaleV1, energy, remainder) ||
      !u128_divmod_u64(rounded_nucleons, kPopulationScaleV1, nucleons,
                       remainder) ||
      !u128_divmod_u64(rounded_charge, kPopulationScaleV1, charge, remainder) ||
      energy.high != 0 || nucleons.high != 0 || charge.high != 0)
    return false;
  totals.energy_nev = energy.low;
  totals.nucleon_units = nucleons.low;
  const bool negative = totals.charge_accumulator.negative;
  const std::uint64_t negative_limit =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1U;
  if ((!negative &&
       charge.low > static_cast<std::uint64_t>(
                        std::numeric_limits<std::int64_t>::max())) ||
      (negative && charge.low > negative_limit))
    return false;
  if (negative && charge.low == negative_limit)
    totals.charge_units = std::numeric_limits<std::int64_t>::min();
  else
    totals.charge_units = negative ? -static_cast<std::int64_t>(charge.low)
                                   : static_cast<std::int64_t>(charge.low);
  return true;
}

[[nodiscard]] bool cancellation_requested(const DecayAdvanceOptionsV1& options) noexcept {
  return options.cancellation != nullptr && options.cancellation->load(std::memory_order_relaxed);
}

[[nodiscard]] std::uint64_t splitmix64(std::uint64_t value) noexcept {
  value += 0x9e3779b97f4a7c15ULL;
  value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
  value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
  return value ^ (value >> 31U);
}

[[nodiscard]] bool add_work(std::uint64_t& work, std::uint64_t amount,
                            std::uint64_t budget) noexcept {
  if (amount > budget || work > budget - amount) return false;
  work += amount;
  return true;
}

[[nodiscard]] bool measure_slice_work(
    const IsotopeCatalogV1& catalog,
    const std::array<PopulationEntryV1, kMaximumActiveIsotopesV1>& entries,
    std::size_t count, std::uint64_t& measured, DecayStatusV1& failure) noexcept {
  measured = 0;
  failure = DecayStatusV1::Ready;
  for (std::size_t i = 0; i < count; ++i) {
    const auto* record = find_record(catalog, entries[i].isotope_id);
    if (record == nullptr) {
      failure = DecayStatusV1::UnknownReference;
      return false;
    }
    if (!checked_add_u64(measured, 1U, measured)) {
      failure = DecayStatusV1::ArithmeticOverflow;
      return false;
    }
    for (std::size_t mode = 0; mode < record->decay_mode_count; ++mode) {
      const auto& decay_mode = record->modes[mode];
      const std::uint64_t mode_work =
          1U + decay_mode.daughter_count + decay_mode.emission_count;
      if (!checked_add_u64(measured, mode_work, measured)) {
        failure = DecayStatusV1::ArithmeticOverflow;
        return false;
      }
    }
  }
  return true;
}

[[nodiscard]] bool measure_reachable_isotopes(
    const IsotopeCatalogV1& catalog, const PopulationStateV1& input,
    std::uint16_t maximum_chain_depth, std::uint32_t& reachable_count,
    bool& repeated_root_encountered, DecayStatusV1& failure) noexcept {
  reachable_count = 0;
  repeated_root_encountered = false;
  failure = DecayStatusV1::Ready;
  std::array<std::uint8_t, kMaximumCatalogRecordsV1> seen{};
  std::array<std::size_t, kMaximumCatalogRecordsV1> queue{};
  std::array<std::uint16_t, kMaximumCatalogRecordsV1> queue_depth{};
  std::size_t queue_size = 0;
  for (std::size_t i = 0; i < input.entry_count; ++i) {
    const std::size_t index = find_record_index(catalog, input.entries[i].isotope_id);
    if (index == kNoIndexV1) {
      failure = DecayStatusV1::UnknownReference;
      return false;
    }
    if (seen[index] == 0) {
      seen[index] = 1;
      queue[queue_size++] = index;
      queue_depth[queue_size - 1U] = 0;
    }
  }
  for (std::size_t head = 0; head < queue_size; ++head) {
    const auto& record = catalog.records[queue[head]];
    const std::uint16_t child_depth =
        static_cast<std::uint16_t>(queue_depth[head] + 1U);
    for (std::size_t mode = 0; mode < record.decay_mode_count; ++mode) {
      const auto& decay_mode = record.modes[mode];
      for (std::size_t daughter = 0; daughter < decay_mode.daughter_count; ++daughter) {
        const std::size_t index =
            find_record_index(catalog, decay_mode.daughter_isotope_ids[daughter]);
        if (index == kNoIndexV1) {
          failure = DecayStatusV1::UnknownReference;
          return false;
        }
        if (seen[index] == 0) {
          if (child_depth > maximum_chain_depth) {
            failure = DecayStatusV1::ChainDepthExceeded;
            return false;
          }
          if (queue_size >= kMaximumCatalogRecordsV1) {
            failure = DecayStatusV1::CapacityExceeded;
            return false;
          }
          seen[index] = 1;
          queue[queue_size++] = index;
          queue_depth[queue_size - 1U] = child_depth;
        }
      }
    }
  }
  for (std::size_t i = 0; i < queue_size && !repeated_root_encountered; ++i) {
    const auto& left = catalog.records[queue[i]];
    const bool left_decays =
        left.stability == IsotopeStabilityStatusV1::Unstable ||
        left.stability == IsotopeStabilityStatusV1::Metastable;
    if (!left_decays) continue;
    for (std::size_t j = 0; j < i; ++j) {
      const auto& right = catalog.records[queue[j]];
      const bool right_decays =
          right.stability == IsotopeStabilityStatusV1::Unstable ||
          right.stability == IsotopeStabilityStatusV1::Metastable;
      if (right_decays && left.half_life == right.half_life) {
        repeated_root_encountered = true;
        break;
      }
    }
  }
  reachable_count = static_cast<std::uint32_t>(queue_size);
  return true;
}

[[nodiscard]] std::uint64_t population_error_envelope(
    const PopulationStateV1& input) noexcept {
  std::uint64_t total = 0;
  for (std::size_t i = 0; i < input.entry_count; ++i) {
    if (!checked_add_u64(total, input.entries[i].population_units, total))
      return std::numeric_limits<std::uint64_t>::max();
  }
  return total;
}

[[nodiscard]] bool publish_candidate(const PopulationStateV1& input,
                                     const CanonicalTimeIntervalV1& interval,
                                     const DecayAdvanceOptionsV1& options,
                                     const std::array<PopulationEntryV1,
                                                      kMaximumActiveIsotopesV1>& entries,
                                     std::size_t count, const EmissionTotalsV1& emissions,
                                     std::uint64_t decayed_population_units,
                                     DecaySolverReceiptV1 solver_receipt,
                                     PopulationStateV1& candidate,
                                     DecayAdvanceResultV1& result,
                                     DecayStatusV1& failure) noexcept {
  failure = DecayStatusV1::Ready;
  if (count > options.budget.maximum_active_isotopes || count > kMaximumActiveIsotopesV1) {
    failure = DecayStatusV1::CapacityExceeded;
    return false;
  }
  candidate = input;
  candidate.entry_count = static_cast<std::uint16_t>(count);
  candidate.entries = entries;
  candidate.universe_tick = interval.universe_tick_end;
  if (!checked_add_duration(input.proper_time_elapsed, interval.proper_time_delta,
                            candidate.proper_time_elapsed)) {
    failure = DecayStatusV1::TimeOverflow;
    return false;
  }
  if (!checked_add_u64(input.emitted_energy_nev, emissions.energy_nev,
                       candidate.emitted_energy_nev)) {
    failure = DecayStatusV1::ArithmeticOverflow;
    return false;
  }
  if (candidate.emitted_energy_nev > candidate.declared_energy_budget_nev) {
    failure = candidate.declared_energy_budget_nev == 0 && emissions.energy_nev != 0
                  ? DecayStatusV1::EnergyBudgetMissing
                  : DecayStatusV1::EnergyBudgetExceeded;
    return false;
  }
  if (!add_signed(input.emitted_charge_units, emissions.charge_units,
                  candidate.emitted_charge_units)) {
    failure = DecayStatusV1::ArithmeticOverflow;
    return false;
  }
  if (!checked_add_u64(input.emitted_nucleon_units, emissions.nucleon_units,
                       candidate.emitted_nucleon_units)) {
    failure = DecayStatusV1::ArithmeticOverflow;
    return false;
  }
  candidate.solver_receipt = solver_receipt;
  seal_population(candidate);
  result.decayed_population_units = decayed_population_units;
  result.emitted_energy_nev = emissions.energy_nev;
  result.output_digest = candidate.canonical_digest;
  result.solver_receipt = solver_receipt;
  result.work_units = solver_receipt.work_units;
  return true;
}

[[nodiscard]] bool evolve_slice(
    const IsotopeCatalogV1& catalog,
    const std::array<PopulationEntryV1, kMaximumActiveIsotopesV1>& current,
    std::size_t current_count, const DurationV1& slice_duration,
    std::array<PopulationEntryV1, kMaximumActiveIsotopesV1>& next,
    std::size_t& next_count, EmissionTotalsV1& emissions,
    std::uint64_t& decayed_population_units, DecayStatusV1& failure) noexcept {
  failure = DecayStatusV1::Ready;
  next = {};
  next_count = 0;
  for (std::size_t i = 0; i < current_count; ++i) {
    const auto* record = find_record(catalog, current[i].isotope_id);
    if (record == nullptr) {
      failure = DecayStatusV1::UnknownReference;
      return false;
    }
    if (record->stability == IsotopeStabilityStatusV1::Stable ||
        record->stability == IsotopeStabilityStatusV1::Unknown) {
      if (!add_amount(next, next_count, current[i].isotope_id,
                      current[i].population_units)) {
        failure = DecayStatusV1::CapacityExceeded;
        return false;
      }
      continue;
    }
    const std::uint64_t p = decay_probability_units(*record, slice_duration);
    std::uint64_t decayed = 0;
    if (!mul_div_u64(current[i].population_units, p, kPopulationScaleV1,
                     decayed, true)) {
      failure = DecayStatusV1::ArithmeticOverflow;
      return false;
    }
    const std::uint64_t survivors = current[i].population_units - decayed;
    if (!add_amount(next, next_count, current[i].isotope_id, survivors)) {
      failure = DecayStatusV1::CapacityExceeded;
      return false;
    }
    if (decayed == 0) continue;
    if (!checked_add_u64(decayed_population_units, decayed,
                         decayed_population_units)) {
      failure = DecayStatusV1::ArithmeticOverflow;
      return false;
    }
    std::uint64_t distributed = 0;
    for (std::size_t mode_index = 0; mode_index < record->decay_mode_count; ++mode_index) {
      const auto& mode = record->modes[mode_index];
      if (mode.kind == DecayModeKindV1::SpontaneousFission) {
        failure = DecayStatusV1::UnsupportedFissionDistribution;
        return false;
      }
      std::uint64_t mode_amount = 0;
      if (mode_index + 1U == record->decay_mode_count) {
        mode_amount = decayed - distributed;
      } else if (!mul_div_u64(decayed, mode.branch_nano, kBranchScaleV1,
                              mode_amount, false)) {
        failure = DecayStatusV1::ArithmeticOverflow;
        return false;
      }
      distributed += mode_amount;
      for (std::size_t daughter = 0; daughter < mode.daughter_count; ++daughter)
        if (!add_amount(next, next_count, mode.daughter_isotope_ids[daughter], mode_amount)) {
          failure = DecayStatusV1::CapacityExceeded;
          return false;
        }
      if (!add_mode_emissions(emissions, mode_amount, mode)) {
        failure = DecayStatusV1::ArithmeticOverflow;
        return false;
      }
    }
  }
  return true;
}

void encode_solver_receipt(EncoderV1& encoder,
                          const DecaySolverReceiptV1& receipt) noexcept {
  encoder.u32(receipt.solver_version);
  encoder.byte(static_cast<std::uint8_t>(receipt.solver_kind));
  encoder.byte(receipt.repeated_root_handled);
  encoder.byte(receipt.reconciliation_required);
  encoder.u32(receipt.reachable_isotope_count);
  encoder.u64(receipt.work_units);
  encoder.u64(receipt.error_bound_units);
  encoder.u64(receipt.tolerance_units);
}

void seal_solver_receipt(DecaySolverReceiptV1& receipt) noexcept {
  EncoderV1 encoder;
  encode_solver_receipt(encoder, receipt);
  receipt.receipt_digest = encoder.digest;
}

[[nodiscard]] bool duration_less(const DurationV1& left,
                                 const DurationV1& right) noexcept {
  return left.whole_seconds < right.whole_seconds ||
         (left.whole_seconds == right.whole_seconds &&
          left.attoseconds < right.attoseconds);
}

[[nodiscard]] std::uint64_t event_hash(const CanonicalTimeIntervalV1& interval,
                                       const IsotopeCatalogV1& catalog,
                                       const DecayAdvanceOptionsV1& options,
                                       std::uint32_t isotope_id,
                                       std::uint64_t lineage_id,
                                       std::uint64_t parent_event_id,
                                       std::uint64_t purpose_id,
                                       std::uint16_t chain_depth) noexcept {
  EncoderV1 encoder;
  encoder.u64(options.random_domain_id);
  encoder.u64(options.random_sequence);
  encoder.u64(interval.universe_id);
  encoder.u64(interval.world_id);
  encoder.u64(interval.law_id);
  encoder.u64(interval.law_generation);
  encoder.u64(interval.universe_tick_start);
  encoder.u64(interval.universe_tick_end);
  encode_duration(encoder, interval.proper_time_delta);
  encoder.u64(interval.time_receipt_id);
  encoder.u64(interval.time_receipt_digest);
  encoder.u64(catalog.canonical_digest);
  encoder.u32(isotope_id);
  encoder.u64(lineage_id);
  encoder.u64(parent_event_id);
  encoder.u64(purpose_id);
  encoder.u16(chain_depth);
  return encoder.digest;
}

[[nodiscard]] std::uint64_t event_random_word(const CanonicalTimeIntervalV1& interval,
                                              const IsotopeCatalogV1& catalog,
                                              const DecayAdvanceOptionsV1& options,
                                              std::uint32_t isotope_id,
                                              std::uint64_t lineage_id,
                                              std::uint64_t parent_event_id,
                                              std::uint64_t purpose_id,
                                              std::uint16_t chain_depth) noexcept {
  return splitmix64(event_hash(interval, catalog, options, isotope_id, lineage_id,
                               parent_event_id, purpose_id, chain_depth) ^
                    0xD3C4A9E7ULL);
}

[[nodiscard]] bool event_less(const DecayEventV1& left,
                              const DecayEventV1& right) noexcept {
  if (left.elapsed != right.elapsed) return duration_less(left.elapsed, right.elapsed);
  if (left.event_id != right.event_id) return left.event_id < right.event_id;
  return left.lineage_id < right.lineage_id;
}

void event_sift_up(std::span<DecayEventV1> storage, std::size_t index) noexcept {
  while (index != 0) {
    const std::size_t parent = (index - 1U) / 2U;
    if (!event_less(storage[index], storage[parent])) return;
    std::swap(storage[index], storage[parent]);
    index = parent;
  }
}

void event_sift_down(std::span<DecayEventV1> storage, std::size_t size,
                     std::size_t index) noexcept {
  for (;;) {
    const std::size_t left = index * 2U + 1U;
    if (left >= size) return;
    const std::size_t right = left + 1U;
    std::size_t child = left;
    if (right < size && event_less(storage[right], storage[left])) child = right;
    if (!event_less(storage[child], storage[index])) return;
    std::swap(storage[index], storage[child]);
    index = child;
  }
}

[[nodiscard]] bool event_push(std::span<DecayEventV1> storage, std::size_t& size,
                              const DecayEventV1& event) noexcept {
  if (size >= storage.size()) return false;
  storage[size] = event;
  event_sift_up(storage, size);
  ++size;
  return true;
}

[[nodiscard]] bool event_pop(std::span<DecayEventV1> storage, std::size_t& size,
                             DecayEventV1& event) noexcept {
  if (size == 0) return false;
  event = storage[0];
  --size;
  if (size != 0) {
    storage[0] = storage[size];
    event_sift_down(storage, size, 0);
  }
  return true;
}

[[nodiscard]] std::uint64_t log2_fraction_q32(std::uint64_t uniform_q63) noexcept {
  constexpr std::uint64_t kLnTwoQ63 = 6'393'154'322'601'327'829ULL;
  if (uniform_q63 == 0) uniform_q63 = 1;
  unsigned msb = 0;
  std::uint64_t probe = uniform_q63;
  while (probe >>= 1U) ++msb;
  const std::uint64_t mantissa = uniform_q63 << (63U - msb);
  const std::uint64_t numerator = mantissa - kFixedPointScaleQ63V1;
  UInt128V1 denominator{};
  if (!u128_add(u128(mantissa), u128(kFixedPointScaleQ63V1), denominator))
    return 0;
  const std::uint64_t x = divide_q63_wide(numerator, denominator);
  const std::uint64_t x2 = mul_q63(x, x);
  std::uint64_t power = x;
  std::uint64_t sum = x;
  for (std::uint64_t n = 3; n <= 23U; n += 2U) {
    power = mul_q63(power, x2);
    sum += power / n;
  }
  const std::uint64_t ln_mantissa = std::min<std::uint64_t>(
      kFixedPointScaleQ63V1 - 1U, sum * 2U);
  return divide_q63(ln_mantissa, kLnTwoQ63) >> 31U;
}

[[nodiscard]] std::uint64_t negative_log2_uniform_q32(std::uint64_t random) noexcept {
  const std::uint64_t uniform_q63 = random >> 1U;
  if (uniform_q63 == 0) return std::numeric_limits<std::uint64_t>::max();
  unsigned msb = 0;
  std::uint64_t probe = uniform_q63;
  while (probe >>= 1U) ++msb;
  const std::uint64_t fractional = log2_fraction_q32(uniform_q63);
  const std::uint64_t whole = static_cast<std::uint64_t>(63U - msb) << 32U;
  return whole > fractional ? whole - fractional : 1U;
}

[[nodiscard]] bool schedule_event(const IsotopeCatalogV1& catalog,
                                  const CanonicalTimeIntervalV1& interval,
                                  const DecayAdvanceOptionsV1& options,
                                  std::uint32_t isotope_id,
                                  std::uint64_t lineage_id,
                                  std::uint64_t parent_event_id,
                                  std::uint64_t purpose_id,
                                  std::uint16_t chain_depth,
                                  const DurationV1& base_elapsed,
                                  std::span<DecayEventV1> storage,
                                  std::size_t& queue_size,
                                  DecayStatusV1& failure) noexcept {
  const auto* record = find_record(catalog, isotope_id);
  if (record == nullptr) {
    failure = DecayStatusV1::UnknownReference;
    return false;
  }
  if (chain_depth > options.budget.maximum_chain_depth) {
    failure = DecayStatusV1::ChainDepthExceeded;
    return false;
  }
  const DurationV1 lifetime = record->lifetime.nominal == DurationV1{}
                                  ? record->half_life
                                  : record->lifetime.nominal;
  const std::uint64_t random = event_random_word(interval, catalog, options,
                                                  isotope_id, lineage_id,
                                                  parent_event_id, purpose_id,
                                                  chain_depth);
  const std::uint64_t wait_ratio = negative_log2_uniform_q32(random);
  DurationV1 wait_elapsed{};
  DurationV1 elapsed{};
  if (!multiply_duration_q32(lifetime, wait_ratio, wait_elapsed) ||
      !checked_add_duration(base_elapsed, wait_elapsed, elapsed)) {
    failure = DecayStatusV1::TimeOverflow;
    return false;
  }
  const DecayEventV1 event{.elapsed = elapsed,
                           .isotope_id = isotope_id,
                           .chain_depth = chain_depth,
                           .lineage_id = lineage_id,
                           .parent_event_id = parent_event_id,
                           .event_id = event_hash(interval, catalog, options,
                                                  isotope_id, lineage_id,
                                                  parent_event_id, purpose_id,
                                                  chain_depth),
                           .purpose_id = purpose_id};
  if (!event_push(storage, queue_size, event)) {
    failure = storage.empty() ? DecayStatusV1::EventStorageExhausted
                              : DecayStatusV1::EventQueueOverflow;
    return false;
  }
  return true;
}

[[nodiscard]] bool select_mode(const DecayModeV1* modes, std::size_t count,
                               std::uint64_t random, const DecayModeV1*& selected) noexcept {
  std::uint64_t cumulative = 0;
  const std::uint64_t draw = random % kBranchScaleV1;
  selected = nullptr;
  for (std::size_t i = 0; i < count; ++i) {
    cumulative += modes[i].branch_nano;
    if (draw < cumulative) {
      selected = &modes[i];
      return true;
    }
  }
  return false;
}

[[nodiscard]] bool evolve_continuous_events(
    const IsotopeCatalogV1& catalog, const PopulationStateV1& input,
    const CanonicalTimeIntervalV1& interval, const DecayAdvanceOptionsV1& options,
    std::array<PopulationEntryV1, kMaximumActiveIsotopesV1>& entries,
    std::size_t& count, EmissionTotalsV1& emissions,
    std::uint64_t& decayed_population_units, std::uint64_t& work,
    DecayStatusV1& failure) noexcept {
  failure = DecayStatusV1::Ready;
  if (options.event_storage.events.empty()) {
    failure = DecayStatusV1::EventStorageExhausted;
    return false;
  }
  const std::span<DecayEventV1> storage = options.event_storage.events;
  std::size_t queue_size = 0;
  std::uint64_t sampled_atoms = 0;
  entries = {};
  count = 0;
  for (std::size_t i = 0; i < input.entry_count; ++i) {
    const auto& entry = input.entries[i];
    if (entry.population_units % kPopulationScaleV1 != 0) {
      failure = DecayStatusV1::SamplePopulationUnsupported;
      return false;
    }
    const std::uint64_t atoms = entry.population_units / kPopulationScaleV1;
    if (atoms > options.budget.maximum_sample_atoms ||
        !checked_add_u64(sampled_atoms, atoms, sampled_atoms) ||
        sampled_atoms > options.budget.maximum_sample_atoms) {
      failure = DecayStatusV1::SamplePopulationUnsupported;
      return false;
    }
    if (!add_work(work, atoms, options.budget.maximum_work_units)) {
      failure = DecayStatusV1::WorkBudgetExceeded;
      return false;
    }
    const auto* record = find_record(catalog, entry.isotope_id);
    if (record == nullptr) {
      failure = DecayStatusV1::UnknownReference;
      return false;
    }
    if (record->stability == IsotopeStabilityStatusV1::Stable ||
        record->stability == IsotopeStabilityStatusV1::Unknown) {
      if (!add_amount(entries, count, entry.isotope_id, entry.population_units)) {
        failure = DecayStatusV1::CapacityExceeded;
        return false;
      }
      continue;
    }
    for (std::uint64_t atom = 0; atom < atoms; ++atom) {
      if (!add_work(work, 1, options.budget.maximum_work_units)) {
        failure = DecayStatusV1::WorkBudgetExceeded;
        return false;
      }
      const std::uint64_t lineage = splitmix64(
          (static_cast<std::uint64_t>(entry.isotope_id) << 32U) ^ atom ^
          options.random_domain_id);
      if (!schedule_event(catalog, interval, options, entry.isotope_id, lineage,
                          0, 0x1000ULL, 0, DurationV1{}, storage, queue_size,
                          failure))
        return false;
    }
  }

  const DurationV1 limit = interval.proper_time_delta;
  while (queue_size != 0) {
    if (cancellation_requested(options)) {
      failure = DecayStatusV1::Cancelled;
      return false;
    }
    DecayEventV1 event{};
    if (!event_pop(storage, queue_size, event)) {
      failure = DecayStatusV1::EventQueueOverflow;
      return false;
    }
    if (!add_work(work, 1, options.budget.maximum_work_units)) {
      failure = DecayStatusV1::WorkBudgetExceeded;
      return false;
    }
    if (!duration_less(event.elapsed, limit)) {
      if (!add_amount(entries, count, event.isotope_id, kPopulationScaleV1)) {
        failure = DecayStatusV1::CapacityExceeded;
        return false;
      }
      continue;
    }
    const auto* record = find_record(catalog, event.isotope_id);
    if (record == nullptr) {
      failure = DecayStatusV1::UnknownReference;
      return false;
    }
    const DecayModeV1* selected = nullptr;
    if (!select_mode(record->modes.data(), record->decay_mode_count,
                     event_random_word(interval, catalog, options, event.isotope_id,
                                       event.lineage_id, event.parent_event_id,
                                       event.purpose_id ^ 0x55ULL,
                                       event.chain_depth),
                     selected) || selected == nullptr)
      {
        failure = DecayStatusV1::InvalidBranching;
        return false;
      }
    if (selected->kind == DecayModeKindV1::SpontaneousFission) {
      failure = DecayStatusV1::UnsupportedFissionDistribution;
      return false;
    }
    if (!checked_add_u64(decayed_population_units, kPopulationScaleV1,
                         decayed_population_units) ||
        !add_mode_emissions(emissions, kPopulationScaleV1, *selected))
      {
        failure = DecayStatusV1::ArithmeticOverflow;
        return false;
      }
    for (std::size_t d = 0; d < selected->daughter_count; ++d) {
      const auto* daughter = find_record(catalog, selected->daughter_isotope_ids[d]);
      if (daughter == nullptr) {
        failure = DecayStatusV1::UnknownReference;
        return false;
      }
      const std::uint64_t child_lineage = splitmix64(
          event.lineage_id ^ (static_cast<std::uint64_t>(d) + 1U) *
                                0x9e3779b97f4a7c15ULL);
      if (daughter->stability == IsotopeStabilityStatusV1::Stable ||
          daughter->stability == IsotopeStabilityStatusV1::Unknown) {
        if (!add_amount(entries, count, daughter->isotope_id,
                        kPopulationScaleV1)) {
          failure = DecayStatusV1::CapacityExceeded;
          return false;
        }
      } else if (!schedule_event(catalog, interval, options, daughter->isotope_id,
                                 child_lineage, event.event_id,
                                 0x2000ULL + d,
                                 static_cast<std::uint16_t>(event.chain_depth + 1U),
                                 event.elapsed, storage, queue_size, failure)) {
        return false;
      } else if (!add_work(work, 1, options.budget.maximum_work_units)) {
        failure = DecayStatusV1::WorkBudgetExceeded;
        return false;
      }
    }
  }
  return true;
}

}  // namespace

std::uint32_t canonical_isotope_size(const IsotopeRecordV1& record) noexcept {
  EncoderV1 encoder;
  encode_isotope_body(encoder, record);
  return encoder.size;
}

std::uint64_t canonical_isotope_digest(const IsotopeRecordV1& record) noexcept {
  EncoderV1 encoder;
  encode_isotope_body(encoder, record);
  return encoder.digest;
}

void seal_isotope(IsotopeRecordV1& record) noexcept {
  record.record_digest = canonical_isotope_digest(record);
}

std::uint32_t canonical_catalog_size(const IsotopeCatalogV1& catalog) noexcept {
  EncoderV1 encoder;
  encode_catalog_body(encoder, catalog);
  return encoder.size;
}

std::uint64_t canonical_catalog_digest(const IsotopeCatalogV1& catalog) noexcept {
  EncoderV1 encoder;
  encode_catalog_body(encoder, catalog);
  return encoder.digest;
}

void seal_catalog(IsotopeCatalogV1& catalog) noexcept {
  catalog.canonical_size = canonical_catalog_size(catalog);
  catalog.canonical_digest = canonical_catalog_digest(catalog);
}

std::uint32_t canonical_population_size(const PopulationStateV1& state) noexcept {
  EncoderV1 encoder;
  encode_population_body(encoder, state);
  return encoder.size;
}

std::uint64_t canonical_population_digest(const PopulationStateV1& state) noexcept {
  EncoderV1 encoder;
  encode_population_body(encoder, state);
  return encoder.digest;
}

void seal_population(PopulationStateV1& state) noexcept {
  state.canonical_size = canonical_population_size(state);
  state.canonical_digest = canonical_population_digest(state);
}

DecayStatusV1 validate_catalog(const IsotopeCatalogV1& catalog) noexcept {
  if (catalog.contract_version != kIsotopeDecayContractVersionV1)
    return DecayStatusV1::UnsupportedContractVersion;
  if (catalog.record_count == 0 || catalog.record_count > kMaximumCatalogRecordsV1)
    return DecayStatusV1::CapacityExceeded;
  if (catalog.provenance.completeness != 0)
    return DecayStatusV1::InvalidSourceCompleteness;
  if (!provenance_valid(catalog.provenance) || !all_zero(catalog.reserved) ||
      catalog.reserved0 != 0)
    return DecayStatusV1::InvalidProvenance;
  if (catalog.canonical_size != canonical_catalog_size(catalog))
    return DecayStatusV1::NonCanonicalSize;
  if (catalog.canonical_digest != canonical_catalog_digest(catalog))
    return DecayStatusV1::NonCanonicalDigest;
  for (std::size_t i = 0; i < catalog.record_count; ++i) {
    const auto& record = catalog.records[i];
    if (record.isotope_id == 0 || record.atomic_number == 0 ||
        record.nucleon_number < record.atomic_number)
      return DecayStatusV1::MissingIdentity;
    if (i != 0 && catalog.records[i - 1U].isotope_id >= record.isotope_id)
      return DecayStatusV1::DuplicateOrUnsorted;
    if (!known_stability(record.stability) || !duration_valid(record.half_life) ||
        !duration_valid(record.half_life_uncertainty))
      return DecayStatusV1::InvalidHalfLife;
    if (record.provenance.completeness != 0)
      return DecayStatusV1::InvalidSourceCompleteness;
    if (!provenance_valid(record.provenance) || !all_zero(record.reserved) ||
        record.record_digest != canonical_isotope_digest(record))
      return DecayStatusV1::InvalidProvenance;
    if (!nuclear_key_valid(record.state_key, record.atomic_number,
                           record.nucleon_number))
      return DecayStatusV1::InvalidNuclearState;
    if (record.lifetime.uncertainty_operator < LifetimeOperatorV1::Exact ||
        record.lifetime.uncertainty_operator > LifetimeOperatorV1::Unknown ||
        record.lifetime.source_kind < LifetimeSourceKindV1::HalfLife ||
        record.lifetime.source_kind > LifetimeSourceKindV1::Unknown)
      return DecayStatusV1::InvalidEnum;
    if (!lifetime_valid(record.lifetime) ||
        record.lifetime.nominal != record.half_life ||
        record.lifetime.lower_uncertainty != record.half_life_uncertainty)
      return DecayStatusV1::InvalidLifetimeReceipt;
    if (record.decay_mode_count > kMaximumDecayModesV1)
      return DecayStatusV1::CapacityExceeded;
    const bool decaying = record.stability == IsotopeStabilityStatusV1::Unstable ||
                          record.stability == IsotopeStabilityStatusV1::Metastable;
    if ((record.stability == IsotopeStabilityStatusV1::Stable ||
         record.stability == IsotopeStabilityStatusV1::Unknown) &&
        (!duration_zero(record.half_life) ||
         !duration_zero(record.half_life_uncertainty) || record.decay_mode_count != 0))
      return DecayStatusV1::InvalidHalfLife;
    if (decaying && (duration_zero(record.half_life) || record.decay_mode_count == 0))
      return DecayStatusV1::InvalidHalfLife;
    std::uint64_t branch_sum = 0;
    std::uint64_t relative_intensity_sum = 0;
    std::uint64_t normalization_receipt = 0;
    bool saw_relative_intensity = false;
    bool saw_probability = false;
    for (std::size_t mode_index = 0; mode_index < record.decay_mode_count; ++mode_index) {
      const auto& mode = record.modes[mode_index];
      const bool fission = mode.kind == DecayModeKindV1::SpontaneousFission;
      if (mode.mode_id == 0 || !known_mode(mode.kind) || mode.branch_nano == 0 ||
          (mode.daughter_count == 0 && !fission) ||
          mode.daughter_count > kMaximumDaughtersV1 ||
          mode.emission_count > kMaximumEmissionsV1 || !all_zero(mode.reserved) ||
          mode.reserved_measure != 0)
        return DecayStatusV1::InvalidMode;
      if (mode.branch_measure == BranchMeasureV1::NormalizedProbability) {
        if (mode.relative_intensity_nano != 0 || mode.branch_normalization_receipt_id != 0)
          return DecayStatusV1::InvalidBranching;
        saw_probability = true;
      } else if (mode.branch_measure == BranchMeasureV1::RelativeEmissionIntensity) {
        if (mode.relative_intensity_nano == 0 || mode.branch_normalization_receipt_id == 0)
          return DecayStatusV1::InvalidBranching;
        if (normalization_receipt == 0)
          normalization_receipt = mode.branch_normalization_receipt_id;
        if (normalization_receipt != mode.branch_normalization_receipt_id)
          return DecayStatusV1::InvalidBranching;
        if (relative_intensity_sum > std::numeric_limits<std::uint64_t>::max() -
                                        mode.relative_intensity_nano)
          return DecayStatusV1::InvalidBranching;
        relative_intensity_sum += mode.relative_intensity_nano;
        saw_relative_intensity = true;
      } else {
        return DecayStatusV1::InvalidEnum;
      }
      if (fission && mode.fission_yield.completeness != 0)
        return DecayStatusV1::InvalidSourceCompleteness;
      if (fission && !fission_reference_valid(mode.fission_yield))
        return DecayStatusV1::MissingFissionYield;
      if (!fission && mode.fission_yield != FissionYieldReferenceV1{})
        return DecayStatusV1::InvalidMode;
      if (mode_index != 0 && record.modes[mode_index - 1U].mode_id >= mode.mode_id)
        return DecayStatusV1::DuplicateOrUnsorted;
      branch_sum += mode.branch_nano;
      UInt128V1 energy_sum = u128(mode.residual_energy_nev);
      std::uint32_t daughter_z = 0;
      std::uint32_t daughter_a = 0;
      for (std::size_t daughter = 0; daughter < mode.daughter_count; ++daughter) {
        if (mode.daughter_isotope_ids[daughter] == 0 ||
            mode.daughter_isotope_ids[daughter] == record.isotope_id ||
            (daughter != 0 && mode.daughter_isotope_ids[daughter - 1U] ==
                                  mode.daughter_isotope_ids[daughter]))
          return DecayStatusV1::InvalidDaughter;
        const auto* daughter_record = find_record(catalog, mode.daughter_isotope_ids[daughter]);
        if (daughter_record == nullptr) return DecayStatusV1::UnknownReference;
        daughter_z += daughter_record->atomic_number;
        daughter_a += daughter_record->nucleon_number;
      }
      if (fission) {
        daughter_z = mode.fission_yield.expected_fragment_charge_units;
        daughter_a = mode.fission_yield.expected_fragment_nucleon_units;
      }
      for (std::size_t emission = 0; emission < mode.emission_count; ++emission) {
        const auto& product = mode.emissions[emission];
        if (!known_emission(product.kind) || product.reserved0 != 0 ||
            !spectrum_valid(product.spectrum))
          return DecayStatusV1::InvalidMode;
        if (!u128_add(energy_sum, u128(product.energy_nev), energy_sum))
          return DecayStatusV1::InvalidEnergy;
        const std::int64_t charge = static_cast<std::int64_t>(daughter_z) +
                                    static_cast<std::int64_t>(product.charge_units);
        if (charge < 0 || charge > std::numeric_limits<std::uint16_t>::max())
          return DecayStatusV1::ConservationViolation;
        daughter_z = static_cast<std::uint32_t>(charge);
        daughter_a += product.nucleon_units;
      }
      if (u128_compare(energy_sum, u128(mode.q_value_nev)) != 0 ||
          daughter_z != record.atomic_number || daughter_a != record.nucleon_number)
        return energy_sum.high != 0
                   ? DecayStatusV1::InvalidEnergy
                   : DecayStatusV1::ConservationViolation;
      for (std::size_t daughter = mode.daughter_count; daughter < kMaximumDaughtersV1;
           ++daughter)
        if (mode.daughter_isotope_ids[daughter] != 0)
          return DecayStatusV1::ReservedNonZero;
      for (std::size_t emission = mode.emission_count; emission < kMaximumEmissionsV1;
           ++emission)
        if (!empty_emission(mode.emissions[emission])) return DecayStatusV1::ReservedNonZero;
    }
    for (std::size_t mode_index = record.decay_mode_count;
         mode_index < kMaximumDecayModesV1; ++mode_index)
      if (!empty_mode(record.modes[mode_index])) return DecayStatusV1::ReservedNonZero;
    if (decaying && branch_sum != kBranchScaleV1) return DecayStatusV1::InvalidBranching;
    if (saw_relative_intensity && saw_probability) return DecayStatusV1::InvalidBranching;
    if (saw_relative_intensity && relative_intensity_sum == 0)
      return DecayStatusV1::InvalidBranching;
  }
  for (std::size_t i = catalog.record_count; i < kMaximumCatalogRecordsV1; ++i)
    if (!empty_record(catalog.records[i])) return DecayStatusV1::ReservedNonZero;

  // A decay graph is a directed acyclic material transition graph in V1.  A
  // cycle would make a bounded Bateman chain undefined and would let a
  // malformed record manufacture matter indefinitely.  Validate cycles with
  // fixed stack storage; no dense matrix or heap traversal is introduced.
  std::array<std::uint8_t, kMaximumCatalogRecordsV1> colour{};
  struct FrameV1 {
    std::size_t record_index = 0;
    std::size_t mode_index = 0;
    std::size_t daughter_index = 0;
  };
  std::array<FrameV1, kMaximumCatalogRecordsV1> stack{};
  for (std::size_t root = 0; root < catalog.record_count; ++root) {
    if (colour[root] != 0) continue;
    std::size_t stack_size = 0;
    stack[stack_size++] = {.record_index = root};
    colour[root] = 1;
    while (stack_size != 0) {
      auto& frame = stack[stack_size - 1U];
      const auto& record = catalog.records[frame.record_index];
      bool advanced = false;
      while (frame.mode_index < record.decay_mode_count) {
        const auto& mode = record.modes[frame.mode_index];
        if (frame.daughter_index >= mode.daughter_count) {
          ++frame.mode_index;
          frame.daughter_index = 0;
          continue;
        }
        const std::uint32_t daughter_id =
            mode.daughter_isotope_ids[frame.daughter_index++];
        std::size_t daughter_index = 0;
        while (daughter_index < catalog.record_count &&
               catalog.records[daughter_index].isotope_id != daughter_id)
          ++daughter_index;
        if (daughter_index == catalog.record_count) return DecayStatusV1::UnknownReference;
        if (colour[daughter_index] == 1) return DecayStatusV1::InvalidDaughter;
        if (colour[daughter_index] == 0) {
          if (stack_size >= kMaximumCatalogRecordsV1)
            return DecayStatusV1::CapacityExceeded;
          colour[daughter_index] = 1;
          stack[stack_size++] = {.record_index = daughter_index};
          advanced = true;
          break;
        }
      }
      if (!advanced) {
        colour[frame.record_index] = 2;
        --stack_size;
      }
    }
  }
  return DecayStatusV1::Ready;
}

DecayStatusV1 validate_population(const IsotopeCatalogV1& catalog,
                                   const PopulationStateV1& state) noexcept {
  if (validate_catalog(catalog) != DecayStatusV1::Ready)
    return DecayStatusV1::InvalidCatalog;
  if (state.contract_version != kIsotopeDecayContractVersionV1)
    return DecayStatusV1::UnsupportedContractVersion;
  if (!duration_valid(state.proper_time_elapsed) || state.universe_id == 0 ||
      state.world_id == 0 || state.law_id == 0 || state.law_generation == 0 ||
      state.catalog_digest != catalog.canonical_digest || state.entry_count == 0 ||
      state.entry_count > kMaximumActiveIsotopesV1 || state.emitted_energy_nev >
          state.declared_energy_budget_nev || !all_zero(state.reserved) ||
      state.reserved0 != 0 || !solver_receipt_valid(state.solver_receipt))
    return DecayStatusV1::InvalidPopulation;
  if (state.canonical_size != canonical_population_size(state) ||
      state.canonical_digest != canonical_population_digest(state))
    return state.canonical_size != canonical_population_size(state)
               ? DecayStatusV1::NonCanonicalSize
               : DecayStatusV1::NonCanonicalDigest;
  for (std::size_t i = 0; i < state.entry_count; ++i) {
    const auto& entry = state.entries[i];
    if (entry.isotope_id == 0 || entry.population_units == 0 || entry.reserved0 != 0 ||
        find_record(catalog, entry.isotope_id) == nullptr)
      return DecayStatusV1::InvalidPopulation;
    if (i != 0 && state.entries[i - 1U].isotope_id >= entry.isotope_id)
      return DecayStatusV1::DuplicateOrUnsorted;
  }
  for (std::size_t i = state.entry_count; i < kMaximumActiveIsotopesV1; ++i)
    if (state.entries[i] != PopulationEntryV1{}) return DecayStatusV1::ReservedNonZero;
  return DecayStatusV1::Ready;
}

DecayAdvanceResultV1 advance_decay(const IsotopeCatalogV1& catalog,
                                   const PopulationStateV1& input,
                                   const CanonicalTimeIntervalV1& interval,
                                   const DecayAdvanceOptionsV1& options,
                                   PopulationStateV1& output) noexcept {
  DecayAdvanceResultV1 result{};
  const PopulationStateV1 untouched = output;
  if (cancellation_requested(options)) {
    result.status = DecayStatusV1::Cancelled;
    return result;
  }
  if (validate_population(catalog, input) != DecayStatusV1::Ready) {
    result.status = DecayStatusV1::InvalidPopulation;
    return result;
  }
  if (options.mode < DecayEvaluationModeV1::Expectation ||
      options.mode > DecayEvaluationModeV1::CoarseExpectation ||
      options.budget.reserved0 != 0 || options.reserved0 != 0 || options.reserved1 != 0 ||
      options.budget.maximum_active_isotopes == 0 ||
      options.budget.maximum_active_isotopes > kMaximumActiveIsotopesV1 ||
      options.budget.maximum_chain_depth == 0 ||
      options.budget.maximum_chain_depth > kMaximumChainDepthV1 ||
      options.budget.maximum_work_units == 0 ||
      options.budget.maximum_sample_atoms == 0 ||
      options.budget.maximum_sample_atoms > kMaximumSampleAtomsV1)
    {
      result.status = DecayStatusV1::WorkBudgetExceeded;
      return result;
    }
  if (input.universe_id != interval.universe_id || input.world_id != interval.world_id) {
    result.status = input.universe_id != interval.universe_id ? DecayStatusV1::ForeignUniverse
                                                               : DecayStatusV1::ForeignWorld;
    return result;
  }
  if (input.law_id != interval.law_id || input.law_generation != interval.law_generation) {
    result.status = DecayStatusV1::StaleLaw;
    return result;
  }
  if (interval.universe_tick_end < interval.universe_tick_start ||
      interval.time_receipt_id == 0 || interval.time_receipt_digest == 0 ||
      !duration_valid(interval.proper_time_delta) ||
      (interval.universe_tick_start != input.universe_tick ||
       (interval.universe_tick_end == interval.universe_tick_start &&
        !duration_zero(interval.proper_time_delta)))) {
    result.status = DecayStatusV1::InvalidTimeInterval;
    return result;
  }
  if (interval.universe_tick_end == interval.universe_tick_start &&
      duration_zero(interval.proper_time_delta)) {
    output = input;
    result.status = DecayStatusV1::Ready;
    result.output_digest = input.canonical_digest;
    return result;
  }
  if (options.mode == DecayEvaluationModeV1::DeterministicSampled &&
      (options.random_domain_id == 0 || options.random_sequence == 0)) {
    result.status = DecayStatusV1::InvalidRandomIdentity;
    return result;
  }
  // V1 validates a separate fission-yield receipt but does not materialize its
  // external fragment distribution.  Never collapse that distribution into a
  // fake two-daughter mode: fail closed until a reviewed yield consumer is
  // supplied at the owning integration boundary.
  for (std::size_t record_index = 0; record_index < catalog.record_count;
       ++record_index)
    for (std::size_t mode_index = 0;
         mode_index < catalog.records[record_index].decay_mode_count; ++mode_index)
      if (catalog.records[record_index].modes[mode_index].kind ==
          DecayModeKindV1::SpontaneousFission) {
        result.status = DecayStatusV1::UnsupportedFissionDistribution;
        return result;
      }

  std::array<PopulationEntryV1, kMaximumActiveIsotopesV1> entries{};
  std::size_t count = 0;
  EmissionTotalsV1 emissions{};
  std::uint64_t decayed_population_units = 0;
  std::uint64_t work = 0;
  std::uint32_t reachable_isotope_count = 0;
  bool repeated_root_encountered = false;
  DecayStatusV1 reach_failure = DecayStatusV1::Ready;
  if (!measure_reachable_isotopes(catalog, input, options.budget.maximum_chain_depth,
                                  reachable_isotope_count,
                                  repeated_root_encountered, reach_failure)) {
    result.status = reach_failure == DecayStatusV1::Ready
                        ? DecayStatusV1::UnknownReference
                        : reach_failure;
    return result;
  }
  DecaySolverReceiptV1 solver_receipt{};
  solver_receipt.solver_kind = options.mode == DecayEvaluationModeV1::DeterministicSampled
                                   ? DecaySolverKindV1::PortableContinuousEvent
                                   : DecaySolverKindV1::PortableSparseStep;
  solver_receipt.repeated_root_handled =
      options.mode != DecayEvaluationModeV1::DeterministicSampled &&
              repeated_root_encountered
          ? 1
          : 0;
  solver_receipt.reconciliation_required =
      options.mode == DecayEvaluationModeV1::CoarseExpectation ? 1 : 0;
  solver_receipt.reachable_isotope_count = reachable_isotope_count;

  if (options.mode == DecayEvaluationModeV1::DeterministicSampled) {
    if (options.event_storage.events.empty()) {
      result.status = DecayStatusV1::EventStorageExhausted;
      return result;
    }
    DecayStatusV1 failure = DecayStatusV1::Ready;
    if (!evolve_continuous_events(catalog, input, interval, options, entries,
                                  count, emissions, decayed_population_units,
                                  work, failure)) {
      output = untouched;
      result.status = failure == DecayStatusV1::Ready
                          ? DecayStatusV1::ArithmeticOverflow
                          : failure;
      return result;
    }
    solver_receipt.work_units = work;
    solver_receipt.error_bound_units = 0;
    solver_receipt.tolerance_units = 0;
    seal_solver_receipt(solver_receipt);
    result.work_units = work;
    result.solver_receipt = solver_receipt;
  } else {
    const std::uint64_t slices =
        options.mode == DecayEvaluationModeV1::CoarseExpectation ? 1U : 4096U;
    if (options.mode == DecayEvaluationModeV1::CoarseExpectation &&
        options.requested_error_tolerance_units == 0) {
      result.status = DecayStatusV1::CoarseReconciliationRequired;
      return result;
    }
    entries = {};
    count = input.entry_count;
    for (std::size_t i = 0; i < count; ++i) entries[i] = input.entries[i];
    for (std::uint64_t slice = 0; slice < slices; ++slice) {
      if (cancellation_requested(options)) {
        output = untouched;
        result.status = DecayStatusV1::Cancelled;
        return result;
      }
      DurationV1 slice_duration{};
      if (!partition_duration(interval.proper_time_delta, slices, slice,
                              slice_duration)) {
        result.status = DecayStatusV1::TimeOverflow;
        return result;
      }
      DecayStatusV1 failure = DecayStatusV1::Ready;
      std::uint64_t slice_work = 0;
      if (!measure_slice_work(catalog, entries, count, slice_work, failure)) {
        result.status = failure == DecayStatusV1::Ready
                            ? DecayStatusV1::ArithmeticOverflow
                            : failure;
        return result;
      }
      if (!add_work(work, slice_work, options.budget.maximum_work_units)) {
        result.status = DecayStatusV1::WorkBudgetExceeded;
        return result;
      }
      std::array<PopulationEntryV1, kMaximumActiveIsotopesV1> next{};
      std::size_t next_count = 0;
      if (!evolve_slice(catalog, entries, count, slice_duration, next, next_count,
                        emissions, decayed_population_units, failure)) {
        result.status = failure == DecayStatusV1::Ready
                            ? DecayStatusV1::ArithmeticOverflow
                            : failure;
        return result;
      }
      entries = next;
      count = next_count;
    }
    solver_receipt.work_units = work;
    solver_receipt.error_bound_units = population_error_envelope(input);
    solver_receipt.tolerance_units = options.requested_error_tolerance_units;
    seal_solver_receipt(solver_receipt);
    result.work_units = work;
    result.solver_receipt = solver_receipt;
    if (options.mode == DecayEvaluationModeV1::CoarseExpectation &&
        solver_receipt.error_bound_units > options.requested_error_tolerance_units) {
      result.status = DecayStatusV1::SolverToleranceExceeded;
      return result;
    }
  }

  if (!finalize_emission_totals(emissions)) {
    output = untouched;
    result.status = DecayStatusV1::ArithmeticOverflow;
    return result;
  }
  PopulationStateV1 candidate{};
  DecayStatusV1 publish_failure = DecayStatusV1::Ready;
  if (!publish_candidate(input, interval, options, entries, count, emissions,
                         decayed_population_units, solver_receipt, candidate, result,
                         publish_failure)) {
    result.status = publish_failure == DecayStatusV1::Ready
                        ? DecayStatusV1::ArithmeticOverflow
                        : publish_failure;
    output = untouched;
    return result;
  }
  if (cancellation_requested(options)) {
    output = untouched;
    result.output_digest = 0;
    result.status = DecayStatusV1::Cancelled;
    return result;
  }
  if (options.mode == DecayEvaluationModeV1::CoarseExpectation &&
      options.expected_solver_receipt_digest != 0 &&
      options.expected_solver_receipt_digest != solver_receipt.receipt_digest) {
    output = untouched;
    result.output_digest = 0;
    result.status = DecayStatusV1::CoarseReconciliationRequired;
    return result;
  }
  if (options.mode == DecayEvaluationModeV1::CoarseExpectation &&
      options.expected_solver_receipt_digest == 0) {
    output = untouched;
    result.output_digest = 0;
    result.status = DecayStatusV1::CoarseReconciliationRequired;
    return result;
  }
  output = candidate;
  result.status = DecayStatusV1::Ready;
  result.work_units = work;
  return result;
}

DecayAdvanceResultV1 advance_decay(const IsotopeCatalogV1& catalog,
                                   const PopulationStateV1& input,
                                   const CanonicalTimeIntervalV1& interval,
                                   DecayAdvanceOptionsV1 options,
                                   bool cancellation_requested_value,
                                   PopulationStateV1& output) noexcept {
  std::atomic_bool cancellation{cancellation_requested_value};
  options.cancellation = &cancellation;
  return advance_decay(catalog, input, interval, options, output);
}

}  // namespace latticewake::physics::matter::decay::v1
