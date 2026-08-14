#include "observation/acoustic/v1/acoustic_observation_v1.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>

namespace {

using namespace latticewake;
using namespace latticewake::observation::acoustic::v1;

constexpr std::uint64_t kUniverse = 101U;
constexpr std::uint64_t kWorld = 202U;
constexpr std::uint64_t kFrame = 303U;
constexpr std::uint64_t kTopology = 808U;
constexpr std::uint64_t kLawHead = 900U;
constexpr std::uint64_t kSourceGeneration = 77U;
constexpr std::uint64_t kSourceEvent = 99U;
constexpr std::uint32_t kOne = kQ16OneV1;

std::uint16_t full_mask(std::uint8_t dimension) {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

AcousticObservationRequestV1 make_request(std::uint8_t dimension = 4U) {
  AcousticObservationRequestV1 request{};
  request.version = kAcousticObservationContractVersionV1;
  request.structure_size = sizeof(AcousticObservationRequestV1);
  request.source_generation = kSourceGeneration;
  request.observation_tick = 20U;
  request.source_state_digest = UINT64_C(0xdeadbeef12345678);
  request.observer = {
      .observer_id = 700U,
      .universe_id = kUniverse,
      .world_id = kWorld,
      .reference_frame_id = kFrame,
      .dimension = dimension,
      .disclosed_axis_mask = full_mask(dimension),
  };
  request.observer.position_q16[0] = 0;
  request.observer.position_q16[1] = 2 * static_cast<std::int32_t>(kOne);
  request.observer.velocity_q16[0] = 0;
  request.observer.velocity_q16[1] = 0;

  const auto law_build = physics::make_universe_law(
      {.law_id = 42U,
       .generation = 7U,
       .universe_id = kUniverse,
       .world_id = kWorld,
       .reference_frame_id = kFrame,
       .topology_generation = kTopology,
       .ruleset_generation_first = 3U,
       .ruleset_generation_last = 5U,
       .law_head = kLawHead,
       .proper_time_rate = {1U, 2U}});
  assert(law_build.status == physics::LawStatus::Valid && law_build.law.has_value());
  const auto law_receipt = physics::validate_universe_law(
      *law_build.law,
      {.universe_id = kUniverse,
       .world_id = kWorld,
       .reference_frame_id = kFrame,
       .topology_generation = kTopology,
       .ruleset_generation = 4U,
       .active_law_head = kLawHead});
  assert(law_receipt.status == physics::LawStatus::Valid);
  request.law = {.universe_law = law_receipt,
                 .law_spec = {
                     .law_id = 42U,
                     .generation = 7U,
                     .universe_id = kUniverse,
                     .world_id = kWorld,
                     .reference_frame_id = kFrame,
                     .topology_generation = kTopology,
                     .ruleset_generation_first = 3U,
                     .ruleset_generation_last = 5U,
                     .law_head = kLawHead,
                     .proper_time_rate = {1U, 2U}},
                 .application = {.universe_id = kUniverse,
                                 .world_id = kWorld,
                                 .reference_frame_id = kFrame,
                                 .topology_generation = kTopology,
                                 .ruleset_generation = 4U,
                                 .active_law_head = kLawHead},
                 .proper_time_rate = {1U, 2U},
                 .universe_id = kUniverse,
                 .world_id = kWorld,
                 .reference_frame_id = kFrame,
                 .topology_generation = kTopology};

  request.metric = {
      .status = AcousticObservationStatusV1::Ready,
      .metric_id = 55U,
      .metric_head = 56U,
      .metric_digest = 57U,
      .context_digest = 58U,
      .dimension = dimension,
      .spreading_law = AcousticSpreadingLawV1::DeclaredDimensionPower,
      .spreading_exponent_q16 = kOne / 2U,
  };
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    request.metric.diagonal_q32[axis] = kQ32OneV1;
  }

  request.causal.status = physics::CausalityStatus::Ready;
  request.causal.topology_generation = kTopology;
  request.causal.receipt_digest = 61U;
  request.causal.propagation.status = physics::CausalityStatus::Ready;
  request.causal.propagation.source_event_id = kSourceEvent;
  request.causal.propagation.source_node_id = 1U;
  request.causal.propagation.source_tick = 10U;
  request.causal.propagation.arrival_count = 3U;
  request.causal.propagation.arrivals[0] = {.node_id = 1U, .earliest_tick = 10U};
  request.causal.propagation.arrivals[1] = {.node_id = 2U, .earliest_tick = 12U};
  request.causal.propagation.arrivals[2] = {.node_id = 3U, .earliest_tick = 13U};

  auto& metadata = request.codec_metadata;
  metadata.identity.profile = codec::mobius::ProfileV1::AudioSpectralSpatial;
  metadata.topology = codec::mobius::TopologyV1::Mobius;
  metadata.sample_rate_hz = 48'000U;
  metadata.time_bin_count = 64U;
  metadata.frequency_bin_count = 128U;
  metadata.spectral_basis_identity = 1'001U;
  metadata.spatial_basis_identity = 1'002U;
  metadata.object_layout_identity = 1'003U;
  metadata.hidden_axis_signature_mask = static_cast<std::uint16_t>(
      full_mask(dimension) & ~UINT16_C(0x0007));
  metadata.half_twist_enabled = true;
  metadata.frequency_orientation_at_seam =
      codec::mobius::OrientationV1::Reflected;
  metadata.phase_policy = codec::mobius::PhasePolicyV1::ConjugateOnTwist;

  request.material_count = 1U;
  request.materials[0] = {
      .status = AcousticObservationStatusV1::Ready,
      .material_id = 11U,
      .law_head = kLawHead,
      .material_digest = 12U,
      .medium = AcousticMediumKindV1::Gas,
      .admitted_mode_mask = mode_bit(AcousticMediumModeV1::Pressure),
      .propagation_speed_q16 = kOne,
      .base_transmission_q16 = kOne,
      .base_reflection_q16 = 0U,
      .base_reverb_q16 = 2'000U,
  };
  request.materials[0].absorption_per_unit_q16[0] = 500U;
  request.materials[0].absorption_per_unit_q16[1] = 1'000U;

  request.boundary_count = 1U;
  request.boundaries[0] = {
      .status = AcousticObservationStatusV1::Ready,
      .boundary_id = 21U,
      .topology_generation = kTopology,
      .source_node_id = 1U,
      .destination_node_id = 2U,
      .receipt_digest = 22U,
      .kind = AcousticBoundaryKindV1::PlaneSeam,
      .orientation = codec::mobius::OrientationV1::Reflected,
      .transmission_q16 = 60'000U,
      .absorption_q16 = 0U,
      .reflection_q16 = 3'000U,
      .reverb_q16 = 4'000U,
      .transit_delay_ticks = 2U,
      .phase_turn_q31 = 7,
      .admits_acoustic_transport = 1U,
  };

  request.path_count = 1U;
  auto& path = request.paths[0];
  path.path_id = 31U;
  path.emitter_id = 32U;
  path.event_id = 33U;
  path.causal_event_id = kSourceEvent;
  path.semantic_identity = 34U;
  path.caption_id = 35U;
  path.visual_cue_id = 36U;
  path.haptic_pattern_id = 37U;
  path.priority = 10U;
  path.known_axis_mask = full_mask(dimension);
  path.source_position_q16[0] = 4 * static_cast<std::int32_t>(kOne);
  path.source_position_q16[1] = 2 * static_cast<std::int32_t>(kOne);
  path.source_velocity_q16[0] = static_cast<std::int32_t>(kOne / 2U);
  path.tangent_q15[0] = 32'767;
  path.route_length_q16 = 4 * kOne;
  path.source_gain_q16 = kOne;
  path.occlusion_q16 = kOne;
  path.reverb_q16 = 1'000U;
  path.propagation_mode = AcousticPropagationModeV1::Pressure;
  path.material_id = 11U;
  path.arrival_node_id = 2U;
  path.boundary_count = 1U;
  path.boundary_ids[0] = 21U;
  path.band_count = 2U;
  path.accessibility_critical = true;
  path.bands[0] = {.center_frequency_millihz = 220'000U,
                   .amplitude_q16 = kOne,
                   .phase_turn_q31 = 123};
  path.bands[1] = {.center_frequency_millihz = 440'000U,
                   .amplitude_q16 = kOne / 2U,
                   .phase_turn_q31 = -456};
  return request;
}

void ready_path_is_causal_and_mobius_oriented() {
  const auto request = make_request();
  AcousticObservationOutputV1 output{};
  const auto status = build_observation_v1(request, {}, output);
  assert(status == AcousticObservationStatusV1::Ready);
  assert(output.receipt.ready());
  assert(output.object_count == 1U);
  assert(output.receipt.path_count == 1U);
  assert(output.receipt.bands_processed == 2U);
  assert(output.receipt.boundary_hops_processed == 1U);
  assert(output.receipt.critical_object_count == 1U);
  assert(output.receipt.codec_object_count == 1U);
  assert(output.codec_metadata.topology == codec::mobius::TopologyV1::Mobius);
  assert(output.codec_metadata.half_twist_enabled);
  assert(output.objects[0].arrival_tick == 16U);
  assert(output.objects[0].causal_delay_ticks == 6U);
  assert(output.objects[0].spatial_orientation ==
         codec::mobius::OrientationV1::Reflected);
  assert(output.objects[0].proper_time_scale_q16 == kOne / 2U);
  assert(output.objects[0].direction_q15[0] > 0);
  assert(output.objects[0].band_gain_q16[0] != 0U);
  assert(output.objects[0].band_gain_q16[0] !=
         output.objects[0].band_gain_q16[1]);
  assert(output.objects[0].shifted_frequency_millihz[0] != 220'000U);
  assert(output.equivalents[0].caption_id == 35U);
  assert(output.equivalents[0].visual_cue_id == 36U);
  assert(output.equivalents[0].haptic_pattern_id == 37U);
  assert(output.receipt.observation_digest != 0U);
  assert(std::strcmp(acoustic_observation_status_name_v1(status), "ready") == 0);
}

void dimensions_are_declared_and_bounded() {
  for (std::uint8_t dimension = 4U; dimension <= 12U; ++dimension) {
    auto request = make_request(dimension);
    for (std::size_t axis = 4U; axis < dimension; ++axis) {
      request.metric.diagonal_q32[axis] = kQ32OneV1;
    }
    AcousticObservationOutputV1 output{};
    assert(build_observation_v1(request, {}, output) ==
           AcousticObservationStatusV1::Ready);
    assert(output.objects[0].dimension == dimension);
    assert(output.objects[0].known_axis_mask == full_mask(dimension));
    assert(output.receipt.work_units == dimension + 1U + 2U + 4U);
  }

  auto invalid = make_request(4U);
  invalid.metric.spreading_exponent_q16 = 0U;
  AcousticObservationOutputV1 untouched{};
  untouched.object_count = 88U;
  assert(build_observation_v1(invalid, {}, untouched) ==
         AcousticObservationStatusV1::InvalidMetricReceipt);
  assert(untouched.object_count == 88U);
}

void missing_medium_vacuum_future_and_stale_receipts_reject_atomically() {
  auto request = make_request();
  AcousticObservationOutputV1 untouched{};
  untouched.object_count = 77U;
  request.paths[0].material_id = 99U;
  assert(build_observation_v1(request, {}, untouched) ==
         AcousticObservationStatusV1::MissingMedium);
  assert(untouched.object_count == 77U);

  request = make_request();
  request.materials[0].medium = AcousticMediumKindV1::Vacuum;
  request.materials[0].admitted_mode_mask =
      mode_bit(AcousticMediumModeV1::FieldConversion);
  assert(build_observation_v1(request, {}, untouched) ==
         AcousticObservationStatusV1::VacuumSoundRejected);
  assert(untouched.object_count == 77U);

  request = make_request();
  request.causal.propagation.arrivals[1].earliest_tick = 99U;
  assert(build_observation_v1(request, {}, untouched) ==
         AcousticObservationStatusV1::CausalNotArrived);
  assert(untouched.object_count == 77U);

  request = make_request();
  request.law.universe_law.receipt_digest++;
  assert(build_observation_v1(request, {}, untouched) ==
         AcousticObservationStatusV1::InvalidLawReceipt);
  assert(untouched.object_count == 77U);
}

void cancellation_deadline_and_work_budget_do_not_publish_partial_objects() {
  auto request = make_request();
  AcousticObservationOutputV1 output{};
  output.object_count = 42U;
  std::atomic_bool cancelled{true};
  assert(build_observation_v1(request,
                              {.cancellation_requested = &cancelled}, output) ==
         AcousticObservationStatusV1::Cancelled);
  assert(output.object_count == 42U);

  const auto deadline = std::chrono::steady_clock::now() -
                        std::chrono::milliseconds(1);
  assert(build_observation_v1(request,
                              {.has_deadline = true, .deadline = deadline},
                              output) ==
         AcousticObservationStatusV1::DeadlineExceeded);
  assert(output.object_count == 42U);

  assert(build_observation_v1(request, {.work_budget = 1U}, output) ==
         AcousticObservationStatusV1::WorkBudgetExceeded);
  assert(output.object_count == 42U);
}

void deterministic_rebuild_and_path_order_are_stable() {
  auto request = make_request();
  AcousticEmitterPathV1 second = request.paths[0];
  second.path_id = 40U;
  second.emitter_id = 41U;
  second.event_id = 42U;
  second.semantic_identity = 43U;
  second.caption_id = 44U;
  second.visual_cue_id = 45U;
  second.haptic_pattern_id = 46U;
  second.boundary_count = 0U;
  second.boundary_ids.fill(0U);
  request.path_count = 2U;
  request.paths[1] = second;
  AcousticObservationOutputV1 first_output{};
  AcousticObservationOutputV1 second_output{};
  assert(build_observation_v1(request, {}, first_output) ==
         AcousticObservationStatusV1::Ready);
  assert(build_observation_v1(request, {}, second_output) ==
         AcousticObservationStatusV1::Ready);
  assert(first_output.object_count == second_output.object_count);
  assert(first_output.receipt.observation_digest ==
         second_output.receipt.observation_digest);
  assert(first_output.objects[0] == second_output.objects[0]);
  assert(first_output.objects[1] == second_output.objects[1]);
  assert(first_output.receipt.observation_digest != 0U);

  auto unsorted = request;
  unsorted.paths[1].path_id = 1U;
  assert(build_observation_v1(unsorted, {}, second_output) ==
         AcousticObservationStatusV1::InvalidOrder);
}

}  // namespace

int main() {
  ready_path_is_causal_and_mobius_oriented();
  dimensions_are_declared_and_bounded();
  missing_medium_vacuum_future_and_stale_receipts_reject_atomically();
  cancellation_deadline_and_work_budget_do_not_publish_partial_objects();
  deterministic_rebuild_and_path_order_are_stable();
  std::cout << "acoustic observation v1 tests passed\n";
  return 0;
}
