#include "lsc_container_v2_reference_decoder.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace latticewake::codec::conformance {
namespace {

struct ChunkHeader {
  std::uint32_t fourcc{};
  std::uint16_t header_bytes{};
  std::uint16_t layout_version{};
  std::uint32_t flags{};
  std::uint32_t reserved{};
  std::uint64_t chunk_id{};
  std::uint64_t payload_bytes{};
  std::uint64_t maximum_decoded_bytes{};
  std::uint16_t track{};
  std::uint16_t reference_count{};
  std::uint32_t slice_id{};
  std::uint64_t frame_id{};
  std::int64_t pts{};
  std::uint32_t payload_crc{};
  std::uint32_t header_crc{};
};

struct Binding {
  bool present{};
  std::uint8_t topology{};
  std::uint8_t seam_orientation{};
  std::uint16_t channels{};
  std::uint32_t topology_magic{};
  std::uint16_t topology_major{};
  std::uint16_t topology_minor{};
  std::uint64_t basis_family{};
  std::uint64_t topology_hash{};
  std::array<std::uint8_t, 32> semantic_digest{};
};

enum class Phase : std::uint8_t {
  Descriptor,
  Basis,
  Audio,
  Units,
  Footer,
  Done,
};

[[nodiscard]] bool has_bytes(std::span<const std::uint8_t> bytes,
                             std::size_t offset, std::size_t count) noexcept {
  return offset <= bytes.size() && count <= bytes.size() - offset;
}

[[nodiscard]] std::uint16_t read_u16(std::span<const std::uint8_t> bytes,
                                     std::size_t offset) noexcept {
  return static_cast<std::uint16_t>(
      static_cast<std::uint16_t>(bytes[offset]) |
      static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1U])
                                  << 8U));
}

