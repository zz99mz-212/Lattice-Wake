#include "codec/bitstream/lsc_container_v2.hpp"
#include "codec/mobius/mobius_topology_v1.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

namespace latticewake::codec::lsc::v2 {
namespace {

void put_u16(std::span<std::uint8_t> out, std::size_t at,
             std::uint16_t value) noexcept {
  out[at] = static_cast<std::uint8_t>(value);
  out[at + 1] = static_cast<std::uint8_t>(value >> 8U);
}
void put_u32(std::span<std::uint8_t> out, std::size_t at,
             std::uint32_t value) noexcept {
  for (unsigned shift = 0; shift < 32; shift += 8)
    out[at + shift / 8U] = static_cast<std::uint8_t>(value >> shift);
}
void put_u64(std::span<std::uint8_t> out, std::size_t at,
             std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64; shift += 8)
    out[at + shift / 8U] = static_cast<std::uint8_t>(value >> shift);
}
std::uint16_t get_u16(std::span<const std::uint8_t> in,
                      std::size_t at) noexcept {
  return static_cast<std::uint16_t>(in[at]) |
         static_cast<std::uint16_t>(static_cast<std::uint16_t>(in[at + 1])
                                    << 8U);
}
std::uint32_t get_u32(std::span<const std::uint8_t> in,
                      std::size_t at) noexcept {
  std::uint32_t value = 0;
  for (unsigned shift = 0; shift < 32; shift += 8)
    value |= static_cast<std::uint32_t>(in[at + shift / 8U]) << shift;
  return value;
}
std::uint64_t get_u64(std::span<const std::uint8_t> in,
                      std::size_t at) noexcept {
  std::uint64_t value = 0;
  for (unsigned shift = 0; shift < 64; shift += 8)
    value |= static_cast<std::uint64_t>(in[at + shift / 8U]) << shift;
  return value;
}

bool all_zero(std::span<const std::uint8_t> bytes) noexcept {
  return std::all_of(bytes.begin(), bytes.end(),
                     [](std::uint8_t value) { return value == 0; });
}

bool valid_topology(Topology value) noexcept {
  return value == Topology::Planar || value == Topology::Mobius;
}
bool valid_orientation(Orientation value) noexcept {
  return value == Orientation::Normal || value == Orientation::Reflected;
}

Result size_exact(std::span<const std::uint8_t> input,
                  std::size_t expected) noexcept {
  return input.size() == expected
             ? Result{}
             : Result{Error::Truncated, "record size mismatch"};
}

} // namespace

bool is_known_chunk(std::uint32_t type) noexcept {
  return type == kDesc || type == kBasi || type == kAudd || type == kFram ||
         type == kSlce || type == kIndx || type == kFoot;
}

std::uint32_t crc32c(std::span<const std::uint8_t> bytes) noexcept {
  std::uint32_t crc = 0xffffffffU;
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1U) ^ (0x82f63b78U & (0U - (crc & 1U)));
  }
  return ~crc;
}

Result check_control(const ExecutionControl &control) noexcept {
  if (control.cancelled != nullptr &&
      control.cancelled->load(std::memory_order_relaxed))
    return {Error::Cancelled, "operation cancelled"};
  if (control.has_deadline &&
      std::chrono::steady_clock::now() >= control.deadline)
    return {Error::DeadlineExceeded, "operation deadline exceeded"};
  return {};
}

bool index_less(const IndexEntry &left, const IndexEntry &right) noexcept {
  if (left.track_id != right.track_id)
    return left.track_id < right.track_id;
  if (left.pts != right.pts)
    return left.pts < right.pts;
  if (left.frame_id != right.frame_id)
    return left.frame_id < right.frame_id;
  return left.slice_id < right.slice_id;
}

