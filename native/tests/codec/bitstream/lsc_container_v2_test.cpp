#include "codec/bitstream/lsc_container_v2.hpp"
#include "codec/decoder/lsc_container_reader_v2.hpp"
#include "codec/encoder/lsc_container_writer_v2.hpp"
#include "codec/mobius/mobius_topology_v1.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <span>
#include <vector>

namespace {
using namespace latticewake::codec::lsc::v2;
namespace mobius = latticewake::codec::mobius;

struct Fixture final {
  std::vector<std::uint8_t> bytes;
  Descriptor descriptor{};
  std::array<BasisEntry, kMaximumChannels> basis{};
};

std::array<std::uint8_t, 32> digest() {
  std::array<std::uint8_t, 32> value{};
  for (std::size_t i = 0; i < value.size(); ++i)
    value[i] = static_cast<std::uint8_t>(i + 1U);
  return value;
}

Fixture make_stream(bool live = false) {
  Fixture fixture{};
  fixture.bytes.resize(2U * 1024U * 1024U);
  std::array<IndexEntry, 8> index{};
  std::array<std::uint64_t, 8> frame_ids{};
  ContainerWriter writer({fixture.bytes, index, frame_ids});
  const auto semantic_digest = digest();
  assert(writer.begin(semantic_digest));

  fixture.descriptor = {
      1,
      Topology::Mobius,
      Orientation::Reflected,
      kMaximumChannels,
      2,
      kMaximumWidth,
      kMaximumHeight,
      kMaximumWidth,
      kMaximumHeight,
      256,
      180,
      1,
      60,
      UINT64_C(0x1020304050607080),
      UINT64_C(0x8877665544332211),
      mobius::kContractMagicV1,
      mobius::kContractMajorV1,
      mobius::kContractMinorV1,
      mobius::kDerivedPresentationAuthorityV1,
      UINT64_C(0x123456789abcdef0),
      semantic_digest,
  };
  assert(writer.write_descriptor(fixture.descriptor));

  for (std::size_t i = 0; i < fixture.basis.size(); ++i) {
    fixture.basis[i] = {
        UINT64_C(0x1000) + i, 1, static_cast<std::int64_t>(i * 100 + 1),
        static_cast<std::int64_t>(i * 100 + 100), UINT32_C(1) << 30U};
  }
  assert(
      writer.write_basis({fixture.descriptor.basis_family_id, fixture.basis}));

  AudioDescriptor audio{Topology::Mobius,
                        Orientation::Reflected,
                        2,
                        8,
                        32,
                        3,
                        192'000,
                        1'024,
                        512,
                        fixture.descriptor.basis_family_id,
                        UINT64_C(0x5350415449414c),
                        UINT64_C(0x4f424a45435453),
                        0,
                        UINT16_C(0x0ff0)};
  assert(writer.write_audio(audio));
  assert(writer.write_frame({0, 7, 1'000, 16, FrameType::Intra, {}}));
  const std::array<std::uint8_t, 3> first{0x10, 0x20, 0x30};
  const std::array<std::uint8_t, 4> second{0x40, 0x50, 0x60, 0x70};
  assert(writer.write_slice({0, 7, 1'000, 0, Orientation::Normal, true, 1'024},
                            first));
  assert(writer.write_slice(
      {0, 7, 1'000, 1, Orientation::Reflected, false, 2'048}, second));
  if (live) {
    const Result result = writer.finish_live();
    assert(result.error == Error::LiveIncomplete);
  } else {
    assert(writer.write_index());
    assert(writer.commit());
  }
  fixture.bytes.resize(writer.published().size());
  assert(writer.receipt().peak_scratch_bytes < kMaximumScratchBytes);
  return fixture;
}

struct SinkState final {
  bool accept = true;
  std::uint32_t calls = 0;
  std::uint32_t accepted = 0;
  std::vector<std::uint8_t> payloads;
};

bool sink(void *context, const SliceView &slice) {
  auto &state = *static_cast<SinkState *>(context);
  ++state.calls;
  if (!state.accept)
    return false;
  ++state.accepted;
  state.payloads.insert(state.payloads.end(), slice.payload.begin(),
                        slice.payload.end());
  return true;
}

struct ReaderFixture final {
  std::vector<std::uint8_t> pending =
      std::vector<std::uint8_t>(17U * 1024U * 1024U);
  std::array<BasisEntry, kMaximumChannels> basis{};
  std::array<IndexEntry, 16> index{};
  std::array<IndexEntry, 16> scratch{};
  std::array<std::uint64_t, 32> chunks{};
  std::array<std::uint64_t, 16> frames{};

  ReaderStorage storage() {
    return {pending, basis, index, scratch, chunks, frames};
  }
};

void put_u32(std::span<std::uint8_t> bytes, std::size_t at,
             std::uint32_t value) {
  for (unsigned shift = 0; shift < 32; shift += 8)
    bytes[at + shift / 8] = static_cast<std::uint8_t>(value >> shift);
}

std::vector<std::uint64_t>
chunk_offsets(const std::vector<std::uint8_t> &bytes) {
  std::vector<std::uint64_t> offsets;
  std::uint64_t at = kPreambleBytes;
  while (at + kChunkHeaderBytes <= bytes.size()) {
    ChunkHeader header{};
    assert(decode_chunk_header(
        std::span<const std::uint8_t>(bytes).subspan(at, kChunkHeaderBytes),
        header));
    offsets.push_back(at);
    at += kChunkHeaderBytes + header.payload_bytes;
  }
  assert(at == bytes.size());
  return offsets;
}

void rewrite_header(std::vector<std::uint8_t> &bytes, std::uint64_t at,
                    ChunkHeader header) {
  assert(encode_chunk_header(
      header, std::span<std::uint8_t>(bytes).subspan(at, kChunkHeaderBytes)));
}

FeedResult feed_all(ContainerReader &reader,
                    const std::vector<std::uint8_t> &bytes, SinkState &state) {
  std::size_t at = 0;
  FeedResult result{};
  while (at < bytes.size()) {
    result = reader.feed(std::span<const std::uint8_t>(bytes).subspan(at), sink,
                         &state);
    at += result.consumed;
    if (result.state == FeedState::Failed ||
        result.state == FeedState::Backpressure)
      return result;
  }
  return reader.finish(sink, &state);
}

void frozen_little_endian_bytes_and_12k64_metadata() {
  const std::array<std::uint8_t, 9> crc_vector{'1', '2', '3', '4', '5',
                                               '6', '7', '8', '9'};
  assert(crc32c(crc_vector) == UINT32_C(0xe3069283));
  const Fixture fixture = make_stream();
  assert(fixture.bytes.size() == 3'207);
  const std::array<std::uint8_t, 16> frozen_prefix{
      'L', 'S', 'C', 0x1a, 2, 0, 0, 0, 64, 0, 72, 0, 0, 0, 0, 0};
  assert(std::equal(frozen_prefix.begin(), frozen_prefix.end(),
                    fixture.bytes.begin()));
  for (std::size_t i = 0; i < 32; ++i)
    assert(fixture.bytes[16 + i] == i + 1U);
  assert(fixture.bytes[56] == 0xff && fixture.bytes[57] == 0x0b);
  assert(fixture.bytes[64] == 'D' && fixture.bytes[65] == 'E' &&
         fixture.bytes[66] == 'S' && fixture.bytes[67] == 'C');

  ReaderFixture memory{};
  ContainerReader reader(memory.storage());
  SinkState state{};
  const FeedResult result = feed_all(reader, fixture.bytes, state);
  assert(result.state == FeedState::Complete);
  assert(reader.descriptor() != nullptr);
  assert(reader.descriptor()->coded_width == kMaximumWidth);
  assert(reader.descriptor()->coded_height == kMaximumHeight);
  assert(reader.descriptor()->channel_count == kMaximumChannels);
  assert(reader.basis().size() == kMaximumChannels);
  assert(state.accepted == 2);
  assert(reader.receipt().committed);
}

void one_byte_fragmentation_and_seek_orientations() {
  const Fixture fixture = make_stream();
  ReaderFixture memory{};
  ContainerReader reader(memory.storage());
  SinkState state{};
  for (const std::uint8_t byte : fixture.bytes) {
    const FeedResult result =
        reader.feed(std::span<const std::uint8_t>(&byte, 1), sink, &state);
    assert(result.consumed == 1);
    assert(result.state != FeedState::Failed);
  }
  assert(reader.finish(sink, &state).state == FeedState::Complete);
  const Binding normal{Topology::Mobius, Orientation::Normal,
                       fixture.descriptor.basis_family_id,
                       fixture.descriptor.topology_descriptor_hash, digest()};
  IndexEntry found{};
  assert(reader.seek({0, 1'000, 7, 0, Orientation::Normal}, normal, found));
  assert(found.slice_id == 0 && found.orientation == Orientation::Normal);
  Binding reflected = normal;
  reflected.orientation = Orientation::Reflected;
  assert(
      reader.seek({0, 1'000, 7, 1, Orientation::Reflected}, reflected, found));
  assert(found.slice_id == 1 && found.orientation == Orientation::Reflected);
  const IndexEntry sentinel = found;
  Binding mismatch = reflected;
  ++mismatch.basis_family_id;
  assert(reader.seek({0, 1'000, 7, 1, Orientation::Reflected}, mismatch, found)
             .error == Error::BasisMismatch);
  assert(found.chunk_id == sentinel.chunk_id);
}

void retry_cancel_resume_and_live_mode() {
  const Fixture fixture = make_stream();
  ReaderFixture deadline_memory{};
  ContainerReader deadline_reader(
      deadline_memory.storage(),
      {nullptr, true, std::chrono::steady_clock::time_point::min()});
  assert(deadline_reader.feed(fixture.bytes).result.error ==
         Error::DeadlineExceeded);
  assert(deadline_reader.receipt().consumed_bytes == 0);

  ReaderFixture memory{};
  std::atomic_bool cancelled{true};
  ContainerReader reader(memory.storage(), {&cancelled, false, {}});
  SinkState state{false, 0, 0, {}};
  FeedResult result = reader.feed(fixture.bytes, sink, &state);
  assert(result.result.error == Error::Cancelled && result.consumed == 0);
  cancelled.store(false);
  result = reader.feed(fixture.bytes, sink, &state);
  assert(result.state == FeedState::Backpressure);
  assert(state.calls == 1 && state.accepted == 0);
  const std::size_t consumed = result.consumed;
  state.accept = true;
  result = reader.feed({}, sink, &state);
  assert(result.state == FeedState::Progress);
  const auto remaining =
      std::span<const std::uint8_t>(fixture.bytes).subspan(consumed);
  result = feed_all(
      reader, std::vector<std::uint8_t>(remaining.begin(), remaining.end()),
      state);
  assert(result.state == FeedState::Complete && state.accepted == 2);

  const Fixture live = make_stream(true);
  ReaderFixture live_memory{};
  ContainerReader live_reader(live_memory.storage());
  SinkState live_state{};
  assert(feed_all(live_reader, live.bytes, live_state).state ==
         FeedState::LiveIncomplete);
  assert(!live_reader.receipt().committed);
}

void corruption_recovery_and_atomic_publication() {
  const Fixture fixture = make_stream();
  const auto offsets = chunk_offsets(fixture.bytes);
  assert(offsets.size() == 8);

  auto corrupt = fixture.bytes;
  corrupt[offsets[4] + kChunkHeaderBytes] ^= 0x80U;
  ReaderFixture memory{};
  ContainerReader reader(memory.storage());
  SinkState state{};
  const FeedResult bad = feed_all(reader, corrupt, state);
  assert(bad.result.error == Error::CorruptPayload);
  assert(state.accepted == 0); // no unverified slice was silently concealed

  ReaderFixture recovery_memory{};
  ContainerReader recovery_reader(recovery_memory.storage());
  RecoveryPoint recovered{999, 999, {}};
  assert(recovery_reader.recover_next(
      std::span<const std::uint8_t>(fixture.bytes).subspan(offsets[3] + 1),
      offsets[3] + 1, offsets[5] - offsets[3], recovered));
  assert(recovered.chunk_offset == offsets[4]);
  assert(recovered.header.type == kSlce);

  auto bad_index = fixture.bytes;
  bad_index[offsets[6] + kChunkHeaderBytes + kIndexHeaderBytes + 32] ^= 1U;
  ChunkHeader index_header{};
  assert(decode_chunk_header(std::span<const std::uint8_t>(bad_index).subspan(
                                 offsets[6], kChunkHeaderBytes),
                             index_header));
  index_header.payload_crc32c =
      crc32c(std::span<const std::uint8_t>(bad_index).subspan(
          offsets[6] + kChunkHeaderBytes, index_header.payload_bytes));
  rewrite_header(bad_index, offsets[6], index_header);
  ReaderFixture index_memory{};
  ContainerReader index_reader(index_memory.storage());
  SinkState index_state{};
  assert(feed_all(index_reader, bad_index, index_state).result.error ==
         Error::FooterMismatch);

  auto bad_footer = fixture.bytes;
  bad_footer[offsets[7] + kChunkHeaderBytes + 24] ^= 2U;
  ChunkHeader footer_header{};
  assert(decode_chunk_header(std::span<const std::uint8_t>(bad_footer)
                                 .subspan(offsets[7], kChunkHeaderBytes),
                             footer_header));
  footer_header.payload_crc32c =
      crc32c(std::span<const std::uint8_t>(bad_footer)
                 .subspan(offsets[7] + kChunkHeaderBytes,
                          footer_header.payload_bytes));
  rewrite_header(bad_footer, offsets[7], footer_header);
  ReaderFixture footer_memory{};
  ContainerReader footer_reader(footer_memory.storage());
  SinkState footer_state{};
  assert(feed_all(footer_reader, bad_footer, footer_state).result.error ==
         Error::FooterMismatch);

  Descriptor sentinel{};
  sentinel.stream_id = 77;
  auto desc_payload =
      std::span<const std::uint8_t>(fixture.bytes)
          .subspan(offsets[0] + kChunkHeaderBytes, kDescriptorBytes);
  std::array<std::uint8_t, kDescriptorBytes> malformed{};
  std::copy(desc_payload.begin(), desc_payload.end(), malformed.begin());
  malformed[108] = 1;
  assert(decode_descriptor(malformed, sentinel).error ==
         Error::NonzeroReserved);
  assert(sentinel.stream_id == 77);
}

void hostile_bombs_duplicates_cycles_and_unknown_critical() {
  const Fixture fixture = make_stream();
  const auto offsets = chunk_offsets(fixture.bytes);

  Descriptor oversized = fixture.descriptor;
  ++oversized.coded_width;
  std::array<std::uint8_t, kDescriptorBytes> descriptor_bytes{};
  assert(encode_descriptor(oversized, descriptor_bytes).error ==
         Error::InvalidArgument);
  FrameRecord cycle{0, 7, 0, 1, FrameType::Predictive, {}};
  const std::array<std::uint64_t, 1> self{7};
  cycle.references = self;
  std::array<std::uint8_t, kFrameRecordBytes> frame_bytes{};
  assert(encode_frame(cycle, frame_bytes).error == Error::ReferenceCycle);

  ChunkHeader bomb{};
  assert(decode_chunk_header(std::span<const std::uint8_t>(fixture.bytes)
                                 .subspan(offsets[4], kChunkHeaderBytes),
                             bomb));
  bomb.payload_bytes = kMaximumPayloadBytes + 1;
  std::array<std::uint8_t, kChunkHeaderBytes> header_bytes{};
  assert(encode_chunk_header(bomb, header_bytes).error == Error::LimitExceeded);

  auto unknown = fixture.bytes;
  ChunkHeader unknown_header{};
  assert(decode_chunk_header(std::span<const std::uint8_t>(unknown).subspan(
                                 offsets[4], kChunkHeaderBytes),
                             unknown_header));
  unknown_header.type = fourcc('B', 'O', 'M', 'B');
  rewrite_header(unknown, offsets[4], unknown_header);
  ReaderFixture unknown_memory{};
  ContainerReader unknown_reader(unknown_memory.storage());
  SinkState unknown_state{};
  assert(feed_all(unknown_reader, unknown, unknown_state).result.error ==
         Error::UnknownCriticalChunk);

  auto duplicate = fixture.bytes;
  ChunkHeader duplicate_header{};
  assert(decode_chunk_header(std::span<const std::uint8_t>(duplicate).subspan(
                                 offsets[3], kChunkHeaderBytes),
                             duplicate_header));
  duplicate_header.chunk_id = 1;
  rewrite_header(duplicate, offsets[3], duplicate_header);
  ReaderFixture duplicate_memory{};
  ContainerReader duplicate_reader(duplicate_memory.storage());
  SinkState duplicate_state{};
  assert(feed_all(duplicate_reader, duplicate, duplicate_state).result.error ==
         Error::DuplicateId);

  auto reserved = fixture.bytes;
  put_u32(reserved, 12, 2);
  Preamble preamble_sentinel{};
  preamble_sentinel.footer_offset = 123;
  assert(decode_preamble(std::span<const std::uint8_t>(reserved).first(64),
                         preamble_sentinel)
             .error == Error::NonzeroReserved);
  assert(preamble_sentinel.footer_offset == 123);
}

void writer_backpressure_is_atomic() {
  const Descriptor valid = make_stream().descriptor;
  std::array<std::uint8_t, 64> output{};
  std::array<IndexEntry, 1> index{};
  std::array<std::uint64_t, 1> frames{};
  ContainerWriter writer({output, index, frames});
  assert(writer.begin(digest()));
  const auto before = writer.published().size();
  const auto frozen = output;
  assert(writer.write_descriptor(valid).error == Error::Backpressure);
  assert(writer.published().size() == before);
  assert(output == frozen);
}

} // namespace

int main() {
  frozen_little_endian_bytes_and_12k64_metadata();
  one_byte_fragmentation_and_seek_orientations();
  retry_cancel_resume_and_live_mode();
  corruption_recovery_and_atomic_publication();
  hostile_bombs_duplicates_cycles_and_unknown_critical();
  writer_backpressure_is_atomic();
  std::cout << "lsc_container_v2_test: ok\n";
  return 0;
}
