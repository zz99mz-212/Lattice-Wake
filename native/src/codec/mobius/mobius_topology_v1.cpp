#include "codec/mobius/mobius_topology_v1.hpp"

#include <algorithm>
#include <limits>
#include <type_traits>

namespace latticewake::codec::mobius {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

[[nodiscard]] constexpr std::uint64_t hash_byte(std::uint64_t hash,
                                                std::uint8_t value) noexcept {
  return (hash ^ value) * kFnvPrime;
}

template <typename Integer>
[[nodiscard]] constexpr std::uint64_t hash_integer(std::uint64_t hash,
                                                   Integer value) noexcept {
  using Unsigned = std::make_unsigned_t<Integer>;
  const Unsigned bits = static_cast<Unsigned>(value);
  for (std::size_t byte = 0; byte < sizeof(Integer); ++byte) {
    const auto shift = static_cast<unsigned int>(byte * 8U);
    hash = hash_byte(
        hash, static_cast<std::uint8_t>((bits >> shift) & Unsigned{0xff}));
  }
  return hash;
}

[[nodiscard]] constexpr bool checked_multiply(std::uint64_t left,
                                              std::uint64_t right,
                                              std::uint64_t &output) noexcept {
  if (left != 0 &&
      right > std::numeric_limits<std::uint64_t>::max() / left) {
    return false;
  }
  output = left * right;
  return true;
}

[[nodiscard]] constexpr OrientationV1
toggle(OrientationV1 orientation) noexcept {
  return orientation == OrientationV1::Normal ? OrientationV1::Reflected
                                              : OrientationV1::Normal;
}

[[nodiscard]] constexpr bool valid_topology(TopologyV1 topology) noexcept {
  return topology == TopologyV1::Planar || topology == TopologyV1::Mobius;
}

[[nodiscard]] constexpr bool
valid_orientation(OrientationV1 orientation) noexcept {
  return orientation == OrientationV1::Normal ||
         orientation == OrientationV1::Reflected;
}

// FrameLayoutV1 is a public value type and callers may construct one without
// going through build_frame_layout(). Coordinate consumers must therefore
// validate the topology and bounded extents themselves; otherwise a forged
// Mobius height of one (or an unbounded height) can enter a seam walk.
[[nodiscard]] ErrorV1
validate_layout_shape(const FrameLayoutV1 &layout) noexcept {
  if (!valid_topology(layout.topology)) {
    return ErrorV1::UnsupportedTopology;
  }
  if (layout.width == 0 || layout.height == 0 ||
      layout.width > kMaximumCodedWidthV1 ||
      layout.height > kMaximumCodedHeightV1 ||
      (layout.topology == TopologyV1::Mobius && layout.height < 2)) {
    return ErrorV1::InvalidExtent;
  }
  return ErrorV1::None;
}

[[nodiscard]] ErrorV1 validate_shape(const TraversalShapeV1 &shape,
                                     std::uint64_t &samples) noexcept {
  if (!valid_topology(shape.topology)) {
    return ErrorV1::UnsupportedTopology;
  }
  if (shape.width == 0 || shape.height == 0 ||
      shape.width > kMaximumCodedWidthV1 ||
      shape.height > kMaximumCodedHeightV1 ||
      (shape.topology == TopologyV1::Mobius && shape.height < 2)) {
    return ErrorV1::InvalidExtent;
  }
  if (shape.channels == 0 || shape.channels > kMaximumSpectralChannelsV1) {
    return ErrorV1::InvalidChannelCount;
  }
  std::uint64_t pixels = 0;
  if (!checked_multiply(shape.width, shape.height, pixels) ||
      !checked_multiply(pixels, shape.channels, samples)) {
    return ErrorV1::Overflow;
  }
  return ErrorV1::None;
}

[[nodiscard]] bool stopped(const ExecutionControlV1 &control,
                           ErrorV1 &error) noexcept {
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed)) {
    error = ErrorV1::Cancelled;
    return true;
  }
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline) {
    error = ErrorV1::DeadlineExceeded;
    return true;
  }
  return false;
}

template <typename T>
[[nodiscard]] bool ranges_overlap(std::span<T> left,
                                  std::span<T> right) noexcept {
  if (left.empty() || right.empty()) {
    return false;
  }
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left.data());
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right.data());
  constexpr std::uintptr_t maximum =
      std::numeric_limits<std::uintptr_t>::max();
  const auto left_bytes = static_cast<std::uintptr_t>(left.size_bytes());
  const auto right_bytes = static_cast<std::uintptr_t>(right.size_bytes());
  if (left_begin > maximum - left_bytes ||
      right_begin > maximum - right_bytes) {
    return true;
  }
  const auto left_end = left_begin + left_bytes;
  const auto right_end = right_begin + right_bytes;
  return left_begin < right_end && right_begin < left_end;
}

