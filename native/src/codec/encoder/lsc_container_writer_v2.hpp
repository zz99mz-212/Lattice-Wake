#pragma once

#include "codec/bitstream/lsc_container_v2.hpp"

namespace latticewake::codec::lsc::v2 {

struct WriterStorage final {
  std::span<std::uint8_t> output{};
  std::span<IndexEntry> index_entries{};
  std::span<std::uint64_t> frame_ids{};
};

struct WriterReceipt final {
  std::uint64_t published_bytes = 0;
  std::uint64_t chunk_count = 0;
  std::uint64_t peak_pending_bytes = 0;
  std::uint64_t peak_scratch_bytes = 0;
  std::uint64_t presentation_bytes_declared = 0;
  std::uint32_t index_entries = 0;
  bool committed = false;
};

class ContainerWriter final {
public:
  ContainerWriter(WriterStorage storage,
                  ExecutionControl control = {}) noexcept;

  [[nodiscard]] Result
  begin(const std::array<std::uint8_t, 32> &semantic_digest) noexcept;
  [[nodiscard]] Result write_descriptor(const Descriptor &descriptor) noexcept;
  [[nodiscard]] Result write_basis(const BasisDescriptor &basis) noexcept;
  [[nodiscard]] Result write_audio(const AudioDescriptor &audio) noexcept;
  [[nodiscard]] Result write_frame(const FrameRecord &frame) noexcept;
  [[nodiscard]] Result
  write_slice(const SliceRecord &slice,
              std::span<const std::uint8_t> payload) noexcept;
  [[nodiscard]] Result write_index() noexcept;
  [[nodiscard]] Result commit() noexcept;
  [[nodiscard]] Result finish_live() noexcept;

  [[nodiscard]] std::span<const std::uint8_t> published() const noexcept {
    return storage_.output.first(position_);
  }
  [[nodiscard]] const WriterReceipt &receipt() const noexcept {
    return receipt_;
  }

private:
  [[nodiscard]] Result
  append_chunk(const ChunkHeader &header, std::span<const std::uint8_t> payload,
               std::uint64_t *chunk_offset = nullptr) noexcept;
  [[nodiscard]] Result require_active() const noexcept;
  [[nodiscard]] Result validate_binding() const noexcept;

  WriterStorage storage_{};
  ExecutionControl control_{};
  WriterReceipt receipt_{};
  Descriptor descriptor_{};
  std::array<std::uint8_t, 32> semantic_digest_{};
  std::uint64_t position_ = 0;
  std::uint64_t next_chunk_id_ = 1;
  std::uint64_t descriptor_chunk_id_ = 0;
  std::uint64_t final_index_offset_ = 0;
  std::size_t index_count_ = 0;
  std::size_t frame_id_count_ = 0;
  FrameRecord current_frame_{};
  bool begun_ = false;
  bool descriptor_written_ = false;
  bool basis_written_ = false;
  bool audio_written_ = false;
  bool frame_written_ = false;
  bool slice_written_ = false;
  bool index_written_ = false;
  bool finished_ = false;
};

} // namespace latticewake::codec::lsc::v2
