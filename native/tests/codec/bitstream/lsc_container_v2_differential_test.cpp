#include "codec/decoder/lsc_container_reader_v2.hpp"
#include "codec/encoder/lsc_container_writer_v2.hpp"
#include "reference/lsc_container_v2_reference_decoder.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>

namespace {
namespace prod = latticewake::codec::lsc::v2;
namespace ref = latticewake::codec::conformance;

constexpr std::size_t kBufferBytes = 4096;
constexpr std::size_t kTraceCapacity = 64;
constexpr std::uint64_t kBasisFamily = UINT64_C(0x31544344);
constexpr std::uint32_t kTopologyMagic = UINT32_C(0x31424d4c);
constexpr std::uint64_t kTopologyAuthority = UINT64_C(0x6c73632d64727631);

std::array<std::uint8_t, 32> digest() {
  std::array<std::uint8_t, 32> value{};
  for (std::size_t index = 0; index < value.size(); ++index)
    value[index] = static_cast<std::uint8_t>(0x80U + index);
  return value;
}

void put_u16(std::span<std::uint8_t> out, std::size_t at, std::uint16_t value) {
  out[at] = static_cast<std::uint8_t>(value);
  out[at + 1] = static_cast<std::uint8_t>(value >> 8U);
}

void put_u32(std::span<std::uint8_t> out, std::size_t at, std::uint32_t value) {
  for (unsigned shift = 0; shift < 32; shift += 8)
    out[at + shift / 8U] = static_cast<std::uint8_t>(value >> shift);
}

void put_u64(std::span<std::uint8_t> out, std::size_t at, std::uint64_t value) {
  for (unsigned shift = 0; shift < 64; shift += 8)
    out[at + shift / 8U] = static_cast<std::uint8_t>(value >> shift);
}

std::uint32_t independent_crc32c(std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = UINT32_C(0xffffffff);
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1U) ^ (UINT32_C(0x82f63b78) & (0U - (crc & UINT32_C(1))));
  }
  return ~crc;
}

struct LiteralFixture final {
  std::array<std::uint8_t, kBufferBytes> bytes{};
  std::array<std::size_t, 9> chunk_offsets{};
  std::size_t size = 0;
};

std::size_t append_literal_chunk(LiteralFixture &fixture, std::size_t ordinal,
                                 std::uint32_t fourcc, std::uint32_t flags,
                                 std::uint64_t decoded_bytes,
                                 std::uint16_t track,
                                 std::uint16_t reference_count,
                                 std::uint32_t slice_id, std::uint64_t frame_id,
                                 std::int64_t pts,
                                 std::span<const std::uint8_t> payload) {
  const std::size_t offset = fixture.size;
  fixture.chunk_offsets[ordinal] = offset;
  auto header = std::span<std::uint8_t>(fixture.bytes)
                    .subspan(offset, prod::kChunkHeaderBytes);
  std::fill(header.begin(), header.end(), 0);
  put_u32(header, 0, fourcc);
  put_u16(header, 4, prod::kChunkHeaderBytes);
  put_u16(header, 6, 0);
  put_u32(header, 8, flags);
  put_u64(header, 16, ordinal + 1U);
  put_u64(header, 24, payload.size());
  put_u64(header, 32, decoded_bytes);
  put_u16(header, 40, track);
  put_u16(header, 42, reference_count);
  put_u32(header, 44, slice_id);
  put_u64(header, 48, frame_id);
  put_u64(header, 56, static_cast<std::uint64_t>(pts));
  put_u32(header, 64, independent_crc32c(payload));
  put_u32(header, 68, independent_crc32c(header.first(68)));
  auto destination =
      std::span<std::uint8_t>(fixture.bytes)
          .subspan(offset + prod::kChunkHeaderBytes, payload.size());
  std::copy(payload.begin(), payload.end(), destination.begin());
  fixture.size += prod::kChunkHeaderBytes + payload.size();
  return offset;
}

