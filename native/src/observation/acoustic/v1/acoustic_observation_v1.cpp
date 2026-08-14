#include "observation/acoustic/v1/acoustic_observation_v1.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <type_traits>

namespace latticewake::observation::acoustic::v1 {
namespace {

using codec::mobius::AudioTimeFrequencyMetadataV1;
using codec::mobius::OrientationV1;
using codec::mobius::TopologyV1;

constexpr std::uint64_t kDefaultWorkBudgetV1 = 65'536U;
constexpr std::uint64_t kFnvOffsetV1 = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrimeV1 = UINT64_C(1099511628211);
constexpr std::uint64_t kMaxGainQ16V1 = UINT64_C(4) * kQ16OneV1;
__extension__ using WideUIntV1 = unsigned __int128;

[[nodiscard]] constexpr std::uint16_t dimension_mask(
    std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

[[nodiscard]] constexpr bool valid_dimension(std::uint8_t dimension) noexcept {
  return dimension >= kMinimumOperationalDimensionV1 &&
         dimension <= kMaximumOperationalDimensionV1;
}

[[nodiscard]] constexpr bool valid_medium(AcousticMediumKindV1 medium) noexcept {
  return medium >= AcousticMediumKindV1::Vacuum &&
         medium <= AcousticMediumKindV1::NamedField;
}

[[nodiscard]] constexpr bool valid_mode(
    AcousticPropagationModeV1 mode) noexcept {
  return mode >= AcousticPropagationModeV1::Pressure &&
         mode <= AcousticPropagationModeV1::FieldConversion;
}

[[nodiscard]] constexpr bool valid_spreading_law(
    AcousticSpreadingLawV1 law) noexcept {
  return law >= AcousticSpreadingLawV1::DeclaredLinearMetric &&
         law <= AcousticSpreadingLawV1::DeclaredModeConstrained;
}

[[nodiscard]] constexpr bool valid_boundary_kind(
    AcousticBoundaryKindV1 kind) noexcept {
  return kind >= AcousticBoundaryKindV1::MaterialInterface &&
         kind <= AcousticBoundaryKindV1::ObservationOccluder;
}

[[nodiscard]] constexpr bool valid_orientation(OrientationV1 orientation) noexcept {
  return orientation == OrientationV1::Normal ||
         orientation == OrientationV1::Reflected;
}

[[nodiscard]] constexpr std::uint32_t clamp_q16(std::uint64_t value) noexcept {
  return static_cast<std::uint32_t>(
      std::min<std::uint64_t>(value, kQ16OneV1));
}

[[nodiscard]] constexpr std::uint32_t mul_q16(std::uint32_t left,
                                               std::uint32_t right) noexcept {
  return clamp_q16((static_cast<std::uint64_t>(left) * right +
                    (kQ16OneV1 / 2U)) /
                   kQ16OneV1);
}

[[nodiscard]] constexpr std::uint32_t mul_q16_wide(std::uint32_t left,
                                                    std::uint32_t right) noexcept {
  const std::uint64_t value =
      (static_cast<std::uint64_t>(left) * right + (kQ16OneV1 / 2U)) /
      kQ16OneV1;
  return static_cast<std::uint32_t>(
      std::min<std::uint64_t>(value, std::numeric_limits<std::uint32_t>::max()));
}

[[nodiscard]] constexpr std::uint32_t div_q16(std::uint64_t numerator,
                                               std::uint64_t denominator) noexcept {
  if (denominator == 0U) return 0U;
  return static_cast<std::uint32_t>(std::min<std::uint64_t>(
      (numerator * kQ16OneV1 + denominator / 2U) / denominator,
      std::numeric_limits<std::uint32_t>::max()));
}

[[nodiscard]] constexpr std::uint64_t saturating_add_u64(
    std::uint64_t left, std::uint64_t right, bool& overflow) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    overflow = true;
    return std::numeric_limits<std::uint64_t>::max();
  }
  return left + right;
}

[[nodiscard]] constexpr std::uint64_t integer_sqrt_u128(
    WideUIntV1 value) noexcept {
  if (value == 0U) return 0U;
  WideUIntV1 bit = static_cast<WideUIntV1>(1U) << 126U;
  while (bit > value) bit >>= 2U;
  WideUIntV1 result = 0U;
  while (bit != 0U) {
    if (value >= result + bit) {
      value -= result + bit;
      result = (result >> 1U) + bit;
    } else {
      result >>= 1U;
    }
    bit >>= 2U;
  }
  return result > std::numeric_limits<std::uint64_t>::max()
             ? std::numeric_limits<std::uint64_t>::max()
             : static_cast<std::uint64_t>(result);
}

[[nodiscard]] constexpr std::uint64_t gcd_u64(std::uint64_t left,
                                               std::uint64_t right) noexcept {
  while (right != 0U) {
    const auto remainder = left % right;
    left = right;
    right = remainder;
  }
  return left;
}

[[nodiscard]] constexpr bool valid_proper_rate(
    const physics::RationalRate& rate) noexcept {
  if (rate.numerator == 0U || rate.denominator == 0U) return false;
  const auto divisor = gcd_u64(rate.numerator, rate.denominator);
  const auto numerator = rate.numerator / divisor;
  const auto denominator = rate.denominator / divisor;
  return (numerator == 1U && denominator == 2U) ||
         (numerator == 1U && denominator == 1U) ||
         (numerator == 2U && denominator == 1U);
}

[[nodiscard]] constexpr std::uint32_t proper_scale_q16(
    const physics::RationalRate& rate) noexcept {
  return static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(rate.numerator) * kQ16OneV1 +
       rate.denominator / 2U) /
      rate.denominator);
}