[[nodiscard]] std::uint32_t traversal_row_to_canonical(
    std::uint32_t traversal_row, std::uint32_t height,
    TopologyV1 topology) noexcept {
  if (topology == TopologyV1::Planar) {
    return traversal_row;
  }
  const std::uint32_t pair = traversal_row / 2U;
  return (traversal_row & 1U) == 0U ? pair : height - 1U - pair;
}

[[nodiscard]] std::uint32_t canonical_row_to_traversal(
    std::uint32_t canonical_row, std::uint32_t height,
    TopologyV1 topology) noexcept {
  if (topology == TopologyV1::Planar) {
    return canonical_row;
  }
  const std::uint32_t lower_count = (height + 1U) / 2U;
  return canonical_row < lower_count
             ? canonical_row * 2U
             : (height - 1U - canonical_row) * 2U + 1U;
}

[[nodiscard]] OrientationV1 traversal_row_orientation(
    std::uint32_t traversal_row, TopologyV1 topology) noexcept {
  return topology == TopologyV1::Mobius && (traversal_row & 1U) != 0U
             ? OrientationV1::Reflected
             : OrientationV1::Normal;
}

[[nodiscard]] std::uint64_t hash_layout(const FrameLayoutV1 &layout,
                                        const SpectralBasisV1 &basis) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash = hash_integer(hash, layout.identity.magic);
  hash = hash_integer(hash, layout.identity.major);
  hash = hash_integer(hash, layout.identity.minor);
  hash = hash_integer(hash, layout.identity.authority);
  hash = hash_integer(hash, static_cast<std::uint8_t>(layout.identity.profile));
  hash = hash_integer(hash, static_cast<std::uint8_t>(layout.topology));
  hash = hash_integer(hash, layout.width);
  hash = hash_integer(hash, layout.height);
  hash = hash_integer(hash, layout.tile_width);
  hash = hash_integer(hash, layout.tile_height);
  hash = hash_integer(hash, layout.tile_count);
  hash = hash_integer(hash, layout.channel_count);
  hash = hash_integer(hash, layout.bytes_per_sample);
  hash = hash_integer(hash, layout.resident_tile_window);
  hash = hash_integer(hash, basis.basis_family_identity);
  for (std::size_t channel = 0; channel < basis.channel_count; ++channel) {
    const auto &entry = basis.channels[channel];
    hash = hash_integer(hash, entry.basis_identity);
    hash = hash_integer(hash, static_cast<std::uint8_t>(entry.support_unit));
    hash = hash_integer(hash, entry.support_minimum);
    hash = hash_integer(hash, entry.support_maximum);
    hash = hash_integer(hash, entry.normalization_q30);
  }
  return hash;
}

} // namespace

ErrorV1 validate_identity(const ContractIdentityV1 &identity,
                          ProfileV1 expected) noexcept {
  if (identity.magic != kContractMagicV1 ||
      identity.authority != kDerivedPresentationAuthorityV1) {
    return ErrorV1::InvalidIdentity;
  }
  if (identity.major != kContractMajorV1 ||
      identity.minor != kContractMinorV1) {
    return ErrorV1::UnsupportedVersion;
  }
  if (identity.profile != expected) {
    return ErrorV1::InvalidProfile;
  }
  return ErrorV1::None;
}

ErrorV1 validate_spectral_basis(const SpectralBasisV1 &basis,
                                std::uint8_t expected_channels,
                                std::uint64_t &work_units) noexcept {
  std::uint64_t candidate_work_units = 0;
  if (expected_channels == 0 ||
      expected_channels > kMaximumSpectralChannelsV1 ||
      basis.channel_count != expected_channels) {
    return ErrorV1::InvalidChannelCount;
  }
  if (basis.basis_family_identity == 0) {
    return ErrorV1::InvalidBasis;
  }

  // Duplicate detection is deliberately a fixed-storage radix sort rather
  // than a nested comparison loop. It performs sixteen four-bit passes over
  // at most sixty-four identities, so validation work is linear in the
  // admitted channel count with no heap or hash-table collision path.
  std::array<std::uint64_t, kMaximumSpectralChannelsV1> identities{};
  std::array<std::uint64_t, kMaximumSpectralChannelsV1> scratch{};
  for (std::size_t index = 0; index < basis.channel_count; ++index) {
    const auto &channel = basis.channels[index];
    ++candidate_work_units;
    if (channel.basis_identity == 0 ||
        channel.support_minimum >= channel.support_maximum ||
        channel.normalization_q30 == 0 ||
        (channel.support_unit != SupportUnitV1::NanometreQ16 &&
         channel.support_unit != SupportUnitV1::NormalizedQ30 &&
         channel.support_unit != SupportUnitV1::AbstractBasisQ24)) {
      return ErrorV1::InvalidBasis;
    }
    identities[index] = channel.basis_identity;
  }

  constexpr std::size_t kRadixBuckets = 16;
  constexpr std::size_t kRadixPasses = sizeof(std::uint64_t) * 2U;
  for (std::size_t pass = 0; pass < kRadixPasses; ++pass) {
    std::array<std::uint8_t, kRadixBuckets> counts{};
    std::array<std::uint8_t, kRadixBuckets> offsets{};
    for (const auto count : counts) {
      static_cast<void>(count);
      ++candidate_work_units;
    }
    for (std::size_t index = 0; index < basis.channel_count; ++index) {
      const std::size_t bucket = static_cast<std::size_t>(
          (identities[index] >> (pass * 4U)) & UINT64_C(0x0f));
      ++counts[bucket];
      ++candidate_work_units;
    }
    std::uint8_t offset = 0;
    for (std::size_t bucket = 0; bucket < kRadixBuckets; ++bucket) {
      offsets[bucket] = offset;
      offset = static_cast<std::uint8_t>(offset + counts[bucket]);
      ++candidate_work_units;
    }
    for (std::size_t index = 0; index < basis.channel_count; ++index) {
      const std::size_t bucket = static_cast<std::size_t>(
          (identities[index] >> (pass * 4U)) & UINT64_C(0x0f));
      scratch[offsets[bucket]++] = identities[index];
      ++candidate_work_units;
    }
    for (std::size_t index = 0; index < basis.channel_count; ++index) {
      identities[index] = scratch[index];
      ++candidate_work_units;
    }
  }

  for (std::size_t index = 1; index < basis.channel_count; ++index) {
    ++candidate_work_units;
    if (identities[index - 1U] == identities[index]) {
      return ErrorV1::DuplicateBasis;
    }
  }
  work_units = candidate_work_units;
  return ErrorV1::None;
}

