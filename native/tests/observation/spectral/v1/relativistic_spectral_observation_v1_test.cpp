#include "observation/spectral/v1/relativistic_spectral_observation_v1.hpp"

#include <array>
#include <atomic>
#include <cstring>
#include <iostream>
#include <string_view>

namespace {

namespace spectral = latticewake::observation::spectral::v1;

int failures = 0;

template <typename Value>
void fill_object_bytes(Value &value, std::uint8_t fill) {
  auto *bytes = reinterpret_cast<std::uint8_t *>(&value);
  for (std::size_t index = 0; index < sizeof(Value); ++index) {
    bytes[index] = fill;
  }
}

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

spectral::LawBindingV1 mobius_law() {
  spectral::LawBindingV1 law{};
  law.universe_id = 11;
  law.world_id = 22;
  law.reference_frame_id = 33;
  law.coordinate_head = 44;
  law.law_head = 55;
  law.causal_head = 66;
  law.material_head = 77;
  law.field_head = 88;
  law.portal_head = 99;
  law.topology_generation = 3;
  law.universe_tick = 10;
  law.dimension = 12;
  law.active_axis_mask = UINT16_C(0x0fff);

  law.metric.metric_id = 101;
  law.metric.metric_head = 45;
  law.metric.dimension = law.dimension;
  law.metric.active_axis_mask = law.active_axis_mask;
  law.metric.metric_digest = 102;
  for (std::size_t axis = 0; axis < law.dimension; ++axis) {
    law.metric.diagonal_q32[axis] = INT64_C(1) << 32U;
  }

  law.proper_time.law_head = law.law_head;
  law.proper_time.universe_tick = law.universe_tick;
  law.proper_time.proper_subticks = law.universe_tick;
  law.proper_time.rate_numerator = 1;
  law.proper_time.rate_denominator = 2;
  law.proper_time.receipt_digest = 103;

  law.spectral_basis.basis_id = 104;
  law.spectral_basis.generation = 5;
  law.spectral_basis.procedural_seed = 105;
  law.spectral_basis.basis_digest = 106;
  law.spectral_basis.band_count = 4;
  law.spectral_basis.topology = spectral::TopologyV1::Mobius;
  for (std::size_t band = 0; band < law.spectral_basis.band_count; ++band) {
    law.spectral_basis.bands[band] = {
        .band_id = static_cast<std::uint64_t>(200U + band),
        .center_q16 = static_cast<std::uint32_t>((100U + 100U * band) << 16U),
        .support_width_q16 = UINT32_C(50) << 16U,
        .normalization_q30 = spectral::kQ30OneV1,
    };
  }

  law.mobius.binding_id = 107;
  law.mobius.spectral_generation = 8;
  law.mobius.spatial_generation = 9;
  law.mobius.spectral_basis_id = law.spectral_basis.basis_id;
  law.mobius.spatial_basis_id = 108;
  law.mobius.binding_digest = 109;
  law.mobius.topology = spectral::TopologyV1::Mobius;
  law.mobius.half_twist_enabled = true;
  law.mobius.spectral_orientation = spectral::OrientationV1::Reflected;
  law.mobius.spatial_orientation = spectral::OrientationV1::Reflected;
  return law;
}

spectral::WaveEmitterReceiptV1 emitter(const spectral::LawBindingV1 &law) {
  spectral::WaveEmitterReceiptV1 value{};
  value.emitter_id = 10;
  value.law_head = law.law_head;
  value.proper_time_receipt_digest = law.proper_time.receipt_digest;
  value.metric_head = law.metric.metric_head;
  value.coordinate_head = law.coordinate_head;
  value.field_head = law.field_head;
  value.basis_id = law.spectral_basis.basis_id;
  value.emission_tick = 2;
  value.semantic_cue_id = 501;
  value.dimension = law.dimension;
  value.mode = spectral::WaveModeV1::ElectromagneticLike;
  value.band_energy_q30[0] = spectral::kQ30OneV1 / 2U;
  value.band_energy_q30[1] = spectral::kQ30OneV1 / 4U;
  value.band_energy_q30[2] = spectral::kQ30OneV1 / 8U;
  value.band_energy_q30[3] = spectral::kQ30OneV1 / 16U;
  return value;
}

spectral::WaveObserverReceiptV1 observer(const spectral::LawBindingV1 &law) {
  spectral::WaveObserverReceiptV1 value{};
  value.observer_id = 20;
  value.law_head = law.law_head;
  value.proper_time_receipt_digest = law.proper_time.receipt_digest;
  value.metric_head = law.metric.metric_head;
  value.coordinate_head = law.coordinate_head;
  value.field_head = law.field_head;
  value.basis_id = law.spectral_basis.basis_id;
  value.observation_tick = law.universe_tick;
  value.dimension = law.dimension;
  value.visible_axis_mask = UINT16_C(0x0007);
  value.visible_axis = {0, 1, 2};
  value.visible_sign = {1, 1, 1};
  value.position_q16[0] = static_cast<std::int32_t>(4U << 16U);
  value.velocity_q30[0] = static_cast<std::int32_t>(spectral::kQ30OneV1 / 8U);
  return value;
}

spectral::WaveMaterialReceiptV1 material(const spectral::LawBindingV1 &law) {
  spectral::WaveMaterialReceiptV1 value{};
  value.material_id = 30;
  value.law_head = law.law_head;
  value.proper_time_receipt_digest = law.proper_time.receipt_digest;
  value.metric_head = law.metric.metric_head;
  value.material_head = law.material_head;
  value.field_head = law.field_head;
  value.basis_id = law.spectral_basis.basis_id;
  value.dimension = law.dimension;
  value.supports_electromagnetic = true;
  value.supports_acoustic = true;
  value.medium_speed_q16 = spectral::kQ16OneV1;
  value.occlusion_q16 = UINT32_C(6553); // 0.1
  for (std::size_t band = 0; band < law.spectral_basis.band_count; ++band) {
    value.absorption_q16[band] = UINT32_C(16384); // 0.25
    value.scattering_q16[band] = UINT32_C(16384); // 0.25
  }
  return value;
}

spectral::WavePortalReceiptV1 portal(const spectral::LawBindingV1 &law) {
  spectral::WavePortalReceiptV1 value{};
  value.portal_id = 40;
  value.law_head = law.law_head;
  value.proper_time_receipt_digest = law.proper_time.receipt_digest;
  value.metric_head = law.metric.metric_head;
  value.causal_head = law.causal_head;
  value.field_head = law.field_head;
  value.portal_head = law.portal_head;
  value.source_universe_id = law.universe_id;
  value.source_world_id = law.world_id;
  value.destination_universe_id = 111;
  value.destination_world_id = 112;
  value.dimension = law.dimension;
  value.spatial_orientation = spectral::OrientationV1::Reflected;
  value.half_twist_enabled = true;
  value.causal_delay_ticks = 1;
  for (std::size_t band = 0; band < law.spectral_basis.band_count; ++band) {
    value.transmission_q16[band] = UINT32_C(49152); // 0.75
  }
  return value;
}

spectral::WavePathReceiptV1 path(std::uint64_t path_id,
                                 const spectral::LawBindingV1 &law,
                                 std::uint8_t interaction_count) {
  spectral::WavePathReceiptV1 value{};
  value.path_id = path_id;
  value.law_head = law.law_head;
  value.proper_time_receipt_digest = law.proper_time.receipt_digest;
  value.causal_head = law.causal_head;
  value.metric_head = law.metric.metric_head;
  value.emitter_id = 10;
  value.observer_id = 20;
  value.emission_tick = 2;
  value.dimension = law.dimension;
  value.emitter_index = 0;
  value.observer_index = 0;
  value.interaction_count = interaction_count;
  value.mode = spectral::WaveModeV1::ElectromagneticLike;
  value.transport_axis = 0;
  value.distance_q16 = UINT32_C(4) << 16U;
  value.travel_ticks = path_id == 50 ? 2U : 1U;
  value.causal_delay_ticks = path_id == 50 ? 1U : 0U;
  value.interactions[0] = {.kind = spectral::InteractionKindV1::Material,
                           .index = 0};
  if (interaction_count > 1U) {
    value.interactions[1] = {.kind = spectral::InteractionKindV1::Portal,
                             .index = 0};
  }
  return value;
}

spectral::SemanticCueReceiptV1 cue(std::uint64_t cue_id,
                                   std::uint64_t path_id) {
  return {.cue_id = cue_id,
          .path_id = path_id,
          .caption_id = cue_id + 100U,
          .visual_cue_id = cue_id + 200U,
          .audio_cue_id = cue_id + 300U,
          .haptic_cue_id = cue_id + 400U,
          .pattern_id = cue_id + 500U,
          .accessibility_critical = true};
}

struct Fixture final {
  spectral::LawBindingV1 law = mobius_law();
  spectral::WaveEmitterReceiptV1 emitter_value = emitter(law);
  spectral::WaveObserverReceiptV1 observer_value = observer(law);
  spectral::WaveMaterialReceiptV1 material_value = material(law);
  spectral::WavePortalReceiptV1 portal_value = portal(law);
  std::array<spectral::WavePathReceiptV1, 2> path_values = {
      path(50, law, 2), path(60, law, 1)};
  std::array<spectral::SemanticCueReceiptV1, 2> cues = {
      cue(501, 50), cue(502, 60)};