LiteralFixture make_literal_fixture() {
  LiteralFixture fixture{};
  fixture.size = prod::kPreambleBytes;
  const auto semantic_digest = digest();

  std::array<std::uint8_t, prod::kDescriptorBytes> desc{};
  put_u16(desc, 0, 1);
  put_u16(desc, 2, 2);
  desc[4] = 2;
  desc[5] = 2;
  desc[6] = 1;
  desc[7] = 2;
  put_u32(desc, 8, 64);
  put_u32(desc, 12, 32);
  put_u32(desc, 16, 64);
  put_u32(desc, 20, 32);
  put_u16(desc, 24, 16);
  put_u16(desc, 26, 16);
  put_u32(desc, 28, 1);
  put_u32(desc, 32, 60);
  put_u64(desc, 36, UINT64_C(0x1011121314151617));
  put_u64(desc, 44, kBasisFamily);
  put_u32(desc, 52, kTopologyMagic);
  put_u16(desc, 56, 1);
  put_u16(desc, 58, 0);
  put_u64(desc, 60, kTopologyAuthority);
  put_u64(desc, 68, UINT64_C(0x2122232425262728));
  std::copy(semantic_digest.begin(), semantic_digest.end(), desc.begin() + 76);
  append_literal_chunk(fixture, 0, prod::kDesc, prod::kChunkCritical,
                       desc.size(), 0, 0, 0, 0, 0, desc);

  std::array<std::uint8_t, prod::kBasisHeaderBytes + prod::kBasisEntryBytes>
      basis{};
  put_u64(basis, 0, kBasisFamily);
  put_u16(basis, 8, 1);
  put_u16(basis, 10, prod::kBasisEntryBytes);
  put_u64(basis, 16, UINT64_C(0x4142434445464748));
  basis[24] = 1;
  put_u64(basis, 28, 1);
  put_u64(basis, 36, 100);
  put_u32(basis, 44, UINT32_C(1) << 30U);
  append_literal_chunk(fixture, 1, prod::kBasi, prod::kChunkCritical,
                       basis.size(), 0, 0, 0, 0, 0, basis);

  std::array<std::uint8_t, prod::kAudioDescriptorBytes> audio{};
  put_u16(audio, 0, 1);
  audio[2] = 2;
  audio[3] = 2;
  audio[4] = 2;
  audio[5] = 2;
  audio[6] = 4;
  audio[7] = 1;
  put_u32(audio, 8, 48'000);
  put_u16(audio, 12, 64);
  put_u16(audio, 14, 32);
  put_u64(audio, 16, kBasisFamily);
  put_u64(audio, 24, UINT64_C(0x5152535455565758));
  put_u64(audio, 32, UINT64_C(0x6162636465666768));
  put_u32(audio, 40, UINT32_C(0x10000000));
  put_u16(audio, 44, UINT16_C(0x003f));
  append_literal_chunk(fixture, 2, prod::kAudd, prod::kChunkCritical,
                       audio.size(), 0, 0, 0, 0, 0, audio);

  std::array<std::uint8_t, prod::kFrameRecordBytes> frame0{};
  put_u64(frame0, 0, 16);
  frame0[8] = 1;
  append_literal_chunk(fixture, 3, prod::kFram, prod::kChunkCritical,
                       frame0.size(), 0, 0, 0, 10, 100, frame0);
  const std::array<std::uint8_t, 3> slice0{0x10, 0x20, 0x30};
  const std::size_t slice0_offset = append_literal_chunk(
      fixture, 4, prod::kSlce, prod::kChunkCritical | prod::kChunkRecoveryRoot,
      128, 0, 0, 0, 10, 100, slice0);

  std::array<std::uint8_t, prod::kFrameRecordBytes> frame1{};
  put_u64(frame1, 0, 17);
  frame1[8] = 2;
  put_u64(frame1, 16, 10);
  append_literal_chunk(fixture, 5, prod::kFram, prod::kChunkCritical,
                       frame1.size(), 0, 1, 0, 11, 200, frame1);
  const std::array<std::uint8_t, 4> slice1{0x40, 0x50, 0x60, 0x70};
  const std::size_t slice1_offset = append_literal_chunk(
      fixture, 6, prod::kSlce, prod::kChunkCritical | prod::kChunkReflected,
      256, 0, 0, 1, 11, 200, slice1);

  std::array<std::uint8_t, prod::kIndexHeaderBytes + 2 * prod::kIndexEntryBytes>
      index{};
  put_u32(index, 0, 2);
  put_u16(index, 4, prod::kIndexEntryBytes);
  put_u16(index, 16, 0);
  index[18] = 1;
  index[19] = 1;
  put_u32(index, 20, 0);
  put_u64(index, 24, 100);
  put_u64(index, 32, 10);
  put_u64(index, 40, 5);
  put_u64(index, 48, slice0_offset);
  put_u64(index, 56, 128);
  const std::size_t second = prod::kIndexHeaderBytes + prod::kIndexEntryBytes;
  put_u16(index, second, 0);
  index[second + 2] = 2;
  put_u32(index, second + 4, 1);
  put_u64(index, second + 8, 200);
  put_u64(index, second + 16, 11);
  put_u64(index, second + 24, 7);
  put_u64(index, second + 32, slice1_offset);
  put_u64(index, second + 40, 256);
  const std::size_t index_offset =
      append_literal_chunk(fixture, 7, prod::kIndx, prod::kChunkCritical,
                           index.size(), 0, 0, 0, 0, 0, index);

  std::array<std::uint8_t, prod::kFooterBytes> footer{};
  const std::size_t footer_offset = fixture.size;
  const std::size_t stream_bytes =
      footer_offset + prod::kChunkHeaderBytes + prod::kFooterBytes;
  put_u64(footer, 0, index_offset);
  put_u64(footer, 8, 9);
  put_u64(footer, 16, stream_bytes);
  put_u64(footer, 24, 1);
  std::copy(semantic_digest.begin(), semantic_digest.end(),
            footer.begin() + 32);
  append_literal_chunk(fixture, 8, prod::kFoot, prod::kChunkCritical,
                       footer.size(), 0, 0, 0, 0, 0, footer);

  auto preamble =
      std::span<std::uint8_t>(fixture.bytes).first(prod::kPreambleBytes);
  std::fill(preamble.begin(), preamble.end(), 0);
  preamble[0] = 'L';
  preamble[1] = 'S';
  preamble[2] = 'C';
  preamble[3] = 0x1a;
  put_u16(preamble, 4, 2);
  put_u16(preamble, 6, 0);
  put_u16(preamble, 8, prod::kPreambleBytes);
  put_u16(preamble, 10, prod::kChunkHeaderBytes);
  std::copy(semantic_digest.begin(), semantic_digest.end(),
            preamble.begin() + 16);
  put_u64(preamble, 48, prod::kPreambleBytes);
  put_u64(preamble, 56, footer_offset);
  assert(fixture.size == stream_bytes);
  return fixture;
}

struct ProductionFixture final {
  std::array<std::uint8_t, kBufferBytes> bytes{};
  std::size_t size = 0;
};

ProductionFixture make_production_fixture() {
  ProductionFixture fixture{};
  std::array<prod::IndexEntry, 4> index{};
  std::array<std::uint64_t, 4> frames{};
  prod::ContainerWriter writer({fixture.bytes, index, frames});
  const auto semantic_digest = digest();
  assert(writer.begin(semantic_digest));
  const prod::Descriptor descriptor{2,
                                    prod::Topology::Mobius,
                                    prod::Orientation::Reflected,
                                    1,
                                    2,
                                    64,
                                    32,
                                    64,
                                    32,
                                    16,
                                    16,
                                    1,
                                    60,
                                    UINT64_C(0x1011121314151617),
                                    kBasisFamily,
                                    kTopologyMagic,
                                    1,
                                    0,
                                    kTopologyAuthority,
                                    UINT64_C(0x2122232425262728),
                                    semantic_digest};
  assert(writer.write_descriptor(descriptor));
  const std::array<prod::BasisEntry, 1> basis{
      {{UINT64_C(0x4142434445464748), 1, 1, 100, UINT32_C(1) << 30U}}};
  assert(writer.write_basis({kBasisFamily, basis}));
  assert(writer.write_audio(
      {prod::Topology::Mobius, prod::Orientation::Reflected, 2, 2, 4, 1, 48'000,
       64, 32, kBasisFamily, UINT64_C(0x5152535455565758),
       UINT64_C(0x6162636465666768), INT32_C(0x10000000), UINT16_C(0x003f)}));
  assert(writer.write_frame({0, 10, 100, 16, prod::FrameType::Intra, {}}));
  const std::array<std::uint8_t, 3> slice0{0x10, 0x20, 0x30};
  assert(writer.write_slice(
      {0, 10, 100, 0, prod::Orientation::Normal, true, 128}, slice0));
  const std::array<std::uint64_t, 1> references{10};
  assert(writer.write_frame(
      {0, 11, 200, 17, prod::FrameType::Predictive, references}));
  const std::array<std::uint8_t, 4> slice1{0x40, 0x50, 0x60, 0x70};
  assert(writer.write_slice(
      {0, 11, 200, 1, prod::Orientation::Reflected, false, 256}, slice1));
  assert(writer.write_index());
  assert(writer.commit());
  fixture.size = writer.published().size();
  return fixture;
}

struct ReaderMemory final {
  std::array<std::uint8_t, kBufferBytes> pending{};
  std::array<prod::BasisEntry, 4> basis{};
  std::array<prod::IndexEntry, 4> index{};
  std::array<prod::IndexEntry, 4> scratch{};
  std::array<std::uint64_t, 16> chunks{};
  std::array<std::uint64_t, 4> frames{};
  std::array<prod::StructuralTraceEvent, kTraceCapacity> trace{};

  prod::ReaderStorage storage(std::size_t trace_capacity = kTraceCapacity) {
    return {pending,
            basis,
            index,
            scratch,
            chunks,
            frames,
            std::span(trace).first(trace_capacity)};
  }
};

prod::FeedResult read_all(prod::ContainerReader &reader,
                          std::span<const std::uint8_t> bytes,
                          prod::SliceSink sink = nullptr,
                          void *sink_context = nullptr) {
  std::size_t consumed = 0;
  while (consumed < bytes.size()) {
    const auto result =
        reader.feed(bytes.subspan(consumed), sink, sink_context);
    consumed += result.consumed;
    if (result.state == prod::FeedState::Complete ||
        result.state == prod::FeedState::Failed ||
        result.state == prod::FeedState::Backpressure ||
        result.state == prod::FeedState::LiveIncomplete)
      return result;
  }
  return reader.finish(sink, sink_context);
}

void assert_normalized_equal(
    std::span<const prod::StructuralTraceEvent> production,
    std::span<const ref::TraceEvent> reference) {
  assert(production.size() == reference.size());
  for (std::size_t index = 0; index < production.size(); ++index) {
    const auto &left = production[index];
    const auto &right = reference[index];
    assert(static_cast<std::uint8_t>(left.kind) ==
           static_cast<std::uint8_t>(right.kind));
    if ((left.kind == prod::StructuralTraceKind::Chunk &&
         left.fourcc == prod::kSlce) ||
        left.kind == prod::StructuralTraceKind::Index) {
      assert(left.orientation == right.orientation);
      assert(left.recovery_root == right.recovery_root);
    }
    assert(left.fourcc == right.fourcc);
    assert(left.offset == right.offset);
    assert(left.chunk_id == right.chunk_id);
    assert(left.payload_bytes == right.payload_bytes);
    assert(left.decoded_bytes == right.decoded_bytes);
    assert(left.frame_id == right.frame_id);
    assert(left.pts == right.pts);
    assert(left.slice_id == right.slice_id);
    assert(left.track == right.track);
    if (left.kind == prod::StructuralTraceKind::Chunk)
      assert(left.flags == right.flags);
    if (left.kind == prod::StructuralTraceKind::Descriptor) {
      assert(left.width == right.width && left.height == right.height);
      assert(left.display_width == right.display_width &&
             left.display_height == right.display_height);
      assert(left.tile_width == right.tile_width &&
             left.tile_height == right.tile_height);
      assert(left.profile == right.profile && left.channels == right.channels);
      assert(left.descriptor_layout_version == right.descriptor_layout_version);
      assert(left.topology == right.topology &&
             left.bytes_per_sample == right.bytes_per_sample &&
             left.seam_axis == right.seam_axis);
      assert(left.timebase_numerator == right.timebase_numerator &&
             left.timebase_denominator == right.timebase_denominator);
      assert(left.stream_id == right.stream_id);
      assert(left.topology_magic == right.topology_magic);
      assert(left.topology_version == right.topology_version);
      assert(left.topology_minor == right.topology_minor);
      assert(left.derived_presentation_authority ==
             right.derived_presentation_authority);
      assert(left.topology_descriptor_hash_value ==
             right.topology_descriptor_hash_value);
      assert(left.basis_family == right.basis_family);
      assert(left.topology_descriptor_hash == right.topology_descriptor_hash);
      assert(left.semantic_digest == right.semantic_digest);
    }
    if (left.fourcc == prod::kAudd) {
      assert(left.audio_layout_version == right.audio_layout_version);
      assert(left.audio_phase_policy == right.audio_phase_policy);
      assert(left.audio_object_count == right.audio_object_count);
      assert(left.audio_rendered_voice_count ==
             right.audio_rendered_voice_count);
      assert(left.audio_critical_cue_count == right.audio_critical_cue_count);
      assert(left.audio_sample_rate == right.audio_sample_rate);
      assert(left.audio_time_bins == right.audio_time_bins);
      assert(left.audio_frequency_bins == right.audio_frequency_bins);
      assert(left.audio_spectral_basis == right.audio_spectral_basis);
      assert(left.audio_spatial_basis == right.audio_spatial_basis);
      assert(left.audio_object_layout == right.audio_object_layout);
      assert(left.audio_seam_phase_turn == right.audio_seam_phase_turn);
      assert(left.audio_hidden_axis_mask == right.audio_hidden_axis_mask);
    }
    if (left.fourcc == prod::kFram) {
      assert(left.frame_duration == right.frame_duration);
      assert(left.frame_type == right.frame_type);
      assert(left.frame_references == right.frame_references);
    }
    if (left.kind == prod::StructuralTraceKind::Index) {
      assert(left.target_offset == right.target_offset);
      assert(left.target_chunk_id == right.target_chunk_id);
      assert(left.target_payload_bytes == right.target_payload_bytes);
      assert(left.target_decoded_bytes == right.target_decoded_bytes);
    }
    if (left.kind == prod::StructuralTraceKind::Footer)
      assert(left.semantic_digest == right.semantic_digest);
  }
}

void prove_one_direction(std::span<const std::uint8_t> bytes) {
  std::array<ref::TraceEvent, kTraceCapacity> reference_trace{};
  const auto reference = ref::decode_lsc_container_v2(bytes, reference_trace);
  if (reference.error != ref::DecodeError::None)
    std::cerr << "reference decode failed: "
              << ref::decode_error_name(reference.error) << '\n';
  assert(reference.error == ref::DecodeError::None);
  assert(reference.committed);
  ReaderMemory memory{};
  prod::ContainerReader reader(memory.storage());
  const auto result = read_all(reader, bytes);
  assert(result.state == prod::FeedState::Complete);
  assert(reader.receipt().committed);
  assert(reader.trace().size() == reference.trace_events);
  assert(reader.trace().front().open_mode ==
         static_cast<std::uint8_t>(prod::OpenMode::Committed));
  assert(reader.trace().front().preamble_footer_offset != 0);
  assert_normalized_equal(
      reader.trace(), std::span(reference_trace).first(reference.trace_events));
}

void bidirectional_differential() {
  const auto production = make_production_fixture();
  prove_one_direction(std::span(production.bytes).first(production.size));
  const auto independent = make_literal_fixture();
  prove_one_direction(std::span(independent.bytes).first(independent.size));
  assert(production.size == independent.size);
  assert(std::equal(production.bytes.begin(),
                    production.bytes.begin() + production.size,
                    independent.bytes.begin()));
}

void refresh_chunk_checksums(LiteralFixture &fixture, std::size_t ordinal) {
  const std::size_t offset = fixture.chunk_offsets[ordinal];
  auto header = std::span<std::uint8_t>(fixture.bytes)
                    .subspan(offset, prod::kChunkHeaderBytes);
  std::uint64_t payload_size = 0;
  for (unsigned shift = 0; shift < 64; shift += 8)
    payload_size |= static_cast<std::uint64_t>(header[24 + shift / 8U])
                    << shift;
  const auto payload = std::span<const std::uint8_t>(fixture.bytes)
                           .subspan(offset + prod::kChunkHeaderBytes,
                                    static_cast<std::size_t>(payload_size));
  put_u32(header, 64, independent_crc32c(payload));
  put_u32(header, 68, independent_crc32c(header.first(68)));
}

void assert_both_reject(const LiteralFixture &fixture) {
  const auto bytes =
      std::span<const std::uint8_t>(fixture.bytes).first(fixture.size);
  std::array<ref::TraceEvent, kTraceCapacity> reference_trace{};
  const auto reference = ref::decode_lsc_container_v2(bytes, reference_trace);
  assert(reference.error != ref::DecodeError::None && !reference.committed);
  ReaderMemory memory{};
  prod::ContainerReader reader(memory.storage());
  const auto production = read_all(reader, bytes);
  assert(production.state == prod::FeedState::Failed);
  assert(reader.trace().empty());
  assert(reader.receipt().staged_trace_events == 0);
}

void hostile_old_map_metadata_type_reference_index_footer() {
  auto old_map = make_literal_fixture();
  put_u32(old_map.bytes,
          old_map.chunk_offsets[0] + prod::kChunkHeaderBytes + 52,
          UINT32_C(0x31424f4d));
  refresh_chunk_checksums(old_map, 0);
  assert_both_reject(old_map);

  auto metadata = make_literal_fixture();
  put_u16(metadata.bytes, metadata.chunk_offsets[1] + 40, 1);
  refresh_chunk_checksums(metadata, 1);
  assert_both_reject(metadata);

  auto bad_type = make_literal_fixture();
  bad_type.bytes[bad_type.chunk_offsets[3] + prod::kChunkHeaderBytes + 8] = 9;
  refresh_chunk_checksums(bad_type, 3);
  assert_both_reject(bad_type);

  auto bad_reference = make_literal_fixture();
  put_u64(bad_reference.bytes,
          bad_reference.chunk_offsets[5] + prod::kChunkHeaderBytes + 16, 11);
  refresh_chunk_checksums(bad_reference, 5);
  assert_both_reject(bad_reference);

  auto bad_index = make_literal_fixture();
  put_u64(bad_index.bytes,
          bad_index.chunk_offsets[7] + prod::kChunkHeaderBytes +
              prod::kIndexHeaderBytes + 32,
          bad_index.chunk_offsets[4] + 1U);
  refresh_chunk_checksums(bad_index, 7);
  assert_both_reject(bad_index);

  auto bad_footer = make_literal_fixture();
  put_u64(bad_footer.bytes,
          bad_footer.chunk_offsets[8] + prod::kChunkHeaderBytes + 16,
          bad_footer.size + 1U);
  refresh_chunk_checksums(bad_footer, 8);
  assert_both_reject(bad_footer);
}

struct BlockingSink final {
  bool accept = false;
};

bool blocking_sink(void *context, const prod::SliceView &) {
  return static_cast<BlockingSink *>(context)->accept;
}

void live_capacity_cancel_and_backpressure_rollback() {
  auto live = make_literal_fixture();
  live.size = live.chunk_offsets[7];
  put_u32(live.bytes, 12, 1);
  put_u64(live.bytes, 56, 0);
  const auto live_bytes =
      std::span<const std::uint8_t>(live.bytes).first(live.size);
  std::array<ref::TraceEvent, kTraceCapacity> reference_trace{};
  const auto reference =
      ref::decode_lsc_container_v2(live_bytes, reference_trace);
  assert(reference.error == ref::DecodeError::LiveIncomplete);
  assert(!reference.committed);
  ReaderMemory live_memory{};
  prod::ContainerReader live_reader(live_memory.storage());
  assert(read_all(live_reader, live_bytes).state ==
         prod::FeedState::LiveIncomplete);
  assert(live_reader.trace().empty());

  const auto fixture = make_literal_fixture();
  const auto bytes =
      std::span<const std::uint8_t>(fixture.bytes).first(fixture.size);
  ReaderMemory capacity_memory{};
  prod::ContainerReader capacity_reader(capacity_memory.storage(1));
  assert(read_all(capacity_reader, bytes).result.error ==
         prod::Error::LimitExceeded);
  assert(capacity_reader.trace().empty());
  std::array<ref::TraceEvent, 1> tiny_reference{};
  assert(ref::decode_lsc_container_v2(bytes, tiny_reference).error ==
         ref::DecodeError::TraceCapacity);

  ReaderMemory retry_memory{};
  std::atomic_bool cancelled{true};
  prod::ContainerReader retry_reader(retry_memory.storage(),
                                     {&cancelled, false, {}});
  assert(retry_reader.feed(bytes).result.error == prod::Error::Cancelled);
  assert(retry_reader.trace().empty());
  assert(retry_reader.receipt().staged_trace_events == 0);
  cancelled.store(false);
  BlockingSink sink{};
  const auto blocked = retry_reader.feed(bytes, blocking_sink, &sink);
  assert(blocked.state == prod::FeedState::Backpressure);
  assert(retry_reader.trace().empty());
  const auto staged = retry_reader.receipt().staged_trace_events;
  assert(staged == 4);
  sink.accept = true;
  assert(retry_reader.feed({}, blocking_sink, &sink).state ==
         prod::FeedState::Progress);
  assert(retry_reader.receipt().staged_trace_events == staged + 1U);
  const auto remaining = bytes.subspan(blocked.consumed);
  assert(read_all(retry_reader, remaining, blocking_sink, &sink).state ==
         prod::FeedState::Complete);
  assert(retry_reader.trace().size() == 11);
}

} // namespace

int main() {
  bidirectional_differential();
  hostile_old_map_metadata_type_reference_index_footer();
  live_capacity_cancel_and_backpressure_rollback();
  std::cout << "lsc_container_v2_differential_test: ok\n";
  return 0;
}
