#include "codec/decoder/lsc_container_reader_v2.hpp"

#include <algorithm>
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

bool same_index(const IndexEntry &left, const IndexEntry &right) noexcept {
  return left.track_id == right.track_id &&
         left.orientation == right.orientation &&
         left.recovery_root == right.recovery_root &&
         left.slice_id == right.slice_id && left.pts == right.pts &&
         left.frame_id == right.frame_id && left.chunk_id == right.chunk_id &&
         left.chunk_offset == right.chunk_offset &&
         left.decoded_bytes == right.decoded_bytes;
}

} // namespace

ContainerReader::ContainerReader(ReaderStorage storage,
                                 ExecutionControl control) noexcept
    : storage_(storage), control_(control) {
  if (storage_.pending.size() > kMaximumPendingBytes ||
      storage_.index_entries.size_bytes() > kMaximumResidentIndexBytes ||
      storage_.index_scratch.size_bytes() > kMaximumScratchBytes) {
    failed_ = true;
  }
}

bool ContainerReader::reserve_trace(std::size_t count) const noexcept {
  return storage_.trace_events.empty() ||
         (staged_trace_count_ <= storage_.trace_events.size() &&
          count <= storage_.trace_events.size() - staged_trace_count_);
}

void ContainerReader::emit_trace(const StructuralTraceEvent &event) noexcept {
  if (storage_.trace_events.empty())
    return;
  storage_.trace_events[staged_trace_count_++] = event;
  receipt_.staged_trace_events = staged_trace_count_;
}

void ContainerReader::commit_trace() noexcept {
  committed_trace_count_ = staged_trace_count_;
  receipt_.committed_trace_events = committed_trace_count_;
}

void ContainerReader::rollback_trace() noexcept {
  if (!storage_.trace_events.empty())
    std::fill_n(storage_.trace_events.begin(), staged_trace_count_,
                StructuralTraceEvent{});
  staged_trace_count_ = 0;
  committed_trace_count_ = 0;
  receipt_.staged_trace_events = 0;
  receipt_.committed_trace_events = 0;
  receipt_.committed = false;
}

StructuralTraceEvent
ContainerReader::base_trace(const ChunkHeader &header,
                            std::uint64_t chunk_offset) const noexcept {
  StructuralTraceEvent event{};
  event.kind = StructuralTraceKind::Chunk;
  event.orientation =
      header.type == kSlce && (header.flags & kChunkReflected) != 0
          ? static_cast<std::uint8_t>(Orientation::Reflected)
          : (header.type == kSlce
                 ? static_cast<std::uint8_t>(Orientation::Normal)
                 : 0U);
  event.recovery_root =
      header.type == kSlce && (header.flags & kChunkRecoveryRoot) != 0 ? 1U
                                                                       : 0U;
  event.open_mode = static_cast<std::uint8_t>(preamble_.mode);
  event.fourcc = header.type;
  event.offset = chunk_offset;
  event.chunk_id = header.chunk_id;
  event.payload_bytes = header.payload_bytes;
  event.decoded_bytes = header.decoded_bytes;
  event.frame_id = header.frame_id;
  event.pts = header.pts;
  event.slice_id = header.slice_id;
  event.track = header.track_id;
  event.flags = static_cast<std::uint16_t>(header.flags);
  event.preamble_footer_offset = preamble_.footer_offset;
  return event;
}

const StructuralTraceEvent *
ContainerReader::find_staged_chunk(std::uint64_t chunk_id) const noexcept {
  if (storage_.trace_events.empty())
    return nullptr;
  for (std::size_t index = 0; index < staged_trace_count_; ++index) {
    const auto &event = storage_.trace_events[index];
    if ((event.kind == StructuralTraceKind::Chunk ||
         event.kind == StructuralTraceKind::Descriptor) &&
        event.chunk_id == chunk_id)
      return &event;
  }
  return nullptr;
}

bool ContainerReader::seen(std::span<const std::uint64_t> values,
                           std::size_t count,
                           std::uint64_t value) const noexcept {
  const auto used = values.first(count);
  return std::find(used.begin(), used.end(), value) != used.end();
}

