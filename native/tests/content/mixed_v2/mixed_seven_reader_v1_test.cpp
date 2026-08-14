#include "content/mixed_v2/mixed_seven_reader_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {

using latticewake::content::mixed_v2::BindingProposalV1;
using latticewake::content::mixed_v2::ReadOptionsV1;
using latticewake::content::mixed_v2::ReadStatusV1;
using latticewake::content::mixed_v2::ReceiptV1;
using latticewake::content::mixed_v2::kMaximumStringBytes;
using latticewake::content::mixed_v2::read_mixed_seven_v1;
using latticewake::content::mixed_v2::string_view;

void expect(bool condition, const char* message) {
  if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

std::uint16_t u16(const std::vector<std::byte>& bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
         (static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset + 1U])) << 8U);
}

void put_u16(std::vector<std::byte>& bytes, std::size_t offset, std::uint16_t value) {
  bytes[offset] = static_cast<std::byte>(value & 0xffU);
  bytes[offset + 1U] = static_cast<std::byte>(value >> 8U);
}

std::vector<std::byte> read_bytes(const std::filesystem::path& file) {
  std::ifstream input(file, std::ios::binary);
  expect(static_cast<bool>(input), "Node cooker fixture opens");
  std::vector<char> chars((std::istreambuf_iterator<char>(input)), {});
  std::vector<std::byte> output(chars.size());
  for (std::size_t index = 0U; index < chars.size(); ++index) output[index] = static_cast<std::byte>(static_cast<unsigned char>(chars[index]));
  return output;
}

void write_bytes(const std::filesystem::path& file, const std::vector<std::byte>& bytes) {
  std::ofstream output(file, std::ios::binary | std::ios::trunc);
  expect(static_cast<bool>(output), "mutation fixture opens");
  for (const auto byte : bytes) output.put(static_cast<char>(std::to_integer<std::uint8_t>(byte)));
  expect(static_cast<bool>(output), "mutation fixture writes");
}

void resign_with_node(const std::filesystem::path& file) {
  const std::string command = "node --input-type=module -e \"import fs from 'node:fs';import crypto from 'node:crypto';const p=process.argv[1];const b=fs.readFileSync(p);crypto.createHash('sha256').update(Buffer.concat([b.subarray(0,88),b.subarray(120)])).digest().copy(b,88);fs.writeFileSync(p,b);\" " + file.string();
  expect(std::system(command.c_str()) == 0, "Node resigns intentional negative fixture");
}

std::vector<std::byte> cooked_fixture(const std::filesystem::path& file) {
  const std::string command = "node --input-type=module -e \"import fs from 'node:fs';import {cookMixedSeven} from './tools/content/mixed-seven-v2-cooker.mjs';const c=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/catalog.json');const l=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/localization/en-US.json');fs.writeFileSync(process.argv[1],cookMixedSeven({catalogBytes:c,localizationBytes:l}).bytes);\" " + file.string();
  expect(std::system(command.c_str()) == 0, "Node cooker produces provenance-clear MSV2 fixture");
  return read_bytes(file);
}

ReadStatusV1 read(const std::vector<std::byte>& bytes, BindingProposalV1& proposal, ReceiptV1& receipt,
                  std::array<std::byte, kMaximumStringBytes>& scratch, ReadOptionsV1 options = {}) {
  return read_mixed_seven_v1(bytes, scratch, proposal, receipt, options).status;
}

struct PayloadOffsets {
  std::vector<std::size_t> strings;
  std::size_t refs = 0U;
};

PayloadOffsets payload_offsets(const std::vector<std::byte>& bytes) {
  PayloadOffsets output{};
  std::size_t cursor = 120U;
  const auto strings = u16(bytes, cursor); cursor += 2U;
  for (std::size_t index = 0U; index < strings; ++index) {
    const auto length = u16(bytes, cursor); cursor += 2U;
    output.strings.push_back(cursor);
    cursor += length;
  }
  output.refs = cursor + 2U;
  return output;
}

