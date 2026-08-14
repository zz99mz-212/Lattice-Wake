#include "audio/runtime/acoustic_v2/acoustic_transport_adapter_v1.hpp"

#include <cstring>
#include <limits>
#include <type_traits>

namespace latticewake::audio::runtime::acoustic_v2 {
namespace {

bool all_zero(const std::array<std::uint8_t, 7>& value) noexcept {
  for (const auto byte : value)
    if (byte != 0U) return false;
  return true;
}

bool all_zero(const std::array<std::uint8_t, 6>& value) noexcept {
  for (const auto byte : value)
    if (byte != 0U) return false;
  return true;
}

bool cancelled(const AcousticTransportAdapterControlV1& control,
               std::uint64_t& polls) noexcept {
  ++polls;
  return control.cancellation_requested != nullptr &&
         control.cancellation_requested->load(std::memory_order_relaxed);
}

bool charge(std::uint64_t maximum, std::uint64_t& work) noexcept {
  if (work == std::numeric_limits<std::uint64_t>::max()) return false;
  ++work;
  return work <= maximum;
}

bool add_checked(std::uint64_t left, std::uint64_t right,
                 std::uint64_t& result) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  result = left + right;
  return true;
}

const acoustic::MediumTransportV2* find_medium(
    const acoustic::AcousticTransportContextV2& context,
    std::uint64_t medium_id) noexcept {
  for (std::size_t index = 0; index < context.medium_count; ++index) {
    if (context.media[index].medium_id == medium_id) return &context.media[index];
  }
  return nullptr;
}

bool valid_direction(const acoustic::VecQ32V2& direction,
                     std::uint8_t dimension) noexcept {
  std::size_t components = 0;
  for (std::size_t axis = 0; axis < acoustic::kMaximumAxesV2; ++axis) {
    const auto component = direction.component[axis];
    if (axis >= dimension && component != 0) return false;
    if (component != 0) {
      if (component != static_cast<std::int64_t>(acoustic::kQ32OneV2) &&
          component != -static_cast<std::int64_t>(acoustic::kQ32OneV2))
        return false;
      ++components;
    }
  }
  return components == 1U;
}

bool energy_conserved(const acoustic::AcousticBandObservationV2& observation) noexcept {
  std::uint64_t total = observation.received_energy_q32;
  return add_checked(total, observation.absorbed_energy_q32, total) &&
         add_checked(total, observation.reflected_energy_q32, total) &&
         add_checked(total, observation.scattered_energy_q32, total) &&
         add_checked(total, observation.diffracted_energy_q32, total) &&
         total == observation.emitted_energy_q32;
}

bool same_vec(const acoustic::VecQ32V2& left,
              const acoustic::VecQ32V2& right) noexcept {
  for (std::size_t index = 0; index < acoustic::kMaximumAxesV2; ++index)
    if (left.component[index] != right.component[index]) return false;
  return true;
}

bool same_observation(const acoustic::AcousticBandObservationV2& left,
                      const acoustic::AcousticBandObservationV2& right) noexcept {
  return left.path_id == right.path_id && left.band_id == right.band_id &&
         left.reserved == right.reserved &&
         left.emitted_energy_q32 == right.emitted_energy_q32 &&
         left.received_energy_q32 == right.received_energy_q32 &&
         left.absorbed_energy_q32 == right.absorbed_energy_q32 &&
         left.reflected_energy_q32 == right.reflected_energy_q32 &&
         left.scattered_energy_q32 == right.scattered_energy_q32 &&
         left.diffracted_energy_q32 == right.diffracted_energy_q32 &&
         left.universe_delay_attoseconds == right.universe_delay_attoseconds &&
         left.observer_proper_delay_attoseconds == right.observer_proper_delay_attoseconds &&
         left.observed_frequency_q32 == right.observed_frequency_q32 &&
         left.observed_phase_turns_q32 == right.observed_phase_turns_q32 &&
         same_vec(left.arrival_direction, right.arrival_direction);
}

bool same_receipt(const acoustic::AcousticTransportReceiptV2& left,
                  const acoustic::AcousticTransportReceiptV2& right) noexcept {
  return left.status == right.status && left.context_digest == right.context_digest &&
         left.path_count == right.path_count &&
         left.observation_count == right.observation_count &&
         left.step_count == right.step_count && left.work_units == right.work_units &&
         left.cancellation_polls == right.cancellation_polls &&
         left.observation_digest == right.observation_digest;
}

bool same_batch(const acoustic::AcousticObservationBatchV2& left,
                const acoustic::AcousticObservationBatchV2& right) noexcept {
  if (left.observation_count != right.observation_count ||
      !same_receipt(left.receipt, right.receipt))
    return false;
  for (std::size_t index = 0; index < left.reserved.size(); ++index)
    if (left.reserved[index] != right.reserved[index]) return false;
  for (std::size_t index = 0; index < left.observation_count; ++index)
    if (!same_observation(left.observations[index], right.observations[index]))
      return false;
  return true;
}

void clear_transaction(AcousticTransportAdapterOutputV1& value) noexcept {
  // Reset in caller-owned storage one bounded descriptor at a time.  A whole
  // aggregate value-initialization is intentionally avoided: Clang can create
  // a full 78-KiB temporary for that otherwise innocuous expression.
  value.descriptor_count = 0;
  value.reserved.fill(0U);
  value.descriptors.fill(SpatialAcousticTransportDescriptorV1{});
  value.receipt = {};
}

AcousticTransportAdapterStatusV1 validate_input_shape(
    const AcousticTransportAdapterInputV1& input,
    const TrustedObservationAuthorityV1& authority) noexcept {
  if (authority.contract_version != kAcousticTransportAdapterVersionV1 ||
      authority.reserved != 0U || authority.immutable_authority == nullptr ||
      authority.verify == nullptr)
    return AcousticTransportAdapterStatusV1::MissingTrustedAuthority;
  if (input.context == nullptr || input.acoustic_admission == nullptr ||
      input.emission == nullptr || input.paths == nullptr ||
      input.observations == nullptr)
    return AcousticTransportAdapterStatusV1::InvalidWitness;
  const auto& wave = input.wave;
  if (wave.contract_version != kAcousticTransportAdapterVersionV1)
    return AcousticTransportAdapterStatusV1::UnsupportedVersion;
  if (wave.structure_size != sizeof(AdmittedWaveObservationV1) ||
      !all_zero(wave.reserved) || wave.observation_receipt_id == 0U ||
      wave.observation_authority_receipt_id == 0U ||
      wave.observation_authority_digest == 0U || wave.source_snapshot_id == 0U ||
      wave.context_digest == 0U || wave.acoustic_admission_digest == 0U ||
      wave.observation_digest == 0U)
    return AcousticTransportAdapterStatusV1::InvalidWitness;
  if (wave.carrier == UniverseCarrierV1::Photon)
    return AcousticTransportAdapterStatusV1::PhotonNotAccepted;
  if (wave.carrier != UniverseCarrierV1::Phonon)
    return AcousticTransportAdapterStatusV1::InvalidWitness;
  if (!all_zero(input.accessibility.reserved))
    return AcousticTransportAdapterStatusV1::InvalidWitness;
  if (!input.accessibility.spatialization_available &&
      (!input.accessibility.audio_first_enabled || input.accessibility.caption_id == 0U ||
       input.accessibility.visual_cue_id == 0U ||
       input.accessibility.haptic_pattern_id == 0U))
    return AcousticTransportAdapterStatusV1::MissingAccessibilityEquivalent;
  return AcousticTransportAdapterStatusV1::Ready;
}

}  // namespace

