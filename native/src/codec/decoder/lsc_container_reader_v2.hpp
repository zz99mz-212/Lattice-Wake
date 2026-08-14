#pragma once

#include "codec/bitstream/lsc_container_v2.hpp"

namespace latticewake::codec::lsc::v2 {

enum class StructuralTraceKind : std::uint8_t {
  Descriptor = 1,
  Chunk = 2,
  Index = 3,
  Footer = 4,
};

// Caller-owned, fixed-size structural evidence. Payload bytes remain opaque and
// are never copied into the trace. Events are staged after their complete unit
// validates, but ContainerReader::trace() publishes them only after the
// committed FOOT and its preamble binding validate.
struct StructuralTraceEvent final {
  StructuralTraceKind kind{};
  std::uint8_t orientation = 0;
  std::uint8_t recovery_root = 0;
  std::uint8_t open_mode = 0;
  std::uint32_t fourcc = 0;
  std::uint64_t offset = 0;
  std::uint64_t chunk_id = 0;
  std::uint64_t payload_bytes = 0;
  std::uint64_t decoded_bytes = 0;
  std::uint64_t frame_id = 0;
  std::int64_t pts = 0;
  std::uint32_t slice_id = 0;
  std::uint16_t track = 0;
  std::uint16_t flags = 0;

  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint32_t display_width = 0;
  std::uint32_t display_height = 0;
  std::uint16_t tile_width = 0;
  std::uint16_t tile_height = 0;
  std::uint16_t profile = 0;
  std::uint16_t channels = 0;
  std::uint16_t descriptor_layout_version = 0;
  std::uint8_t topology = 0;
  std::uint8_t bytes_per_sample = 0;
  std::uint8_t seam_axis = 0;
  std::uint8_t reserved0 = 0;
  std::uint32_t timebase_numerator = 0;
  std::uint32_t timebase_denominator = 0;
  std::uint64_t stream_id = 0;
  std::uint32_t topology_magic = 0;
  std::uint16_t topology_version = 0;
  std::uint16_t topology_minor = 0;
  std::uint64_t derived_presentation_authority = 0;
  std::uint64_t topology_descriptor_hash_value = 0;
  std::uint64_t basis_family = 0;
  std::array<std::uint8_t, 32> topology_descriptor_hash{};
  std::array<std::uint8_t, 32> semantic_digest{};
  std::uint64_t preamble_footer_offset = 0;

  std::uint16_t audio_layout_version = 0;
  std::uint8_t audio_phase_policy = 0;
  std::uint8_t audio_object_count = 0;
  std::uint8_t audio_rendered_voice_count = 0;
  std::uint8_t audio_critical_cue_count = 0;
  std::uint32_t audio_sample_rate = 0;
  std::uint16_t audio_time_bins = 0;
  std::uint16_t audio_frequency_bins = 0;
  std::uint64_t audio_spectral_basis = 0;
  std::uint64_t audio_spatial_basis = 0;
  std::uint64_t audio_object_layout = 0;
  std::int32_t audio_seam_phase_turn = 0;
  std::uint16_t audio_hidden_axis_mask = 0;

  std::uint64_t frame_duration = 0;
  std::uint8_t frame_type = 0;
  std::array<std::uint64_t, kMaximumReferences> frame_references{};

  std::uint64_t target_offset = 0;
  std::uint64_t target_chunk_id = 0;
  std::uint64_t target_payload_bytes = 0;
  std::uint64_t target_decoded_bytes = 0;

  std::uint64_t footer_final_index_offset = 0;
  std::uint64_t footer_chunk_count = 0;
  std::uint64_t footer_stream_bytes = 0;
  std::uint64_t footer_descriptor_chunk_id = 0;
};

struct ReaderStorage final {
  std::span<std::uint8_t> pending{};
  std::span<BasisEntry> basis_entries{};
  std::span<IndexEntry> index_entries{};
  std::span<IndexEntry> index_scratch{};
  std::span<std::uint64_t> seen_chunk_ids{};
  std::span<std::uint64_t> seen_frame_ids{};
  std::span<StructuralTraceEvent> trace_events{};
};

struct SliceView final {
  SliceRecord record{};
  std::uint64_t chunk_id = 0;
  std::uint64_t chunk_offset = 0;
  std::span<const std::uint8_t> payload{};
};

using SliceSink = bool (*)(void *context, const SliceView &slice);

enum class FeedState : std::uint8_t {
  NeedMore,
  Progress,
  Backpressure,
  Complete,
  LiveIncomplete,
  Failed,
};

struct FeedResult final {
  FeedState state = FeedState::NeedMore;
  Result result{};
  std::size_t consumed = 0;
  std::uint64_t chunks_completed = 0;
};

struct ReaderReceipt final {
  std::uint64_t consumed_bytes = 0;
  std::uint64_t chunks_verified = 0;
  std::uint64_t slices_published = 0;
  std::uint64_t peak_pending_bytes = 0;
  std::uint64_t resident_index_bytes = 0;
  std::uint64_t presentation_bytes_declared = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t staged_trace_events = 0;
  std::uint64_t committed_trace_events = 0;
  bool committed = false;
};

struct SeekKey final {
  std::uint16_t track_id = 0;
  std::int64_t pts = 0;
  std::uint64_t frame_id = 0;
  std::uint32_t slice_id = 0;
  Orientation orientation = Orientation::Normal;
};

struct RecoveryPoint final {
  std::uint64_t chunk_offset = 0;
  std::uint64_t skipped_bytes = 0;
  ChunkHeader header{};
};

class ContainerReader final {
public:
  ContainerReader(ReaderStorage storage,
                  ExecutionControl control = {}) noexcept;

