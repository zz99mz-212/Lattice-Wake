#include "observation/spectral/v1/relativistic_spectral_observation_v1.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <limits>
#include <type_traits>

namespace latticewake::observation::spectral::v1 {
namespace {

constexpr std::uint64_t kQ32One = UINT64_C(1) << 32U;
constexpr std::uint32_t kMaximumVelocityQ30 = kQ30OneV1 / 2U;
constexpr std::uint64_t kMaximumAggregateEnergyQ30 =
    static_cast<std::uint64_t>(kMaximumPathsV1) * kQ30OneV1;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

[[nodiscard]] constexpr bool valid_topology(TopologyV1 topology) noexcept {
  return topology == TopologyV1::Planar || topology == TopologyV1::Mobius;
}

[[nodiscard]] constexpr bool valid_orientation(
    OrientationV1 orientation) noexcept {
  return orientation == OrientationV1::Normal ||
         orientation == OrientationV1::Reflected;
}

[[nodiscard]] constexpr bool valid_mode(WaveModeV1 mode) noexcept {
  return mode == WaveModeV1::ElectromagneticLike ||
         mode == WaveModeV1::AcousticMedium ||
         mode == WaveModeV1::NamedInstrumentConversion;
}

[[nodiscard]] constexpr bool valid_interaction(InteractionKindV1 kind) noexcept {
  return kind == InteractionKindV1::Material ||
         kind == InteractionKindV1::Portal;
}

[[nodiscard]] constexpr std::uint16_t axis_mask(
    std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

[[nodiscard]] constexpr bool checked_add_u64(std::uint64_t left,
                                             std::uint64_t right,
                                             std::uint64_t &output) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) return false;
  output = left + right;
  return true;
}

[[nodiscard]] constexpr bool checked_mul_u64(std::uint64_t left,
                                             std::uint64_t right,
                                             std::uint64_t &output) noexcept {
  if (left != 0 &&
      right > std::numeric_limits<std::uint64_t>::max() / left) {
    return false;
  }
  output = left * right;
  return true;
}

[[nodiscard]] constexpr std::uint32_t q16_to_q30(
    std::uint32_t value_q16) noexcept {
  return value_q16 << 14U;
}

[[nodiscard]] constexpr std::uint32_t saturating_u32(
    std::uint64_t value) noexcept {
  return value > std::numeric_limits<std::uint32_t>::max()
             ? std::numeric_limits<std::uint32_t>::max()
             : static_cast<std::uint32_t>(value);
}

[[nodiscard]] constexpr std::uint32_t mul_q30(std::uint32_t left,
                                               std::uint32_t right) noexcept {
  const std::uint64_t product = static_cast<std::uint64_t>(left) * right;
  const std::uint64_t rounded = product + kQ30OneV1 / 2U;
  return static_cast<std::uint32_t>(rounded / kQ30OneV1);
}

[[nodiscard]] constexpr std::uint32_t mul_q30_saturating(
    std::uint32_t left, std::uint32_t right) noexcept {
  const std::uint64_t product = static_cast<std::uint64_t>(left) * right;
  const std::uint64_t rounded = product + kQ30OneV1 / 2U;
  return saturating_u32(rounded / kQ30OneV1);
}

[[nodiscard]] constexpr std::uint32_t complement_q30(
    std::uint32_t value) noexcept {
  return value >= kQ30OneV1 ? 0U : kQ30OneV1 - value;
}

[[nodiscard]] constexpr std::uint32_t combine_probability_q30(
    std::uint32_t current, std::uint32_t next) noexcept {
  // 1 - (1-a)(1-b), with both inputs already bounded to [0, 1].
  const auto retained = mul_q30(complement_q30(current),
                                complement_q30(next));
  return complement_q30(retained);
}

void add_energy(std::uint32_t amount, std::size_t band,
                bool reflected, std::uint8_t band_count,
                SpectralArrivalV1 &arrival,
                std::array<std::uint64_t, kMaximumBandsV1> &aggregate) noexcept {
  if (band >= band_count) return;
  const std::size_t mapped = reflected
                                 ? static_cast<std::size_t>(band_count - 1U) - band
                                 : band;
  const std::uint64_t arrival_sum =
      static_cast<std::uint64_t>(arrival.band_energy_q30[mapped]) + amount;
  arrival.band_energy_q30[mapped] = saturating_u32(arrival_sum);
  const std::uint64_t aggregate_sum = aggregate[mapped] + amount;
  aggregate[mapped] =
      std::min<std::uint64_t>(aggregate_sum, kMaximumAggregateEnergyQ30);
}

[[nodiscard]] std::uint32_t reciprocal_q30(std::uint64_t denominator_q30) noexcept {
  if (denominator_q30 == 0) return 0;
  const std::uint64_t numerator = UINT64_C(1) << 60U;
  return static_cast<std::uint32_t>(std::min<std::uint64_t>(
      kQ30OneV1, numerator / denominator_q30));
}

[[nodiscard]] std::uint32_t dimensional_spread_q30(
    std::uint32_t distance_q16, std::uint8_t dimension) noexcept {
  // A radial field in D dimensions receives D-1 transverse spreading factors.
  // This is intentionally not a copied 3D inverse-square constant: the
  // exponent is derived from the admitted operational dimension and remains
  // bounded for every D4-D12 path.
  const std::uint64_t radius_q30 =
      static_cast<std::uint64_t>(distance_q16) << 14U;
  const std::uint64_t denominator = radius_q30 + kQ30OneV1;
  const std::uint32_t inverse = reciprocal_q30(denominator);
  std::uint32_t result = inverse;
  for (std::uint8_t factor = 1U; factor < dimension - 1U; ++factor) {
    result = mul_q30(result, inverse);
  }
  return result;
}

[[nodiscard]] constexpr std::uint32_t projection_weight_q30(
    std::uint8_t dimension, std::uint16_t visible_axis_mask) noexcept {
  const std::uint16_t hidden_mask =
      static_cast<std::uint16_t>(axis_mask(dimension) & ~visible_axis_mask);
  const auto hidden_count = static_cast<std::uint32_t>(
      std::popcount(static_cast<std::uint32_t>(hidden_mask)));
  // Each undisclosed axis contributes a half-strength projection ambiguity.
  // This gives a deterministic, nonzero observer signal without fabricating
  // the hidden coordinates.
  const std::uint64_t denominator = 2U + hidden_count;
  return static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(2U) * kQ30OneV1) / denominator);
}