[[nodiscard]] AcousticObservationStatusV1 poll_control(
    const AcousticObservationControlV1& control,
    std::uint64_t& cancellation_polls) noexcept {
  ++cancellation_polls;
  if (control.cancellation_requested != nullptr &&
      control.cancellation_requested->load(std::memory_order_relaxed)) {
    return AcousticObservationStatusV1::Cancelled;
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    return AcousticObservationStatusV1::DeadlineExceeded;
  }
  return AcousticObservationStatusV1::Ready;
}

[[nodiscard]] constexpr bool valid_q16(std::uint32_t value) noexcept {
  return value <= kQ16OneV1;
}

[[nodiscard]] constexpr bool valid_q15(std::int16_t value) noexcept {
  const auto widened = static_cast<std::int32_t>(value);
  return widened >= -kQ15OneV1 && widened <= kQ15OneV1;
}

[[nodiscard]] bool validate_law(const AcousticObservationRequestV1& request) noexcept {
  const auto& law = request.law;
  const auto& receipt = law.universe_law;
  const auto law_build = physics::make_universe_law(law.law_spec);
  if (law_build.status != physics::LawStatus::Valid || !law_build.law.has_value()) {
    return false;
  }
  const auto expected =
      physics::validate_universe_law(*law_build.law, law.application);
  return receipt == expected && receipt.status == physics::LawStatus::Valid &&
         receipt.law_id != 0U &&
         receipt.law_generation != 0U && receipt.law_head != 0U &&
         receipt.applicability_digest != 0U && receipt.receipt_digest != 0U &&
         law.universe_id != 0U && law.world_id != 0U &&
         law.reference_frame_id != 0U && law.topology_generation != 0U &&
         law.law_spec.universe_id == law.universe_id &&
         law.law_spec.world_id == law.world_id &&
         law.law_spec.reference_frame_id == law.reference_frame_id &&
         law.law_spec.topology_generation == law.topology_generation &&
         law.application.universe_id == law.universe_id &&
         law.application.world_id == law.world_id &&
         law.application.reference_frame_id == law.reference_frame_id &&
         law.application.topology_generation == law.topology_generation &&
         law.law_spec.proper_time_rate == law.proper_time_rate &&
         valid_proper_rate(law.proper_time_rate);
}

[[nodiscard]] AcousticObservationStatusV1 validate_metric(
    const AcousticMetricReceiptV1& metric, std::uint8_t dimension) noexcept {
  if (metric.status != AcousticObservationStatusV1::Ready ||
      metric.metric_id == 0U || metric.metric_head == 0U ||
      metric.metric_digest == 0U || metric.context_digest == 0U ||
      metric.dimension != dimension || !valid_spreading_law(metric.spreading_law) ||
      metric.spreading_exponent_q16 == 0U ||
      metric.spreading_exponent_q16 > UINT32_C(16) * kQ16OneV1) {
    return AcousticObservationStatusV1::InvalidMetricReceipt;
  }
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    if (metric.diagonal_q32[axis] <= 0) {
      return AcousticObservationStatusV1::InvalidMetricReceipt;
    }
  }
  for (std::size_t axis = dimension; axis < kMaximumAxesV1; ++axis) {
    if (metric.diagonal_q32[axis] != 0) {
      return AcousticObservationStatusV1::InvalidMetricReceipt;
    }
  }
  return AcousticObservationStatusV1::Ready;
}

[[nodiscard]] AcousticObservationStatusV1 validate_material(
    const AcousticMaterialReceiptV1& material) noexcept {
  if (material.status != AcousticObservationStatusV1::Ready ||
      material.material_id == 0U || material.law_head == 0U ||
      material.material_digest == 0U || !valid_medium(material.medium) ||
      material.propagation_speed_q16 == 0U ||
      material.admitted_mode_mask == 0U ||
      !valid_q16(material.base_transmission_q16) ||
      !valid_q16(material.base_reflection_q16) ||
      !valid_q16(material.base_reverb_q16)) {
    return AcousticObservationStatusV1::InvalidMaterialReceipt;
  }
  for (const auto coefficient : material.absorption_per_unit_q16) {
    if (!valid_q16(coefficient)) {
      return AcousticObservationStatusV1::InvalidMaterialReceipt;
    }
  }
  if (material.medium == AcousticMediumKindV1::Vacuum ||
      material.medium == AcousticMediumKindV1::NamedField) {
    // Vacuum is a lawful material identity but cannot advertise ordinary
    // pressure/surface/phonon transport. A named field must explicitly use
    // the field-conversion mode.
    if ((material.admitted_mode_mask & mode_bit(AcousticMediumModeV1::Pressure)) != 0U ||
        (material.admitted_mode_mask & mode_bit(AcousticMediumModeV1::Surface)) != 0U ||
        (material.admitted_mode_mask & mode_bit(AcousticMediumModeV1::Phonon)) != 0U) {
      return AcousticObservationStatusV1::InvalidMaterialReceipt;
    }
  }
  const std::uint64_t energy =
      static_cast<std::uint64_t>(material.base_transmission_q16) +
      material.base_reflection_q16;
  if (energy > kQ16OneV1) {
    return AcousticObservationStatusV1::InvalidMaterialReceipt;
  }
  return AcousticObservationStatusV1::Ready;
}

