#include "audio/codec/mobius/v1/mobius_audio_codec_v1.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

using namespace latticewake::audio::codec::mobius_v1;

PlanV1 make_plan(std::uint16_t phase_origin = 7) {
  PlanV1 plan{};
  plan.metadata.topology = TopologyV1::Mobius;
  plan.metadata.sample_rate_hz = 48'000;
  plan.metadata.time_bin_count = 2;
  plan.metadata.frequency_bin_count = 5; // full real block = 8 samples
  plan.metadata.spectral_basis_identity = UINT64_C(0x535045435452554d);
  plan.metadata.spatial_basis_identity = UINT64_C(0x5350415449414c31);
  plan.metadata.object_layout_identity = UINT64_C(0x4f424a4543543031);
  plan.metadata.object_count = 3;
  plan.metadata.rendered_voice_count = 3;
  plan.metadata.half_twist_enabled = true;
  plan.metadata.frequency_orientation_at_seam = OrientationV1::Reflected;
  plan.metadata.phase_policy = PhasePolicyV1::ConjugateOnTwist;
  plan.spatial_channel_count = 3;
  plan.maximum_coefficients_per_tile = 7;
  plan.phase_origin_bin = phase_origin;
  return plan;
}

HardwareBudgetV1 make_budget() {
  HardwareBudgetV1 budget{};
  budget.maximum_coefficients_per_tile = 7;
  budget.maximum_scratch_bytes = kMaximumScratchBytesV1;
  return budget;
}

void layout_and_indexed_seek_are_o1() {
  const auto plan = make_plan();
  const auto budget = make_budget();
  LayoutV1 layout{};
  assert(build_layout(plan, budget, layout) == ErrorV1::None);
  assert(layout.full_frequency_bin_count == 8);
  assert(layout.pcm_sample_count == 48);
  assert(layout.emitted_coefficient_count == 30);
  assert(layout.full_hermitian_coefficient_count == 48);
  assert(layout.tile_count == 5);

  for (std::uint64_t linear = 0; linear < 30; ++linear) {
    CoefficientAddressV1 address{};
    assert(coefficient_address(plan, linear, address) == ErrorV1::None);
    std::uint64_t inverse = 0;
    assert(coefficient_index(plan, address, inverse) == ErrorV1::None);
    assert(inverse == linear);
  }
  CoefficientAddressV1 seam_address{};
  assert(coefficient_address(plan, 3, seam_address) == ErrorV1::None);
  assert(seam_address.frequency_bin == 1);
  assert(seam_address.orientation == OrientationV1::Reflected);
  seam_address.orientation = OrientationV1::Normal;
  std::uint64_t ignored = 99;
  assert(coefficient_index(plan, seam_address, ignored) ==
         ErrorV1::SeamMismatch);
  assert(ignored == 99);
}

void seam_is_one_twist_and_not_a_periodic_reflection() {
  const auto plan = make_plan(0);
  PhaseAddressV1 origin{};
  assert(normalize_phase_coordinate(plan, 0, 1, origin) == ErrorV1::None);
  assert(origin.phase_bin == 0 && origin.spatial_channel == 1 &&
         origin.orientation == OrientationV1::Normal);

  PhaseAddressV1 cursor = origin;
  for (int step = 0; step < 8; ++step) {
    PhaseAddressV1 next{};
    assert(step_phase(plan, cursor, true, next) == ErrorV1::None);
    cursor = next;
  }
  assert(cursor.phase_bin == 0 && cursor.spatial_channel == 1 &&
         cursor.orientation == OrientationV1::Reflected);
  for (int step = 0; step < 8; ++step) {
    PhaseAddressV1 next{};
    assert(step_phase(plan, cursor, true, next) == ErrorV1::None);
    cursor = next;
  }
  assert(cursor.phase_bin == 0 && cursor.spatial_channel == 1 &&
         cursor.orientation == OrientationV1::Normal);

  PhaseAddressV1 negative{};
  assert(normalize_phase_coordinate(plan, -1, 1, negative) == ErrorV1::None);
  assert(negative.phase_bin == 7 && negative.spatial_channel == 1 &&
         negative.orientation == OrientationV1::Reflected);
}

std::array<std::int32_t, 48> make_pcm();