bool always_cancel(void*) noexcept { return true; }

void test_valid_round_trip(const std::vector<std::byte>& bytes) {
  BindingProposalV1 proposal{};
  ReceiptV1 receipt{};
  std::array<std::byte, kMaximumStringBytes> scratch{};
  const auto result = read_mixed_seven_v1(bytes, scratch, proposal, receipt);
  const auto status = result.status;
  if (status != ReadStatusV1::Valid) std::cerr << "reader status=" << static_cast<int>(status) << " consumed=" << result.bytes_consumed << '\n';
  expect(status == ReadStatusV1::Valid, "Node cooked MSV2 validates");
  expect(!receipt.runtime_authority && proposal.string_count == 380U && proposal.reference_count == 50U && proposal.record_count == 34U,
         "receipt is proposal-only and preserves bounded envelope counts");
  bool lane_reserved = false;
  bool boss_phase_order = false;
  bool actor_contract = false;
  for (std::size_t index = 0U; index < proposal.record_count; ++index) {
    const auto& record = proposal.records[index];
    const auto id = string_view(proposal, scratch, record.id);
    for (std::size_t field = 0U; field < record.field_count; ++field) {
      const auto& pair = proposal.fields[record.first_field + field];
      const auto key = string_view(proposal, scratch, pair.key);
      const auto value = string_view(proposal, scratch, pair.value);
      if (id == "encounter.d4.counterfold-judge" && key == ".7.state" && value == "reserved") lane_reserved = true;
      if (id == "boss.counterfold.judge" && key == "components.1.phase" && value == "return-verdict") boss_phase_order = true;
      if (id == "actor.pathfinder" && key == "training_contract.legal_intents_only" && value == "true") actor_contract = true;
    }
  }
  expect(lane_reserved && boss_phase_order && actor_contract, "proposal retains ordered lanes, boss phases, and training fields");
}

