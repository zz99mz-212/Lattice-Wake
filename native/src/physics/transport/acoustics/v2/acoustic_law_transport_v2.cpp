#include "physics/transport/acoustics/v2/acoustic_law_transport_v2.hpp"

#include <limits>

namespace latticewake::physics::transport::acoustics::v2 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kMaximumScalarQ32 = UINT64_C(1'000'000) << 32U;
constexpr std::int64_t kMaximumVelocityQ32 = INT64_C(100'000) << 32U;
constexpr std::uint64_t kMaximumEvolutionScale = UINT64_C(4'000'000'000);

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
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t i = 0; i < 4U; ++i)
      byte(static_cast<std::uint8_t>(value >> (i * 8U)));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t i = 0; i < 8U; ++i)
      byte(static_cast<std::uint8_t>(value >> (i * 8U)));
  }
  void i64(std::int64_t value) noexcept { u64(static_cast<std::uint64_t>(value)); }
};

template <std::size_t Count>
bool zero_bytes(const std::array<std::uint8_t, Count>& value) noexcept {
  for (const auto byte : value)
    if (byte != 0U) return false;
  return true;
}

bool valid_dimension(std::uint8_t dimension) noexcept {
  return dimension >= kMinimumDimensionV2 && dimension <= kMaximumDimensionV2;
}

bool valid_uncertainty(const UncertaintyV2& value) noexcept {
  return value.lower_parts_per_million <= UINT32_C(1'000'000) &&
         value.upper_parts_per_million <= UINT32_C(1'000'000) &&
         value.lower_parts_per_million <= value.upper_parts_per_million &&
         value.confidence_parts_per_million > 0U &&
         value.confidence_parts_per_million <= UINT32_C(1'000'000) &&
         value.reserved == 0U;
}

bool valid_provenance(const ProvenanceV2& value) noexcept {
  return value.source_receipt_id != 0U && value.source_version != 0U &&
         value.reviewed_subset_version != 0U && value.source_digest != 0U &&
         value.review_receipt_id != 0U && value.review_digest != 0U &&
         valid_uncertainty(value.uncertainty);
}

void encode_uncertainty(Encoder& encoder, const UncertaintyV2& value) noexcept {
  encoder.u32(value.lower_parts_per_million);
  encoder.u32(value.upper_parts_per_million);
  encoder.u32(value.confidence_parts_per_million);
  encoder.u32(value.reserved);
}

void encode_provenance(Encoder& encoder, const ProvenanceV2& value) noexcept {
  encoder.u64(value.source_receipt_id);
  encoder.u32(value.source_version);
  encoder.u32(value.reviewed_subset_version);
  encoder.u64(value.source_digest);
  encoder.u64(value.review_receipt_id);
  encoder.u64(value.review_digest);
  encode_uncertainty(encoder, value.uncertainty);
}

void encode_vec(Encoder& encoder, const VecQ32V2& value) noexcept {
  for (const auto component : value.component) encoder.i64(component);
}

bool valid_vector(const VecQ32V2& value, std::uint8_t dimension) noexcept {
  for (std::size_t i = 0; i < kMaximumAxesV2; ++i) {
    const auto component = value.component[i];
    if (component == std::numeric_limits<std::int64_t>::min() ||
        component < -kMaximumVelocityQ32 || component > kMaximumVelocityQ32)
      return false;
    if (i >= dimension && component != 0) return false;
  }
  return true;
}

bool direction_axis(const VecQ32V2& value, std::uint8_t dimension,
                    std::size_t& axis, std::int64_t& sign) noexcept {
  std::size_t count = 0;
  axis = 0;
  sign = 0;
  for (std::size_t i = 0; i < kMaximumAxesV2; ++i) {
    const auto component = value.component[i];
    if (i >= dimension && component != 0) return false;
    if (component != 0) {
      if (component != static_cast<std::int64_t>(kQ32OneV2) &&
          component != -static_cast<std::int64_t>(kQ32OneV2))
        return false;
      ++count;
      axis = i;
      sign = component > 0 ? 1 : -1;
    }
  }
  return count == 1U;
}

bool valid_frame(const SignedPermutationFrameV2& frame,
                 std::uint8_t dimension) noexcept {
  std::uint16_t seen = 0;
  for (std::size_t row = 0; row < kMaximumAxesV2; ++row) {
    if (row < dimension) {
      const auto axis = frame.source_axis[row];
      if (axis >= dimension || (frame.sign[row] != 1 && frame.sign[row] != -1))
        return false;
      const auto bit = static_cast<std::uint16_t>(UINT16_C(1) << axis);
      if ((seen & bit) != 0U) return false;
      seen = static_cast<std::uint16_t>(seen | bit);
    } else if (frame.source_axis[row] != 0U || frame.sign[row] != 0) {
      return false;
    }
  }
  return seen == active_axis_mask_v2(dimension);
}

bool valid_medium_phase(MediumPhaseV2 value) noexcept {
  return value >= MediumPhaseV2::Gas && value <= MediumPhaseV2::PlasmaEffective;
}

bool valid_band_role(BandRoleV2 value) noexcept {
  return value >= BandRoleV2::Ordinary && value <= BandRoleV2::NyquistInvariant;
}

struct U128 final {
  std::uint64_t high = 0;
  std::uint64_t low = 0;
};

U128 multiply_u64(std::uint64_t left, std::uint64_t right) noexcept {
  const auto left_high = left >> 32U;
  const auto left_low = left & UINT64_C(0xffffffff);
  const auto right_high = right >> 32U;
  const auto right_low = right & UINT64_C(0xffffffff);
  auto t = left_low * right_low;
  const auto low_low = t & UINT64_C(0xffffffff);
  auto carry = t >> 32U;
  t = left_high * right_low + carry;
  const auto middle = t & UINT64_C(0xffffffff);
  const auto high_middle = t >> 32U;
  t = left_low * right_high + middle;
  return U128{left_high * right_high + high_middle + (t >> 32U),
              (t << 32U) + low_low};
}