void operation_count_scales_with_emitted_coefficients() {
  auto small = make_plan(0);
  small.metadata.time_bin_count = 1;
  small.spatial_channel_count = 1;
  small.maximum_coefficients_per_tile = 3;
  auto large = small;
  large.metadata.time_bin_count = 4;
  large.metadata.frequency_bin_count = 9;
  large.spatial_channel_count = 2;
  large.maximum_coefficients_per_tile = 5;
  auto run = [](const PlanV1 &plan) {
    HardwareBudgetV1 budget{};
    budget.maximum_coefficients_per_tile = plan.maximum_coefficients_per_tile;
    LayoutV1 layout{};
    assert(build_layout(plan, budget, layout) == ErrorV1::None);
    std::vector<std::int32_t> pcm(layout.pcm_sample_count, 17);
    std::vector<ComplexQ31V1> output(layout.emitted_coefficient_count);
    std::vector<ComplexQ31V1> scratch(layout.emitted_coefficient_count);
    ReceiptV1 receipt{};
    assert(encode(EncodeRequestV1{.plan = plan,
                                 .pcm_q31 = pcm,
                                 .output_coefficients = output,
                                 .caller_scratch_coefficients = scratch,
                                 .budget = budget},
                  receipt) == ErrorV1::None);
    assert(receipt.tile_count ==
           (layout.emitted_coefficient_count +
            plan.maximum_coefficients_per_tile - 1U) /
               plan.maximum_coefficients_per_tile);
    return std::pair<std::uint64_t, std::uint64_t>{
        receipt.operation_count, layout.emitted_coefficient_count};
  };
  const auto small_measurement = run(small);
  const auto large_measurement = run(large);
  assert(large_measurement.second > small_measurement.second);
  // The implementation's fixed per-coefficient work stays bounded while
  // tile count changes only the bounded polling overhead.
  assert(large_measurement.first * small_measurement.second <=
         small_measurement.first * large_measurement.second + 256U);
}

void tile_streaming_keeps_scratch_bounded_and_indexed() {
  const auto plan = make_plan();
  const auto pcm = make_pcm();
  auto budget = make_budget();
  TileDescriptorV1 tile{};
  assert(tile_descriptor(plan, budget, 1, tile) == ErrorV1::None);
  assert(tile.first_coefficient == 7 && tile.coefficient_count == 7);

  std::array<ComplexQ31V1, 7> tile_output{};
  std::array<ComplexQ31V1, 7> tile_scratch{};
  ReceiptV1 tile_receipt{};
  assert(encode_tile(EncodeTileRequestV1{.plan = plan,
                                        .tile = tile,
                                        .pcm_q31 = pcm,
                                        .output_coefficients = tile_output,
                                        .caller_scratch_coefficients =
                                            tile_scratch,
                                        .budget = budget},
                     tile_receipt) == ErrorV1::None);
  assert(tile_receipt.tile_sequence == 1);
  assert(tile_receipt.tile_coefficient_count == 7);
  assert(tile_receipt.peak_scratch_bytes ==
         7U * sizeof(ComplexQ31V1));

  std::array<ComplexQ31V1, 30> full_output{};
  std::array<ComplexQ31V1, 30> full_scratch{};
  ReceiptV1 full_receipt{};
  assert(encode(EncodeRequestV1{.plan = plan,
                               .pcm_q31 = pcm,
                               .output_coefficients = full_output,
                               .caller_scratch_coefficients = full_scratch,
                               .budget = budget},
                full_receipt) == ErrorV1::None);
  for (std::size_t index = 0; index < tile_output.size(); ++index) {
    assert(tile_output[index] == full_output[tile.first_coefficient + index]);
  }

  std::array<DecodedSampleV1, 14> decoded_samples{};
  std::array<DecodedSampleV1, 14> decoded_scratch{};
  ReceiptV1 decode_receipt{};
  assert(decode_tile(DecodeTileRequestV1{.plan = plan,
                                        .tile = tile,
                                        .input_coefficients = tile_output,
                                        .output_samples = decoded_samples,
                                        .caller_scratch_samples =
                                            decoded_scratch,
                                        .budget = budget},
                     decode_receipt) == ErrorV1::None);
  assert(decode_receipt.decoded_tile_sample_count > 0);
  assert(decode_receipt.decoded_tile_sample_count <= decoded_samples.size());
  assert(decode_receipt.peak_scratch_bytes ==
         7U * 2U * sizeof(DecodedSampleV1));
  for (std::size_t index = 0;
       index < decode_receipt.decoded_tile_sample_count; ++index) {
    assert(decoded_samples[index].pcm_index < pcm.size());
    assert(decoded_samples[index].sample_q31 ==
           pcm[decoded_samples[index].pcm_index]);
  }

  std::array<ComplexQ31V1, 7> sentinel_output{};
  sentinel_output.fill({.real_q31 = 901, .imaginary_q31 = 902});
  const auto sentinel_before = sentinel_output;
  const std::atomic_bool cancelled{true};
  assert(encode_tile(EncodeTileRequestV1{.plan = plan,
                                        .tile = tile,
                                        .pcm_q31 = pcm,
                                        .output_coefficients = sentinel_output,
                                        .caller_scratch_coefficients =
                                            tile_scratch,
                                        .budget = budget,
                                        .control = {.cancelled = &cancelled}},
                     tile_receipt) == ErrorV1::Cancelled);
  assert(sentinel_output == sentinel_before);
}

