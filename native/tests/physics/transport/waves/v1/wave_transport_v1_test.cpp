#include "physics/transport/waves/v1/wave_transport_v1.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>

namespace wave = latticewake::physics::transport::waves::v1;

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

wave::MatrixQ24V1 identity_matrix(std::uint8_t dimension) {
  wave::MatrixQ24V1 matrix{};
  for (std::size_t axis = 0; axis < dimension; ++axis)
    matrix.component[axis * wave::kMaximumAxesV1 + axis] = wave::kQ24OneV1;
  return matrix;
}

wave::MatrixQ24V1 swap_first_two_axes(std::uint8_t dimension) {
  auto matrix = identity_matrix(dimension);
  matrix.component[0] = 0;
  matrix.component[1] = wave::kQ24OneV1;
  matrix.component[wave::kMaximumAxesV1] = wave::kQ24OneV1;
  matrix.component[wave::kMaximumAxesV1 + 1U] = 0;
  return matrix;
}

wave::MatrixQ24V1 negate_first_axis(std::uint8_t dimension) {
  auto matrix = identity_matrix(dimension);
  matrix.component[0] = -wave::kQ24OneV1;
  return matrix;
}

wave::WaveTransportContextV1 make_context(std::uint8_t dimension) {
  wave::WaveTransportContextV1 context{};
  context.universe_id = 0x1001;
  context.world_id = 0x2002;

  context.metric.receipt_id = 11;
  context.metric.metric_head = 12;
  context.metric.universe_id = context.universe_id;
  context.metric.world_id = context.world_id;
  context.metric.coordinate_head = 13;
  context.metric.dimension = dimension;
  context.metric.active_axis_mask = wave::active_axis_mask_v1(dimension);
  for (std::size_t axis = 0; axis < dimension; ++axis)
    context.metric.diagonal_q24[axis] = wave::kQ24OneV1;
  context.metric.vacuum_speed_q24 = wave::kQ24OneV1;
  context.metric.maximum_path_length_q24 = 100 * wave::kQ24OneV1;
  wave::seal_metric_v1(context.metric);

  context.law.receipt_id = 21;
  context.law.law_head = 22;
  context.law.universe_id = context.universe_id;
  context.law.world_id = context.world_id;
  context.law.parent_law_head = 23;
  context.law.metric_head = context.metric.metric_head;
  context.law.causal_head = 32;
  context.law.dimension = dimension;
  context.law.active_axis_mask = wave::active_axis_mask_v1(dimension);
  context.law.tick_hz = wave::kCanonicalTickHzV1;
  context.law.generation = 2;
  context.law.observer_proper_time_numerator = 2;
  context.law.observer_proper_time_denominator = 1;
  context.law.maximum_work_units = 100'000;
  wave::seal_law_v1(context.law);

  context.field.field_id = 41;
  context.field.field_head = 42;
  context.field.universe_id = context.universe_id;
  context.field.world_id = context.world_id;
  context.field.dimension = dimension;
  context.field.maximum_mode_id = static_cast<std::uint8_t>(dimension * 4U - 1U);
  context.field.active_mode_mask = (UINT64_C(1) << (dimension * 4U)) - 1U;
  context.field.active_mode_mask_low =
      static_cast<std::uint16_t>(context.field.active_mode_mask);
  context.field.active_polarization_mask =
      dimension >= wave::kMaximumPolarizationsV1
          ? static_cast<std::uint8_t>(UINT8_MAX)
          : static_cast<std::uint8_t>((UINT16_C(1) << dimension) - 1U);
  context.field.minimum_frequency_q24 = wave::kQ24OneV1 / 100;
  context.field.maximum_frequency_q24 = 100 * wave::kQ24OneV1;
  wave::seal_field_v1(context.field);

  context.causal.receipt_id = 31;
  context.causal.causal_head = context.law.causal_head;
  context.causal.universe_id = context.universe_id;
  context.causal.world_id = context.world_id;
  context.causal.topology_generation = 33;
  context.causal.law_head = context.law.law_head;
  context.causal.observation_tick = 100;
  context.causal.maximum_transit_ticks = 20;
  context.causal.maximum_interactions = wave::kMaximumInteractionsV1;
  wave::seal_causal_v1(context.causal);

  context.observer.observer_id = 51;
  context.observer.node_id = 3;
  context.observer.universe_id = context.universe_id;
  context.observer.world_id = context.world_id;
  context.observer.dimension = dimension;
  context.observer.velocity.component[1] = wave::kQ24OneV1 / 10;

  context.material_count = 2;
  auto& vacuum = context.materials[0];
  vacuum.material_id = 1;
  vacuum.material_head = 101;
  vacuum.universe_id = context.universe_id;
  vacuum.world_id = context.world_id;
  vacuum.kind = wave::MediumKindV1::Vacuum;
  vacuum.dimension = dimension;
  vacuum.signal_speed_q24 = wave::kQ24OneV1;
  vacuum.refractive_index_q24 = wave::kQ24OneV1;
  vacuum.field_head = context.field.field_head;
  wave::seal_material_v1(vacuum);
  auto& gas = context.materials[1];
  gas.material_id = 10;
  gas.material_head = 110;
  gas.universe_id = context.universe_id;
  gas.world_id = context.world_id;
  gas.kind = wave::MediumKindV1::Gas;
  gas.dimension = dimension;
  gas.signal_speed_q24 = wave::kQ24OneV1 / 2;
  gas.refractive_index_q24 = wave::kQ24OneV1 * 2;
  gas.absorption_basis_points = 500;
  gas.scattering_basis_points = 250;
  gas.field_head = context.field.field_head;
  wave::seal_material_v1(gas);

  context.boundary_count = 2;
  auto& refractor = context.boundaries[0];
  refractor.boundary_id = 20;
  refractor.boundary_head = 120;
  refractor.universe_id = context.universe_id;
  refractor.world_id = context.world_id;
  refractor.source_node_id = 1;
  refractor.destination_node_id = 2;
  refractor.transform_id = 200;
  refractor.kind = wave::BoundaryKindV1::Refractor;
  refractor.dimension = dimension;
  refractor.medium_before_id = 1;
  refractor.medium_after_id = 10;
  refractor.refractive_index_before_q24 = wave::kQ24OneV1;
  refractor.refractive_index_after_q24 = wave::kQ24OneV1 * 2;
  refractor.transform = swap_first_two_axes(dimension);
  wave::seal_boundary_v1(refractor);
  auto& seam = context.boundaries[1];
  seam.boundary_id = 30;
  seam.boundary_head = 130;
  seam.universe_id = context.universe_id;
  seam.world_id = context.world_id;
  seam.source_node_id = 2;
  seam.destination_node_id = 3;
  seam.transform_id = 300;
  seam.kind = wave::BoundaryKindV1::Seam;
  seam.dimension = dimension;
  seam.medium_before_id = 10;
  seam.medium_after_id = 10;
  seam.transit_ticks = 2;
  seam.scattering_basis_points = 250;
  seam.transform = negate_first_axis(dimension);
  wave::seal_boundary_v1(seam);
  wave::seal_context_v1(context);
  return context;
}