bool multiply_divide_u64(std::uint64_t left, std::uint64_t right,
                         std::uint64_t divisor,
                         std::uint64_t& result) noexcept {
  if (divisor == 0U) return false;
  const auto product = multiply_u64(left, right);
  if (product.high >= divisor) return false;
  std::uint64_t remainder = 0;
  for (std::int32_t bit = 63; bit >= 0; --bit) {
    const auto incoming = (product.high >> static_cast<std::uint32_t>(bit)) & 1U;
    const bool carry = (remainder >> 63U) != 0U;
    remainder = (remainder << 1U) | incoming;
    if (carry || remainder >= divisor) remainder -= divisor;
  }
  std::uint64_t quotient = 0;
  for (std::int32_t bit = 63; bit >= 0; --bit) {
    const auto incoming = (product.low >> static_cast<std::uint32_t>(bit)) & 1U;
    const bool carry = (remainder >> 63U) != 0U;
    remainder = (remainder << 1U) | incoming;
    if (carry || remainder >= divisor) {
      remainder -= divisor;
      quotient |= UINT64_C(1) << static_cast<std::uint32_t>(bit);
    }
  }
  result = quotient;
  return true;
}

bool checked_add(std::uint64_t left, std::uint64_t right,
                 std::uint64_t& result) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  result = left + right;
  return true;
}

bool scaled_ppb(std::uint64_t value, std::uint64_t parts_per_billion,
                std::uint64_t& result) noexcept {
  return multiply_divide_u64(value, parts_per_billion, kPartsPerBillionV2,
                             result);
}

bool coefficient_distance_ppb(std::uint64_t coefficient,
                              std::uint64_t distance_q32,
                              std::uint64_t& result) noexcept {
  const auto whole = distance_q32 >> 32U;
  const auto fraction = distance_q32 & UINT64_C(0xffffffff);
  if (whole != 0U && coefficient >
                           std::numeric_limits<std::uint64_t>::max() / whole)
    return false;
  const auto whole_term = whole * coefficient;
  const auto fraction_term = (fraction * coefficient) >> 32U;
  return checked_add(whole_term, fraction_term, result);
}

void encode_mobius(Encoder& encoder,
                   const MobiusSeamOperatorV2& value) noexcept {
  encoder.u64(value.seam_id);
  encoder.u64(value.topology_receipt_id);
  encoder.u64(value.topology_head);
  encoder.u64(value.review_receipt_id);
  encoder.byte(value.dimension);
  encoder.u16(value.active_axis_mask);
  encoder.byte(value.longitudinal_axis);
  encoder.byte(value.reflected_axis);
  encoder.byte(static_cast<std::uint8_t>(value.orientation_sign));
  encoder.byte(value.half_twist_count);
  encoder.byte(value.operator_order);
  encoder.byte(value.scalar_pressure_sign);
  encoder.byte(value.spectral_conjugation);
  for (const auto byte : value.reserved) encoder.byte(byte);
  encoder.u64(value.energy_scale_parts_per_billion);
  encode_provenance(encoder, value.provenance);
}

void encode_metric(Encoder& encoder, const MetricReceiptV2& value) noexcept {
  encoder.u64(value.metric_receipt_id);
  encoder.u64(value.metric_head);
  encoder.u64(value.coordinate_head);
  encoder.byte(value.dimension);
  encoder.u16(value.active_axis_mask);
  encoder.byte(value.reserved0);
  for (const auto diagonal : value.diagonal_q32) encoder.u64(diagonal);
  encode_provenance(encoder, value.provenance);
}

void encode_frame(Encoder& encoder, const FrameReceiptV2& value) noexcept {
  encoder.u64(value.frame_receipt_id);
  encoder.u64(value.frame_head);
  encoder.u64(value.metric_head);
  encoder.byte(value.dimension);
  encoder.u16(value.active_axis_mask);
  encoder.byte(value.reserved0);
  for (const auto axis : value.basis.source_axis) encoder.byte(axis);
  for (const auto sign : value.basis.sign)
    encoder.byte(static_cast<std::uint8_t>(sign));
  encode_provenance(encoder, value.provenance);
}

void encode_proper_time(Encoder& encoder,
                        const ProperTimeReceiptV2& value) noexcept {
  encoder.u64(value.proper_time_receipt_id);
  encoder.u64(value.causal_head);
  encoder.u64(value.epoch_tick);
  encoder.u64(value.rate_numerator);
  encoder.u64(value.rate_denominator);
  encode_provenance(encoder, value.provenance);
}

void encode_law(Encoder& encoder, const AcousticLawReceiptV2& value) noexcept {
  encoder.u64(value.law_receipt_id);
  encoder.u64(value.law_head);
  encoder.u64(value.metric_head);
  encoder.u64(value.frame_head);
  encoder.u64(value.causal_head);
  encoder.u64(value.maximum_work_units);
  encoder.u32(value.band_count);
  encoder.u32(value.reserved);
  encode_provenance(encoder, value.provenance);
}

void encode_evolution(Encoder& encoder,
                      const MaterialEvolutionInputV2& value) noexcept {
  encoder.u64(value.evolution_receipt_id);
  encoder.u64(value.decay_law_head);
  encoder.u64(value.decay_state_digest);
  encoder.u64(value.material_age_attoseconds);
  encoder.u64(value.density_scale_parts_per_billion);
  encoder.u64(value.impedance_scale_parts_per_billion);
  encoder.u64(value.absorption_scale_parts_per_billion);
  encode_provenance(encoder, value.provenance);
}