std::array<std::int32_t, 48> make_pcm() {
  std::array<std::int32_t, 48> pcm{};
  for (std::size_t index = 0; index < pcm.size(); ++index) {
    const auto signed_index = static_cast<std::int32_t>(index);
    pcm[index] = (signed_index * 97) - 2'000;
  }
  return pcm;
}

std::array<SemanticSidebandV1, 2> make_sidebands() {
  return std::array<SemanticSidebandV1, 2>{
      SemanticSidebandV1{.source_id = 11,
                         .caption_id = 101,
                         .haptic_pattern_id = 201,
                         .visual_cue_id = 301,
                         .time_bin = 0,
                         .spatial_channel = 1,
                         .priority = 4,
                         .accessibility_critical = true},
      SemanticSidebandV1{.source_id = 12,
                         .caption_id = 102,
                         .haptic_pattern_id = 202,
                         .visual_cue_id = 302,
                         .time_bin = 1,
                         .spatial_channel = 2,
                         .priority = 3,
                         .accessibility_critical = false}};
}

void lossless_roundtrip_preserves_real_signal_and_hermitian_view() {
  const auto plan = make_plan();
  const auto budget = make_budget();
  const auto pcm = make_pcm();
  const auto sidebands = make_sidebands();
  std::array<ComplexQ31V1, 30> encoded{};
  std::array<ComplexQ31V1, 30> encode_scratch{};
  std::array<SemanticSidebandV1, 2> encoded_sidebands{};
  std::array<SemanticSidebandV1, 2> encode_sideband_scratch{};
  ReceiptV1 encode_receipt{.error = ErrorV1::InvalidPlan};

  EncodeRequestV1 encode_request{
      .plan = plan,
      .pcm_q31 = pcm,
      .semantic_sidebands = sidebands,
      .output_coefficients = encoded,
      .output_sidebands = encoded_sidebands,
      .caller_scratch_coefficients = encode_scratch,
      .caller_scratch_sidebands = encode_sideband_scratch,
      .budget = budget,
  };
  assert(encode(encode_request, encode_receipt) == ErrorV1::None);
  assert(encode_receipt.error == ErrorV1::None);
  assert(encode_receipt.emitted_coefficient_count == 30);
  assert(encode_receipt.full_hermitian_coefficient_count == 48);
  assert(encode_receipt.hermitian_constraints_preserved);
  assert(encode_receipt.seam_roundtrip_verified);
  assert(encode_receipt.operation_count > encoded.size());
  assert(encode_receipt.operation_count < encoded.size() * 8U);
  assert(encoded_sidebands == sidebands);

  // Moving the chart origin across the seam reverses spatial order and
  // conjugates the phase; this is the codec's structural Möbius coupling.
  const auto unswitched_plan = make_plan(0);
  std::array<ComplexQ31V1, 30> unswitched{};
  std::array<ComplexQ31V1, 30> unswitched_scratch{};
  std::array<SemanticSidebandV1, 2> unswitched_sidebands{};
  std::array<SemanticSidebandV1, 2> unswitched_sideband_scratch{};
  ReceiptV1 unswitched_receipt{};
  assert(encode(EncodeRequestV1{.plan = unswitched_plan,
                               .pcm_q31 = pcm,
                               .semantic_sidebands = sidebands,
                               .output_coefficients = unswitched,
                               .output_sidebands = unswitched_sidebands,
                               .caller_scratch_coefficients =
                                   unswitched_scratch,
                               .caller_scratch_sidebands =
                                   unswitched_sideband_scratch,
                               .budget = budget},
                unswitched_receipt) == ErrorV1::None);
  for (std::uint16_t frequency = 1; frequency < 5; ++frequency) {
    for (std::uint16_t spatial = 0; spatial < 3; ++spatial) {
      const auto switched_index =
          static_cast<std::size_t>(frequency) * 3U + spatial;
      const auto unswitched_index =
          static_cast<std::size_t>(frequency) * 3U + (2U - spatial);
      auto expected = unswitched[unswitched_index];
      expected.imaginary_q31 = -expected.imaginary_q31;
      assert(encoded[switched_index] == expected);
    }
  }

  std::array<ComplexQ31V1, 48> full_spectrum{};
  assert(expand_hermitian(plan, encoded, full_spectrum) == ErrorV1::None);
  std::uint64_t hermitian_operations = 0;
  assert(verify_hermitian(plan, full_spectrum, hermitian_operations) ==
         ErrorV1::None);
  assert(hermitian_operations > 0);

  std::array<std::int32_t, 48> decoded{};
  std::array<std::int32_t, 48> decode_scratch{};
  std::array<SemanticSidebandV1, 2> decoded_sidebands{};
  std::array<SemanticSidebandV1, 2> decode_sideband_scratch{};
  ReceiptV1 decode_receipt{};
  DecodeRequestV1 decode_request{
      .plan = plan,
      .input_coefficients = encoded,
      .input_sidebands = encoded_sidebands,
      .output_pcm_q31 = decoded,
      .output_sidebands = decoded_sidebands,
      .caller_scratch_pcm_q31 = decode_scratch,
      .caller_scratch_sidebands = decode_sideband_scratch,
      .budget = budget,
  };
  assert(decode(decode_request, decode_receipt) == ErrorV1::None);
  assert(decoded == pcm);
  assert(decoded_sidebands == sidebands);
  assert(decode_receipt.hermitian_constraints_preserved);
  assert(decode_receipt.operation_count > encoded.size());
}

