#include "physics/transport/acoustics/v2/acoustic_law_transport_v2.hpp"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <type_traits>

namespace acoustic = latticewake::physics::transport::acoustics::v2;

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

acoustic::ProvenanceV2 provenance(std::uint64_t identity) {
  return acoustic::ProvenanceV2{
      .source_receipt_id = identity,
      .source_version = 1,
      .reviewed_subset_version = 1,
      .source_digest = identity * 17U + 1U,
      .review_receipt_id = identity + 10'000U,
      .review_digest = identity * 31U + 3U,
      .uncertainty = {.lower_parts_per_million = 100,
                      .upper_parts_per_million = 200,
                      .confidence_parts_per_million = 950'000}};
}

acoustic::VecQ32V2 axis(std::size_t index, std::int64_t sign = 1) {
  acoustic::VecQ32V2 result{};
  result.component[index] =
      sign * static_cast<std::int64_t>(acoustic::kQ32OneV2);
  return result;
}

acoustic::MediumTransportV2 medium(std::uint64_t id, std::uint8_t dimension,
                                   std::uint64_t impedance_multiple,
                                   std::uint64_t absorption_ppb_per_meter) {
  acoustic::MediumTransportV2 result{};
  result.medium_id = id;
  result.material_head = 500U + id;
  result.phase = acoustic::MediumPhaseV2::Gas;
  result.dimension = dimension;
  result.active_axis_mask = acoustic::active_axis_mask_v2(dimension);
  result.constituent_count = 2;
  // Synthetic, non-normative property fixture. These values are not an
  // embedded standards table and are not asserted as a calibrated material.
  result.temperature.value = 293'150;
  result.pressure.value = 101'325'000;
  result.relative_humidity.value = 500'000;
  result.density.value = 1'200'000;
  result.sound_speed_meters_per_second_q32 = 4U * acoustic::kQ32OneV2;
  result.acoustic_impedance_q32 = impedance_multiple * acoustic::kQ32OneV2;
  result.composition[0] = {.constituent_id = 10,
                           .mole_fraction_parts_per_billion = 700'000'000};
  result.composition[1] = {.constituent_id = 20,
                           .mole_fraction_parts_per_billion = 300'000'000};
  result.bands[0] = {
      .band_id = 10,
      .role = acoustic::BandRoleV2::Ordinary,
      .center_frequency_q32 = 2U * acoustic::kQ32OneV2,
      .absorption_parts_per_billion_per_meter = absorption_ppb_per_meter,
      .dispersion_attoseconds_per_meter = 0,
      .provenance = provenance(700U + id)};
  result.bands[1] = {
      .band_id = 20,
      .role = acoustic::BandRoleV2::DcInvariant,
      .center_frequency_q32 = 4U * acoustic::kQ32OneV2,
      .absorption_parts_per_billion_per_meter = absorption_ppb_per_meter / 2U,
      .dispersion_attoseconds_per_meter = 1'000,
      .provenance = provenance(800U + id)};
  result.bands[2] = {
      .band_id = 30,
      .role = acoustic::BandRoleV2::NyquistInvariant,
      .center_frequency_q32 = 8U * acoustic::kQ32OneV2,
      .absorption_parts_per_billion_per_meter = absorption_ppb_per_meter / 4U,
      .dispersion_attoseconds_per_meter = 2'000,
      .provenance = provenance(900U + id)};
  result.evolution = {
      .evolution_receipt_id = 1'000U + id,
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
                                             std::uint64_t absorption = 0) {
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
  result.law.band_count = 3;
  result.law.provenance = provenance(400);
  result.medium_count = 2;
  result.media[0] = medium(1, dimension, 1, absorption);
  result.media[1] = medium(2, dimension, 2, absorption);
  result.seam_count = 1;
  result.seams[0] = {
      .seam_id = 900,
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
  acoustic::seal_context_v2(result);
  return result;
}

acoustic::AcousticEmissionV2 emission() {
  acoustic::AcousticEmissionV2 result{};
  result.emission_id = 1;
  result.source_event_id = 2;
  result.emitted_tick = 123;
  result.emitted_energy_q32[0] = 100U * acoustic::kQ32OneV2;
  result.emitted_energy_q32[1] = 40U * acoustic::kQ32OneV2;
  result.emitted_energy_q32[2] = 20U * acoustic::kQ32OneV2;
  result.emitted_phase_turns_q32[0] =
      static_cast<std::int64_t>(acoustic::kQ32OneV2 / 4U);
  return result;
}

acoustic::AcousticPathBatchV2 free_path(std::uint64_t medium_id = 1,
                                        std::uint64_t meters = 8,
                                        std::size_t direction_axis = 0) {
  acoustic::AcousticPathBatchV2 result{};
  result.path_count = 1;
  result.step_count = 1;
  result.paths[0] = {.path_id = 1,
                     .source_node_id = 10,
                     .observer_node_id = 20,
                     .first_step = 0,
                     .step_count = 1,
                     .path_provenance_receipt_id = 30,
                     .emission_energy_share_parts_per_billion =
                         acoustic::kPartsPerBillionV2};
  result.steps[0].stable_order_key = 1;
  result.steps[0].medium_id = medium_id;
  result.steps[0].distance_meters_q32 = meters * acoustic::kQ32OneV2;
  result.steps[0].direction = axis(direction_axis);
  result.steps[0].interaction = acoustic::StepInteractionV2::None;
  return result;
}

acoustic::AcousticStatusV2 run(const acoustic::AcousticTransportContextV2& ctx,
                               const acoustic::AcousticEmissionV2& source,
                               const acoustic::AcousticPathBatchV2& paths,
                               acoustic::AcousticObservationBatchV2& output,
                               const std::atomic_bool* cancel = nullptr) {
  acoustic::ContextAdmissionV2 admission{};
  const auto validation = acoustic::validate_context_v2(ctx, admission);
  if (validation != acoustic::AcousticStatusV2::Ready) return validation;
  std::array<acoustic::BandScratchV2, acoustic::kMaximumBandsV2> scratch{};
  return acoustic::transport_acoustics_v2(
      ctx, admission, source, paths,
      {.bands = scratch.data(), .capacity = scratch.size()},
      {.cancellation_requested = cancel}, output);
}

void test_free_field_and_typed_properties() {
  static_assert(!std::is_same_v<acoustic::TemperatureMilliKelvinV2,
                                acoustic::PressureMilliPascalV2>);
  auto ctx = context(4);
  acoustic::ContextAdmissionV2 admission{};
  expect(acoustic::validate_context_v2(ctx, admission) ==
             acoustic::AcousticStatusV2::Ready,
         "synthetic typed T/P/humidity/composition/density fixture admits");
  acoustic::AcousticObservationBatchV2 output{};
  expect(run(ctx, emission(), free_path(), output) ==
             acoustic::AcousticStatusV2::Ready,
         "stationary free-field path transports");
  expect(output.observation_count == 3U &&
             output.observations[0].received_energy_q32 ==
                 emission().emitted_energy_q32[0] &&
             output.observations[0].universe_delay_attoseconds ==
                 2U * acoustic::kAttosecondsPerSecondV2 &&
             output.observations[0].observer_proper_delay_attoseconds ==
                 3U * acoustic::kAttosecondsPerSecondV2 &&
             output.observations[0].observed_frequency_q32 ==
                 2U * acoustic::kQ32OneV2,
         "free field has exact energy, analytic delay, proper time, and frequency");
  expect(output.observations[1].universe_delay_attoseconds ==
             2U * acoustic::kAttosecondsPerSecondV2 + 8'000U,
         "per-band dispersion adds exact caller-reviewed delay");

  const auto old_digest = ctx.context_digest;
  ctx.media[0].temperature.value += 1U;
  acoustic::seal_context_v2(ctx);
  expect(ctx.context_digest != old_digest &&
             acoustic::validate_context_v2(ctx, admission) ==
                 acoustic::AcousticStatusV2::Ready,
         "typed thermodynamic state participates in canonical digest");
  ctx.media[0].relative_humidity.value = 1'000'001;
  acoustic::seal_context_v2(ctx);
  expect(acoustic::validate_context_v2(ctx, admission) ==
             acoustic::AcousticStatusV2::InvalidMedium,
         "out-of-domain humidity rejects without a physical-table claim");
}

void test_dimensions_and_hardware_digest() {
  std::uint64_t reference_digest = 0;
  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    const auto ctx = context(dimension);
    acoustic::ContextAdmissionV2 admission{};
    expect(acoustic::validate_context_v2(ctx, admission) ==
               acoustic::AcousticStatusV2::Ready,
           "D4-D12 context validates");
    acoustic::AcousticObservationBatchV2 output{};
    expect(run(ctx, emission(), free_path(1, 8, dimension - 1U), output) ==
               acoustic::AcousticStatusV2::Ready,
           "D4-D12 sparse coordinate-axis path transports");
    if (dimension == 4U) reference_digest = output.receipt.observation_digest;
  }
  expect(reference_digest == UINT64_C(12075925838529936713),
         "observation digest is pinned to explicit hardware-independent encoding");
}

void test_absorption_decay_input_and_atomic_rejection() {
  auto ctx = context(4, 100'000'000);
  auto paths = free_path(1, 5);
  acoustic::AcousticObservationBatchV2 output{};
  expect(run(ctx, emission(), paths, output) == acoustic::AcousticStatusV2::Ready &&
             output.observations[0].received_energy_q32 ==
                 emission().emitted_energy_q32[0] / 2U,
         "band coefficient produces deterministic 50 percent five-metre retention");
  const auto baseline = output.observations[0].received_energy_q32;
  ctx.media[0].evolution.absorption_scale_parts_per_billion =
      2U * acoustic::kPartsPerBillionV2;
  ctx.media[0].evolution.material_age_attoseconds += 99U;
  acoustic::seal_context_v2(ctx);
  expect(run(ctx, emission(), paths, output) == acoustic::AcousticStatusV2::Ready &&
             output.observations[0].received_energy_q32 == 0U &&
             baseline != output.observations[0].received_energy_q32,
         "receipt-bound material evolution scales acoustics without advancing decay");

  auto bad = ctx;
  bad.media[0].evolution.decay_state_digest = 0;
  acoustic::seal_context_v2(bad);
  output.observation_count = 99;
  output.receipt.observation_digest = 12345;
  const auto before = output;
  expect(run(bad, emission(), paths, output) ==
             acoustic::AcousticStatusV2::InvalidEvolutionInput &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "invalid decay coupling rejects with output byte-for-byte unchanged");
}

acoustic::AcousticPathBatchV2 interface_path(bool reverse) {
  acoustic::AcousticPathBatchV2 result{};
  result.path_count = 1;
  result.step_count = 2;
  result.paths[0] = {.path_id = 1,
                     .source_node_id = reverse ? 20U : 10U,
                     .observer_node_id = reverse ? 10U : 20U,
                     .first_step = 0,
                     .step_count = 2,
                     .path_provenance_receipt_id = 30,
                     .emission_energy_share_parts_per_billion =
                         acoustic::kPartsPerBillionV2};
  result.steps[0].stable_order_key = 1;
  result.steps[0].medium_id = reverse ? 2U : 1U;
  result.steps[0].distance_meters_q32 = acoustic::kQ32OneV2;
  result.steps[0].direction = axis(0, reverse ? -1 : 1);
  result.steps[0].interaction = acoustic::StepInteractionV2::MaterialInterface;
  result.steps[0].destination_medium_id = reverse ? 1U : 2U;
  result.steps[0].boundary_receipt_id = 77;
  result.steps[0].boundary_loss_parts_per_billion = 50'000'000;
  result.steps[0].scattering_share_parts_per_billion = 100'000'000;
  result.steps[0].diffraction_share_parts_per_billion = 150'000'000;
  result.steps[1].stable_order_key = 2;
  result.steps[1].medium_id = reverse ? 1U : 2U;
  result.steps[1].distance_meters_q32 = acoustic::kQ32OneV2;
  result.steps[1].direction = result.steps[0].direction;
  result.steps[1].interaction = acoustic::StepInteractionV2::None;
  return result;
}

void test_passivity_reciprocity_scattering_diffraction() {
  const auto ctx = context(4);
  acoustic::AcousticObservationBatchV2 forward{};
  acoustic::AcousticObservationBatchV2 reverse{};
  expect(run(ctx, emission(), interface_path(false), forward) ==
             acoustic::AcousticStatusV2::Ready &&
             run(ctx, emission(), interface_path(true), reverse) ==
                 acoustic::AcousticStatusV2::Ready,
         "both directions of impedance interface transport");
  const auto& value = forward.observations[0];
  expect(value.received_energy_q32 + value.absorbed_energy_q32 +
                 value.reflected_energy_q32 + value.scattered_energy_q32 +
                 value.diffracted_energy_q32 ==
             value.emitted_energy_q32 &&
             value.reflected_energy_q32 != 0U &&
             value.scattered_energy_q32 != 0U &&
             value.diffracted_energy_q32 != 0U,
         "reflection/transmission/scattering/diffraction partition is passive");
  expect(value.reflected_energy_q32 == UINT64_C(45335765448),
         "normal-incidence fixed-point reflection has a pinned analytic result");
  expect(forward.observations[0].reflected_energy_q32 ==
             reverse.observations[0].reflected_energy_q32 &&
             forward.observations[0].received_energy_q32 ==
                 reverse.observations[0].received_energy_q32,
         "normal-incidence lossless coefficients are reciprocal under path reversal");

  auto evolved = ctx;
  evolved.media[0].evolution.density_scale_parts_per_billion =
      2U * acoustic::kPartsPerBillionV2;
  acoustic::seal_context_v2(evolved);
  acoustic::AcousticObservationBatchV2 matched{};
  expect(run(evolved, emission(), interface_path(false), matched) ==
             acoustic::AcousticStatusV2::Ready &&
             matched.observations[0].reflected_energy_q32 == 0U,
         "decay-bound density scaling participates in effective impedance");
}

void test_uniform_flow_and_doppler() {
  auto ctx = context(4);
  ctx.media[0].uniform_flow_meters_per_second_q32.component[0] =
      static_cast<std::int64_t>(acoustic::kQ32OneV2);
  acoustic::seal_context_v2(ctx);
  auto source = emission();
  acoustic::AcousticObservationBatchV2 output{};
  expect(run(ctx, source, free_path(1, 10), output) ==
             acoustic::AcousticStatusV2::Ready &&
             output.observations[0].universe_delay_attoseconds ==
                 2U * acoustic::kAttosecondsPerSecondV2 &&
             output.observations[0].observed_frequency_q32 ==
                 2U * acoustic::kQ32OneV2,
         "uniform moving medium uses convected speed without false stationary Doppler");
  source.source_velocity_meters_per_second_q32.component[0] =
      static_cast<std::int64_t>(acoustic::kQ32OneV2);
  expect(run(ctx, source, free_path(1, 10), output) ==
             acoustic::AcousticStatusV2::Ready &&
             output.observations[0].observed_frequency_q32 ==
                 (5U * acoustic::kQ32OneV2) / 2U,
         "source motion Doppler is analytic in the uniform-flow frame");
  source.source_velocity_meters_per_second_q32 = {};
  source.observer_velocity_meters_per_second_q32.component[0] =
      static_cast<std::int64_t>(acoustic::kQ32OneV2);
  expect(run(ctx, source, free_path(1, 10), output) ==
             acoustic::AcousticStatusV2::Ready &&
             output.observations[0].observed_frequency_q32 ==
                 (8U * acoustic::kQ32OneV2) / 5U,
         "observer motion Doppler is analytic in the uniform-flow frame");
}

acoustic::AcousticPathBatchV2 double_mobius_path(bool corrupt_second_direction) {
  acoustic::AcousticPathBatchV2 result{};
  result.path_count = 1;
  result.step_count = 3;
  result.paths[0] = {.path_id = 1,
                     .source_node_id = 10,
                     .observer_node_id = 20,
                     .first_step = 0,
                     .step_count = 3,
                     .path_provenance_receipt_id = 30,
                     .emission_energy_share_parts_per_billion =
                         acoustic::kPartsPerBillionV2};
  result.steps[0].stable_order_key = 1;
  result.steps[0].medium_id = 1;
  result.steps[0].distance_meters_q32 = acoustic::kQ32OneV2;
  result.steps[0].direction = axis(1);
  result.steps[0].interaction = acoustic::StepInteractionV2::MobiusSeam;
  result.steps[0].mobius_seam_id = 900;
  result.steps[1].stable_order_key = 2;
  result.steps[1].medium_id = 1;
  result.steps[1].distance_meters_q32 = acoustic::kQ32OneV2;
  result.steps[1].direction = axis(1, corrupt_second_direction ? 1 : -1);
  result.steps[1].interaction = acoustic::StepInteractionV2::MobiusSeam;
  result.steps[1].mobius_seam_id = 900;
  result.steps[2].stable_order_key = 3;
  result.steps[2].medium_id = 1;
  result.steps[2].distance_meters_q32 = acoustic::kQ32OneV2;
  result.steps[2].direction = axis(1);
  result.steps[2].interaction = acoustic::StepInteractionV2::None;
  return result;
}

acoustic::AcousticPathBatchV2 one_mobius_path() {
  auto result = double_mobius_path(false);
  result.step_count = 2;
  result.paths[0].step_count = 2;
  result.steps[1].interaction = acoustic::StepInteractionV2::None;
  result.steps[1].mobius_seam_id = 0;
  result.steps[2] = {};
  return result;
}

void test_mobius_involution_and_copy_commit() {
  const auto ctx = context(4);
  acoustic::AcousticObservationBatchV2 output{};
  expect(run(ctx, emission(), one_mobius_path(), output) ==
             acoustic::AcousticStatusV2::Ready &&
             output.observations[0].arrival_direction == axis(1, -1) &&
             output.observations[0].observed_phase_turns_q32 ==
                 -emission().emitted_phase_turns_q32[0] &&
             output.observations[1].observed_phase_turns_q32 == 0,
         "one Möbius wrap reflects vector and conjugates ordinary spectral phase");
  expect(run(ctx, emission(), double_mobius_path(false), output) ==
             acoustic::AcousticStatusV2::Ready &&
             output.observations[0].arrival_direction == axis(1) &&
             output.observations[0].observed_phase_turns_q32 ==
                 emission().emitted_phase_turns_q32[0] &&
             output.observations[0].received_energy_q32 ==
                 emission().emitted_energy_q32[0],
         "Möbius vector reflection and spectral conjugation square to identity");
  output.observation_count = 71;
  output.receipt.observation_digest = 72;
  const auto before = output;
  expect(run(ctx, emission(), double_mobius_path(true), output) ==
             acoustic::AcousticStatusV2::InvalidMobiusOperator &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "broken seam continuation rejects atomically");

  auto invalid = ctx;
  invalid.seams[0].energy_scale_parts_per_billion -= 1U;
  acoustic::seal_context_v2(invalid);
  acoustic::ContextAdmissionV2 admission{};
  expect(acoustic::validate_context_v2(invalid, admission) ==
             acoustic::AcousticStatusV2::InvalidMobiusOperator,
         "non-isometric Möbius operator is not admitted");
}

void test_scratch_cancellation_budget_and_provenance() {
  const auto ctx = context(4);
  acoustic::ContextAdmissionV2 admission{};
  expect(acoustic::validate_context_v2(ctx, admission) ==
             acoustic::AcousticStatusV2::Ready,
         "baseline context admits");
  acoustic::AcousticObservationBatchV2 output{};
  std::array<acoustic::BandScratchV2, 2> too_small{};
  expect(acoustic::transport_acoustics_v2(
             ctx, admission, emission(), free_path(),
             {.bands = too_small.data(), .capacity = too_small.size()}, {}, output) ==
             acoustic::AcousticStatusV2::ScratchTooSmall,
         "caller scratch capacity fails closed");
  std::atomic_bool cancelled{true};
  output.observation_count = 55;
  const auto before = output;
  expect(run(ctx, emission(), free_path(), output, &cancelled) ==
             acoustic::AcousticStatusV2::Cancelled &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "cancellation preserves copy-commit output");

  auto budget = ctx;
  budget.law.maximum_work_units = 1;
  acoustic::seal_context_v2(budget);
  expect(run(budget, emission(), free_path(), output) ==
             acoustic::AcousticStatusV2::WorkBudgetExceeded &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "bounded work budget preserves output");

  auto uncertain = ctx;
  uncertain.media[0].provenance.uncertainty.confidence_parts_per_million = 0;
  acoustic::seal_context_v2(uncertain);
  expect(acoustic::validate_context_v2(uncertain, admission) ==
             acoustic::AcousticStatusV2::InvalidProvenance,
         "unreviewed uncertainty provenance rejects");
  uncertain = ctx;
  uncertain.media[0].provenance.uncertainty.lower_parts_per_million = 900'000;
  uncertain.media[0].provenance.uncertainty.upper_parts_per_million = 100'000;
  acoustic::seal_context_v2(uncertain);
  expect(acoustic::validate_context_v2(uncertain, admission) ==
             acoustic::AcousticStatusV2::InvalidProvenance,
         "reversed uncertainty interval rejects");

  auto noncanonical_emission = emission();
  noncanonical_emission.emitted_energy_q32[7] = 1U;
  expect(run(ctx, noncanonical_emission, free_path(), output) ==
             acoustic::AcousticStatusV2::InvalidBandLaw,
         "inactive emission bands must be canonical zero");
}

void test_multi_path_emission_partition() {
  auto paths = free_path();
  paths.path_count = 2;
  paths.step_count = 2;
  paths.paths[0].emission_energy_share_parts_per_billion = 333'333'333;
  paths.paths[1] = {.path_id = 2,
                    .source_node_id = 10,
                    .observer_node_id = 21,
                    .first_step = 1,
                    .step_count = 1,
                    .path_provenance_receipt_id = 31,
                    .emission_energy_share_parts_per_billion = 666'666'667};
  paths.steps[1] = paths.steps[0];
  paths.steps[1].stable_order_key = 1;
  acoustic::AcousticObservationBatchV2 output{};
  const auto source = emission();
  expect(run(context(4), source, paths, output) ==
             acoustic::AcousticStatusV2::Ready &&
             output.observation_count == 6U &&
             output.observations[0].emitted_energy_q32 +
                     output.observations[3].emitted_energy_q32 ==
                 source.emitted_energy_q32[0] &&
             output.observations[0].received_energy_q32 +
                     output.observations[3].received_energy_q32 ==
                 source.emitted_energy_q32[0],
         "stable per-path shares partition rather than duplicate one emission");

  paths.paths[1].emission_energy_share_parts_per_billion = 666'666'666;
  output.observation_count = 19;
  const auto before = output;
  expect(run(context(4), source, paths, output) ==
             acoustic::AcousticStatusV2::InvalidPath &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "non-unit aggregate path share rejects atomically");
}

void test_versioned_capacity_boundary() {
  acoustic::AcousticPathBatchV2 paths{};
  paths.path_count = static_cast<std::uint32_t>(acoustic::kMaximumPathsV2);
  paths.step_count = static_cast<std::uint32_t>(acoustic::kMaximumStepsV2);
  for (std::size_t path_index = 0; path_index < acoustic::kMaximumPathsV2;
       ++path_index) {
    const auto first = path_index * 16U;
    paths.paths[path_index] = {
        .path_id = path_index + 1U,
        .source_node_id = 10U + path_index,
        .observer_node_id = 100U + path_index,
        .first_step = static_cast<std::uint32_t>(first),
        .step_count = 16,
        .path_provenance_receipt_id = 1'000U + path_index,
        .emission_energy_share_parts_per_billion = 62'500'000};
    for (std::size_t local = 0; local < 16U; ++local) {
      auto& step = paths.steps[first + local];
      step.stable_order_key = local + 1U;
      step.medium_id = 1;
      step.distance_meters_q32 = acoustic::kQ32OneV2;
      step.direction = axis(1, local % 2U == 0U ? 1 : -1);
      if (local + 1U == 16U) {
        step.interaction = acoustic::StepInteractionV2::None;
      } else {
        step.interaction = acoustic::StepInteractionV2::MobiusSeam;
        step.mobius_seam_id = 900;
      }
    }
  }
  acoustic::AcousticObservationBatchV2 output{};
  expect(run(context(12), emission(), paths, output) ==
             acoustic::AcousticStatusV2::Ready &&
             output.receipt.path_count == acoustic::kMaximumPathsV2 &&
             output.receipt.step_count == acoustic::kMaximumStepsV2 &&
             output.observation_count == acoustic::kMaximumPathsV2 * 3U &&
             output.receipt.work_units <= context(12).law.maximum_work_units,
         "maximum versioned sparse batch remains bounded and deterministic");
}

}  // namespace

int main() {
  test_free_field_and_typed_properties();
  test_dimensions_and_hardware_digest();
  test_absorption_decay_input_and_atomic_rejection();
  test_passivity_reciprocity_scattering_diffraction();
  test_uniform_flow_and_doppler();
  test_mobius_involution_and_copy_commit();
  test_scratch_cancellation_budget_and_provenance();
  test_multi_path_emission_partition();
  test_versioned_capacity_boundary();
  std::cout << "acoustic_law_transport_v2_test: PASS\n";
  return 0;
}
