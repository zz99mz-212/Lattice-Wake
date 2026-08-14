#include "codec/encoder/lsc_container_writer_v2.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace latticewake::codec::lsc::v2 {
namespace {

bool checked_add(std::uint64_t left, std::uint64_t right,
                 std::uint64_t &output) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left)
    return false;
  output = left + right;
  return true;
}

bool zero_digest(const std::array<std::uint8_t, 32> &digest) noexcept {
  return std::all_of(digest.begin(), digest.end(),
                     [](std::uint8_t value) { return value == 0; });
}

} // namespace

ContainerWriter::ContainerWriter(WriterStorage storage,
                                 ExecutionControl control) noexcept
    : storage_(storage), control_(control) {}

Result ContainerWriter::begin(
    const std::array<std::uint8_t, 32> &semantic_digest) noexcept {
  if (begun_)
    return {Error::InvalidOrder, "writer was already begun"};
  if (zero_digest(semantic_digest))
    return {Error::InvalidArgument, "semantic digest must be caller supplied"};
  if (storage_.output.size() < kPreambleBytes)
    return {Error::Backpressure, "writer output cannot hold preamble"};
  if (storage_.index_entries.size_bytes() > kMaximumResidentIndexBytes ||
      storage_.index_entries.size() > kMaximumIndexEntriesPerSegment)
    return {Error::LimitExceeded, "writer index storage exceeds v2 gate"};
  if (auto stopped = check_control(control_); !stopped)
    return stopped;
  Preamble preamble{OpenMode::LiveIncomplete, semantic_digest, kPreambleBytes,
                    0};
  if (auto result = encode_preamble(preamble, storage_.output); !result)
    return result;
  semantic_digest_ = semantic_digest;
  position_ = kPreambleBytes;
  receipt_.published_bytes = position_;
  begun_ = true;
  return {};
}

Result ContainerWriter::require_active() const noexcept {
  if (!begun_ || finished_)
    return {Error::InvalidOrder, "writer is not active"};
  return check_control(control_);
}

Result ContainerWriter::append_chunk(const ChunkHeader &requested,
                                     std::span<const std::uint8_t> payload,
                                     std::uint64_t *chunk_offset) noexcept {
  if (auto active = require_active(); !active)
    return active;
  if (payload.size() != requested.payload_bytes)
    return {Error::InvalidArgument, "payload length disagrees with header"};
  std::uint64_t required = 0;
  if (!checked_add(kChunkHeaderBytes, payload.size(), required) ||
      !checked_add(position_, required, required))
    return {Error::Overflow, "chunk position arithmetic overflowed"};
  if (required > storage_.output.size())
    return {Error::Backpressure, "writer output is full"};

  ChunkHeader header = requested;
  header.chunk_id = next_chunk_id_;
  header.payload_crc32c = crc32c(payload);
  std::array<std::uint8_t, kChunkHeaderBytes> encoded_header{};
  if (auto result = encode_chunk_header(header, encoded_header); !result)
    return result;

  const std::uint64_t start = position_;
  std::memcpy(storage_.output.data() + position_, encoded_header.data(),
              encoded_header.size());
  if (!payload.empty()) {
    auto *destination = storage_.output.data() + position_ + kChunkHeaderBytes;
    if (payload.data() != destination)
      std::memmove(destination, payload.data(), payload.size());
  }
  position_ = required;
  ++next_chunk_id_;
  ++receipt_.chunk_count;
  receipt_.published_bytes = position_;
  receipt_.peak_pending_bytes =
      std::max<std::uint64_t>(receipt_.peak_pending_bytes, required - start);
  receipt_.peak_scratch_bytes = std::max<std::uint64_t>(
      receipt_.peak_scratch_bytes, encoded_header.size());
  if (chunk_offset != nullptr)
    *chunk_offset = start;
  return {};
}

Result
ContainerWriter::write_descriptor(const Descriptor &descriptor) noexcept {
  if (auto active = require_active(); !active)
    return active;
  if (descriptor_written_ || receipt_.chunk_count != 0)
    return {Error::InvalidOrder, "DESC must be the first and only descriptor"};
  if (descriptor.semantic_digest != semantic_digest_)
    return {Error::BasisMismatch, "DESC digest disagrees with preamble"};
  std::array<std::uint8_t, kDescriptorBytes> payload{};
  if (auto result = encode_descriptor(descriptor, payload); !result)
    return result;
  ChunkHeader header{kDesc, kChunkCritical, 0, payload.size(), payload.size()};
  const std::uint64_t id = next_chunk_id_;
  if (auto result = append_chunk(header, payload); !result)
    return result;
  descriptor_ = descriptor;
  descriptor_chunk_id_ = id;
  descriptor_written_ = true;
  return {};
}