FeedResult ContainerReader::failed(Result result,
                                   std::size_t consumed) noexcept {
  if (result.error != Error::Backpressure && result.error != Error::Cancelled &&
      result.error != Error::DeadlineExceeded) {
    failed_ = true;
    rollback_trace();
  }
  return {result.error == Error::Backpressure ? FeedState::Backpressure
                                              : FeedState::Failed,
          result, consumed, receipt_.chunks_verified};
}

FeedResult ContainerReader::feed(std::span<const std::uint8_t> input,
                                 SliceSink sink, void *sink_context) noexcept {
  if (failed_)
    return {FeedState::Failed,
            {Error::CorruptHeader, "reader is failed"},
            0,
            receipt_.chunks_verified};
  if (footer_written_)
    return {FeedState::Complete, {}, 0, receipt_.chunks_verified};
  ++receipt_.cancellation_polls;
  if (auto stopped = check_control(control_); !stopped)
    return failed(stopped, 0);
  if (storage_.pending.size() < kChunkHeaderBytes)
    return failed(
        {Error::LimitExceeded, "pending caller storage is below header cap"},
        0);

  std::size_t consumed = 0;
  bool progressed = false;
  while (true) {
    if (sink_blocked_) {
      if (auto result = process_pending(sink, sink_context); !result)
        return failed(result, consumed);
      sink_blocked_ = false;
      pending_size_ = 0;
      target_size_ = kChunkHeaderBytes;
      header_read_ = false;
      progressed = true;
    }

    if (pending_size_ < target_size_ && consumed < input.size()) {
      const std::size_t copy =
          std::min(target_size_ - pending_size_, input.size() - consumed);
      std::memcpy(storage_.pending.data() + pending_size_,
                  input.data() + consumed, copy);
      pending_size_ += copy;
      consumed += copy;
      receipt_.consumed_bytes += copy;
      receipt_.peak_pending_bytes =
          std::max<std::uint64_t>(receipt_.peak_pending_bytes, pending_size_);
    }
    if (pending_size_ < target_size_)
      return {progressed ? FeedState::Progress : FeedState::NeedMore,
              {},
              consumed,
              receipt_.chunks_verified};

    if (!preamble_read_) {
      Preamble candidate{};
      if (auto result =
              decode_preamble(std::span<const std::uint8_t>(
                                  storage_.pending.data(), kPreambleBytes),
                              candidate);
          !result)
        return failed(result, consumed);
      preamble_ = candidate;
      preamble_read_ = true;
      pending_size_ = 0;
      target_size_ = kChunkHeaderBytes;
      progressed = true;
      continue;
    }

    if (!header_read_) {
      ChunkHeader candidate{};
      if (auto result = decode_chunk_header(
              std::span<const std::uint8_t>(storage_.pending.data(),
                                            kChunkHeaderBytes),
              candidate);
          !result)
        return failed(result, consumed);
      std::uint64_t total = 0;
      if (!checked_add(kChunkHeaderBytes, candidate.payload_bytes, total) ||
          total > storage_.pending.size() || total > kMaximumPendingBytes)
        return failed({Error::LimitExceeded,
                       "chunk exceeds caller pending storage or v2 cap"},
                      consumed);
      current_header_ = candidate;
      pending_chunk_offset_ = receipt_.consumed_bytes - kChunkHeaderBytes;
      header_read_ = true;
      target_size_ = static_cast<std::size_t>(total);
      if (pending_size_ < target_size_)
        continue;
    }

    if (auto result = process_pending(sink, sink_context); !result) {
      if (result.error == Error::Backpressure)
        sink_blocked_ = true;
      return failed(result, consumed);
    }
    pending_size_ = 0;
    target_size_ = kChunkHeaderBytes;
    header_read_ = false;
    progressed = true;
    if (footer_written_ && consumed != input.size())
      return failed({Error::InvalidOrder, "bytes follow committed FOOT"},
                    consumed);
    if (footer_written_)
      commit_trace();
    if (footer_written_)
      return {FeedState::Complete, {}, consumed, receipt_.chunks_verified};
    if (consumed == input.size())
      return {FeedState::Progress, {}, consumed, receipt_.chunks_verified};
  }
}

