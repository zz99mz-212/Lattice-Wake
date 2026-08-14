#include "presentation/phenomena/v1/phenomenon_presentation_witness_v1.hpp"

#include <limits>
#include <memory>
#include <type_traits>

namespace latticewake::presentation::phenomena::v1 {
namespace {

constexpr std::uint64_t kHashOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kHashPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kBindingTag = UINT64_C(0x50574d4f42495531);
constexpr std::uint64_t kDescriptorTag = UINT64_C(0x5057444553435631);
constexpr std::uint64_t kWitnessTag = UINT64_C(0x50575749544e5631);
constexpr std::uint64_t kVideoSpectralTag = UINT64_C(0x5649445350454331);
constexpr std::uint64_t kVideoSpatialTag = UINT64_C(0x5649445350415431);
constexpr std::uint64_t kAudioSpectralTag = UINT64_C(0x4155445350454331);
constexpr std::uint64_t kAudioSpatialTag = UINT64_C(0x4155445350415431);
constexpr std::uint64_t kParticleTag = UINT64_C(0x5041525449434c45);
constexpr std::uint64_t kShapeTag = UINT64_C(0x5348415045494431);
constexpr std::uint64_t kPatternTag = UINT64_C(0x5041545445524e31);
constexpr std::uint64_t kTextTag = UINT64_C(0x5445585443554531);
constexpr std::uint64_t kHapticTag = UINT64_C(0x4841505449434331);
constexpr std::uint16_t kKnownWaveFlags =
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Arrived) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Blocked) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Absorbed) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Scattered) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Refracted) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::CrossedPortal) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::CrossedSeam) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::DopplerShifted) |
    static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Redshifted);
constexpr std::int64_t kMaximumQ24Magnitude =
    wave::kQ24OneV1 * INT64_C(1'000'000);