Result encode_preamble(const Preamble &value,
                       std::span<std::uint8_t> output) noexcept {
  if (output.size() < kPreambleBytes)
    return {Error::Backpressure, "preamble output is too small"};
  if (value.first_chunk_offset != kPreambleBytes ||
      (value.mode == OpenMode::LiveIncomplete && value.footer_offset != 0) ||
      (value.mode != OpenMode::Committed &&
       value.mode != OpenMode::LiveIncomplete))
    return {Error::InvalidArgument, "invalid preamble mode or offsets"};
  auto out = output.first(kPreambleBytes);
  std::fill(out.begin(), out.end(), 0);
  std::copy(kMagic.begin(), kMagic.end(), out.begin());
  put_u16(out, 4, kMajor);
  put_u16(out, 6, kMinor);
  put_u16(out, 8, static_cast<std::uint16_t>(kPreambleBytes));
  put_u16(out, 10, static_cast<std::uint16_t>(kChunkHeaderBytes));
  put_u32(out, 12, value.mode == OpenMode::LiveIncomplete ? 1U : 0U);
  std::copy(value.semantic_digest.begin(), value.semantic_digest.end(),
            out.begin() + 16);
  put_u64(out, 48, value.first_chunk_offset);
  put_u64(out, 56, value.footer_offset);
  return {};
}

Result decode_preamble(std::span<const std::uint8_t> input,
                       Preamble &output) noexcept {
  if (input.size() != kPreambleBytes)
    return {Error::Truncated, "preamble is not 64 bytes"};
  if (!std::equal(kMagic.begin(), kMagic.end(), input.begin()))
    return {Error::CorruptHeader, "LSC family magic mismatch"};
  if (get_u16(input, 4) != kMajor || get_u16(input, 6) != kMinor ||
      get_u16(input, 8) != kPreambleBytes ||
      get_u16(input, 10) != kChunkHeaderBytes)
    return {Error::UnsupportedVersion, "unsupported v2 fixed layout"};
  const std::uint32_t flags = get_u32(input, 12);
  if ((flags & ~1U) != 0)
    return {Error::NonzeroReserved, "unknown preamble flag is nonzero"};
  Preamble candidate{};
  candidate.mode =
      (flags & 1U) != 0 ? OpenMode::LiveIncomplete : OpenMode::Committed;
  std::copy_n(input.begin() + 16, 32, candidate.semantic_digest.begin());
  candidate.first_chunk_offset = get_u64(input, 48);
  candidate.footer_offset = get_u64(input, 56);
  if (candidate.first_chunk_offset != kPreambleBytes ||
      (candidate.mode == OpenMode::LiveIncomplete &&
       candidate.footer_offset != 0) ||
      (candidate.mode == OpenMode::Committed && candidate.footer_offset == 0))
    return {Error::CorruptHeader, "preamble mode and footer offset disagree"};
  output = candidate;
  return {};
}

Result encode_chunk_header(const ChunkHeader &value,
                           std::span<std::uint8_t> output) noexcept {
  if (output.size() < kChunkHeaderBytes)
    return {Error::Backpressure, "chunk header output is too small"};
  if (value.chunk_id == 0 || value.track_id >= kMaximumTracks ||
      value.reference_count > kMaximumReferences ||
      value.slice_id >= kMaximumSlicesPerFrame ||
      value.payload_bytes > kMaximumPayloadBytes ||
      value.decoded_bytes > kMaximumDecodedSliceBytes ||
      (value.flags & ~kKnownChunkFlags) != 0)
    return {Error::LimitExceeded, "chunk header field exceeds v2 cap"};
  auto out = output.first(kChunkHeaderBytes);
  std::fill(out.begin(), out.end(), 0);
  put_u32(out, 0, value.type);
  put_u16(out, 4, static_cast<std::uint16_t>(kChunkHeaderBytes));
  put_u16(out, 6, 0);
  put_u32(out, 8, value.flags);
  put_u32(out, 12, 0);
  put_u64(out, 16, value.chunk_id);
  put_u64(out, 24, value.payload_bytes);
  put_u64(out, 32, value.decoded_bytes);
  put_u16(out, 40, value.track_id);
  put_u16(out, 42, value.reference_count);
  put_u32(out, 44, value.slice_id);
  put_u64(out, 48, value.frame_id);
  put_u64(out, 56, static_cast<std::uint64_t>(value.pts));
  put_u32(out, 64, value.payload_crc32c);
  put_u32(out, 68, crc32c(out.first(68)));
  return {};
}