[[nodiscard]] AcousticObservationStatusV1 validate_boundary(
    const AcousticBoundaryReceiptV1& boundary,
    std::uint64_t topology_generation) noexcept {
  if (boundary.status != AcousticObservationStatusV1::Ready ||
      boundary.boundary_id == 0U || boundary.topology_generation == 0U ||
      boundary.topology_generation != topology_generation ||
      boundary.receipt_digest == 0U || !valid_boundary_kind(boundary.kind) ||
      !valid_orientation(boundary.orientation) ||
      !valid_q16(boundary.transmission_q16) ||
      !valid_q16(boundary.absorption_q16) ||
      !valid_q16(boundary.reflection_q16) || !valid_q16(boundary.reverb_q16) ||
      boundary.admits_acoustic_transport > 1U) {
    return AcousticObservationStatusV1::InvalidBoundaryReceipt;
  }
  const std::uint64_t energy =
      static_cast<std::uint64_t>(boundary.transmission_q16) +
      boundary.absorption_q16 + boundary.reflection_q16;
  if (energy > kQ16OneV1) {
    return AcousticObservationStatusV1::InvalidBoundaryReceipt;
  }
  return AcousticObservationStatusV1::Ready;
}

[[nodiscard]] AcousticObservationStatusV1 validate_causal(
    const AcousticCausalReceiptV1& causal,
    std::uint64_t topology_generation) noexcept {
  const auto& propagation = causal.propagation;
  if (causal.status != physics::CausalityStatus::Ready ||
      causal.topology_generation == 0U ||
      causal.topology_generation != topology_generation ||
      causal.receipt_digest == 0U || propagation.status != physics::CausalityStatus::Ready ||
      propagation.source_event_id == 0U || propagation.source_node_id == 0U ||
      propagation.source_tick == 0U || propagation.arrival_count == 0U ||
      propagation.arrival_count > physics::kMaximumCausalNodes) {
    return AcousticObservationStatusV1::InvalidCausalReceipt;
  }
  std::uint64_t prior_node = 0U;
  for (std::size_t index = 0; index < propagation.arrival_count; ++index) {
    const auto& arrival = propagation.arrivals[index];
    if (arrival.node_id == 0U || arrival.earliest_tick == physics::kUnreachedCausalTick ||
        (prior_node != 0U && arrival.node_id <= prior_node)) {
      return AcousticObservationStatusV1::InvalidCausalReceipt;
    }
    prior_node = arrival.node_id;
  }
  return AcousticObservationStatusV1::Ready;
}

[[nodiscard]] const AcousticMaterialReceiptV1* find_material(
    const AcousticObservationRequestV1& request, std::uint32_t material_id) noexcept {
  for (std::size_t index = 0; index < request.material_count; ++index) {
    if (request.materials[index].material_id == material_id) {
      return &request.materials[index];
    }
  }
  return nullptr;
}

[[nodiscard]] const AcousticBoundaryReceiptV1* find_boundary(
    const AcousticObservationRequestV1& request, std::uint64_t boundary_id) noexcept {
  for (std::size_t index = 0; index < request.boundary_count; ++index) {
    if (request.boundaries[index].boundary_id == boundary_id) {
      return &request.boundaries[index];
    }
  }
  return nullptr;
}

[[nodiscard]] const physics::CausalArrival* find_arrival(
    const AcousticCausalReceiptV1& causal, std::uint64_t node_id) noexcept {
  for (std::size_t index = 0; index < causal.propagation.arrival_count; ++index) {
    if (causal.propagation.arrivals[index].node_id == node_id) {
      return &causal.propagation.arrivals[index];
    }
  }
  return nullptr;
}

