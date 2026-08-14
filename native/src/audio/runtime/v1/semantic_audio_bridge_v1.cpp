#include "audio/runtime/v1/semantic_audio_bridge_v1.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace latticewake::audio::runtime::v1 {
namespace {

using codec::lsc::v2::AudioDescriptor;
using spatial::CueKindV1;
using spatial::RenderInputV1;
using spatial::SourceRecordV1;

constexpr std::size_t kCodecObjectCapacity = 8U;
constexpr std::uint64_t kDefaultWorkBudget = 16'384U;
constexpr std::uint32_t kMinimumAudibleCarrierMillihz = 250'000U;
constexpr std::uint32_t kMaximumAudibleCarrierMillihz = 4'000'000U;

[[nodiscard]] constexpr std::uint16_t dimension_mask(
    std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

[[nodiscard]] constexpr bool valid_kind(SemanticProjectionKindV1 kind) noexcept {
  return kind >= SemanticProjectionKindV1::AxisThreat &&
         kind <= SemanticProjectionKindV1::Weather;
}

[[nodiscard]] constexpr bool valid_role(SemanticRoleV1 role) noexcept {
  return role <= SemanticRoleV1::FactionAgent;
}

[[nodiscard]] constexpr bool valid_ability_slot(AbilitySlotV1 slot) noexcept {
  return slot <= AbilitySlotV1::F;
}

[[nodiscard]] constexpr bool active_ability_slot(AbilitySlotV1 slot) noexcept {
  return slot >= AbilitySlotV1::Q && slot <= AbilitySlotV1::R;
}

[[nodiscard]] constexpr bool consumable_slot(AbilitySlotV1 slot) noexcept {
  return slot == AbilitySlotV1::D || slot == AbilitySlotV1::F;
}

[[nodiscard]] constexpr bool valid_boss_phase(BossPhaseV1 phase) noexcept {
  return phase <= BossPhaseV1::Defeated;
}

[[nodiscard]] constexpr bool valid_time_basis(TimeBasisV1 basis) noexcept {
  return basis == TimeBasisV1::Universe || basis == TimeBasisV1::Proper;
}

[[nodiscard]] constexpr bool is_hidden_axis_kind(
    SemanticProjectionKindV1 kind) noexcept {
  return kind == SemanticProjectionKindV1::AxisThreat ||
         kind == SemanticProjectionKindV1::EnemyChampion ||
         kind == SemanticProjectionKindV1::Echo ||
         kind == SemanticProjectionKindV1::BossTelegraph ||
         kind == SemanticProjectionKindV1::BossPhase;
}

[[nodiscard]] constexpr bool valid_device(
    const spatial::DeviceFormatV1 &device) noexcept {
  return device.device_generation != 0 &&
         device.sample_rate >= spatial::kMinimumSampleRate &&
         device.sample_rate <= spatial::kMaximumSampleRate && device.frames != 0 &&
         device.frames <= spatial::kMaximumFramesPerBlock &&
         device.voice_budget != 0 &&
         device.voice_budget <= spatial::kMaximumRenderedVoices &&
         spatial::channel_count(device.layout) != 0;
}

[[nodiscard]] constexpr bool valid_format_shape(
    const SemanticAudioFormatWitnessV1 &format, std::uint8_t dimension) noexcept {
  const auto &metadata = format.topology;
  return valid_device(format.device) &&
         metadata.sample_rate_hz == format.device.sample_rate &&
         metadata.time_bin_count == format.device.frames &&
         (metadata.hidden_axis_signature_mask & ~dimension_mask(dimension)) == 0;
}

[[nodiscard]] SemanticAudioStatusV1 poll_control(
    const SemanticAudioBuildControlV1 &control) noexcept {
  if (control.cancellation_requested != nullptr &&
      control.cancellation_requested->load(std::memory_order_relaxed)) {
    return SemanticAudioStatusV1::Cancelled;
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    return SemanticAudioStatusV1::DeadlineExceeded;
  }
  return SemanticAudioStatusV1::Ready;
}

[[nodiscard]] bool checked_work(std::size_t event_count, std::uint8_t dimension,
                                std::uint16_t frames,
                                std::uint64_t &validation_work,
                                std::uint64_t &pcm_work,
                                std::uint64_t &work) noexcept {
  const auto per_event = static_cast<std::uint64_t>(dimension) + 1U;
  if (event_count != 0 &&
      per_event > std::numeric_limits<std::uint64_t>::max() / event_count) {
    return false;
  }
  validation_work = static_cast<std::uint64_t>(dimension) +
                    static_cast<std::uint64_t>(event_count) * per_event;
  if (event_count != 0 &&
      static_cast<std::uint64_t>(frames) >
          std::numeric_limits<std::uint64_t>::max() / event_count) {
    return false;
  }
  pcm_work = static_cast<std::uint64_t>(event_count) * frames;
  if (pcm_work > std::numeric_limits<std::uint64_t>::max() - validation_work) {
    return false;
  }
  work = validation_work + pcm_work;
  return true;
}

[[nodiscard]] bool coordinates_are_disclosed(
    const std::array<std::int32_t, kMaximumSemanticAxesV1> &coordinates,
    std::uint16_t known_axis_mask, std::uint8_t dimension) noexcept {
  for (std::size_t axis = 0; axis < kMaximumSemanticAxesV1; ++axis) {
    const bool in_dimension = axis < dimension;
    const bool disclosed =
        in_dimension &&
        (known_axis_mask & static_cast<std::uint16_t>(UINT16_C(1) << axis)) != 0;
    if (!disclosed && coordinates[axis] != 0) return false;
  }
  return true;
}

[[nodiscard]] SemanticAudioStatusV1 validate_topology_format(
    const SemanticProjectionHeaderV1 &header, std::uint8_t object_count,
    std::uint8_t rendered_voice_count, std::uint8_t critical_count,
    std::uint16_t disclosed_hidden_mask,
    std::uint64_t &metadata_hash) noexcept {
  const auto &metadata = header.format.topology;
  if (!valid_format_shape(header.format, header.dimension) ||
      metadata.frequency_bin_count < 3U ||
      metadata.object_count != object_count ||
      metadata.rendered_voice_count != rendered_voice_count ||
      metadata.accessibility_critical_cue_count != critical_count ||
      metadata.hidden_axis_signature_mask != disclosed_hidden_mask) {
    return SemanticAudioStatusV1::CodecDescriptorUnrepresentable;
  }

  using codec::mobius::OrientationV1;
  using codec::mobius::PhasePolicyV1;
  using codec::mobius::TopologyV1;
  if (metadata.topology == TopologyV1::Planar) {
    if (metadata.half_twist_enabled ||
        metadata.frequency_orientation_at_seam != OrientationV1::Normal ||
        metadata.phase_policy != PhasePolicyV1::PreserveComplex ||
        metadata.seam_phase_turn_q31 != 0) {
      return SemanticAudioStatusV1::CodecDescriptorUnrepresentable;
    }
  } else if (metadata.topology == TopologyV1::Mobius) {
    if (!metadata.half_twist_enabled ||
        metadata.frequency_orientation_at_seam != OrientationV1::Reflected ||
        metadata.phase_policy != PhasePolicyV1::ConjugateOnTwist ||
        metadata.seam_phase_turn_q31 != 0) {
      return SemanticAudioStatusV1::CodecDescriptorUnrepresentable;
    }
  } else {
    return SemanticAudioStatusV1::CodecDescriptorUnrepresentable;
  }

  std::uint64_t candidate_hash = 0;
  if (codec::mobius::validate_audio_metadata(metadata, candidate_hash) !=
          codec::mobius::ErrorV1::None ||
      candidate_hash == 0) {
    return SemanticAudioStatusV1::CodecDescriptorUnrepresentable;
  }
  metadata_hash = candidate_hash;
  return SemanticAudioStatusV1::Ready;
}

[[nodiscard]] bool axis_identity_is_disclosed(
    const SemanticProjectionHeaderV1 &header,
    const SemanticEventWitnessV1 &event) noexcept {
  if (event.position.known_hidden_axis_mask == 0 || event.hidden_axis_id == 0) {
    return false;
  }
  for (std::size_t axis = 0; axis < header.dimension; ++axis) {
    const auto bit = static_cast<std::uint16_t>(UINT16_C(1) << axis);
    if ((event.position.known_hidden_axis_mask & bit) != 0 &&
        header.axes[axis].axis_id == event.hidden_axis_id) {
      return event.hidden_axis_tone_millihz ==
                 header.axes[axis].tone_millihz &&
             event.hidden_axis_haptic_period_ms ==
                 header.axes[axis].haptic_period_ms;
    }
  }
  return false;
}

[[nodiscard]] SemanticAudioStatusV1 validate_event(
    const SemanticProjectionHeaderV1 &header,
    const SemanticEventWitnessV1 &event) noexcept {
  const auto mask = dimension_mask(header.dimension);
  if (event.source_id == 0 || event.event_sequence == 0 ||
      event.content_identity == 0 ||
      !valid_kind(event.kind) || !valid_role(event.role) ||
      !valid_ability_slot(event.ability_slot) || !valid_boss_phase(event.boss_phase) ||
      !valid_time_basis(event.time_basis) || event.priority == 0 ||
      event.direct_gain_q15 == 0 ||
      event.occlusion_basis_points > 10'000U ||
      event.weather_absorption_basis_points > 10'000U ||
      event.portal_wet_basis_points > 10'000U ||
      event.bleed_intensity_basis_points > 10'000U ||
      (event.position.known_axis_mask & ~mask) != 0 ||
      (event.position.hidden_axis_mask & ~mask) != 0 ||
      (event.position.known_hidden_axis_mask & ~mask) != 0 ||
      (event.position.known_hidden_axis_mask &
       ~event.position.hidden_axis_mask) != 0 ||
      (event.position.known_hidden_axis_mask &
       ~event.position.known_axis_mask) != 0 ||
      event.position.known_axis_mask == 0 ||
      !coordinates_are_disclosed(event.position.position_q16,
                                  event.position.known_axis_mask,
                                  header.dimension)) {
    return SemanticAudioStatusV1::InvalidWitness;
  }
  if ((event.position.known_axis_mask & ~header.listener_known_axis_mask) != 0 ||
      (event.position.known_hidden_axis_mask &
       (static_cast<std::uint16_t>(UINT16_C(1) << header.visible_axis[0]) |
        static_cast<std::uint16_t>(UINT16_C(1) << header.visible_axis[1]) |
        static_cast<std::uint16_t>(UINT16_C(1) << header.visible_axis[2]))) != 0 ||
      event.causal_delay_frames > header.format.device.frames) {
    return SemanticAudioStatusV1::InvalidWitness;
  }
  if (event.accessibility_critical &&
      (event.caption_id == 0 || event.visual_cue_id == 0 ||
       event.haptic_pattern_id == 0)) {
    return SemanticAudioStatusV1::MissingCriticalEquivalent;
  }
  if (is_hidden_axis_kind(event.kind) &&
      !axis_identity_is_disclosed(header, event)) {
    return SemanticAudioStatusV1::InvalidWitness;
  }
  if (is_hidden_axis_kind(event.kind)) {
    const auto carrier = static_cast<std::uint64_t>(
        event.hidden_axis_tone_millihz);
    const auto sample_rate_millihz =
        static_cast<std::uint64_t>(header.format.device.sample_rate) * 1'000U;
    if (carrier < kMinimumAudibleCarrierMillihz ||
        carrier > kMaximumAudibleCarrierMillihz ||
        carrier * 2U >= sample_rate_millihz ||
        carrier * header.format.device.frames < sample_rate_millihz) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
  }

  switch (event.kind) {
  case SemanticProjectionKindV1::AxisThreat:
    if (event.role != SemanticRoleV1::OrdinaryEnemy &&
        event.role != SemanticRoleV1::EnemyChampion &&
        event.role != SemanticRoleV1::Echo &&
        event.role != SemanticRoleV1::BossComponent) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::PortalDestination:
    if (event.portal_destination_signature == 0) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::CausalArrival:
    if (event.causal_delay_frames == 0) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::TeammateStatus:
    if (event.role != SemanticRoleV1::Wayfarer &&
        event.role != SemanticRoleV1::AlliedChampion) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::Champion:
    if (event.role != SemanticRoleV1::Wayfarer &&
        event.role != SemanticRoleV1::AlliedChampion) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::EnemyChampion:
    if (event.role != SemanticRoleV1::EnemyChampion) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::Echo:
    if (event.role != SemanticRoleV1::Echo) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::BossTelegraph:
  case SemanticProjectionKindV1::BossPhase:
    if (event.role != SemanticRoleV1::BossComponent ||
        event.boss_phase == BossPhaseV1::None) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::Bleed:
    if (event.bleed_intensity_basis_points == 0) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::Ability:
    if (event.content_identity == 0 || !active_ability_slot(event.ability_slot)) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::Consumable:
    if (event.content_identity == 0 || !consumable_slot(event.ability_slot)) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  case SemanticProjectionKindV1::Fountain:
  case SemanticProjectionKindV1::Weather:
    if (event.content_identity == 0) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    break;
  }
  return SemanticAudioStatusV1::Ready;
}

[[nodiscard]] SemanticAudioStatusV1 validate_header(
    const SemanticProjectionHeaderV1 &header, std::uint8_t expected_dimension,
    const SemanticAudioBuildControlV1 &control, std::uint64_t &work,
    std::uint64_t &validation_work, std::uint64_t &pcm_work,
    std::uint64_t &metadata_hash, std::uint64_t &cancellation_polls,
    std::uint16_t &critical_count) noexcept {
  if (header.version != kSemanticAudioBridgeVersionV1 ||
      header.structure_size != sizeof(SemanticProjectionHeaderV1) ||
      header.source_generation == 0 || header.simulation_tick == 0 ||
      header.canonical_state_hash == 0 || header.schema_id == 0 ||
      header.listener_actor_id == 0 || header.content_identity == 0 ||
      header.dimension != expected_dimension ||
      header.event_count > kMaximumSemanticEventsV1 ||
      !valid_format_shape(header.format, expected_dimension)) {
    return header.dimension == expected_dimension
               ? SemanticAudioStatusV1::InvalidWitness
               : SemanticAudioStatusV1::UnsupportedDimension;
  }

  const auto mask = dimension_mask(expected_dimension);
  if ((header.listener_known_axis_mask & ~mask) != 0 ||
      header.listener_known_axis_mask == 0 ||
      !coordinates_are_disclosed(header.listener_position_q16,
                                  header.listener_known_axis_mask,
                                  expected_dimension)) {
    return SemanticAudioStatusV1::InvalidWitness;
  }
  for (std::size_t visible = 0; visible < 3; ++visible) {
    if (header.visible_axis[visible] >= expected_dimension ||
        (header.visible_sign[visible] != -1 &&
         header.visible_sign[visible] != 1) ||
        (header.listener_known_axis_mask &
         static_cast<std::uint16_t>(UINT16_C(1)
                                    << header.visible_axis[visible])) == 0) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
    for (std::size_t prior = 0; prior < visible; ++prior) {
      if (header.visible_axis[prior] == header.visible_axis[visible]) {
        return SemanticAudioStatusV1::InvalidWitness;
      }
    }
  }
  for (std::size_t axis = 0; axis < expected_dimension; ++axis) {
    const auto &signature = header.axes[axis];
    if (signature.axis_id == 0 || signature.tone_millihz == 0 ||
        signature.haptic_period_ms == 0) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
  }
  for (std::size_t axis = expected_dimension; axis < kMaximumSemanticAxesV1;
       ++axis) {
    if (!(header.axes[axis] == SemanticAxisWitnessV1{} ||
          (header.axes[axis].axis_id == 0 &&
           header.axes[axis].tone_millihz == 0 &&
           header.axes[axis].interval_millicents == 0 &&
           header.axes[axis].haptic_period_ms == 0))) {
      return SemanticAudioStatusV1::InvalidWitness;
    }
  }

  if (!checked_work(header.event_count, expected_dimension,
                    header.format.device.frames, validation_work, pcm_work,
                    work)) {
    return SemanticAudioStatusV1::WorkBudgetExceeded;
  }
  const auto budget = control.work_budget == 0 ? kDefaultWorkBudget
                                               : control.work_budget;
  if (work > budget) {
    return SemanticAudioStatusV1::WorkBudgetExceeded;
  }
  critical_count = 0;
  std::uint16_t disclosed_hidden_mask = 0;
  for (std::size_t index = 0; index < header.event_count; ++index) {
    ++cancellation_polls;
    const auto control_status = poll_control(control);
    if (control_status != SemanticAudioStatusV1::Ready) return control_status;
    const auto event_status = validate_event(header, header.events[index]);
    if (event_status != SemanticAudioStatusV1::Ready) return event_status;
    if (header.events[index].accessibility_critical) {
      if (critical_count == std::numeric_limits<std::uint16_t>::max()) {
        return SemanticAudioStatusV1::CodecDescriptorUnrepresentable;
      }
      ++critical_count;
    }
    disclosed_hidden_mask = static_cast<std::uint16_t>(
        disclosed_hidden_mask |
        header.events[index].position.known_hidden_axis_mask);
  }
  if (critical_count > kCodecObjectCapacity) {
    // AUDD v1 can summarize eight objects.  Refusing a critical overflow is
    // preferable to emitting an accessibility cue that the codec cannot name.
    return SemanticAudioStatusV1::CodecDescriptorUnrepresentable;
  }
  const auto object_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(header.event_count, kCodecObjectCapacity));
  const auto rendered_voice_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(
          {header.event_count,
           static_cast<std::size_t>(header.format.device.voice_budget),
           spatial::kMaximumRenderedVoices}));
  return validate_topology_format(
      header, object_count, rendered_voice_count,
      static_cast<std::uint8_t>(critical_count), disclosed_hidden_mask,
      metadata_hash);
}