Result decode_chunk_header(std::span<const std::uint8_t> input,
                           ChunkHeader &output) noexcept {
  if (input.size() != kChunkHeaderBytes)
    return {Error::Truncated, "chunk header is not 72 bytes"};
  if (get_u16(input, 4) != kChunkHeaderBytes || get_u16(input, 6) != 0)
    return {Error::UnsupportedVersion, "unsupported chunk header layout"};
  if (get_u32(input, 68) != crc32c(input.first(68)))
    return {Error::CorruptHeader, "chunk header CRC32C mismatch"};
  if (get_u32(input, 12) != 0)
    return {Error::NonzeroReserved, "chunk reserved word is nonzero"};
  ChunkHeader candidate{};
  candidate.type = get_u32(input, 0);
  candidate.flags = get_u32(input, 8);
  candidate.chunk_id = get_u64(input, 16);
  candidate.payload_bytes = get_u64(input, 24);
  candidate.decoded_bytes = get_u64(input, 32);
  candidate.track_id = get_u16(input, 40);
  candidate.reference_count = get_u16(input, 42);
  candidate.slice_id = get_u32(input, 44);
  candidate.frame_id = get_u64(input, 48);
  candidate.pts = static_cast<std::int64_t>(get_u64(input, 56));
  candidate.payload_crc32c = get_u32(input, 64);
  if ((candidate.flags & ~kKnownChunkFlags) != 0)
    return {Error::NonzeroReserved, "unknown chunk flag is nonzero"};
  if (candidate.chunk_id == 0 || candidate.track_id >= kMaximumTracks ||
      candidate.reference_count > kMaximumReferences ||
      candidate.slice_id >= kMaximumSlicesPerFrame ||
      candidate.payload_bytes > kMaximumPayloadBytes ||
      candidate.decoded_bytes > kMaximumDecodedSliceBytes)
    return {Error::LimitExceeded, "chunk header field exceeds v2 cap"};
  if (!is_known_chunk(candidate.type) &&
      (candidate.flags & kChunkCritical) != 0)
    return {Error::UnknownCriticalChunk, "unknown critical chunk"};
  output = candidate;
  return {};
}

Result encode_descriptor(const Descriptor &value,
                         std::span<std::uint8_t> output) noexcept {
  if (output.size() < kDescriptorBytes)
    return {Error::Backpressure, "descriptor output is too small"};
  if (value.profile == 0 || !valid_topology(value.topology) ||
      !valid_orientation(value.seam_orientation) || value.channel_count == 0 ||
      value.channel_count > kMaximumChannels || value.bytes_per_sample == 0 ||
      value.coded_width == 0 || value.coded_width > kMaximumWidth ||
      value.coded_height == 0 || value.coded_height > kMaximumHeight ||
      value.display_width == 0 || value.display_width > kMaximumWidth ||
      value.display_height == 0 || value.display_height > kMaximumHeight ||
      value.tile_width == 0 || value.tile_height == 0 ||
      value.timebase_numerator == 0 || value.timebase_denominator == 0 ||
      value.stream_id == 0 || value.basis_family_id == 0 ||
      value.topology_contract_magic != mobius::kContractMagicV1 ||
      value.topology_contract_major != mobius::kContractMajorV1 ||
      value.topology_contract_minor != mobius::kContractMinorV1 ||
      value.topology_authority != mobius::kDerivedPresentationAuthorityV1 ||
      value.topology_descriptor_hash == 0 ||
      (value.topology == Topology::Planar &&
       value.seam_orientation != Orientation::Normal) ||
      all_zero(value.semantic_digest))
    return {Error::InvalidArgument,
            "descriptor is incomplete or contradictory"};
  auto out = output.first(kDescriptorBytes);
  std::fill(out.begin(), out.end(), 0);
  put_u16(out, 0, 1);
  put_u16(out, 2, value.profile);
  out[4] = static_cast<std::uint8_t>(value.topology);
  out[5] = static_cast<std::uint8_t>(value.seam_orientation);
  out[6] = value.channel_count;
  out[7] = value.bytes_per_sample;
  put_u32(out, 8, value.coded_width);
  put_u32(out, 12, value.coded_height);
  put_u32(out, 16, value.display_width);
  put_u32(out, 20, value.display_height);
  put_u16(out, 24, value.tile_width);
  put_u16(out, 26, value.tile_height);
  put_u32(out, 28, value.timebase_numerator);
  put_u32(out, 32, value.timebase_denominator);
  put_u64(out, 36, value.stream_id);
  put_u64(out, 44, value.basis_family_id);
  put_u32(out, 52, value.topology_contract_magic);
  put_u16(out, 56, value.topology_contract_major);
  put_u16(out, 58, value.topology_contract_minor);
  put_u64(out, 60, value.topology_authority);
  put_u64(out, 68, value.topology_descriptor_hash);
  std::copy(value.semantic_digest.begin(), value.semantic_digest.end(),
            out.begin() + 76);
  return {};
}

