#include "physics/transport/waves/v1/wave_transport_v1.hpp"

#include <limits>

namespace latticewake::physics::transport::waves::v1 {
namespace {

constexpr std::uint64_t kFnvOffsetV1 = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrimeV1 = UINT64_C(1099511628211);
constexpr std::int64_t kMaximumQ24MagnitudeV1 = kQ24OneV1 * INT64_C(1'000'000);

struct EncoderV1 final {
  std::uint64_t hash = kFnvOffsetV1;
  std::uint32_t size = 0;

  void byte(std::uint8_t value) noexcept {
    hash ^= value;
    hash *= kFnvPrimeV1;
    ++size;
  }
  void u16(std::uint16_t value) noexcept {
    byte(static_cast<std::uint8_t>(value));
    byte(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t index = 0; index < 4U; ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t index = 0; index < 8U; ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
  void i64(std::int64_t value) noexcept { u64(static_cast<std::uint64_t>(value)); }
};

template <std::size_t Count>
bool zero_bytes(const std::array<std::uint8_t, Count>& values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

bool valid_fixed(std::int64_t value) noexcept {
  return value != std::numeric_limits<std::int64_t>::min() &&
         value >= -kMaximumQ24MagnitudeV1 && value <= kMaximumQ24MagnitudeV1;
}

bool positive_fixed(std::int64_t value) noexcept {
  return valid_fixed(value) && value > 0;
}

bool valid_id(std::uint64_t value) noexcept { return value != 0U; }

std::uint64_t mode_mask_for_dimension_64(std::uint8_t dimension) noexcept {
  const auto mode_count = static_cast<std::uint32_t>(dimension) * 4U;
  if (mode_count >= 64U) return UINT64_MAX;
  return (UINT64_C(1) << mode_count) - 1U;
}

std::uint8_t polarization_mask_for_dimension(std::uint8_t dimension) noexcept {
  const auto polarization_count = dimension < kMaximumPolarizationsV1
                                      ? dimension
                                      : static_cast<std::uint8_t>(kMaximumPolarizationsV1);
  return polarization_count == 8U
             ? static_cast<std::uint8_t>(UINT8_MAX)
             : static_cast<std::uint8_t>((UINT16_C(1) << polarization_count) - 1U);
}

bool valid_wave_kind(WaveKindV1 value) noexcept {
  return value == WaveKindV1::PhotonLikeRadiance ||
         value == WaveKindV1::PhononLikePressure;
}

bool valid_medium_kind(MediumKindV1 value) noexcept {
  return value >= MediumKindV1::Vacuum && value <= MediumKindV1::Solid;
}

bool valid_boundary_kind(BoundaryKindV1 value) noexcept {
  return value >= BoundaryKindV1::Open && value <= BoundaryKindV1::Seam;
}

void encode_vec(EncoderV1& encoder, const VecQ24V1& value) noexcept {
  for (const auto component : value.component) encoder.i64(component);
}

void encode_matrix(EncoderV1& encoder, const MatrixQ24V1& value) noexcept {
  for (const auto component : value.component) encoder.i64(component);
}

void encode_metric(EncoderV1& encoder, const MetricReceiptV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.receipt_id);
  encoder.u64(value.metric_head);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.coordinate_head);
  encoder.byte(value.dimension);
  encoder.u16(value.active_axis_mask);
  encoder.byte(value.reserved0);
  for (const auto component : value.diagonal_q24) encoder.i64(component);
  encoder.i64(value.vacuum_speed_q24);
  encoder.i64(value.maximum_path_length_q24);
  for (const auto byte : value.reserved1) encoder.byte(byte);
}

void encode_law(EncoderV1& encoder, const LawReceiptV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.receipt_id);
  encoder.u64(value.law_head);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.parent_law_head);
  encoder.u64(value.metric_head);
  encoder.u64(value.causal_head);
  encoder.byte(value.dimension);
  encoder.u16(value.active_axis_mask);
  encoder.byte(value.reserved0);
  encoder.u32(value.tick_hz);
  encoder.u64(value.generation);
  encoder.u64(value.observer_proper_time_numerator);
  encoder.u64(value.observer_proper_time_denominator);
  encoder.u64(value.maximum_work_units);
  for (const auto byte : value.reserved1) encoder.byte(byte);
}

void encode_material(EncoderV1& encoder, const MaterialReceiptV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.material_id);
  encoder.u64(value.material_head);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.byte(value.dimension);
  encoder.u16(value.reserved0);
  encoder.i64(value.signal_speed_q24);
  encoder.i64(value.refractive_index_q24);
  encoder.u16(value.absorption_basis_points);
  encoder.u16(value.scattering_basis_points);
  encoder.u64(value.field_head);
  for (const auto byte : value.reserved1) encoder.byte(byte);
}

void encode_field(EncoderV1& encoder, const FieldReceiptV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.field_id);
  encoder.u64(value.field_head);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.byte(value.dimension);
  encoder.byte(value.maximum_mode_id);
  encoder.u16(value.active_mode_mask_low);
  encoder.u64(value.active_mode_mask);
  encoder.byte(value.active_polarization_mask);
  for (const auto byte : value.reserved0) encoder.byte(byte);
  encoder.i64(value.minimum_frequency_q24);
  encoder.i64(value.maximum_frequency_q24);
  for (const auto byte : value.reserved1) encoder.byte(byte);
}

void encode_boundary(EncoderV1& encoder, const BoundaryReceiptV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.boundary_id);
  encoder.u64(value.boundary_head);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.source_node_id);
  encoder.u64(value.destination_node_id);
  encoder.u64(value.transform_id);
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.byte(value.dimension);
  encoder.u16(value.reserved0);
  encoder.u64(value.medium_before_id);
  encoder.u64(value.medium_after_id);
  encoder.u16(value.transmission_basis_points);
  encoder.u16(value.absorption_basis_points);
  encoder.u16(value.scattering_basis_points);
  encoder.u16(value.reserved1);
  encoder.i64(value.refractive_index_before_q24);
  encoder.i64(value.refractive_index_after_q24);
  encoder.u64(value.transit_ticks);
  encode_vec(encoder, value.normal);
  encode_matrix(encoder, value.transform);
  for (const auto byte : value.reserved2) encoder.byte(byte);
}

void encode_causal(EncoderV1& encoder, const CausalReceiptV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.receipt_id);
  encoder.u64(value.causal_head);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.topology_generation);
  encoder.u64(value.law_head);
  encoder.u64(value.observation_tick);
  encoder.u64(value.maximum_transit_ticks);
  encoder.u32(value.maximum_interactions);
  for (const auto byte : value.reserved) encoder.byte(byte);
}