[[nodiscard]] CueKindV1 cue_kind(SemanticProjectionKindV1 kind,
                                 SemanticRoleV1 role) noexcept {
  switch (kind) {
  case SemanticProjectionKindV1::PortalDestination:
    return CueKindV1::PortalDestination;
  case SemanticProjectionKindV1::CausalArrival:
    return CueKindV1::CausalArrival;
  case SemanticProjectionKindV1::TeammateStatus:
  case SemanticProjectionKindV1::Champion:
    return CueKindV1::TeammateStatus;
  case SemanticProjectionKindV1::Weather:
    return CueKindV1::Weather;
  case SemanticProjectionKindV1::AxisThreat:
  case SemanticProjectionKindV1::EnemyChampion:
  case SemanticProjectionKindV1::Echo:
  case SemanticProjectionKindV1::BossTelegraph:
  case SemanticProjectionKindV1::BossPhase:
    return CueKindV1::HiddenAxisThreat;
  case SemanticProjectionKindV1::Bleed:
  case SemanticProjectionKindV1::Ability:
  case SemanticProjectionKindV1::Consumable:
  case SemanticProjectionKindV1::Fountain:
    return role == SemanticRoleV1::Wayfarer ||
                   role == SemanticRoleV1::AlliedChampion
               ? CueKindV1::TeammateStatus
               : CueKindV1::World;
  }
  return CueKindV1::World;
}

