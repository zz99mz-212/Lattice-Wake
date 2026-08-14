#include "codec/spectral/mobius/v1/mobius_color_field_v1.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

using namespace latticewake::codec::spectral::mobius::v1;
namespace topology = latticewake::codec::mobius;

topology::SpectralBasisV1 make_basis(std::uint8_t channels) {
  topology::SpectralBasisV1 basis{};
  basis.basis_family_identity = UINT64_C(0x535045435452414c);
  basis.channel_count = channels;
  for (std::size_t index = 0; index < channels; ++index) {
    basis.channels[index] = {
        .basis_identity = UINT64_C(0x1000) + index,
        .support_unit = topology::SupportUnitV1::NanometreQ16,
        .support_minimum = static_cast<std::int64_t>(index) * 5 * 65'536,
        .support_maximum =
            (static_cast<std::int64_t>(index) * 5 + 5) * 65'536,
        .normalization_q30 = UINT32_C(1) << 30U,
    };
  }
  return basis;
}

PlanV1 make_video_plan(std::uint32_t width = 8, std::uint32_t height = 6,
                       std::uint8_t channels = 4) {
  topology::FrameLayoutRequestV1 request{};
  request.identity.profile = topology::ProfileV1::Spectral64;
  request.topology = topology::TopologyV1::Mobius;
  request.width = width;
  request.height = height;
  request.tile_width = width > 3U ? 3 : static_cast<std::uint16_t>(width);
  request.tile_height = height > 2U ? 2 : static_cast<std::uint16_t>(height);
  request.bytes_per_sample = 2;
  request.resident_tile_window = 1;
  request.spectral_basis = make_basis(channels);
  PlanV1 plan{};
  topology::LayoutReceiptV1 layout_receipt{};
  assert(topology::build_frame_layout(request, {}, plan.video_layout,
                                      layout_receipt) ==
         topology::ErrorV1::None);
  plan.seed = UINT64_C(0x4c41545449434531);
  plan.tile_sample_capacity = 7;
  return plan;
}

PlanV1 make_audio_plan() {
  PlanV1 plan{};
  plan.domain = DomainV1::Audio;
  auto &metadata = plan.audio_metadata;
  metadata.topology = topology::TopologyV1::Mobius;
  metadata.sample_rate_hz = 48'000;
  metadata.time_bin_count = 8;
  metadata.frequency_bin_count = 6;
  metadata.spectral_basis_identity = UINT64_C(0x535045435452414c);
  metadata.spatial_basis_identity = UINT64_C(0x5350415449414c31);
  metadata.object_layout_identity = UINT64_C(0x4f424a4543543031);
  metadata.hidden_axis_signature_mask = UINT16_C(0x03f0);
  metadata.object_count = 2;
  metadata.rendered_voice_count = 3;
  metadata.accessibility_critical_cue_count = 2;
  metadata.half_twist_enabled = true;
  metadata.frequency_orientation_at_seam = topology::OrientationV1::Reflected;
  metadata.phase_policy = topology::PhasePolicyV1::ConjugateOnTwist;
  plan.seed = UINT64_C(0x415544494f4d4f42);
  plan.tile_sample_capacity = 5;
  return plan;
}

std::uint64_t sample_count(const PlanV1 &plan) {
  if (plan.domain == DomainV1::Video) {
    return plan.video_layout.total_sample_count;
  }
  return static_cast<std::uint64_t>(plan.audio_metadata.time_bin_count) *
         plan.audio_metadata.frequency_bin_count *
         (plan.audio_metadata.rendered_voice_count != 0U
              ? plan.audio_metadata.rendered_voice_count
              : 1U);
}

std::uint32_t luma(ColorQ16V1 color) {
  return (static_cast<std::uint32_t>(color.r) * 54U +
          static_cast<std::uint32_t>(color.g) * 183U +
          static_cast<std::uint32_t>(color.b) * 19U + 128U) /
         256U;
}

std::uint32_t axis(ColorQ16V1 color) {
  const auto rg =
      (static_cast<std::uint32_t>(color.r) + color.g) / 2U;
  return color.b >= rg ? color.b - rg : rg - color.b;
}

struct SinkContext final {
  std::vector<ColorQ16V1> values;
  std::vector<std::uint64_t> starts;
  bool contiguous = true;
  std::uint64_t expected_next = 0;
};

bool collect_tile(const ColorTileV1 &tile, void *opaque) noexcept {
  auto *context = static_cast<SinkContext *>(opaque);
  if (tile.samples.empty() || tile.first_index != context->expected_next) {
    context->contiguous = false;
  }
  context->starts.push_back(tile.first_index);
  context->values.insert(context->values.end(), tile.samples.begin(),
                         tile.samples.end());
  context->expected_next = tile.first_index + tile.samples.size();
  return true;
}