void encode_observer(EncoderV1& encoder, const ObserverReceiptV1& value) noexcept {
  encoder.u64(value.observer_id);
  encoder.u64(value.node_id);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.byte(value.dimension);
  for (const auto byte : value.reserved0) encoder.byte(byte);
  encode_vec(encoder, value.position);
  encode_vec(encoder, value.velocity);
}

void encode_context(EncoderV1& encoder, const WaveTransportContextV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u16(value.material_count);
  encoder.u16(value.boundary_count);
  for (const auto byte : value.reserved0) encoder.byte(byte);
  encoder.u64(value.metric.canonical_digest);
  encoder.u64(value.law.canonical_digest);
  encoder.u64(value.field.canonical_digest);
  encoder.u64(value.causal.canonical_digest);
  encode_observer(encoder, value.observer);
  for (std::size_t index = 0; index < value.material_count; ++index)
    encoder.u64(value.materials[index].canonical_digest);
  for (std::size_t index = 0; index < value.boundary_count; ++index)
    encoder.u64(value.boundaries[index].canonical_digest);
}

bool vector_valid(const VecQ24V1& vector, std::uint8_t dimension,
                  bool require_nonzero) noexcept {
  bool nonzero = false;
  for (std::size_t index = 0; index < kMaximumAxesV1; ++index) {
    const auto value = vector.component[index];
    if (!valid_fixed(value)) return false;
    if (index >= dimension && value != 0) return false;
    if (value != 0) nonzero = true;
  }
  return !require_nonzero || nonzero;
}

bool matrix_valid(const MatrixQ24V1& matrix, std::uint8_t dimension) noexcept {
  for (std::size_t row = 0; row < kMaximumAxesV1; ++row) {
    for (std::size_t column = 0; column < kMaximumAxesV1; ++column) {
      const auto value = matrix.component[row * kMaximumAxesV1 + column];
      if (!valid_fixed(value) || value < -2 * kQ24OneV1 || value > 2 * kQ24OneV1)
        return false;
      if ((row >= dimension || column >= dimension) && value != 0) return false;
    }
  }
  return true;
}

bool identity_matrix(const MatrixQ24V1& matrix, std::uint8_t dimension) noexcept {
  if (!matrix_valid(matrix, dimension)) return false;
  for (std::size_t row = 0; row < dimension; ++row) {
    for (std::size_t column = 0; column < dimension; ++column) {
      const auto expected = row == column ? kQ24OneV1 : INT64_C(0);
      if (matrix.component[row * kMaximumAxesV1 + column] != expected) return false;
    }
  }
  return true;
}

bool checked_add(std::int64_t left, std::int64_t right, std::int64_t& result) noexcept {
  if ((right > 0 && left > kMaximumQ24MagnitudeV1 - right) ||
      (right < 0 && left < -kMaximumQ24MagnitudeV1 - right))
    return false;
  result = left + right;
  return true;
}

bool checked_sub(std::int64_t left, std::int64_t right, std::int64_t& result) noexcept {
  return checked_add(left, -right, result);
}

bool checked_mul_q24(std::int64_t left, std::int64_t right, std::int64_t& result) noexcept {
  if (!valid_fixed(left) || !valid_fixed(right)) return false;
  const auto negative = (left < 0) != (right < 0);
  const auto left_abs = left < 0 ? static_cast<std::uint64_t>(-(left + 1)) + 1U
                                 : static_cast<std::uint64_t>(left);
  const auto right_abs = right < 0 ? static_cast<std::uint64_t>(-(right + 1)) + 1U
                                   : static_cast<std::uint64_t>(right);
  constexpr auto kOne = static_cast<std::uint64_t>(kQ24OneV1);
  constexpr auto kMaximum = static_cast<std::uint64_t>(kMaximumQ24MagnitudeV1);
  const auto left_high = left_abs / kOne;
  const auto left_low = left_abs % kOne;
  const auto right_high = right_abs / kOne;
  const auto right_low = right_abs % kOne;
  const auto high_product = left_high * right_high;
  if (high_product > kMaximum / kOne) return false;
  auto scaled_abs = high_product * kOne;
  const auto cross_left = left_high * right_low;
  if (cross_left > kMaximum - scaled_abs) return false;
  scaled_abs += cross_left;
  const auto cross_right = right_high * left_low;
  if (cross_right > kMaximum - scaled_abs) return false;
  scaled_abs += cross_right;
  const auto low_product = left_low * right_low;
  const auto low_term = low_product / kOne;
  if (low_term > kMaximum - scaled_abs) return false;
  scaled_abs += low_term;
  if (scaled_abs > kMaximum) return false;
  if (!negative) {
    result = static_cast<std::int64_t>(scaled_abs);
    return true;
  }
  if (scaled_abs > static_cast<std::uint64_t>(kMaximumQ24MagnitudeV1)) return false;
  result = -static_cast<std::int64_t>(scaled_abs);
  return true;
}

bool checked_div_q24(std::int64_t left, std::int64_t right, std::int64_t& result) noexcept {
  if (!valid_fixed(left) || !valid_fixed(right) || right == 0) return false;
  const auto negative = (left < 0) != (right < 0);
  const auto left_abs = left < 0 ? static_cast<std::uint64_t>(-(left + 1)) + 1U
                                 : static_cast<std::uint64_t>(left);
  const auto right_abs = right < 0 ? static_cast<std::uint64_t>(-(right + 1)) + 1U
                                   : static_cast<std::uint64_t>(right);
  const auto quotient = left_abs / right_abs;
  constexpr auto kOne = static_cast<std::uint64_t>(kQ24OneV1);
  constexpr auto kMaximum = static_cast<std::uint64_t>(kMaximumQ24MagnitudeV1);
  if (quotient > kMaximum / kOne) return false;
  auto scaled_abs = quotient * kOne;
  auto remainder = left_abs % right_abs;
  std::uint64_t fractional = 0;
  for (std::uint8_t bit = 0; bit < 24U; ++bit) {
    remainder *= 2U;
    fractional *= 2U;
    if (remainder >= right_abs) {
      remainder -= right_abs;
      ++fractional;
    }
  }
  if (fractional > kMaximum - scaled_abs) return false;
  scaled_abs += fractional;
  if (!negative) {
    result = static_cast<std::int64_t>(scaled_abs);
    return true;
  }
  result = -static_cast<std::int64_t>(scaled_abs);
  return true;
}

bool checked_dot_q24(const VecQ24V1& left, const VecQ24V1& right,
                     std::uint8_t dimension, std::int64_t& result) noexcept {
  std::int64_t sum = 0;
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    std::int64_t product = 0;
    if (!checked_mul_q24(left.component[axis], right.component[axis], product) ||
        !checked_add(sum, product, sum))
      return false;
  }
  result = sum;
  return true;
}