Result decode_descriptor(std::span<const std::uint8_t> input,
                         Descriptor &output) noexcept {
  if (auto size = size_exact(input, kDescriptorBytes); !size)
    return size;
  if (get_u16(input, 0) != 1)
    return {Error::UnsupportedVersion, "unsupported DESC version"};
  if (get_u32(input, 108) != 0)
    return {Error::NonzeroReserved, "DESC reserved word is nonzero"};
  Descriptor candidate{};
  candidate.profile = get_u16(input, 2);
  candidate.topology = static_cast<Topology>(input[4]);
  candidate.seam_orientation = static_cast<Orientation>(input[5]);
  candidate.channel_count = input[6];
  candidate.bytes_per_sample = input[7];
  candidate.coded_width = get_u32(input, 8);
  candidate.coded_height = get_u32(input, 12);
  candidate.display_width = get_u32(input, 16);
  candidate.display_height = get_u32(input, 20);
  candidate.tile_width = get_u16(input, 24);
  candidate.tile_height = get_u16(input, 26);
  candidate.timebase_numerator = get_u32(input, 28);
  candidate.timebase_denominator = get_u32(input, 32);
  candidate.stream_id = get_u64(input, 36);
  candidate.basis_family_id = get_u64(input, 44);
  candidate.topology_contract_magic = get_u32(input, 52);
  candidate.topology_contract_major = get_u16(input, 56);
  candidate.topology_contract_minor = get_u16(input, 58);
  candidate.topology_authority = get_u64(input, 60);
  candidate.topology_descriptor_hash = get_u64(input, 68);
  std::copy_n(input.begin() + 76, 32, candidate.semantic_digest.begin());
  std::array<std::uint8_t, kDescriptorBytes> canonical{};
  if (auto result = encode_descriptor(candidate, canonical); !result)
    return result;
  output = candidate;
  return {};
}

Result encode_basis(const BasisDescriptor &value,
                    std::span<std::uint8_t> output,
                    std::size_t &written) noexcept {
  if (value.basis_family_id == 0 || value.entries.empty() ||
      value.entries.size() > kMaximumChannels)
    return {Error::InvalidArgument, "invalid BASI family or channel count"};
  const std::size_t bytes =
      kBasisHeaderBytes + value.entries.size() * kBasisEntryBytes;
  if (output.size() < bytes)
    return {Error::Backpressure, "BASI output is too small"};
  auto out = output.first(bytes);
  std::fill(out.begin(), out.end(), 0);
  put_u64(out, 0, value.basis_family_id);
  put_u16(out, 8, static_cast<std::uint16_t>(value.entries.size()));
  put_u16(out, 10, static_cast<std::uint16_t>(kBasisEntryBytes));
  for (std::size_t i = 0; i < value.entries.size(); ++i) {
    const auto &entry = value.entries[i];
    if (entry.basis_id == 0 || entry.support_unit == 0 ||
        entry.support_minimum >= entry.support_maximum ||
        entry.normalization_q30 == 0)
      return {Error::InvalidArgument, "invalid BASI entry"};
    for (std::size_t prior = 0; prior < i; ++prior)
      if (value.entries[prior].basis_id == entry.basis_id)
        return {Error::DuplicateId, "duplicate BASI identity"};
    const std::size_t at = kBasisHeaderBytes + i * kBasisEntryBytes;
    put_u64(out, at, entry.basis_id);
    out[at + 8] = entry.support_unit;
    put_u64(out, at + 12, static_cast<std::uint64_t>(entry.support_minimum));
    put_u64(out, at + 20, static_cast<std::uint64_t>(entry.support_maximum));
    put_u32(out, at + 28, entry.normalization_q30);
  }
  written = bytes;
  return {};
}