[[nodiscard]] SemanticAudioStatusV1 fill_safe_pcm(
    const SemanticProjectionHeaderV1 &header,
    const SemanticEventWitnessV1 &event,
    const SemanticAudioBuildControlV1 &control,
    std::uint64_t &cancellation_polls, SourceRecordV1 &source) noexcept {
  const bool hidden_carrier = is_hidden_axis_kind(event.kind);
  const auto sample_rate_millihz =
      static_cast<std::uint64_t>(header.format.device.sample_rate) * 1'000U;
  for (std::size_t frame = 0; frame < source.frame_count; ++frame) {
    ++cancellation_polls;
    const auto control_status = poll_control(control);
    if (control_status != SemanticAudioStatusV1::Ready) return control_status;
    if (hidden_carrier) {
      // Exact phase-accumulator square carrier.  Its frequency is the
      // disclosed axis witness, bounded to the accessible audible band and
      // admitted only when this block contains at least one full cycle.
      const auto phase =
          (static_cast<std::uint64_t>(frame) *
           event.hidden_axis_tone_millihz) %
          sample_rate_millihz;
      source.mono_samples[frame] =
          phase < sample_rate_millihz / 2U ? 0.25F : -0.25F;
    } else {
      // Non-axis events retain a bounded transient until authored material is
      // admitted by an asset consumer.  No content identity is synthesized.
      source.mono_samples[frame] =
          frame == 0 ? 0.55F : (frame == 1 ? -0.16F : 0.0F);
    }
  }
  return SemanticAudioStatusV1::Ready;
}

