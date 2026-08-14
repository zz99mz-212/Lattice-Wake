#include "reference/lsc_container_v2_reference_decoder.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <span>
#include <vector>

namespace {

using latticewake::codec::conformance::DecodeError;
using latticewake::codec::conformance::DecodeResult;
using latticewake::codec::conformance::TraceEvent;
using latticewake::codec::conformance::TraceEventKind;
using latticewake::codec::conformance::decode_lsc_container_v2;
using latticewake::codec::conformance::kAudd;
using latticewake::codec::conformance::kBasi;
using latticewake::codec::conformance::kChunkCritical;
using latticewake::codec::conformance::kChunkRecoveryRoot;
using latticewake::codec::conformance::kChunkReflected;
using latticewake::codec::conformance::kDesc;
using latticewake::codec::conformance::kFoot;
using latticewake::codec::conformance::kFram;
using latticewake::codec::conformance::kIndx;
using latticewake::codec::conformance::kMobiusTopologyMagic;
using latticewake::codec::conformance::kSlce;
using latticewake::codec::conformance::kDefaultBasisFamily;
using latticewake::codec::conformance::make_fourcc;

constexpr std::size_t kPreambleBytes = 64;
constexpr std::size_t kChunkHeaderBytes = 72;
constexpr std::size_t kDescriptorBytes = 112;
constexpr std::size_t kBasisHeaderBytes = 16;
constexpr std::size_t kBasisEntryBytes = 32;
constexpr std::size_t kAudioDescriptorBytes = 64;
constexpr std::size_t kFrameBytes = 144;
constexpr std::size_t kIndexHeaderBytes = 16;
constexpr std::size_t kIndexEntryBytes = 48;
constexpr std::size_t kFooterBytes = 64;

struct Fixture {
  std::vector<std::uint8_t> bytes;
  std::size_t frame_offset{};
  std::size_t first_slice_offset{};
  std::size_t second_slice_offset{};
  std::size_t index_offset{};
  std::size_t footer_offset{};
};

void put16(std::vector<std::uint8_t> &bytes, std::size_t offset,
           std::uint16_t value) {
  bytes[offset] = static_cast<std::uint8_t>(value);
  bytes[offset + 1U] = static_cast<std::uint8_t>(value >> 8U);
}

void put32(std::vector<std::uint8_t> &bytes, std::size_t offset,
           std::uint32_t value) {
  for (std::size_t index = 0; index < 4U; ++index) {
    bytes[offset + index] =
        static_cast<std::uint8_t>(value >> static_cast<unsigned>(index * 8U));
  }
}

void put64(std::vector<std::uint8_t> &bytes, std::size_t offset,
           std::uint64_t value) {
  for (std::size_t index = 0; index < 8U; ++index) {
    bytes[offset + index] =
        static_cast<std::uint8_t>(value >> static_cast<unsigned>(index * 8U));
  }
}

[[nodiscard]] std::uint64_t get64(const std::vector<std::uint8_t> &bytes,
                                  std::size_t offset) {
  std::uint64_t result = 0;
  for (std::size_t index = 0; index < 8U; ++index) {
    result |= static_cast<std::uint64_t>(bytes[offset + index])
              << static_cast<unsigned>(index * 8U);
  }
  return result;
}

[[nodiscard]] std::uint32_t crc32c(std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = UINT32_C(0xffffffff);
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (unsigned bit = 0; bit < 8U; ++bit) {
      const std::uint32_t mask =
          static_cast<std::uint32_t>(-(static_cast<std::int32_t>(crc & 1U)));
      crc = (crc >> 1U) ^ (UINT32_C(0x82f63b78) & mask);
    }
  }
  return ~crc;
}

void refresh_header_crc(std::vector<std::uint8_t> &bytes,
                        std::size_t chunk_offset) {
  put32(bytes, chunk_offset + 68U,
        crc32c(std::span<const std::uint8_t>(bytes).subspan(chunk_offset, 68U)));
}

void refresh_payload_crc(std::vector<std::uint8_t> &bytes,
                         std::size_t chunk_offset) {
  const auto payload_size = static_cast<std::size_t>(
      get64(bytes, chunk_offset + 24U));
  put32(bytes, chunk_offset + 64U,
        crc32c(std::span<const std::uint8_t>(bytes).subspan(
            chunk_offset + kChunkHeaderBytes, payload_size)));
  refresh_header_crc(bytes, chunk_offset);
}