[[nodiscard]] AcousticObservationStatusV1 validate_path(
    const AcousticObservationRequestV1& request,
    const AcousticEmitterPathV1& path) noexcept {
  const std::uint16_t mask = dimension_mask(request.observer.dimension);
  if (path.path_id == 0U || path.emitter_id == 0U || path.event_id == 0U ||
      path.causal_event_id == 0U || path.semantic_identity == 0U ||
      path.caption_id == 0U || path.visual_cue_id == 0U ||
      path.haptic_pattern_id == 0U || path.priority == 0U ||
      (path.known_axis_mask & ~mask) != 0U || path.known_axis_mask == 0U ||
      (path.known_axis_mask & ~request.observer.disclosed_axis_mask) != 0U ||
      path.boundary_count > kMaximumBoundaryHopsV1 ||
      path.route_length_q16 == 0U || path.source_gain_q16 == 0U ||
      path.source_gain_q16 > kMaxGainQ16V1 ||
      !valid_q16(path.occlusion_q16) || !valid_q16(path.reverb_q16) ||
      !valid_mode(path.propagation_mode) || path.material_id == 0U ||
      path.arrival_node_id == 0U || path.band_count == 0U ||
      path.band_count > kMaximumBandsV1) {
    return AcousticObservationStatusV1::InvalidPath;
  }
  if (path.accessibility_critical &&
      (path.caption_id == 0U || path.visual_cue_id == 0U ||
       path.haptic_pattern_id == 0U)) {
    return AcousticObservationStatusV1::CriticalEquivalentMissing;
  }
  bool nonzero_tangent = false;
  for (std::size_t axis = 0; axis < kMaximumAxesV1; ++axis) {
    const bool active = axis < request.observer.dimension;
    const bool disclosed = (path.known_axis_mask & (UINT16_C(1) << axis)) != 0U;
    if ((!active || !disclosed) &&
        (path.source_position_q16[axis] != 0 ||
         path.source_velocity_q16[axis] != 0 || path.tangent_q15[axis] != 0)) {
      return AcousticObservationStatusV1::InvalidPath;
    }
    if (active && !valid_q15(path.tangent_q15[axis])) {
      return AcousticObservationStatusV1::InvalidPath;
    }
    nonzero_tangent = nonzero_tangent || path.tangent_q15[axis] != 0;
  }
  if (!nonzero_tangent) return AcousticObservationStatusV1::InvalidPath;

  const auto* material = find_material(request, path.material_id);
  if (material == nullptr) return AcousticObservationStatusV1::MissingMedium;
  const std::uint8_t required_mode =
      path.propagation_mode == AcousticPropagationModeV1::Pressure
          ? mode_bit(AcousticMediumModeV1::Pressure)
          : path.propagation_mode == AcousticPropagationModeV1::ElasticSurface
                ? mode_bit(AcousticMediumModeV1::Surface)
                : path.propagation_mode == AcousticPropagationModeV1::Phonon
                      ? mode_bit(AcousticMediumModeV1::Phonon)
                      : mode_bit(AcousticMediumModeV1::FieldConversion);
  if ((material->admitted_mode_mask & required_mode) == 0U) {
    return material->medium == AcousticMediumKindV1::Vacuum
               ? AcousticObservationStatusV1::VacuumSoundRejected
               : AcousticObservationStatusV1::UnsupportedPropagationMode;
  }
  if (path.propagation_mode == AcousticPropagationModeV1::FieldConversion &&
      (path.field_conversion_id == 0U || path.field_conversion_energy_q16 == 0U ||
       path.field_conversion_energy_q16 > kMaxGainQ16V1)) {
    return AcousticObservationStatusV1::UnsupportedPropagationMode;
  }
  if (path.propagation_mode != AcousticPropagationModeV1::FieldConversion &&
      material->medium == AcousticMediumKindV1::Vacuum) {
    return AcousticObservationStatusV1::VacuumSoundRejected;
  }
  std::uint64_t prior_boundary = 0U;
  for (std::size_t index = 0; index < path.boundary_count; ++index) {
    const auto id = path.boundary_ids[index];
    if (id == 0U || (prior_boundary != 0U && id <= prior_boundary) ||
        find_boundary(request, id) == nullptr) {
      return AcousticObservationStatusV1::InvalidBoundaryReceipt;
    }
    prior_boundary = id;
  }
  for (std::size_t index = path.boundary_count;
       index < kMaximumBoundaryHopsV1; ++index) {
    if (path.boundary_ids[index] != 0U) {
      return AcousticObservationStatusV1::InvalidPath;
    }
  }
  for (std::size_t band = 0; band < path.band_count; ++band) {
    const auto& sample = path.bands[band];
    if (sample.center_frequency_millihz == 0U || sample.amplitude_q16 == 0U ||
        sample.amplitude_q16 > kMaxGainQ16V1) {
      return AcousticObservationStatusV1::InvalidBand;
    }
    if (band != 0U &&
        path.bands[band - 1U].center_frequency_millihz >=
            sample.center_frequency_millihz) {
      return AcousticObservationStatusV1::InvalidOrder;
    }
  }
  for (std::size_t band = path.band_count; band < kMaximumBandsV1; ++band) {
    if (!(path.bands[band] == AcousticBandSampleV1{})) {
      return AcousticObservationStatusV1::InvalidBand;
    }
  }
  return AcousticObservationStatusV1::Ready;
}

[[nodiscard]] AcousticObservationStatusV1 validate_request(
    const AcousticObservationRequestV1& request,
    const AcousticObservationControlV1& control,
    std::uint64_t& work_units) noexcept {
  if (request.version != kAcousticObservationContractVersionV1 ||
      request.structure_size != sizeof(AcousticObservationRequestV1) ||
      request.source_generation == 0U || request.observation_tick == 0U ||
      request.source_state_digest == 0U ||
      !valid_dimension(request.observer.dimension)) {
    return AcousticObservationStatusV1::InvalidContract;
  }
  if (request.observer.observer_id == 0U || request.observer.universe_id == 0U ||
      request.observer.world_id == 0U || request.observer.reference_frame_id == 0U ||
      (request.observer.disclosed_axis_mask &
       ~dimension_mask(request.observer.dimension)) != 0U ||
      request.observer.disclosed_axis_mask == 0U) {
    return AcousticObservationStatusV1::InvalidObserver;
  }
  for (std::size_t axis = 0; axis < kMaximumAxesV1; ++axis) {
    const bool active = axis < request.observer.dimension;
    const bool disclosed =
        (request.observer.disclosed_axis_mask & (UINT16_C(1) << axis)) != 0U;
    if ((!active || !disclosed) &&
        (request.observer.position_q16[axis] != 0 ||
         request.observer.velocity_q16[axis] != 0)) {
      return AcousticObservationStatusV1::InvalidObserver;
    }
  }
  if (request.law.universe_id != request.observer.universe_id ||
      request.law.world_id != request.observer.world_id ||
      request.law.reference_frame_id != request.observer.reference_frame_id ||
      !validate_law(request)) {
    return AcousticObservationStatusV1::InvalidLawReceipt;
  }
  if (const auto status = validate_metric(request.metric, request.observer.dimension);
      status != AcousticObservationStatusV1::Ready) {
    return status;
  }
  if (validate_causal(request.causal, request.law.topology_generation) !=
      AcousticObservationStatusV1::Ready) {
    return AcousticObservationStatusV1::InvalidCausalReceipt;
  }
  std::uint64_t metadata_hash = 0U;
  if (codec::mobius::validate_audio_metadata(request.codec_metadata,
                                              metadata_hash) !=
      codec::mobius::ErrorV1::None ||
      (request.codec_metadata.hidden_axis_signature_mask &
       ~dimension_mask(request.observer.dimension)) != 0U) {
    return AcousticObservationStatusV1::InvalidMobiusMetadata;
  }
  if (request.material_count == 0U || request.material_count > kMaximumMaterialsV1 ||
      request.boundary_count > kMaximumBoundariesV1 ||
      request.path_count > kMaximumEmitterPathsV1) {
    return request.path_count > kMaximumEmitterPathsV1
               ? AcousticObservationStatusV1::PathCapacityExceeded
               : AcousticObservationStatusV1::InvalidMaterialReceipt;
  }
  std::uint64_t prior_id = 0U;
  for (std::size_t index = 0; index < request.material_count; ++index) {
    const auto& material = request.materials[index];
    if (prior_id != 0U && material.material_id <= prior_id) {
      return AcousticObservationStatusV1::InvalidOrder;
    }
    if (const auto material_status = validate_material(material);
        material_status != AcousticObservationStatusV1::Ready) {
      return material_status;
    }
    if (material.law_head != request.law.universe_law.law_head) {
      return AcousticObservationStatusV1::InvalidMaterialReceipt;
    }
    prior_id = material.material_id;
  }
  prior_id = 0U;
  for (std::size_t index = 0; index < request.boundary_count; ++index) {
    const auto& boundary = request.boundaries[index];
    if (prior_id != 0U && boundary.boundary_id <= prior_id) {
      return AcousticObservationStatusV1::InvalidOrder;
    }
    if (const auto boundary_status =
            validate_boundary(boundary, request.law.topology_generation);
        boundary_status != AcousticObservationStatusV1::Ready) {
      return boundary_status;
    }
    prior_id = boundary.boundary_id;
  }
  if (request.path_count == 0U) {
    work_units = 0U;
    return AcousticObservationStatusV1::Ready;
  }
  const std::uint64_t budget =
      control.work_budget == 0U ? kDefaultWorkBudgetV1 : control.work_budget;
  work_units = 0U;
  prior_id = 0U;
  for (std::size_t index = 0; index < request.path_count; ++index) {
    const auto& path = request.paths[index];
    if (prior_id != 0U && path.path_id <= prior_id) {
      return AcousticObservationStatusV1::InvalidOrder;
    }
    const auto path_status = validate_path(request, path);
    if (path_status != AcousticObservationStatusV1::Ready) return path_status;
    const std::uint64_t path_work =
        static_cast<std::uint64_t>(request.observer.dimension) +
        path.boundary_count + path.band_count + 4U;
    if (path_work > std::numeric_limits<std::uint64_t>::max() - work_units) {
      return AcousticObservationStatusV1::WorkBudgetExceeded;
    }
    work_units += path_work;
    if (work_units > budget) return AcousticObservationStatusV1::WorkBudgetExceeded;
    prior_id = path.path_id;
  }
  (void)metadata_hash;
  return AcousticObservationStatusV1::Ready;
}

