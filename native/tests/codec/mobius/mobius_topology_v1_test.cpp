#include "codec/mobius/mobius_topology_v1.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

namespace {

std::atomic<std::size_t> allocation_count{0};

[[gnu::noinline]] void *counted_allocate(std::size_t size) {
  allocation_count.fetch_add(1, std::memory_order_relaxed);
  if (void *memory = std::malloc(size)) {
    return memory;
  }
  throw std::bad_alloc{};
}

using namespace latticewake::codec::mobius;

SpectralBasisV1 make_basis(std::uint8_t channels) {
  SpectralBasisV1 basis{};
  basis.basis_family_identity = UINT64_C(0x535045435452414c);
  basis.channel_count = channels;
  for (std::size_t index = 0; index < channels; ++index) {
    basis.channels[index] = {
        .basis_identity = UINT64_C(0x1000) + index,
        .support_unit = SupportUnitV1::NanometreQ16,
        .support_minimum = static_cast<std::int64_t>(index) * 5 * 65'536,
        .support_maximum =
            (static_cast<std::int64_t>(index) * 5 + 5) * 65'536,
        .normalization_q30 = UINT32_C(1) << 30U,
    };
  }
  return basis;
}

FrameLayoutRequestV1 make_layout_request(std::uint32_t width = 12'288,
                                         std::uint32_t height = 6'480,
                                         std::uint8_t channels = 64) {
  FrameLayoutRequestV1 request{};
  request.identity.profile = ProfileV1::Native12K;
  request.topology = TopologyV1::Mobius;
  request.width = width;
  request.height = height;
  request.tile_width = 192;
  request.tile_height = 108;
  request.bytes_per_sample = 2;
  request.resident_tile_window = 128;
  request.spectral_basis = make_basis(channels);
  return request;
}

void native_12k_is_metadata_not_an_allocation() {
  const auto request = make_layout_request();
  FrameLayoutV1 layout{};
  LayoutReceiptV1 receipt{};
  const auto before = allocation_count.load(std::memory_order_relaxed);
  assert(build_frame_layout(request, {}, layout, receipt) == ErrorV1::None);
  const auto after = allocation_count.load(std::memory_order_relaxed);
  assert(before == after);
  assert(layout.width == 12'288);
  assert(layout.height == 6'480);
  assert(layout.channel_count == 64);
  assert(layout.tiles_x == 64);
  assert(layout.tiles_y == 60);
  assert(layout.tile_count == 3'840);
  assert(layout.total_sample_count ==
         UINT64_C(12'288) * 6'480U * 64U);
  assert(layout.total_decoded_bytes ==
         UINT64_C(12'288) * 6'480U * 64U * 2U);
  assert(layout.maximum_tile_bytes <= kMaximumScratchBytesPerWorkerV1);
  assert(layout.resident_window_bytes <= kMaximumResidentWindowBytesV1);
  assert(layout.descriptor_hash != 0);
  assert(receipt.descriptor_hash == layout.descriptor_hash);
  assert(receipt.declared_decoded_bytes > kMaximumResidentWindowBytesV1);
  assert(receipt.peak_internal_bytes < 1'024);

  TileDescriptorV1 first{};
  TileDescriptorV1 last{};
  assert(tile_descriptor(layout, 0, first) == ErrorV1::None);
  assert(tile_descriptor(layout, layout.tile_count - 1U, last) ==
         ErrorV1::None);
  assert(first.x == 0 && first.y == 0);
  assert(first.width == 192 && first.height == 108);
  assert(last.x == 12'096 && last.y == 6'372);
  assert(last.width == 192 && last.height == 108);
  const auto sentinel = last;
  assert(tile_descriptor(layout, layout.tile_count, last) ==
         ErrorV1::InvalidTileGeometry);
  assert(last.sequence == sentinel.sequence);
}

void mobius_equivalence_neighbors_and_orientation_are_exact() {
  const auto request = make_layout_request(4, 4, 3);
  FrameLayoutV1 layout{};
  LayoutReceiptV1 layout_receipt{};
  auto small = request;
  small.tile_width = 2;
  small.tile_height = 2;
  small.resident_tile_window = 2;
  assert(build_frame_layout(small, {}, layout, layout_receipt) == ErrorV1::None);

  OrientedCoordinateV1 coordinate{};
  assert(normalize_lifted(layout, 4, 1, coordinate) == ErrorV1::None);
  assert(coordinate.u == 0 && coordinate.v == 2);
  assert(coordinate.orientation == OrientationV1::Reflected);
  assert(normalize_lifted(layout, -1, 1, coordinate) == ErrorV1::None);
  assert(coordinate.u == 3 && coordinate.v == 2);
  assert(coordinate.orientation == OrientationV1::Reflected);
  assert(normalize_lifted(layout, 8, 1, coordinate) == ErrorV1::None);
  assert(coordinate.u == 0 && coordinate.v == 1);
  assert(coordinate.orientation == OrientationV1::Normal);

  OrientedCoordinateV1 crossed{};
  OrientedCoordinateV1 returned{};
  const OrientedCoordinateV1 right{
      .u = 3, .v = 1, .orientation = OrientationV1::Normal};
  assert(step_neighbor(layout, right, DirectionV1::ForwardU, crossed) ==
         ErrorV1::None);
  assert(crossed.u == 0 && crossed.v == 2);
  assert(crossed.orientation == OrientationV1::Reflected);
  assert(step_neighbor(layout, crossed, DirectionV1::BackwardU, returned) ==
         ErrorV1::None);
  assert(returned.u == right.u && returned.v == right.v);
  assert(returned.orientation == right.orientation);
  assert(step_neighbor(layout, crossed, DirectionV1::PositiveV, returned) ==
         ErrorV1::None);
  assert(returned.v == 1);

  SeamReceiptV1 seam{};
  assert(verify_seam(layout, {}, seam) == ErrorV1::None);
  assert(seam.seam_pairs_checked == 8);
  assert(seam.work_units == 16);
  assert(seam.seam_hash != 0);
}

void traversal_and_inverse_are_bijective() {
  constexpr TraversalShapeV1 shape{
      .topology = TopologyV1::Mobius,
      .width = 3,
      .height = 5,
      .channels = 2,
  };
  constexpr std::array<std::uint32_t, 5> expected_rows{0, 4, 1, 3, 2};
  for (std::uint64_t index = 0; index < 30; ++index) {
    TraversalAddressV1 address{};
    assert(traversal_address(shape, index, address) == ErrorV1::None);
    const std::uint32_t traversal_row =
        static_cast<std::uint32_t>(index / 6U);
    assert(address.v == expected_rows[traversal_row]);
    assert(address.orientation ==
           ((traversal_row & 1U) == 0U ? OrientationV1::Normal
                                       : OrientationV1::Reflected));
    std::uint64_t inverse = 99;
    assert(traversal_index(shape, address, inverse) == ErrorV1::None);
    assert(inverse == index);
  }

  TraversalAddressV1 wrong{
      .u = 0,
      .v = 4,
      .channel = 0,
      .orientation = OrientationV1::Normal,
  };
  std::uint64_t index = 123;
  assert(traversal_index(shape, wrong, index) ==
         ErrorV1::OrientationMismatch);
  assert(index == 123);

  std::array<std::uint16_t, 30> raster{};
  std::array<std::uint16_t, 30> encoded{};
  std::array<std::uint16_t, 30> restored{};
  std::array<std::uint16_t, 30> scratch{};
  for (std::size_t sample = 0; sample < raster.size(); ++sample) {
    raster[sample] = static_cast<std::uint16_t>(sample + 1U);
  }
  TraversalReceiptV1 forward{};
  TraversalReceiptV1 inverse{};
  const auto before = allocation_count.load(std::memory_order_relaxed);
  assert(transform_samples(shape, TraversalOperationV1::ForwardPermutation,
                           raster, encoded, scratch, {}, forward) ==
         ErrorV1::None);
  assert(transform_samples(shape, TraversalOperationV1::InversePermutation,
                           encoded, restored, scratch, {}, inverse) ==
         ErrorV1::None);
  const auto after = allocation_count.load(std::memory_order_relaxed);
  assert(before == after);
  assert(restored == raster);
  assert(forward.work_units == raster.size());
  assert(inverse.work_units == raster.size());
  assert(forward.traversal_hash == inverse.traversal_hash);
  assert(forward.caller_scratch_bytes == raster.size() * sizeof(std::uint16_t));

  constexpr TraversalShapeV1 planar{
      .topology = TopologyV1::Planar,
      .width = 3,
      .height = 5,
      .channels = 2,
  };
  encoded.fill(0);
  assert(transform_samples(planar, TraversalOperationV1::ForwardPermutation,
                           raster, encoded, scratch, {}, forward) ==
         ErrorV1::None);
  assert(encoded == raster);

  constexpr TraversalShapeV1 spectral64{
      .topology = TopologyV1::Mobius,
      .width = 2,
      .height = 2,
      .channels = 64,
  };
  std::array<std::uint16_t, 256> source64{};
  std::array<std::uint16_t, 256> encoded64{};
  std::array<std::uint16_t, 256> restored64{};
  std::array<std::uint16_t, 256> scratch64{};
  for (std::size_t sample = 0; sample < source64.size(); ++sample) {
    source64[sample] = static_cast<std::uint16_t>(sample * 251U + 17U);
  }
  assert(transform_samples(spectral64,
                           TraversalOperationV1::ForwardPermutation, source64,
                           encoded64, scratch64, {}, forward) == ErrorV1::None);
  assert(transform_samples(spectral64,
                           TraversalOperationV1::InversePermutation, encoded64,
                           restored64, scratch64, {}, inverse) == ErrorV1::None);
  assert(restored64 == source64);
}

void spectral_audio_metadata_is_explicit_and_fail_closed() {
  AudioTimeFrequencyMetadataV1 audio{};
  audio.topology = TopologyV1::Mobius;
  audio.sample_rate_hz = 192'000;
  audio.time_bin_count = 1'024;
  audio.frequency_bin_count = 256;
  audio.spectral_basis_identity = UINT64_C(0x53504543);
  audio.spatial_basis_identity = UINT64_C(0x53504154);
  audio.object_layout_identity = UINT64_C(0x4f424a38);
  audio.hidden_axis_signature_mask = UINT16_C(0x0ff0);
  audio.object_count = 8;
  audio.rendered_voice_count = 32;
  audio.accessibility_critical_cue_count = 3;
  audio.half_twist_enabled = true;
  audio.frequency_orientation_at_seam = OrientationV1::Reflected;
  audio.phase_policy = PhasePolicyV1::ConjugateOnTwist;
  std::uint64_t hash = 0;
  assert(validate_audio_metadata(audio, hash) == ErrorV1::None);
  assert(hash != 0);

  const std::uint64_t sentinel = hash;
  audio.frequency_orientation_at_seam = OrientationV1::Normal;
  assert(validate_audio_metadata(audio, hash) ==
         ErrorV1::OrientationMismatch);
  assert(hash == sentinel);
  audio.frequency_orientation_at_seam = OrientationV1::Reflected;
  audio.spectral_basis_identity = 0;
  assert(validate_audio_metadata(audio, hash) ==
         ErrorV1::InvalidAudioMetadata);
  assert(hash == sentinel);

  auto basis = make_basis(3);
  std::uint64_t work_units = 71;
  basis.channels[2].basis_identity = basis.channels[0].basis_identity;
  assert(validate_spectral_basis(basis, 3, work_units) ==
         ErrorV1::DuplicateBasis);
  assert(work_units == 71);
}

void basis_validation_is_fixed_storage_and_linear() {
  for (const auto channels : std::array<std::uint8_t, 7>{
           1, 2, 4, 8, 16, 32, 64}) {
    std::uint64_t work_units = 0;
    assert(validate_spectral_basis(make_basis(channels), channels,
                                   work_units) == ErrorV1::None);
    // One channel pass plus sixteen four-bit radix passes and one adjacent
    // duplicate pass. The receipt is an executable linear-work guardrail.
    const std::uint64_t expected_work =
        UINT64_C(50) * static_cast<std::uint64_t>(channels) + UINT64_C(511);
    assert(work_units == expected_work);
  }
}

void hostile_forged_layouts_fail_closed() {
  FrameLayoutV1 forged{};
  forged.topology = TopologyV1::Mobius;
  forged.width = 4;
  forged.height = 1;
  forged.tile_width = 2;
  forged.tile_height = 1;
  forged.tiles_x = 2;
  forged.tiles_y = 1;
  forged.tile_count = 2;
  forged.channel_count = 1;
  forged.bytes_per_sample = 1;

  OrientedCoordinateV1 normalized{
      .u = 93, .v = 94, .orientation = OrientationV1::Reflected};
  const auto normalized_before = normalized;
  assert(normalize_lifted(forged, 0, 0, normalized) ==
         ErrorV1::InvalidExtent);
  assert(normalized.u == normalized_before.u &&
         normalized.v == normalized_before.v &&
         normalized.orientation == normalized_before.orientation);

  TileDescriptorV1 tile{.sequence = 77};
  const auto tile_before = tile;
  assert(tile_descriptor(forged, 0, tile) == ErrorV1::InvalidExtent);
  assert(tile.sequence == tile_before.sequence);

  const OrientedCoordinateV1 origin{
      .u = 3, .v = 0, .orientation = OrientationV1::Normal};
  OrientedCoordinateV1 neighbor{
      .u = 91, .v = 92, .orientation = OrientationV1::Reflected};
  const auto neighbor_before = neighbor;
  assert(step_neighbor(forged, origin, DirectionV1::ForwardU, neighbor) ==
         ErrorV1::InvalidExtent);
  assert(neighbor.u == neighbor_before.u &&
         neighbor.v == neighbor_before.v &&
         neighbor.orientation == neighbor_before.orientation);

  SeamReceiptV1 seam{.seam_hash = 123};
  assert(verify_seam(forged, {}, seam) == ErrorV1::InvalidExtent);
  assert(seam.seam_hash == 123);

  forged.height = kMaximumCodedHeightV1 + 1U;
  assert(normalize_lifted(forged, 0, 0, normalized) ==
         ErrorV1::InvalidExtent);
  assert(normalized.u == normalized_before.u &&
         normalized.v == normalized_before.v &&
         normalized.orientation == normalized_before.orientation);
  assert(step_neighbor(forged, origin, DirectionV1::ForwardU, neighbor) ==
         ErrorV1::InvalidExtent);
  assert(verify_seam(forged, {}, seam) == ErrorV1::InvalidExtent);

  forged.height = 2;
  forged.width = kMaximumCodedWidthV1 + 1U;
  assert(normalize_lifted(forged, 0, 0, normalized) ==
         ErrorV1::InvalidExtent);
  assert(normalized.u == normalized_before.u &&
         normalized.v == normalized_before.v &&
         normalized.orientation == normalized_before.orientation);
  assert(step_neighbor(forged, origin, DirectionV1::ForwardU, neighbor) ==
         ErrorV1::InvalidExtent);
  assert(verify_seam(forged, {}, seam) == ErrorV1::InvalidExtent);

  forged.width = 4;
  forged.topology = static_cast<TopologyV1>(UINT8_C(99));
  assert(normalize_lifted(forged, 0, 0, normalized) ==
         ErrorV1::UnsupportedTopology);
  assert(normalized.u == normalized_before.u &&
         normalized.v == normalized_before.v &&
         normalized.orientation == normalized_before.orientation);
  assert(tile_descriptor(forged, 0, tile) == ErrorV1::UnsupportedTopology);
  assert(step_neighbor(forged, origin, DirectionV1::ForwardU, neighbor) ==
         ErrorV1::UnsupportedTopology);
  assert(verify_seam(forged, {}, seam) == ErrorV1::UnsupportedTopology);
}

void hostile_inputs_fallback_and_atomicity() {
  auto request = make_layout_request(4, 4, 3);
  request.tile_width = 2;
  request.tile_height = 2;
  request.resident_tile_window = 2;
  FrameLayoutV1 layout{.descriptor_hash = 77};
  LayoutReceiptV1 layout_receipt{.descriptor_hash = 88};

  request.identity.major = 2;
  assert(build_frame_layout(request, {}, layout, layout_receipt) ==
         ErrorV1::UnsupportedVersion);
  assert(layout.descriptor_hash == 77);
  assert(layout_receipt.descriptor_hash == 88);
  request.identity.major = 1;
  request.height = 1;
  assert(build_frame_layout(request, {}, layout, layout_receipt) ==
         ErrorV1::InvalidExtent);
  request.height = 4;
  request.spectral_basis.channels[1].basis_identity =
      request.spectral_basis.channels[0].basis_identity;
  assert(build_frame_layout(request, {}, layout, layout_receipt) ==
         ErrorV1::DuplicateBasis);
  request.spectral_basis = make_basis(3);
  request.width = kMaximumCodedWidthV1 + 1U;
  assert(build_frame_layout(request, {}, layout, layout_receipt) ==
         ErrorV1::InvalidExtent);

  TopologySelectionV1 selection{
      .requested = TopologyV1::Planar,
      .executed = TopologyV1::Mobius,
      .fallback_reason = FallbackReasonV1::None,
  };
  assert(select_topology(TopologyV1::Mobius, false, true, selection) ==
         ErrorV1::None);
  assert(selection.requested == TopologyV1::Mobius);
  assert(selection.executed == TopologyV1::Planar);
  assert(selection.fallback_reason ==
         FallbackReasonV1::MobiusCapabilityUnavailable);
  const auto fallback = selection;
  assert(select_topology(TopologyV1::Mobius, false, false, selection) ==
         ErrorV1::UnsupportedTopology);
  assert(selection.executed == fallback.executed);

  constexpr TraversalShapeV1 shape{
      .topology = TopologyV1::Mobius,
      .width = 4,
      .height = 4,
      .channels = 2,
  };
  std::array<std::uint16_t, 32> input{};
  std::array<std::uint16_t, 32> output{};
  std::array<std::uint16_t, 32> scratch{};
  output.fill(UINT16_C(0xbeef));
  TraversalReceiptV1 receipt{.traversal_hash = 99};
  std::atomic_bool cancelled{true};
  assert(transform_samples(shape, TraversalOperationV1::ForwardPermutation,
                           input, output, scratch,
                           {.cancelled = &cancelled}, receipt) ==
         ErrorV1::Cancelled);
  for (const auto sample : output) {
    assert(sample == UINT16_C(0xbeef));
  }
  assert(receipt.traversal_hash == 99);

  cancelled.store(false, std::memory_order_relaxed);
  assert(transform_samples(
             shape, TraversalOperationV1::ForwardPermutation, input, output,
             scratch,
             {.cancelled = &cancelled,
              .has_deadline = true,
              .deadline = std::chrono::steady_clock::time_point::min()},
             receipt) == ErrorV1::DeadlineExceeded);
  for (const auto sample : output) {
    assert(sample == UINT16_C(0xbeef));
  }
  assert(transform_samples(shape, TraversalOperationV1::ForwardPermutation,
                           input, output, output, {}, receipt) ==
         ErrorV1::AliasedScratch);

  FrameLayoutV1 seam_layout{};
  auto seam_request = make_layout_request(4, 4, 3);
  seam_request.tile_width = 2;
  seam_request.tile_height = 2;
  seam_request.resident_tile_window = 2;
  assert(build_frame_layout(seam_request, {}, seam_layout, layout_receipt) ==
         ErrorV1::None);
  SeamReceiptV1 seam_receipt{.seam_hash = 44};
  cancelled.store(true, std::memory_order_relaxed);
  assert(verify_seam(seam_layout, {.cancelled = &cancelled}, seam_receipt) ==
         ErrorV1::Cancelled);
  assert(seam_receipt.seam_hash == 44);
}

} // namespace

void *operator new(std::size_t size) { return counted_allocate(size); }
void *operator new[](std::size_t size) { return counted_allocate(size); }
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept {
  std::free(memory);
}

int main() {
  native_12k_is_metadata_not_an_allocation();
  mobius_equivalence_neighbors_and_orientation_are_exact();
  traversal_and_inverse_are_bijective();
  spectral_audio_metadata_is_explicit_and_fail_closed();
  basis_validation_is_fixed_storage_and_linear();
  hostile_forged_layouts_fail_closed();
  hostile_inputs_fallback_and_atomicity();
  return 0;
}