void encode_medium(Encoder& encoder, const MediumTransportV2& value,
                   std::size_t band_count) noexcept {
  encoder.u64(value.medium_id);
  encoder.u64(value.material_head);
  encoder.byte(static_cast<std::uint8_t>(value.phase));
  encoder.byte(value.dimension);
  encoder.u16(value.active_axis_mask);
  encoder.byte(value.constituent_count);
  encoder.byte(value.reserved0);
  encoder.u32(value.temperature.value);
  encoder.u64(value.pressure.value);
  encoder.u32(value.relative_humidity.value);
  encoder.u64(value.density.value);
  encoder.u64(value.sound_speed_meters_per_second_q32);
  encoder.u64(value.acoustic_impedance_q32);
  encode_vec(encoder, value.uniform_flow_meters_per_second_q32);
  for (std::size_t i = 0; i < value.constituent_count; ++i) {
    encoder.u64(value.composition[i].constituent_id);
    encoder.u32(value.composition[i].mole_fraction_parts_per_billion);
    encoder.u32(value.composition[i].reserved);
  }
  for (std::size_t i = 0; i < band_count; ++i) {
    const auto& band = value.bands[i];
    encoder.u32(band.band_id);
    encoder.byte(static_cast<std::uint8_t>(band.role));
    for (const auto byte : band.reserved0) encoder.byte(byte);
    encoder.u64(band.center_frequency_q32);
    encoder.u64(band.absorption_parts_per_billion_per_meter);
    encoder.u64(band.dispersion_attoseconds_per_meter);
    encode_provenance(encoder, band.provenance);
  }
  encode_evolution(encoder, value.evolution);
  encode_provenance(encoder, value.provenance);
}

void encode_context(Encoder& encoder,
                    const AcousticTransportContextV2& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encode_metric(encoder, value.metric);
  encode_frame(encoder, value.frame);
  encode_proper_time(encoder, value.proper_time);
  encode_law(encoder, value.law);
  encoder.u16(value.medium_count);
  encoder.u16(value.seam_count);
  for (const auto byte : value.reserved) encoder.byte(byte);
  for (std::size_t i = 0; i < value.medium_count; ++i)
    encode_medium(encoder, value.media[i], value.law.band_count);
  for (std::size_t i = 0; i < value.seam_count; ++i)
    encoder.u64(value.seams[i].operator_digest);
}

bool valid_metric(const MetricReceiptV2& value) noexcept {
  if (value.metric_receipt_id == 0U || value.metric_head == 0U ||
      value.coordinate_head == 0U || !valid_dimension(value.dimension) ||
      value.active_axis_mask != active_axis_mask_v2(value.dimension) ||
      value.reserved0 != 0U || !valid_provenance(value.provenance))
    return false;
  for (std::size_t i = 0; i < kMaximumAxesV2; ++i) {
    if (i < value.dimension) {
      if (value.diagonal_q32[i] == 0U ||
          value.diagonal_q32[i] > UINT64_C(1024) * kQ32OneV2)
        return false;
    } else if (value.diagonal_q32[i] != 0U) {
      return false;
    }
  }
  return true;
}

AcousticStatusV2 validate_mobius(const MobiusSeamOperatorV2& value,
                                 std::uint8_t dimension,
                                 std::uint16_t axis_mask) noexcept {
  if (value.seam_id == 0U || value.topology_receipt_id == 0U ||
      value.topology_head == 0U || value.review_receipt_id == 0U)
    return AcousticStatusV2::InvalidIdentity;
  if (value.dimension != dimension || value.active_axis_mask != axis_mask ||
      value.longitudinal_axis >= dimension || value.reflected_axis >= dimension ||
      value.longitudinal_axis == value.reflected_axis ||
      value.orientation_sign != -1 || value.half_twist_count != 1U ||
      value.operator_order != 2U || value.scalar_pressure_sign != 1U ||
      value.spectral_conjugation != 1U || !zero_bytes(value.reserved) ||
      value.energy_scale_parts_per_billion != kPartsPerBillionV2)
    return AcousticStatusV2::InvalidMobiusOperator;
  if (!valid_provenance(value.provenance))
    return AcousticStatusV2::InvalidProvenance;
  if (value.operator_digest != digest_mobius_operator_v2(value))
    return AcousticStatusV2::NonCanonicalDigest;
  return AcousticStatusV2::Ready;
}

AcousticStatusV2 validate_medium(const MediumTransportV2& value,
                                 const AcousticTransportContextV2& context,
                                 const MediumTransportV2* reference) noexcept {
  if (value.medium_id == 0U || value.material_head == 0U)
    return AcousticStatusV2::InvalidIdentity;
  if (!valid_medium_phase(value.phase) || value.dimension != context.metric.dimension ||
      value.active_axis_mask != context.metric.active_axis_mask ||
      value.reserved0 != 0U || !valid_vector(value.uniform_flow_meters_per_second_q32,
                                             value.dimension))
    return AcousticStatusV2::InvalidMedium;
  if (value.temperature.value == 0U || value.pressure.value == 0U ||
      value.relative_humidity.value > UINT32_C(1'000'000) ||
      value.density.value == 0U || value.sound_speed_meters_per_second_q32 == 0U ||
      value.sound_speed_meters_per_second_q32 > kMaximumScalarQ32 ||
      value.acoustic_impedance_q32 == 0U ||
      value.acoustic_impedance_q32 > kMaximumScalarQ32)
    return AcousticStatusV2::InvalidMedium;
  for (std::size_t axis = 0; axis < value.dimension; ++axis) {
    const auto flow = value.uniform_flow_meters_per_second_q32.component[axis];
    const auto magnitude = static_cast<std::uint64_t>(flow < 0 ? -flow : flow);
    if (magnitude >= value.sound_speed_meters_per_second_q32)
      return AcousticStatusV2::InvalidMedium;
  }
  if (value.constituent_count == 0U ||
      value.constituent_count > kMaximumConstituentsV2)
    return AcousticStatusV2::InvalidComposition;
  std::uint64_t composition_sum = 0;
  std::uint64_t previous_id = 0;
  for (std::size_t i = 0; i < value.constituent_count; ++i) {
    const auto& part = value.composition[i];
    if (part.constituent_id == 0U || part.constituent_id <= previous_id ||
        part.mole_fraction_parts_per_billion == 0U || part.reserved != 0U)
      return AcousticStatusV2::InvalidComposition;
    composition_sum += part.mole_fraction_parts_per_billion;
    if (composition_sum > kPartsPerBillionV2)
      return AcousticStatusV2::InvalidComposition;
    previous_id = part.constituent_id;
  }
  if (composition_sum != kPartsPerBillionV2)
    return AcousticStatusV2::InvalidComposition;
  if (!valid_provenance(value.provenance))
    return AcousticStatusV2::InvalidProvenance;
  const auto& evolution = value.evolution;
  if (evolution.evolution_receipt_id == 0U || evolution.decay_law_head == 0U ||
      evolution.decay_state_digest == 0U ||
      evolution.density_scale_parts_per_billion == 0U ||
      evolution.density_scale_parts_per_billion > kMaximumEvolutionScale ||
      evolution.impedance_scale_parts_per_billion == 0U ||
      evolution.impedance_scale_parts_per_billion > kMaximumEvolutionScale ||
      evolution.absorption_scale_parts_per_billion == 0U ||
      evolution.absorption_scale_parts_per_billion > kMaximumEvolutionScale)
    return AcousticStatusV2::InvalidEvolutionInput;
  if (!valid_provenance(evolution.provenance))
    return AcousticStatusV2::InvalidProvenance;
  std::uint32_t previous_band = 0;
  for (std::size_t i = 0; i < context.law.band_count; ++i) {
    const auto& band = value.bands[i];
    if (band.band_id == 0U || band.band_id <= previous_band ||
        !valid_band_role(band.role) || !zero_bytes(band.reserved0) ||
        band.center_frequency_q32 == 0U ||
        band.center_frequency_q32 > kMaximumScalarQ32 ||
        band.absorption_parts_per_billion_per_meter > kPartsPerBillionV2 ||
        band.dispersion_attoseconds_per_meter > kAttosecondsPerSecondV2)
      return AcousticStatusV2::InvalidBandLaw;
    if (!valid_provenance(band.provenance))
      return AcousticStatusV2::InvalidProvenance;
    if (reference != nullptr) {
      const auto& expected = reference->bands[i];
      if (band.band_id != expected.band_id || band.role != expected.role ||
          band.center_frequency_q32 != expected.center_frequency_q32)
        return AcousticStatusV2::InvalidBandLaw;
    }
    previous_band = band.band_id;
  }
  return AcousticStatusV2::Ready;
}