[[nodiscard]] std::uint32_t read_u32(std::span<const std::uint8_t> bytes,
                                     std::size_t offset) noexcept {
  return static_cast<std::uint32_t>(bytes[offset]) |
         (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
         (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
         (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

[[nodiscard]] std::uint64_t read_u64(std::span<const std::uint8_t> bytes,
                                     std::size_t offset) noexcept {
  std::uint64_t value = 0;
  for (std::size_t index = 0; index < 8U; ++index) {
    value |= static_cast<std::uint64_t>(bytes[offset + index])
             << static_cast<unsigned>(index * 8U);
  }
  return value;
}

[[nodiscard]] std::int64_t read_i64(std::span<const std::uint8_t> bytes,
                                    std::size_t offset) noexcept {
  return std::bit_cast<std::int64_t>(read_u64(bytes, offset));
}

void copy_bytes(std::span<const std::uint8_t> source, std::size_t offset,
                std::span<std::uint8_t> destination) noexcept {
  for (std::size_t index = 0; index < destination.size(); ++index) {
    destination[index] = source[offset + index];
  }
}

[[nodiscard]] bool all_zero(std::span<const std::uint8_t> bytes) noexcept {
  for (const std::uint8_t value : bytes) {
    if (value != 0U) return false;
  }
  return true;
}

[[nodiscard]] bool equal_bytes(std::span<const std::uint8_t> left,
                               std::span<const std::uint8_t> right) noexcept {
  if (left.size() != right.size()) return false;
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (left[index] != right[index]) return false;
  }
  return true;
}

[[nodiscard]] std::uint32_t crc32c(
    std::span<const std::uint8_t> bytes) noexcept {
  // Castagnoli, reflected, initial/final XOR as used by CRC32C.
  std::uint32_t crc = UINT32_C(0xffffffff);
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (unsigned bit = 0; bit < 8U; ++bit) {
      const std::uint32_t mask =
          static_cast<std::uint32_t>(-
              static_cast<std::int32_t>(crc & 1U));
      crc = (crc >> 1U) ^ (UINT32_C(0x82f63b78) & mask);
    }
  }
  return ~crc;
}

[[nodiscard]] bool checked_add(std::size_t left, std::size_t right,
                               std::size_t &result) noexcept {
  if (right > std::numeric_limits<std::size_t>::max() - left) return false;
  result = left + right;
  return true;
}

[[nodiscard]] bool checked_mul(std::size_t left, std::size_t right,
                               std::size_t &result) noexcept {
  if (left != 0U &&
      right > std::numeric_limits<std::size_t>::max() / left) {
    return false;
  }
  result = left * right;
  return true;
}

[[nodiscard]] bool to_size(std::uint64_t value, std::size_t &result) noexcept {
  if (value > static_cast<std::uint64_t>(
                  std::numeric_limits<std::size_t>::max())) {
    return false;
  }
  result = static_cast<std::size_t>(value);
  return true;
}

[[nodiscard]] DecodeResult failure(DecodeError error, std::size_t consumed,
                                   std::size_t trace_events) noexcept {
  return DecodeResult{error, consumed, trace_events, false};
}

[[nodiscard]] bool emit(std::span<TraceEvent> trace, std::size_t &count,
                        const TraceEvent &event) noexcept {
  if (count >= trace.size()) return false;
  trace[count++] = event;
  return true;
}

[[nodiscard]] bool is_chunk_event(const TraceEvent &event) noexcept {
  return event.kind == TraceEventKind::Chunk ||
         event.kind == TraceEventKind::Descriptor ||
         event.kind == TraceEventKind::Footer;
}

[[nodiscard]] bool has_chunk_id(std::span<const TraceEvent> trace,
                                std::size_t count,
                                std::uint64_t chunk_id) noexcept {
  for (std::size_t index = 0; index < count; ++index) {
    if (is_chunk_event(trace[index]) && trace[index].chunk_id == chunk_id) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] const TraceEvent *find_chunk(
    std::span<const TraceEvent> trace, std::size_t count, std::uint32_t fourcc,
    std::uint64_t offset) noexcept {
  for (std::size_t index = 0; index < count; ++index) {
    const TraceEvent &event = trace[index];
    if (is_chunk_event(event) && event.fourcc == fourcc &&
        event.offset == offset) {
      return &event;
    }
  }
  return nullptr;
}

[[nodiscard]] bool has_frame(std::span<const TraceEvent> trace,
                             std::size_t count, std::uint64_t frame_id,
                             std::uint64_t before_offset) noexcept {
  for (std::size_t index = 0; index < count; ++index) {
    const TraceEvent &event = trace[index];
    if (event.kind == TraceEventKind::Chunk && event.fourcc == kFram &&
        event.frame_id == frame_id && event.offset < before_offset) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] bool has_slice(std::span<const TraceEvent> trace,
                             std::size_t count, std::uint64_t frame_id,
                             std::uint32_t slice_id) noexcept {
  for (std::size_t index = 0; index < count; ++index) {
    const TraceEvent &event = trace[index];
    if (event.kind == TraceEventKind::Chunk && event.fourcc == kSlce &&
        event.frame_id == frame_id && event.slice_id == slice_id) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] std::size_t count_slices(std::span<const TraceEvent> trace,
                                       std::size_t count,
                                       std::uint64_t frame_id) noexcept {
  std::size_t result = 0;
  for (std::size_t index = 0; index < count; ++index) {
    const TraceEvent &event = trace[index];
    if (event.kind == TraceEventKind::Chunk && event.fourcc == kSlce &&
        event.frame_id == frame_id) {
      ++result;
    }
  }
  return result;
}

[[nodiscard]] bool index_key_less(
    std::uint16_t left_track, std::int64_t left_pts,
    std::uint64_t left_frame, std::uint32_t left_slice,
    std::uint16_t right_track, std::int64_t right_pts,
    std::uint64_t right_frame, std::uint32_t right_slice) noexcept {
  if (left_track != right_track) return left_track < right_track;
  if (left_pts != right_pts) return left_pts < right_pts;
  if (left_frame != right_frame) return left_frame < right_frame;
  return left_slice < right_slice;
}

[[nodiscard]] bool known_chunk(std::uint32_t fourcc) noexcept {
  return fourcc == kDesc || fourcc == kBasi || fourcc == kAudd ||
         fourcc == kFram || fourcc == kSlce || fourcc == kIndx ||
         fourcc == kFoot;
}

[[nodiscard]] bool parse_header(std::span<const std::uint8_t> input,
                                std::size_t offset,
                                ChunkHeader &header) noexcept {
  if (!has_bytes(input, offset, kChunkHeaderBytes)) return false;
  header.fourcc = read_u32(input, offset);
  header.header_bytes = read_u16(input, offset + 4U);
  header.layout_version = read_u16(input, offset + 6U);
  header.flags = read_u32(input, offset + 8U);
  header.reserved = read_u32(input, offset + 12U);
  header.chunk_id = read_u64(input, offset + 16U);
  header.payload_bytes = read_u64(input, offset + 24U);
  header.maximum_decoded_bytes = read_u64(input, offset + 32U);
  header.track = read_u16(input, offset + 40U);
  header.reference_count = read_u16(input, offset + 42U);
  header.slice_id = read_u32(input, offset + 44U);
  header.frame_id = read_u64(input, offset + 48U);
  header.pts = read_i64(input, offset + 56U);
  header.payload_crc = read_u32(input, offset + 64U);
  header.header_crc = read_u32(input, offset + 68U);
  return true;
}

void fill_chunk_event(const ChunkHeader &header, std::size_t offset,
                      TraceEvent &event) noexcept {
  event = TraceEvent{};
  event.kind = TraceEventKind::Chunk;
  event.fourcc = header.fourcc;
  event.offset = offset;
  event.chunk_id = header.chunk_id;
  event.payload_bytes = header.payload_bytes;
  event.decoded_bytes = header.maximum_decoded_bytes;
  event.frame_id = header.frame_id;
  event.pts = header.pts;
  event.slice_id = header.slice_id;
  event.track = header.track;
  event.flags = static_cast<std::uint16_t>(header.flags);
  event.orientation = (header.flags & kChunkReflected) != 0U
                          ? kReflectedOrientation
                          : kNormalOrientation;
  event.recovery_root = (header.flags & kChunkRecoveryRoot) != 0U
                            ? static_cast<std::uint8_t>(1U)
                            : static_cast<std::uint8_t>(0U);
}

[[nodiscard]] bool metadata_common_fields_valid(
    const ChunkHeader &header) noexcept {
  return header.maximum_decoded_bytes == header.payload_bytes &&
         header.track == 0U && header.reference_count == 0U &&
         header.slice_id == 0U && header.frame_id == 0U && header.pts == 0;
}

[[nodiscard]] bool frame_common_fields_valid(
    const ChunkHeader &header) noexcept {
  return header.maximum_decoded_bytes == header.payload_bytes &&
         header.track < kMaximumTracks &&
         header.reference_count <= kMaximumReferences &&
         header.slice_id == 0U && header.frame_id != 0U;
}

[[nodiscard]] DecodeResult decode_impl(std::span<const std::uint8_t> input,
                                       std::span<TraceEvent> trace) noexcept {
  if (input.size() < kPreambleBytes) {
    return failure(DecodeError::Truncated, input.size(), 0);
  }
  if (input[0] != static_cast<std::uint8_t>('L') ||
      input[1] != static_cast<std::uint8_t>('S') ||
      input[2] != static_cast<std::uint8_t>('C') || input[3] != 0x1aU) {
    return failure(DecodeError::InvalidPreamble, 0, 0);
  }

  const std::uint16_t major = read_u16(input, 4U);
  const std::uint16_t minor = read_u16(input, 6U);
  if (major != 2U || minor != 0U) {
    return failure(DecodeError::UnsupportedVersion, 4U, 0);
  }
  if (read_u16(input, 8U) != kPreambleBytes ||
      read_u16(input, 10U) != kChunkHeaderBytes) {
    return failure(DecodeError::InvalidPreamble, 8U, 0);
  }

  const std::uint32_t preamble_flags = read_u32(input, 12U);
  if ((preamble_flags & ~kPreambleLiveIncomplete) != 0U) {
    return failure(DecodeError::InvalidPreambleFlags, 12U, 0);
  }
  const bool live = (preamble_flags & kPreambleLiveIncomplete) != 0U;
  if (read_u64(input, 48U) != kPreambleBytes) {
    return failure(DecodeError::InvalidPreamble, 48U, 0);
  }
  const std::uint64_t preamble_footer_offset = read_u64(input, 56U);
  if ((live && preamble_footer_offset != 0U) ||
      (!live && preamble_footer_offset < kPreambleBytes)) {
    return failure(DecodeError::InvalidPreamble, 56U, 0);
  }

  Binding binding{};
  copy_bytes(input, 16U, std::span(binding.semantic_digest));
  Phase phase = Phase::Descriptor;
  std::size_t trace_count = 0;
  std::size_t offset = kPreambleBytes;
  std::size_t chunk_count = 0;
  std::size_t slice_count = 0;
  std::size_t indexed_slice_count = 0;
  std::size_t metadata_bytes = 0;
  std::size_t presentation_bytes = 0;
  bool saw_descriptor = false;
  bool saw_basis = false;
  bool saw_audio = false;
  bool saw_unit = false;
  bool saw_slice = false;
  bool saw_index = false;
  bool saw_footer = false;
  std::uint64_t descriptor_chunk_id = 0;
  std::size_t index_offset = 0;
  std::uint64_t index_chunk_id = 0;
  std::uint64_t current_frame_id = 0;

  while (offset < input.size()) {
    if (phase == Phase::Done) {
      return failure(DecodeError::InvalidOrder, offset, trace_count);
    }

    ChunkHeader header{};
    if (!parse_header(input, offset, header)) {
      return failure(DecodeError::Truncated, offset, trace_count);
    }
    if (header.header_bytes > kMaximumHeaderBytes) {
      return failure(DecodeError::ResourceLimit, offset + 4U, trace_count);
    }
    if (header.header_bytes != kChunkHeaderBytes ||
        header.layout_version != 0U) {
      return failure(DecodeError::InvalidHeader, offset, trace_count);
    }
    if (header.reserved != 0U) {
      return failure(DecodeError::ReservedNonZero, offset + 12U,
                     trace_count);
    }
    if ((header.flags & ~kChunkKnownFlags) != 0U) {
      return failure(DecodeError::InvalidFlags, offset + 8U, trace_count);
    }
    if (header.chunk_id == 0U) {
      return failure(DecodeError::InvalidHeader, offset + 16U, trace_count);
    }
    if (header.track >= kMaximumTracks ||
        header.reference_count > kMaximumReferences ||
        header.slice_id >= kMaximumSlicesPerFrame) {
      return failure(DecodeError::ResourceLimit, offset, trace_count);
    }
    if (crc32c(input.subspan(offset, 68U)) != header.header_crc) {
      return failure(DecodeError::InvalidHeaderCrc, offset + 68U,
                     trace_count);
    }

    const bool known = known_chunk(header.fourcc);
    if (!known && (header.flags & kChunkCritical) != 0U) {
      return failure(DecodeError::UnknownCriticalChunk, offset, trace_count);
    }
    if (has_chunk_id(std::span<const TraceEvent>(trace.data(), trace_count),
                     trace_count, header.chunk_id)) {
      return failure(DecodeError::DuplicateChunkId, offset + 16U,
                     trace_count);
    }

    std::size_t payload_offset = 0;
    if (!checked_add(offset, kChunkHeaderBytes, payload_offset)) {
      return failure(DecodeError::LengthOverflow, offset + 24U,
                     trace_count);
    }
    const bool is_slice = header.fourcc == kSlce;
    if (is_slice) {
      if (header.payload_bytes > kMaximumSliceBytes ||
          header.maximum_decoded_bytes > kMaximumSliceBytes) {
        return failure(DecodeError::ResourceLimit, offset + 24U,
                       trace_count);
      }
    } else if (header.payload_bytes > kMaximumMetadataBytes ||
               (header.fourcc == kIndx &&
                header.payload_bytes > kMaximumIndexBytes)) {
      return failure(DecodeError::ResourceLimit, offset + 24U,
                     trace_count);
    }

    std::size_t payload_size = 0;
    if (!to_size(header.payload_bytes, payload_size)) {
      return failure(DecodeError::LengthOverflow, offset + 24U,
                     trace_count);
    }
    if (!has_bytes(input, payload_offset, payload_size)) {
      return failure(DecodeError::Truncated, payload_offset, trace_count);
    }
    std::size_t payload_end = 0;
    if (!checked_add(payload_offset, payload_size, payload_end)) {
      return failure(DecodeError::LengthOverflow, offset + 24U,
                     trace_count);
    }
    if (crc32c(input.subspan(payload_offset, payload_size)) !=
        header.payload_crc) {
      return failure(DecodeError::InvalidPayloadCrc, payload_offset,
                     trace_count);
    }
    const auto payload = input.subspan(payload_offset, payload_size);

    if (!known) {
      if (phase == Phase::Descriptor || phase == Phase::Basis ||
          phase == Phase::Audio || phase == Phase::Done ||
          (header.flags & (kChunkRecoveryRoot | kChunkReflected)) != 0U ||
          !metadata_common_fields_valid(header)) {
        return failure(DecodeError::InvalidOrder, offset, trace_count);
      }
      std::size_t next_metadata_bytes = 0;
      if (!checked_add(metadata_bytes, payload_size, next_metadata_bytes) ||
          next_metadata_bytes > kMaximumMetadataBytes) {
        return failure(DecodeError::ResourceLimit, payload_offset,
                       trace_count);
      }
      metadata_bytes = next_metadata_bytes;
      TraceEvent event{};
      fill_chunk_event(header, offset, event);
      if (!emit(trace, trace_count, event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      offset = payload_end;
      ++chunk_count;
      continue;
    }

    if ((header.flags & kChunkCritical) == 0U) {
      return failure(DecodeError::InvalidFlags, offset + 8U, trace_count);
    }
    if (header.fourcc != kSlce &&
        (header.flags & (kChunkRecoveryRoot | kChunkReflected)) != 0U) {
      return failure(DecodeError::InvalidFlags, offset + 8U, trace_count);
    }

    if (header.fourcc == kDesc) {
      if (phase != Phase::Descriptor || saw_descriptor ||
          payload_size != kDescriptorBytes ||
          !metadata_common_fields_valid(header)) {
        return failure(DecodeError::InvalidDescriptor, offset, trace_count);
      }
      const std::uint16_t layout_version = read_u16(payload, 0U);
      const std::uint16_t profile = read_u16(payload, 2U);
      const std::uint8_t topology = payload[4U];
      const std::uint8_t seam_orientation = payload[5U];
      const std::uint8_t channels_byte = payload[6U];
      const std::uint8_t bytes_per_sample = payload[7U];
      const std::uint32_t width = read_u32(payload, 8U);
      const std::uint32_t height = read_u32(payload, 12U);
      const std::uint32_t display_width = read_u32(payload, 16U);
      const std::uint32_t display_height = read_u32(payload, 20U);
      const std::uint16_t tile_width = read_u16(payload, 24U);
      const std::uint16_t tile_height = read_u16(payload, 26U);
      const std::uint32_t timebase_numerator = read_u32(payload, 28U);
      const std::uint32_t timebase_denominator = read_u32(payload, 32U);
      const std::uint64_t stream_id = read_u64(payload, 36U);
      const std::uint64_t basis_family = read_u64(payload, 44U);
      const std::uint32_t topology_magic = read_u32(payload, 52U);
      const std::uint16_t topology_major = read_u16(payload, 56U);
      const std::uint16_t topology_minor = read_u16(payload, 58U);
      const std::uint64_t topology_authority = read_u64(payload, 60U);
      const std::uint64_t topology_hash = read_u64(payload, 68U);
      if (layout_version != 1U || profile == 0U ||
          (topology != kPlanarTopology && topology != kMobiusTopology) ||
          (seam_orientation != kNormalOrientation &&
           seam_orientation != kReflectedOrientation) ||
          channels_byte == 0U || channels_byte > kMaximumChannels ||
          bytes_per_sample == 0U || width == 0U || width > kMaximumWidth ||
          height == 0U || height > kMaximumHeight || display_width == 0U ||
          display_width > width || display_height == 0U ||
          display_height > height || tile_width == 0U || tile_height == 0U ||
          tile_width > width || tile_height > height ||
          timebase_numerator == 0U || timebase_denominator == 0U ||
          stream_id == 0U || basis_family == 0U ||
          topology_magic != kMobiusTopologyMagic || topology_major != 1U ||
          topology_minor != 0U || topology_authority == 0U ||
          topology_hash == 0U || !all_zero(payload.subspan(108U, 4U))) {
        return failure(DecodeError::InvalidDescriptor, payload_offset,
                       trace_count);
      }
      if (!equal_bytes(payload.subspan(76U, 32U),
                       std::span<const std::uint8_t>(
                           binding.semantic_digest))) {
        return failure(DecodeError::DescriptorBindingMismatch,
                       payload_offset + 76U, trace_count);
      }

      binding.present = true;
      binding.topology = topology;
      binding.seam_orientation = seam_orientation;
      binding.channels = channels_byte;
      binding.topology_magic = topology_magic;
      binding.topology_major = topology_major;
      binding.topology_minor = topology_minor;
      binding.basis_family = basis_family;
      binding.topology_hash = topology_hash;

      TraceEvent event{};
      event.kind = TraceEventKind::Descriptor;
      event.fourcc = header.fourcc;
      event.offset = offset;
      event.chunk_id = header.chunk_id;
      event.payload_bytes = header.payload_bytes;
      event.decoded_bytes = header.maximum_decoded_bytes;
      event.width = width;
      event.height = height;
      event.display_width = display_width;
      event.display_height = display_height;
      event.tile_width = tile_width;
      event.tile_height = tile_height;
      event.profile = profile;
      event.channels = channels_byte;
      event.descriptor_layout_version = layout_version;
      event.topology = topology;
      event.bytes_per_sample = bytes_per_sample;
      event.seam_axis = seam_orientation;
      event.timebase_numerator = timebase_numerator;
      event.timebase_denominator = timebase_denominator;
      event.stream_id = stream_id;
      event.topology_magic = topology_magic;
      event.topology_version = topology_major;
      event.derived_presentation_authority = topology_authority;
      event.topology_descriptor_hash_value = topology_hash;
      event.basis_family = basis_family;
      copy_bytes(payload, 68U,
                 std::span<std::uint8_t>(event.topology_descriptor_hash)
                     .first(8U));
      copy_bytes(payload, 76U, std::span<std::uint8_t>(event.semantic_digest));
      if (!emit(trace, trace_count, event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      saw_descriptor = true;
      descriptor_chunk_id = header.chunk_id;
      phase = Phase::Basis;
    } else if (header.fourcc == kBasi) {
      if (phase != Phase::Basis || saw_basis || !binding.present ||
          !metadata_common_fields_valid(header) ||
          payload_size < kBasisHeaderBytes) {
        return failure(DecodeError::InvalidBasis, offset, trace_count);
      }
      const std::uint64_t basis_family = read_u64(payload, 0U);
      const std::uint16_t channel_count = read_u16(payload, 8U);
      const std::uint16_t entry_bytes = read_u16(payload, 10U);
      if (basis_family != binding.basis_family ||
          channel_count != binding.channels) {
        return failure(DecodeError::BasisBindingMismatch, payload_offset,
                       trace_count);
      }
      if (channel_count == 0U || channel_count > kMaximumChannels ||
          entry_bytes != kBasisEntryBytes ||
          !all_zero(payload.subspan(12U, 4U))) {
        return failure(DecodeError::InvalidBasis, payload_offset,
                       trace_count);
      }
      std::size_t entries_bytes = 0;
      std::size_t expected_size = 0;
      if (!checked_mul(channel_count, kBasisEntryBytes, entries_bytes) ||
          !checked_add(kBasisHeaderBytes, entries_bytes, expected_size) ||
          expected_size != payload_size) {
        return failure(DecodeError::InvalidBasis, payload_offset,
                       trace_count);
      }
      for (std::uint16_t index = 0; index < channel_count; ++index) {
        const std::size_t entry_offset =
            kBasisHeaderBytes + static_cast<std::size_t>(index) *
                                    kBasisEntryBytes;
        const std::uint64_t basis_id = read_u64(payload, entry_offset);
        const std::uint8_t support_unit = payload[entry_offset + 8U];
        const std::int64_t support_min =
            read_i64(payload, entry_offset + 12U);
        const std::int64_t support_max =
            read_i64(payload, entry_offset + 20U);
        const std::uint32_t normalization =
            read_u32(payload, entry_offset + 28U);
        if (basis_id == 0U || support_unit == 0U ||
            !all_zero(payload.subspan(entry_offset + 9U, 3U)) ||
            support_max <= support_min || normalization == 0U) {
          return failure(DecodeError::InvalidBasis,
                         payload_offset + entry_offset, trace_count);
        }
        for (std::uint16_t prior = 0; prior < index; ++prior) {
          const std::size_t prior_offset =
              kBasisHeaderBytes + static_cast<std::size_t>(prior) *
                                      kBasisEntryBytes;
          if (read_u64(payload, prior_offset) == basis_id) {
            return failure(DecodeError::InvalidBasis,
                           payload_offset + entry_offset, trace_count);
          }
        }
      }
      TraceEvent event{};
      fill_chunk_event(header, offset, event);
      if (!emit(trace, trace_count, event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      saw_basis = true;
      phase = Phase::Audio;
    } else if (header.fourcc == kAudd) {
      if (phase != Phase::Audio || saw_audio || !binding.present ||
          !metadata_common_fields_valid(header) ||
          payload_size != kAudioDescriptorBytes) {
        return failure(DecodeError::InvalidAudioDescriptor, offset,
                       trace_count);
      }
      const std::uint16_t layout_version = read_u16(payload, 0U);
      const std::uint8_t topology = payload[2U];
      const std::uint8_t seam_orientation = payload[3U];
      const std::uint8_t phase_policy = payload[4U];
      const std::uint8_t object_count = payload[5U];
      const std::uint8_t rendered_voice_count = payload[6U];
      const std::uint8_t critical_cue_count = payload[7U];
      const std::uint32_t sample_rate = read_u32(payload, 8U);
      const std::uint16_t time_bins = read_u16(payload, 12U);
      const std::uint16_t frequency_bins = read_u16(payload, 14U);
      const std::uint64_t spectral_basis = read_u64(payload, 16U);
      const std::uint64_t spatial_basis = read_u64(payload, 24U);
      const std::uint64_t object_layout = read_u64(payload, 32U);
      const std::uint16_t hidden_axis_mask = read_u16(payload, 44U);
      if (layout_version != 1U ||
          (topology != kPlanarTopology && topology != kMobiusTopology) ||
          (seam_orientation != kNormalOrientation &&
           seam_orientation != kReflectedOrientation) ||
          phase_policy == 0U || object_count > 8U ||
          rendered_voice_count > 32U || critical_cue_count > object_count ||
          sample_rate < 8'000U || sample_rate > 384'000U || time_bins == 0U ||
          time_bins > 4'096U || frequency_bins == 0U || spatial_basis == 0U ||
          object_layout == 0U || (hidden_axis_mask & 0xf000U) != 0U ||
          !all_zero(payload.subspan(46U, 18U))) {
        return failure(DecodeError::InvalidAudioDescriptor, payload_offset,
                       trace_count);
      }
      if (topology != binding.topology ||
          seam_orientation != binding.seam_orientation ||
          spectral_basis != binding.basis_family) {
        return failure(DecodeError::BasisBindingMismatch, payload_offset,
                       trace_count);
      }
      TraceEvent event{};
      fill_chunk_event(header, offset, event);
      event.audio_layout_version = layout_version;
      event.audio_phase_policy = phase_policy;
      event.audio_object_count = object_count;
      event.audio_rendered_voice_count = rendered_voice_count;
      event.audio_critical_cue_count = critical_cue_count;
      event.audio_sample_rate = sample_rate;
      event.audio_time_bins = time_bins;
      event.audio_frequency_bins = frequency_bins;
      event.audio_spectral_basis = spectral_basis;
      event.audio_spatial_basis = spatial_basis;
      event.audio_object_layout = object_layout;
      event.audio_seam_phase_turn =
          static_cast<std::int32_t>(read_u32(payload, 40U));
      event.audio_hidden_axis_mask = hidden_axis_mask;
      if (!emit(trace, trace_count, event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      saw_audio = true;
      phase = Phase::Units;
    } else if (header.fourcc == kFram) {
      if (phase != Phase::Units || !binding.present ||
          !frame_common_fields_valid(header) || payload_size != kFrameBytes) {
        return failure(DecodeError::InvalidFrame, offset, trace_count);
      }
      if (has_frame(std::span<const TraceEvent>(trace.data(), trace_count),
                    trace_count, header.frame_id,
                    std::numeric_limits<std::uint64_t>::max())) {
        return failure(DecodeError::InvalidFrame, offset, trace_count);
      }
      const std::uint64_t duration = read_u64(payload, 0U);
      const std::uint8_t frame_type = payload[8U];
      if (duration == 0U || (frame_type != 1U && frame_type != 2U) ||
          !all_zero(payload.subspan(9U, 7U))) {
        return failure(DecodeError::InvalidFrame, payload_offset,
                       trace_count);
      }
      for (std::uint16_t index = 0; index < kMaximumReferences; ++index) {
        const std::uint64_t reference =
            read_u64(payload, 16U + static_cast<std::size_t>(index) * 8U);
        if (index >= header.reference_count) {
          if (reference != 0U) {
            return failure(DecodeError::InvalidReference, payload_offset,
                           trace_count);
          }
          continue;
        }
        if (frame_type == 1U || reference == 0U ||
            reference >= header.frame_id ||
            !has_frame(std::span<const TraceEvent>(trace.data(), trace_count),
                       trace_count, reference, offset)) {
          return failure(DecodeError::InvalidReference, payload_offset,
                         trace_count);
        }
        for (std::uint16_t prior = 0; prior < index; ++prior) {
          if (read_u64(payload,
                       16U + static_cast<std::size_t>(prior) * 8U) ==
              reference) {
            return failure(DecodeError::InvalidReference, payload_offset,
                           trace_count);
          }
        }
      }
      if (frame_type == 1U && header.reference_count != 0U) {
        return failure(DecodeError::InvalidReference, offset + 42U,
                       trace_count);
      }
      if (frame_type == 2U && header.reference_count == 0U) {
        return failure(DecodeError::InvalidReference, offset + 42U,
                       trace_count);
      }
      TraceEvent event{};
      fill_chunk_event(header, offset, event);
      event.frame_duration = duration;
      event.frame_type = frame_type;
      for (std::uint16_t index = 0; index < header.reference_count; ++index)
        event.frame_references[index] =
            read_u64(payload, 16U + static_cast<std::size_t>(index) * 8U);
      if (!emit(trace, trace_count, event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      current_frame_id = header.frame_id;
      saw_unit = true;
    } else if (header.fourcc == kSlce) {
      if (phase != Phase::Units || !binding.present ||
          header.reference_count != 0U || header.frame_id == 0U ||
          current_frame_id != header.frame_id ||
          header.maximum_decoded_bytes > kMaximumSliceBytes ||
          ((header.flags & kChunkReflected) != 0U &&
           binding.topology == kPlanarTopology) ||
          has_slice(std::span<const TraceEvent>(trace.data(), trace_count),
                    trace_count, header.frame_id, header.slice_id) ||
          count_slices(std::span<const TraceEvent>(trace.data(), trace_count),
                       trace_count, header.frame_id) >=
              kMaximumSlicesPerFrame) {
        if ((header.flags & kChunkReflected) != 0U &&
            binding.topology == kPlanarTopology) {
          return failure(DecodeError::OrientationMismatch, offset,
                         trace_count);
        }
        return failure(DecodeError::InvalidFrame, offset, trace_count);
      }
      std::size_t next_presentation_bytes = 0;
      if (!checked_add(presentation_bytes,
                       static_cast<std::size_t>(header.maximum_decoded_bytes),
                       next_presentation_bytes) ||
          next_presentation_bytes > kMaximumPresentationBytes) {
        return failure(DecodeError::ResourceLimit, offset + 32U,
                       trace_count);
      }
      TraceEvent event{};
      fill_chunk_event(header, offset, event);
      if (!emit(trace, trace_count, event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      presentation_bytes = next_presentation_bytes;
      ++slice_count;
      saw_slice = true;
      saw_unit = true;
    } else if (header.fourcc == kIndx) {
      if (phase != Phase::Units || saw_index || !binding.present ||
          !metadata_common_fields_valid(header) || !saw_slice ||
          payload_size < kIndexHeaderBytes ||
          payload_size > kMaximumIndexBytes) {
        return failure(DecodeError::InvalidIndex, offset, trace_count);
      }
      const std::uint32_t entry_count = read_u32(payload, 0U);
      const std::uint16_t entry_bytes = read_u16(payload, 4U);
      if (entry_count == 0U || entry_count > kMaximumIndexEntries ||
          entry_bytes != kIndexEntryBytes ||
          !all_zero(payload.subspan(6U, 2U)) ||
          read_u64(payload, 8U) != 0U) {
        return failure(DecodeError::InvalidIndex, payload_offset,
                       trace_count);
      }
      std::size_t entries_bytes = 0;
      std::size_t expected_size = 0;
      if (!checked_mul(entry_count, kIndexEntryBytes, entries_bytes) ||
          !checked_add(kIndexHeaderBytes, entries_bytes, expected_size) ||
          expected_size != payload_size ||
          static_cast<std::size_t>(entry_count) != slice_count) {
        return failure(DecodeError::InvalidIndex, payload_offset,
                       trace_count);
      }
      const std::size_t required_events =
          static_cast<std::size_t>(entry_count) + 1U;
      if (required_events > trace.size() - trace_count) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }

      bool have_previous = false;
      std::uint16_t previous_track = 0;
      std::int64_t previous_pts = 0;
      std::uint64_t previous_frame = 0;
      std::uint32_t previous_slice = 0;
      for (std::uint32_t index = 0; index < entry_count; ++index) {
        const std::size_t entry_offset =
            kIndexHeaderBytes + static_cast<std::size_t>(index) *
                                    kIndexEntryBytes;
        const std::uint16_t track = read_u16(payload, entry_offset);
        const std::uint8_t orientation = payload[entry_offset + 2U];
        const std::uint8_t entry_flags = payload[entry_offset + 3U];
        const std::uint32_t slice_id = read_u32(payload, entry_offset + 4U);
        const std::int64_t pts = read_i64(payload, entry_offset + 8U);
        const std::uint64_t frame_id = read_u64(payload, entry_offset + 16U);
        const std::uint64_t target_chunk_id =
            read_u64(payload, entry_offset + 24U);
        const std::uint64_t target_offset =
            read_u64(payload, entry_offset + 32U);
        const std::uint64_t target_decoded_bytes =
            read_u64(payload, entry_offset + 40U);
        if ((orientation != kNormalOrientation &&
             orientation != kReflectedOrientation) ||
            (entry_flags & ~kIndexRecoveryRoot) != 0U ||
            track >= kMaximumTracks || slice_id >= kMaximumSlicesPerFrame ||
            frame_id == 0U ||
            (have_previous &&
             !index_key_less(previous_track, previous_pts, previous_frame,
                             previous_slice, track, pts, frame_id, slice_id))) {
          return failure(DecodeError::InvalidIndexOrder,
                         payload_offset + entry_offset, trace_count);
        }
        const TraceEvent *target =
            find_chunk(std::span<const TraceEvent>(trace.data(), trace_count),
                       trace_count, kSlce, target_offset);
        if (target == nullptr || target->chunk_id != target_chunk_id ||
            target->frame_id != frame_id || target->pts != pts ||
            target->slice_id != slice_id || target->track != track ||
            target->decoded_bytes != target_decoded_bytes ||
            target->orientation != orientation ||
            target->recovery_root !=
                ((entry_flags & kIndexRecoveryRoot) != 0U ? 1U : 0U)) {
          return failure(DecodeError::InvalidIndex,
                         payload_offset + entry_offset, trace_count);
        }
        for (std::uint32_t prior = 0; prior < index; ++prior) {
          const std::size_t prior_offset =
              kIndexHeaderBytes + static_cast<std::size_t>(prior) *
                                      kIndexEntryBytes;
          if (read_u64(payload, prior_offset + 32U) == target_offset &&
              read_u64(payload, prior_offset + 24U) == target_chunk_id) {
            return failure(DecodeError::InvalidIndex,
                           payload_offset + entry_offset, trace_count);
          }
        }
        previous_track = track;
        previous_pts = pts;
        previous_frame = frame_id;
        previous_slice = slice_id;
        have_previous = true;
      }

      // Entry count plus unique verified targets makes the index a complete
      // reproduction of the stream's SLCE set.
      for (std::size_t trace_index = 0; trace_index < trace_count;
           ++trace_index) {
        const TraceEvent &slice = trace[trace_index];
        if (slice.kind != TraceEventKind::Chunk || slice.fourcc != kSlce) {
          continue;
        }
        std::size_t matches = 0;
        for (std::uint32_t index = 0; index < entry_count; ++index) {
          const std::size_t entry_offset =
              kIndexHeaderBytes + static_cast<std::size_t>(index) *
                                      kIndexEntryBytes;
          if (read_u64(payload, entry_offset + 32U) == slice.offset) {
            ++matches;
          }
        }
        if (matches != 1U) {
          return failure(DecodeError::InvalidIndex, payload_offset,
                         trace_count);
        }
      }

      TraceEvent chunk_event{};
      fill_chunk_event(header, offset, chunk_event);
      if (!emit(trace, trace_count, chunk_event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      for (std::uint32_t index = 0; index < entry_count; ++index) {
        const std::size_t entry_offset =
            kIndexHeaderBytes + static_cast<std::size_t>(index) *
                                    kIndexEntryBytes;
        const std::uint16_t track = read_u16(payload, entry_offset);
        const std::uint8_t orientation = payload[entry_offset + 2U];
        const std::uint8_t entry_flags = payload[entry_offset + 3U];
        const std::uint32_t slice_id = read_u32(payload, entry_offset + 4U);
        const std::int64_t pts = read_i64(payload, entry_offset + 8U);
        const std::uint64_t frame_id = read_u64(payload, entry_offset + 16U);
        const std::uint64_t target_chunk_id =
            read_u64(payload, entry_offset + 24U);
        const std::uint64_t target_offset =
            read_u64(payload, entry_offset + 32U);
        const std::uint64_t target_decoded_bytes =
            read_u64(payload, entry_offset + 40U);
        const TraceEvent *target =
            find_chunk(std::span<const TraceEvent>(trace.data(), trace_count),
                       trace_count, kSlce, target_offset);
        TraceEvent event{};
        event.kind = TraceEventKind::Index;
        event.fourcc = kIndx;
        event.offset = offset;
        event.chunk_id = header.chunk_id;
        event.frame_id = frame_id;
        event.pts = pts;
        event.slice_id = slice_id;
        event.track = track;
        event.flags = entry_flags;
        event.orientation = orientation;
        event.recovery_root = (entry_flags & kIndexRecoveryRoot) != 0U
                                  ? static_cast<std::uint8_t>(1U)
                                  : static_cast<std::uint8_t>(0U);
        event.target_offset = target_offset;
        event.target_chunk_id = target_chunk_id;
        event.target_payload_bytes = target->payload_bytes;
        event.target_decoded_bytes = target_decoded_bytes;
        if (!emit(trace, trace_count, event)) {
          return failure(DecodeError::TraceCapacity, offset, trace_count);
        }
      }
      indexed_slice_count = entry_count;
      saw_index = true;
      index_offset = offset;
      index_chunk_id = header.chunk_id;
      phase = Phase::Footer;
    } else if (header.fourcc == kFoot) {
      if (phase != Phase::Footer || saw_footer || !saw_index ||
          !metadata_common_fields_valid(header) || payload_size != kFooterBytes ||
          live || preamble_footer_offset != static_cast<std::uint64_t>(offset)) {
        return failure(DecodeError::InvalidFooter, offset, trace_count);
      }
      const std::uint64_t final_index_offset = read_u64(payload, 0U);
      const std::uint64_t final_chunk_count = read_u64(payload, 8U);
      const std::uint64_t exact_stream_length = read_u64(payload, 16U);
      const std::uint64_t final_descriptor_id = read_u64(payload, 24U);
      if (final_index_offset != static_cast<std::uint64_t>(index_offset) ||
          final_chunk_count != static_cast<std::uint64_t>(chunk_count + 1U) ||
          exact_stream_length != static_cast<std::uint64_t>(input.size()) ||
          final_descriptor_id != descriptor_chunk_id ||
          !equal_bytes(payload.subspan(32U, 32U),
                       std::span<const std::uint8_t>(
                           binding.semantic_digest)) ||
          indexed_slice_count != slice_count) {
        return failure(DecodeError::InvalidFooter, payload_offset,
                       trace_count);
      }
      TraceEvent event{};
      event.kind = TraceEventKind::Footer;
      event.fourcc = kFoot;
      event.offset = offset;
      event.chunk_id = header.chunk_id;
      event.payload_bytes = header.payload_bytes;
      event.decoded_bytes = header.maximum_decoded_bytes;
      event.target_offset = final_index_offset;
      event.target_chunk_id = final_descriptor_id;
      event.target_payload_bytes = exact_stream_length;
      event.footer_final_index_offset = final_index_offset;
      event.footer_chunk_count = final_chunk_count;
      event.footer_stream_bytes = exact_stream_length;
      event.footer_descriptor_chunk_id = final_descriptor_id;
      copy_bytes(payload, 32U, std::span<std::uint8_t>(event.semantic_digest));
      if (!emit(trace, trace_count, event)) {
        return failure(DecodeError::TraceCapacity, offset, trace_count);
      }
      saw_footer = true;
      phase = Phase::Done;
    }

    offset = payload_end;
    ++chunk_count;
  }

  if (!saw_descriptor || !saw_basis || !saw_audio || !saw_unit) {
    return failure(DecodeError::InvalidOrder, offset, trace_count);
  }
  if (live) {
    if (saw_footer || (phase != Phase::Units && phase != Phase::Footer)) {
      return failure(DecodeError::InvalidOrder, offset, trace_count);
    }
    return DecodeResult{DecodeError::LiveIncomplete, offset, trace_count,
                        false};
  }
  if (!saw_index || !saw_footer || phase != Phase::Done ||
      index_chunk_id == 0U) {
    return failure(DecodeError::InvalidOrder, offset, trace_count);
  }
  return DecodeResult{DecodeError::None, offset, trace_count, true};
}

} // namespace

const char *decode_error_name(DecodeError error) noexcept {
  switch (error) {
    case DecodeError::None:
      return "none";
    case DecodeError::Truncated:
      return "truncated";
    case DecodeError::InvalidPreamble:
      return "invalid_preamble";
    case DecodeError::UnsupportedVersion:
      return "unsupported_version";
    case DecodeError::InvalidPreambleFlags:
      return "invalid_preamble_flags";
    case DecodeError::InvalidHeader:
      return "invalid_header";
    case DecodeError::InvalidHeaderCrc:
      return "invalid_header_crc";
    case DecodeError::InvalidPayloadCrc:
      return "invalid_payload_crc";
    case DecodeError::LengthOverflow:
      return "length_overflow";
    case DecodeError::ResourceLimit:
      return "resource_limit";
    case DecodeError::InvalidOrder:
      return "invalid_order";
    case DecodeError::UnknownCriticalChunk:
      return "unknown_critical_chunk";
    case DecodeError::InvalidFlags:
      return "invalid_flags";
    case DecodeError::ReservedNonZero:
      return "reserved_nonzero";
    case DecodeError::DuplicateChunkId:
      return "duplicate_chunk_id";
    case DecodeError::InvalidDescriptor:
      return "invalid_descriptor";
    case DecodeError::DescriptorBindingMismatch:
      return "descriptor_binding_mismatch";
    case DecodeError::InvalidBasis:
      return "invalid_basis";
    case DecodeError::BasisBindingMismatch:
      return "basis_binding_mismatch";
    case DecodeError::InvalidAudioDescriptor:
      return "invalid_audio_descriptor";
    case DecodeError::OrientationMismatch:
      return "orientation_mismatch";
    case DecodeError::InvalidFrame:
      return "invalid_frame";
    case DecodeError::InvalidReference:
      return "invalid_reference";
    case DecodeError::InvalidIndex:
      return "invalid_index";
    case DecodeError::InvalidIndexOrder:
      return "invalid_index_order";
    case DecodeError::InvalidFooter:
      return "invalid_footer";
    case DecodeError::TraceCapacity:
      return "trace_capacity";
    case DecodeError::LiveIncomplete:
      return "live_incomplete";
  }
  return "unknown";
}

DecodeResult decode_lsc_container_v2(std::span<const std::uint8_t> input,
                                     std::span<TraceEvent> trace) noexcept {
  return decode_impl(input, trace);
}

} // namespace latticewake::codec::conformance