void test_negative_controls(const std::filesystem::path& file, const std::vector<std::byte>& fixture) {
  BindingProposalV1 proposal{};
  ReceiptV1 receipt{};
  std::array<std::byte, kMaximumStringBytes> scratch{};
  auto malformed = fixture;
  malformed.resize(119U);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::Truncated, "truncation rejects");
  malformed = fixture;
  malformed.back() ^= std::byte{1U};
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::DigestMismatch, "transport tamper rejects");
  malformed = fixture;
  malformed[0] = std::byte{0U};
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::BadMagic, "magic rejects");
  malformed = fixture;
  malformed[4] = std::byte{2U};
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::UnsupportedVersion, "unknown MSV2 version rejects");
  malformed = fixture;
  malformed[6] = std::byte{1U};
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::UnsupportedSchema, "v1 schema rejects");
  malformed = fixture;
  malformed[8] = std::byte{1U};
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::UnsupportedProfileGeneration, "profile generation rejects");
  malformed = fixture;
  malformed[12] = std::byte{0xffU};
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::InvalidLength, "oversized payload length rejects");
  malformed.assign(256U * 1024U + 1U, std::byte{0U});
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::InputTooLarge, "input cap rejects before parsing");

  const auto offsets = payload_offsets(fixture);
  malformed = fixture;
  malformed[offsets.strings[0]] = std::byte{0xffU};
  write_bytes(file, malformed); resign_with_node(file); malformed = read_bytes(file);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::InvalidUtf8, "invalid UTF-8 rejects after valid transport digest");
  malformed = fixture;
  std::size_t duplicate_source = 0U;
  std::size_t duplicate_target = 0U;
  bool found_equal_pair = false;
  for (std::size_t left = 0U; left < offsets.strings.size() && !found_equal_pair; ++left) {
    for (std::size_t right = left + 1U; right < offsets.strings.size(); ++right) {
      if (u16(malformed, offsets.strings[left] - 2U) == u16(malformed, offsets.strings[right] - 2U)) {
        duplicate_source = left;
        duplicate_target = right;
        found_equal_pair = true;
        break;
      }
    }
  }
  expect(found_equal_pair, "fixture contains an equal-length string pair for duplicate test");
  const auto duplicate_length = u16(malformed, offsets.strings[duplicate_source] - 2U);
  for (std::size_t index = 0U; index < duplicate_length; ++index) malformed[offsets.strings[duplicate_target] + index] = malformed[offsets.strings[duplicate_source] + index];
  write_bytes(file, malformed); resign_with_node(file); malformed = read_bytes(file);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::UnsortedOrDuplicateStrings, "duplicate string table rejects");
  malformed = fixture;
  std::array<std::byte, 6U> first_reference{};
  for (std::size_t index = 0U; index < first_reference.size(); ++index) first_reference[index] = malformed[offsets.refs + index];
  for (std::size_t index = 0U; index < first_reference.size(); ++index) malformed[offsets.refs + index] = malformed[offsets.refs + 6U + index];
  for (std::size_t index = 0U; index < first_reference.size(); ++index) malformed[offsets.refs + 6U + index] = first_reference[index];
  write_bytes(file, malformed); resign_with_node(file); malformed = read_bytes(file);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::UnsortedOrDuplicateReferences, "reference ordering rejects");
  malformed = fixture;
  for (std::size_t index = 0U; index < 6U; ++index) malformed[offsets.refs + 6U + index] = malformed[offsets.refs + index];
  write_bytes(file, malformed); resign_with_node(file); malformed = read_bytes(file);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::UnsortedOrDuplicateReferences, "duplicate reference table rejects");
  malformed = fixture;
  put_u16(malformed, offsets.refs, u16(malformed, 120U));
  write_bytes(file, malformed); resign_with_node(file); malformed = read_bytes(file);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::InvalidStringIndex, "out-of-range reference index rejects");
  malformed = fixture;
  put_u16(malformed, 120U, static_cast<std::uint16_t>(u16(malformed, 120U) - 1U));
  write_bytes(file, malformed); resign_with_node(file); malformed = read_bytes(file);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::CountLimitExceeded, "payload/header count mismatch rejects");
  malformed = fixture;
  malformed.push_back(std::byte{0U});
  malformed[12] = static_cast<std::byte>(std::to_integer<std::uint8_t>(malformed[12]) + 1U);
  write_bytes(file, malformed); resign_with_node(file); malformed = read_bytes(file);
  expect(read(malformed, proposal, receipt, scratch) == ReadStatusV1::TrailingData, "zero trailing payload bytes are required");
  std::array<std::byte, 1U> too_small{};
  expect(read_mixed_seven_v1(fixture, too_small, proposal, receipt).status == ReadStatusV1::ScratchTooSmall,
         "caller-owned scratch capacity is enforced");
}

void test_cancellation_is_atomic(const std::vector<std::byte>& fixture) {
  BindingProposalV1 proposal{};
  ReceiptV1 receipt{};
  std::array<std::byte, kMaximumStringBytes> scratch{};
  expect(read(fixture, proposal, receipt, scratch) == ReadStatusV1::Valid, "baseline for cancellation");
  const auto original_strings = proposal.string_count;
  const auto original_digest = receipt.transport_sha256;
  ReadOptionsV1 options{.cancellation = always_cancel};
  expect(read(fixture, proposal, receipt, scratch, options) == ReadStatusV1::Cancelled, "cancelled parsing reports cancellation");
  expect(proposal.string_count == original_strings && receipt.transport_sha256 == original_digest,
         "cancellation leaves proposal and receipt untouched");
}

}  // namespace

int main() {
  const auto file = std::filesystem::temp_directory_path() / "latticewake-mixed-seven-reader-v1-test.msv";
  const auto fixture = cooked_fixture(file);
  test_valid_round_trip(fixture);
  test_negative_controls(file, fixture);
  test_cancellation_is_atomic(fixture);
  std::error_code ignored{};
  std::filesystem::remove(file, ignored);
  std::cout << "mixed_seven_reader_v1_test passed\n";
  return 0;
}