Result decode_basis(std::span<const std::uint8_t> input,
                    std::span<BasisEntry> entry_storage,
                    std::uint64_t &family_id,
                    std::size_t &entry_count) noexcept {
  if (input.size() < kBasisHeaderBytes)
    return {Error::Truncated, "BASI header is truncated"};
  const std::uint64_t family = get_u64(input, 0);
  const std::size_t count = get_u16(input, 8);
  if (family == 0 || count == 0 || count > kMaximumChannels ||
      get_u16(input, 10) != kBasisEntryBytes)
    return {Error::InvalidArgument, "invalid BASI header"};
  if (get_u32(input, 12) != 0)
    return {Error::NonzeroReserved, "BASI reserved word is nonzero"};
  if (input.size() != kBasisHeaderBytes + count * kBasisEntryBytes)
    return {Error::Truncated, "BASI payload size mismatch"};
  if (entry_storage.size() < count)
    return {Error::Backpressure, "BASI caller storage is too small"};
  std::array<BasisEntry, kMaximumChannels> candidate{};
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t at = kBasisHeaderBytes + i * kBasisEntryBytes;
    if (input[at + 9] != 0 || input[at + 10] != 0 || input[at + 11] != 0)
      return {Error::NonzeroReserved, "BASI entry reserved bytes are nonzero"};
    candidate[i] = {get_u64(input, at), input[at + 8],
                    static_cast<std::int64_t>(get_u64(input, at + 12)),
                    static_cast<std::int64_t>(get_u64(input, at + 20)),
                    get_u32(input, at + 28)};
    if (candidate[i].basis_id == 0 || candidate[i].support_unit == 0 ||
        candidate[i].support_minimum >= candidate[i].support_maximum ||
        candidate[i].normalization_q30 == 0)
      return {Error::InvalidArgument, "invalid BASI entry"};
    for (std::size_t prior = 0; prior < i; ++prior)
      if (candidate[prior].basis_id == candidate[i].basis_id)
        return {Error::DuplicateId, "duplicate BASI identity"};
  }
  std::copy_n(candidate.begin(), count, entry_storage.begin());
  family_id = family;
  entry_count = count;
  return {};
}

Result encode_audio(const AudioDescriptor &value,
                    std::span<std::uint8_t> output) noexcept {
  if (output.size() < kAudioDescriptorBytes)
    return {Error::Backpressure, "AUDD output is too small"};
  if (!valid_topology(value.topology) ||
      !valid_orientation(value.seam_orientation) || value.phase_policy == 0 ||
      value.object_count > 8 || value.rendered_voice_count > 32 ||
      value.critical_cue_count > value.object_count ||
      value.sample_rate_hz < 8'000 || value.sample_rate_hz > 384'000 ||
      value.time_bins == 0 || value.time_bins > 4'096 ||
      value.frequency_bins == 0 || value.spectral_basis_id == 0 ||
      value.spatial_basis_id == 0 || value.object_layout_id == 0 ||
      (value.hidden_axis_signature_mask & 0xf000U) != 0 ||
      (value.topology == Topology::Planar &&
       (value.seam_orientation != Orientation::Normal ||
        value.seam_phase_turn_q31 != 0)) ||
      (value.topology == Topology::Mobius &&
       value.seam_orientation != Orientation::Reflected))
    return {Error::InvalidArgument, "AUDD metadata is contradictory"};
  auto out = output.first(kAudioDescriptorBytes);
  std::fill(out.begin(), out.end(), 0);
  put_u16(out, 0, 1);
  out[2] = static_cast<std::uint8_t>(value.topology);
  out[3] = static_cast<std::uint8_t>(value.seam_orientation);
  out[4] = value.phase_policy;
  out[5] = value.object_count;
  out[6] = value.rendered_voice_count;
  out[7] = value.critical_cue_count;
  put_u32(out, 8, value.sample_rate_hz);
  put_u16(out, 12, value.time_bins);
  put_u16(out, 14, value.frequency_bins);
  put_u64(out, 16, value.spectral_basis_id);
  put_u64(out, 24, value.spatial_basis_id);
  put_u64(out, 32, value.object_layout_id);
  put_u32(out, 40, static_cast<std::uint32_t>(value.seam_phase_turn_q31));
  put_u16(out, 44, value.hidden_axis_signature_mask);
  return {};
}