[[nodiscard]] bool bounded_velocity(std::int32_t value) noexcept {
  const auto signed_value = static_cast<std::int64_t>(value);
  return signed_value >= -static_cast<std::int64_t>(kMaximumVelocityQ30) &&
         signed_value <= static_cast<std::int64_t>(kMaximumVelocityQ30);
}

[[nodiscard]] bool zero_after_axis(
    const std::array<std::int32_t, kMaximumAxesV1> &values,
    std::uint8_t dimension) noexcept {
  for (std::size_t axis = dimension; axis < kMaximumAxesV1; ++axis) {
    if (values[axis] != 0) return false;
  }
  return true;
}

[[nodiscard]] bool valid_axis_mask(std::uint16_t value,
                                   std::uint8_t dimension) noexcept {
  return (value & static_cast<std::uint16_t>(~axis_mask(dimension))) == 0;
}

[[nodiscard]] bool zero_after_band(
    const std::array<std::uint32_t, kMaximumBandsV1> &values,
    std::uint8_t band_count) noexcept {
  for (std::size_t band = band_count; band < kMaximumBandsV1; ++band) {
    if (values[band] != 0) return false;
  }
  return true;
}

[[nodiscard]] ObservationStatusV1 poll(
    const ExecutionControlV1 &control, std::uint64_t &poll_count) noexcept {
  ++poll_count;
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed)) {
    return ObservationStatusV1::Cancelled;
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    return ObservationStatusV1::DeadlineExceeded;
  }
  return ObservationStatusV1::Ready;
}

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

void hash_u64(std::uint64_t &hash, std::uint64_t value) noexcept {
  for (std::uint8_t byte = 0; byte < 8U; ++byte) {
    hash_byte(hash, static_cast<std::uint8_t>(value >> (byte * 8U)));
  }
}

void hash_u32(std::uint64_t &hash, std::uint32_t value) noexcept {
  for (std::uint8_t byte = 0; byte < 4U; ++byte) {
    hash_byte(hash, static_cast<std::uint8_t>(value >> (byte * 8U)));
  }
}

void hash_i32(std::uint64_t &hash, std::int32_t value) noexcept {
  hash_u32(hash, static_cast<std::uint32_t>(value));
}

[[nodiscard]] bool validate_dimension(std::uint8_t dimension) noexcept {
  return dimension >= kMinimumDimensionV1 &&
         dimension <= kMaximumDimensionV1;
}