void plan_is_bound_to_existing_mobius_authority() {
  const auto plan = make_video_plan();
  PlanReceiptV1 receipt{};
  assert(inspect_plan_v1(plan, {}, receipt) == ErrorV1::None);
  assert(receipt.topology == topology::TopologyV1::Mobius);
  assert(receipt.descriptor_hash == plan.video_layout.descriptor_hash);
  assert(receipt.seam_hash != 0U);
  assert(receipt.sample_count == sample_count(plan));
  assert(receipt.plan_digest != 0U);

  auto forged = plan;
  forged.video_layout.descriptor_hash = 0;
  assert(inspect_plan_v1(forged, {}, receipt) == ErrorV1::InvalidTopology);
  auto planar = plan;
  planar.video_layout.topology = topology::TopologyV1::Planar;
  assert(inspect_plan_v1(planar, {}, receipt) == ErrorV1::InvalidTopology);
}

void palette_is_seeded_accessible_and_seam_identified() {
  auto plan = make_video_plan();
  PlanReceiptV1 receipt{};
  assert(inspect_plan_v1(plan, {}, receipt) == ErrorV1::None);
  const auto count = static_cast<std::size_t>(receipt.sample_count);
  std::vector<ColorQ16V1> palette(count);
  PaletteReceiptV1 palette_receipt{.palette_digest = 91};
  assert(generate_palette_v1(plan, {}, palette, {}, palette_receipt) ==
         ErrorV1::None);
  assert(palette_receipt.palette_digest != 0U);
  assert(palette_receipt.sample_count == count);
  assert(palette_receipt.sampling_operations == count);
  assert(palette_receipt.gamut_operations == count);
  assert(palette_receipt.accessibility_operations == count);
  for (const auto color : palette) {
    const auto background_luma = luma(plan.palette.background);
    const auto colour_luma = luma(color);
    const auto delta = colour_luma >= background_luma
                           ? colour_luma - background_luma
                           : background_luma - colour_luma;
    assert(delta >= plan.palette.minimum_luma_delta_q16);
    assert(axis(color) >= plan.palette.minimum_axis_delta_q16);
  }

  std::array<ColorQ16V1, 5> palette_scratch{};
  SinkContext palette_tiles{};
  PaletteReceiptV1 tiled_palette_receipt{};
  assert(generate_palette_tiles_v1(plan, {}, palette_scratch, collect_tile,
                                  &palette_tiles, {}, tiled_palette_receipt) ==
         ErrorV1::None);
  assert(palette_tiles.contiguous);
  assert(palette_tiles.values == palette);
  assert(tiled_palette_receipt.palette_digest == palette_receipt.palette_digest);
  assert(tiled_palette_receipt.caller_scratch_bytes ==
         sizeof(palette_scratch));

  for (std::uint32_t v = 0; v < plan.video_layout.height; ++v) {
    for (std::uint8_t channel = 0;
         channel < plan.video_layout.channel_count; ++channel) {
      ColorQ16V1 left{};
      ColorQ16V1 right{};
      assert(sample_palette_v1(plan, {}, 0, v, channel, left) ==
             ErrorV1::None);
      assert(sample_palette_v1(plan, {}, plan.video_layout.width - 1U,
                               plan.video_layout.height - 1U - v,
                               static_cast<std::uint8_t>(
                                   plan.video_layout.channel_count - 1U -
                                   channel),
                               right) == ErrorV1::None);
      assert(left == right);
    }
  }

  auto other = plan;
  other.seed ^= UINT64_C(0x0102030405060708);
  ColorQ16V1 original{};
  ColorQ16V1 changed{};
  assert(sample_palette_v1(plan, {}, 2, 2, 1, original) == ErrorV1::None);
  assert(sample_palette_v1(other, {}, 2, 2, 1, changed) == ErrorV1::None);
  assert(original != changed);
}