Result ContainerWriter::write_basis(const BasisDescriptor &basis) noexcept {
  if (!descriptor_written_ || basis_written_ || audio_written_ ||
      frame_written_)
    return {Error::InvalidOrder, "BASI must follow DESC exactly once"};
  if (basis.basis_family_id != descriptor_.basis_family_id ||
      basis.entries.size() != descriptor_.channel_count)
    return {Error::BasisMismatch, "BASI does not bind DESC"};
  std::array<std::uint8_t,
             kBasisHeaderBytes + kMaximumChannels * kBasisEntryBytes>
      payload{};
  std::size_t written = 0;
  if (auto result = encode_basis(basis, payload, written); !result)
    return result;
  ChunkHeader header{kBasi, kChunkCritical, 0, written, written};
  if (auto result = append_chunk(header, std::span(payload).first(written));
      !result)
    return result;
  basis_written_ = true;
  receipt_.peak_scratch_bytes =
      std::max<std::uint64_t>(receipt_.peak_scratch_bytes, payload.size());
  return {};
}

Result ContainerWriter::write_audio(const AudioDescriptor &audio) noexcept {
  if (!basis_written_ || audio_written_ || frame_written_)
    return {Error::InvalidOrder, "AUDD must follow BASI exactly once"};
  if (audio.topology != descriptor_.topology ||
      audio.seam_orientation != descriptor_.seam_orientation ||
      audio.spectral_basis_id != descriptor_.basis_family_id)
    return {Error::BasisMismatch, "AUDD does not bind DESC topology and basis"};
  std::array<std::uint8_t, kAudioDescriptorBytes> payload{};
  if (auto result = encode_audio(audio, payload); !result)
    return result;
  ChunkHeader header{kAudd, kChunkCritical, 0, payload.size(), payload.size()};
  if (auto result = append_chunk(header, payload); !result)
    return result;
  audio_written_ = true;
  return {};
}

Result ContainerWriter::write_frame(const FrameRecord &frame) noexcept {
  if (!audio_written_ || index_written_)
    return {Error::InvalidOrder, "FRAM is outside the media sequence"};
  if (frame_id_count_ >= storage_.frame_ids.size())
    return {Error::Backpressure, "caller frame identity storage is full"};
  const auto prior_frames = storage_.frame_ids.first(frame_id_count_);
  if (std::find(prior_frames.begin(), prior_frames.end(), frame.frame_id) !=
      prior_frames.end())
    return {Error::DuplicateId, "duplicate frame identity"};
  for (const std::uint64_t reference : frame.references)
    if (std::find(prior_frames.begin(), prior_frames.end(), reference) ==
        prior_frames.end())
      return {Error::InvalidArgument, "frame reference is not present"};
  std::array<std::uint8_t, kFrameRecordBytes> payload{};
  if (auto result = encode_frame(frame, payload); !result)
    return result;
  ChunkHeader header{kFram,
                     kChunkCritical,
                     0,
                     payload.size(),
                     payload.size(),
                     frame.track_id,
                     static_cast<std::uint16_t>(frame.references.size()),
                     0,
                     frame.frame_id,
                     frame.pts};
  if (auto result = append_chunk(header, payload); !result)
    return result;
  storage_.frame_ids[frame_id_count_++] = frame.frame_id;
  current_frame_ = frame;
  current_frame_.references = {};
  frame_written_ = true;
  return {};
}