wave::WavePacketV1 make_photon(std::uint8_t dimension) {
  wave::WavePacketV1 packet{};
  packet.packet_id = 1;
  packet.stable_order_key = 1;
  packet.source_event_id = 500;
  packet.source_node_id = 1;
  packet.emitted_tick = 10;
  packet.kind = wave::WaveKindV1::PhotonLikeRadiance;
  packet.dimension = dimension;
  packet.mode_id = 0;
  packet.polarization_mask = 1;
  packet.medium_id = 1;
  packet.direction.component[0] = wave::kQ24OneV1;
  packet.path_length_q24 = 4 * wave::kQ24OneV1;
  packet.frequency_q24 = 4 * wave::kQ24OneV1;
  packet.amplitude_q24 = wave::kQ24OneV1;
  packet.emission_redshift_q24 = wave::kQ24OneV1 * 4 / 5;
  packet.causal_event_id = 700;
  return packet;
}

wave::WaveInteractionBatchV1 make_interactions() {
  wave::WaveInteractionBatchV1 interactions{};
  interactions.interaction_count = 2;
  interactions.interactions[0] = {.packet_id = 1,
                                  .boundary_index = 0,
                                  .distance_from_source_q24 = wave::kQ24OneV1,
                                  .causal_event_id = 700};
  interactions.interactions[1] = {.packet_id = 1,
                                  .boundary_index = 1,
                                  .distance_from_source_q24 = 2 * wave::kQ24OneV1,
                                  .causal_event_id = 700};
  return interactions;
}