Result ContainerReader::process_pending(SliceSink sink,
                                        void *sink_context) noexcept {
  const auto payload =
      std::span<const std::uint8_t>(storage_.pending.data() + kChunkHeaderBytes,
                                    current_header_.payload_bytes);
  if (crc32c(payload) != current_header_.payload_crc32c)
    return {Error::CorruptPayload, "chunk payload CRC32C mismatch"};
  return process_chunk(current_header_, payload, pending_chunk_offset_, sink,
                       sink_context);
}

Result ContainerReader::process_chunk(const ChunkHeader &header,
                                      std::span<const std::uint8_t> payload,
                                      std::uint64_t chunk_offset,
                                      SliceSink sink,
                                      void *sink_context) noexcept {
  if (seen(storage_.seen_chunk_ids, chunk_id_count_, header.chunk_id))
    return {Error::DuplicateId, "duplicate chunk identity"};
  if (chunk_id_count_ >= storage_.seen_chunk_ids.size())
    return {Error::LimitExceeded, "chunk identity storage exhausted"};

  // Unknown non-critical chunks are skippable only after mandatory metadata.
  if (!is_known_chunk(header.type)) {
    if (!audio_written_)
      return {Error::InvalidOrder,
              "optional chunk precedes mandatory metadata"};
    if (!reserve_trace(1))
      return {Error::LimitExceeded, "structural trace storage exhausted"};
    storage_.seen_chunk_ids[chunk_id_count_++] = header.chunk_id;
    ++receipt_.chunks_verified;
    emit_trace(base_trace(header, chunk_offset));
    return {};
  }
  if ((header.flags & kChunkCritical) == 0)
    return {Error::InvalidArgument, "known v2 chunks must be critical"};
  if (header.type != kSlce &&
      (header.flags & (kChunkRecoveryRoot | kChunkReflected)) != 0)
    return {Error::InvalidArgument, "slice-only flag appears on metadata"};
  const bool metadata = header.type == kDesc || header.type == kBasi ||
                        header.type == kAudd || header.type == kIndx ||
                        header.type == kFoot;
  if (metadata &&
      (header.track_id != 0 || header.reference_count != 0 ||
       header.slice_id != 0 || header.frame_id != 0 || header.pts != 0 ||
       header.decoded_bytes != header.payload_bytes))
    return {Error::NonzeroReserved, "metadata chunk header fields are nonzero"};
  if (header.type == kFram && (header.slice_id != 0 || header.frame_id == 0 ||
                               header.decoded_bytes != header.payload_bytes))
    return {Error::InvalidArgument, "FRAM header declaration is invalid"};
  if (header.type == kSlce &&
      (header.reference_count != 0 || header.frame_id == 0))
    return {Error::InvalidArgument, "SLCE header declaration is invalid"};
  if (!reserve_trace(1))
    return {Error::LimitExceeded, "structural trace storage exhausted"};

  if (header.type == kDesc) {
    if (descriptor_written_ || receipt_.chunks_verified != 0 ||
        header.payload_bytes > kMaximumMetadataBytes)
      return {Error::InvalidOrder, "DESC must be first and unique"};
    Descriptor candidate{};
    if (auto result = decode_descriptor(payload, candidate); !result)
      return result;
    if (candidate.semantic_digest != preamble_.semantic_digest)
      return {Error::BasisMismatch, "DESC digest disagrees with preamble"};
    descriptor_ = candidate;
    descriptor_chunk_id_ = header.chunk_id;
    descriptor_written_ = true;
    auto event = base_trace(header, chunk_offset);
    event.kind = StructuralTraceKind::Descriptor;
    event.width = candidate.coded_width;
    event.height = candidate.coded_height;
    event.display_width = candidate.display_width;
    event.display_height = candidate.display_height;
    event.tile_width = candidate.tile_width;
    event.tile_height = candidate.tile_height;
    event.profile = candidate.profile;
    event.channels = candidate.channel_count;
    event.descriptor_layout_version = 1;
    event.topology = static_cast<std::uint8_t>(candidate.topology);
    event.bytes_per_sample = candidate.bytes_per_sample;
    event.seam_axis = static_cast<std::uint8_t>(candidate.seam_orientation);
    event.timebase_numerator = candidate.timebase_numerator;
    event.timebase_denominator = candidate.timebase_denominator;
    event.stream_id = candidate.stream_id;
    event.topology_magic = candidate.topology_contract_magic;
    event.topology_version = candidate.topology_contract_major;
    event.topology_minor = candidate.topology_contract_minor;
    event.derived_presentation_authority = candidate.topology_authority;
    event.topology_descriptor_hash_value = candidate.topology_descriptor_hash;
    event.basis_family = candidate.basis_family_id;
    for (std::size_t byte = 0;
         byte < sizeof(candidate.topology_descriptor_hash); ++byte)
      event.topology_descriptor_hash[byte] = static_cast<std::uint8_t>(
          candidate.topology_descriptor_hash >> (byte * 8U));
    event.semantic_digest = candidate.semantic_digest;
    emit_trace(event);
  } else if (header.type == kBasi) {
    if (!descriptor_written_ || basis_written_ || audio_written_ ||
        header.payload_bytes > kMaximumMetadataBytes)
      return {Error::InvalidOrder, "BASI order is invalid"};
    std::uint64_t family = 0;
    std::size_t count = 0;
    if (auto result =
            decode_basis(payload, storage_.basis_entries, family, count);
        !result)
      return result;
    if (family != descriptor_.basis_family_id ||
        count != descriptor_.channel_count)
      return {Error::BasisMismatch, "BASI does not bind DESC"};
    basis_count_ = count;
    basis_written_ = true;
    auto event = base_trace(header, chunk_offset);
    event.basis_family = family;
    event.channels = static_cast<std::uint16_t>(count);
    emit_trace(event);
  } else if (header.type == kAudd) {
    if (!basis_written_ || audio_written_ || frame_written_ ||
        header.payload_bytes > kMaximumMetadataBytes)
      return {Error::InvalidOrder, "AUDD order is invalid"};
    AudioDescriptor audio{};
    if (auto result = decode_audio(payload, audio); !result)
      return result;
    if (audio.topology != descriptor_.topology ||
        audio.seam_orientation != descriptor_.seam_orientation)
      return {Error::OrientationMismatch, "AUDD topology binding mismatch"};
    if (audio.spectral_basis_id != descriptor_.basis_family_id)
      return {Error::BasisMismatch, "AUDD basis binding mismatch"};
    audio_written_ = true;
    auto event = base_trace(header, chunk_offset);
    event.topology = static_cast<std::uint8_t>(audio.topology);
    event.seam_axis = static_cast<std::uint8_t>(audio.seam_orientation);
    event.basis_family = audio.spectral_basis_id;
    event.audio_layout_version = 1;
    event.audio_phase_policy = audio.phase_policy;
    event.audio_object_count = audio.object_count;
    event.audio_rendered_voice_count = audio.rendered_voice_count;
    event.audio_critical_cue_count = audio.critical_cue_count;
    event.audio_sample_rate = audio.sample_rate_hz;
    event.audio_time_bins = audio.time_bins;
    event.audio_frequency_bins = audio.frequency_bins;
    event.audio_spectral_basis = audio.spectral_basis_id;
    event.audio_spatial_basis = audio.spatial_basis_id;
    event.audio_object_layout = audio.object_layout_id;
    event.audio_seam_phase_turn = audio.seam_phase_turn_q31;
    event.audio_hidden_axis_mask = audio.hidden_axis_signature_mask;
    emit_trace(event);
  } else if (header.type == kFram) {
    if (!audio_written_ || index_written_ || footer_written_)
      return {Error::InvalidOrder, "FRAM order is invalid"};
    if (seen(storage_.seen_frame_ids, frame_id_count_, header.frame_id))
      return {Error::DuplicateId, "duplicate frame identity"};
    if (frame_id_count_ >= storage_.seen_frame_ids.size())
      return {Error::LimitExceeded, "frame identity storage exhausted"};
    FrameRecord candidate{};
    std::size_t references = 0;
    if (auto result = decode_frame(payload, header, candidate,
                                   current_references_, references);
        !result)
      return result;
    const auto prior_frames = storage_.seen_frame_ids.first(frame_id_count_);
    for (std::size_t i = 0; i < references; ++i)
      if (std::find(prior_frames.begin(), prior_frames.end(),
                    current_references_[i]) == prior_frames.end())
        return {Error::InvalidArgument, "frame reference is not present"};
    current_frame_ = candidate;
    storage_.seen_frame_ids[frame_id_count_++] = header.frame_id;
    slices_in_current_frame_ = 0;
    frame_written_ = true;
    auto event = base_trace(header, chunk_offset);
    event.frame_duration = candidate.duration;
    event.frame_type = static_cast<std::uint8_t>(candidate.frame_type);
    std::copy_n(current_references_.begin(), references,
                event.frame_references.begin());
    emit_trace(event);
  } else if (header.type == kSlce) {
    if (!frame_written_ || index_written_ || footer_written_ ||
        header.frame_id != current_frame_.frame_id ||
        header.track_id != current_frame_.track_id ||
        header.pts != current_frame_.pts ||
        slices_in_current_frame_ >= kMaximumSlicesPerFrame)
      return {Error::InvalidOrder, "SLCE does not bind current FRAM"};
    if (index_count_ >= storage_.index_entries.size())
      return {Error::LimitExceeded, "resident index storage exhausted"};
    const Orientation orientation = (header.flags & kChunkReflected) != 0
                                        ? Orientation::Reflected
                                        : Orientation::Normal;
    if (descriptor_.topology == Topology::Planar &&
        orientation != Orientation::Normal)
      return {Error::OrientationMismatch, "planar SLCE cannot be reflected"};
    const SliceRecord record{
        header.track_id,     header.frame_id,
        header.pts,          header.slice_id,
        orientation,         (header.flags & kChunkRecoveryRoot) != 0,
        header.decoded_bytes};
    const IndexEntry index{header.track_id, orientation,  record.recovery_root,
                           header.slice_id, header.pts,   header.frame_id,
                           header.chunk_id, chunk_offset, header.decoded_bytes};
    if (index_count_ != 0 &&
        !index_less(storage_.index_entries[index_count_ - 1], index))
      return {Error::IndexNotSorted, "SLCE stream order is not seek order"};
    std::uint64_t presentation = 0;
    if (!checked_add(receipt_.presentation_bytes_declared, header.decoded_bytes,
                     presentation) ||
        presentation > kMaximumPresentationWindowBytes)
      return {Error::LimitExceeded, "presentation window exceeds v2 cap"};
    const SliceView view{record, header.chunk_id, chunk_offset, payload};
    if (sink != nullptr && !sink(sink_context, view))
      return {Error::Backpressure, "slice sink applied backpressure"};
    storage_.index_entries[index_count_++] = index;
    receipt_.presentation_bytes_declared = presentation;
    ++receipt_.slices_published;
    ++slices_in_current_frame_;
    slice_written_ = true;
    emit_trace(base_trace(header, chunk_offset));
  } else if (header.type == kIndx) {
    if (!slice_written_ || index_written_ || footer_written_)
      return {Error::InvalidOrder, "INDX order is invalid"};
    if (storage_.index_scratch.size() < index_count_)
      return {Error::LimitExceeded,
              "index scratch is smaller than resident index"};
    std::uint64_t previous = 0;
    std::size_t count = 0;
    if (auto result =
            decode_index(payload, storage_.index_scratch, previous, count);
        !result)
      return result;
    if (previous != 0 || count != index_count_)
      return {Error::FooterMismatch,
              "INDX segment does not cover streamed slices"};
    if (!reserve_trace(count + 1))
      return {Error::LimitExceeded, "structural trace storage exhausted"};
    for (std::size_t i = 0; i < count; ++i)
      if (!same_index(storage_.index_entries[i], storage_.index_scratch[i]))
        return {Error::FooterMismatch, "INDX entry disagrees with SLCE"};
    final_index_offset_ = chunk_offset;
    index_written_ = true;
    receipt_.resident_index_bytes = count * sizeof(IndexEntry);
    emit_trace(base_trace(header, chunk_offset));
    for (std::size_t index = 0; index < count; ++index) {
      const auto &entry = storage_.index_scratch[index];
      StructuralTraceEvent event{};
      event.kind = StructuralTraceKind::Index;
      event.orientation = static_cast<std::uint8_t>(entry.orientation);
      event.recovery_root = entry.recovery_root ? 1U : 0U;
      event.open_mode = static_cast<std::uint8_t>(preamble_.mode);
      event.fourcc = kIndx;
      event.offset = chunk_offset;
      event.chunk_id = header.chunk_id;
      event.frame_id = entry.frame_id;
      event.pts = entry.pts;
      event.slice_id = entry.slice_id;
      event.track = entry.track_id;
      event.target_offset = entry.chunk_offset;
      event.target_chunk_id = entry.chunk_id;
      event.target_decoded_bytes = entry.decoded_bytes;
      if (const auto *target = find_staged_chunk(entry.chunk_id);
          target != nullptr) {
        event.target_payload_bytes = target->payload_bytes;
      }
      event.preamble_footer_offset = preamble_.footer_offset;
      emit_trace(event);
    }
  } else if (header.type == kFoot) {
    if (!index_written_ || footer_written_)
      return {Error::InvalidOrder, "FOOT order is invalid"};
    Footer candidate{};
    if (auto result = decode_footer(payload, candidate); !result)
      return result;
    std::uint64_t stream_bytes = 0;
    if (!checked_add(chunk_offset, kChunkHeaderBytes + payload.size(),
                     stream_bytes))
      return {Error::Overflow, "FOOT stream size overflowed"};
    if (preamble_.mode != OpenMode::Committed ||
        preamble_.footer_offset != chunk_offset ||
        candidate.final_index_offset != final_index_offset_ ||
        candidate.chunk_count != receipt_.chunks_verified + 1 ||
        candidate.stream_bytes != stream_bytes ||
        candidate.descriptor_chunk_id != descriptor_chunk_id_ ||
        candidate.semantic_digest != preamble_.semantic_digest)
      return {Error::FooterMismatch, "FOOT commit binding mismatch"};
    footer_ = candidate;
    footer_written_ = true;
    receipt_.committed = true;
    auto event = base_trace(header, chunk_offset);
    event.kind = StructuralTraceKind::Footer;
    event.semantic_digest = candidate.semantic_digest;
    event.footer_final_index_offset = candidate.final_index_offset;
    event.footer_chunk_count = candidate.chunk_count;
    event.footer_stream_bytes = candidate.stream_bytes;
    event.footer_descriptor_chunk_id = candidate.descriptor_chunk_id;
    event.target_offset = candidate.final_index_offset;
    event.target_chunk_id = candidate.descriptor_chunk_id;
    emit_trace(event);
  }

  storage_.seen_chunk_ids[chunk_id_count_++] = header.chunk_id;
  ++receipt_.chunks_verified;
  return {};
}