bool checked_mul_u16(std::int64_t value, std::uint16_t numerator,
                     std::uint16_t denominator, std::int64_t& result) noexcept {
  if (denominator == 0U || value < 0 || !valid_fixed(value)) return false;
  const auto product = static_cast<std::uint64_t>(value) *
                       static_cast<std::uint64_t>(numerator);
  const auto scaled = product / static_cast<std::uint64_t>(denominator);
  if (scaled > static_cast<std::uint64_t>(kMaximumQ24MagnitudeV1)) return false;
  result = static_cast<std::int64_t>(scaled);
  return true;
}

bool checked_ceil_ticks(std::int64_t distance_q24, std::int64_t speed_q24,
                        std::uint64_t& ticks) noexcept {
  if (distance_q24 <= 0 || speed_q24 <= 0) return false;
  const auto numerator = static_cast<std::uint64_t>(distance_q24);
  const auto denominator = static_cast<std::uint64_t>(speed_q24);
  if (numerator > UINT64_MAX - denominator + 1U) return false;
  ticks = (numerator + denominator - 1U) / denominator;
  if (ticks == 0U) return false;
  return true;
}

bool checked_add_u64(std::uint64_t left, std::uint64_t right,
                     std::uint64_t& result) noexcept {
  if (right > UINT64_MAX - left) return false;
  result = left + right;
  return true;
}

bool checked_proper_subticks(std::uint64_t ticks, std::uint64_t numerator,
                             std::uint64_t denominator,
                             std::uint64_t& result) noexcept {
  if (denominator == 0U) return false;
  const auto quotient = ticks / denominator;
  const auto remainder = ticks % denominator;
  if (numerator != 0U && quotient > UINT64_MAX / numerator) return false;
  auto scaled = quotient * numerator;
  const auto remainder_product = remainder * numerator;
  const auto fractional = remainder_product / denominator;
  if (fractional > UINT64_MAX - scaled) return false;
  scaled += fractional;
  result = scaled;
  return true;
}

const MaterialReceiptV1* find_material(const WaveTransportContextV1& context,
                                       std::uint64_t material_id) noexcept {
  for (std::size_t index = 0; index < context.material_count; ++index)
    if (context.materials[index].material_id == material_id) return &context.materials[index];
  return nullptr;
}

bool transform_vector(const MatrixQ24V1& matrix, const VecQ24V1& input,
                      std::uint8_t dimension, VecQ24V1& output) noexcept {
  VecQ24V1 candidate{};
  for (std::size_t row = 0; row < dimension; ++row) {
    std::int64_t sum = 0;
    for (std::size_t column = 0; column < dimension; ++column) {
      std::int64_t product = 0;
      if (!checked_mul_q24(matrix.component[row * kMaximumAxesV1 + column],
                           input.component[column], product) ||
          !checked_add(sum, product, sum))
        return false;
    }
    candidate.component[row] = sum;
  }
  output = candidate;
  return true;
}

bool attenuation(std::int64_t value, std::uint16_t absorption,
                 std::uint16_t scattering, std::uint16_t transmission,
                 std::int64_t& result) noexcept {
  if (absorption > kBasisPointsOneV1 || scattering > kBasisPointsOneV1 ||
      transmission > kBasisPointsOneV1 || absorption + scattering > kBasisPointsOneV1)
    return false;
  const auto medium_remaining = static_cast<std::uint16_t>(kBasisPointsOneV1 -
                                                            absorption - scattering);
  if (!checked_mul_u16(value, medium_remaining, kBasisPointsOneV1, result)) return false;
  return checked_mul_u16(result, transmission, kBasisPointsOneV1, result);
}

std::uint64_t digest_observations(const WaveObservationBatchV1& output) noexcept {
  EncoderV1 encoder{};
  encoder.u32(output.observation_count);
  for (std::size_t index = 0; index < output.observation_count; ++index) {
    const auto& observation = output.observations[index];
    encoder.u64(observation.packet_id);
    encoder.u64(observation.source_event_id);
    encoder.byte(static_cast<std::uint8_t>(observation.kind));
    encoder.byte(observation.dimension);
    encoder.byte(observation.mode_id);
    encoder.byte(observation.polarization_mask);
    encoder.u16(observation.flags);
    encoder.u64(observation.arrival_tick);
    encoder.u64(observation.observer_proper_subticks);
    encoder.i64(observation.observed_frequency_q24);
    encoder.i64(observation.observed_radiance_q24);
    encoder.i64(observation.observed_pressure_q24);
    encode_vec(encoder, observation.arrival_position);
    encode_vec(encoder, observation.arrival_direction);
  }
  return encoder.hash;
}

WaveTransportStatusV1 validate_metric(const MetricReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_metric(encoder, value);
  if (value.contract_version != kWaveTransportContractVersionV1)
    return WaveTransportStatusV1::UnsupportedContractVersion;
  if (value.canonical_size != encoder.size)
    return WaveTransportStatusV1::NonCanonicalSize;
  if (value.canonical_digest != encoder.hash)
    return WaveTransportStatusV1::NonCanonicalDigest;
  if (!valid_id(value.receipt_id) || !valid_id(value.metric_head) ||
      !valid_id(value.universe_id) || !valid_id(value.world_id) ||
      !valid_id(value.coordinate_head))
    return WaveTransportStatusV1::InvalidIdentity;
  if (!is_valid_dimension_v1(value.dimension)) return WaveTransportStatusV1::InvalidDimension;
  if (value.active_axis_mask != active_axis_mask_v1(value.dimension) || value.reserved0 != 0U ||
      !zero_bytes(value.reserved1))
    return WaveTransportStatusV1::InvalidAxisMask;
  for (std::size_t axis = 0; axis < kMaximumAxesV1; ++axis) {
    if (!valid_fixed(value.diagonal_q24[axis])) return WaveTransportStatusV1::InvalidMetric;
    if (axis < value.dimension) {
      if (!positive_fixed(value.diagonal_q24[axis])) return WaveTransportStatusV1::InvalidMetric;
    } else if (value.diagonal_q24[axis] != 0) {
      return WaveTransportStatusV1::InvalidAxisMask;
    }
  }
  if (!positive_fixed(value.vacuum_speed_q24) ||
      !positive_fixed(value.maximum_path_length_q24))
    return WaveTransportStatusV1::InvalidMetric;
  return WaveTransportStatusV1::Ready;
}