void test_admission_and_dimension_limits() {
  for (std::uint8_t dimension = wave::kMinimumOperationalDimensionV1;
       dimension <= wave::kMaximumOperationalDimensionV1; ++dimension) {
    auto context = make_context(dimension);
    wave::ContextAdmissionReceiptV1 admission{};
    expect(wave::validate_context_v1(context, admission) == wave::WaveTransportStatusV1::Ready,
           "D4-D12 admitted metric/law/field/causal/material/boundary receipts");
    expect(admission.context_digest == context.context_digest && admission.receipt_digest != 0,
           "context admission receipt pins a canonical digest");
    auto tampered = context;
    ++tampered.law.generation;
    wave::ContextAdmissionReceiptV1 tampered_admission{};
    expect(wave::validate_context_v1(tampered, tampered_admission) ==
               wave::WaveTransportStatusV1::NonCanonicalDigest,
           "tampered admitted law is rejected before transport");
    auto packet = make_photon(dimension);
    wave::WavePacketBatchV1 packets{};
    packets.packet_count = 1;
    packets.packets[0] = packet;
    const auto interactions = make_interactions();
    wave::WaveObservationBatchV1 output{};
    const auto transport_status =
        wave::transport_v1(context, admission, packets, interactions, {}, output);
    if (transport_status != wave::WaveTransportStatusV1::Ready)
      std::cerr << "dimension " << static_cast<unsigned>(dimension) << " status "
                << static_cast<unsigned>(transport_status) << " admission "
                << static_cast<unsigned>(admission.status) << '\n';
    expect(transport_status == wave::WaveTransportStatusV1::Ready,
           "one sparse photon path transports in every operational dimension");
    expect(output.observation_count == 1 && output.observations[0].dimension == dimension,
           "observation retains only admitted active dimensions");
  }
}

void test_finite_propagation_redshift_refraction_and_seam() {
  auto context = make_context(4);
  wave::ContextAdmissionReceiptV1 admission{};
  expect(wave::validate_context_v1(context, admission) == wave::WaveTransportStatusV1::Ready,
         "test context admitted");
  wave::WavePacketBatchV1 packets{};
  packets.packet_count = 1;
  packets.packets[0] = make_photon(4);
  const auto interactions = make_interactions();
  wave::WaveObservationBatchV1 output{};
  expect(wave::transport_v1(context, admission, packets, interactions, {}, output) ==
             wave::WaveTransportStatusV1::Ready,
         "finite path produces an observation");
  const auto& observation = output.observations[0];
  expect((observation.flags & static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Arrived)) !=
             0U,
         "arrival is only published after finite propagation");
  expect(observation.arrival_tick == 19 && observation.observer_proper_subticks == 38,
         "medium-specific signal travel and seam transit contribute to observer proper-time");
  expect((observation.flags & static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Refracted)) !=
             0U &&
             (observation.flags & static_cast<std::uint16_t>(wave::WaveObservationFlagV1::CrossedSeam)) !=
                 0U,
         "refractive and seam transforms remain visible as derived flags");
  expect((observation.flags & static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Redshifted)) !=
             0U &&
             (observation.flags & static_cast<std::uint16_t>(wave::WaveObservationFlagV1::DopplerShifted)) !=
                 0U &&
             observation.observed_frequency_q24 < packets.packets[0].frequency_q24,
         "emission redshift and observer Doppler shift are deterministic fixed-point effects");
  expect(observation.observed_radiance_q24 > 0 && observation.observed_pressure_q24 == 0,
         "photon-like packet yields radiance, not pressure");
  expect(observation.arrival_direction.component[1] != 0,
         "portal/seam-free refractor still bends the packet through its admitted matrix");
  expect(output.receipt.work_units == 17 && output.receipt.interaction_count == 2,
         "sparse work receipt counts packet plus ordered interactions");

  auto late_context = context;
  late_context.causal.observation_tick = 12;
  wave::seal_causal_v1(late_context.causal);
  wave::seal_context_v1(late_context);
  wave::ContextAdmissionReceiptV1 late_admission{};
  expect(wave::validate_context_v1(late_context, late_admission) ==
             wave::WaveTransportStatusV1::Ready,
         "late observer context remains admitted");
  wave::WaveObservationBatchV1 late_output{};
  expect(wave::transport_v1(late_context, late_admission, packets, interactions, {}, late_output) ==
             wave::WaveTransportStatusV1::Ready &&
             (late_output.observations[0].flags &
              static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Arrived)) == 0U &&
             late_output.observations[0].observed_radiance_q24 == 0,
         "a packet beyond the observer tick cannot become an early observation");
}