ErrorV1
validate_audio_metadata(const AudioTimeFrequencyMetadataV1 &metadata,
                        std::uint64_t &metadata_hash) noexcept {
  const ErrorV1 identity_error =
      validate_identity(metadata.identity, ProfileV1::AudioSpectralSpatial);
  if (identity_error != ErrorV1::None) {
    return identity_error;
  }
  if (!valid_topology(metadata.topology)) {
    return ErrorV1::UnsupportedTopology;
  }
  if (metadata.sample_rate_hz < 8'000 || metadata.sample_rate_hz > 384'000 ||
      metadata.time_bin_count == 0 || metadata.time_bin_count > 4'096 ||
      metadata.frequency_bin_count == 0 ||
      metadata.spectral_basis_identity == 0 ||
      metadata.spatial_basis_identity == 0 ||
      metadata.object_layout_identity == 0 || metadata.object_count > 8 ||
      metadata.rendered_voice_count > 32 ||
      metadata.accessibility_critical_cue_count > metadata.object_count ||
      (metadata.hidden_axis_signature_mask & UINT16_C(0xf000)) != 0) {
    return ErrorV1::InvalidAudioMetadata;
  }
  if (metadata.topology == TopologyV1::Planar) {
    if (metadata.half_twist_enabled ||
        metadata.frequency_orientation_at_seam != OrientationV1::Normal ||
        metadata.seam_phase_turn_q31 != 0) {
      return ErrorV1::OrientationMismatch;
    }
  } else {
    if (!metadata.half_twist_enabled ||
        metadata.frequency_orientation_at_seam !=
            OrientationV1::Reflected ||
        metadata.phase_policy == PhasePolicyV1::Unspecified) {
      return ErrorV1::OrientationMismatch;
    }
    if (metadata.phase_policy != PhasePolicyV1::DeclaredRotation &&
        metadata.seam_phase_turn_q31 != 0) {
      return ErrorV1::InvalidAudioMetadata;
    }
  }
  if (metadata.phase_policy != PhasePolicyV1::PreserveComplex &&
      metadata.phase_policy != PhasePolicyV1::ConjugateOnTwist &&
      metadata.phase_policy != PhasePolicyV1::DeclaredRotation) {
    return ErrorV1::InvalidAudioMetadata;
  }

  std::uint64_t hash = kFnvOffset;
  hash = hash_integer(hash, metadata.identity.magic);
  hash = hash_integer(hash, metadata.identity.major);
  hash = hash_integer(hash, metadata.identity.minor);
  hash = hash_integer(hash, metadata.identity.authority);
  hash = hash_integer(hash, static_cast<std::uint8_t>(metadata.topology));
  hash = hash_integer(hash, metadata.sample_rate_hz);
  hash = hash_integer(hash, metadata.time_bin_count);
  hash = hash_integer(hash, metadata.frequency_bin_count);
  hash = hash_integer(hash, metadata.spectral_basis_identity);
  hash = hash_integer(hash, metadata.spatial_basis_identity);
  hash = hash_integer(hash, metadata.object_layout_identity);
  hash = hash_integer(hash, metadata.hidden_axis_signature_mask);
  hash = hash_integer(hash, metadata.object_count);
  hash = hash_integer(hash, metadata.rendered_voice_count);
  hash = hash_integer(hash, metadata.accessibility_critical_cue_count);
  hash = hash_integer(hash, static_cast<std::uint8_t>(metadata.half_twist_enabled));
  hash = hash_integer(
      hash, static_cast<std::uint8_t>(metadata.frequency_orientation_at_seam));
  hash = hash_integer(hash, static_cast<std::uint8_t>(metadata.phase_policy));
  hash = hash_integer(hash, metadata.seam_phase_turn_q31);
  metadata_hash = hash;
  return ErrorV1::None;
}

