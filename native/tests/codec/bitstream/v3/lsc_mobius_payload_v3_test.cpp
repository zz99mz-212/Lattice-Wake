#include "codec/bitstream/v3/lsc_mobius_payload_v3.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <span>
#include <vector>

namespace {

using namespace latticewake::codec::lsc::v3;
namespace mobius = latticewake::codec::mobius;
namespace transform = latticewake::codec::transform;

std::uint16_t get_u16(std::span<const std::uint8_t> bytes, std::size_t at) {
  return static_cast<std::uint16_t>(bytes[at]) |
         static_cast<std::uint16_t>(bytes[at + 1U] << 8U);
}

std::uint32_t get_u32(std::span<const std::uint8_t> bytes, std::size_t at) {
  std::uint32_t result = 0;
  for (unsigned byte = 0; byte < 4U; ++byte)
    result |= static_cast<std::uint32_t>(bytes[at + byte]) << (byte * 8U);
  return result;
}

std::uint64_t get_u64(std::span<const std::uint8_t> bytes, std::size_t at) {
  std::uint64_t result = 0;
  for (unsigned byte = 0; byte < 8U; ++byte)
    result |= static_cast<std::uint64_t>(bytes[at + byte]) << (byte * 8U);
  return result;
}

mobius::SpectralBasisV1 basis() {
  mobius::SpectralBasisV1 result{};
  result.basis_family_identity = UINT64_C(0x4d4f42495553434f);
  result.channel_count = 2;
  result.channels[0] = {.basis_identity = UINT64_C(0x1001),
                        .support_unit = mobius::SupportUnitV1::NormalizedQ30,
                        .support_minimum = 0,
                        .support_maximum = 1'000,
                        .normalization_q30 = UINT32_C(1) << 30U};
  result.channels[1] = {.basis_identity = UINT64_C(0x1002),
                        .support_unit = mobius::SupportUnitV1::NormalizedQ30,
                        .support_minimum = 1'001,
                        .support_maximum = 2'000,
                        .normalization_q30 = UINT32_C(1) << 30U};
  return result;
}

PayloadPlanV3 plan() {
  PayloadPlanV3 result{};
  result.topology = TopologyV3::Mobius;
  result.color_width = 5;
  result.color_height = 3;
  result.color_channels = 2;
  result.audio_time_bins = 4;
  result.audio_frequency_bins = 4;
  result.audio_channels = 2;
  result.tile_width = 3;
  result.tile_height = 2;
  result.color_component_layout = transform::ComponentLayoutV1::ScalarChannels;
  result.audio_component_layout = transform::ComponentLayoutV1::ComplexInterleaved;
  result.color_signed_precision_bits = 17;
  result.audio_signed_precision_bits = 17;
  result.color_restart_interval_pixels = 3;
  result.audio_restart_interval_pixels = 3;
  result.color_phase_policy = mobius::PhasePolicyV1::PreserveComplex;
  result.color_metadata = {
      .model = ColorModelV3::SpectralLinear,
      .transfer = TransferFunctionV3::Linear,
      .primaries = PrimariesV3::Spectral,
      .white_point = WhitePointV3::None,
      .alpha_mode = AlphaModeV3::Opaque,
      .metadata_flags = UINT32_C(0x00000023),
      .reference_white_q30 = UINT32_C(1) << 30U,
      .black_level_q30 = 3,
      .peak_luminance_q16 = 700U << 16U,
      .surround_luminance_q16 = 100U << 16U,
      .basis_identity = UINT64_C(0x434f4c4f525f4241),
  };
  result.audio_metadata = {
      .sample_rate_hz = 48'000,
      .time_bins = 4,
      .frequency_bins = 4,
      .spectral_basis_identity = UINT64_C(0x415544494f5f5350),
      .spatial_basis_identity = UINT64_C(0x415544494f5f5350),
      .object_layout_identity = UINT64_C(0x5350415449414c31),
      .object_count = 2,
      .rendered_voice_count = 2,
      .accessibility_critical_cue_count = 2,
      .accessibility_cue_count = 3,
      .hidden_axis_signature_mask = 0x0012,
      .accessibility_cue_mask =
          static_cast<std::uint16_t>(AccessibilityCueV3::LuminanceContrast) |
          static_cast<std::uint16_t>(AccessibilityCueV3::PhaseSonification) |
          static_cast<std::uint16_t>(AccessibilityCueV3::DistanceAttenuation),
      .phase_policy = mobius::PhasePolicyV1::ConjugateOnTwist,
      .seam_phase_turn_q31 = 0,
  };
  result.color_basis = basis();
  return result;
}

std::vector<std::int32_t> signal(std::size_t count, std::int32_t seed) {
  std::vector<std::int32_t> result(count);
  for (std::size_t index = 0; index < result.size(); ++index)
    result[index] = seed + static_cast<std::int32_t>((index * 19U) % 211U) -
                    static_cast<std::int32_t>(index % 7U) * 3;
  return result;
}

struct Encoded final {
  PayloadPlanV3 plan{};
  LayoutReceiptV3 layout{};
  ReceiptV3 receipt{};
  std::vector<std::uint8_t> bytes;
  std::vector<std::uint8_t> staging;
  std::vector<std::int32_t> color;
  std::vector<std::int32_t> audio;
  std::vector<std::int32_t> workspace;
};

Encoded encode_fixture() {
  Encoded result{};
  result.plan = plan();
  assert(validate_plan(result.plan, {}, result.layout) == ErrorV3::None);
  result.color = signal(result.plan.color_width * result.plan.color_height *
                            result.plan.color_channels,
                        -250);
  result.audio = signal(result.plan.audio_time_bins *
                            result.plan.audio_frequency_bins *
                            result.plan.audio_channels,
                        111);
  result.bytes.assign(result.layout.stream_bytes, 0xa5U);
  result.staging.assign(result.layout.stream_bytes, 0x5aU);
  result.workspace.assign(
      static_cast<std::size_t>(result.layout.required_workspace_bytes /
                                sizeof(std::int32_t)),
      0);
  assert(encode_v3(result.plan, {}, result.color, result.audio, result.bytes,
                   result.staging, result.workspace, {}, result.receipt));
  assert(result.receipt.bytes == result.layout.stream_bytes);
  return result;
}

void sha_and_independent_fixed_syntax() {
  const std::array<std::uint8_t, 3> abc{'a', 'b', 'c'};
  const DigestV3 digest = sha256_v3(abc);
  constexpr std::array<std::uint8_t, 32> expected{
      0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40,
      0xde, 0x5d, 0xae, 0x22, 0x23, 0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17,
      0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
  assert(digest.bytes == expected);

  const Encoded fixture = encode_fixture();
  const auto bytes = std::span<const std::uint8_t>(fixture.bytes);
  assert(std::equal(kMagic.begin(), kMagic.end(), bytes.begin()));
  assert(get_u16(bytes, 4U) == kMajor && get_u16(bytes, 6U) == kMinor);
  assert(get_u16(bytes, 8U) == kHeaderBytes);
  assert(get_u16(bytes, 10U) == kTileHeaderBytes);
  assert(get_u16(bytes, 12U) == kIndexHeaderBytes);
  assert(get_u16(bytes, 14U) == kIndexEntryBytes);
  assert(get_u32(bytes, 44U) == fixture.layout.tile_count);
  assert(get_u64(bytes, 124U) == kMetadataBytes);
  assert(get_u64(bytes, 140U) == fixture.layout.basis_bytes);
  assert(get_u64(bytes, 164U) + get_u64(bytes, 172U) == bytes.size());

  // A decoder that knows only the fixed syntax can walk every independently
  // recoverable tile using the fixed-size index entries.
  const std::uint64_t index_offset = get_u64(bytes, 164U);
  const std::uint32_t count = get_u32(bytes, 44U);
  std::uint64_t previous = get_u64(bytes, 148U);
  for (std::uint32_t sequence = 0; sequence < count; ++sequence) {
    const auto entry = bytes.subspan(static_cast<std::size_t>(
                                         index_offset + kIndexHeaderBytes +
                                         static_cast<std::uint64_t>(sequence) *
                                             kIndexEntryBytes),
                                     kIndexEntryBytes);
    assert(get_u32(entry, 0U) == sequence);
    assert(get_u64(entry, 8U) == previous);
    assert(get_u64(entry, 16U) == previous + kTileHeaderBytes);
    assert(get_u32(bytes.subspan(static_cast<std::size_t>(previous),
                                 kTileHeaderBytes),
                   0U) == sequence);
    previous = get_u64(entry, 16U) + get_u64(entry, 24U);
  }
  assert(previous == index_offset);
}

void round_trip_and_o_one_seek() {
  const Encoded fixture = encode_fixture();
  std::vector<std::int32_t> color(fixture.color.size(), 7);
  std::vector<std::int32_t> audio(fixture.audio.size(), 8);
  std::vector<std::int32_t> color_staging(color.size(), 9);
  std::vector<std::int32_t> audio_staging(audio.size(), 10);
  std::vector<std::int32_t> workspace(fixture.workspace.size());
  PayloadPlanV3 decoded_plan{};
  ReceiptV3 decoded_receipt{.bytes = 1};
  const ResultV3 decoded = decode_v3(fixture.bytes, color, audio,
                                     color_staging, audio_staging, workspace,
                                     {}, {}, decoded_plan, decoded_receipt);
  if (!decoded)
    std::cerr << "decode error: " << error_name_v3(decoded.error) << " "
              << decoded.detail << '\n';
  assert(decoded);
  assert(color == fixture.color && audio == fixture.audio);
  assert(decoded_plan.topology == TopologyV3::Mobius);
  assert(decoded_plan.audio_metadata.accessibility_cue_mask ==
         fixture.plan.audio_metadata.accessibility_cue_mask);
  assert(decoded_receipt.stream_digest == fixture.receipt.stream_digest);
  for (std::uint32_t sequence = 0; sequence < fixture.layout.tile_count;
       ++sequence) {
    TileLocatorV3 locator{};
    assert(seek_tile_v3(fixture.bytes, sequence, true, locator));
    assert(locator.sequence == sequence && locator.payload_bytes > 0U);
  }
}

void hostile_input_and_atomic_cancellation() {
  Encoded fixture = encode_fixture();
  auto corrupt = fixture.bytes;
  const std::uint64_t index_offset = get_u64(corrupt, 164U);
  const std::uint64_t tile_offset = get_u64(
      std::span<const std::uint8_t>(corrupt).subspan(
          static_cast<std::size_t>(index_offset + kIndexHeaderBytes),
          kIndexEntryBytes),
      8U);
  corrupt[static_cast<std::size_t>(tile_offset + kTileHeaderBytes)] ^= 0x80U;
  TileLocatorV3 locator{};
  assert(seek_tile_v3(corrupt, 0, true, locator).error == ErrorV3::CorruptTile);
  std::vector<std::int32_t> color(fixture.color.size(), 0x1111);
  std::vector<std::int32_t> audio(fixture.audio.size(), 0x2222);
  std::vector<std::int32_t> color_staging(color.size(), 0x3333);
  std::vector<std::int32_t> audio_staging(audio.size(), 0x4444);
  std::vector<std::int32_t> workspace(fixture.workspace.size());
  const auto old_color = color;
  const auto old_audio = audio;
  ReceiptV3 receipt{.bytes = UINT64_C(0xfeed)};
  PayloadPlanV3 decoded_plan{};
  std::atomic_bool cancelled{true};
  mobius::ExecutionControlV1 decode_control{.cancelled = &cancelled};
  const ExecutionControlV3 control{.topology_control = &decode_control};
  assert(decode_v3(fixture.bytes, color, audio, color_staging, audio_staging,
                   workspace, {}, control, decoded_plan, receipt)
             .error == ErrorV3::Cancelled);
  assert(color == old_color && audio == old_audio);

  std::vector<std::uint8_t> output(fixture.layout.stream_bytes, 0x7bU);
  std::vector<std::uint8_t> staging(fixture.layout.stream_bytes, 0x6cU);
  std::atomic_bool encode_cancelled{true};
  mobius::ExecutionControlV1 encode_control{.cancelled = &encode_cancelled};
  ReceiptV3 encode_receipt{.bytes = UINT64_C(0xabc)};
  assert(encode_v3(fixture.plan, {}, fixture.color, fixture.audio, output,
                   staging, fixture.workspace, {.topology_control = &encode_control},
                   encode_receipt)
             .error == ErrorV3::Cancelled);
  assert(std::all_of(output.begin(), output.end(),
                     [](std::uint8_t value) { return value == 0x7bU; }));
  assert(encode_receipt.bytes == UINT64_C(0xabc));
}

void hostile_plans_and_caps() {
  PayloadPlanV3 invalid = plan();
  invalid.color_metadata.model = ColorModelV3::RgbSrgb;
  LayoutReceiptV3 receipt{};
  assert(validate_plan(invalid, {}, receipt) == ErrorV3::InvalidColorMetadata);
  invalid = plan();
  invalid.audio_metadata.accessibility_critical_cue_count = 4;
  assert(validate_plan(invalid, {}, receipt) == ErrorV3::InvalidAudioMetadata);
  invalid = plan();
  invalid.audio_component_layout = transform::ComponentLayoutV1::ScalarChannels;
  invalid.audio_metadata.phase_policy = mobius::PhasePolicyV1::ConjugateOnTwist;
  assert(validate_plan(invalid, {}, receipt) == ErrorV3::InvalidPhasePolicy);
  const Encoded fixture = encode_fixture();
  std::vector<std::int32_t> color(fixture.color.size());
  std::vector<std::int32_t> audio(fixture.audio.size());
  std::vector<std::int32_t> color_staging(color.size());
  std::vector<std::int32_t> audio_staging(audio.size());
  std::vector<std::int32_t> workspace(fixture.workspace.size() - 1U);
  PayloadPlanV3 decoded{};
  ReceiptV3 decoded_receipt{};
  assert(decode_v3(fixture.bytes, color, audio, color_staging, audio_staging,
                   workspace, {}, {}, decoded, decoded_receipt)
             .error == ErrorV3::WorkspaceTooSmall);
}

} // namespace

int main() {
  sha_and_independent_fixed_syntax();
  round_trip_and_o_one_seek();
  hostile_input_and_atomic_cancellation();
  hostile_plans_and_caps();
  std::cout << "lsc_mobius_payload_v3_test passed\n";
  return 0;
}