[[nodiscard]] std::uint32_t metric_distance_q16(
    const AcousticObserverV1& observer, const AcousticEmitterPathV1& path,
    const AcousticMetricReceiptV1& metric) noexcept {
  WideUIntV1 sum = 0U;
  for (std::size_t axis = 0; axis < observer.dimension; ++axis) {
    const auto delta = static_cast<std::int64_t>(path.source_position_q16[axis]) -
                       observer.position_q16[axis];
    const auto magnitude = delta < 0 ? static_cast<std::uint64_t>(-delta)
                                     : static_cast<std::uint64_t>(delta);
    const WideUIntV1 squared = static_cast<WideUIntV1>(magnitude) * magnitude;
    const auto diagonal = static_cast<std::uint64_t>(metric.diagonal_q32[axis]);
    sum += (squared * diagonal) >> 32U;
  }
  const auto root = integer_sqrt_u128(sum);
  return static_cast<std::uint32_t>(
      std::min<std::uint64_t>(root, std::numeric_limits<std::uint32_t>::max()));
}

[[nodiscard]] std::int32_t relative_velocity_q16(
    const AcousticObserverV1& observer,
    const AcousticEmitterPathV1& path) noexcept {
  std::int64_t dot = 0;
  for (std::size_t axis = 0; axis < observer.dimension; ++axis) {
    const std::int64_t relative =
        static_cast<std::int64_t>(path.source_velocity_q16[axis]) -
        observer.velocity_q16[axis];
    dot += relative * path.tangent_q15[axis];
  }
  const auto shifted = dot / (INT64_C(1) << 15U);
  return static_cast<std::int32_t>(std::clamp<std::int64_t>(
      shifted, std::numeric_limits<std::int32_t>::min(),
      std::numeric_limits<std::int32_t>::max()));
}

[[nodiscard]] std::uint32_t doppler_q16(std::uint32_t speed_q16,
                                        std::int32_t relative_q16) noexcept {
  std::int64_t denominator = static_cast<std::int64_t>(speed_q16) - relative_q16;
  const std::int64_t minimum = std::max<std::int64_t>(1, speed_q16 / 2U);
  const std::int64_t maximum = static_cast<std::int64_t>(speed_q16) * 2;
  denominator = std::clamp(denominator, minimum, maximum);
  const auto shifted = (static_cast<std::uint64_t>(speed_q16) * kQ16OneV1) /
                       static_cast<std::uint64_t>(denominator);
  return static_cast<std::uint32_t>(std::clamp<std::uint64_t>(
      shifted, kQ16OneV1 / 2U, UINT64_C(2) * kQ16OneV1));
}

[[nodiscard]] std::uint32_t spreading_q16(
    std::uint32_t distance_q16,
    const AcousticMetricReceiptV1& metric) noexcept {
  const std::uint64_t scaled =
      (static_cast<std::uint64_t>(distance_q16) *
       metric.spreading_exponent_q16) /
      kQ16OneV1;
  const std::uint64_t denominator =
      std::min<std::uint64_t>(std::numeric_limits<std::uint64_t>::max() -
                                  kQ16OneV1,
                              scaled) +
      kQ16OneV1;
  return div_q16(kQ16OneV1, denominator);
}