  [[nodiscard]] spectral::ObservationInputV1 input() const noexcept {
    return {.law = law,
            .emitters = std::span<const spectral::WaveEmitterReceiptV1>(
                &emitter_value, 1),
            .observers = std::span<const spectral::WaveObserverReceiptV1>(
                &observer_value, 1),
            .materials = std::span<const spectral::WaveMaterialReceiptV1>(
                &material_value, 1),
            .portals = std::span<const spectral::WavePortalReceiptV1>(
                &portal_value, 1),
            .paths = std::span<const spectral::WavePathReceiptV1>(
                path_values.data(), path_values.size()),
            .semantic_cues =
                std::span<const spectral::SemanticCueReceiptV1>(cues.data(),
                                                                 cues.size())};
  }
};

void mobius_observation_is_bounded_and_semantic() {
  Fixture fixture;
  spectral::ObservationOutputV1 output{};
  const auto status = spectral::observe_v1(fixture.input(), {}, output);
  expect(status == spectral::ObservationStatusV1::Ready,
         "D12 Mobius observation is admitted");
  expect(output.band_count == 4U && output.arrival_count == 2U &&
             output.semantic_cue_count == 2U,
         "sparse paths become bounded arrivals and copied semantic cues");
  expect(output.arrivals[0].arrival_tick == 6U &&
             output.arrivals[1].arrival_tick == 3U,
         "finite travel, portal, and causal delays are retained");
  expect(output.arrivals[0].frequency_ratio_q30 < spectral::kQ30OneV1,
         "receding relative motion produces a bounded redshift ratio");
  expect(output.arrivals[0].attenuation_q30 < spectral::kQ30OneV1 &&
             output.arrivals[0].scattering_q30 != 0U &&
             output.arrivals[0].occlusion_q30 != 0U,
         "dimensional spreading, material attenuation, scattering, and occlusion are observed");
  expect(output.arrivals[0].hidden_axis_mask == UINT16_C(0x0ff8) &&
             output.arrivals[0].projection_weight_q30 < spectral::kQ30OneV1,
         "D12 hidden axes are represented as a bounded projection factor");
  expect(output.arrivals[0].spectral_orientation == spectral::OrientationV1::Normal &&
             output.arrivals[1].spectral_orientation == spectral::OrientationV1::Reflected,
         "a portal half-twist composes with the native Mobius seam orientation");
  expect(output.semantic_cues[0].caption_id == 601U &&
             output.semantic_cues[0].visual_cue_id == 701U &&
             output.semantic_cues[0].audio_cue_id == 801U &&
             output.semantic_cues[0].haptic_cue_id == 901U &&
             output.semantic_cues[0].pattern_id == 1001U,
         "non-color accessibility identities survive spectral derivation");
  expect(output.receipt.observation_digest != 0 &&
             output.receipt.work_units == 20U &&
             output.receipt.topology == spectral::TopologyV1::Mobius,
         "receipt pins basis, topology, and sparse work");
}

void acoustic_requires_a_medium() {
  Fixture fixture;
  fixture.material_value.supports_acoustic = false;
  fixture.emitter_value.mode = spectral::WaveModeV1::AcousticMedium;
  fixture.path_values[0].mode = spectral::WaveModeV1::AcousticMedium;
  fixture.path_values[1].mode = spectral::WaveModeV1::AcousticMedium;
  spectral::ObservationOutputV1 output{};
  fill_object_bytes(output, 0xA5U);
  const auto before = output;
  const auto status = spectral::observe_v1(fixture.input(), {}, output);
  expect(status == spectral::ObservationStatusV1::AcousticVacuum,
         "ordinary acoustic propagation through vacuum is rejected");
  expect(std::memcmp(&before, &output, sizeof(output)) == 0,
         "acoustic rejection does not partially publish output");
}

void cancellation_and_stale_receipts_are_atomic() {
  Fixture fixture;
  spectral::ObservationOutputV1 output{};
  fill_object_bytes(output, 0x5AU);
  const auto before = output;
  std::atomic_bool cancelled{true};
  const auto cancelled_status = spectral::observe_v1(
      fixture.input(), {.cancelled = &cancelled}, output);
  expect(cancelled_status == spectral::ObservationStatusV1::Cancelled &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "cancellation leaves the caller output byte-for-byte unchanged");

  cancelled.store(false, std::memory_order_relaxed);
  fixture.emitter_value.law_head += 1U;
  const auto stale_status = spectral::observe_v1(fixture.input(), {}, output);
  expect(stale_status == spectral::ObservationStatusV1::InvalidEmitterReceipt &&
             std::memcmp(&before, &output, sizeof(output)) == 0,
         "stale emitter law receipt is rejected without a commit");
}

void causal_future_is_rejected() {
  Fixture fixture;
  fixture.path_values[1].travel_ticks = 100U;
  spectral::ObservationOutputV1 output{};
  fill_object_bytes(output, 0xC3U);
  const auto before = output;
  const auto status = spectral::observe_v1(fixture.input(), {}, output);
  expect(status == spectral::ObservationStatusV1::CausalViolation,
         "an arrival beyond the observer tick is not fabricated");
  expect(std::memcmp(&before, &output, sizeof(output)) == 0,
         "causal rejection is copy-commit safe");
}

} // namespace

int main() {
  mobius_observation_is_bounded_and_semantic();
  acoustic_requires_a_medium();
  cancellation_and_stale_receipts_are_atomic();
  causal_future_is_rejected();
  if (failures != 0) {
    std::cerr << failures << " relativistic spectral observation test(s) failed\n";
  }
  return failures == 0 ? 0 : 1;
}