FeedResult ContainerReader::finish(SliceSink sink,
                                   void *sink_context) noexcept {
  if (sink_blocked_) {
    auto retried = feed({}, sink, sink_context);
    if (retried.state == FeedState::Backpressure ||
        retried.state == FeedState::Failed)
      return retried;
  }
  if (failed_)
    return {FeedState::Failed,
            {Error::CorruptHeader, "reader is failed"},
            0,
            receipt_.chunks_verified};
  if (!preamble_read_ || pending_size_ != 0 || header_read_)
    return failed({Error::Truncated, "stream ended inside a record"}, 0);
  if (preamble_.mode == OpenMode::LiveIncomplete) {
    if (!descriptor_written_ || !basis_written_ || !audio_written_)
      return failed({Error::MissingMandatoryChunk,
                     "live stream lacks mandatory metadata"},
                    0);
    return {FeedState::LiveIncomplete,
            {Error::LiveIncomplete, "live stream intentionally has no FOOT"},
            0,
            receipt_.chunks_verified};
  }
  if (!descriptor_written_ || !basis_written_ || !audio_written_ ||
      !frame_written_ || !slice_written_ || !index_written_ || !footer_written_)
    return failed({Error::MissingMandatoryChunk,
                   "committed stream lacks a mandatory chunk"},
                  0);
  return {FeedState::Complete, {}, 0, receipt_.chunks_verified};
}