void fill_direction(const AcousticObserverV1& observer,
                    const AcousticEmitterPathV1& path,
                    AcousticSemanticObjectV1& object) noexcept {
  std::int64_t maximum = 0;
  std::array<std::int64_t, kMaximumAxesV1> delta{};
  for (std::size_t axis = 0; axis < observer.dimension; ++axis) {
    delta[axis] = static_cast<std::int64_t>(path.source_position_q16[axis]) -
                  observer.position_q16[axis];
    maximum = std::max(maximum, delta[axis] < 0 ? -delta[axis] : delta[axis]);
  }
  if (maximum == 0) return;
  for (std::size_t axis = 0; axis < observer.dimension; ++axis) {
    const auto projected = (delta[axis] * (kQ15OneV1 - 1)) / maximum;
    object.direction_q15[axis] = static_cast<std::int16_t>(std::clamp<std::int64_t>(
        projected, -kQ15OneV1, kQ15OneV1));
  }
}

[[nodiscard]] std::uint64_t hash_byte(std::uint64_t hash,
                                      std::uint8_t value) noexcept {
  return (hash ^ value) * kFnvPrimeV1;
}

template <typename Integer>
[[nodiscard]] std::uint64_t hash_integer(std::uint64_t hash,
                                         Integer value) noexcept {
  using Unsigned = std::make_unsigned_t<Integer>;
  const auto bits = static_cast<Unsigned>(value);
  for (std::size_t byte = 0U; byte < sizeof(Integer); ++byte) {
    hash = hash_byte(hash, static_cast<std::uint8_t>(bits >> (byte * 8U)));
  }
  return hash;
}

[[nodiscard]] std::uint64_t output_digest(
    const AcousticObservationOutputV1& output) noexcept {
  std::uint64_t hash = kFnvOffsetV1;
  hash = hash_integer(hash, output.object_count);
  hash = hash_integer(hash, static_cast<std::uint8_t>(output.codec_metadata.topology));
  hash = hash_integer(hash, output.codec_metadata.sample_rate_hz);
  hash = hash_integer(hash, output.codec_metadata.time_bin_count);
  hash = hash_integer(hash, output.codec_metadata.frequency_bin_count);
  hash = hash_integer(hash, output.codec_metadata.spectral_basis_identity);
  hash = hash_integer(hash, output.codec_metadata.spatial_basis_identity);
  hash = hash_integer(hash, output.codec_metadata.object_layout_identity);
  hash = hash_integer(hash, output.codec_metadata.object_count);
  hash = hash_integer(hash, output.codec_metadata.accessibility_critical_cue_count);
  for (std::size_t index = 0; index < output.object_count; ++index) {
    const auto& object = output.objects[index];
    hash = hash_integer(hash, object.semantic_identity);
    hash = hash_integer(hash, object.path_id);
    hash = hash_integer(hash, object.emitter_id);
    hash = hash_integer(hash, object.event_id);
    hash = hash_integer(hash, object.arrival_tick);
    hash = hash_integer(hash, object.causal_delay_ticks);
    hash = hash_integer(hash, object.metric_distance_q16);
    hash = hash_integer(hash, object.route_distance_q16);
    hash = hash_integer(hash, object.spreading_q16);
    hash = hash_integer(hash, object.doppler_q16);
    hash = hash_integer(hash, object.proper_time_scale_q16);
    hash = hash_integer(hash, object.relative_velocity_q16);
    hash = hash_integer(hash, object.reverb_q16);
    hash = hash_integer(hash, object.reverb_delay_ticks);
    hash = hash_integer(hash, static_cast<std::uint8_t>(object.medium));
    hash = hash_integer(hash, static_cast<std::uint8_t>(object.propagation_mode));
    hash = hash_integer(hash, static_cast<std::uint8_t>(object.spatial_orientation));
    hash = hash_integer(hash, object.dimension);
    hash = hash_integer(hash, object.known_axis_mask);
    hash = hash_integer(hash, object.band_count);
    hash = hash_integer(hash, static_cast<std::uint8_t>(object.accessibility_critical));
    for (std::size_t axis = 0; axis < object.dimension; ++axis) {
      hash = hash_integer(hash, object.direction_q15[axis]);
    }
    for (std::size_t band = 0; band < object.band_count; ++band) {
      hash = hash_integer(hash, object.band_gain_q16[band]);
      hash = hash_integer(hash, object.shifted_frequency_millihz[band]);
      hash = hash_integer(hash, object.band_phase_turn_q31[band]);
    }
    const auto& equivalent = output.equivalents[index];
    hash = hash_integer(hash, equivalent.semantic_identity);
    hash = hash_integer(hash, equivalent.caption_id);
    hash = hash_integer(hash, equivalent.visual_cue_id);
    hash = hash_integer(hash, equivalent.haptic_pattern_id);
  }
  return hash;
}

}  // namespace