std::size_t append_chunk(std::vector<std::uint8_t> &bytes, std::uint32_t fourcc,
                         std::uint32_t flags, std::uint64_t chunk_id,
                         std::uint64_t maximum_decoded_bytes,
                         std::uint16_t track, std::uint16_t references,
                         std::uint32_t slice_id, std::uint64_t frame_id,
                         std::int64_t pts,
                         std::span<const std::uint8_t> payload) {
  const std::size_t offset = bytes.size();
  bytes.resize(offset + kChunkHeaderBytes + payload.size(), 0U);
  put32(bytes, offset, fourcc);
  put16(bytes, offset + 4U, 72U);
  put16(bytes, offset + 6U, 0U);
  put32(bytes, offset + 8U, flags);
  put32(bytes, offset + 12U, 0U);
  put64(bytes, offset + 16U, chunk_id);
  put64(bytes, offset + 24U, payload.size());
  put64(bytes, offset + 32U, maximum_decoded_bytes);
  put16(bytes, offset + 40U, track);
  put16(bytes, offset + 42U, references);
  put32(bytes, offset + 44U, slice_id);
  put64(bytes, offset + 48U, frame_id);
  put64(bytes, offset + 56U, static_cast<std::uint64_t>(pts));
  std::memcpy(bytes.data() + offset + kChunkHeaderBytes, payload.data(),
              payload.size());
  refresh_payload_crc(bytes, offset);
  return offset;
}

void set_digest(std::vector<std::uint8_t> &bytes, std::size_t offset) {
  for (std::size_t index = 0; index < 32U; ++index) {
    bytes[offset + index] = static_cast<std::uint8_t>(0xa0U + index);
  }
}

std::array<std::uint8_t, kDescriptorBytes> descriptor_payload() {
  std::array<std::uint8_t, kDescriptorBytes> payload{};
  std::vector<std::uint8_t> bytes(payload.begin(), payload.end());
  put16(bytes, 0U, 1U);
  put16(bytes, 2U, 7U);
  bytes[4U] = 2U;
  bytes[5U] = 2U;
  bytes[6U] = 2U;
  bytes[7U] = 2U;
  put32(bytes, 8U, 8U);
  put32(bytes, 12U, 4U);
  put32(bytes, 16U, 8U);
  put32(bytes, 20U, 4U);
  put16(bytes, 24U, 2U);
  put16(bytes, 26U, 2U);
  put32(bytes, 28U, 1U);
  put32(bytes, 32U, 24U);
  put64(bytes, 36U, UINT64_C(0x1020304050607080));
  put64(bytes, 44U, kDefaultBasisFamily);
  put32(bytes, 52U, kMobiusTopologyMagic);
  put16(bytes, 56U, 1U);
  put16(bytes, 58U, 0U);
  put64(bytes, 60U, UINT64_C(0x4d4f424955530001));
  put64(bytes, 68U, UINT64_C(0x3031323334353637));
  set_digest(bytes, 76U);
  std::copy(bytes.begin(), bytes.end(), payload.begin());
  return payload;
}

std::array<std::uint8_t, kBasisHeaderBytes + 2U * kBasisEntryBytes>
basis_payload() {
  std::array<std::uint8_t, kBasisHeaderBytes + 2U * kBasisEntryBytes> payload{};
  std::vector<std::uint8_t> bytes(payload.begin(), payload.end());
  put64(bytes, 0U, kDefaultBasisFamily);
  put16(bytes, 8U, 2U);
  put16(bytes, 10U, kBasisEntryBytes);
  for (std::size_t index = 0; index < 2U; ++index) {
    const std::size_t offset = kBasisHeaderBytes + index * kBasisEntryBytes;
    put64(bytes, offset, UINT64_C(100) + index);
    bytes[offset + 8U] = 1U;
    put64(bytes, offset + 12U, index * 100U);
    put64(bytes, offset + 20U, (index + 1U) * 100U);
    put32(bytes, offset + 28U, UINT32_C(1) << 30U);
  }
  std::copy(bytes.begin(), bytes.end(), payload.begin());
  return payload;
}