WaveTransportStatusV1 validate_law(const LawReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_law(encoder, value);
  if (value.contract_version != kWaveTransportContractVersionV1)
    return WaveTransportStatusV1::UnsupportedContractVersion;
  if (value.canonical_size != encoder.size) return WaveTransportStatusV1::NonCanonicalSize;
  if (value.canonical_digest != encoder.hash) return WaveTransportStatusV1::NonCanonicalDigest;
  if (!valid_id(value.receipt_id) || !valid_id(value.law_head) ||
      !valid_id(value.universe_id) || !valid_id(value.world_id) ||
      !valid_id(value.parent_law_head) || !valid_id(value.metric_head) ||
      !valid_id(value.causal_head))
    return WaveTransportStatusV1::InvalidIdentity;
  if (!is_valid_dimension_v1(value.dimension) ||
      value.active_axis_mask != active_axis_mask_v1(value.dimension) || value.reserved0 != 0U ||
      !zero_bytes(value.reserved1))
    return WaveTransportStatusV1::InvalidAxisMask;
  if (value.tick_hz != kCanonicalTickHzV1 || value.generation == 0U ||
      value.observer_proper_time_numerator == 0U ||
      value.observer_proper_time_denominator == 0U ||
      value.observer_proper_time_numerator > UINT64_C(1'048'576) ||
      value.observer_proper_time_denominator > UINT64_C(1'048'576) ||
      value.maximum_work_units == 0U)
    return WaveTransportStatusV1::InvalidLaw;
  return WaveTransportStatusV1::Ready;
}

WaveTransportStatusV1 validate_material(const MaterialReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_material(encoder, value);
  if (value.contract_version != kWaveTransportContractVersionV1)
    return WaveTransportStatusV1::UnsupportedContractVersion;
  if (value.canonical_size != encoder.size) return WaveTransportStatusV1::NonCanonicalSize;
  if (value.canonical_digest != encoder.hash) return WaveTransportStatusV1::NonCanonicalDigest;
  if (!valid_id(value.material_id) || !valid_id(value.material_head) ||
      !valid_id(value.universe_id) || !valid_id(value.world_id) ||
      !valid_id(value.field_head))
    return WaveTransportStatusV1::InvalidIdentity;
  if (!valid_medium_kind(value.kind) || !is_valid_dimension_v1(value.dimension) ||
      value.reserved0 != 0U || !zero_bytes(value.reserved1))
    return WaveTransportStatusV1::InvalidMaterial;
  if (!positive_fixed(value.signal_speed_q24) || !positive_fixed(value.refractive_index_q24) ||
      value.absorption_basis_points > kBasisPointsOneV1 ||
      value.scattering_basis_points > kBasisPointsOneV1 ||
      static_cast<std::uint32_t>(value.absorption_basis_points) +
              static_cast<std::uint32_t>(value.scattering_basis_points) >
          kBasisPointsOneV1)
    return WaveTransportStatusV1::InvalidMaterial;
  return WaveTransportStatusV1::Ready;
}

WaveTransportStatusV1 validate_field(const FieldReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_field(encoder, value);
  if (value.contract_version != kWaveTransportContractVersionV1)
    return WaveTransportStatusV1::UnsupportedContractVersion;
  if (value.canonical_size != encoder.size) return WaveTransportStatusV1::NonCanonicalSize;
  if (value.canonical_digest != encoder.hash) return WaveTransportStatusV1::NonCanonicalDigest;
  if (!valid_id(value.field_id) || !valid_id(value.field_head) ||
      !valid_id(value.universe_id) || !valid_id(value.world_id))
    return WaveTransportStatusV1::InvalidIdentity;
  if (!is_valid_dimension_v1(value.dimension) || !zero_bytes(value.reserved0) ||
      !zero_bytes(value.reserved1))
    return WaveTransportStatusV1::InvalidField;
  const auto mode_mask = mode_mask_for_dimension_64(value.dimension);
  if (value.active_mode_mask == 0U || (value.active_mode_mask & ~mode_mask) != 0U ||
      value.active_mode_mask_low != static_cast<std::uint16_t>(value.active_mode_mask) ||
      value.maximum_mode_id >= static_cast<std::uint8_t>(value.dimension * 4U) ||
      value.active_polarization_mask == 0U ||
      (value.active_polarization_mask &
       static_cast<std::uint8_t>(~polarization_mask_for_dimension(value.dimension))) != 0U)
    return WaveTransportStatusV1::InvalidField;
  if (!positive_fixed(value.minimum_frequency_q24) ||
      !positive_fixed(value.maximum_frequency_q24) ||
      value.minimum_frequency_q24 > value.maximum_frequency_q24)
    return WaveTransportStatusV1::InvalidField;
  return WaveTransportStatusV1::Ready;
}

WaveTransportStatusV1 validate_boundary(const BoundaryReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_boundary(encoder, value);
  if (value.contract_version != kWaveTransportContractVersionV1)
    return WaveTransportStatusV1::UnsupportedContractVersion;
  if (value.canonical_size != encoder.size) return WaveTransportStatusV1::NonCanonicalSize;
  if (value.canonical_digest != encoder.hash) return WaveTransportStatusV1::NonCanonicalDigest;
  if (!valid_id(value.boundary_id) || !valid_id(value.boundary_head) ||
      !valid_id(value.universe_id) || !valid_id(value.world_id) ||
      !valid_id(value.source_node_id) || !valid_id(value.destination_node_id))
    return WaveTransportStatusV1::InvalidIdentity;
  if (!valid_boundary_kind(value.kind) || !is_valid_dimension_v1(value.dimension) ||
      value.reserved0 != 0U || value.reserved1 != 0U || !zero_bytes(value.reserved2))
    return WaveTransportStatusV1::InvalidBoundary;
  if (value.transmission_basis_points > kBasisPointsOneV1 ||
      value.absorption_basis_points > kBasisPointsOneV1 ||
      value.scattering_basis_points > kBasisPointsOneV1 ||
      static_cast<std::uint32_t>(value.absorption_basis_points) +
              static_cast<std::uint32_t>(value.scattering_basis_points) >
          kBasisPointsOneV1 || !positive_fixed(value.refractive_index_before_q24) ||
      !positive_fixed(value.refractive_index_after_q24))
    return WaveTransportStatusV1::InvalidBoundary;
  if (!vector_valid(value.normal, value.dimension, false) ||
      !matrix_valid(value.transform, value.dimension))
    return WaveTransportStatusV1::InvalidTransform;
  const auto ordinary = value.kind == BoundaryKindV1::Open ||
                        value.kind == BoundaryKindV1::Absorber ||
                        value.kind == BoundaryKindV1::Occluder;
  if (ordinary && value.transform_id != 0U) return WaveTransportStatusV1::InvalidBoundary;
  if (!ordinary && !valid_id(value.transform_id)) return WaveTransportStatusV1::InvalidBoundary;
  if (value.kind == BoundaryKindV1::Open &&
      (!identity_matrix(value.transform, value.dimension) || value.transit_ticks != 0U ||
       value.medium_before_id != 0U || value.medium_after_id != 0U))
    return WaveTransportStatusV1::InvalidBoundary;
  if (value.kind == BoundaryKindV1::Refractor &&
      (value.medium_before_id == 0U || value.medium_after_id == 0U))
    return WaveTransportStatusV1::InvalidBoundary;
  if ((value.kind == BoundaryKindV1::Portal || value.kind == BoundaryKindV1::Seam) &&
      value.transit_ticks == 0U)
    return WaveTransportStatusV1::InvalidBoundary;
  return WaveTransportStatusV1::Ready;
}