Result decode_audio(std::span<const std::uint8_t> input,
                    AudioDescriptor &output) noexcept {
  if (auto size = size_exact(input, kAudioDescriptorBytes); !size)
    return size;
  if (get_u16(input, 0) != 1)
    return {Error::UnsupportedVersion, "unsupported AUDD version"};
  if (!all_zero(input.subspan(46, 18)))
    return {Error::NonzeroReserved, "AUDD reserved bytes are nonzero"};
  AudioDescriptor candidate{};
  candidate.topology = static_cast<Topology>(input[2]);
  candidate.seam_orientation = static_cast<Orientation>(input[3]);
  candidate.phase_policy = input[4];
  candidate.object_count = input[5];
  candidate.rendered_voice_count = input[6];
  candidate.critical_cue_count = input[7];
  candidate.sample_rate_hz = get_u32(input, 8);
  candidate.time_bins = get_u16(input, 12);
  candidate.frequency_bins = get_u16(input, 14);
  candidate.spectral_basis_id = get_u64(input, 16);
  candidate.spatial_basis_id = get_u64(input, 24);
  candidate.object_layout_id = get_u64(input, 32);
  candidate.seam_phase_turn_q31 = static_cast<std::int32_t>(get_u32(input, 40));
  candidate.hidden_axis_signature_mask = get_u16(input, 44);
  std::array<std::uint8_t, kAudioDescriptorBytes> canonical{};
  if (auto result = encode_audio(candidate, canonical); !result)
    return result;
  output = candidate;
  return {};
}

Result encode_frame(const FrameRecord &value,
                    std::span<std::uint8_t> output) noexcept {
  if (output.size() < kFrameRecordBytes)
    return {Error::Backpressure, "FRAM output is too small"};
  if (value.track_id >= kMaximumTracks || value.frame_id == 0 ||
      value.duration == 0 || value.references.size() > kMaximumReferences ||
      (value.frame_type != FrameType::Intra &&
       value.frame_type != FrameType::Predictive) ||
      (value.frame_type == FrameType::Intra && !value.references.empty()))
    return {Error::InvalidArgument, "invalid FRAM record"};
  auto out = output.first(kFrameRecordBytes);
  std::fill(out.begin(), out.end(), 0);
  put_u64(out, 0, value.duration);
  out[8] = static_cast<std::uint8_t>(value.frame_type);
  for (std::size_t i = 0; i < value.references.size(); ++i) {
    if (value.references[i] == 0 || value.references[i] >= value.frame_id)
      return {Error::ReferenceCycle, "references must identify prior frames"};
    for (std::size_t prior = 0; prior < i; ++prior)
      if (value.references[prior] == value.references[i])
        return {Error::DuplicateId, "duplicate frame reference"};
    put_u64(out, 16 + i * 8, value.references[i]);
  }
  return {};
}

Result decode_frame(std::span<const std::uint8_t> input,
                    const ChunkHeader &header, FrameRecord &output,
                    std::span<std::uint64_t> references,
                    std::size_t &reference_count) noexcept {
  if (auto size = size_exact(input, kFrameRecordBytes); !size)
    return size;
  if (!all_zero(input.subspan(9, 7)))
    return {Error::NonzeroReserved, "FRAM reserved bytes are nonzero"};
  if (references.size() < header.reference_count)
    return {Error::Backpressure, "FRAM reference storage is too small"};
  FrameRecord candidate{header.track_id,
                        header.frame_id,
                        header.pts,
                        get_u64(input, 0),
                        static_cast<FrameType>(input[8]),
                        {}};
  std::array<std::uint64_t, kMaximumReferences> refs{};
  for (std::size_t i = 0; i < header.reference_count; ++i)
    refs[i] = get_u64(input, 16 + i * 8);
  candidate.references =
      std::span<const std::uint64_t>(refs).first(header.reference_count);
  std::array<std::uint8_t, kFrameRecordBytes> canonical{};
  if (auto result = encode_frame(candidate, canonical); !result)
    return result;
  for (std::size_t i = header.reference_count; i < kMaximumReferences; ++i)
    if (get_u64(input, 16 + i * 8) != 0)
      return {Error::NonzeroReserved, "unused FRAM reference is nonzero"};
  std::copy_n(refs.begin(), header.reference_count, references.begin());
  candidate.references = references.first(header.reference_count);
  output = candidate;
  reference_count = header.reference_count;
  return {};
}