AcousticObservationStatusV1 build_observation_v1(
    const AcousticObservationRequestV1& request,
    const AcousticObservationControlV1& control,
    AcousticObservationOutputV1& output) noexcept {
  std::uint64_t validation_polls = 0U;
  if (const auto status = poll_control(control, validation_polls);
      status != AcousticObservationStatusV1::Ready) {
    return status;
  }
  std::uint64_t work_units = 0U;
  const auto validation = validate_request(request, control, work_units);
  if (validation != AcousticObservationStatusV1::Ready) return validation;

  AcousticObservationOutputV1 candidate{};
  candidate.codec_metadata = request.codec_metadata;
  candidate.receipt.contract_version = kAcousticObservationContractVersionV1;
  candidate.receipt.source_generation = request.source_generation;
  candidate.receipt.observation_tick = request.observation_tick;
  candidate.receipt.work_units = work_units;
  candidate.receipt.cpu_reference = true;

  std::uint16_t critical_count = 0U;
  for (std::size_t index = 0; index < request.path_count; ++index) {
    const auto poll_status = poll_control(control, validation_polls);
    if (poll_status != AcousticObservationStatusV1::Ready) return poll_status;
    const auto& path = request.paths[index];
    const auto* material = find_material(request, path.material_id);
    const auto* arrival = find_arrival(request.causal, path.arrival_node_id);
    if (material == nullptr) return AcousticObservationStatusV1::MissingMedium;
    if (arrival == nullptr || arrival->earliest_tick == physics::kUnreachedCausalTick) {
      return AcousticObservationStatusV1::CausalUnavailable;
    }
    if (path.causal_event_id != request.causal.propagation.source_event_id) {
      return AcousticObservationStatusV1::CausalViolation;
    }

    bool arithmetic_overflow = false;
    const auto metric_distance = metric_distance_q16(request.observer, path,
                                                      request.metric);
    const std::uint64_t transport_ticks =
        std::max<std::uint64_t>(
            1U, (static_cast<std::uint64_t>(path.route_length_q16) +
                 material->propagation_speed_q16 - 1U) /
                    material->propagation_speed_q16);
    std::uint64_t boundary_delay = 0U;
    std::uint32_t reverb_delay = 0U;
    std::uint32_t transmission = material->base_transmission_q16;
    std::uint32_t reflection = material->base_reflection_q16;
    std::uint32_t reverb = std::max(path.reverb_q16, material->base_reverb_q16);
    OrientationV1 orientation = OrientationV1::Normal;
    std::int32_t phase_rotation = 0;
    for (std::size_t boundary_index = 0; boundary_index < path.boundary_count;
         ++boundary_index) {
      const auto* boundary =
          find_boundary(request, path.boundary_ids[boundary_index]);
      if (boundary == nullptr) return AcousticObservationStatusV1::InvalidBoundaryReceipt;
      if (boundary->admits_acoustic_transport == 0U) {
        return AcousticObservationStatusV1::CausalNotArrived;
      }
      boundary_delay = saturating_add_u64(boundary_delay,
                                          boundary->transit_delay_ticks,
                                          arithmetic_overflow);
      reverb_delay = static_cast<std::uint32_t>(std::min<std::uint64_t>(
          UINT32_MAX, static_cast<std::uint64_t>(reverb_delay) +
                          boundary->transit_delay_ticks));
      transmission = mul_q16(transmission, boundary->transmission_q16);
      reflection = std::max(reflection, boundary->reflection_q16);
      reverb = std::max(reverb, boundary->reverb_q16);
      const auto phase_sum = static_cast<std::int64_t>(phase_rotation) +
                             boundary->phase_turn_q31;
      phase_rotation = static_cast<std::int32_t>(std::clamp<std::int64_t>(
          phase_sum, std::numeric_limits<std::int32_t>::min(),
          std::numeric_limits<std::int32_t>::max()));
      if (boundary->orientation == OrientationV1::Reflected) {
        orientation = orientation == OrientationV1::Normal
                          ? OrientationV1::Reflected
                          : OrientationV1::Normal;
      }
    }
    if (arithmetic_overflow) return AcousticObservationStatusV1::NumericOverflow;
    const auto transport_with_boundary = saturating_add_u64(
        transport_ticks, boundary_delay, arithmetic_overflow);
    const auto route_with_boundary = saturating_add_u64(
        request.causal.propagation.source_tick, transport_with_boundary,
        arithmetic_overflow);
    if (arithmetic_overflow) return AcousticObservationStatusV1::NumericOverflow;
    const auto arrival_tick = std::max(arrival->earliest_tick, route_with_boundary);
    if (arrival_tick > request.observation_tick) {
      return AcousticObservationStatusV1::CausalNotArrived;
    }
    const auto causal_delay = arrival_tick - request.causal.propagation.source_tick;
    if (causal_delay > std::numeric_limits<std::uint32_t>::max()) {
      return AcousticObservationStatusV1::NumericOverflow;
    }

    auto& object = candidate.objects[candidate.object_count];
    object.semantic_identity = path.semantic_identity;
    object.path_id = path.path_id;
    object.emitter_id = path.emitter_id;
    object.event_id = path.event_id;
    object.arrival_tick = arrival_tick;
    object.causal_delay_ticks = static_cast<std::uint32_t>(causal_delay);
    object.metric_distance_q16 = metric_distance;
    object.route_distance_q16 = path.route_length_q16;
    object.spreading_q16 = spreading_q16(metric_distance, request.metric);
    object.relative_velocity_q16 = relative_velocity_q16(request.observer, path);
    object.doppler_q16 = doppler_q16(material->propagation_speed_q16,
                                     object.relative_velocity_q16);
    object.proper_time_scale_q16 = proper_scale_q16(request.law.proper_time_rate);
    object.reverb_q16 = std::max(reverb, reflection);
    object.reverb_delay_ticks = reverb_delay;
    object.medium = material->medium;
    object.propagation_mode = path.propagation_mode;
    object.spatial_orientation = orientation;
    object.dimension = request.observer.dimension;
    object.known_axis_mask = path.known_axis_mask;
    object.band_count = path.band_count;
    object.accessibility_critical = path.accessibility_critical;
    fill_direction(request.observer, path, object);

    for (std::size_t band = 0; band < path.band_count; ++band) {
      const auto poll_band =
          (band & 7U) == 0U ? poll_control(control, validation_polls)
                            : AcousticObservationStatusV1::Ready;
      if (poll_band != AcousticObservationStatusV1::Ready) return poll_band;
      const auto& source_band = path.bands[band];
      const auto distance_absorption = mul_q16_wide(
          material->absorption_per_unit_q16[band], path.route_length_q16);
      const auto residual_absorption =
          distance_absorption >= kQ16OneV1
              ? 0U
              : kQ16OneV1 - distance_absorption;
      std::uint32_t gain = path.source_gain_q16;
      gain = mul_q16_wide(gain, object.spreading_q16);
      gain = mul_q16_wide(gain, path.occlusion_q16);
      gain = mul_q16_wide(gain, transmission);
      gain = mul_q16_wide(gain, residual_absorption);
      object.band_gain_q16[band] = mul_q16_wide(source_band.amplitude_q16, gain);
      const auto shifted_frequency =
          (static_cast<std::uint64_t>(source_band.center_frequency_millihz) *
           object.doppler_q16) /
          kQ16OneV1;
      object.shifted_frequency_millihz[band] = static_cast<std::uint32_t>(
          std::min<std::uint64_t>(shifted_frequency,
                                  std::numeric_limits<std::uint32_t>::max()));
      object.band_phase_turn_q31[band] =
          orientation == OrientationV1::Reflected
              ? -source_band.phase_turn_q31 + phase_rotation
              : source_band.phase_turn_q31 + phase_rotation;
      ++candidate.receipt.bands_processed;
    }

    auto& equivalent = candidate.equivalents[candidate.object_count];
    equivalent.semantic_identity = path.semantic_identity;
    equivalent.caption_id = path.caption_id;
    equivalent.visual_cue_id = path.visual_cue_id;
    equivalent.haptic_pattern_id = path.haptic_pattern_id;
    equivalent.accessibility_critical = path.accessibility_critical;
    if (path.accessibility_critical) ++critical_count;
    candidate.receipt.boundary_hops_processed += path.boundary_count;
    ++candidate.object_count;
  }

  candidate.codec_metadata.object_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(candidate.object_count, 8U));
  candidate.codec_metadata.rendered_voice_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(candidate.object_count, 32U));
  candidate.codec_metadata.accessibility_critical_cue_count =
      static_cast<std::uint8_t>(std::min<std::uint16_t>(critical_count, 8U));
  std::uint64_t metadata_hash = 0U;
  if (codec::mobius::validate_audio_metadata(candidate.codec_metadata,
                                              metadata_hash) !=
      codec::mobius::ErrorV1::None) {
    return AcousticObservationStatusV1::InvalidMobiusMetadata;
  }
  candidate.receipt.path_count = candidate.object_count;
  candidate.receipt.critical_object_count = critical_count;
  candidate.receipt.codec_object_count = candidate.codec_metadata.object_count;
  candidate.receipt.rendered_voice_count =
      candidate.codec_metadata.rendered_voice_count;
  candidate.receipt.codec_object_summary_bounded = candidate.object_count > 8U;
  candidate.receipt.status = candidate.receipt.codec_object_summary_bounded
                                 ? AcousticObservationStatusV1::ReadyWithCodecObjectSummary
                                 : AcousticObservationStatusV1::Ready;
  candidate.receipt.cancellation_polls = validation_polls;
  candidate.receipt.observation_digest = output_digest(candidate);
  output = candidate;
  return candidate.receipt.status;
}