WaveTransportStatusV1 validate_causal(const CausalReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_causal(encoder, value);
  if (value.contract_version != kWaveTransportContractVersionV1)
    return WaveTransportStatusV1::UnsupportedContractVersion;
  if (value.canonical_size != encoder.size) return WaveTransportStatusV1::NonCanonicalSize;
  if (value.canonical_digest != encoder.hash) return WaveTransportStatusV1::NonCanonicalDigest;
  if (!valid_id(value.receipt_id) || !valid_id(value.causal_head) ||
      !valid_id(value.universe_id) || !valid_id(value.world_id) ||
      !valid_id(value.topology_generation) || !valid_id(value.law_head) ||
      value.maximum_transit_ticks == 0U || value.maximum_interactions == 0U ||
      value.maximum_interactions > kMaximumInteractionsV1 || !zero_bytes(value.reserved))
    return WaveTransportStatusV1::InvalidCausalReceipt;
  return WaveTransportStatusV1::Ready;
}

WaveTransportStatusV1 validate_observer(const ObserverReceiptV1& value,
                                        std::uint8_t dimension,
                                        std::uint64_t universe_id,
                                        std::uint64_t world_id) noexcept {
  if (!valid_id(value.observer_id) || !valid_id(value.node_id) ||
      value.universe_id != universe_id || value.world_id != world_id ||
      value.dimension != dimension || !zero_bytes(value.reserved0) ||
      !vector_valid(value.position, dimension, false) ||
      !vector_valid(value.velocity, dimension, false))
    return WaveTransportStatusV1::InvalidObserver;
  return WaveTransportStatusV1::Ready;
}

WaveTransportStatusV1 validate_packet(const WaveTransportContextV1& context,
                                      const WavePacketV1& packet) noexcept {
  if (packet.contract_version != kWaveTransportContractVersionV1 || packet.reserved0 != 0U)
    return packet.contract_version == kWaveTransportContractVersionV1
               ? WaveTransportStatusV1::ReservedNonZero
               : WaveTransportStatusV1::UnsupportedContractVersion;
  if (!valid_id(packet.packet_id) || !valid_id(packet.stable_order_key) ||
      !valid_id(packet.source_event_id) || !valid_id(packet.source_node_id) ||
      !valid_id(packet.causal_event_id))
    return WaveTransportStatusV1::InvalidIdentity;
  if (!valid_wave_kind(packet.kind) || !is_valid_dimension_v1(packet.dimension) ||
      packet.dimension != context.law.dimension)
    return WaveTransportStatusV1::InvalidPacket;
  if (!vector_valid(packet.origin, packet.dimension, false) ||
      !vector_valid(packet.direction, packet.dimension, true) ||
      !vector_valid(packet.source_velocity, packet.dimension, false))
    return WaveTransportStatusV1::InvalidPacket;
  if (!positive_fixed(packet.path_length_q24) ||
      packet.path_length_q24 > context.metric.maximum_path_length_q24 ||
      !positive_fixed(packet.frequency_q24) ||
      packet.frequency_q24 < context.field.minimum_frequency_q24 ||
      packet.frequency_q24 > context.field.maximum_frequency_q24 ||
      !positive_fixed(packet.amplitude_q24) || !positive_fixed(packet.emission_redshift_q24) ||
      packet.emission_redshift_q24 > 4 * kQ24OneV1)
    return WaveTransportStatusV1::InvalidPacket;
  if (packet.mode_id >= static_cast<std::uint8_t>(context.field.dimension * 4U) ||
      (context.field.active_mode_mask & (UINT64_C(1) << packet.mode_id)) == 0U)
    return WaveTransportStatusV1::UnsupportedMode;
  if (packet.polarization_mask == 0U ||
      (packet.polarization_mask &
       static_cast<std::uint8_t>(~context.field.active_polarization_mask)) != 0U)
    return WaveTransportStatusV1::UnsupportedPolarization;
  const auto* packet_material =
      packet.medium_id == 0U ? nullptr : find_material(context, packet.medium_id);
  if (packet.kind == WaveKindV1::PhononLikePressure &&
      (packet.medium_id == 0U || packet_material == nullptr ||
       packet_material->kind == MediumKindV1::Vacuum || packet.polarization_mask != 1U))
    return packet.medium_id == 0U || packet_material == nullptr ||
                   packet_material->kind == MediumKindV1::Vacuum
               ? WaveTransportStatusV1::MediumRequired
               : WaveTransportStatusV1::UnsupportedPolarization;
  if (packet.medium_id != 0U && packet_material == nullptr)
    return WaveTransportStatusV1::MissingMaterial;
  if (packet.emitted_tick > context.causal.observation_tick)
    return WaveTransportStatusV1::CausalOrderViolation;
  if (!zero_bytes(packet.reserved1)) return WaveTransportStatusV1::ReservedNonZero;
  return WaveTransportStatusV1::Ready;
}

bool same_admission(const ContextAdmissionReceiptV1& left,
                    const ContextAdmissionReceiptV1& right) noexcept {
  return left.status == right.status && left.context_digest == right.context_digest &&
         left.metric_digest == right.metric_digest && left.law_digest == right.law_digest &&
         left.field_digest == right.field_digest && left.causal_digest == right.causal_digest &&
         left.receipt_digest == right.receipt_digest;
}

}  // namespace