const MediumTransportV2* find_medium(const AcousticTransportContextV2& context,
                                     std::uint64_t id) noexcept {
  for (std::size_t i = 0; i < context.medium_count; ++i)
    if (context.media[i].medium_id == id) return &context.media[i];
  return nullptr;
}

const MobiusSeamOperatorV2* find_seam(
    const AcousticTransportContextV2& context, std::uint64_t id) noexcept {
  for (std::size_t i = 0; i < context.seam_count; ++i)
    if (context.seams[i].seam_id == id) return &context.seams[i];
  return nullptr;
}

std::uint64_t admission_digest(const ContextAdmissionV2& value) noexcept {
  Encoder encoder{};
  encoder.byte(static_cast<std::uint8_t>(value.status));
  encoder.u64(value.context_digest);
  encoder.u64(value.law_head);
  encoder.u64(value.metric_head);
  encoder.u64(value.frame_head);
  encoder.u64(value.causal_head);
  return encoder.hash;
}

bool project(const VecQ32V2& velocity, const VecQ32V2& direction,
             std::uint8_t dimension, std::int64_t& result) noexcept {
  std::size_t axis = 0;
  std::int64_t sign = 0;
  if (!direction_axis(direction, dimension, axis, sign)) return false;
  const auto component = velocity.component[axis];
  if (sign > 0) {
    result = component;
  } else {
    if (component == std::numeric_limits<std::int64_t>::min()) return false;
    result = -component;
  }
  return true;
}

bool effective_speed(const MediumTransportV2& medium,
                     const VecQ32V2& direction,
                     std::uint64_t& speed) noexcept {
  std::int64_t flow = 0;
  if (!project(medium.uniform_flow_meters_per_second_q32, direction,
               medium.dimension, flow))
    return false;
  if (flow >= 0) {
    const auto positive = static_cast<std::uint64_t>(flow);
    if (medium.sound_speed_meters_per_second_q32 >
        std::numeric_limits<std::uint64_t>::max() - positive)
      return false;
    speed = medium.sound_speed_meters_per_second_q32 + positive;
  } else {
    const auto magnitude = static_cast<std::uint64_t>(-flow);
    if (magnitude >= medium.sound_speed_meters_per_second_q32) return false;
    speed = medium.sound_speed_meters_per_second_q32 - magnitude;
  }
  return speed != 0U;
}

bool add_energy(std::uint64_t value, std::uint64_t& accumulator) noexcept {
  return checked_add(accumulator, value, accumulator);
}

bool apply_absorption(const MediumTransportV2& medium, std::size_t band_index,
                      std::uint64_t distance_q32,
                      BandScratchV2& state) noexcept {
  std::uint64_t coefficient = 0;
  if (!scaled_ppb(
          medium.bands[band_index].absorption_parts_per_billion_per_meter,
          medium.evolution.absorption_scale_parts_per_billion, coefficient))
    return false;
  std::uint64_t loss_ppb = 0;
  if (!coefficient_distance_ppb(coefficient, distance_q32, loss_ppb)) return false;
  if (loss_ppb > kPartsPerBillionV2) loss_ppb = kPartsPerBillionV2;
  std::uint64_t retained = 0;
  if (!scaled_ppb(state.energy_q32, kPartsPerBillionV2 - loss_ppb, retained))
    return false;
  const auto absorbed = state.energy_q32 - retained;
  state.energy_q32 = retained;
  return add_energy(absorbed, state.absorbed_q32);
}

bool impedance_reflection_ppb(const MediumTransportV2& before,
                              const MediumTransportV2& after,
                              std::uint64_t& reflection) noexcept {
  std::uint64_t left_density_adjusted = 0;
  std::uint64_t right_density_adjusted = 0;
  std::uint64_t left = 0;
  std::uint64_t right = 0;
  if (!scaled_ppb(before.acoustic_impedance_q32,
                  before.evolution.density_scale_parts_per_billion,
                  left_density_adjusted) ||
      !scaled_ppb(after.acoustic_impedance_q32,
                  after.evolution.density_scale_parts_per_billion,
                  right_density_adjusted) ||
      !scaled_ppb(left_density_adjusted,
                  before.evolution.impedance_scale_parts_per_billion, left) ||
      !scaled_ppb(right_density_adjusted,
                  after.evolution.impedance_scale_parts_per_billion, right) ||
      left == 0U || right == 0U ||
      left > std::numeric_limits<std::uint64_t>::max() - right)
    return false;
  const auto sum = left + right;
  const auto difference = left >= right ? left - right : right - left;
  std::uint64_t ratio_ppb = 0;
  if (!multiply_divide_u64(difference, kPartsPerBillionV2, sum, ratio_ppb))
    return false;
  return multiply_divide_u64(ratio_ppb, ratio_ppb, kPartsPerBillionV2,
                             reflection);
}