const char* acoustic_observation_status_name_v1(
    AcousticObservationStatusV1 status) noexcept {
  switch (status) {
  case AcousticObservationStatusV1::Ready:
    return "ready";
  case AcousticObservationStatusV1::ReadyWithCodecObjectSummary:
    return "ready-with-codec-object-summary";
  case AcousticObservationStatusV1::Cancelled:
    return "cancelled";
  case AcousticObservationStatusV1::DeadlineExceeded:
    return "deadline-exceeded";
  case AcousticObservationStatusV1::WorkBudgetExceeded:
    return "work-budget-exceeded";
  case AcousticObservationStatusV1::InvalidContract:
    return "invalid-contract";
  case AcousticObservationStatusV1::UnsupportedDimension:
    return "unsupported-dimension";
  case AcousticObservationStatusV1::InvalidObserver:
    return "invalid-observer";
  case AcousticObservationStatusV1::InvalidLawReceipt:
    return "invalid-law-receipt";
  case AcousticObservationStatusV1::InvalidMetricReceipt:
    return "invalid-metric-receipt";
  case AcousticObservationStatusV1::InvalidMaterialReceipt:
    return "invalid-material-receipt";
  case AcousticObservationStatusV1::InvalidCausalReceipt:
    return "invalid-causal-receipt";
  case AcousticObservationStatusV1::InvalidBoundaryReceipt:
    return "invalid-boundary-receipt";
  case AcousticObservationStatusV1::InvalidMobiusMetadata:
    return "invalid-mobius-metadata";
  case AcousticObservationStatusV1::InvalidPath:
    return "invalid-path";
  case AcousticObservationStatusV1::InvalidBand:
    return "invalid-band";
  case AcousticObservationStatusV1::InvalidOrder:
    return "invalid-order";
  case AcousticObservationStatusV1::PathCapacityExceeded:
    return "path-capacity-exceeded";
  case AcousticObservationStatusV1::MissingMedium:
    return "missing-medium";
  case AcousticObservationStatusV1::VacuumSoundRejected:
    return "vacuum-sound-rejected";
  case AcousticObservationStatusV1::UnsupportedPropagationMode:
    return "unsupported-propagation-mode";
  case AcousticObservationStatusV1::CausalUnavailable:
    return "causal-unavailable";
  case AcousticObservationStatusV1::CausalNotArrived:
    return "causal-not-arrived";
  case AcousticObservationStatusV1::CausalViolation:
    return "causal-violation";
  case AcousticObservationStatusV1::NumericOverflow:
    return "numeric-overflow";
  case AcousticObservationStatusV1::CriticalEquivalentMissing:
    return "critical-equivalent-missing";
  }
  return "unknown";
}

}  // namespace latticewake::observation::acoustic::v1