Result
ContainerWriter::write_slice(const SliceRecord &slice,
                             std::span<const std::uint8_t> payload) noexcept {
  if (!frame_written_ || index_written_)
    return {Error::InvalidOrder, "SLCE requires a preceding FRAM"};
  if (slice.track_id >= kMaximumTracks || slice.frame_id == 0 ||
      slice.track_id != current_frame_.track_id ||
      slice.frame_id != current_frame_.frame_id ||
      slice.pts != current_frame_.pts ||
      slice.slice_id >= kMaximumSlicesPerFrame ||
      payload.size() > kMaximumPayloadBytes ||
      slice.decoded_bytes > kMaximumDecodedSliceBytes ||
      (descriptor_.topology == Topology::Planar &&
       slice.orientation != Orientation::Normal) ||
      (slice.orientation != Orientation::Normal &&
       slice.orientation != Orientation::Reflected))
    return {Error::LimitExceeded, "SLCE declaration exceeds v2 cap"};
  if (index_count_ >= storage_.index_entries.size() ||
      index_count_ >= kMaximumIndexEntriesPerSegment)
    return {Error::Backpressure, "caller index storage is full"};
  IndexEntry candidate{slice.track_id, slice.orientation, slice.recovery_root,
                       slice.slice_id, slice.pts,         slice.frame_id,
                       next_chunk_id_, position_,         slice.decoded_bytes};
  if (index_count_ != 0 &&
      !index_less(storage_.index_entries[index_count_ - 1], candidate))
    return {Error::IndexNotSorted, "SLCE keys must be written in seek order"};
  std::uint64_t presentation = 0;
  if (!checked_add(receipt_.presentation_bytes_declared, slice.decoded_bytes,
                   presentation) ||
      presentation > kMaximumPresentationWindowBytes)
    return {Error::LimitExceeded,
            "presentation window declaration exceeds cap"};
  ChunkHeader header{
      kSlce,
      kChunkCritical | (slice.recovery_root ? kChunkRecoveryRoot : 0U) |
          (slice.orientation == Orientation::Reflected ? kChunkReflected : 0U),
      0,
      payload.size(),
      slice.decoded_bytes,
      slice.track_id,
      0,
      slice.slice_id,
      slice.frame_id,
      slice.pts};
  if (auto result = append_chunk(header, payload); !result)
    return result;
  storage_.index_entries[index_count_++] = candidate;
  slice_written_ = true;
  receipt_.index_entries = static_cast<std::uint32_t>(index_count_);
  receipt_.presentation_bytes_declared = presentation;
  return {};
}

Result ContainerWriter::write_index() noexcept {
  if (!slice_written_ || index_written_ || index_count_ == 0)
    return {Error::InvalidOrder, "INDX requires slices and is written once"};
  const std::size_t bytes = kIndexHeaderBytes + index_count_ * kIndexEntryBytes;
  std::uint64_t end = 0;
  if (!checked_add(position_, kChunkHeaderBytes + bytes, end))
    return {Error::Overflow, "INDX position arithmetic overflowed"};
  if (end > storage_.output.size())
    return {Error::Backpressure, "writer output cannot hold INDX"};
  auto payload = storage_.output.subspan(position_ + kChunkHeaderBytes, bytes);
  std::size_t written = 0;
  if (auto result = encode_index(storage_.index_entries.first(index_count_), 0,
                                 payload, written);
      !result)
    return result;
  const std::uint64_t offset = position_;
  ChunkHeader header{kIndx, kChunkCritical, 0, written, written};
  // append_chunk permits payload to alias the unpublished destination.
  if (auto result = append_chunk(header, payload.first(written)); !result)
    return result;
  final_index_offset_ = offset;
  index_written_ = true;
  return {};
}

Result ContainerWriter::validate_binding() const noexcept {
  if (!descriptor_written_ || !basis_written_ || !audio_written_ ||
      !frame_written_ || !slice_written_ || !index_written_)
    return {Error::MissingMandatoryChunk, "committed stream is incomplete"};
  return {};
}

Result ContainerWriter::commit() noexcept {
  if (auto binding = validate_binding(); !binding)
    return binding;
  if (auto active = require_active(); !active)
    return active;
  std::array<std::uint8_t, kFooterBytes> payload{};
  const std::uint64_t footer_offset = position_;
  std::uint64_t final_stream_bytes = 0;
  if (!checked_add(position_, kChunkHeaderBytes + kFooterBytes,
                   final_stream_bytes))
    return {Error::Overflow, "FOOT position arithmetic overflowed"};
  Footer footer{final_index_offset_, receipt_.chunk_count + 1,
                final_stream_bytes, descriptor_chunk_id_, semantic_digest_};
  if (auto result = encode_footer(footer, payload); !result)
    return result;
  ChunkHeader header{kFoot, kChunkCritical, 0, payload.size(), payload.size()};
  if (auto result = append_chunk(header, payload); !result)
    return result;

  std::array<std::uint8_t, kPreambleBytes> committed{};
  if (auto result =
          encode_preamble(Preamble{OpenMode::Committed, semantic_digest_,
                                   kPreambleBytes, footer_offset},
                          committed);
      !result)
    return result;
  // Publication point: FOOT is complete before the live bit/footer pointer are
  // replaced. Callers publish only receipt.published_bytes after this returns.
  std::memcpy(storage_.output.data(), committed.data(), committed.size());
  finished_ = true;
  receipt_.committed = true;
  return {};
}

Result ContainerWriter::finish_live() noexcept {
  if (auto active = require_active(); !active)
    return active;
  if (!descriptor_written_ || !basis_written_ || !audio_written_)
    return {Error::MissingMandatoryChunk, "live stream lacks metadata roots"};
  finished_ = true;
  receipt_.committed = false;
  return {Error::LiveIncomplete,
          "live stream intentionally has no committed footer"};
}

} // namespace latticewake::codec::lsc::v2