ErrorV1 build_frame_layout(const FrameLayoutRequestV1 &request,
                           const LimitsV1 &limits, FrameLayoutV1 &output,
                           LayoutReceiptV1 &receipt) noexcept {
  if (request.identity.profile == ProfileV1::AudioSpectralSpatial) {
    return ErrorV1::InvalidProfile;
  }
  const ErrorV1 identity_error =
      validate_identity(request.identity, request.identity.profile);
  if (identity_error != ErrorV1::None) {
    return identity_error;
  }
  if (request.identity.profile != ProfileV1::PlanarScalar &&
      request.identity.profile != ProfileV1::Spectral64 &&
      request.identity.profile != ProfileV1::Native12K) {
    return ErrorV1::InvalidProfile;
  }
  if (!valid_topology(request.topology)) {
    return ErrorV1::UnsupportedTopology;
  }
  if (request.width == 0 || request.height == 0 ||
      request.width > kMaximumCodedWidthV1 ||
      request.height > kMaximumCodedHeightV1 ||
      request.width > limits.maximum_width ||
      request.height > limits.maximum_height ||
      (request.topology == TopologyV1::Mobius && request.height < 2)) {
    return ErrorV1::InvalidExtent;
  }
  if (request.spectral_basis.channel_count == 0 ||
      request.spectral_basis.channel_count > kMaximumSpectralChannelsV1 ||
      request.spectral_basis.channel_count > limits.maximum_channels) {
    return ErrorV1::InvalidChannelCount;
  }
  if (request.tile_width == 0 || request.tile_height == 0 ||
      request.tile_width > request.width ||
      request.tile_height > request.height || request.bytes_per_sample == 0 ||
      (request.bytes_per_sample != 1 && request.bytes_per_sample != 2 &&
       request.bytes_per_sample != 4)) {
    return ErrorV1::InvalidTileGeometry;
  }

  std::uint64_t basis_work = 0;
  const ErrorV1 basis_error = validate_spectral_basis(
      request.spectral_basis, request.spectral_basis.channel_count, basis_work);
  if (basis_error != ErrorV1::None) {
    return basis_error;
  }

  const std::uint32_t tiles_x =
      (request.width - 1U) / request.tile_width + 1U;
  const std::uint32_t tiles_y =
      (request.height - 1U) / request.tile_height + 1U;
  std::uint64_t tile_count = 0;
  if (!checked_multiply(tiles_x, tiles_y, tile_count)) {
    return ErrorV1::Overflow;
  }
  if (tile_count == 0 || tile_count > kMaximumTilesPerSliceV1 ||
      tile_count > limits.maximum_tiles ||
      tile_count > std::numeric_limits<std::uint32_t>::max() ||
      tiles_x > std::numeric_limits<std::uint16_t>::max() ||
      tiles_y > std::numeric_limits<std::uint16_t>::max()) {
    return ErrorV1::LimitExceeded;
  }
  if (request.resident_tile_window == 0 ||
      request.resident_tile_window > tile_count) {
    return ErrorV1::InvalidTileGeometry;
  }

  std::uint64_t pixels = 0;
  std::uint64_t samples = 0;
  std::uint64_t decoded_bytes = 0;
  std::uint64_t maximum_tile_pixels = 0;
  std::uint64_t maximum_tile_samples = 0;
  std::uint64_t maximum_tile_bytes = 0;
  std::uint64_t resident_window_bytes = 0;
  if (!checked_multiply(request.width, request.height, pixels) ||
      !checked_multiply(pixels, request.spectral_basis.channel_count,
                        samples) ||
      !checked_multiply(samples, request.bytes_per_sample, decoded_bytes) ||
      !checked_multiply(request.tile_width, request.tile_height,
                        maximum_tile_pixels) ||
      !checked_multiply(maximum_tile_pixels,
                        request.spectral_basis.channel_count,
                        maximum_tile_samples) ||
      !checked_multiply(maximum_tile_samples, request.bytes_per_sample,
                        maximum_tile_bytes) ||
      !checked_multiply(maximum_tile_bytes, request.resident_tile_window,
                        resident_window_bytes)) {
    return ErrorV1::Overflow;
  }
  if (maximum_tile_bytes > kMaximumScratchBytesPerWorkerV1 ||
      maximum_tile_bytes > limits.maximum_scratch_bytes ||
      resident_window_bytes > kMaximumResidentWindowBytesV1 ||
      resident_window_bytes > limits.maximum_resident_window_bytes) {
    return ErrorV1::LimitExceeded;
  }

  FrameLayoutV1 candidate{};
  candidate.identity = request.identity;
  candidate.topology = request.topology;
  candidate.width = request.width;
  candidate.height = request.height;
  candidate.tile_width = request.tile_width;
  candidate.tile_height = request.tile_height;
  candidate.tiles_x = static_cast<std::uint16_t>(tiles_x);
  candidate.tiles_y = static_cast<std::uint16_t>(tiles_y);
  candidate.tile_count = static_cast<std::uint32_t>(tile_count);
  candidate.channel_count = request.spectral_basis.channel_count;
  candidate.bytes_per_sample = request.bytes_per_sample;
  candidate.resident_tile_window = request.resident_tile_window;
  candidate.total_sample_count = samples;
  candidate.total_decoded_bytes = decoded_bytes;
  candidate.maximum_tile_bytes = maximum_tile_bytes;
  candidate.resident_window_bytes = resident_window_bytes;
  candidate.descriptor_hash = hash_layout(candidate, request.spectral_basis);

  LayoutReceiptV1 candidate_receipt{};
  candidate_receipt.topology = candidate.topology;
  candidate_receipt.profile = candidate.identity.profile;
  candidate_receipt.descriptor_hash = candidate.descriptor_hash;
  candidate_receipt.declared_sample_count = candidate.total_sample_count;
  candidate_receipt.declared_decoded_bytes = candidate.total_decoded_bytes;
  candidate_receipt.resident_window_bytes = candidate.resident_window_bytes;
  candidate_receipt.peak_internal_bytes = sizeof(FrameLayoutV1) +
                                          sizeof(LayoutReceiptV1);
  candidate_receipt.work_units = basis_work + tile_count;
  candidate_receipt.tile_count = candidate.tile_count;
  output = candidate;
  receipt = candidate_receipt;
  return ErrorV1::None;
}