void bounded_error_and_adaptive_backend_are_explicit() {
  auto plan = make_plan();
  plan.quantization_mode = QuantizationModeV1::BoundedError;
  plan.quantization_step_q31 = 4;
  plan.declared_maximum_absolute_error_q31 = 4;
  auto budget = make_budget();
  budget.requested_backend = BackendV1::GpuCandidate;
  budget.acceleration.capability_present = true;
  budget.acceleration.exact_cpu_parity = true;
  budget.acceleration.measured_benefit = true;
  FallbackReasonV1 fallback = FallbackReasonV1::None;
  assert(select_backend(budget, fallback) == BackendV1::CpuScalar);
  assert(fallback == FallbackReasonV1::GpuCapabilityUnavailable);

  const auto pcm = make_pcm();
  std::array<ComplexQ31V1, 30> encoded{};
  std::array<ComplexQ31V1, 30> scratch{};
  std::array<SemanticSidebandV1, 2> sidebands = make_sidebands();
  std::array<SemanticSidebandV1, 2> sideband_scratch{};
  ReceiptV1 receipt{};
  assert(encode(EncodeRequestV1{.plan = plan,
                               .pcm_q31 = pcm,
                               .semantic_sidebands = sidebands,
                               .output_coefficients = encoded,
                               .output_sidebands = sidebands,
                               .caller_scratch_coefficients = scratch,
                               .caller_scratch_sidebands = sideband_scratch,
                               .budget = budget},
                receipt) == ErrorV1::AliasedBuffer);
  // Use a distinct output sideband buffer after proving alias rejection.
  std::array<SemanticSidebandV1, 2> output_sidebands{};
  assert(encode(EncodeRequestV1{.plan = plan,
                               .pcm_q31 = pcm,
                               .semantic_sidebands = sidebands,
                               .output_coefficients = encoded,
                               .output_sidebands = output_sidebands,
                               .caller_scratch_coefficients = scratch,
                               .caller_scratch_sidebands = sideband_scratch,
                               .budget = budget},
                receipt) == ErrorV1::None);
  assert(receipt.guaranteed_maximum_absolute_error_q31 == 4);
  std::array<std::int32_t, 48> decoded{};
  std::array<std::int32_t, 48> decode_scratch{};
  std::array<SemanticSidebandV1, 2> decoded_sidebands{};
  std::array<SemanticSidebandV1, 2> decode_sideband_scratch{};
  assert(decode(DecodeRequestV1{.plan = plan,
                               .input_coefficients = encoded,
                               .input_sidebands = output_sidebands,
                               .output_pcm_q31 = decoded,
                               .output_sidebands = decoded_sidebands,
                               .caller_scratch_pcm_q31 = decode_scratch,
                               .caller_scratch_sidebands = decode_sideband_scratch,
                               .budget = budget},
                receipt) == ErrorV1::None);
  for (std::size_t index = 0; index < pcm.size(); ++index) {
    assert(std::abs(static_cast<int>(decoded[index]) -
                    static_cast<int>(pcm[index])) <= 4);
  }
}