bool apply_interface(const AcousticPathStepV2& step,
                     const MediumTransportV2& before,
                     const MediumTransportV2& after,
                     BandScratchV2& state) noexcept {
  std::uint64_t boundary_retained = 0;
  if (!scaled_ppb(state.energy_q32,
                  kPartsPerBillionV2 - step.boundary_loss_parts_per_billion,
                  boundary_retained))
    return false;
  if (!add_energy(state.energy_q32 - boundary_retained, state.absorbed_q32))
    return false;
  std::uint64_t reflection_ppb = 0;
  if (!impedance_reflection_ppb(before, after, reflection_ppb)) return false;
  std::uint64_t reflected = 0;
  if (!scaled_ppb(boundary_retained, reflection_ppb, reflected)) return false;
  const auto transmitted_pool = boundary_retained - reflected;
  std::uint64_t scattered = 0;
  std::uint64_t diffracted = 0;
  if (!scaled_ppb(transmitted_pool,
                  step.scattering_share_parts_per_billion, scattered) ||
      !scaled_ppb(transmitted_pool,
                  step.diffraction_share_parts_per_billion, diffracted) ||
      scattered > transmitted_pool || diffracted > transmitted_pool - scattered)
    return false;
  state.energy_q32 = transmitted_pool - scattered - diffracted;
  return add_energy(reflected, state.reflected_q32) &&
         add_energy(scattered, state.scattered_q32) &&
         add_energy(diffracted, state.diffracted_q32);
}

bool apply_mobius(const MobiusSeamOperatorV2& seam, VecQ32V2& direction,
                  BandScratchV2& state) noexcept {
  const auto axis = static_cast<std::size_t>(seam.reflected_axis);
  if (direction.component[axis] == std::numeric_limits<std::int64_t>::min() ||
      state.phase_turns_q32 == std::numeric_limits<std::int64_t>::min())
    return false;
  direction.component[axis] = -direction.component[axis];
  state.phase_turns_q32 = -state.phase_turns_q32;
  return true;
}

std::uint64_t digest_observations(const AcousticObservationBatchV2& batch) noexcept {
  Encoder encoder{};
  encoder.u32(batch.observation_count);
  for (std::size_t i = 0; i < batch.observation_count; ++i) {
    const auto& value = batch.observations[i];
    encoder.u64(value.path_id);
    encoder.u32(value.band_id);
    encoder.u32(value.reserved);
    encoder.u64(value.emitted_energy_q32);
    encoder.u64(value.received_energy_q32);
    encoder.u64(value.absorbed_energy_q32);
    encoder.u64(value.reflected_energy_q32);
    encoder.u64(value.scattered_energy_q32);
    encoder.u64(value.diffracted_energy_q32);
    encoder.u64(value.universe_delay_attoseconds);
    encoder.u64(value.observer_proper_delay_attoseconds);
    encoder.u64(value.observed_frequency_q32);
    encoder.i64(value.observed_phase_turns_q32);
    encode_vec(encoder, value.arrival_direction);
  }
  return encoder.hash;
}

bool poll_cancel(const AcousticExecutionControlV2& control,
                 std::uint64_t& polls) noexcept {
  ++polls;
  return control.cancellation_requested != nullptr &&
         control.cancellation_requested->load(std::memory_order_relaxed);
}

bool work(std::uint64_t maximum, std::uint64_t& units) noexcept {
  if (units == std::numeric_limits<std::uint64_t>::max()) return false;
  ++units;
  return units <= maximum;
}

}  // namespace

std::size_t required_scratch_bands_v2(
    const AcousticTransportContextV2& context) noexcept {
  return context.law.band_count <= kMaximumBandsV2 ? context.law.band_count : 0U;
}

void seal_mobius_operator_v2(MobiusSeamOperatorV2& value) noexcept {
  value.operator_digest = digest_mobius_operator_v2(value);
}

void seal_context_v2(AcousticTransportContextV2& value) noexcept {
  for (std::size_t i = 0; i < value.seam_count && i < kMaximumSeamsV2; ++i)
    seal_mobius_operator_v2(value.seams[i]);
  Encoder encoder{};
  encode_context(encoder, value);
  value.canonical_size = encoder.size;
  value.context_digest = encoder.hash;
}

std::uint64_t digest_mobius_operator_v2(
    const MobiusSeamOperatorV2& value) noexcept {
  Encoder encoder{};
  encode_mobius(encoder, value);
  return encoder.hash;
}

std::uint64_t digest_context_v2(
    const AcousticTransportContextV2& value) noexcept {
  Encoder encoder{};
  encode_context(encoder, value);
  return encoder.hash;
}