void fill_codec_descriptor(const SemanticProjectionHeaderV1 &header,
                           std::uint8_t object_count,
                           std::uint8_t rendered_voice_count,
                           std::uint8_t critical_count,
                           AudioDescriptor &descriptor) noexcept {
  const auto &metadata = header.format.topology;
  descriptor = {};
  descriptor.topology = metadata.topology == codec::mobius::TopologyV1::Mobius
                            ? codec::lsc::v2::Topology::Mobius
                            : codec::lsc::v2::Topology::Planar;
  descriptor.seam_orientation =
      metadata.frequency_orientation_at_seam ==
              codec::mobius::OrientationV1::Reflected
          ? codec::lsc::v2::Orientation::Reflected
          : codec::lsc::v2::Orientation::Normal;
  descriptor.phase_policy = static_cast<std::uint8_t>(metadata.phase_policy);
  descriptor.object_count = object_count;
  descriptor.rendered_voice_count = rendered_voice_count;
  descriptor.critical_cue_count = critical_count;
  descriptor.sample_rate_hz = metadata.sample_rate_hz;
  descriptor.time_bins = metadata.time_bin_count;
  descriptor.frequency_bins = metadata.frequency_bin_count;
  descriptor.spectral_basis_id = metadata.spectral_basis_identity;
  descriptor.spatial_basis_id = metadata.spatial_basis_identity;
  descriptor.object_layout_id = metadata.object_layout_identity;
  descriptor.seam_phase_turn_q31 = metadata.seam_phase_turn_q31;
  descriptor.hidden_axis_signature_mask =
      metadata.hidden_axis_signature_mask;
}