ErrorV1 tile_descriptor(const FrameLayoutV1 &layout, std::uint32_t sequence,
                        TileDescriptorV1 &output) noexcept {
  const ErrorV1 shape_error = validate_layout_shape(layout);
  if (shape_error != ErrorV1::None) {
    return shape_error;
  }
  if (layout.tile_width == 0 ||
      layout.tile_height == 0 || layout.channel_count == 0 ||
      layout.bytes_per_sample == 0 || layout.tile_count == 0 ||
      sequence >= layout.tile_count || layout.tiles_x == 0 ||
      layout.tiles_y == 0) {
    return ErrorV1::InvalidTileGeometry;
  }
  const std::uint32_t tile_x = sequence % layout.tiles_x;
  const std::uint32_t tile_y = sequence / layout.tiles_x;
  const std::uint32_t x = tile_x * layout.tile_width;
  const std::uint32_t y = tile_y * layout.tile_height;
  if (x >= layout.width || y >= layout.height) {
    return ErrorV1::OutOfBounds;
  }
  const std::uint32_t width =
      std::min<std::uint32_t>(layout.tile_width, layout.width - x);
  const std::uint32_t height =
      std::min<std::uint32_t>(layout.tile_height, layout.height - y);
  std::uint64_t pixels = 0;
  std::uint64_t samples = 0;
  std::uint64_t bytes = 0;
  if (!checked_multiply(width, height, pixels) ||
      !checked_multiply(pixels, layout.channel_count, samples) ||
      !checked_multiply(samples, layout.bytes_per_sample, bytes)) {
    return ErrorV1::Overflow;
  }
  TileDescriptorV1 candidate{};
  candidate.sequence = sequence;
  candidate.x = x;
  candidate.y = y;
  candidate.width = static_cast<std::uint16_t>(width);
  candidate.height = static_cast<std::uint16_t>(height);
  candidate.sample_count = samples;
  candidate.decoded_bytes = bytes;
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 normalize_lifted(const FrameLayoutV1 &layout, std::int64_t lifted_u,
                         std::int64_t lifted_v,
                         OrientedCoordinateV1 &output) noexcept {
  const ErrorV1 shape_error = validate_layout_shape(layout);
  if (shape_error != ErrorV1::None) {
    return shape_error;
  }
  if (lifted_v < 0 ||
      static_cast<std::uint64_t>(lifted_v) >= layout.height) {
    return ErrorV1::OutOfBounds;
  }
  if (layout.topology == TopologyV1::Planar) {
    if (lifted_u < 0 ||
        static_cast<std::uint64_t>(lifted_u) >= layout.width) {
      return ErrorV1::OutOfBounds;
    }
    output = {
        .u = static_cast<std::uint32_t>(lifted_u),
        .v = static_cast<std::uint32_t>(lifted_v),
        .orientation = OrientationV1::Normal,
    };
    return ErrorV1::None;
  }

  const std::int64_t width = static_cast<std::int64_t>(layout.width);
  std::int64_t quotient = lifted_u / width;
  std::int64_t remainder = lifted_u % width;
  if (remainder < 0) {
    remainder += width;
    --quotient;
  }
  const bool reflected = quotient % 2 != 0;
  const std::uint32_t base_v = static_cast<std::uint32_t>(lifted_v);
  output = {
      .u = static_cast<std::uint32_t>(remainder),
      .v = reflected ? layout.height - 1U - base_v : base_v,
      .orientation = reflected ? OrientationV1::Reflected
                               : OrientationV1::Normal,
  };
  return ErrorV1::None;
}

ErrorV1 step_neighbor(const FrameLayoutV1 &layout,
                      const OrientedCoordinateV1 &origin,
                      DirectionV1 direction,
                      OrientedCoordinateV1 &output) noexcept {
  const ErrorV1 shape_error = validate_layout_shape(layout);
  if (shape_error != ErrorV1::None) {
    return shape_error;
  }
  if (origin.u >= layout.width || origin.v >= layout.height ||
      !valid_orientation(origin.orientation)) {
    return ErrorV1::OutOfBounds;
  }
  if (layout.topology == TopologyV1::Planar &&
      origin.orientation != OrientationV1::Normal) {
    return ErrorV1::OrientationMismatch;
  }

  OrientedCoordinateV1 candidate = origin;
  switch (direction) {
  case DirectionV1::ForwardU:
    if (origin.u + 1U < layout.width) {
      ++candidate.u;
    } else if (layout.topology == TopologyV1::Planar) {
      return ErrorV1::OutOfBounds;
    } else {
      candidate.u = 0;
      candidate.v = layout.height - 1U - origin.v;
      candidate.orientation = toggle(origin.orientation);
    }
    break;
  case DirectionV1::BackwardU:
    if (origin.u > 0) {
      --candidate.u;
    } else if (layout.topology == TopologyV1::Planar) {
      return ErrorV1::OutOfBounds;
    } else {
      candidate.u = layout.width - 1U;
      candidate.v = layout.height - 1U - origin.v;
      candidate.orientation = toggle(origin.orientation);
    }
    break;
  case DirectionV1::PositiveV:
    if (origin.orientation == OrientationV1::Normal) {
      if (origin.v + 1U >= layout.height) {
        return ErrorV1::OutOfBounds;
      }
      ++candidate.v;
    } else {
      if (origin.v == 0) {
        return ErrorV1::OutOfBounds;
      }
      --candidate.v;
    }
    break;
  case DirectionV1::NegativeV:
    if (origin.orientation == OrientationV1::Normal) {
      if (origin.v == 0) {
        return ErrorV1::OutOfBounds;
      }
      --candidate.v;
    } else {
      if (origin.v + 1U >= layout.height) {
        return ErrorV1::OutOfBounds;
      }
      ++candidate.v;
    }
    break;
  default:
    return ErrorV1::OutOfBounds;
  }
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 verify_seam(const FrameLayoutV1 &layout,
                    const ExecutionControlV1 &control,
                    SeamReceiptV1 &receipt) noexcept {
  const ErrorV1 shape_error = validate_layout_shape(layout);
  if (shape_error != ErrorV1::None) {
    return shape_error;
  }
  SeamReceiptV1 candidate{};
  candidate.topology = layout.topology;
  candidate.seam_hash = kFnvOffset;
  ErrorV1 stop_error = ErrorV1::None;
  for (std::uint32_t v = 0; v < layout.height; ++v) {
    if ((v & 63U) == 0U) {
      ++candidate.cancellation_polls;
      if (stopped(control, stop_error)) {
        return stop_error;
      }
    }
    const OrientedCoordinateV1 right{
        .u = layout.width - 1U,
        .v = v,
        .orientation = OrientationV1::Normal,
    };
    const OrientedCoordinateV1 left{
        .u = 0,
        .v = v,
        .orientation = OrientationV1::Normal,
    };
    OrientedCoordinateV1 crossed{};
    OrientedCoordinateV1 returned{};
    if (layout.topology == TopologyV1::Planar) {
      if (step_neighbor(layout, right, DirectionV1::ForwardU, crossed) !=
              ErrorV1::OutOfBounds ||
          step_neighbor(layout, left, DirectionV1::BackwardU, crossed) !=
              ErrorV1::OutOfBounds) {
        return ErrorV1::SeamMismatch;
      }
      candidate.seam_pairs_checked += 2;
      candidate.work_units += 2;
      continue;
    }

    if (step_neighbor(layout, right, DirectionV1::ForwardU, crossed) !=
            ErrorV1::None ||
        crossed.u != 0 || crossed.v != layout.height - 1U - v ||
        crossed.orientation != OrientationV1::Reflected ||
        step_neighbor(layout, crossed, DirectionV1::BackwardU, returned) !=
            ErrorV1::None ||
        returned.u != right.u || returned.v != right.v ||
        returned.orientation != right.orientation) {
      return ErrorV1::SeamMismatch;
    }
    candidate.seam_hash = hash_integer(candidate.seam_hash, v);
    candidate.seam_hash = hash_integer(candidate.seam_hash, crossed.v);
    candidate.seam_hash = hash_integer(
        candidate.seam_hash, static_cast<std::uint8_t>(crossed.orientation));

    if (step_neighbor(layout, left, DirectionV1::BackwardU, crossed) !=
            ErrorV1::None ||
        crossed.u != layout.width - 1U ||
        crossed.v != layout.height - 1U - v ||
        crossed.orientation != OrientationV1::Reflected ||
        step_neighbor(layout, crossed, DirectionV1::ForwardU, returned) !=
            ErrorV1::None ||
        returned.u != left.u || returned.v != left.v ||
        returned.orientation != left.orientation) {
      return ErrorV1::SeamMismatch;
    }
    candidate.seam_pairs_checked += 2;
    candidate.work_units += 4;
  }
  ++candidate.cancellation_polls;
  if (stopped(control, stop_error)) {
    return stop_error;
  }
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 traversal_address(const TraversalShapeV1 &shape,
                          std::uint64_t traversal_index_value,
                          TraversalAddressV1 &output) noexcept {
  std::uint64_t sample_count = 0;
  const ErrorV1 shape_error = validate_shape(shape, sample_count);
  if (shape_error != ErrorV1::None) {
    return shape_error;
  }
  if (traversal_index_value >= sample_count) {
    return ErrorV1::OutOfBounds;
  }
  const std::uint64_t pixel_index = traversal_index_value / shape.channels;
  const std::uint32_t traversal_row =
      static_cast<std::uint32_t>(pixel_index / shape.width);
  TraversalAddressV1 candidate{};
  candidate.u = static_cast<std::uint32_t>(pixel_index % shape.width);
  candidate.v = traversal_row_to_canonical(traversal_row, shape.height,
                                           shape.topology);
  candidate.channel =
      static_cast<std::uint8_t>(traversal_index_value % shape.channels);
  candidate.orientation =
      traversal_row_orientation(traversal_row, shape.topology);
  output = candidate;
  return ErrorV1::None;
}

ErrorV1 traversal_index(const TraversalShapeV1 &shape,
                        const TraversalAddressV1 &address,
                        std::uint64_t &output) noexcept {
  std::uint64_t sample_count = 0;
  const ErrorV1 shape_error = validate_shape(shape, sample_count);
  if (shape_error != ErrorV1::None) {
    return shape_error;
  }
  if (address.u >= shape.width || address.v >= shape.height ||
      address.channel >= shape.channels ||
      !valid_orientation(address.orientation)) {
    return ErrorV1::OutOfBounds;
  }
  const std::uint32_t traversal_row = canonical_row_to_traversal(
      address.v, shape.height, shape.topology);
  if (address.orientation !=
      traversal_row_orientation(traversal_row, shape.topology)) {
    return ErrorV1::OrientationMismatch;
  }
  std::uint64_t pixel = 0;
  std::uint64_t index = 0;
  if (!checked_multiply(traversal_row, shape.width, pixel) ||
      pixel > std::numeric_limits<std::uint64_t>::max() - address.u) {
    return ErrorV1::Overflow;
  }
  pixel += address.u;
  if (!checked_multiply(pixel, shape.channels, index) ||
      index > std::numeric_limits<std::uint64_t>::max() - address.channel) {
    return ErrorV1::Overflow;
  }
  index += address.channel;
  if (index >= sample_count) {
    return ErrorV1::OutOfBounds;
  }
  output = index;
  return ErrorV1::None;
}

ErrorV1 transform_samples(const TraversalShapeV1 &shape,
                          TraversalOperationV1 operation,
                          std::span<const std::uint16_t> input,
                          std::span<std::uint16_t> output,
                          std::span<std::uint16_t> caller_scratch,
                          const ExecutionControlV1 &control,
                          TraversalReceiptV1 &receipt) noexcept {
  std::uint64_t sample_count = 0;
  const ErrorV1 shape_error = validate_shape(shape, sample_count);
  if (shape_error != ErrorV1::None) {
    return shape_error;
  }
  std::uint64_t scratch_bytes = 0;
  if (!checked_multiply(sample_count, sizeof(std::uint16_t), scratch_bytes)) {
    return ErrorV1::Overflow;
  }
  if (scratch_bytes > kMaximumScratchBytesPerWorkerV1) {
    return ErrorV1::LimitExceeded;
  }
  if (sample_count > std::numeric_limits<std::size_t>::max() ||
      input.size() != static_cast<std::size_t>(sample_count) ||
      output.size() != static_cast<std::size_t>(sample_count) ||
      caller_scratch.size() != static_cast<std::size_t>(sample_count)) {
    return ErrorV1::InvalidBuffer;
  }
  const std::span<const std::uint16_t> scratch_const(caller_scratch.data(),
                                                     caller_scratch.size());
  if (ranges_overlap(input, scratch_const) ||
      ranges_overlap(std::span<const std::uint16_t>(output.data(), output.size()),
                     scratch_const)) {
    return ErrorV1::AliasedScratch;
  }
  if (operation != TraversalOperationV1::ForwardPermutation &&
      operation != TraversalOperationV1::InversePermutation) {
    return ErrorV1::InvalidBuffer;
  }

  TraversalReceiptV1 candidate{};
  candidate.topology = shape.topology;
  candidate.operation = operation;
  candidate.sample_count = sample_count;
  candidate.caller_scratch_bytes = scratch_bytes;
  candidate.peak_internal_bytes = sizeof(TraversalAddressV1) +
                                  sizeof(TraversalReceiptV1);
  candidate.traversal_hash = kFnvOffset;
  ErrorV1 stop_error = ErrorV1::None;
  for (std::uint64_t index = 0; index < sample_count; ++index) {
    if ((index & UINT64_C(255)) == 0) {
      ++candidate.cancellation_polls;
      if (stopped(control, stop_error)) {
        return stop_error;
      }
    }
    TraversalAddressV1 address{};
    const ErrorV1 address_error = traversal_address(shape, index, address);
    if (address_error != ErrorV1::None) {
      return address_error;
    }
    std::uint64_t raster_pixel = 0;
    std::uint64_t raster_index = 0;
    if (!checked_multiply(address.v, shape.width, raster_pixel) ||
        raster_pixel > std::numeric_limits<std::uint64_t>::max() - address.u) {
      return ErrorV1::Overflow;
    }
    raster_pixel += address.u;
    if (!checked_multiply(raster_pixel, shape.channels, raster_index) ||
        raster_index >
            std::numeric_limits<std::uint64_t>::max() - address.channel) {
      return ErrorV1::Overflow;
    }
    raster_index += address.channel;
    const auto traversal_offset = static_cast<std::size_t>(index);
    const auto raster_offset = static_cast<std::size_t>(raster_index);
    if (operation == TraversalOperationV1::ForwardPermutation) {
      caller_scratch[traversal_offset] = input[raster_offset];
    } else {
      caller_scratch[raster_offset] = input[traversal_offset];
    }
    candidate.traversal_hash = hash_integer(candidate.traversal_hash, address.u);
    candidate.traversal_hash = hash_integer(candidate.traversal_hash, address.v);
    candidate.traversal_hash =
        hash_integer(candidate.traversal_hash, address.channel);
    candidate.traversal_hash = hash_integer(
        candidate.traversal_hash,
        static_cast<std::uint8_t>(address.orientation));
    ++candidate.work_units;
  }
  ++candidate.cancellation_polls;
  if (stopped(control, stop_error)) {
    return stop_error;
  }
  std::copy(caller_scratch.begin(), caller_scratch.end(), output.begin());
  receipt = candidate;
  return ErrorV1::None;
}

ErrorV1 select_topology(TopologyV1 requested,
                        bool mobius_capability_available,
                        bool allow_planar_fallback,
                        TopologySelectionV1 &output) noexcept {
  if (!valid_topology(requested)) {
    return ErrorV1::UnsupportedTopology;
  }
  TopologySelectionV1 candidate{};
  candidate.requested = requested;
  candidate.executed = requested;
  if (requested == TopologyV1::Mobius && !mobius_capability_available) {
    if (!allow_planar_fallback) {
      return ErrorV1::UnsupportedTopology;
    }
    candidate.executed = TopologyV1::Planar;
    candidate.fallback_reason =
        FallbackReasonV1::MobiusCapabilityUnavailable;
  }
  output = candidate;
  return ErrorV1::None;
}

const char *error_name(ErrorV1 error) noexcept {
  switch (error) {
  case ErrorV1::None:
    return "none";
  case ErrorV1::InvalidIdentity:
    return "invalid-identity";
  case ErrorV1::UnsupportedVersion:
    return "unsupported-version";
  case ErrorV1::InvalidProfile:
    return "invalid-profile";
  case ErrorV1::InvalidExtent:
    return "invalid-extent";
  case ErrorV1::InvalidChannelCount:
    return "invalid-channel-count";
  case ErrorV1::InvalidTileGeometry:
    return "invalid-tile-geometry";
  case ErrorV1::InvalidBasis:
    return "invalid-basis";
  case ErrorV1::DuplicateBasis:
    return "duplicate-basis";
  case ErrorV1::InvalidAudioMetadata:
    return "invalid-audio-metadata";
  case ErrorV1::Overflow:
    return "overflow";
  case ErrorV1::LimitExceeded:
    return "limit-exceeded";
  case ErrorV1::OutOfBounds:
    return "out-of-bounds";
  case ErrorV1::SeamMismatch:
    return "seam-mismatch";
  case ErrorV1::OrientationMismatch:
    return "orientation-mismatch";
  case ErrorV1::UnsupportedTopology:
    return "unsupported-topology";
  case ErrorV1::InvalidBuffer:
    return "invalid-buffer";
  case ErrorV1::AliasedScratch:
    return "aliased-scratch";
  case ErrorV1::Cancelled:
    return "cancelled";
  case ErrorV1::DeadlineExceeded:
    return "deadline-exceeded";
  }
  return "unknown";
}

} // namespace latticewake::codec::mobius