Result ContainerReader::seek(const SeekKey &key, const Binding &binding,
                             IndexEntry &output) const noexcept {
  if (!descriptor_written_ || !index_written_)
    return {Error::InvalidOrder, "seek requires DESC and verified INDX"};
  if (binding.topology != descriptor_.topology)
    return {Error::TopologyMismatch, "seek topology does not bind DESC"};
  if (binding.basis_family_id != descriptor_.basis_family_id ||
      binding.topology_descriptor_hash !=
          descriptor_.topology_descriptor_hash ||
      binding.semantic_digest != descriptor_.semantic_digest)
    return {Error::BasisMismatch, "seek semantic/basis binding mismatch"};
  if (key.orientation != binding.orientation ||
      (descriptor_.topology == Topology::Planar &&
       key.orientation != Orientation::Normal))
    return {Error::OrientationMismatch, "seek orientation binding mismatch"};
  IndexEntry needle{key.track_id,
                    key.orientation,
                    false,
                    key.slice_id,
                    key.pts,
                    key.frame_id,
                    0,
                    0,
                    0};
  const auto entries = storage_.index_entries.first(index_count_);
  auto found =
      std::lower_bound(entries.begin(), entries.end(), needle, index_less);
  while (found != entries.end() && found->track_id == key.track_id &&
         found->orientation != key.orientation)
    ++found;
  if (found == entries.end() || found->track_id != key.track_id ||
      found->orientation != key.orientation)
    return {Error::SeekNotFound, "no bounded seek point for key"};
  output = *found;
  return {};
}