class HashWriter final {
public:
  void u8(const std::uint8_t value) noexcept {
    hash_ ^= value;
    hash_ *= kHashPrime;
  }
  void u16(const std::uint16_t value) noexcept {
    u8(static_cast<std::uint8_t>(value));
    u8(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(const std::uint32_t value) noexcept {
    for (unsigned shift = 0U; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(const std::uint64_t value) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void i64(const std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }
  template <std::size_t Size>
  void bytes(const std::array<std::uint8_t, Size> &values) noexcept {
    for (const auto value : values) u8(value);
  }
  [[nodiscard]] std::uint64_t finish() const noexcept {
    return hash_ == 0U ? UINT64_C(1) : hash_;
  }

private:
  std::uint64_t hash_ = kHashOffset;
};

template <std::size_t Size>
[[nodiscard]] bool all_zero(
    const std::array<std::uint8_t, Size> &values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

[[nodiscard]] constexpr bool cancelled(
    const PhenomenonPresentationProposalRequestV1 &request) noexcept {
  return request.cancellation_requested != nullptr &&
         request.cancellation_requested->load(std::memory_order_relaxed);
}

[[nodiscard]] constexpr bool valid_fixed(const std::int64_t value) noexcept {
  return value != std::numeric_limits<std::int64_t>::min() &&
         value >= -kMaximumQ24Magnitude && value <= kMaximumQ24Magnitude;
}

[[nodiscard]] constexpr bool valid_medium(
    const wave::MediumKindV1 value) noexcept {
  return value >= wave::MediumKindV1::Vacuum &&
         value <= wave::MediumKindV1::Solid;
}

[[nodiscard]] constexpr bool is_arrived(const std::uint16_t flags) noexcept {
  return (flags & static_cast<std::uint16_t>(
                      wave::WaveObservationFlagV1::Arrived)) != 0U;
}

void encode_vec(HashWriter &writer, const wave::VecQ24V1 &value) noexcept {
  for (const auto component : value.component) writer.i64(component);
}

void encode_observation(HashWriter &writer,
                        const wave::WaveObservationV1 &observation) noexcept {
  writer.u64(observation.packet_id);
  writer.u64(observation.source_event_id);
  writer.u8(static_cast<std::uint8_t>(observation.kind));
  writer.u8(observation.dimension);
  writer.u8(observation.mode_id);
  writer.u8(observation.polarization_mask);
  writer.u16(observation.flags);
  writer.u64(observation.arrival_tick);
  writer.u64(observation.observer_proper_subticks);
  writer.i64(observation.observed_frequency_q24);
  writer.i64(observation.observed_radiance_q24);
  writer.i64(observation.observed_pressure_q24);
  encode_vec(writer, observation.arrival_position);
  encode_vec(writer, observation.arrival_direction);
}

[[nodiscard]] std::uint64_t observation_digest(
    const wave::WaveObservationBatchV1 &batch) noexcept {
  HashWriter writer{};
  writer.u32(batch.observation_count);
  for (std::size_t index = 0U; index < batch.observation_count; ++index)
    encode_observation(writer, batch.observations[index]);
  return writer.finish();
}

[[nodiscard]] std::uint64_t derive(const std::uint64_t seed,
                                   const std::uint64_t tag,
                                   const std::uint64_t packet_id) noexcept {
  HashWriter writer{};
  writer.u64(tag);
  writer.u64(seed);
  writer.u64(packet_id);
  return writer.finish();
}

[[nodiscard]] bool equal_vec(const wave::VecQ24V1 &left,
                             const wave::VecQ24V1 &right) noexcept {
  return left.component == right.component;
}

[[nodiscard]] bool equal_observation(
    const wave::WaveObservationV1 &left,
    const wave::WaveObservationV1 &right) noexcept {
  return left.packet_id == right.packet_id &&
         left.source_event_id == right.source_event_id &&
         left.kind == right.kind && left.dimension == right.dimension &&
         left.mode_id == right.mode_id &&
         left.polarization_mask == right.polarization_mask &&
         left.flags == right.flags && left.arrival_tick == right.arrival_tick &&
         left.observer_proper_subticks == right.observer_proper_subticks &&
         left.observed_frequency_q24 == right.observed_frequency_q24 &&
         left.observed_radiance_q24 == right.observed_radiance_q24 &&
         left.observed_pressure_q24 == right.observed_pressure_q24 &&
         equal_vec(left.arrival_position, right.arrival_position) &&
         equal_vec(left.arrival_direction, right.arrival_direction);
}

[[nodiscard]] const wave::MaterialReceiptV1 *find_material(
    const wave::WaveTransportContextV1 &context,
    const std::uint64_t material_id) noexcept {
  for (std::size_t index = 0U; index < context.material_count; ++index)
    if (context.materials[index].material_id == material_id)
      return &context.materials[index];
  return nullptr;
}

[[nodiscard]] bool valid_mobius_binding(
    const UnverifiedMobiusPresentationProposalV1 &binding,
    const std::uint8_t dimension,
    const std::uint16_t axis_mask) noexcept {
  const std::array<std::uint64_t, 4U> seeds{
      binding.video_spectral_seed, binding.video_spatial_seed,
      binding.audio_spectral_seed, binding.audio_spatial_seed};
  if (binding.version != kPhenomenonPresentationWitnessVersionV1 ||
      binding.dimension != dimension || binding.active_axis_mask != axis_mask ||
      binding.half_twist_count != 1U || binding.orientation_reversal != 1U ||
      binding.seam_identification != 1U || binding.reserved0 != 0U ||
      binding.mobius_identity == 0U || binding.topology_generation == 0U ||
      binding.spectral_identity == 0U || binding.spatial_identity == 0U ||
      binding.spectral_identity == binding.spatial_identity ||
      binding.binding_digest == 0U ||
      binding.binding_digest !=
          compute_unverified_mobius_presentation_proposal_digest_v1(binding))
    return false;
  for (std::size_t left = 0U; left < seeds.size(); ++left) {
    if (seeds[left] == 0U) return false;
    for (std::size_t right = left + 1U; right < seeds.size(); ++right)
      if (seeds[left] == seeds[right]) return false;
  }
  return true;
}

[[nodiscard]] PresentationWitnessStatusV1 validate_observation(
    const wave::WaveTransportContextV1 &context,
    const wave::WaveObservationV1 &observation,
    const wave::MaterialReceiptV1 *material,
    const std::uint64_t previous_packet_id) noexcept {
  if (observation.packet_id == 0U ||
      observation.packet_id <= previous_packet_id ||
      observation.source_event_id == 0U ||
      (observation.kind != wave::WaveKindV1::PhotonLikeRadiance &&
       observation.kind != wave::WaveKindV1::PhononLikePressure) ||
      observation.dimension != context.law.dimension ||
      observation.mode_id > context.field.maximum_mode_id ||
      observation.polarization_mask == 0U ||
      (observation.polarization_mask &
       ~context.field.active_polarization_mask) != 0U ||
      (observation.flags & ~kKnownWaveFlags) != 0U ||
      !valid_fixed(observation.observed_frequency_q24) ||
      observation.observed_frequency_q24 <= 0 ||
      !valid_fixed(observation.observed_radiance_q24) ||
      !valid_fixed(observation.observed_pressure_q24))
    return PresentationWitnessStatusV1::InvalidObservation;

  for (std::size_t axis = 0U; axis < wave::kMaximumAxesV1; ++axis) {
    if (!valid_fixed(observation.arrival_position.component[axis]) ||
        !valid_fixed(observation.arrival_direction.component[axis]) ||
        (axis >= observation.dimension &&
         (observation.arrival_position.component[axis] != 0 ||
          observation.arrival_direction.component[axis] != 0)))
      return PresentationWitnessStatusV1::InvalidAxisMask;
  }

  const bool arrived = is_arrived(observation.flags);
  if ((arrived && observation.arrival_tick > context.causal.observation_tick) ||
      (!arrived && (observation.observed_radiance_q24 != 0 ||
                    observation.observed_pressure_q24 != 0)))
    return PresentationWitnessStatusV1::InvalidTickCorrelation;

  if (observation.kind == wave::WaveKindV1::PhotonLikeRadiance) {
    if (observation.observed_pressure_q24 != 0 ||
        (arrived && observation.observed_radiance_q24 <= 0))
      return PresentationWitnessStatusV1::InvalidObservation;
  } else {
    if (material == nullptr || material->kind == wave::MediumKindV1::Vacuum ||
        observation.observed_radiance_q24 != 0 ||
        (arrived && observation.observed_pressure_q24 <= 0))
      return PresentationWitnessStatusV1::InvalidMaterialBinding;
  }
  return PresentationWitnessStatusV1::ProposalReady;
}

void encode_color(HashWriter &writer,
                  const ColorPresentationDescriptorV1 &value) noexcept {
  writer.u64(value.spectral_identity);
  writer.u64(value.spatial_identity);
  writer.u64(value.spectral_seed);
  writer.u64(value.spatial_seed);
  writer.i64(value.observed_frequency_q24);
  writer.i64(value.radiance_q24);
  writer.u32(value.mobius_phase_q32);
  writer.u16(value.spectral_band);
  writer.u16(value.reserved);
}

void encode_particle(HashWriter &writer,
                     const ParticlePresentationDescriptorV1 &value) noexcept {
  writer.u8(static_cast<std::uint8_t>(value.kind));
  writer.u8(value.arrived);
  writer.u16(value.active_axis_mask);
  writer.u32(value.reserved);
  writer.u64(value.particle_identity);
  writer.i64(value.intensity_q24);
  encode_vec(writer, value.position);
  encode_vec(writer, value.direction);
}

void encode_audio(HashWriter &writer,
                  const AudioPresentationDescriptorV1 &value) noexcept {
  writer.u64(value.spectral_seed);
  writer.u64(value.spatial_seed);
  writer.u64(value.medium_identity);
  writer.i64(value.observed_frequency_q24);
  writer.i64(value.pressure_q24);
  writer.u8(value.physical_acoustic);
  writer.u8(value.accessibility_sonification_only);
  writer.bytes(value.reserved);
}

void encode_descriptor_body(
    HashWriter &writer,
    const PhenomenonPresentationDescriptorV1 &value) noexcept {
  writer.u64(value.packet_id);
  writer.u64(value.source_event_id);
  writer.u64(value.observation_tick);
  writer.u64(value.canonical_snapshot_hash);
  writer.u8(static_cast<std::uint8_t>(value.wave_kind));
  writer.u8(value.dimension);
  writer.u16(value.wave_flags);
  writer.u16(value.active_axis_mask);
  writer.u16(value.reserved0);
  writer.u64(value.law_head);
  writer.u64(value.law_digest);
  writer.u64(value.field_head);
  writer.u64(value.field_digest);
  writer.u64(value.material_id);
  writer.u64(value.material_head);
  writer.u64(value.material_digest);
  writer.u8(static_cast<std::uint8_t>(value.medium_kind));
  writer.bytes(value.reserved1);
  writer.u64(value.mobius_identity);
  writer.u64(value.mobius_binding_digest);
  encode_color(writer, value.color);
  encode_particle(writer, value.particle);
  encode_audio(writer, value.audio);
  writer.u64(value.accessibility.shape_identity);
  writer.u64(value.accessibility.pattern_identity);
  writer.u64(value.accessibility.text_identity);
  writer.u64(value.accessibility.haptic_identity);
}

} // namespace

std::uint64_t compute_unverified_mobius_presentation_proposal_digest_v1(
    const UnverifiedMobiusPresentationProposalV1 &binding) noexcept {
  HashWriter writer{};
  writer.u64(kBindingTag);
  writer.u32(binding.version);
  writer.u8(binding.dimension);
  writer.u8(binding.half_twist_count);
  writer.u8(binding.orientation_reversal);
  writer.u8(binding.seam_identification);
  writer.u16(binding.active_axis_mask);
  writer.u16(binding.reserved0);
  writer.u64(binding.mobius_identity);
  writer.u64(binding.topology_generation);
  writer.u64(binding.spectral_identity);
  writer.u64(binding.spatial_identity);
  writer.u64(binding.video_spectral_seed);
  writer.u64(binding.video_spatial_seed);
  writer.u64(binding.audio_spectral_seed);
  writer.u64(binding.audio_spatial_seed);
  return writer.finish();
}

std::uint64_t compute_phenomenon_descriptor_digest_v1(
    const PhenomenonPresentationDescriptorV1 &descriptor) noexcept {
  HashWriter writer{};
  writer.u64(kDescriptorTag);
  encode_descriptor_body(writer, descriptor);
  return writer.finish();
}

std::uint64_t compute_unverified_phenomenon_proposal_digest_v1(
    const UnverifiedPhenomenonPresentationProposalV1 &proposal) noexcept {
  if (proposal.descriptor_count > proposal.descriptors.size()) return 0U;
  HashWriter writer{};
  writer.u64(kWitnessTag);
  writer.u32(proposal.descriptor_count);
  for (std::size_t index = 0U; index < proposal.descriptor_count; ++index)
    writer.u64(proposal.descriptors[index].descriptor_digest);
  const auto &receipt = proposal.receipt;
  writer.u8(static_cast<std::uint8_t>(receipt.status));
  writer.u8(receipt.proposal_only);
  writer.u8(receipt.presentation_only);
  writer.u8(receipt.canonical_state);
  writer.u8(receipt.runtime_asset);
  writer.u8(receipt.manifest_admitted);
  writer.u8(receipt.observation_integrity_checked);
  writer.bytes(receipt.reserved0);
  writer.u64(receipt.observation_tick);
  writer.u64(receipt.canonical_snapshot_hash);
  writer.u64(receipt.context_digest);
  writer.u64(receipt.observation_digest);
  writer.u64(receipt.law_digest);
  writer.u64(receipt.field_digest);
  writer.u64(receipt.mobius_binding_digest);
  writer.u32(receipt.descriptor_count);
  writer.u32(receipt.photon_count);
  writer.u32(receipt.phonon_count);
  writer.u32(receipt.arrived_count);
  writer.u64(receipt.work_units);
  writer.u64(receipt.cancellation_polls);
  return writer.finish();
}

PresentationWitnessStatusV1 propose_unverified_phenomenon_presentation_v1(
    const PhenomenonPresentationProposalRequestV1 &request,
    UnverifiedPhenomenonPresentationProposalV1 &output) noexcept {
  if (cancelled(request)) return PresentationWitnessStatusV1::Cancelled;
  if (request.version != kPhenomenonPresentationWitnessVersionV1)
    return PresentationWitnessStatusV1::UnsupportedContractVersion;
  if (request.reserved0 != 0U || request.context == nullptr ||
      request.context_admission == nullptr || request.packets == nullptr ||
      request.interactions == nullptr || request.observations == nullptr ||
      request.scratch == nullptr ||
      &request.scratch->candidate == &output ||
      request.canonical_snapshot_hash == 0U ||
      request.work_budget < kMinimumWorkBudgetV1 ||
      request.work_budget > kMaximumWorkBudgetV1)
    return PresentationWitnessStatusV1::InvalidRequest;

  if (request.procedural_manifest != nullptr ||
      request.manifest_admission_capability != nullptr ||
      request.manifest_execution_capability != nullptr) {
    if (request.procedural_manifest != nullptr) {
      static_cast<void>(manifest::validate_procedural_manifest_authority_v1(
          *request.procedural_manifest,
          request.manifest_admission_capability));
      static_cast<void>(manifest::validate_procedural_manifest_execution_v1(
          *request.procedural_manifest,
          request.manifest_execution_capability));
    }
    return PresentationWitnessStatusV1::UnadmittedProceduralManifest;
  }

  const auto &context = *request.context;
  wave::ContextAdmissionReceiptV1 fresh_admission{};
  const auto context_status = wave::validate_context_v1(context, fresh_admission);
  if (context_status != wave::WaveTransportStatusV1::Ready)
    return PresentationWitnessStatusV1::InvalidContext;
  const auto &provided_admission = *request.context_admission;
  if (provided_admission.status != wave::WaveTransportStatusV1::Ready ||
      provided_admission.context_digest != fresh_admission.context_digest ||
      provided_admission.metric_digest != fresh_admission.metric_digest ||
      provided_admission.law_digest != fresh_admission.law_digest ||
      provided_admission.field_digest != fresh_admission.field_digest ||
      provided_admission.causal_digest != fresh_admission.causal_digest ||
      provided_admission.receipt_digest != fresh_admission.receipt_digest)
    return PresentationWitnessStatusV1::InvalidContextAdmission;

  const auto dimension = context.law.dimension;
  if (!wave::is_valid_dimension_v1(dimension) ||
      context.metric.dimension != dimension ||
      context.field.dimension != dimension ||
      context.observer.dimension != dimension)
    return PresentationWitnessStatusV1::InvalidDimension;
  const auto axis_mask = wave::active_axis_mask_v1(dimension);
  if (context.law.active_axis_mask != axis_mask ||
      context.metric.active_axis_mask != axis_mask)
    return PresentationWitnessStatusV1::InvalidAxisMask;
  if (context.law.law_head == 0U || context.law.canonical_digest == 0U ||
      context.law.metric_head != context.metric.metric_head ||
      context.law.causal_head != context.causal.causal_head)
    return PresentationWitnessStatusV1::InvalidLawBinding;
  if (context.field.field_head == 0U || context.field.canonical_digest == 0U)
    return PresentationWitnessStatusV1::InvalidFieldBinding;
  if (request.observation_tick != context.causal.observation_tick)
    return PresentationWitnessStatusV1::InvalidTickCorrelation;
  if (!valid_mobius_binding(request.mobius, dimension, axis_mask))
    return PresentationWitnessStatusV1::InvalidMobiusBinding;

  const auto &observations = *request.observations;
  if (observations.observation_count > kMaximumPhenomenaV1 ||
      observations.observation_count != observations.receipt.packet_count ||
      !all_zero(observations.reserved))
    return PresentationWitnessStatusV1::CapacityExceeded;
  if (observations.receipt.status != wave::WaveTransportStatusV1::Ready ||
      observations.receipt.context_digest != context.context_digest ||
      observations.receipt.observation_digest == 0U ||
      observations.receipt.observation_digest !=
          observation_digest(observations))
    return PresentationWitnessStatusV1::InvalidObservationSeal;
  const auto &packets = *request.packets;
  const auto &interactions = *request.interactions;
  if (packets.packet_count > wave::kMaximumPacketsV1 ||
      interactions.interaction_count > wave::kMaximumInteractionsV1 ||
      packets.packet_count != observations.observation_count)
    return PresentationWitnessStatusV1::CapacityExceeded;
  // transport_v1 charges one unit per packet and eight per interaction. This
  // witness charges one additional unit per copied observation.
  const auto declared_work =
      2U * static_cast<std::uint64_t>(packets.packet_count) +
      8U * static_cast<std::uint64_t>(interactions.interaction_count);
  if (declared_work > request.work_budget)
    return PresentationWitnessStatusV1::WorkBudgetExceeded;

  std::destroy_at(&request.scratch->reproduced_observations);
  std::construct_at(&request.scratch->reproduced_observations);
  auto &reproduced = request.scratch->reproduced_observations;
  const wave::WaveExecutionControlV1 wave_control{
      .cancellation_requested = request.cancellation_requested};
  const auto replay_status = wave::transport_v1(
      context, provided_admission, packets, interactions, wave_control,
      reproduced);
  if (replay_status == wave::WaveTransportStatusV1::Cancelled)
    return PresentationWitnessStatusV1::Cancelled;
  if (replay_status != wave::WaveTransportStatusV1::Ready ||
      reproduced.observation_count != observations.observation_count ||
      reproduced.receipt.context_digest != observations.receipt.context_digest ||
      reproduced.receipt.packet_count != observations.receipt.packet_count ||
      reproduced.receipt.interaction_count !=
          observations.receipt.interaction_count ||
      reproduced.receipt.observation_digest !=
          observations.receipt.observation_digest)
    return PresentationWitnessStatusV1::InvalidObservationSeal;
  for (std::size_t index = 0U; index < observations.observation_count; ++index)
    if (!equal_observation(reproduced.observations[index],
                           observations.observations[index]))
      return PresentationWitnessStatusV1::InvalidObservationSeal;

  std::destroy_at(&request.scratch->candidate);
  std::construct_at(&request.scratch->candidate);
  auto &candidate = request.scratch->candidate;
  auto &receipt = candidate.receipt;
  receipt.status = PresentationWitnessStatusV1::ProposalReady;
  receipt.observation_integrity_checked = 1U;
  receipt.observation_tick = request.observation_tick;
  receipt.canonical_snapshot_hash = request.canonical_snapshot_hash;
  receipt.context_digest = context.context_digest;
  receipt.observation_digest = observations.receipt.observation_digest;
  receipt.law_digest = context.law.canonical_digest;
  receipt.field_digest = context.field.canonical_digest;
  receipt.mobius_binding_digest = request.mobius.binding_digest;
  receipt.work_units = declared_work;
  receipt.cancellation_polls = reproduced.receipt.cancellation_polls;

  std::uint64_t previous_packet_id = 0U;
  std::size_t interaction_index = 0U;
  for (std::size_t index = 0U; index < observations.observation_count; ++index) {
    ++receipt.cancellation_polls;
    if (cancelled(request)) return PresentationWitnessStatusV1::Cancelled;
    const auto &observation = observations.observations[index];
    const auto &packet = packets.packets[index];
    if (packet.packet_id != observation.packet_id)
      return PresentationWitnessStatusV1::InvalidObservationSeal;
    auto final_medium_id = packet.medium_id;
    while (interaction_index < interactions.interaction_count &&
           interactions.interactions[interaction_index].packet_id ==
               packet.packet_id) {
      const auto &boundary = context.boundaries[
          interactions.interactions[interaction_index].boundary_index];
      if (boundary.kind == wave::BoundaryKindV1::Refractor ||
          boundary.kind == wave::BoundaryKindV1::Portal ||
          boundary.kind == wave::BoundaryKindV1::Seam)
        final_medium_id = boundary.medium_after_id;
      ++interaction_index;
    }
    const auto *material =
        final_medium_id == 0U ? nullptr : find_material(context, final_medium_id);
    if (final_medium_id != 0U &&
        (material == nullptr || !valid_medium(material->kind) ||
         material->material_id == 0U || material->material_head == 0U ||
         material->canonical_digest == 0U ||
         material->field_head != context.field.field_head ||
         material->dimension != dimension))
      return PresentationWitnessStatusV1::InvalidMaterialBinding;
    const auto observation_status =
        validate_observation(context, observation, material, previous_packet_id);
    if (observation_status != PresentationWitnessStatusV1::ProposalReady)
      return observation_status;
    previous_packet_id = observation.packet_id;

    auto &descriptor = candidate.descriptors[index];
    descriptor.packet_id = observation.packet_id;
    descriptor.source_event_id = observation.source_event_id;
    descriptor.observation_tick = request.observation_tick;
    descriptor.canonical_snapshot_hash = request.canonical_snapshot_hash;
    descriptor.wave_kind = observation.kind;
    descriptor.dimension = dimension;
    descriptor.wave_flags = observation.flags;
    descriptor.active_axis_mask = axis_mask;
    descriptor.law_head = context.law.law_head;
    descriptor.law_digest = context.law.canonical_digest;
    descriptor.field_head = context.field.field_head;
    descriptor.field_digest = context.field.canonical_digest;
    descriptor.material_id = material == nullptr ? 0U : material->material_id;
    descriptor.material_head = material == nullptr ? 0U : material->material_head;
    descriptor.material_digest =
        material == nullptr ? 0U : material->canonical_digest;
    descriptor.medium_kind = material == nullptr ? wave::MediumKindV1::Vacuum
                                                  : material->kind;
    descriptor.mobius_identity = request.mobius.mobius_identity;
    descriptor.mobius_binding_digest = request.mobius.binding_digest;

    descriptor.color.spectral_identity = request.mobius.spectral_identity;
    descriptor.color.spatial_identity = request.mobius.spatial_identity;
    descriptor.color.spectral_seed = derive(
        request.mobius.video_spectral_seed, kVideoSpectralTag,
        observation.packet_id);
    descriptor.color.spatial_seed = derive(
        request.mobius.video_spatial_seed, kVideoSpatialTag,
        observation.packet_id);
    descriptor.color.observed_frequency_q24 =
        observation.observed_frequency_q24;
    descriptor.color.radiance_q24 = observation.observed_radiance_q24;
    descriptor.color.mobius_phase_q32 = static_cast<std::uint32_t>(
        descriptor.color.spatial_seed ^ (descriptor.color.spectral_seed >> 32U));
    descriptor.color.spectral_band = static_cast<std::uint16_t>(
        (static_cast<std::uint64_t>(observation.observed_frequency_q24) >> 16U) &
        UINT16_MAX);

    descriptor.particle.kind =
        observation.kind == wave::WaveKindV1::PhotonLikeRadiance
            ? ParticlePresentationKindV1::PhotonTrace
            : ParticlePresentationKindV1::PhononDisturbance;
    descriptor.particle.arrived = is_arrived(observation.flags) ? 1U : 0U;
    descriptor.particle.active_axis_mask = axis_mask;
    descriptor.particle.particle_identity =
        derive(request.mobius.mobius_identity, kParticleTag,
               observation.packet_id);
    descriptor.particle.intensity_q24 =
        observation.kind == wave::WaveKindV1::PhotonLikeRadiance
            ? observation.observed_radiance_q24
            : observation.observed_pressure_q24;
    descriptor.particle.position = observation.arrival_position;
    descriptor.particle.direction = observation.arrival_direction;

    descriptor.audio.spectral_seed = derive(
        request.mobius.audio_spectral_seed, kAudioSpectralTag,
        observation.packet_id);
    descriptor.audio.spatial_seed = derive(
        request.mobius.audio_spatial_seed, kAudioSpatialTag,
        observation.packet_id);
    descriptor.audio.medium_identity =
        material == nullptr ? 0U : material->material_id;
    descriptor.audio.observed_frequency_q24 =
        observation.observed_frequency_q24;
    descriptor.audio.pressure_q24 = observation.observed_pressure_q24;
    descriptor.audio.physical_acoustic =
        observation.kind == wave::WaveKindV1::PhononLikePressure ? 1U : 0U;
    descriptor.audio.accessibility_sonification_only =
        observation.kind == wave::WaveKindV1::PhotonLikeRadiance ? 1U : 0U;

    descriptor.accessibility.shape_identity =
        derive(observation.source_event_id, kShapeTag, observation.packet_id);
    descriptor.accessibility.pattern_identity =
        derive(observation.source_event_id, kPatternTag, observation.packet_id);
    descriptor.accessibility.text_identity =
        derive(observation.source_event_id, kTextTag, observation.packet_id);
    descriptor.accessibility.haptic_identity =
        derive(observation.source_event_id, kHapticTag, observation.packet_id);
    descriptor.descriptor_digest =
        compute_phenomenon_descriptor_digest_v1(descriptor);

    if (observation.kind == wave::WaveKindV1::PhotonLikeRadiance)
      ++receipt.photon_count;
    else
      ++receipt.phonon_count;
    if (is_arrived(observation.flags)) ++receipt.arrived_count;
  }

  candidate.descriptor_count = observations.observation_count;
  receipt.descriptor_count = candidate.descriptor_count;
  receipt.proposal_digest =
      compute_unverified_phenomenon_proposal_digest_v1(candidate);
  if (cancelled(request)) return PresentationWitnessStatusV1::Cancelled;
  output = candidate;
  return PresentationWitnessStatusV1::ProposalReady;
}

PresentationWitnessStatusV1 build_phenomenon_presentation_witness_v1(
    const PhenomenonPresentationProposalRequestV1 &request) noexcept {
  static_cast<void>(request);
  return PresentationWitnessStatusV1::MissingMobiusAdmission;
}

static_assert(
    std::is_trivially_copyable_v<UnverifiedMobiusPresentationProposalV1>);
static_assert(std::is_trivially_copyable_v<
              UnverifiedPhenomenonPresentationProposalV1>);

} // namespace latticewake::presentation::phenomena::v1