void test_sound_medium_requirement_and_occlusion() {
  auto context = make_context(4);
  wave::ContextAdmissionReceiptV1 admission{};
  expect(wave::validate_context_v1(context, admission) == wave::WaveTransportStatusV1::Ready,
         "sound test context admitted");
  wave::WavePacketBatchV1 sound{};
  sound.packet_count = 1;
  sound.packets[0] = make_photon(4);
  sound.packets[0].kind = wave::WaveKindV1::PhononLikePressure;
  sound.packets[0].medium_id = 0;
  wave::WaveObservationBatchV1 output{};
  expect(wave::transport_v1(context, admission, sound, {}, {}, output) ==
             wave::WaveTransportStatusV1::MediumRequired,
         "phonon-like sound cannot propagate in vacuum");
  sound.packets[0].medium_id = 10;
  sound.packets[0].causal_event_id = 701;
  wave::WaveInteractionBatchV1 occlusion{};
  occlusion.interaction_count = 1;
  auto& boundary = context.boundaries[0];
  boundary.boundary_id = 20;
  boundary.boundary_head = 120;
  boundary.kind = wave::BoundaryKindV1::Occluder;
  boundary.transform_id = 0;
  boundary.medium_before_id = 10;
  boundary.medium_after_id = 10;
  boundary.transmission_basis_points = 0;
  boundary.transform = identity_matrix(4);
  wave::seal_boundary_v1(boundary);
  wave::seal_context_v1(context);
  expect(wave::validate_context_v1(context, admission) == wave::WaveTransportStatusV1::Ready,
         "occluder context remains admitted after resealing");
  occlusion.interactions[0] = {.packet_id = 1,
                               .boundary_index = 0,
                               .distance_from_source_q24 = wave::kQ24OneV1,
                               .causal_event_id = 701};
  expect(wave::transport_v1(context, admission, sound, occlusion, {}, output) ==
             wave::WaveTransportStatusV1::Ready,
         "medium-bound sound reaches the occluder observation lane");
  const auto flags = output.observations[0].flags;
  expect((flags & static_cast<std::uint16_t>(wave::WaveObservationFlagV1::Blocked)) != 0U &&
             output.observations[0].observed_pressure_q24 == 0,
         "occlusion removes pressure without mutating the source packet");
}

void test_cancellation_and_copy_commit() {
  auto context = make_context(4);
  wave::ContextAdmissionReceiptV1 admission{};
  expect(wave::validate_context_v1(context, admission) == wave::WaveTransportStatusV1::Ready,
         "cancellation context admitted");
  wave::WavePacketBatchV1 packets{};
  packets.packet_count = 1;
  packets.packets[0] = make_photon(4);
  const auto interactions = make_interactions();
  wave::WaveObservationBatchV1 output{};
  output.observation_count = 99;
  output.receipt.status = wave::WaveTransportStatusV1::InvalidPacket;
  const auto before = output;
  std::atomic_bool cancelled{true};
  expect(wave::transport_v1(context, admission, packets, interactions,
                            {.cancellation_requested = &cancelled}, output) ==
             wave::WaveTransportStatusV1::Cancelled &&
             output.observation_count == before.observation_count &&
             output.receipt.status == before.receipt.status,
         "cancellation discards the local candidate and preserves caller output");
  auto bad_admission = admission;
  ++bad_admission.context_digest;
  expect(wave::transport_v1(context, bad_admission, packets, interactions, {}, output) ==
             wave::WaveTransportStatusV1::InvalidReceipt &&
             output.observation_count == before.observation_count,
         "copied or tampered admission cannot publish a derived frame");
}

}  // namespace

int main() {
  test_admission_and_dimension_limits();
  test_finite_propagation_redshift_refraction_and_seam();
  test_sound_medium_requirement_and_occlusion();
  test_cancellation_and_copy_commit();
  std::cout << "wave transport v1 tests passed\n";
  return 0;
}