AcousticTransportAdapterStatusV1 build_acoustic_transport_descriptors_v1(
    const AcousticTransportAdapterInputV1& input,
    const TrustedObservationAuthorityV1& trusted_authority,
    const AcousticTransportAdapterControlV1& control,
    AcousticTransportAdapterScratchV1 scratch,
    AcousticTransportAdapterOutputV1& output) noexcept {
  const auto shape = validate_input_shape(input, trusted_authority);
  if (shape != AcousticTransportAdapterStatusV1::Ready) return shape;
  if (scratch.transport_bands == nullptr ||
      scratch.transport_band_capacity < input.context->law.band_count ||
      scratch.recomputed_observations == nullptr ||
      scratch.recomputed_observation_capacity < acoustic::kMaximumResultsV2 ||
      scratch.path_summaries == nullptr ||
      scratch.path_summary_capacity < acoustic::kMaximumPathsV2 ||
      scratch.transaction == nullptr || scratch.transaction == &output ||
      scratch.recomputed_observations == input.observations)
    return AcousticTransportAdapterStatusV1::InvalidWitness;
  std::uint64_t polls = 0;
  if (cancelled(control, polls)) return AcousticTransportAdapterStatusV1::Cancelled;

  const auto& context = *input.context;
  const auto& admission = *input.acoustic_admission;
  const auto& emission = *input.emission;
  const auto& paths = *input.paths;
  const auto& observations = *input.observations;
  acoustic::ContextAdmissionV2 expected{};
  if (acoustic::validate_context_v2(context, expected) != acoustic::AcousticStatusV2::Ready ||
      admission.status != acoustic::AcousticStatusV2::Ready ||
      admission.context_digest != expected.context_digest ||
      admission.law_head != expected.law_head || admission.metric_head != expected.metric_head ||
      admission.frame_head != expected.frame_head || admission.causal_head != expected.causal_head ||
      admission.admission_digest != expected.admission_digest ||
      input.wave.context_digest != context.context_digest ||
      input.wave.acoustic_admission_digest != admission.admission_digest ||
      input.wave.issued_tick != context.proper_time.epoch_tick ||
      input.wave.issued_tick != emission.emitted_tick)
    return AcousticTransportAdapterStatusV1::InvalidAcousticAdmission;
  if (observations.receipt.status != acoustic::AcousticStatusV2::Ready ||
      observations.receipt.context_digest != context.context_digest ||
      observations.receipt.observation_count != observations.observation_count ||
      observations.receipt.observation_digest != input.wave.observation_digest)
    return AcousticTransportAdapterStatusV1::InvalidObservation;

  const TrustedAdmissionRequestV1 request{.wave = &input.wave,
                                          .context = &context,
                                          .acoustic_admission = &admission,
                                          .emission = &emission,
                                          .paths = &paths,
                                          .observations = &observations};
  if (!trusted_authority.verify(trusted_authority.immutable_authority, request))
    return AcousticTransportAdapterStatusV1::RejectedByTrustedAuthority;

  // The injected verifier supplies trust provenance, but cannot substitute for
  // deterministic replay. Re-run the complete v2 reference with its original
  // emission/context/path inputs and compare every receipt and band field.
  const auto replay = acoustic::transport_acoustics_v2(
      context, admission, emission, paths,
      {.bands = scratch.transport_bands, .capacity = scratch.transport_band_capacity},
      {.cancellation_requested = control.cancellation_requested},
      *scratch.recomputed_observations);
  if (replay == acoustic::AcousticStatusV2::Cancelled)
    return AcousticTransportAdapterStatusV1::Cancelled;
  if (replay != acoustic::AcousticStatusV2::Ready ||
      !same_batch(*scratch.recomputed_observations, observations))
    return AcousticTransportAdapterStatusV1::TransportRevalidationFailed;
  // Explicit in-flight boundary: cancellation after v2 replay cannot commit a
  // descriptor transaction, even though replay itself completed successfully.
  if (control.pre_commit_cancellation_delegate != nullptr)
    control.pre_commit_cancellation_delegate(
        control.pre_commit_cancellation_context);
  if (cancelled(control, polls)) return AcousticTransportAdapterStatusV1::Cancelled;

  if (paths.path_count == 0U || paths.path_count > acoustic::kMaximumPathsV2 ||
      paths.step_count == 0U || paths.step_count > acoustic::kMaximumStepsV2 ||
      observations.observation_count !=
          static_cast<std::uint32_t>(paths.path_count * context.law.band_count))
    return AcousticTransportAdapterStatusV1::InvalidSparsePath;
  const std::uint64_t maximum = control.maximum_work_units == 0U
                                    ? kMaximumWorkUnitsV1
                                    : control.maximum_work_units;

  auto& candidate = *scratch.transaction;
  clear_transaction(candidate);
  candidate.receipt.observation_receipt_id = input.wave.observation_receipt_id;
  candidate.receipt.context_digest = context.context_digest;
  candidate.receipt.observation_digest = observations.receipt.observation_digest;
  candidate.receipt.path_count = paths.path_count;
  candidate.receipt.used_audio_first_scalar_fallback =
      !input.accessibility.spatialization_available;

  for (std::size_t index = 0; index < acoustic::kMaximumPathsV2; ++index)
    scratch.path_summaries[index] = {};
  std::uint32_t expected_first_step = 0;
  std::uint64_t previous_path_id = 0;
  std::uint64_t work = 0;
  for (std::size_t path_index = 0; path_index < paths.path_count; ++path_index) {
    if (cancelled(control, polls)) return AcousticTransportAdapterStatusV1::Cancelled;
    const auto& path = paths.paths[path_index];
    if (path.path_id == 0U || path.path_id <= previous_path_id ||
        path.source_node_id == 0U || path.observer_node_id == 0U ||
        path.path_provenance_receipt_id == 0U || path.step_count == 0U ||
        path.first_step != expected_first_step || path.first_step > paths.step_count ||
        path.step_count > paths.step_count - path.first_step)
      return AcousticTransportAdapterStatusV1::InvalidSparsePath;
    expected_first_step += path.step_count;
    previous_path_id = path.path_id;
    auto& summary = scratch.path_summaries[path_index];
    for (std::size_t local_step = 0; local_step < path.step_count; ++local_step) {
      const auto& step = paths.steps[static_cast<std::size_t>(path.first_step) + local_step];
      const auto* medium = find_medium(context, step.medium_id);
      if (medium == nullptr) return AcousticTransportAdapterStatusV1::MissingMedium;
      if (step.stable_order_key == 0U || step.distance_meters_q32 == 0U ||
          !valid_direction(step.direction, context.metric.dimension) ||
          !add_checked(summary.distance_q32, step.distance_meters_q32,
                       summary.distance_q32))
        return AcousticTransportAdapterStatusV1::InvalidSparsePath;
      if (local_step == 0U) {
        summary.source_medium_id = medium->medium_id;
        summary.source_material_evolution_receipt_id =
            medium->evolution.evolution_receipt_id;
        summary.source_decay_law_head = medium->evolution.decay_law_head;
        summary.source_decay_state_digest = medium->evolution.decay_state_digest;
        summary.source_material_age_attoseconds =
            medium->evolution.material_age_attoseconds;
      }
      summary.arrival_medium_id = medium->medium_id;
      summary.arrival_material_evolution_receipt_id =
          medium->evolution.evolution_receipt_id;
      summary.arrival_decay_law_head = medium->evolution.decay_law_head;
      summary.arrival_decay_state_digest = medium->evolution.decay_state_digest;
      summary.arrival_material_age_attoseconds =
          medium->evolution.material_age_attoseconds;
      if (step.interaction == acoustic::StepInteractionV2::MobiusSeam) {
        if (summary.half_twists == std::numeric_limits<std::uint8_t>::max())
          return AcousticTransportAdapterStatusV1::ArithmeticOverflow;
        ++summary.half_twists;
        summary.phase_conjugated = !summary.phase_conjugated;
      }
      for (std::size_t band = 0; band < context.law.band_count; ++band) {
        if (cancelled(control, polls)) return AcousticTransportAdapterStatusV1::Cancelled;
        if (!charge(maximum, work))
          return AcousticTransportAdapterStatusV1::WorkBudgetExceeded;
      }
    }
  }
  if (expected_first_step != paths.step_count)
    return AcousticTransportAdapterStatusV1::InvalidSparsePath;

  std::size_t observation_index = 0;
  for (std::size_t path_index = 0; path_index < paths.path_count; ++path_index) {
    const auto& path = paths.paths[path_index];
    const auto* source_medium =
        find_medium(context, scratch.path_summaries[path_index].source_medium_id);
    if (source_medium == nullptr) return AcousticTransportAdapterStatusV1::MissingMedium;
    for (std::size_t band = 0; band < context.law.band_count; ++band) {
      if (cancelled(control, polls)) return AcousticTransportAdapterStatusV1::Cancelled;
      if (observation_index >= observations.observation_count ||
          candidate.descriptor_count >= kMaximumDescriptorsV1)
        return AcousticTransportAdapterStatusV1::InvalidObservation;
      const auto& observation = observations.observations[observation_index++];
      if (observation.path_id != path.path_id ||
          observation.band_id != source_medium->bands[band].band_id ||
          !energy_conserved(observation))
        return !energy_conserved(observation)
                   ? AcousticTransportAdapterStatusV1::EnergyNotConserved
                   : AcousticTransportAdapterStatusV1::InvalidObservation;
      if (!charge(maximum, work))
        return AcousticTransportAdapterStatusV1::WorkBudgetExceeded;
      candidate.descriptors[candidate.descriptor_count++] = {
          .observation_receipt_id = input.wave.observation_receipt_id,
          .source_snapshot_id = input.wave.source_snapshot_id,
          .path_id = path.path_id,
          .source_node_id = path.source_node_id,
          .observer_node_id = path.observer_node_id,
          .source_medium_id = scratch.path_summaries[path_index].source_medium_id,
          .arrival_medium_id = scratch.path_summaries[path_index].arrival_medium_id,
          .source_material_evolution_receipt_id = scratch.path_summaries[path_index].source_material_evolution_receipt_id,
          .arrival_material_evolution_receipt_id = scratch.path_summaries[path_index].arrival_material_evolution_receipt_id,
          .source_decay_law_head = scratch.path_summaries[path_index].source_decay_law_head,
          .arrival_decay_law_head = scratch.path_summaries[path_index].arrival_decay_law_head,
          .source_decay_state_digest = scratch.path_summaries[path_index].source_decay_state_digest,
          .arrival_decay_state_digest = scratch.path_summaries[path_index].arrival_decay_state_digest,
          .source_material_age_attoseconds = scratch.path_summaries[path_index].source_material_age_attoseconds,
          .arrival_material_age_attoseconds = scratch.path_summaries[path_index].arrival_material_age_attoseconds,
          .proper_distance_meters_q32 = scratch.path_summaries[path_index].distance_q32,
          .universe_delay_attoseconds = observation.universe_delay_attoseconds,
          .observer_proper_delay_attoseconds = observation.observer_proper_delay_attoseconds,
          .received_energy_q32 = observation.received_energy_q32,
          .observed_frequency_q32 = observation.observed_frequency_q32,
          .band_id = observation.band_id,
          .dimension = context.metric.dimension,
          .carrier = UniverseCarrierV1::Phonon,
          .presentation = input.accessibility.spatialization_available
                              ? DescriptorPresentationV1::Spatial
                              : DescriptorPresentationV1::AudioFirstScalarFallback,
          .mobius_half_twist_count = scratch.path_summaries[path_index].half_twists,
          .spectral_phase_conjugated = scratch.path_summaries[path_index].phase_conjugated,
          .observed_phase_turns_q32 = observation.observed_phase_turns_q32,
          .arrival_direction = observation.arrival_direction,
          .caption_id = input.accessibility.caption_id,
          .visual_cue_id = input.accessibility.visual_cue_id,
          .haptic_pattern_id = input.accessibility.haptic_pattern_id,
      };
    }
  }
  if (observation_index != observations.observation_count)
    return AcousticTransportAdapterStatusV1::InvalidObservation;
  candidate.receipt.status = AcousticTransportAdapterStatusV1::Ready;
  candidate.receipt.descriptor_count = candidate.descriptor_count;
  candidate.receipt.work_units = work;
  candidate.receipt.cancellation_polls = polls;
  if (cancelled(control, polls)) return AcousticTransportAdapterStatusV1::Cancelled;
  candidate.receipt.cancellation_polls = polls;
  // Bytewise commit likewise avoids an aggregate assignment temporary.  The
  // output and transaction were verified distinct before any scratch writes.
  static_assert(std::is_trivially_copyable_v<AcousticTransportAdapterOutputV1>);
  std::memcpy(&output, &candidate, sizeof(output));
  return AcousticTransportAdapterStatusV1::Ready;
}