void cancellation_and_hostile_inputs_are_copy_commit() {
  const auto plan = make_plan();
  const auto budget = make_budget();
  const auto pcm = make_pcm();
  const auto sidebands = make_sidebands();
  std::array<ComplexQ31V1, 30> output{};
  std::array<ComplexQ31V1, 30> scratch{};
  std::array<SemanticSidebandV1, 2> output_sidebands{};
  std::array<SemanticSidebandV1, 2> sideband_scratch{};
  output.fill({.real_q31 = 77, .imaginary_q31 = 88});
  output_sidebands.fill({.source_id = 777, .caption_id = 778});
  const auto output_before = output;
  const auto sidebands_before = output_sidebands;
  ReceiptV1 receipt{.error = ErrorV1::InvalidPlan};
  const std::atomic_bool cancelled{true};
  assert(encode(EncodeRequestV1{.plan = plan,
                               .pcm_q31 = pcm,
                               .semantic_sidebands = sidebands,
                               .output_coefficients = output,
                               .output_sidebands = output_sidebands,
                               .caller_scratch_coefficients = scratch,
                               .caller_scratch_sidebands = sideband_scratch,
                               .budget = budget,
                               .control = {.cancelled = &cancelled}},
                receipt) == ErrorV1::Cancelled);
  assert(output == output_before);
  assert(output_sidebands == sidebands_before);
  assert(receipt.error == ErrorV1::InvalidPlan);

  auto good_output = output_before;
  auto good_sidebands = sidebands;
  std::array<SemanticSidebandV1, 2> good_scratch_sidebands{};
  assert(encode(EncodeRequestV1{.plan = plan,
                               .pcm_q31 = pcm,
                               .semantic_sidebands = sidebands,
                               .output_coefficients = good_output,
                               .output_sidebands = good_sidebands,
                               .caller_scratch_coefficients = good_output,
                               .caller_scratch_sidebands = good_scratch_sidebands,
                               .budget = budget},
                receipt) == ErrorV1::AliasedBuffer);

  // Endpoints of a real spectrum are constrained to zero imaginary phase.
  good_output[0].imaginary_q31 = 1;
  std::array<std::int32_t, 48> decoded{};
  std::array<std::int32_t, 48> decode_scratch{};
  std::array<SemanticSidebandV1, 2> decoded_sidebands{};
  std::array<SemanticSidebandV1, 2> decode_sideband_scratch{};
  decoded.fill(1234);
  const auto decoded_before = decoded;
  assert(decode(DecodeRequestV1{.plan = plan,
                               .input_coefficients = good_output,
                               .input_sidebands = good_sidebands,
                               .output_pcm_q31 = decoded,
                               .output_sidebands = decoded_sidebands,
                               .caller_scratch_pcm_q31 = decode_scratch,
                               .caller_scratch_sidebands = decode_sideband_scratch,
                               .budget = budget},
                receipt) == ErrorV1::HermitianViolation);
  assert(decoded == decoded_before);
}

} // namespace

int main() {
  layout_and_indexed_seek_are_o1();
  seam_is_one_twist_and_not_a_periodic_reflection();
  operation_count_scales_with_emitted_coefficients();
  tile_streaming_keeps_scratch_bounded_and_indexed();
  lossless_roundtrip_preserves_real_signal_and_hermitian_view();
  bounded_error_and_adaptive_backend_are_explicit();
  cancellation_and_hostile_inputs_are_copy_commit();
  return 0;
}