void seal_metric_v1(MetricReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_metric(encoder, value);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

void seal_law_v1(LawReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_law(encoder, value);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

void seal_material_v1(MaterialReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_material(encoder, value);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

void seal_field_v1(FieldReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_field(encoder, value);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

void seal_boundary_v1(BoundaryReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_boundary(encoder, value);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

void seal_causal_v1(CausalReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_causal(encoder, value);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

void seal_context_v1(WaveTransportContextV1& value) noexcept {
  EncoderV1 encoder{};
  encode_context(encoder, value);
  value.canonical_size = encoder.size;
  value.context_digest = encoder.hash;
}

std::uint64_t digest_metric_v1(const MetricReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_metric(encoder, value);
  return encoder.hash;
}

std::uint64_t digest_law_v1(const LawReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_law(encoder, value);
  return encoder.hash;
}

std::uint64_t digest_material_v1(const MaterialReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_material(encoder, value);
  return encoder.hash;
}

std::uint64_t digest_field_v1(const FieldReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_field(encoder, value);
  return encoder.hash;
}

std::uint64_t digest_boundary_v1(const BoundaryReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_boundary(encoder, value);
  return encoder.hash;
}

std::uint64_t digest_causal_v1(const CausalReceiptV1& value) noexcept {
  EncoderV1 encoder{};
  encode_causal(encoder, value);
  return encoder.hash;
}

std::uint64_t digest_context_v1(const WaveTransportContextV1& value) noexcept {
  EncoderV1 encoder{};
  encode_context(encoder, value);
  return encoder.hash;
}

WaveTransportStatusV1 validate_context_v1(const WaveTransportContextV1& value,
                                           ContextAdmissionReceiptV1& receipt) noexcept {
  ContextAdmissionReceiptV1 candidate{};
  candidate.status = WaveTransportStatusV1::InvalidReceipt;

  if (value.contract_version != kWaveTransportContractVersionV1) {
    candidate.status = WaveTransportStatusV1::UnsupportedContractVersion;
    receipt = candidate;
    return candidate.status;
  }
  if (!valid_id(value.universe_id) || !valid_id(value.world_id)) {
    candidate.status = WaveTransportStatusV1::InvalidIdentity;
    receipt = candidate;
    return candidate.status;
  }
  if (value.material_count > kMaximumMaterialsV1 ||
      value.boundary_count > kMaximumBoundariesV1 || !zero_bytes(value.reserved0)) {
    candidate.status = WaveTransportStatusV1::CapacityExceeded;
    receipt = candidate;
    return candidate.status;
  }
  const auto metric_status = validate_metric(value.metric);
  const auto law_status = validate_law(value.law);
  const auto field_status = validate_field(value.field);
  const auto causal_status = validate_causal(value.causal);
  if (metric_status != WaveTransportStatusV1::Ready) {
    candidate.status = metric_status;
    receipt = candidate;
    return candidate.status;
  }
  if (law_status != WaveTransportStatusV1::Ready) {
    candidate.status = law_status;
    receipt = candidate;
    return candidate.status;
  }
  if (field_status != WaveTransportStatusV1::Ready) {
    candidate.status = field_status;
    receipt = candidate;
    return candidate.status;
  }
  if (causal_status != WaveTransportStatusV1::Ready) {
    candidate.status = causal_status;
    receipt = candidate;
    return candidate.status;
  }
  if (value.metric.universe_id != value.universe_id || value.metric.world_id != value.world_id ||
      value.law.universe_id != value.universe_id || value.law.world_id != value.world_id ||
      value.field.universe_id != value.universe_id || value.field.world_id != value.world_id ||
      value.causal.universe_id != value.universe_id || value.causal.world_id != value.world_id ||
      value.metric.dimension != value.law.dimension || value.field.dimension != value.law.dimension ||
      value.metric.active_axis_mask != value.law.active_axis_mask ||
      value.law.metric_head != value.metric.metric_head ||
      value.law.causal_head != value.causal.causal_head ||
      value.causal.law_head != value.law.law_head) {
    candidate.status = WaveTransportStatusV1::InvalidReceipt;
    receipt = candidate;
    return candidate.status;
  }
  const auto observer_status = validate_observer(value.observer, value.law.dimension,
                                                  value.universe_id, value.world_id);
  if (observer_status != WaveTransportStatusV1::Ready) {
    candidate.status = observer_status;
    receipt = candidate;
    return candidate.status;
  }
  std::uint64_t previous_id = 0;
  for (std::size_t index = 0; index < value.material_count; ++index) {
    const auto& material = value.materials[index];
    const auto status = validate_material(material);
    if (status != WaveTransportStatusV1::Ready) {
      candidate.status = status;
      receipt = candidate;
      return candidate.status;
    }
    if (material.universe_id != value.universe_id || material.world_id != value.world_id ||
        material.dimension != value.law.dimension || material.material_id <= previous_id) {
      candidate.status = WaveTransportStatusV1::DuplicateOrUnsorted;
      receipt = candidate;
      return candidate.status;
    }
    previous_id = material.material_id;
  }
  previous_id = 0;
  for (std::size_t index = 0; index < value.boundary_count; ++index) {
    const auto& boundary = value.boundaries[index];
    const auto status = validate_boundary(boundary);
    if (status != WaveTransportStatusV1::Ready) {
      candidate.status = status;
      receipt = candidate;
      return candidate.status;
    }
    if (boundary.universe_id != value.universe_id || boundary.world_id != value.world_id ||
        boundary.dimension != value.law.dimension || boundary.boundary_id <= previous_id ||
        (boundary.medium_before_id != 0U &&
         find_material(value, boundary.medium_before_id) == nullptr) ||
        (boundary.medium_after_id != 0U &&
         find_material(value, boundary.medium_after_id) == nullptr)) {
      candidate.status = boundary.boundary_id <= previous_id
                            ? WaveTransportStatusV1::DuplicateOrUnsorted
                            : WaveTransportStatusV1::MissingMaterial;
      receipt = candidate;
      return candidate.status;
    }
    previous_id = boundary.boundary_id;
  }
  EncoderV1 context_encoder{};
  encode_context(context_encoder, value);
  if (value.canonical_size != context_encoder.size) {
    candidate.status = WaveTransportStatusV1::NonCanonicalSize;
    receipt = candidate;
    return candidate.status;
  }
  if (value.context_digest != context_encoder.hash) {
    candidate.status = WaveTransportStatusV1::NonCanonicalDigest;
    receipt = candidate;
    return candidate.status;
  }
  candidate.status = WaveTransportStatusV1::Ready;
  candidate.context_digest = value.context_digest;
  candidate.metric_digest = value.metric.canonical_digest;
  candidate.law_digest = value.law.canonical_digest;
  candidate.field_digest = value.field.canonical_digest;
  candidate.causal_digest = value.causal.canonical_digest;
  EncoderV1 receipt_encoder{};
  receipt_encoder.u64(candidate.context_digest);
  receipt_encoder.u64(candidate.metric_digest);
  receipt_encoder.u64(candidate.law_digest);
  receipt_encoder.u64(candidate.field_digest);
  receipt_encoder.u64(candidate.causal_digest);
  candidate.receipt_digest = receipt_encoder.hash;
  receipt = candidate;
  return candidate.status;
}

WaveTransportStatusV1 transport_v1(const WaveTransportContextV1& context,
                                    const ContextAdmissionReceiptV1& admission,
                                    const WavePacketBatchV1& packets,
                                    const WaveInteractionBatchV1& interactions,
                                    const WaveExecutionControlV1& control,
                                    WaveObservationBatchV1& output) noexcept {
  ContextAdmissionReceiptV1 fresh_admission{};
  const auto context_status = validate_context_v1(context, fresh_admission);
  if (context_status != WaveTransportStatusV1::Ready ||
      admission.status != WaveTransportStatusV1::Ready ||
      !same_admission(admission, fresh_admission))
    return context_status == WaveTransportStatusV1::Ready
               ? WaveTransportStatusV1::InvalidReceipt
               : context_status;
  if (packets.packet_count > kMaximumPacketsV1 || interactions.interaction_count >
                                                    kMaximumInteractionsV1 ||
      interactions.interaction_count > context.causal.maximum_interactions ||
      !zero_bytes(packets.reserved) || !zero_bytes(interactions.reserved))
    return WaveTransportStatusV1::CapacityExceeded;
  if (control.cancellation_requested != nullptr &&
      control.cancellation_requested->load(std::memory_order_relaxed))
    return WaveTransportStatusV1::Cancelled;
  WaveObservationBatchV1 candidate{};
  candidate.receipt.status = WaveTransportStatusV1::Ready;
  candidate.receipt.context_digest = context.context_digest;
  candidate.receipt.packet_count = packets.packet_count;
  candidate.receipt.interaction_count = interactions.interaction_count;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t previous_packet_id = 0;
  std::uint64_t previous_order_key = 0;
  for (std::size_t index = 0; index < packets.packet_count; ++index) {
    const auto& packet = packets.packets[index];
    const auto packet_status = validate_packet(context, packet);
    if (packet_status != WaveTransportStatusV1::Ready) return packet_status;
    if (packet.packet_id <= previous_packet_id || packet.stable_order_key <= previous_order_key)
      return WaveTransportStatusV1::DuplicateOrUnsorted;
    previous_packet_id = packet.packet_id;
    previous_order_key = packet.stable_order_key;
  }
  std::uint64_t previous_interaction_packet = 0;
  std::int64_t previous_distance = -1;
  std::size_t referenced_packet_index = 0;
  for (std::size_t index = 0; index < interactions.interaction_count; ++index) {
    const auto& interaction = interactions.interactions[index];
    while (referenced_packet_index < packets.packet_count &&
           packets.packets[referenced_packet_index].packet_id < interaction.packet_id)
      ++referenced_packet_index;
    const auto interaction_packet_exists =
        referenced_packet_index < packets.packet_count &&
        packets.packets[referenced_packet_index].packet_id == interaction.packet_id;
    if (!valid_id(interaction.packet_id) || !interaction_packet_exists ||
        interaction.boundary_index >= context.boundary_count ||
        interaction.distance_from_source_q24 <= 0 ||
        !valid_fixed(interaction.distance_from_source_q24) ||
        !valid_id(interaction.causal_event_id) || !zero_bytes(interaction.reserved1))
      return WaveTransportStatusV1::InvalidInteraction;
    if (interaction.packet_id < previous_interaction_packet ||
        (interaction.packet_id == previous_interaction_packet &&
         interaction.distance_from_source_q24 <= previous_distance))
      return WaveTransportStatusV1::DuplicateOrUnsorted;
    previous_interaction_packet = interaction.packet_id;
    previous_distance = interaction.distance_from_source_q24;
  }
  std::size_t interaction_index = 0;
  for (std::size_t packet_index = 0; packet_index < packets.packet_count; ++packet_index) {
    ++cancellation_polls;
    if (control.cancellation_requested != nullptr &&
        control.cancellation_requested->load(std::memory_order_relaxed))
      return WaveTransportStatusV1::Cancelled;
    const auto& packet = packets.packets[packet_index];
    const MaterialReceiptV1* material =
        packet.medium_id == 0U ? nullptr : find_material(context, packet.medium_id);
    std::uint64_t propagation_ticks = 0;
    std::uint64_t transit_ticks = 0;
    std::int64_t last_interaction_distance = 0;
    std::int64_t frequency = packet.frequency_q24;
    std::int64_t amplitude = packet.amplitude_q24;
    VecQ24V1 direction = packet.direction;
    VecQ24V1 position = packet.origin;
    std::uint64_t current_node = packet.source_node_id;
    std::uint64_t current_medium = packet.medium_id;
    std::uint16_t flags = 0;
    bool blocked = false;
    while (interaction_index < interactions.interaction_count &&
           interactions.interactions[interaction_index].packet_id == packet.packet_id) {
      ++cancellation_polls;
      if (control.cancellation_requested != nullptr &&
          control.cancellation_requested->load(std::memory_order_relaxed))
        return WaveTransportStatusV1::Cancelled;
      const auto& interaction = interactions.interactions[interaction_index];
      if (interaction.distance_from_source_q24 > packet.path_length_q24 ||
          interaction.causal_event_id != packet.causal_event_id)
        return WaveTransportStatusV1::InvalidInteraction;
      const auto& boundary = context.boundaries[interaction.boundary_index];
      std::int64_t segment_distance = 0;
      if (!checked_sub(interaction.distance_from_source_q24, last_interaction_distance,
                       segment_distance))
        return WaveTransportStatusV1::ArithmeticOverflow;
      const auto segment_speed_q24 = material == nullptr ? context.metric.vacuum_speed_q24
                                                         : material->signal_speed_q24;
      std::uint64_t segment_ticks = 0;
      if (!checked_ceil_ticks(segment_distance, segment_speed_q24, segment_ticks) ||
          !checked_add_u64(propagation_ticks, segment_ticks, propagation_ticks))
        return WaveTransportStatusV1::ArithmeticOverflow;
      last_interaction_distance = interaction.distance_from_source_q24;
      if (boundary.source_node_id != current_node ||
          (boundary.medium_before_id != 0U && boundary.medium_before_id != current_medium))
        return WaveTransportStatusV1::InvalidInteraction;
      std::int64_t attenuated = 0;
      if (!attenuation(amplitude, material == nullptr ? 0U : material->absorption_basis_points,
                       material == nullptr ? 0U : material->scattering_basis_points,
                       kBasisPointsOneV1, attenuated))
        return WaveTransportStatusV1::ArithmeticOverflow;
      amplitude = attenuated;
      if (!attenuation(amplitude, boundary.absorption_basis_points,
                       boundary.scattering_basis_points, boundary.transmission_basis_points,
                       attenuated))
        return WaveTransportStatusV1::ArithmeticOverflow;
      amplitude = attenuated;
      if (boundary.absorption_basis_points != 0U) flags |=
          static_cast<std::uint16_t>(WaveObservationFlagV1::Absorbed);
      if (boundary.scattering_basis_points != 0U) flags |=
          static_cast<std::uint16_t>(WaveObservationFlagV1::Scattered);
      if (boundary.kind == BoundaryKindV1::Occluder ||
          boundary.transmission_basis_points == 0U) {
        blocked = true;
        flags |= static_cast<std::uint16_t>(WaveObservationFlagV1::Blocked);
        amplitude = 0;
      }
      if (boundary.kind == BoundaryKindV1::ScatteringVolume ||
          boundary.kind == BoundaryKindV1::Refractor ||
          boundary.kind == BoundaryKindV1::Portal || boundary.kind == BoundaryKindV1::Seam) {
        VecQ24V1 transformed{};
        if (!transform_vector(boundary.transform, direction, packet.dimension, transformed))
          return WaveTransportStatusV1::InvalidTransform;
        direction = transformed;
        if (!vector_valid(direction, packet.dimension, true))
          return WaveTransportStatusV1::InvalidTransform;
        if (!transform_vector(boundary.transform, position, packet.dimension, transformed))
          return WaveTransportStatusV1::InvalidTransform;
        position = transformed;
      }
      if (boundary.kind == BoundaryKindV1::Refractor) {
        flags |= static_cast<std::uint16_t>(WaveObservationFlagV1::Refracted);
        if (boundary.medium_after_id == 0U) return WaveTransportStatusV1::MediumRequired;
        current_node = boundary.destination_node_id;
        current_medium = boundary.medium_after_id;
        material = find_material(context, current_medium);
        if (material == nullptr) return WaveTransportStatusV1::MissingMaterial;
      }
      if (boundary.kind == BoundaryKindV1::Portal || boundary.kind == BoundaryKindV1::Seam) {
        if (boundary.kind == BoundaryKindV1::Portal)
          flags |= static_cast<std::uint16_t>(WaveObservationFlagV1::CrossedPortal);
        else
          flags |= static_cast<std::uint16_t>(WaveObservationFlagV1::CrossedSeam);
        if (boundary.transit_ticks > context.causal.maximum_transit_ticks ||
            !checked_add_u64(transit_ticks, boundary.transit_ticks, transit_ticks))
          return WaveTransportStatusV1::CausalOrderViolation;
        current_node = boundary.destination_node_id;
        current_medium = boundary.medium_after_id;
        if (packet.kind == WaveKindV1::PhononLikePressure && current_medium == 0U)
          return WaveTransportStatusV1::MediumRequired;
        material = current_medium == 0U ? nullptr : find_material(context, current_medium);
        if (current_medium != 0U && material == nullptr) return WaveTransportStatusV1::MissingMaterial;
      }
      ++interaction_index;
      if (work_units > UINT64_MAX - 8U) return WaveTransportStatusV1::ArithmeticOverflow;
      work_units += 8U;
      if (work_units > context.law.maximum_work_units)
        return WaveTransportStatusV1::WorkBudgetExceeded;
    }
    const auto final_speed_q24 = material == nullptr ? context.metric.vacuum_speed_q24
                                                      : material->signal_speed_q24;
    std::int64_t final_segment_distance = 0;
    if (!checked_sub(packet.path_length_q24, last_interaction_distance,
                     final_segment_distance))
      return WaveTransportStatusV1::ArithmeticOverflow;
    if (final_segment_distance > 0) {
      std::uint64_t final_segment_ticks = 0;
      if (!checked_ceil_ticks(final_segment_distance, final_speed_q24, final_segment_ticks) ||
          !checked_add_u64(propagation_ticks, final_segment_ticks, propagation_ticks))
        return WaveTransportStatusV1::ArithmeticOverflow;
    }
    std::uint64_t arrival_tick = 0;
    if (!checked_add_u64(packet.emitted_tick, propagation_ticks, arrival_tick) ||
        !checked_add_u64(arrival_tick, transit_ticks, arrival_tick))
      return WaveTransportStatusV1::ArithmeticOverflow;
    std::int64_t relative_velocity_component = 0;
    VecQ24V1 relative_velocity{};
    for (std::size_t axis = 0; axis < packet.dimension; ++axis) {
      if (!checked_sub(context.observer.velocity.component[axis],
                       packet.source_velocity.component[axis],
                       relative_velocity.component[axis]))
        return WaveTransportStatusV1::ArithmeticOverflow;
    }
    if (!checked_dot_q24(relative_velocity, direction, packet.dimension,
                         relative_velocity_component))
      return WaveTransportStatusV1::ArithmeticOverflow;
    std::int64_t beta_q24 = 0;
    const auto observed_speed_q24 = final_speed_q24;
    if (!checked_div_q24(relative_velocity_component, observed_speed_q24, beta_q24))
      return WaveTransportStatusV1::ArithmeticOverflow;
    std::int64_t doppler_factor = 0;
    if (!checked_sub(kQ24OneV1, beta_q24, doppler_factor) || doppler_factor <= 0 ||
        doppler_factor > 4 * kQ24OneV1)
      return WaveTransportStatusV1::ArithmeticOverflow;
    std::int64_t shifted = 0;
    if (!checked_mul_q24(frequency, packet.emission_redshift_q24, shifted) ||
        !checked_mul_q24(shifted, doppler_factor, frequency))
      return WaveTransportStatusV1::ArithmeticOverflow;
    if (beta_q24 != 0) flags |= static_cast<std::uint16_t>(WaveObservationFlagV1::DopplerShifted);
    if (packet.emission_redshift_q24 != kQ24OneV1)
      flags |= static_cast<std::uint16_t>(WaveObservationFlagV1::Redshifted);
    std::uint64_t proper_subticks = 0;
    if (!checked_proper_subticks(arrival_tick, context.law.observer_proper_time_numerator,
                                 context.law.observer_proper_time_denominator,
                                 proper_subticks))
      return WaveTransportStatusV1::ArithmeticOverflow;
    WaveObservationV1 observation{};
    observation.packet_id = packet.packet_id;
    observation.source_event_id = packet.source_event_id;
    observation.kind = packet.kind;
    observation.dimension = packet.dimension;
    observation.mode_id = packet.mode_id;
    observation.polarization_mask = packet.polarization_mask;
    observation.flags = flags;
    observation.arrival_tick = arrival_tick;
    observation.observer_proper_subticks = proper_subticks;
    observation.observed_frequency_q24 = frequency;
    observation.arrival_position = position;
    observation.arrival_direction = direction;
    if (arrival_tick <= context.causal.observation_tick && !blocked && amplitude > 0) {
      observation.flags |= static_cast<std::uint16_t>(WaveObservationFlagV1::Arrived);
      if (packet.kind == WaveKindV1::PhotonLikeRadiance)
        observation.observed_radiance_q24 = amplitude;
      else
        observation.observed_pressure_q24 = amplitude;
    } else {
      observation.observed_radiance_q24 = 0;
      observation.observed_pressure_q24 = 0;
    }
    candidate.observations[candidate.observation_count++] = observation;
    ++work_units;
    if (work_units > context.law.maximum_work_units) return WaveTransportStatusV1::WorkBudgetExceeded;
  }
  if (interaction_index != interactions.interaction_count) return WaveTransportStatusV1::InvalidInteraction;
  candidate.receipt.work_units = work_units;
  candidate.receipt.cancellation_polls = cancellation_polls;
  candidate.receipt.observation_digest = digest_observations(candidate);
  output = candidate;
  return WaveTransportStatusV1::Ready;
}

}  // namespace latticewake::physics::transport::waves::v1