AcousticStatusV2 validate_context_v2(const AcousticTransportContextV2& value,
                                     ContextAdmissionV2& admission) noexcept {
  ContextAdmissionV2 candidate{};
  if (value.contract_version != kAcousticContractVersionV2)
    return AcousticStatusV2::UnsupportedContractVersion;
  if (value.universe_id == 0U || value.world_id == 0U)
    return AcousticStatusV2::InvalidIdentity;
  if (!zero_bytes(value.reserved)) return AcousticStatusV2::ReservedNonZero;
  if (!valid_metric(value.metric)) return AcousticStatusV2::InvalidMetric;
  if (value.frame.frame_receipt_id == 0U || value.frame.frame_head == 0U ||
      value.frame.metric_head != value.metric.metric_head ||
      value.frame.dimension != value.metric.dimension ||
      value.frame.active_axis_mask != value.metric.active_axis_mask ||
      value.frame.reserved0 != 0U ||
      !valid_frame(value.frame.basis, value.frame.dimension))
    return AcousticStatusV2::InvalidFrame;
  if (!valid_provenance(value.frame.provenance))
    return AcousticStatusV2::InvalidProvenance;
  if (value.proper_time.proper_time_receipt_id == 0U ||
      value.proper_time.causal_head == 0U ||
      value.proper_time.rate_numerator == 0U ||
      value.proper_time.rate_denominator == 0U ||
      value.proper_time.rate_numerator > UINT64_C(1'048'576) ||
      value.proper_time.rate_denominator > UINT64_C(1'048'576))
    return AcousticStatusV2::InvalidProperTime;
  if (!valid_provenance(value.proper_time.provenance))
    return AcousticStatusV2::InvalidProvenance;
  if (value.law.law_receipt_id == 0U || value.law.law_head == 0U ||
      value.law.metric_head != value.metric.metric_head ||
      value.law.frame_head != value.frame.frame_head ||
      value.law.causal_head != value.proper_time.causal_head ||
      value.law.maximum_work_units == 0U || value.law.reserved != 0U ||
      value.law.band_count == 0U || value.law.band_count > kMaximumBandsV2)
    return AcousticStatusV2::InvalidIdentity;
  if (!valid_provenance(value.law.provenance))
    return AcousticStatusV2::InvalidProvenance;
  if (value.medium_count == 0U || value.medium_count > kMaximumMediaV2 ||
      value.seam_count > kMaximumSeamsV2)
    return AcousticStatusV2::CapacityExceeded;
  std::uint64_t previous_medium = 0;
  for (std::size_t i = 0; i < value.medium_count; ++i) {
    if (value.media[i].medium_id <= previous_medium)
      return AcousticStatusV2::DuplicateOrUnsorted;
    const auto status = validate_medium(value.media[i], value,
                                        i == 0U ? nullptr : &value.media[0]);
    if (status != AcousticStatusV2::Ready) return status;
    previous_medium = value.media[i].medium_id;
  }
  std::uint64_t previous_seam = 0;
  for (std::size_t i = 0; i < value.seam_count; ++i) {
    if (value.seams[i].seam_id <= previous_seam)
      return AcousticStatusV2::DuplicateOrUnsorted;
    const auto status = validate_mobius(value.seams[i], value.metric.dimension,
                                        value.metric.active_axis_mask);
    if (status != AcousticStatusV2::Ready) return status;
    previous_seam = value.seams[i].seam_id;
  }
  Encoder encoder{};
  encode_context(encoder, value);
  if (value.canonical_size != encoder.size || value.context_digest != encoder.hash)
    return AcousticStatusV2::NonCanonicalDigest;
  candidate.status = AcousticStatusV2::Ready;
  candidate.context_digest = value.context_digest;
  candidate.law_head = value.law.law_head;
  candidate.metric_head = value.metric.metric_head;
  candidate.frame_head = value.frame.frame_head;
  candidate.causal_head = value.proper_time.causal_head;
  candidate.admission_digest = admission_digest(candidate);
  admission = candidate;
  return AcousticStatusV2::Ready;
}