SemanticAudioStatusV1 build_from_header(
    const SemanticProjectionHeaderV1 &header, std::uint64_t roster_identity,
    const SemanticAudioBuildControlV1 &control,
    SemanticAudioBridgeOutputV1 &output) noexcept {
  std::uint64_t work = 0;
  std::uint64_t validation_work = 0;
  std::uint64_t pcm_work = 0;
  std::uint64_t metadata_hash = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint16_t critical_count = 0;
  const auto validation = validate_header(header, header.dimension, control,
                                          work, validation_work, pcm_work,
                                          metadata_hash, cancellation_polls,
                                          critical_count);
  if (validation != SemanticAudioStatusV1::Ready) return validation;

  SemanticAudioBridgeOutputV1 candidate{};
  candidate.receipt.witness_version = header.version;
  candidate.receipt.source_generation = header.source_generation;
  candidate.receipt.simulation_tick = header.simulation_tick;
  candidate.receipt.canonical_state_hash = header.canonical_state_hash;
  candidate.receipt.content_identity = header.content_identity;
  candidate.receipt.roster_identity = roster_identity;
  candidate.receipt.topology_metadata_hash = metadata_hash;
  candidate.receipt.work_units = work;
  candidate.receipt.validation_work_units = validation_work;
  candidate.receipt.pcm_frame_work_units = pcm_work;
  candidate.receipt.critical_event_count = critical_count;
  candidate.receipt.cpu_fallback = true;

  auto &input = candidate.spatial_input;
  input.contract_version = spatial::kSpatialAudioContractVersion;
  input.observation_generation = header.source_generation;
  input.listener.observation_generation = header.source_generation;
  input.listener.listener_id = header.listener_actor_id;
  input.listener.schema_id = header.schema_id;
  input.listener.dimension = header.dimension;
  input.listener.position_q16 = header.listener_position_q16;
  input.listener.known_axis_mask = header.listener_known_axis_mask;
  input.listener.visible_axis = header.visible_axis;
  input.listener.visible_sign = header.visible_sign;
  for (std::size_t axis = 0; axis < header.dimension; ++axis) {
    input.listener.axis_signatures[axis] = {
        .axis_id = header.axes[axis].axis_id,
        .tone_millihz = header.axes[axis].tone_millihz,
        .interval_millicents = header.axes[axis].interval_millicents,
        .haptic_period_ms = header.axes[axis].haptic_period_ms,
    };
  }
  input.device = header.format.device;
  input.acceleration = {};
  input.acceleration.backend = spatial::BackendV1::ScalarCpu;
  input.acceleration.contract_version = spatial::kSpatialAudioContractVersion;
  input.acceleration.quarantined = true;

  const auto object_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(header.event_count, kCodecObjectCapacity));
  const auto rendered_voice_count = static_cast<std::uint8_t>(std::min<std::size_t>(
      {header.event_count, static_cast<std::size_t>(header.format.device.voice_budget),
       spatial::kMaximumRenderedVoices}));
  fill_codec_descriptor(header, object_count, rendered_voice_count,
                        static_cast<std::uint8_t>(critical_count),
                        candidate.codec_audio);
  candidate.receipt.codec_object_count = object_count;
  candidate.receipt.rendered_voice_count = rendered_voice_count;
  candidate.receipt.codec_object_summary_bounded =
      header.event_count > kCodecObjectCapacity;

  for (std::size_t index = 0; index < header.event_count; ++index) {
    ++cancellation_polls;
    const auto control_status = poll_control(control);
    if (control_status != SemanticAudioStatusV1::Ready) return control_status;
    const auto &event = header.events[index];
    auto &semantic = candidate.events[index];
    semantic.source_id = event.source_id;
    semantic.event_sequence = event.event_sequence;
    semantic.kind = event.kind;
    semantic.role = event.role;
    semantic.ability_slot = event.ability_slot;
    semantic.boss_phase = event.boss_phase;
    semantic.time_basis = event.time_basis;
    semantic.priority = event.priority;
    semantic.accessibility_critical = event.accessibility_critical;
    semantic.content_identity = event.content_identity;
    semantic.roster_identity = roster_identity;
    semantic.caption_id = event.caption_id;
    semantic.visual_cue_id = event.visual_cue_id;
    semantic.haptic_pattern_id = event.haptic_pattern_id;
    semantic.portal_destination_signature = event.portal_destination_signature;
    semantic.hidden_axis_id = event.hidden_axis_id;
    semantic.bleed_intensity_basis_points = event.bleed_intensity_basis_points;
    semantic.disclosed_hidden_axis_mask =
        event.position.known_hidden_axis_mask;

    candidate.spatial_cue_identities[index] = {
        .source_id = event.source_id,
        .event_sequence = event.event_sequence,
        .projection_content_identity = header.content_identity,
        .event_content_identity = event.content_identity,
        .roster_identity = roster_identity,
    };

    auto &source = input.sources.sources[input.sources.source_count++];
    source.observation_generation = header.source_generation;
    source.source_id = event.source_id;
    source.event_sequence = event.event_sequence;
    source.kind = cue_kind(event.kind, event.role);
    source.priority = event.priority;
    source.accessibility_critical = event.accessibility_critical;
    source.caption_id = event.caption_id;
    source.visual_cue_id = event.visual_cue_id;
    source.haptic_pattern_id = event.haptic_pattern_id;
    source.position_q16 = event.position.position_q16;
    source.known_axis_mask = event.position.known_axis_mask;
    source.hidden_axis_mask = event.position.known_hidden_axis_mask;
    source.portal_destination_signature = event.portal_destination_signature;
    source.direct_gain_q15 = event.direct_gain_q15;
    source.occlusion_basis_points = event.occlusion_basis_points;
    source.weather_absorption_basis_points = event.weather_absorption_basis_points;
    source.portal_wet_basis_points = event.portal_wet_basis_points;
    source.causal_delay_frames = event.causal_delay_frames;
    source.frame_count = header.format.device.frames;
    const auto pcm_status = fill_safe_pcm(header, event, control,
                                          cancellation_polls, source);
    if (pcm_status != SemanticAudioStatusV1::Ready) return pcm_status;
    ++candidate.receipt.source_record_writes;
  }
  candidate.receipt.cancellation_polls = cancellation_polls;
  candidate.event_count = header.event_count;
  candidate.receipt.status = candidate.receipt.codec_object_summary_bounded
                                 ? SemanticAudioStatusV1::ReadyWithCodecObjectSummary
                                 : SemanticAudioStatusV1::Ready;
  output = candidate;
  return candidate.receipt.status;
}

}  // namespace