Result encode_index(std::span<const IndexEntry> entries,
                    std::uint64_t previous_index_offset,
                    std::span<std::uint8_t> output,
                    std::size_t &written) noexcept {
  if (entries.empty() || entries.size() > kMaximumIndexEntriesPerSegment)
    return {Error::LimitExceeded, "INDX entry count exceeds segment cap"};
  const std::size_t bytes =
      kIndexHeaderBytes + entries.size() * kIndexEntryBytes;
  if (bytes > kMaximumIndexSegmentBytes)
    return {Error::LimitExceeded, "INDX segment exceeds byte cap"};
  if (output.size() < bytes)
    return {Error::Backpressure, "INDX output is too small"};
  auto out = output.first(bytes);
  std::fill(out.begin(), out.end(), 0);
  put_u32(out, 0, static_cast<std::uint32_t>(entries.size()));
  put_u16(out, 4, static_cast<std::uint16_t>(kIndexEntryBytes));
  put_u64(out, 8, previous_index_offset);
  for (std::size_t i = 0; i < entries.size(); ++i) {
    const auto &entry = entries[i];
    if (entry.track_id >= kMaximumTracks ||
        !valid_orientation(entry.orientation) ||
        entry.slice_id >= kMaximumSlicesPerFrame || entry.frame_id == 0 ||
        entry.chunk_id == 0 || entry.chunk_offset < kPreambleBytes ||
        entry.decoded_bytes > kMaximumDecodedSliceBytes ||
        (i != 0 && !index_less(entries[i - 1], entry)))
      return {Error::IndexNotSorted,
              "INDX keys are invalid or not strictly sorted"};
    const std::size_t at = kIndexHeaderBytes + i * kIndexEntryBytes;
    put_u16(out, at, entry.track_id);
    out[at + 2] = static_cast<std::uint8_t>(entry.orientation);
    out[at + 3] = entry.recovery_root ? 1U : 0U;
    put_u32(out, at + 4, entry.slice_id);
    put_u64(out, at + 8, static_cast<std::uint64_t>(entry.pts));
    put_u64(out, at + 16, entry.frame_id);
    put_u64(out, at + 24, entry.chunk_id);
    put_u64(out, at + 32, entry.chunk_offset);
    put_u64(out, at + 40, entry.decoded_bytes);
  }
  written = bytes;
  return {};
}

Result decode_index(std::span<const std::uint8_t> input,
                    std::span<IndexEntry> output,
                    std::uint64_t &previous_index_offset,
                    std::size_t &entry_count) noexcept {
  if (input.size() < kIndexHeaderBytes)
    return {Error::Truncated, "INDX header is truncated"};
  const std::size_t count = get_u32(input, 0);
  if (count == 0 || count > kMaximumIndexEntriesPerSegment ||
      get_u16(input, 4) != kIndexEntryBytes)
    return {Error::LimitExceeded, "INDX header exceeds caps"};
  if (get_u16(input, 6) != 0)
    return {Error::NonzeroReserved, "INDX reserved word is nonzero"};
  const std::size_t bytes = kIndexHeaderBytes + count * kIndexEntryBytes;
  if (bytes > kMaximumIndexSegmentBytes || input.size() != bytes)
    return {Error::LimitExceeded, "INDX payload size is invalid"};
  if (output.size() < count)
    return {Error::Backpressure, "resident INDX storage is exhausted"};
  IndexEntry previous{};
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t at = kIndexHeaderBytes + i * kIndexEntryBytes;
    if ((input[at + 3] & ~1U) != 0)
      return {Error::NonzeroReserved, "INDX entry flag is reserved"};
    IndexEntry candidate{get_u16(input, at),
                         static_cast<Orientation>(input[at + 2]),
                         (input[at + 3] & 1U) != 0,
                         get_u32(input, at + 4),
                         static_cast<std::int64_t>(get_u64(input, at + 8)),
                         get_u64(input, at + 16),
                         get_u64(input, at + 24),
                         get_u64(input, at + 32),
                         get_u64(input, at + 40)};
    if (candidate.track_id >= kMaximumTracks ||
        !valid_orientation(candidate.orientation) ||
        candidate.slice_id >= kMaximumSlicesPerFrame ||
        candidate.frame_id == 0 || candidate.chunk_id == 0 ||
        candidate.chunk_offset < kPreambleBytes ||
        candidate.decoded_bytes > kMaximumDecodedSliceBytes ||
        (i != 0 && !index_less(previous, candidate)))
      return {Error::IndexNotSorted,
              "INDX keys are invalid or not strictly sorted"};
    previous = candidate;
  }
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t at = kIndexHeaderBytes + i * kIndexEntryBytes;
    output[i] = {get_u16(input, at),
                 static_cast<Orientation>(input[at + 2]),
                 (input[at + 3] & 1U) != 0,
                 get_u32(input, at + 4),
                 static_cast<std::int64_t>(get_u64(input, at + 8)),
                 get_u64(input, at + 16),
                 get_u64(input, at + 24),
                 get_u64(input, at + 32),
                 get_u64(input, at + 40)};
  }
  previous_index_offset = get_u64(input, 8);
  entry_count = count;
  return {};
}