[[nodiscard]] ObservationStatusV1 validate_metric(
    const LawBindingV1 &law) noexcept {
  const auto &metric = law.metric;
  if (metric.metric_id == 0 || metric.metric_head == 0 ||
      metric.metric_digest == 0 || metric.dimension != law.dimension ||
      metric.active_axis_mask != law.active_axis_mask ||
      !valid_axis_mask(metric.active_axis_mask, law.dimension)) {
    return ObservationStatusV1::InvalidMetricReceipt;
  }
  for (std::size_t axis = 0; axis < kMaximumAxesV1; ++axis) {
    const auto coefficient = metric.diagonal_q32[axis];
    if (axis >= law.dimension) {
      if (coefficient != 0) return ObservationStatusV1::InvalidMetricReceipt;
      continue;
    }
    if (coefficient <= 0 ||
        static_cast<std::uint64_t>(coefficient) > kQ32One * 16U) {
      return ObservationStatusV1::InvalidMetricReceipt;
    }
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_proper_time(
    const LawBindingV1 &law) noexcept {
  const auto &time = law.proper_time;
  if (time.law_head != law.law_head || time.receipt_digest == 0 ||
      time.universe_tick != law.universe_tick || time.rate_denominator == 0) {
    return ObservationStatusV1::InvalidProperTimeReceipt;
  }
  const bool half = time.rate_numerator == 1U && time.rate_denominator == 2U;
  const bool one = time.rate_numerator == 1U && time.rate_denominator == 1U;
  const bool double_rate = time.rate_numerator == 2U &&
                           time.rate_denominator == 1U;
  if (!half && !one && !double_rate) {
    return ObservationStatusV1::InvalidProperTimeReceipt;
  }
  const std::uint64_t subticks_per_tick =
      half ? 1U : (one ? 2U : 4U);
  std::uint64_t expected = 0;
  if (!checked_mul_u64(law.universe_tick, subticks_per_tick, expected) ||
      expected != time.proper_subticks) {
    return ObservationStatusV1::InvalidProperTimeReceipt;
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_basis(
    const LawBindingV1 &law) noexcept {
  const auto &basis = law.spectral_basis;
  if (basis.basis_id == 0 || basis.generation == 0 ||
      basis.procedural_seed == 0 || basis.basis_digest == 0 ||
      basis.band_count == 0 || basis.band_count > kMaximumBandsV1 ||
      !valid_topology(basis.topology) ||
      basis.topology != law.mobius.topology) {
    return ObservationStatusV1::InvalidBasisReceipt;
  }
  std::uint32_t prior_center = 0;
  for (std::size_t band = 0; band < basis.band_count; ++band) {
    const auto &sample = basis.bands[band];
    if (sample.band_id == 0 || sample.support_width_q16 == 0 ||
        sample.normalization_q30 == 0 ||
        sample.normalization_q30 > kQ30OneV1 ||
        (band != 0 && sample.center_q16 <= prior_center)) {
      return ObservationStatusV1::InvalidBasisReceipt;
    }
    prior_center = sample.center_q16;
  }
  for (std::size_t band = basis.band_count; band < kMaximumBandsV1; ++band) {
    if (basis.bands[band].band_id != 0 || basis.bands[band].center_q16 != 0 ||
        basis.bands[band].support_width_q16 != 0 ||
        basis.bands[band].normalization_q30 != 0) {
      return ObservationStatusV1::InvalidBasisReceipt;
    }
  }
  const auto &mobius = law.mobius;
  if (mobius.binding_id == 0 || mobius.spectral_generation == 0 ||
      mobius.spatial_generation == 0 || mobius.spectral_basis_id != basis.basis_id ||
      mobius.spatial_basis_id == 0 || mobius.binding_digest == 0 ||
      !valid_topology(mobius.topology) || mobius.topology != basis.topology) {
    return ObservationStatusV1::InvalidMobiusBinding;
  }
  if (mobius.topology == TopologyV1::Planar) {
    if (mobius.half_twist_enabled ||
        mobius.spectral_orientation != OrientationV1::Normal ||
        mobius.spatial_orientation != OrientationV1::Normal) {
      return ObservationStatusV1::InvalidMobiusBinding;
    }
  } else if (!mobius.half_twist_enabled ||
             mobius.spectral_orientation != OrientationV1::Reflected ||
             mobius.spatial_orientation != OrientationV1::Reflected) {
    return ObservationStatusV1::InvalidMobiusBinding;
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_law(
    const LawBindingV1 &law) noexcept {
  if (law.contract_version != kObservationContractVersionV1 ||
      law.universe_id == 0 || law.world_id == 0 || law.reference_frame_id == 0 ||
      law.coordinate_head == 0 || law.law_head == 0 || law.causal_head == 0 ||
      law.material_head == 0 || law.field_head == 0 || law.portal_head == 0 ||
      law.topology_generation == 0 || !validate_dimension(law.dimension) ||
      law.active_axis_mask != axis_mask(law.dimension)) {
    return law.contract_version != kObservationContractVersionV1
               ? ObservationStatusV1::InvalidVersion
               : (validate_dimension(law.dimension)
                      ? ObservationStatusV1::InvalidAxisMask
                      : ObservationStatusV1::InvalidDimension);
  }
  if (const auto status = validate_metric(law);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_proper_time(law);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  return validate_basis(law);
}

[[nodiscard]] ObservationStatusV1 validate_emitters(
    const LawBindingV1 &law, std::span<const WaveEmitterReceiptV1> emitters) noexcept {
  if (emitters.size() > kMaximumEmittersV1) {
    return ObservationStatusV1::CapacityExceeded;
  }
  for (std::size_t index = 0; index < emitters.size(); ++index) {
    const auto &emitter = emitters[index];
    if (emitter.emitter_id == 0 ||
        (index != 0 && emitters[index - 1U].emitter_id >= emitter.emitter_id) ||
        emitter.law_head != law.law_head ||
        emitter.proper_time_receipt_digest != law.proper_time.receipt_digest ||
        emitter.metric_head != law.metric.metric_head ||
        emitter.coordinate_head != law.coordinate_head ||
        emitter.field_head != law.field_head || emitter.basis_id != law.spectral_basis.basis_id ||
        emitter.emission_tick > law.universe_tick ||
        !validate_dimension(emitter.dimension) || emitter.dimension != law.dimension ||
        !valid_mode(emitter.mode) || !zero_after_axis(emitter.position_q16, law.dimension) ||
        !zero_after_axis(emitter.velocity_q30, law.dimension) ||
        !zero_after_band(emitter.band_energy_q30, law.spectral_basis.band_count)) {
      return ObservationStatusV1::InvalidEmitterReceipt;
    }
    for (std::size_t axis = 0; axis < law.dimension; ++axis) {
      if (!bounded_velocity(emitter.velocity_q30[axis])) {
        return ObservationStatusV1::InvalidEmitterReceipt;
      }
    }
    for (std::size_t band = 0; band < law.spectral_basis.band_count; ++band) {
      if (emitter.band_energy_q30[band] > kQ30OneV1) {
        return ObservationStatusV1::InvalidEmitterReceipt;
      }
    }
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_observers(
    const LawBindingV1 &law, std::span<const WaveObserverReceiptV1> observers) noexcept {
  if (observers.size() > kMaximumObserversV1) {
    return ObservationStatusV1::CapacityExceeded;
  }
  for (std::size_t index = 0; index < observers.size(); ++index) {
    const auto &observer = observers[index];
    if (observer.observer_id == 0 ||
        (index != 0 && observers[index - 1U].observer_id >= observer.observer_id) ||
        observer.law_head != law.law_head ||
        observer.proper_time_receipt_digest != law.proper_time.receipt_digest ||
        observer.metric_head != law.metric.metric_head ||
        observer.coordinate_head != law.coordinate_head ||
        observer.field_head != law.field_head || observer.basis_id != law.spectral_basis.basis_id ||
        observer.observation_tick != law.universe_tick ||
        observer.dimension != law.dimension ||
        !valid_axis_mask(observer.visible_axis_mask, law.dimension) ||
        std::popcount(static_cast<std::uint32_t>(observer.visible_axis_mask)) != 3U ||
        !zero_after_axis(observer.position_q16, law.dimension) ||
        !zero_after_axis(observer.velocity_q30, law.dimension)) {
      return ObservationStatusV1::InvalidObserverReceipt;
    }
    std::uint16_t seen = 0;
    for (std::size_t visible = 0; visible < 3U; ++visible) {
      const auto axis = observer.visible_axis[visible];
      if (axis >= law.dimension ||
          (observer.visible_axis_mask & (UINT16_C(1) << axis)) == 0 ||
          (seen & (UINT16_C(1) << axis)) != 0 ||
          (observer.visible_sign[visible] != -1 &&
           observer.visible_sign[visible] != 1)) {
        return ObservationStatusV1::InvalidObserverReceipt;
      }
      seen |= static_cast<std::uint16_t>(UINT16_C(1) << axis);
    }
    for (std::size_t axis = 0; axis < law.dimension; ++axis) {
      if (!bounded_velocity(observer.velocity_q30[axis])) {
        return ObservationStatusV1::InvalidObserverReceipt;
      }
    }
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_materials(
    const LawBindingV1 &law, std::span<const WaveMaterialReceiptV1> materials) noexcept {
  if (materials.size() > kMaximumMaterialsV1) {
    return ObservationStatusV1::CapacityExceeded;
  }
  for (std::size_t index = 0; index < materials.size(); ++index) {
    const auto &material = materials[index];
    if (material.material_id == 0 ||
        (index != 0 && materials[index - 1U].material_id >= material.material_id) ||
        material.law_head != law.law_head ||
        material.proper_time_receipt_digest != law.proper_time.receipt_digest ||
        material.metric_head != law.metric.metric_head ||
        material.material_head != law.material_head ||
        material.field_head != law.field_head ||
        material.basis_id != law.spectral_basis.basis_id ||
        material.dimension != law.dimension || material.reserved != 0 ||
        (!material.supports_electromagnetic && !material.supports_acoustic) ||
        !zero_after_band(material.absorption_q16, law.spectral_basis.band_count) ||
        !zero_after_band(material.scattering_q16, law.spectral_basis.band_count)) {
      return ObservationStatusV1::InvalidMaterialReceipt;
    }
    if (material.supports_acoustic && material.medium_speed_q16 == 0) {
      return ObservationStatusV1::InvalidMaterialReceipt;
    }
    if (material.occlusion_q16 > kQ16OneV1) {
      return ObservationStatusV1::InvalidMaterialReceipt;
    }
    for (std::size_t band = 0; band < law.spectral_basis.band_count; ++band) {
      if (material.absorption_q16[band] > kQ16OneV1 ||
          material.scattering_q16[band] > kQ16OneV1) {
        return ObservationStatusV1::InvalidMaterialReceipt;
      }
    }
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_portals(
    const LawBindingV1 &law, std::span<const WavePortalReceiptV1> portals) noexcept {
  if (portals.size() > kMaximumPortalsV1) {
    return ObservationStatusV1::CapacityExceeded;
  }
  for (std::size_t index = 0; index < portals.size(); ++index) {
    const auto &portal = portals[index];
    if (portal.portal_id == 0 ||
        (index != 0 && portals[index - 1U].portal_id >= portal.portal_id) ||
        portal.law_head != law.law_head || portal.causal_head != law.causal_head ||
        portal.proper_time_receipt_digest != law.proper_time.receipt_digest ||
        portal.metric_head != law.metric.metric_head ||
        portal.field_head != law.field_head ||
        portal.portal_head != law.portal_head ||
        portal.source_universe_id != law.universe_id ||
        portal.source_world_id != law.world_id ||
        portal.destination_universe_id == 0 || portal.destination_world_id == 0 ||
        portal.dimension != law.dimension || !valid_orientation(portal.spatial_orientation) ||
        portal.causal_delay_ticks > kMaximumTravelTicksV1 ||
        !zero_after_band(portal.transmission_q16, law.spectral_basis.band_count)) {
      return ObservationStatusV1::InvalidPortalReceipt;
    }
    if (law.spectral_basis.topology == TopologyV1::Planar &&
        (portal.half_twist_enabled ||
         portal.spatial_orientation != OrientationV1::Normal)) {
      return ObservationStatusV1::InvalidPortalReceipt;
    }
    if (portal.half_twist_enabled &&
        portal.spatial_orientation != OrientationV1::Reflected) {
      return ObservationStatusV1::InvalidPortalReceipt;
    }
    for (std::size_t band = 0; band < law.spectral_basis.band_count; ++band) {
      if (portal.transmission_q16[band] > kQ16OneV1) {
        return ObservationStatusV1::InvalidPortalReceipt;
      }
    }
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_paths(
    const LawBindingV1 &law, const ObservationInputV1 &input) noexcept {
  if (input.paths.size() > kMaximumPathsV1) {
    return ObservationStatusV1::CapacityExceeded;
  }
  for (std::size_t index = 0; index < input.paths.size(); ++index) {
    const auto &path = input.paths[index];
    if (path.path_id == 0 ||
        (index != 0 && input.paths[index - 1U].path_id >= path.path_id) ||
        path.law_head != law.law_head ||
        path.proper_time_receipt_digest != law.proper_time.receipt_digest ||
        path.causal_head != law.causal_head ||
        path.metric_head != law.metric.metric_head ||
        path.emitter_index >= input.emitters.size() ||
        path.observer_index >= input.observers.size() ||
        path.emitter_id != input.emitters[path.emitter_index].emitter_id ||
        path.observer_id != input.observers[path.observer_index].observer_id ||
        path.emission_tick != input.emitters[path.emitter_index].emission_tick ||
        path.dimension != law.dimension ||
        path.mode != input.emitters[path.emitter_index].mode ||
        !valid_mode(path.mode) ||
        path.transport_axis >= law.dimension || path.distance_q16 == 0 ||
        path.distance_q16 > kMaximumDistanceQ16V1 ||
        path.travel_ticks > kMaximumTravelTicksV1 ||
        path.causal_delay_ticks > kMaximumTravelTicksV1 ||
        path.interaction_count > kMaximumInteractionsPerPathV1) {
      return ObservationStatusV1::InvalidPathReceipt;
    }
    for (std::size_t interaction = path.interaction_count;
         interaction < kMaximumInteractionsPerPathV1; ++interaction) {
      const auto &unused = path.interactions[interaction];
      if (unused.kind != InteractionKindV1::Material || unused.index != 0 ||
          unused.reserved != 0) {
        return ObservationStatusV1::InvalidPathReceipt;
      }
    }
    for (std::size_t interaction = 0; interaction < path.interaction_count;
         ++interaction) {
      const auto &reference = path.interactions[interaction];
      if (!valid_interaction(reference.kind) || reference.reserved != 0 ||
          (reference.kind == InteractionKindV1::Material &&
           reference.index >= input.materials.size()) ||
          (reference.kind == InteractionKindV1::Portal &&
           reference.index >= input.portals.size())) {
        return ObservationStatusV1::UnknownReference;
      }
    }
    std::uint64_t arrival_tick = path.emission_tick;
    if (!checked_add_u64(arrival_tick, path.travel_ticks, arrival_tick) ||
        !checked_add_u64(arrival_tick, path.causal_delay_ticks, arrival_tick)) {
      return ObservationStatusV1::Overflow;
    }
    for (std::size_t interaction = 0; interaction < path.interaction_count;
         ++interaction) {
      const auto &reference = path.interactions[interaction];
      if (reference.kind == InteractionKindV1::Portal &&
          !checked_add_u64(arrival_tick,
                          input.portals[reference.index].causal_delay_ticks,
                          arrival_tick)) {
        return ObservationStatusV1::Overflow;
      }
    }
    if (arrival_tick > law.universe_tick) {
      return ObservationStatusV1::CausalViolation;
    }
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] ObservationStatusV1 validate_cues(
    const ObservationInputV1 &input) noexcept {
  if (input.semantic_cues.size() > kMaximumSemanticCuesV1) {
    return ObservationStatusV1::CapacityExceeded;
  }
  for (std::size_t index = 0; index < input.semantic_cues.size(); ++index) {
    const auto &cue = input.semantic_cues[index];
    if (cue.cue_id == 0 || cue.path_id == 0 ||
        (index != 0 && input.semantic_cues[index - 1U].cue_id >= cue.cue_id) ||
        cue.reserved[0] != 0 || cue.reserved[1] != 0 || cue.reserved[2] != 0 ||
        cue.reserved[3] != 0 || cue.reserved[4] != 0 || cue.reserved[5] != 0 ||
        cue.reserved[6] != 0) {
      return ObservationStatusV1::InvalidSemanticCue;
    }
    bool known_path = false;
    for (const auto &path : input.paths) {
      if (path.path_id == cue.path_id) {
        known_path = true;
        break;
      }
    }
    if (!known_path) return ObservationStatusV1::UnknownReference;
    if (cue.accessibility_critical &&
        (cue.caption_id == 0 || cue.visual_cue_id == 0 ||
         cue.audio_cue_id == 0 || cue.haptic_cue_id == 0 || cue.pattern_id == 0)) {
      return ObservationStatusV1::InvalidSemanticCue;
    }
  }
  for (const auto &emitter : input.emitters) {
    if (emitter.semantic_cue_id == 0) continue;
    bool known_cue = false;
    for (const auto &cue : input.semantic_cues) {
      if (cue.cue_id == emitter.semantic_cue_id) {
        known_cue = true;
        break;
      }
    }
    if (!known_cue) return ObservationStatusV1::UnknownReference;
  }
  return ObservationStatusV1::Ready;
}

[[nodiscard]] std::uint32_t doppler_ratio_q30(
    const WaveEmitterReceiptV1 &emitter, const WaveObserverReceiptV1 &observer,
    std::uint8_t transport_axis, ObservationStatusV1 &status) noexcept {
  const std::int64_t difference =
      static_cast<std::int64_t>(observer.velocity_q30[transport_axis]) -
      static_cast<std::int64_t>(emitter.velocity_q30[transport_axis]);
  if (difference < -static_cast<std::int64_t>(kMaximumVelocityQ30) ||
      difference > static_cast<std::int64_t>(kMaximumVelocityQ30)) {
    status = ObservationStatusV1::InvalidPathReceipt;
    return kQ30OneV1;
  }
  const std::int64_t numerator = static_cast<std::int64_t>(kQ30OneV1) - difference;
  const std::int64_t denominator = static_cast<std::int64_t>(kQ30OneV1) + difference;
  if (numerator <= 0 || denominator <= 0) {
    status = ObservationStatusV1::Overflow;
    return kQ30OneV1;
  }
  const std::uint64_t scaled_numerator =
      static_cast<std::uint64_t>(numerator) << 30U;
  const auto ratio = static_cast<std::uint64_t>(denominator);
  return saturating_u32((scaled_numerator + ratio / 2U) / ratio);
}

[[nodiscard]] constexpr std::uint32_t proper_time_scale_q30(
    const ProperTimeReceiptV1 &time) noexcept {
  if (time.rate_numerator == 1U && time.rate_denominator == 2U) {
    return kQ30OneV1 / 2U;
  }
  if (time.rate_numerator == 2U && time.rate_denominator == 1U) {
    return kQ30OneV1 * 2U;
  }
  return kQ30OneV1;
}

void projected_direction(const WaveEmitterReceiptV1 &emitter,
                         const WaveObserverReceiptV1 &observer,
                         bool reflected, SpectralArrivalV1 &arrival) noexcept {
  for (std::size_t visible = 0; visible < 3U; ++visible) {
    const std::size_t axis = observer.visible_axis[visible];
    const std::int64_t delta =
        static_cast<std::int64_t>(observer.position_q16[axis]) -
        static_cast<std::int64_t>(emitter.position_q16[axis]);
    std::int32_t direction = delta < 0 ? -static_cast<std::int32_t>(kQ30OneV1)
                                       : (delta > 0 ? static_cast<std::int32_t>(kQ30OneV1)
                                                    : 0);
    direction = observer.visible_sign[visible] < 0 ? -direction : direction;
    if (reflected && visible == 1U) direction = -direction;
    arrival.projected_direction_q30[visible] = direction;
  }
}

[[nodiscard]] std::size_t lower_band_for_shift(
    const SpectralBasisReceiptV1 &basis, std::uint32_t shifted_center_q16,
    std::size_t &cursor) noexcept {
  while (cursor + 1U < basis.band_count &&
         basis.bands[cursor + 1U].center_q16 <= shifted_center_q16) {
    ++cursor;
  }
  return cursor;
}

void emit_interpolated(std::uint32_t amount, std::uint32_t fraction_q30,
                       std::size_t lower, const SpectralBasisReceiptV1 &basis,
                       bool reflected, SpectralArrivalV1 &arrival,
                       std::array<std::uint64_t, kMaximumBandsV1> &aggregate) noexcept {
  const std::uint32_t lower_amount =
      mul_q30(amount, complement_q30(fraction_q30));
  const std::uint32_t upper_amount = mul_q30(amount, fraction_q30);
  add_energy(lower_amount, lower, reflected, basis.band_count, arrival,
             aggregate);
  if (upper_amount != 0 && lower + 1U < basis.band_count) {
    add_energy(upper_amount, lower + 1U, reflected, basis.band_count, arrival,
               aggregate);
  } else if (upper_amount != 0) {
    add_energy(upper_amount, lower, reflected, basis.band_count, arrival,
               aggregate);
  }
}

void map_band_energy(std::uint32_t amount, std::uint32_t source_center_q16,
                     std::uint32_t ratio_q30, std::size_t &cursor,
                     const SpectralBasisReceiptV1 &basis, bool reflected,
                     SpectralArrivalV1 &arrival,
                     std::array<std::uint64_t, kMaximumBandsV1> &aggregate) noexcept {
  const std::uint64_t shifted_value =
      static_cast<std::uint64_t>(source_center_q16) * ratio_q30;
  const auto shifted_rounded =
      (shifted_value + kQ30OneV1 / 2U) / kQ30OneV1;
  const auto shifted_center = shifted_rounded >
                                      std::numeric_limits<std::uint32_t>::max()
                                  ? std::numeric_limits<std::uint32_t>::max()
                                  : static_cast<std::uint32_t>(shifted_rounded);
  const std::size_t lower =
      lower_band_for_shift(basis, shifted_center, cursor);
  if (lower + 1U >= basis.band_count ||
      shifted_center >= basis.bands[basis.band_count - 1U].center_q16) {
    emit_interpolated(amount, 0U, basis.band_count - 1U, basis, reflected,
                      arrival, aggregate);
    return;
  }
  if (shifted_center <= basis.bands[0].center_q16) {
    emit_interpolated(amount, 0U, 0U, basis, reflected, arrival, aggregate);
    return;
  }
  const std::uint32_t left = basis.bands[lower].center_q16;
  const std::uint32_t right = basis.bands[lower + 1U].center_q16;
  const std::uint32_t span = right - left;
  const std::uint32_t offset = shifted_center - left;
  const auto fraction = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(offset) * kQ30OneV1) / span);
  emit_interpolated(amount, std::min(fraction, kQ30OneV1), lower, basis,
                    reflected, arrival, aggregate);
}

[[nodiscard]] std::uint64_t output_digest(
    const LawBindingV1 &law, const ObservationOutputV1 &output) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u64(hash, law.universe_id);
  hash_u64(hash, law.world_id);
  hash_u64(hash, law.law_head);
  hash_u64(hash, law.metric.metric_head);
  hash_u64(hash, law.proper_time.receipt_digest);
  hash_u64(hash, law.spectral_basis.basis_digest);
  hash_u64(hash, law.mobius.binding_digest);
  hash_byte(hash, output.band_count);
  hash_u32(hash, output.arrival_count);
  hash_u32(hash, output.semantic_cue_count);
  for (std::size_t index = 0; index < output.arrival_count; ++index) {
    const auto &arrival = output.arrivals[index];
    hash_u64(hash, arrival.path_id);
    hash_u64(hash, arrival.emitter_id);
    hash_u64(hash, arrival.observer_id);
    hash_u64(hash, arrival.arrival_tick);
    hash_u32(hash, arrival.frequency_ratio_q30);
    hash_u32(hash, arrival.attenuation_q30);
    hash_u32(hash, arrival.scattering_q30);
    hash_u32(hash, arrival.occlusion_q30);
    hash_u32(hash, arrival.projection_weight_q30);
    hash_u32(hash, arrival.hidden_axis_mask);
    hash_byte(hash, static_cast<std::uint8_t>(arrival.spatial_orientation));
    hash_byte(hash, static_cast<std::uint8_t>(arrival.spectral_orientation));
    for (const auto direction : arrival.projected_direction_q30) {
      hash_i32(hash, direction);
    }
    for (std::size_t band = 0; band < output.band_count; ++band) {
      hash_u32(hash, arrival.band_energy_q30[band]);
    }
  }
  for (std::size_t index = 0; index < output.semantic_cue_count; ++index) {
    const auto &cue = output.semantic_cues[index];
    hash_u64(hash, cue.cue_id);
    hash_u64(hash, cue.path_id);
    hash_u64(hash, cue.caption_id);
    hash_u64(hash, cue.visual_cue_id);
    hash_u64(hash, cue.audio_cue_id);
    hash_u64(hash, cue.haptic_cue_id);
    hash_u64(hash, cue.pattern_id);
    hash_byte(hash, cue.accessibility_critical ? 1U : 0U);
  }
  for (std::size_t band = 0; band < output.band_count; ++band) {
    hash_u64(hash, output.aggregate_band_energy_q30[band]);
  }
  return hash;
}

} // namespace

ObservationStatusV1 observe_v1(const ObservationInputV1 &input,
                               const ExecutionControlV1 &control,
                               ObservationOutputV1 &output) noexcept {
  std::uint64_t poll_count = 0;
  if (const auto status = poll(control, poll_count);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_law(input.law);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_emitters(input.law, input.emitters);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_observers(input.law, input.observers);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_materials(input.law, input.materials);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_portals(input.law, input.portals);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_paths(input.law, input);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  if (const auto status = validate_cues(input);
      status != ObservationStatusV1::Ready) {
    return status;
  }

  ObservationOutputV1 candidate{};
  candidate.band_count = input.law.spectral_basis.band_count;
  candidate.semantic_cue_count =
      static_cast<std::uint32_t>(input.semantic_cues.size());
  for (std::size_t index = 0; index < input.semantic_cues.size(); ++index) {
    const auto &source = input.semantic_cues[index];
    auto &destination = candidate.semantic_cues[index];
    destination.cue_id = source.cue_id;
    destination.path_id = source.path_id;
    destination.caption_id = source.caption_id;
    destination.visual_cue_id = source.visual_cue_id;
    destination.audio_cue_id = source.audio_cue_id;
    destination.haptic_cue_id = source.haptic_cue_id;
    destination.pattern_id = source.pattern_id;
    destination.accessibility_critical = source.accessibility_critical;
  }

  for (std::size_t path_index = 0; path_index < input.paths.size();
       ++path_index) {
    if (const auto status = poll(control, poll_count);
        status != ObservationStatusV1::Ready) {
      return status;
    }
    const auto &path = input.paths[path_index];
    const auto &emitter = input.emitters[path.emitter_index];
    const auto &observer = input.observers[path.observer_index];
    auto &arrival = candidate.arrivals[candidate.arrival_count];
    arrival.path_id = path.path_id;
    arrival.emitter_id = emitter.emitter_id;
    arrival.observer_id = observer.observer_id;
    arrival.arrival_tick = path.emission_tick;
    if (!checked_add_u64(arrival.arrival_tick, path.travel_ticks,
                         arrival.arrival_tick) ||
        !checked_add_u64(arrival.arrival_tick, path.causal_delay_ticks,
                         arrival.arrival_tick)) {
      return ObservationStatusV1::Overflow;
    }

    std::array<std::uint32_t, kMaximumBandsV1> transmission{};
    std::array<std::uint32_t, kMaximumBandsV1> scattering{};
    transmission.fill(kQ30OneV1);
    scattering.fill(0U);
    std::uint32_t occlusion_q30 = 0U;
    bool acoustic_medium = false;
    bool spectral_reflected =
        input.law.mobius.spectral_orientation == OrientationV1::Reflected;
    bool spatial_reflected =
        input.law.mobius.spatial_orientation == OrientationV1::Reflected;
    std::uint32_t scattering_summary = 0U;

    for (std::size_t interaction_index = 0;
         interaction_index < path.interaction_count; ++interaction_index) {
      const auto &reference = path.interactions[interaction_index];
      if (reference.kind == InteractionKindV1::Material) {
        const auto &material = input.materials[reference.index];
        if (path.mode == WaveModeV1::AcousticMedium &&
            material.supports_acoustic) {
          acoustic_medium = true;
        }
        if (path.mode == WaveModeV1::AcousticMedium &&
            !material.supports_acoustic) {
          return ObservationStatusV1::AcousticVacuum;
        }
        if (path.mode == WaveModeV1::ElectromagneticLike &&
            !material.supports_electromagnetic) {
          return ObservationStatusV1::InvalidMaterialReceipt;
        }
        const auto material_occlusion = q16_to_q30(material.occlusion_q16);
        occlusion_q30 = combine_probability_q30(occlusion_q30,
                                                material_occlusion);
        for (std::size_t band = 0; band < candidate.band_count; ++band) {
          const auto absorption = q16_to_q30(material.absorption_q16[band]);
          const auto material_scatter =
              q16_to_q30(material.scattering_q16[band]);
          transmission[band] =
              mul_q30(transmission[band], complement_q30(absorption));
          scattering[band] =
              combine_probability_q30(scattering[band], material_scatter);
          scattering_summary =
              std::max(scattering_summary, scattering[band]);
          if ((band & 7U) == 0U) {
            if (const auto status = poll(control, poll_count);
                status != ObservationStatusV1::Ready) {
              return status;
            }
          }
        }
      } else {
        const auto &portal = input.portals[reference.index];
        if (!checked_add_u64(arrival.arrival_tick,
                             portal.causal_delay_ticks,
                             arrival.arrival_tick)) {
          return ObservationStatusV1::Overflow;
        }
        if (portal.half_twist_enabled) {
          spectral_reflected = !spectral_reflected;
        }
        if (portal.spatial_orientation == OrientationV1::Reflected) {
          spatial_reflected = !spatial_reflected;
        }
        for (std::size_t band = 0; band < candidate.band_count; ++band) {
          transmission[band] =
              mul_q30(transmission[band],
                      q16_to_q30(portal.transmission_q16[band]));
          if ((band & 7U) == 0U) {
            if (const auto status = poll(control, poll_count);
                status != ObservationStatusV1::Ready) {
              return status;
            }
          }
        }
      }
    }
    if (path.mode == WaveModeV1::AcousticMedium && !acoustic_medium) {
      return ObservationStatusV1::AcousticVacuum;
    }
    if (path.mode == WaveModeV1::NamedInstrumentConversion &&
        input.law.field_head == 0) {
      return ObservationStatusV1::InvalidPathReceipt;
    }
    if (arrival.arrival_tick > input.law.universe_tick) {
      return ObservationStatusV1::CausalViolation;
    }

    ObservationStatusV1 ratio_status = ObservationStatusV1::Ready;
    const auto doppler = doppler_ratio_q30(emitter, observer,
                                           path.transport_axis, ratio_status);
    if (ratio_status != ObservationStatusV1::Ready) return ratio_status;
    // The observer's proper-time clock is part of the active law.  It scales
    // the measured frequency after the bounded relative-motion ratio rather
    // than being treated as a presentation preference.
    const auto ratio = mul_q30_saturating(
        doppler, proper_time_scale_q30(input.law.proper_time));
    const auto spread = dimensional_spread_q30(path.distance_q16,
                                                input.law.dimension);
    const auto projection = projection_weight_q30(
        input.law.dimension, observer.visible_axis_mask);
    const auto occlusion_factor = complement_q30(occlusion_q30);
    const auto scalar_attenuation =
        mul_q30(mul_q30(spread, occlusion_factor), projection);
    arrival.frequency_ratio_q30 = ratio;
    arrival.attenuation_q30 = mul_q30(spread, occlusion_factor);
    arrival.scattering_q30 = scattering_summary;
    arrival.occlusion_q30 = occlusion_q30;
    arrival.projection_weight_q30 = projection;
    arrival.hidden_axis_mask = static_cast<std::uint16_t>(
        input.law.active_axis_mask & ~observer.visible_axis_mask);
    arrival.spatial_orientation = spatial_reflected
                                     ? OrientationV1::Reflected
                                     : OrientationV1::Normal;
    arrival.spectral_orientation = spectral_reflected
                                     ? OrientationV1::Reflected
                                     : OrientationV1::Normal;
    projected_direction(emitter, observer, spatial_reflected, arrival);

    std::size_t band_cursor = 0;
    for (std::size_t band = 0; band < candidate.band_count; ++band) {
      if ((band & 7U) == 0U) {
        if (const auto status = poll(control, poll_count);
            status != ObservationStatusV1::Ready) {
          return status;
        }
      }
      const auto emitted = emitter.band_energy_q30[band];
      const auto path_energy = mul_q30(
          emitted, mul_q30(transmission[band], scalar_attenuation));
      const auto direct =
          mul_q30(path_energy, complement_q30(scattering[band]));
      const auto scattered = mul_q30(path_energy, scattering[band]);
      map_band_energy(direct, input.law.spectral_basis.bands[band].center_q16,
                      ratio, band_cursor, input.law.spectral_basis,
                      spectral_reflected, arrival,
                      candidate.aggregate_band_energy_q30);
      if (scattered != 0U) {
        const auto split = scattered / 2U;
        map_band_energy(split,
                        input.law.spectral_basis.bands[band].center_q16, ratio,
                        band_cursor, input.law.spectral_basis,
                        spectral_reflected, arrival,
                        candidate.aggregate_band_energy_q30);
        map_band_energy(scattered - split,
                        input.law.spectral_basis.bands[band].center_q16, ratio,
                        band_cursor, input.law.spectral_basis,
                        spectral_reflected, arrival,
                        candidate.aggregate_band_energy_q30);
      }
    }
    ++candidate.arrival_count;
  }

  candidate.receipt.law_head = input.law.law_head;
  candidate.receipt.metric_head = input.law.metric.metric_head;
  candidate.receipt.causal_head = input.law.causal_head;
  candidate.receipt.proper_time_receipt_digest =
      input.law.proper_time.receipt_digest;
  candidate.receipt.spectral_basis_digest =
      input.law.spectral_basis.basis_digest;
  candidate.receipt.mobius_binding_digest = input.law.mobius.binding_digest;
  std::uint64_t work_units = 0;
  for (const auto &path : input.paths) {
    const auto per_path = static_cast<std::uint64_t>(candidate.band_count) *
                          (static_cast<std::uint64_t>(path.interaction_count) +
                           1U);
    if (!checked_add_u64(work_units, per_path, work_units)) {
      return ObservationStatusV1::Overflow;
    }
  }
  candidate.receipt.work_units = work_units;
  candidate.receipt.cancellation_polls = poll_count;
  candidate.receipt.path_count = static_cast<std::uint32_t>(input.paths.size());
  candidate.receipt.arrival_count = candidate.arrival_count;
  candidate.receipt.semantic_cue_count = candidate.semantic_cue_count;
  candidate.receipt.dimension = input.law.dimension;
  candidate.receipt.topology = input.law.spectral_basis.topology;
  candidate.receipt.spectral_orientation =
      input.law.mobius.spectral_orientation;
  candidate.receipt.spatial_orientation = input.law.mobius.spatial_orientation;
  candidate.receipt.observation_digest = output_digest(input.law, candidate);

  if (const auto status = poll(control, poll_count);
      status != ObservationStatusV1::Ready) {
    return status;
  }
  candidate.receipt.cancellation_polls = poll_count;
  candidate.receipt.observation_digest = output_digest(input.law, candidate);
  output = candidate;
  return ObservationStatusV1::Ready;
}

const char *status_name_v1(ObservationStatusV1 status) noexcept {
  switch (status) {
  case ObservationStatusV1::Ready:
    return "ready";
  case ObservationStatusV1::InvalidVersion:
    return "invalid_version";
  case ObservationStatusV1::InvalidIdentity:
    return "invalid_identity";
  case ObservationStatusV1::InvalidDimension:
    return "invalid_dimension";
  case ObservationStatusV1::InvalidAxisMask:
    return "invalid_axis_mask";
  case ObservationStatusV1::InvalidMetricReceipt:
    return "invalid_metric_receipt";
  case ObservationStatusV1::InvalidProperTimeReceipt:
    return "invalid_proper_time_receipt";
  case ObservationStatusV1::InvalidBasisReceipt:
    return "invalid_basis_receipt";
  case ObservationStatusV1::InvalidMobiusBinding:
    return "invalid_mobius_binding";
  case ObservationStatusV1::InvalidEmitterReceipt:
    return "invalid_emitter_receipt";
  case ObservationStatusV1::InvalidObserverReceipt:
    return "invalid_observer_receipt";
  case ObservationStatusV1::InvalidMaterialReceipt:
    return "invalid_material_receipt";
  case ObservationStatusV1::InvalidPortalReceipt:
    return "invalid_portal_receipt";
  case ObservationStatusV1::InvalidPathReceipt:
    return "invalid_path_receipt";
  case ObservationStatusV1::InvalidSemanticCue:
    return "invalid_semantic_cue";
  case ObservationStatusV1::UnknownReference:
    return "unknown_reference";
  case ObservationStatusV1::CausalViolation:
    return "causal_violation";
  case ObservationStatusV1::AcousticVacuum:
    return "acoustic_vacuum";
  case ObservationStatusV1::Overflow:
    return "overflow";
  case ObservationStatusV1::CapacityExceeded:
    return "capacity_exceeded";
  case ObservationStatusV1::InvalidBuffer:
    return "invalid_buffer";
  case ObservationStatusV1::Cancelled:
    return "cancelled";
  case ObservationStatusV1::DeadlineExceeded:
    return "deadline_exceeded";
  }
  return "unknown";
}

} // namespace latticewake::observation::spectral::v1