Result ContainerReader::recover_next(std::span<const std::uint8_t> input,
                                     std::uint64_t absolute_start_offset,
                                     std::uint64_t maximum_scan_bytes,
                                     RecoveryPoint &output) noexcept {
  if (maximum_scan_bytes > kMaximumPendingBytes)
    return {Error::LimitExceeded, "recovery scan exceeds bounded window"};
  const std::size_t scan = static_cast<std::size_t>(
      std::min<std::uint64_t>(maximum_scan_bytes, input.size()));
  for (std::size_t at = 0; at + kChunkHeaderBytes <= scan; ++at) {
    if ((at & 0xffU) == 0U) {
      ++receipt_.cancellation_polls;
      if (auto stopped = check_control(control_); !stopped)
        return stopped;
    }
    ChunkHeader header{};
    if (!decode_chunk_header(input.subspan(at, kChunkHeaderBytes), header))
      continue;
    if (header.type != kSlce || (header.flags & kChunkRecoveryRoot) == 0)
      continue;
    std::uint64_t end = 0;
    if (!checked_add(at, kChunkHeaderBytes + header.payload_bytes, end) ||
        end > input.size())
      continue;
    const auto payload = input.subspan(
        at + kChunkHeaderBytes, static_cast<std::size_t>(header.payload_bytes));
    if (crc32c(payload) != header.payload_crc32c)
      continue;
    std::uint64_t recovered_offset = 0;
    if (!checked_add(absolute_start_offset, at, recovered_offset))
      return {Error::Overflow, "recovery absolute offset overflowed"};
    RecoveryPoint candidate{recovered_offset, at, header};
    output = candidate;
    return {};
  }
  return {Error::SeekNotFound, "no verified recovery root in bounded window"};
}

} // namespace latticewake::codec::lsc::v2