Result encode_footer(const Footer &value,
                     std::span<std::uint8_t> output) noexcept {
  if (output.size() < kFooterBytes)
    return {Error::Backpressure, "FOOT output is too small"};
  if (value.final_index_offset < kPreambleBytes || value.chunk_count == 0 ||
      value.stream_bytes < kPreambleBytes || value.descriptor_chunk_id == 0 ||
      all_zero(value.semantic_digest))
    return {Error::InvalidArgument, "FOOT record is incomplete"};
  auto out = output.first(kFooterBytes);
  std::fill(out.begin(), out.end(), 0);
  put_u64(out, 0, value.final_index_offset);
  put_u64(out, 8, value.chunk_count);
  put_u64(out, 16, value.stream_bytes);
  put_u64(out, 24, value.descriptor_chunk_id);
  std::copy(value.semantic_digest.begin(), value.semantic_digest.end(),
            out.begin() + 32);
  return {};
}

Result decode_footer(std::span<const std::uint8_t> input,
                     Footer &output) noexcept {
  if (auto size = size_exact(input, kFooterBytes); !size)
    return size;
  Footer candidate{};
  candidate.final_index_offset = get_u64(input, 0);
  candidate.chunk_count = get_u64(input, 8);
  candidate.stream_bytes = get_u64(input, 16);
  candidate.descriptor_chunk_id = get_u64(input, 24);
  std::copy_n(input.begin() + 32, 32, candidate.semantic_digest.begin());
  std::array<std::uint8_t, kFooterBytes> canonical{};
  if (auto result = encode_footer(candidate, canonical); !result)
    return result;
  output = candidate;
  return {};
}

const char *error_name(Error error) noexcept {
  switch (error) {
  case Error::None:
    return "none";
  case Error::InvalidArgument:
    return "invalid_argument";
  case Error::UnsupportedVersion:
    return "unsupported_version";
  case Error::UnknownCriticalChunk:
    return "unknown_critical_chunk";
  case Error::NonzeroReserved:
    return "nonzero_reserved";
  case Error::LimitExceeded:
    return "limit_exceeded";
  case Error::Overflow:
    return "overflow";
  case Error::Truncated:
    return "truncated";
  case Error::CorruptHeader:
    return "corrupt_header";
  case Error::CorruptPayload:
    return "corrupt_payload";
  case Error::InvalidOrder:
    return "invalid_order";
  case Error::DuplicateId:
    return "duplicate_id";
  case Error::BasisMismatch:
    return "basis_mismatch";
  case Error::TopologyMismatch:
    return "topology_mismatch";
  case Error::OrientationMismatch:
    return "orientation_mismatch";
  case Error::ReferenceCycle:
    return "reference_cycle";
  case Error::MissingMandatoryChunk:
    return "missing_mandatory_chunk";
  case Error::FooterMismatch:
    return "footer_mismatch";
  case Error::IndexNotSorted:
    return "index_not_sorted";
  case Error::SeekNotFound:
    return "seek_not_found";
  case Error::Backpressure:
    return "backpressure";
  case Error::Cancelled:
    return "cancelled";
  case Error::DeadlineExceeded:
    return "deadline_exceeded";
  case Error::LiveIncomplete:
    return "live_incomplete";
  }
  return "unknown";
}

} // namespace latticewake::codec::lsc::v2