AcousticStatusV2 transport_acoustics_v2(
    const AcousticTransportContextV2& context,
    const ContextAdmissionV2& admission, const AcousticEmissionV2& emission,
    const AcousticPathBatchV2& paths, AcousticScratchV2 scratch,
    const AcousticExecutionControlV2& control,
    AcousticObservationBatchV2& output) noexcept {
  ContextAdmissionV2 expected{};
  const auto context_status = validate_context_v2(context, expected);
  if (context_status != AcousticStatusV2::Ready) return context_status;
  if (admission.status != AcousticStatusV2::Ready ||
      admission.context_digest != expected.context_digest ||
      admission.law_head != expected.law_head ||
      admission.metric_head != expected.metric_head ||
      admission.frame_head != expected.frame_head ||
      admission.causal_head != expected.causal_head ||
      admission.admission_digest != expected.admission_digest)
    return AcousticStatusV2::NonCanonicalDigest;
  if (scratch.bands == nullptr || scratch.capacity < context.law.band_count)
    return AcousticStatusV2::ScratchTooSmall;
  if (emission.emission_id == 0U || emission.source_event_id == 0U ||
      emission.emitted_tick < context.proper_time.epoch_tick ||
      !valid_vector(emission.source_velocity_meters_per_second_q32,
                    context.metric.dimension) ||
      !valid_vector(emission.observer_velocity_meters_per_second_q32,
                    context.metric.dimension))
    return AcousticStatusV2::InvalidIdentity;
  for (std::size_t band = 0; band < context.law.band_count; ++band) {
    if (emission.emitted_energy_q32[band] > kMaximumScalarQ32)
      return AcousticStatusV2::InvalidBandLaw;
    const auto role = context.media[0].bands[band].role;
    if ((role == BandRoleV2::DcInvariant || role == BandRoleV2::NyquistInvariant) &&
        emission.emitted_phase_turns_q32[band] != 0)
      return AcousticStatusV2::InvalidBandLaw;
  }
  for (std::size_t band = context.law.band_count; band < kMaximumBandsV2;
       ++band) {
    if (emission.emitted_energy_q32[band] != 0U ||
        emission.emitted_phase_turns_q32[band] != 0)
      return AcousticStatusV2::InvalidBandLaw;
  }
  if (paths.path_count == 0U || paths.path_count > kMaximumPathsV2 ||
      paths.step_count == 0U || paths.step_count > kMaximumStepsV2 ||
      !zero_bytes(paths.reserved))
    return AcousticStatusV2::CapacityExceeded;
  std::uint64_t path_share_sum = 0;
  for (std::size_t path_index = 0; path_index < paths.path_count; ++path_index) {
    const auto share =
        paths.paths[path_index].emission_energy_share_parts_per_billion;
    if (share == 0U || share > kPartsPerBillionV2 ||
        path_share_sum > kPartsPerBillionV2 - share)
      return AcousticStatusV2::InvalidPath;
    path_share_sum += share;
  }
  if (path_share_sum != kPartsPerBillionV2)
    return AcousticStatusV2::InvalidPath;

  AcousticObservationBatchV2 candidate{};
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint32_t expected_first_step = 0;
  std::uint64_t previous_path_id = 0;
  std::array<std::uint64_t, kMaximumBandsV2> allocated_energy{};
  for (std::size_t path_index = 0; path_index < paths.path_count; ++path_index) {
    if (poll_cancel(control, cancellation_polls)) return AcousticStatusV2::Cancelled;
    const auto& path = paths.paths[path_index];
    if (path.path_id == 0U || path.path_id <= previous_path_id ||
        path.source_node_id == 0U || path.observer_node_id == 0U ||
        path.path_provenance_receipt_id == 0U || path.step_count == 0U ||
        path.first_step != expected_first_step ||
        path.first_step > paths.step_count ||
        path.step_count > paths.step_count - path.first_step)
      return AcousticStatusV2::InvalidPath;
    expected_first_step += path.step_count;
    previous_path_id = path.path_id;
    const auto& first_step = paths.steps[path.first_step];
    const auto* first_medium = find_medium(context, first_step.medium_id);
    if (first_medium == nullptr) return AcousticStatusV2::MissingMedium;
    VecQ32V2 arrival_direction = first_step.direction;
    std::uint64_t previous_order = 0;
    std::array<std::uint64_t, kMaximumBandsV2> path_emitted_energy{};
    for (std::size_t band = 0; band < context.law.band_count; ++band) {
      std::uint64_t allocation = 0;
      if (path_index + 1U == paths.path_count) {
        if (allocated_energy[band] > emission.emitted_energy_q32[band])
          return AcousticStatusV2::ArithmeticOverflow;
        allocation = emission.emitted_energy_q32[band] - allocated_energy[band];
      } else if (!scaled_ppb(
                     emission.emitted_energy_q32[band],
                     path.emission_energy_share_parts_per_billion, allocation)) {
        return AcousticStatusV2::ArithmeticOverflow;
      }
      if (!checked_add(allocated_energy[band], allocation,
                       allocated_energy[band]))
        return AcousticStatusV2::ArithmeticOverflow;
      path_emitted_energy[band] = allocation;
      scratch.bands[band] = BandScratchV2{
          .energy_q32 = allocation,
          .phase_turns_q32 = emission.emitted_phase_turns_q32[band]};
    }
    for (std::size_t local = 0; local < path.step_count; ++local) {
      if (poll_cancel(control, cancellation_polls))
        return AcousticStatusV2::Cancelled;
      const auto step_index = static_cast<std::size_t>(path.first_step) + local;
      const auto& step = paths.steps[step_index];
      std::size_t direction_axis_index = 0;
      std::int64_t direction_sign = 0;
      if (step.stable_order_key == 0U || step.stable_order_key <= previous_order ||
          step.distance_meters_q32 == 0U ||
          step.distance_meters_q32 > kMaximumScalarQ32 ||
          !direction_axis(step.direction, context.metric.dimension,
                          direction_axis_index, direction_sign))
        return AcousticStatusV2::InvalidPath;
      static_cast<void>(direction_axis_index);
      static_cast<void>(direction_sign);
      if (local != 0U && !(step.direction == arrival_direction))
        return AcousticStatusV2::InvalidPath;
      previous_order = step.stable_order_key;
      const auto* medium = find_medium(context, step.medium_id);
      if (medium == nullptr) return AcousticStatusV2::MissingMedium;
      std::uint64_t speed = 0;
      if (!effective_speed(*medium, step.direction, speed))
        return AcousticStatusV2::ArithmeticOverflow;
      for (std::size_t band = 0; band < context.law.band_count; ++band) {
        auto& state = scratch.bands[band];
        if (!apply_absorption(*medium, band, step.distance_meters_q32, state))
          return AcousticStatusV2::ArithmeticOverflow;
        std::uint64_t propagation_delay = 0;
        std::uint64_t dispersion_delay = 0;
        if (!multiply_divide_u64(step.distance_meters_q32,
                                 kAttosecondsPerSecondV2, speed,
                                 propagation_delay) ||
            !multiply_divide_u64(step.distance_meters_q32,
                                 medium->bands[band].dispersion_attoseconds_per_meter,
                                 kQ32OneV2, dispersion_delay) ||
            !checked_add(propagation_delay, dispersion_delay,
                         propagation_delay) ||
            !checked_add(state.delay_attoseconds, propagation_delay,
                         state.delay_attoseconds))
          return AcousticStatusV2::ArithmeticOverflow;
        if (!work(context.law.maximum_work_units, work_units))
          return AcousticStatusV2::WorkBudgetExceeded;
      }
      const bool last = local + 1U == path.step_count;
      if (last) {
        if (step.interaction != StepInteractionV2::None ||
            step.destination_medium_id != 0U || step.mobius_seam_id != 0U ||
            step.boundary_receipt_id != 0U ||
            step.boundary_loss_parts_per_billion != 0U ||
            step.scattering_share_parts_per_billion != 0U ||
            step.diffraction_share_parts_per_billion != 0U)
          return AcousticStatusV2::InvalidInterface;
        arrival_direction = step.direction;
        continue;
      }
      const auto& next = paths.steps[step_index + 1U];
      if (step.interaction == StepInteractionV2::MaterialInterface) {
        if (step.destination_medium_id == 0U || step.boundary_receipt_id == 0U ||
            step.mobius_seam_id != 0U ||
            step.boundary_loss_parts_per_billion > kPartsPerBillionV2 ||
            step.scattering_share_parts_per_billion > kPartsPerBillionV2 ||
            step.diffraction_share_parts_per_billion > kPartsPerBillionV2 ||
            step.scattering_share_parts_per_billion >
                kPartsPerBillionV2 - step.diffraction_share_parts_per_billion ||
            next.medium_id != step.destination_medium_id ||
            !(next.direction == step.direction))
          return AcousticStatusV2::InvalidInterface;
        const auto* destination = find_medium(context, step.destination_medium_id);
        if (destination == nullptr) return AcousticStatusV2::MissingMedium;
        for (std::size_t band = 0; band < context.law.band_count; ++band) {
          if (!apply_interface(step, *medium, *destination, scratch.bands[band]))
            return AcousticStatusV2::ArithmeticOverflow;
          if (!work(context.law.maximum_work_units, work_units))
            return AcousticStatusV2::WorkBudgetExceeded;
        }
        arrival_direction = step.direction;
      } else if (step.interaction == StepInteractionV2::MobiusSeam) {
        if (step.mobius_seam_id == 0U || step.destination_medium_id != 0U ||
            step.boundary_receipt_id != 0U ||
            step.boundary_loss_parts_per_billion != 0U ||
            step.scattering_share_parts_per_billion != 0U ||
            step.diffraction_share_parts_per_billion != 0U ||
            next.medium_id != step.medium_id)
          return AcousticStatusV2::InvalidInterface;
        const auto* seam = find_seam(context, step.mobius_seam_id);
        if (seam == nullptr) return AcousticStatusV2::MissingMobiusOperator;
        arrival_direction = step.direction;
        for (std::size_t band = 0; band < context.law.band_count; ++band) {
          auto transformed = step.direction;
          if (!apply_mobius(*seam, transformed, scratch.bands[band]))
            return AcousticStatusV2::ArithmeticOverflow;
          if (band == 0U) arrival_direction = transformed;
          if (!(transformed == arrival_direction) ||
              !work(context.law.maximum_work_units, work_units))
            return AcousticStatusV2::WorkBudgetExceeded;
        }
        if (!(next.direction == arrival_direction))
          return AcousticStatusV2::InvalidMobiusOperator;
      } else {
        return AcousticStatusV2::InvalidInterface;
      }
    }
    const auto& last_step =
        paths.steps[static_cast<std::size_t>(path.first_step + path.step_count - 1U)];
    const auto* last_medium = find_medium(context, last_step.medium_id);
    if (last_medium == nullptr) return AcousticStatusV2::MissingMedium;
    std::uint64_t first_speed = 0;
    std::uint64_t last_speed = 0;
    if (!effective_speed(*first_medium, first_step.direction, first_speed) ||
        !effective_speed(*last_medium, last_step.direction, last_speed))
      return AcousticStatusV2::ArithmeticOverflow;
    std::int64_t source_projection = 0;
    std::int64_t observer_projection = 0;
    if (!project(emission.source_velocity_meters_per_second_q32,
                 first_step.direction, context.metric.dimension,
                 source_projection) ||
        !project(emission.observer_velocity_meters_per_second_q32,
                 last_step.direction, context.metric.dimension,
                 observer_projection))
      return AcousticStatusV2::InvalidPath;
    if (source_projection >= 0 &&
        static_cast<std::uint64_t>(source_projection) >= first_speed)
      return AcousticStatusV2::InvalidPath;
    if (observer_projection >= 0 &&
        static_cast<std::uint64_t>(observer_projection) >= last_speed)
      return AcousticStatusV2::InvalidPath;
    const auto doppler_denominator =
        source_projection >= 0
            ? first_speed - static_cast<std::uint64_t>(source_projection)
            : first_speed + static_cast<std::uint64_t>(-source_projection);
    const auto doppler_numerator =
        observer_projection >= 0
            ? last_speed - static_cast<std::uint64_t>(observer_projection)
            : last_speed + static_cast<std::uint64_t>(-observer_projection);
    for (std::size_t band = 0; band < context.law.band_count; ++band) {
      if (candidate.observation_count >= kMaximumResultsV2)
        return AcousticStatusV2::CapacityExceeded;
      const auto& state = scratch.bands[band];
      std::uint64_t proper_delay = 0;
      std::uint64_t observed_frequency = 0;
      if (!multiply_divide_u64(state.delay_attoseconds,
                               context.proper_time.rate_numerator,
                               context.proper_time.rate_denominator,
                               proper_delay) ||
          !multiply_divide_u64(first_medium->bands[band].center_frequency_q32,
                               doppler_numerator, doppler_denominator,
                               observed_frequency))
        return AcousticStatusV2::ArithmeticOverflow;
      std::uint64_t accounted = state.energy_q32;
      if (!checked_add(accounted, state.absorbed_q32, accounted) ||
          !checked_add(accounted, state.reflected_q32, accounted) ||
          !checked_add(accounted, state.scattered_q32, accounted) ||
          !checked_add(accounted, state.diffracted_q32, accounted) ||
          accounted != path_emitted_energy[band])
        return AcousticStatusV2::ArithmeticOverflow;
      candidate.observations[candidate.observation_count++] =
          AcousticBandObservationV2{
              .path_id = path.path_id,
              .band_id = first_medium->bands[band].band_id,
              .emitted_energy_q32 = path_emitted_energy[band],
              .received_energy_q32 = state.energy_q32,
              .absorbed_energy_q32 = state.absorbed_q32,
              .reflected_energy_q32 = state.reflected_q32,
              .scattered_energy_q32 = state.scattered_q32,
              .diffracted_energy_q32 = state.diffracted_q32,
              .universe_delay_attoseconds = state.delay_attoseconds,
              .observer_proper_delay_attoseconds = proper_delay,
              .observed_frequency_q32 = observed_frequency,
              .observed_phase_turns_q32 = state.phase_turns_q32,
              .arrival_direction = arrival_direction};
      if (!work(context.law.maximum_work_units, work_units))
        return AcousticStatusV2::WorkBudgetExceeded;
    }
  }
  if (expected_first_step != paths.step_count)
    return AcousticStatusV2::InvalidPath;
  candidate.receipt.status = AcousticStatusV2::Ready;
  candidate.receipt.context_digest = context.context_digest;
  candidate.receipt.path_count = paths.path_count;
  candidate.receipt.observation_count = candidate.observation_count;
  candidate.receipt.step_count = paths.step_count;
  candidate.receipt.work_units = work_units;
  candidate.receipt.cancellation_polls = cancellation_polls;
  candidate.receipt.observation_digest = digest_observations(candidate);
  output = candidate;
  return AcousticStatusV2::Ready;
}

}  // namespace latticewake::physics::transport::acoustics::v2
