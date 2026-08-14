#include "audio/runtime/acoustic_v2/acoustic_transport_adapter_v1.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace adapter = latticewake::audio::runtime::acoustic_v2;
namespace acoustic = latticewake::physics::transport::acoustics::v2;

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

acoustic::ProvenanceV2 provenance(std::uint64_t identity) {
  return {.source_receipt_id = identity,
          .source_version = 1,
          .reviewed_subset_version = 1,
          .source_digest = identity * 17U + 1U,
          .review_receipt_id = identity + 1000U,
          .review_digest = identity * 31U + 3U,
          .uncertainty = {.lower_parts_per_million = 100,
                          .upper_parts_per_million = 200,
                          .confidence_parts_per_million = 950'000}};
}

acoustic::VecQ32V2 axis(std::size_t index, std::int64_t sign = 1) {
  acoustic::VecQ32V2 result{};
  result.component[index] = sign * static_cast<std::int64_t>(acoustic::kQ32OneV2);
  return result;
}

acoustic::MediumTransportV2 medium(std::uint64_t id, std::uint8_t dimension) {
  acoustic::MediumTransportV2 result{};
  result.medium_id = id;
  result.material_head = 500U + id;
  result.phase = acoustic::MediumPhaseV2::Gas;
  result.dimension = dimension;
  result.active_axis_mask = acoustic::active_axis_mask_v2(dimension);
  result.constituent_count = 1;
  result.temperature.value = 293'150;
  result.pressure.value = 101'325'000;
  result.relative_humidity.value = 500'000;
  result.density.value = 1'200'000;
  result.sound_speed_meters_per_second_q32 = 4U * acoustic::kQ32OneV2;
  result.acoustic_impedance_q32 = acoustic::kQ32OneV2;
  result.composition[0] = {.constituent_id = 10,
                           .mole_fraction_parts_per_billion =
                               static_cast<std::uint32_t>(acoustic::kPartsPerBillionV2)};
  result.bands[0] = {.band_id = 10,
                     .role = acoustic::BandRoleV2::Ordinary,
                     .center_frequency_q32 = 2U * acoustic::kQ32OneV2,
                     .absorption_parts_per_billion_per_meter = 0,
                     .dispersion_attoseconds_per_meter = 0,
                     .provenance = provenance(700U + id)};
  result.evolution = {.evolution_receipt_id = 1'000U + id,
                      .decay_law_head = 2'000U + id,
                      .decay_state_digest = 3'000U + id,
                      .material_age_attoseconds = 4'000U + id,
                      .density_scale_parts_per_billion = acoustic::kPartsPerBillionV2,
                      .impedance_scale_parts_per_billion = acoustic::kPartsPerBillionV2,
                      .absorption_scale_parts_per_billion = acoustic::kPartsPerBillionV2,
                      .provenance = provenance(1'000U + id)};
  result.provenance = provenance(600U + id);
  return result;
}

acoustic::AcousticTransportContextV2 context(std::uint8_t dimension,
                                             bool include_seam = false) {
  acoustic::AcousticTransportContextV2 result{};
  result.universe_id = 77;
  result.world_id = 88;
  result.metric.metric_receipt_id = 100;
  result.metric.metric_head = 101;
  result.metric.coordinate_head = 102;
  result.metric.dimension = dimension;
  result.metric.active_axis_mask = acoustic::active_axis_mask_v2(dimension);
  for (std::size_t i = 0; i < dimension; ++i)
    result.metric.diagonal_q32[i] = acoustic::kQ32OneV2;
  result.metric.provenance = provenance(100);
  result.frame.frame_receipt_id = 200;
  result.frame.frame_head = 201;
  result.frame.metric_head = result.metric.metric_head;
  result.frame.dimension = dimension;
  result.frame.active_axis_mask = result.metric.active_axis_mask;
  for (std::size_t i = 0; i < dimension; ++i) {
    result.frame.basis.source_axis[i] = static_cast<std::uint8_t>(i);
    result.frame.basis.sign[i] = 1;
  }
  result.frame.provenance = provenance(200);
  result.proper_time.proper_time_receipt_id = 300;
  result.proper_time.causal_head = 301;
  result.proper_time.epoch_tick = 123;
  result.proper_time.rate_numerator = 3;
  result.proper_time.rate_denominator = 2;
  result.proper_time.provenance = provenance(300);
  result.law.law_receipt_id = 400;
  result.law.law_head = 401;
  result.law.metric_head = result.metric.metric_head;
  result.law.frame_head = result.frame.frame_head;
  result.law.causal_head = result.proper_time.causal_head;
  result.law.maximum_work_units = 100'000;
  result.law.band_count = 1;
  result.law.provenance = provenance(400);
  result.medium_count = 1;
  result.media[0] = medium(1, dimension);
  if (include_seam) {
    result.seam_count = 1;
    result.seams[0] = {.seam_id = 900,
                       .topology_receipt_id = 901,
                       .topology_head = 902,
                       .review_receipt_id = 903,
                       .dimension = dimension,
                       .active_axis_mask = acoustic::active_axis_mask_v2(dimension),
                       .longitudinal_axis = 0,
                       .reflected_axis = 1,
                       .orientation_sign = -1,
                       .half_twist_count = 1,
                       .operator_order = 2,
                       .scalar_pressure_sign = 1,
                       .spectral_conjugation = 1,
                       .energy_scale_parts_per_billion = acoustic::kPartsPerBillionV2,
                       .provenance = provenance(900)};
  }
  acoustic::seal_context_v2(result);
  return result;
}

acoustic::AcousticEmissionV2 emission() {
  acoustic::AcousticEmissionV2 result{};
  result.emission_id = 1;
  result.source_event_id = 2;
  result.emitted_tick = 123;
  result.emitted_energy_q32[0] = 100U * acoustic::kQ32OneV2;
  result.emitted_phase_turns_q32[0] = static_cast<std::int64_t>(acoustic::kQ32OneV2 / 4U);
  return result;
}

acoustic::AcousticPathBatchV2 path(bool double_mobius = false) {
  acoustic::AcousticPathBatchV2 result{};
  result.path_count = 1;
  result.step_count = double_mobius ? 3 : 1;
  result.paths[0] = {.path_id = 1,
                     .source_node_id = 10,
                     .observer_node_id = 20,
                     .first_step = 0,
                     .step_count = result.step_count,
                     .path_provenance_receipt_id = 30,
                     .emission_energy_share_parts_per_billion = acoustic::kPartsPerBillionV2};
  result.steps[0] = {.stable_order_key = 1,
                     .medium_id = 1,
                     .distance_meters_q32 = acoustic::kQ32OneV2,
                     .direction = axis(double_mobius ? 1 : 0),
                     .interaction = double_mobius ? acoustic::StepInteractionV2::MobiusSeam
                                                  : acoustic::StepInteractionV2::None,
                     .mobius_seam_id = double_mobius ? 900U : 0U};
  if (double_mobius) {
    result.steps[1] = {.stable_order_key = 2,
                       .medium_id = 1,
                       .distance_meters_q32 = acoustic::kQ32OneV2,
                       .direction = axis(1, -1),
                       .interaction = acoustic::StepInteractionV2::MobiusSeam,
                       .mobius_seam_id = 900};
    result.steps[2] = {.stable_order_key = 3,
                       .medium_id = 1,
                       .distance_meters_q32 = acoustic::kQ32OneV2,
                       .direction = axis(1),
                       .interaction = acoustic::StepInteractionV2::None};
  }
  return result;
}

struct Fixture final {
  acoustic::AcousticTransportContextV2 context{};
  acoustic::ContextAdmissionV2 admission{};
  acoustic::AcousticEmissionV2 emission{};
  acoustic::AcousticPathBatchV2 paths{};
  acoustic::AcousticObservationBatchV2 observations{};
};

Fixture fixture(std::uint8_t dimension, bool double_mobius = false) {
  Fixture value{};
  value.context = context(dimension, double_mobius);
  value.emission = emission();
  value.paths = path(double_mobius);
  expect(acoustic::validate_context_v2(value.context, value.admission) ==
             acoustic::AcousticStatusV2::Ready,
         "fixture context admits");
  std::array<acoustic::BandScratchV2, acoustic::kMaximumBandsV2> scratch{};
  expect(acoustic::transport_acoustics_v2(
             value.context, value.admission, value.emission, value.paths,
             {.bands = scratch.data(), .capacity = scratch.size()}, {}, value.observations) ==
             acoustic::AcousticStatusV2::Ready,
         "fixture observation transports");
  return value;
}

struct TestOnlyAuthority final {
  std::uint64_t receipt_id = 0;
  std::uint64_t observation_digest = 0;
  bool permit = true;
};

bool verify_test_only(const void* handle,
                      const adapter::TrustedAdmissionRequestV1& request) noexcept {
  const auto* authority = static_cast<const TestOnlyAuthority*>(handle);
  return authority != nullptr && authority->permit && request.wave != nullptr &&
         request.context != nullptr && request.acoustic_admission != nullptr &&
         request.emission != nullptr && request.paths != nullptr &&
         request.observations != nullptr &&
         request.wave->observation_receipt_id == authority->receipt_id &&
         request.wave->observation_digest == authority->observation_digest &&
         request.observations->receipt.observation_digest == authority->observation_digest;
}

void cancel_at_precommit(void* context) noexcept {
  static_cast<std::atomic_bool*>(context)->store(true, std::memory_order_relaxed);
}

adapter::AcousticTransportAdapterInputV1 input_for(const Fixture& fixture) {
  return {.wave = {.structure_size = sizeof(adapter::AdmittedWaveObservationV1),
                   .carrier = adapter::UniverseCarrierV1::Phonon,
                   .observation_receipt_id = 11,
                   .observation_authority_receipt_id = 12,
                   .observation_authority_digest = 13,
                   .source_snapshot_id = 14,
                   .issued_tick = 123,
                   .context_digest = fixture.context.context_digest,
                   .acoustic_admission_digest = fixture.admission.admission_digest,
                   .observation_digest = fixture.observations.receipt.observation_digest},
          .context = &fixture.context,
          .acoustic_admission = &fixture.admission,
          .emission = &fixture.emission,
          .paths = &fixture.paths,
          .observations = &fixture.observations};
}

struct TestScratch final {
  std::array<acoustic::BandScratchV2, acoustic::kMaximumBandsV2> transport_bands{};
  acoustic::AcousticObservationBatchV2 recomputed{};
  std::array<adapter::AcousticTransportPathSummaryV1, acoustic::kMaximumPathsV2>
      summaries{};
  adapter::AcousticTransportAdapterOutputV1 transaction{};

  adapter::AcousticTransportAdapterScratchV1 view() noexcept {
    return {.transport_bands = transport_bands.data(),
            .transport_band_capacity = transport_bands.size(),
            .recomputed_observations = &recomputed,
            .recomputed_observation_capacity = acoustic::kMaximumResultsV2,
            .path_summaries = summaries.data(),
            .path_summary_capacity = summaries.size(),
            .transaction = &transaction};
  }
};

adapter::TrustedObservationAuthorityV1 authority_for(const Fixture& fixture,
                                                     TestOnlyAuthority& state) {
  state.receipt_id = 11;
  state.observation_digest = fixture.observations.receipt.observation_digest;
  return {.immutable_authority = &state, .verify = verify_test_only};
}

void test_d4_through_d12_descriptors_are_sparse_and_typed() {
  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    const auto value = fixture(dimension);
    auto input = input_for(value);
    TestOnlyAuthority authority_state{};
    const auto authority = authority_for(value, authority_state);
    TestScratch scratch{};
    adapter::AcousticTransportAdapterOutputV1 output{};
    expect(adapter::build_acoustic_transport_descriptors_v1(input, authority, {}, scratch.view(), output) ==
               adapter::AcousticTransportAdapterStatusV1::Ready,
           "D4-D12 phonon observations adapt");
    expect(output.descriptor_count == 1 && output.receipt.descriptor_count == 1 &&
               output.descriptors[0].dimension == dimension &&
               output.descriptors[0].carrier == adapter::UniverseCarrierV1::Phonon &&
               output.descriptors[0].proper_distance_meters_q32 == acoustic::kQ32OneV2 &&
               output.descriptors[0].observer_proper_delay_attoseconds ==
                   375'000'000'000'000'000ULL &&
               output.descriptors[0].source_material_evolution_receipt_id == 1'001 &&
               output.descriptors[0].source_decay_state_digest == 3'001 &&
               output.descriptors[0].source_material_age_attoseconds == 4'001 &&
               output.descriptors[0].arrival_material_age_attoseconds == 4'001,
           "descriptor carries sparse distance, proper time, age, and carrier identity");
  }
}

void test_fail_closed_authority_photon_and_atomic_failure() {
  const auto value = fixture(4);
  auto input = input_for(value);
  TestScratch scratch{};
  adapter::AcousticTransportAdapterOutputV1 output{};
  output.descriptor_count = 99;
  const auto before = output;
  expect(adapter::build_acoustic_transport_descriptors_v1(input, {}, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::MissingTrustedAuthority &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "missing production authority fails closed without publication");
  TestOnlyAuthority state{.permit = false};
  auto authority = authority_for(value, state);
  expect(adapter::build_acoustic_transport_descriptors_v1(input, authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::RejectedByTrustedAuthority &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "trusted rejection is atomic");
  state.permit = true;
  input.wave.carrier = adapter::UniverseCarrierV1::Photon;
  expect(adapter::build_acoustic_transport_descriptors_v1(input, authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::PhotonNotAccepted &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "photons are not silently converted to phonons");
  input.wave.carrier = adapter::UniverseCarrierV1::Phonon;
  input.wave.context_digest ^= 1U;
  expect(adapter::build_acoustic_transport_descriptors_v1(input, authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::InvalidAcousticAdmission &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "mutation of a receipt binding cannot publish descriptors");
  input.wave.context_digest ^= 1U;
  ++input.wave.issued_tick;
  expect(adapter::build_acoustic_transport_descriptors_v1(input, authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::InvalidAcousticAdmission &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "issued tick is bound to the admitted proper-time context and emission");
}

void test_energy_mutation_cancellation_and_audio_first_fallback() {
  auto value = fixture(4);
  auto input = input_for(value);
  TestOnlyAuthority state{};
  const auto authority = authority_for(value, state);
  auto fresh_authority = authority;
  TestScratch scratch{};
  adapter::AcousticTransportAdapterOutputV1 output{};
  output.descriptor_count = 44;
  const auto before = output;
  --value.observations.observations[0].received_energy_q32;
  ++value.observations.observations[0].absorbed_energy_q32;
  expect(adapter::build_acoustic_transport_descriptors_v1(input, authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::TransportRevalidationFailed &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "mutated energy partition rejects atomically");
  value = fixture(4);
  input = input_for(value);
  fresh_authority = authority_for(value, state);
  value.paths.step_count = 2;
  value.paths.paths[0].step_count = 2;
  value.paths.steps[0].interaction = acoustic::StepInteractionV2::MobiusSeam;
  value.paths.steps[0].mobius_seam_id = 999;
  value.paths.steps[1] = {.stable_order_key = 2,
                          .medium_id = 1,
                          .distance_meters_q32 = acoustic::kQ32OneV2,
                          .direction = axis(0),
                          .interaction = acoustic::StepInteractionV2::None};
  expect(adapter::build_acoustic_transport_descriptors_v1(input, fresh_authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::TransportRevalidationFailed &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "a nonexistent Möbius seam cannot reuse a stale observation receipt");
  value = fixture(4);
  input = input_for(value);
  fresh_authority = authority_for(value, state);
  std::atomic_bool cancelled{true};
  expect(adapter::build_acoustic_transport_descriptors_v1(
             input, fresh_authority, {.cancellation_requested = &cancelled}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::Cancelled &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "cancellation cannot publish partial descriptors");
  cancelled.store(false, std::memory_order_relaxed);
  const auto before_precommit = output;
  expect(adapter::build_acoustic_transport_descriptors_v1(
             input, fresh_authority,
             {.cancellation_requested = &cancelled,
              .pre_commit_cancellation_delegate = cancel_at_precommit,
              .pre_commit_cancellation_context = &cancelled},
             scratch.view(), output) == adapter::AcousticTransportAdapterStatusV1::Cancelled &&
             cancelled.load(std::memory_order_relaxed) &&
             std::memcmp(&before_precommit, &output, sizeof(output)) == 0,
         "deterministic in-flight pre-commit cancellation cannot publish output");
  cancelled.store(false, std::memory_order_relaxed);
  input.accessibility = {.spatialization_available = false,
                         .audio_first_enabled = true,
                         .caption_id = 91,
                         .visual_cue_id = 92,
                         .haptic_pattern_id = 93};
  expect(adapter::build_acoustic_transport_descriptors_v1(input, fresh_authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::Ready &&
             output.receipt.used_audio_first_scalar_fallback &&
             output.descriptors[0].presentation ==
                 adapter::DescriptorPresentationV1::AudioFirstScalarFallback &&
             output.descriptors[0].caption_id == 91,
         "audio-first fallback preserves non-audio equivalents");
}

void test_mobius_double_wrap_and_budget() {
  const auto value = fixture(4, true);
  auto input = input_for(value);
  TestOnlyAuthority state{};
  const auto authority = authority_for(value, state);
  TestScratch scratch{};
  adapter::AcousticTransportAdapterOutputV1 output{};
  expect(adapter::build_acoustic_transport_descriptors_v1(input, authority, {}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::Ready &&
             output.descriptors[0].mobius_half_twist_count == 2 &&
             !output.descriptors[0].spectral_phase_conjugated &&
             output.descriptors[0].observed_phase_turns_q32 ==
                 static_cast<std::int64_t>(acoustic::kQ32OneV2 / 4U),
         "Möbius double wrap restores phase orientation while retaining traversal evidence");
  const auto before = output;
  expect(adapter::build_acoustic_transport_descriptors_v1(
             input, authority, {.maximum_work_units = 1}, scratch.view(), output) ==
             adapter::AcousticTransportAdapterStatusV1::WorkBudgetExceeded &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "bounded O(paths*steps*bands) work is fail-closed");
}

}  // namespace

int main() {
  test_d4_through_d12_descriptors_are_sparse_and_typed();
  test_fail_closed_authority_photon_and_atomic_failure();
  test_energy_mutation_cancellation_and_audio_first_fallback();
  test_mobius_double_wrap_and_budget();
  return 0;
}