SemanticAudioStatusV1 build_d4_semantic_audio_v1(
    const D4SemanticProjectionWitnessV1 &witness,
    const SemanticAudioBuildControlV1 &control,
    SemanticAudioBridgeOutputV1 &output) noexcept {
  if (const auto status = poll_control(control);
      status != SemanticAudioStatusV1::Ready) {
    return status;
  }
  if (witness.projection.dimension != 4) {
    return SemanticAudioStatusV1::UnsupportedDimension;
  }
  return build_from_header(witness.projection, 0, control, output);
}

SemanticAudioStatusV1 build_mixed_seven_semantic_audio_v1(
    const MixedSevenSemanticProjectionWitnessV1 &witness,
    const SemanticAudioBuildControlV1 &control,
    SemanticAudioBridgeOutputV1 &output) noexcept {
  if (const auto status = poll_control(control);
      status != SemanticAudioStatusV1::Ready) {
    return status;
  }
  if (witness.projection.dimension != 7 || witness.roster_digest == 0 ||
      witness.campaign_generation == 0) {
    return witness.projection.dimension == 7
               ? SemanticAudioStatusV1::InvalidWitness
               : SemanticAudioStatusV1::UnsupportedDimension;
  }
  return build_from_header(witness.projection, witness.roster_digest, control,
                           output);
}

const char *semantic_audio_status_name_v1(SemanticAudioStatusV1 status) noexcept {
  switch (status) {
  case SemanticAudioStatusV1::Ready:
    return "ready";
  case SemanticAudioStatusV1::ReadyWithCodecObjectSummary:
    return "ready-with-codec-object-summary";
  case SemanticAudioStatusV1::Cancelled:
    return "cancelled";
  case SemanticAudioStatusV1::DeadlineExceeded:
    return "deadline-exceeded";
  case SemanticAudioStatusV1::WorkBudgetExceeded:
    return "work-budget-exceeded";
  case SemanticAudioStatusV1::InvalidWitness:
    return "invalid-witness";
  case SemanticAudioStatusV1::UnsupportedDimension:
    return "unsupported-dimension";
  case SemanticAudioStatusV1::SourceCapacityExceeded:
    return "source-capacity-exceeded";
  case SemanticAudioStatusV1::MissingCriticalEquivalent:
    return "missing-critical-equivalent";
  case SemanticAudioStatusV1::CodecDescriptorUnrepresentable:
    return "codec-descriptor-unrepresentable";
  }
  return "unknown";
}

}  // namespace latticewake::audio::runtime::v1