std::array<std::uint8_t, kAudioDescriptorBytes> audio_payload() {
  std::array<std::uint8_t, kAudioDescriptorBytes> payload{};
  std::vector<std::uint8_t> bytes(payload.begin(), payload.end());
  put16(bytes, 0U, 1U);
  bytes[2U] = 2U;
  bytes[3U] = 2U;
  bytes[4U] = 1U;
  bytes[5U] = 1U;
  bytes[6U] = 1U;
  bytes[7U] = 1U;
  put32(bytes, 8U, 48'000U);
  put16(bytes, 12U, 1'000U);
  put16(bytes, 14U, 128U);
  put64(bytes, 16U, kDefaultBasisFamily);
  put64(bytes, 24U, make_fourcc('S', 'P', 'A', '1'));
  put64(bytes, 32U, UINT64_C(0x4f424a4543540001));
  put32(bytes, 40U, 1U);
  put16(bytes, 44U, 1U);
  std::copy(bytes.begin(), bytes.end(), payload.begin());
  return payload;
}

std::array<std::uint8_t, kFrameBytes> frame_payload() {
  std::array<std::uint8_t, kFrameBytes> payload{};
  std::vector<std::uint8_t> bytes(payload.begin(), payload.end());
  put64(bytes, 0U, 1U);
  bytes[8U] = 1U;
  std::copy(bytes.begin(), bytes.end(), payload.begin());
  return payload;
}

std::array<std::uint8_t, kIndexHeaderBytes + 2U * kIndexEntryBytes>
index_payload(std::size_t first_slice_offset, std::size_t second_slice_offset,
              std::uint64_t first_slice_id, std::uint64_t second_slice_id) {
  std::array<std::uint8_t, kIndexHeaderBytes + 2U * kIndexEntryBytes> payload{};
  std::vector<std::uint8_t> bytes(payload.begin(), payload.end());
  put32(bytes, 0U, 2U);
  put16(bytes, 4U, kIndexEntryBytes);
  put16(bytes, 6U, 0U);
  put64(bytes, 8U, 0U);
  const std::array<std::size_t, 2> offsets{first_slice_offset,
                                           second_slice_offset};
  const std::array<std::uint64_t, 2> ids{first_slice_id, second_slice_id};
  const std::array<std::uint32_t, 2> slices{0U, 1U};
  const std::array<std::uint64_t, 2> decoded_sizes{4U, 3U};
  for (std::size_t index = 0; index < 2U; ++index) {
    const std::size_t entry = kIndexHeaderBytes + index * kIndexEntryBytes;
    put16(bytes, entry, 0U);
    bytes[entry + 2U] = index == 0U ? 1U : 2U;
    bytes[entry + 3U] = 0U;
    put32(bytes, entry + 4U, slices[index]);
    put64(bytes, entry + 8U, index);
    put64(bytes, entry + 16U, 10U);
    put64(bytes, entry + 24U, ids[index]);
    put64(bytes, entry + 32U, offsets[index]);
    put64(bytes, entry + 40U, decoded_sizes[index]);
  }
  std::copy(bytes.begin(), bytes.end(), payload.begin());
  return payload;
}

Fixture make_fixture(bool include_unknown_noncritical = false) {
  Fixture fixture{};
  fixture.bytes.assign(kPreambleBytes, 0U);
  fixture.bytes[0U] = 'L';
  fixture.bytes[1U] = 'S';
  fixture.bytes[2U] = 'C';
  fixture.bytes[3U] = 0x1aU;
  put16(fixture.bytes, 4U, 2U);
  put16(fixture.bytes, 6U, 0U);
  put16(fixture.bytes, 8U, 64U);
  put16(fixture.bytes, 10U, 72U);
  put32(fixture.bytes, 12U, 0U);
  set_digest(fixture.bytes, 16U);
  put64(fixture.bytes, 48U, 64U);
  put64(fixture.bytes, 56U, 0U);

  const auto descriptor = descriptor_payload();
  append_chunk(fixture.bytes, kDesc, kChunkCritical, 1U, descriptor.size(), 0U, 0U, 0U, 0U,
               0, descriptor);
  const auto basis = basis_payload();
  append_chunk(fixture.bytes, kBasi, kChunkCritical, 2U, basis.size(), 0U, 0U, 0U, 0U,
               0, basis);
  const auto audio = audio_payload();
  append_chunk(fixture.bytes, kAudd, kChunkCritical, 3U, audio.size(), 0U, 0U, 0U, 0U,
               0, audio);
  if (include_unknown_noncritical) {
    const std::array<std::uint8_t, 1> extension{0xeeU};
    append_chunk(fixture.bytes, make_fourcc('N', 'O', 'P', 'T'), 0U, 4U,
                 extension.size(), 0U, 0U, 0U, 0U, 0, extension);
  }
  const auto frame = frame_payload();
  fixture.frame_offset = append_chunk(fixture.bytes, kFram, kChunkCritical, 10U,
                                      frame.size(), 0U, 0U, 0U, 10U, 0, frame);
  const std::array<std::uint8_t, 4> first_payload{0xdeU, 0xadU, 0xbeU, 0xefU};
  fixture.first_slice_offset = append_chunk(
      fixture.bytes, kSlce, kChunkCritical, 11U, 4U, 0U, 0U, 0U, 10U, 0,
      first_payload);
  const std::array<std::uint8_t, 3> second_payload{1U, 2U, 3U};
  fixture.second_slice_offset = append_chunk(
      fixture.bytes, kSlce, kChunkCritical | kChunkReflected, 12U, 3U, 0U, 0U, 1U, 10U, 1,
      second_payload);
  const auto index = index_payload(fixture.first_slice_offset,
                                   fixture.second_slice_offset, 11U, 12U);
  fixture.index_offset = append_chunk(fixture.bytes, kIndx, kChunkCritical, 20U,
                                      index.size(), 0U, 0U, 0U, 0U, 0, index);
  const std::uint64_t final_length =
      fixture.bytes.size() + kChunkHeaderBytes + kFooterBytes;
  std::array<std::uint8_t, kFooterBytes> footer{};
  std::vector<std::uint8_t> footer_bytes(footer.begin(), footer.end());
  put64(footer_bytes, 0U, fixture.index_offset);
  put64(footer_bytes, 8U, include_unknown_noncritical ? 9U : 8U);
  put64(footer_bytes, 16U, final_length);
  put64(footer_bytes, 24U, 1U);
  for (std::size_t index_byte = 0; index_byte < 32U; ++index_byte) {
    footer_bytes[32U + index_byte] =
        static_cast<std::uint8_t>(0xa0U + index_byte);
  }
  fixture.footer_offset = append_chunk(fixture.bytes, kFoot, kChunkCritical, 21U,
                                       footer_bytes.size(), 0U, 0U, 0U, 0U, 0, footer_bytes);
  put64(fixture.bytes, 56U, fixture.footer_offset);
  return fixture;
}

DecodeResult decode(const std::vector<std::uint8_t> &bytes,
                    std::array<TraceEvent, 64> &trace) {
  trace.fill(TraceEvent{});
  return decode_lsc_container_v2(bytes, trace);
}

void expect_error(const char *label, std::vector<std::uint8_t> bytes,
                  DecodeError expected) {
  std::array<TraceEvent, 64> trace{};
  const DecodeResult result = decode(bytes, trace);
  if (result.error != expected) {
    std::cerr << label << ": expected "
              << latticewake::codec::conformance::decode_error_name(expected)
              << ", got "
              << latticewake::codec::conformance::decode_error_name(result.error)
              << '\n';
    std::exit(1);
  }
  assert(!result.committed);
}

void frozen_valid_stream_and_semantic_trace() {
  const Fixture fixture = make_fixture();
  assert(fixture.bytes.size() == 1'223U);
  assert(fixture.frame_offset == 536U);
  assert(fixture.first_slice_offset == 752U);
  assert(fixture.second_slice_offset == 828U);
  assert(fixture.index_offset == 903U);
  assert(fixture.footer_offset == 1'087U);
  std::array<TraceEvent, 64> trace{};
  const DecodeResult result = decode(fixture.bytes, trace);
  assert(result.error == DecodeError::None);
  assert(result.committed);
  assert(result.consumed_bytes == fixture.bytes.size());
  assert(result.trace_events == 10U);
  assert(trace[0].kind == TraceEventKind::Descriptor);
  assert(trace[0].fourcc == kDesc);
  assert(trace[0].width == 8U && trace[0].height == 4U);
  assert(trace[0].topology_magic == kMobiusTopologyMagic);
  assert(trace[0].basis_family == kDefaultBasisFamily);
  assert(trace[0].semantic_digest[0] == 0xa0U &&
         trace[0].semantic_digest[31] == 0xbfU);
  assert(trace[1].fourcc == kBasi);
  assert(trace[2].fourcc == kAudd);
  assert(trace[3].fourcc == kFram && trace[3].frame_id == 10U);
  assert(trace[4].fourcc == kSlce && trace[4].slice_id == 0U);
  assert(trace[5].fourcc == kSlce && trace[5].slice_id == 1U);
  assert(trace[6].fourcc == kIndx);
  assert(trace[7].kind == TraceEventKind::Index &&
         trace[7].target_offset == fixture.first_slice_offset &&
         trace[7].target_chunk_id == 11U);
  assert(trace[8].kind == TraceEventKind::Index &&
         trace[8].target_offset == fixture.second_slice_offset &&
         trace[8].target_chunk_id == 12U);
  assert(trace[9].kind == TraceEventKind::Footer && trace[9].fourcc == kFoot);
  for (std::size_t index = 0; index < result.trace_events; ++index) {
    assert(trace[index].kind == TraceEventKind::Descriptor ||
           trace[index].kind == TraceEventKind::Chunk ||
           trace[index].kind == TraceEventKind::Index ||
           trace[index].kind == TraceEventKind::Footer);
  }
}

void crc32c_and_unknown_extension_controls() {
  const std::array<std::uint8_t, 9> text{'1', '2', '3', '4', '5',
                                         '6', '7', '8', '9'};
  assert(crc32c(text) == UINT32_C(0xe3069283));
  const Fixture fixture = make_fixture(true);
  std::array<TraceEvent, 64> trace{};
  const DecodeResult result = decode(fixture.bytes, trace);
  assert(result.error == DecodeError::None && result.committed);
  assert(result.trace_events == 11U);
  assert(trace[3].kind == TraceEventKind::Chunk &&
         trace[3].fourcc == make_fourcc('N', 'O', 'P', 'T'));
}

void hostile_truncation_crc_overflow_and_reserved_controls() {
  const Fixture fixture = make_fixture();
  auto truncated = fixture.bytes;
  truncated.resize(truncated.size() - 1U);
  expect_error("footer truncation", std::move(truncated),
               DecodeError::Truncated);

  auto crc_corrupt = fixture.bytes;
  crc_corrupt[fixture.first_slice_offset + kChunkHeaderBytes] ^= 0x01U;
  expect_error("slice crc", std::move(crc_corrupt),
               DecodeError::InvalidPayloadCrc);

  auto overflow = fixture.bytes;
  put64(overflow, fixture.second_slice_offset + 24U, UINT64_MAX);
  refresh_header_crc(overflow, fixture.second_slice_offset);
  expect_error("slice length overflow", std::move(overflow),
               DecodeError::ResourceLimit);

  auto reserved = fixture.bytes;
  put32(reserved, fixture.second_slice_offset + 12U, 1U);
  refresh_header_crc(reserved, fixture.second_slice_offset);
  expect_error("chunk reserved", std::move(reserved),
               DecodeError::ReservedNonZero);
}

void hostile_critical_duplicate_and_binding_controls() {
  const Fixture fixture = make_fixture();

  auto unknown_critical = fixture.bytes;
  put32(unknown_critical, fixture.second_slice_offset,
        make_fourcc('X', 'X', 'X', 'X'));
  refresh_header_crc(unknown_critical, fixture.second_slice_offset);
  expect_error("unknown critical", std::move(unknown_critical),
               DecodeError::UnknownCriticalChunk);

  auto duplicate_id = fixture.bytes;
  put64(duplicate_id, fixture.second_slice_offset + 16U, 10U);
  refresh_header_crc(duplicate_id, fixture.second_slice_offset);
  expect_error("duplicate chunk id", std::move(duplicate_id),
               DecodeError::DuplicateChunkId);

  auto basis_mismatch = fixture.bytes;
  const std::size_t basis_offset =
      kPreambleBytes + kChunkHeaderBytes + kDescriptorBytes;
  put64(basis_mismatch, basis_offset + kChunkHeaderBytes,
        make_fourcc('B', 'A', 'D', '0'));
  refresh_payload_crc(basis_mismatch, basis_offset);
  expect_error("basis topology binding", std::move(basis_mismatch),
               DecodeError::BasisBindingMismatch);

  auto orientation_mismatch = fixture.bytes;
  const std::size_t descriptor_offset = kPreambleBytes;
  const std::size_t descriptor_payload_offset =
      descriptor_offset + kChunkHeaderBytes;
  orientation_mismatch[descriptor_payload_offset + 4U] = 1U;
  orientation_mismatch[descriptor_payload_offset + 5U] = 1U;
  refresh_payload_crc(orientation_mismatch, descriptor_offset);
  const std::size_t audio_offset =
      basis_offset + kChunkHeaderBytes +
      kBasisHeaderBytes + 2U * kBasisEntryBytes;
  const std::size_t audio_payload_offset = audio_offset + kChunkHeaderBytes;
  orientation_mismatch[audio_payload_offset + 2U] = 1U;
  orientation_mismatch[audio_payload_offset + 3U] = 1U;
  put32(orientation_mismatch, audio_payload_offset + 40U, 0U);
  refresh_payload_crc(orientation_mismatch, audio_offset);
  expect_error("slice orientation binding", std::move(orientation_mismatch),
               DecodeError::OrientationMismatch);
}

void hostile_index_recovery_footer_and_reference_controls() {
  const Fixture fixture = make_fixture();

  auto index_order = fixture.bytes;
  const std::size_t first_entry = fixture.index_offset + kChunkHeaderBytes +
                                  kIndexHeaderBytes;
  const std::size_t second_entry = first_entry + kIndexEntryBytes;
  for (std::size_t byte = 0; byte < kIndexEntryBytes; ++byte) {
    std::swap(index_order[first_entry + byte], index_order[second_entry + byte]);
  }
  refresh_payload_crc(index_order, fixture.index_offset);
  expect_error("index order", std::move(index_order),
               DecodeError::InvalidIndexOrder);

  auto recovery_mismatch = fixture.bytes;
  put32(recovery_mismatch, fixture.second_slice_offset + 8U,
        kChunkCritical | kChunkRecoveryRoot);
  refresh_header_crc(recovery_mismatch, fixture.second_slice_offset);
  expect_error("recovery root binding", std::move(recovery_mismatch),
               DecodeError::InvalidIndex);

  auto footer_mismatch = fixture.bytes;
  put64(footer_mismatch, fixture.footer_offset + kChunkHeaderBytes,
        fixture.index_offset + 1U);
  refresh_payload_crc(footer_mismatch, fixture.footer_offset);
  expect_error("footer index binding", std::move(footer_mismatch),
               DecodeError::InvalidFooter);

  auto future_reference = fixture.bytes;
  const std::size_t frame_payload_offset =
      fixture.frame_offset + kChunkHeaderBytes;
  future_reference[frame_payload_offset + 8U] = 2U;
  put16(future_reference, fixture.frame_offset + 42U, 1U);
  put64(future_reference, frame_payload_offset + 16U, 10U);
  refresh_payload_crc(future_reference, fixture.frame_offset);
  expect_error("future frame reference", std::move(future_reference),
               DecodeError::InvalidReference);
}

void live_mode_is_never_reported_as_committed() {
  const Fixture fixture = make_fixture();
  auto live = fixture.bytes;
  live.resize(fixture.index_offset);
  put32(live, 12U, 1U);
  put64(live, 56U, 0U);
  std::array<TraceEvent, 64> trace{};
  const DecodeResult result = decode(live, trace);
  assert(result.error == DecodeError::LiveIncomplete);
  assert(!result.committed);
  assert(result.consumed_bytes == live.size());
}

void malformed_counts_do_not_require_untrusted_storage() {
  const Fixture fixture = make_fixture();
  auto huge_index = fixture.bytes;
  put32(huge_index, fixture.index_offset + kChunkHeaderBytes, UINT32_MAX);
  refresh_payload_crc(huge_index, fixture.index_offset);
  expect_error("index count cap", std::move(huge_index),
               DecodeError::InvalidIndex);

  std::array<TraceEvent, 1> too_small_trace{};
  const DecodeResult result = decode_lsc_container_v2(fixture.bytes,
                                                       too_small_trace);
  assert(result.error == DecodeError::TraceCapacity);
  assert(!result.committed);
}

} // namespace

int main() {
  frozen_valid_stream_and_semantic_trace();
  crc32c_and_unknown_extension_controls();
  hostile_truncation_crc_overflow_and_reserved_controls();
  hostile_critical_duplicate_and_binding_controls();
  hostile_index_recovery_footer_and_reference_controls();
  live_mode_is_never_reported_as_committed();
  malformed_counts_do_not_require_untrusted_storage();
  return 0;
}