void fixed_point_boundary_rejects_nan_and_overflow() {
  const QuantizationV1 quantization{
      .mode = QuantizationModeV1::BoundedUniform, .step_q16 = 257};
  ColorQ16V1 output{11, 22, 33};
  const auto sentinel = output;
  assert(quantize_external_color_v1(std::numeric_limits<double>::quiet_NaN(),
                                    0.5, 0.5, quantization, output) ==
         ErrorV1::InvalidSample);
  assert(output == sentinel);
  assert(quantize_external_color_v1(std::numeric_limits<double>::infinity(),
                                    0.5, 0.5, quantization, output) ==
         ErrorV1::InvalidSample);
  assert(output == sentinel);
  assert(quantize_external_color_v1(-0.01, 0.5, 0.5, quantization, output) ==
         ErrorV1::InvalidSample);
  assert(output == sentinel);
  assert(quantize_external_color_v1(1.0, 0.5, 0.5, quantization, output) ==
         ErrorV1::None);
  assert(output.r == 65'535U - (65'535U % 257U));
  assert(output.g == (32'768U / 257U) * 257U);

  auto too_large = make_video_plan(8, 6, 4);
  LimitsV1 limits{};
  limits.maximum_samples = 1;
  PlanReceiptV1 receipt{};
  assert(inspect_plan_v1(too_large, limits, receipt) == ErrorV1::LimitExceeded);
}

void encode_decode_is_bijective_with_bounded_error_and_atomic_failure() {
  auto plan = make_video_plan(7, 5, 3);
  plan.quantization = {
      .mode = QuantizationModeV1::BoundedUniform, .step_q16 = 257};
  const auto count = static_cast<std::size_t>(sample_count(plan));
  std::vector<ColorQ16V1> input(count);
  for (std::size_t index = 0; index < count; ++index) {
    input[index] = {
        .r = static_cast<std::uint16_t>((index * 977U + 31U) & 0xffffU),
        .g = static_cast<std::uint16_t>((index * 577U + 97U) & 0xffffU),
        .b = static_cast<std::uint16_t>((index * 313U + 211U) & 0xffffU),
    };
  }
  std::vector<ColorQ16V1> encoded(count);
  std::vector<ColorQ16V1> restored(count);
  std::vector<ColorQ16V1> scratch(count);
  ReceiptV1 encode_receipt{};
  assert(transform_v1(plan, {}, OperationV1::Encode, input, encoded, scratch,
                      {}, encode_receipt) == ErrorV1::None);
  assert(encode_receipt.mapping_operations == count);
  assert(encode_receipt.colour_operations == count);
  assert(encode_receipt.digest_operations == count);
  assert(encode_receipt.maximum_error_q16 == 256U);
  ReceiptV1 decode_receipt{};
  assert(transform_v1(plan, {}, OperationV1::Decode, encoded, restored, scratch,
                      {}, decode_receipt) == ErrorV1::None);
  assert(encode_receipt.canonical_digest == decode_receipt.canonical_digest);
  assert(encode_receipt.stream_digest == decode_receipt.stream_digest);
  for (std::size_t index = 0; index < count; ++index) {
    assert(restored[index].r <= input[index].r);
    assert(static_cast<std::uint32_t>(input[index].r - restored[index].r) <
           257U);
    assert(static_cast<std::uint32_t>(input[index].g - restored[index].g) <
           257U);
    assert(static_cast<std::uint32_t>(input[index].b - restored[index].b) <
           257U);
    assert((restored[index].r % 257U) == 0U);
    assert((restored[index].g % 257U) == 0U);
    assert((restored[index].b % 257U) == 0U);
  }

  std::vector<ColorQ16V1> sentinel(count, ColorQ16V1{7, 8, 9});
  std::vector<ColorQ16V1> alias_scratch(count);
  ReceiptV1 sentinel_receipt{.stream_digest = 123};
  std::atomic_bool cancelled{true};
  assert(transform_v1(plan, {}, OperationV1::Encode, input, sentinel,
                      alias_scratch, {.cancelled = &cancelled},
                      sentinel_receipt) == ErrorV1::Cancelled);
  const ColorQ16V1 first_sentinel{7, 8, 9};
  for (const auto color : sentinel) {
    assert(color == first_sentinel);
  }
  assert(sentinel_receipt.stream_digest == 123U);
  assert(transform_v1(plan, {}, OperationV1::Encode, input, sentinel,
                      sentinel, {}, sentinel_receipt) == ErrorV1::AliasedBuffer);

  auto hostile = encoded;
  hostile[0].r = static_cast<std::uint16_t>(hostile[0].r + 1U);
  sentinel.assign(count, ColorQ16V1{12, 13, 14});
  assert(transform_v1(plan, {}, OperationV1::Decode, hostile, sentinel,
                      alias_scratch, {}, sentinel_receipt) ==
         ErrorV1::NonCanonicalSample);
  const ColorQ16V1 second_sentinel{12, 13, 14};
  for (const auto color : sentinel) {
    assert(color == second_sentinel);
  }
}

void tiled_paths_and_constant_time_index_are_consistent() {
  auto plan = make_video_plan(11, 7, 5);
  const auto count = static_cast<std::size_t>(sample_count(plan));
  std::vector<ColorQ16V1> input(count);
  for (std::size_t index = 0; index < count; ++index) {
    input[index] = {
        .r = static_cast<std::uint16_t>(index * 19U),
        .g = static_cast<std::uint16_t>(index * 37U),
        .b = static_cast<std::uint16_t>(index * 73U),
    };
  }
  std::vector<ColorQ16V1> encoded(count);
  std::vector<ColorQ16V1> full_scratch(count);
  ReceiptV1 full_receipt{};
  assert(transform_v1(plan, {}, OperationV1::Encode, input, encoded, full_scratch,
                      {}, full_receipt) == ErrorV1::None);
  std::array<ColorQ16V1, 4> tile_scratch{};
  SinkContext context{};
  ReceiptV1 tiled_receipt{};
  assert(encode_tiles_v1(plan, {}, input, tile_scratch, collect_tile, &context,
                        {}, tiled_receipt) == ErrorV1::None);
  assert(context.contiguous);
  assert(context.values == encoded);
  assert(tiled_receipt.tile_count ==
         (static_cast<std::uint64_t>(count) + tile_scratch.size() - 1U) /
             tile_scratch.size());
  assert(tiled_receipt.caller_scratch_bytes == sizeof(tile_scratch));
  assert(tiled_receipt.mapping_operations == count);
  assert(tiled_receipt.work_units == full_receipt.work_units);

  for (std::uint64_t index : {UINT64_C(0), UINT64_C(1), UINT64_C(17),
                              static_cast<std::uint64_t>(count - 1U)}) {
    ColorQ16V1 sought{};
    assert(seek_v1(plan, {}, OperationV1::Encode, input, index, sought) ==
           ErrorV1::None);
    assert(sought == encoded[static_cast<std::size_t>(index)]);
  }
  std::vector<ColorQ16V1> restored(count);
  ReceiptV1 decode_receipt{};
  assert(transform_v1(plan, {}, OperationV1::Decode, encoded, restored,
                      full_scratch, {}, decode_receipt) == ErrorV1::None);
  for (std::uint64_t canonical_index : {UINT64_C(0), UINT64_C(1), UINT64_C(17),
                                        static_cast<std::uint64_t>(count - 1U)}) {
    ColorQ16V1 sought{};
    assert(seek_v1(plan, {}, OperationV1::Decode, encoded, canonical_index,
                   sought) == ErrorV1::None);
    assert(sought == restored[static_cast<std::size_t>(canonical_index)]);
  }
}

void scaling_and_audio_contract_are_explicit() {
  const auto small = make_video_plan(2, 2, 2);
  const auto large = make_video_plan(8, 8, 2);
  std::vector<ColorQ16V1> small_input(sample_count(small), {1, 2, 3});
  std::vector<ColorQ16V1> small_output(small_input.size());
  std::vector<ColorQ16V1> small_scratch(small_input.size());
  ReceiptV1 small_receipt{};
  assert(transform_v1(small, {}, OperationV1::Encode, small_input,
                      small_output, small_scratch, {}, small_receipt) ==
         ErrorV1::None);
  std::vector<ColorQ16V1> large_input(sample_count(large), {1, 2, 3});
  std::vector<ColorQ16V1> large_output(large_input.size());
  std::vector<ColorQ16V1> large_scratch(large_input.size());
  ReceiptV1 large_receipt{};
  assert(transform_v1(large, {}, OperationV1::Encode, large_input,
                      large_output, large_scratch, {}, large_receipt) ==
         ErrorV1::None);
  assert(small_receipt.mapping_operations == small_receipt.sample_count);
  assert(large_receipt.mapping_operations == large_receipt.sample_count);
  assert(large_receipt.sample_count == small_receipt.sample_count * 16U);
  assert(large_receipt.mapping_operations ==
         small_receipt.mapping_operations * 16U);
  assert(large_receipt.colour_operations ==
         small_receipt.colour_operations * 16U);
  assert(large_receipt.digest_operations ==
         small_receipt.digest_operations * 16U);

  const auto audio = make_audio_plan();
  PlanReceiptV1 audio_receipt{};
  assert(inspect_plan_v1(audio, {}, audio_receipt) == ErrorV1::None);
  assert(audio_receipt.domain == DomainV1::Audio);
  assert(audio_receipt.width == audio.audio_metadata.time_bin_count);
  assert(audio_receipt.height == audio.audio_metadata.frequency_bin_count);
  assert(audio_receipt.spectral_channels ==
         audio.audio_metadata.rendered_voice_count);
  std::vector<ColorQ16V1> audio_field(audio_receipt.sample_count);
  PaletteReceiptV1 generated{};
  assert(generate_palette_v1(audio, {}, audio_field, {}, generated) ==
         ErrorV1::None);
  assert(generated.descriptor_hash == audio_receipt.descriptor_hash);
  assert(generated.seam_hash == audio_receipt.seam_hash);
}

} // namespace

int main() {
  plan_is_bound_to_existing_mobius_authority();
  palette_is_seeded_accessible_and_seam_identified();
  fixed_point_boundary_rejects_nan_and_overflow();
  encode_decode_is_bijective_with_bounded_error_and_atomic_failure();
  tiled_paths_and_constant_time_index_are_consistent();
  scaling_and_audio_contract_are_explicit();
  return 0;
}