  [[nodiscard]] FeedResult feed(std::span<const std::uint8_t> input,
                                SliceSink sink = nullptr,
                                void *sink_context = nullptr) noexcept;
  [[nodiscard]] FeedResult finish(SliceSink sink = nullptr,
                                  void *sink_context = nullptr) noexcept;
  [[nodiscard]] Result seek(const SeekKey &key, const Binding &binding,
                            IndexEntry &output) const noexcept;
  [[nodiscard]] Result recover_next(std::span<const std::uint8_t> input,
                                    std::uint64_t absolute_start_offset,
                                    std::uint64_t maximum_scan_bytes,
                                    RecoveryPoint &output) noexcept;

  [[nodiscard]] const Descriptor *descriptor() const noexcept {
    return descriptor_written_ ? &descriptor_ : nullptr;
  }
  [[nodiscard]] std::span<const BasisEntry> basis() const noexcept {
    return storage_.basis_entries.first(basis_count_);
  }
  [[nodiscard]] std::span<const IndexEntry> index() const noexcept {
    return storage_.index_entries.first(index_count_);
  }
  [[nodiscard]] const ReaderReceipt &receipt() const noexcept {
    return receipt_;
  }
  [[nodiscard]] std::span<const StructuralTraceEvent> trace() const noexcept {
    return storage_.trace_events.first(committed_trace_count_);
  }

private:
  [[nodiscard]] Result process_pending(SliceSink sink,
                                       void *sink_context) noexcept;
  [[nodiscard]] Result process_chunk(const ChunkHeader &header,
                                     std::span<const std::uint8_t> payload,
                                     std::uint64_t chunk_offset, SliceSink sink,
                                     void *sink_context) noexcept;
  [[nodiscard]] bool seen(std::span<const std::uint64_t> values,
                          std::size_t count,
                          std::uint64_t value) const noexcept;
  [[nodiscard]] bool reserve_trace(std::size_t count) const noexcept;
  void emit_trace(const StructuralTraceEvent &event) noexcept;
  void commit_trace() noexcept;
  void rollback_trace() noexcept;
  [[nodiscard]] StructuralTraceEvent
  base_trace(const ChunkHeader &header,
             std::uint64_t chunk_offset) const noexcept;
  [[nodiscard]] const StructuralTraceEvent *
  find_staged_chunk(std::uint64_t chunk_id) const noexcept;
  [[nodiscard]] FeedResult failed(Result result, std::size_t consumed) noexcept;

  ReaderStorage storage_{};
  ExecutionControl control_{};
  ReaderReceipt receipt_{};
  Preamble preamble_{};
  Descriptor descriptor_{};
  Footer footer_{};
  ChunkHeader current_header_{};
  FrameRecord current_frame_{};
  std::array<std::uint64_t, kMaximumReferences> current_references_{};
  std::uint64_t pending_chunk_offset_ = 0;
  std::uint64_t descriptor_chunk_id_ = 0;
  std::uint64_t final_index_offset_ = 0;
  std::size_t pending_size_ = 0;
  std::size_t target_size_ = kPreambleBytes;
  std::size_t basis_count_ = 0;
  std::size_t index_count_ = 0;
  std::size_t chunk_id_count_ = 0;
  std::size_t frame_id_count_ = 0;
  std::size_t staged_trace_count_ = 0;
  std::size_t committed_trace_count_ = 0;
  std::uint32_t slices_in_current_frame_ = 0;
  bool preamble_read_ = false;
  bool header_read_ = false;
  bool descriptor_written_ = false;
  bool basis_written_ = false;
  bool audio_written_ = false;
  bool frame_written_ = false;
  bool slice_written_ = false;
  bool index_written_ = false;
  bool footer_written_ = false;
  bool sink_blocked_ = false;
  bool failed_ = false;
};

} // namespace latticewake::codec::lsc::v2