const char* acoustic_transport_adapter_status_name_v1(
    AcousticTransportAdapterStatusV1 status) noexcept {
  switch (status) {
  case AcousticTransportAdapterStatusV1::Ready: return "ready";
  case AcousticTransportAdapterStatusV1::Cancelled: return "cancelled";
  case AcousticTransportAdapterStatusV1::MissingTrustedAuthority: return "missing-trusted-authority";
  case AcousticTransportAdapterStatusV1::RejectedByTrustedAuthority: return "rejected-by-trusted-authority";
  case AcousticTransportAdapterStatusV1::UnsupportedVersion: return "unsupported-version";
  case AcousticTransportAdapterStatusV1::InvalidWitness: return "invalid-witness";
  case AcousticTransportAdapterStatusV1::PhotonNotAccepted: return "photon-not-accepted";
  case AcousticTransportAdapterStatusV1::InvalidAcousticAdmission: return "invalid-acoustic-admission";
  case AcousticTransportAdapterStatusV1::InvalidObservation: return "invalid-observation";
  case AcousticTransportAdapterStatusV1::TransportRevalidationFailed: return "transport-revalidation-failed";
  case AcousticTransportAdapterStatusV1::InvalidSparsePath: return "invalid-sparse-path";
  case AcousticTransportAdapterStatusV1::MissingMedium: return "missing-medium";
  case AcousticTransportAdapterStatusV1::EnergyNotConserved: return "energy-not-conserved";
  case AcousticTransportAdapterStatusV1::WorkBudgetExceeded: return "work-budget-exceeded";
  case AcousticTransportAdapterStatusV1::MissingAccessibilityEquivalent: return "missing-accessibility-equivalent";
  case AcousticTransportAdapterStatusV1::ArithmeticOverflow: return "arithmetic-overflow";
  }
  return "unknown";
}

}  // namespace latticewake::audio::runtime::acoustic_v2
