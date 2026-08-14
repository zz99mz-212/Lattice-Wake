#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "content/catalog/catalog.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "content/cooker/cooked_reader.hpp"

namespace {

using namespace latticewake::content;
constexpr std::uint64_t kFixtureDigest = 7555807121937391451ULL;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

std::vector<std::byte> fixture_bytes() {
  catalog::Catalog admitted{};
  expect(catalog::admit(catalog::make_d4_fixture(), admitted) == catalog::AdmissionStatus::Valid,
         "fixture admits before reader test");
  catalog::CanonicalBytes canonical{};
  expect(catalog::encode_canonical(admitted, canonical) == catalog::AdmissionStatus::Valid,
         "fixture encodes before reader test");
  return {canonical.bytes.begin(), canonical.bytes.begin() + canonical.size};
}

std::size_t skip_text(std::span<const std::byte> bytes, std::size_t cursor) {
  if (cursor >= bytes.size()) return bytes.size();
  return cursor + 1U + std::to_integer<std::uint8_t>(bytes[cursor]);
}

std::size_t entry_count_offset(std::span<const std::byte> bytes) {
  std::size_t cursor = 4U + 2U + 4U + 4U + 8U;
  for (int index = 0; index < 3; ++index) cursor = skip_text(bytes, cursor);
  cursor += 1U;
  for (int index = 0; index < 4 + 6; ++index) cursor = skip_text(bytes, cursor);
  cursor += 6U;
  return cursor;
}

std::vector<std::pair<std::size_t, std::size_t>> entry_ranges(std::span<const std::byte> bytes) {
  const auto count_offset = entry_count_offset(bytes);
  const auto count = std::to_integer<std::uint8_t>(bytes[count_offset]);
  std::size_t cursor = count_offset + 1U;
  std::vector<std::pair<std::size_t, std::size_t>> ranges;
  for (std::size_t entry = 0; entry < count; ++entry) {
    const auto start = cursor;
    cursor += 1U + 4U;
    cursor = skip_text(bytes, cursor);
    cursor = skip_text(bytes, cursor);
    const auto references = std::to_integer<std::uint8_t>(bytes[cursor++]);
    for (std::size_t reference = 0; reference < references; ++reference) {
      cursor += 1U;
      cursor = skip_text(bytes, cursor);
    }
    ranges.emplace_back(start, cursor);
  }
  return ranges;
}

void expect_reject_unchanged(std::span<const std::byte> bytes, cooker::ReadStatus status,
                             std::string_view message) {
  auto prior_cooked = catalog::make_d4_fixture();
  (void)catalog::set_text(prior_cooked.header.catalog_id, "catalog.sentinel");
  catalog::Catalog prior_admitted{};
  expect(catalog::admit(catalog::make_d4_fixture(), prior_admitted) == catalog::AdmissionStatus::Valid,
         "sentinel admitted catalog initializes");
  const auto result = cooker::read_ltc1(bytes, kFixtureDigest, prior_cooked, prior_admitted);
  expect(result.status == status, message);
  expect(prior_cooked.header.catalog_id.view() == "catalog.sentinel",
         "failed read preserves caller cooked output");
  expect(prior_admitted.header.catalog_id.view() == "catalog.slice-d4.1",
         "failed read preserves caller admitted output");
}

void test_round_trip() {
  const auto bytes = fixture_bytes();
  catalog::CookedCatalog cooked{};
  catalog::Catalog admitted{};
  const auto result = cooker::read_ltc1(bytes, kFixtureDigest, cooked, admitted);
  expect(result.status == cooker::ReadStatus::Valid &&
             result.admission_status == catalog::AdmissionStatus::Valid,
         "canonical LTC1 fixture reads and admits");
  expect(result.canonical_digest == kFixtureDigest,
         "reader reports exact existing canonical identity vector");
  expect(cooked.entry_count == 67U && admitted.entry_count == 67U,
         "reader reproduces all current D4 entries");
  expect(catalog::find(admitted, catalog::EntryCategory::Champion, "champion.pathfinder") != nullptr,
         "reader output serves the existing native consumer lookup");
  catalog::CanonicalBytes round_trip{};
  expect(catalog::encode_canonical(admitted, round_trip) == catalog::AdmissionStatus::Valid &&
             round_trip.size == bytes.size() &&
             std::equal(round_trip.bytes.begin(), round_trip.bytes.begin() + round_trip.size, bytes.begin()),
         "reader round trip preserves every cooked byte");
}

void test_receipt_identity_rejection() {
  const auto bytes = fixture_bytes();
  auto prior_cooked = catalog::make_d4_fixture();
  catalog::Catalog prior_admitted{};
  expect(catalog::admit(catalog::make_d4_fixture(), prior_admitted) == catalog::AdmissionStatus::Valid,
         "digest sentinel admitted catalog initializes");
  const auto result = cooker::read_ltc1(bytes, kFixtureDigest ^ 1U, prior_cooked, prior_admitted);
  expect(result.status == cooker::ReadStatus::DigestMismatch,
         "receipt identity mismatch rejects after full canonical validation");
  expect(prior_cooked.entry_count == 67U && prior_admitted.entry_count == 67U,
         "digest mismatch preserves caller outputs");
}

void test_external_cooker_output(const char* file) {
  std::ifstream input(file, std::ios::binary);
  const std::vector<char> characters{std::istreambuf_iterator<char>(input),
                                     std::istreambuf_iterator<char>()};
  expect(input.is_open() && !characters.empty(), "external cooker object reads as a nonempty binary file");
  std::vector<std::byte> bytes;
  bytes.reserve(characters.size());
  std::transform(characters.begin(), characters.end(), std::back_inserter(bytes),
                 [](char value) { return static_cast<std::byte>(static_cast<unsigned char>(value)); });
  const auto expected = fixture_bytes();
  expect(bytes == expected, "Node cooker output equals the complete existing native canonical vector");
  catalog::CookedCatalog cooked{};
  catalog::Catalog admitted{};
  expect(cooker::read_ltc1(bytes, kFixtureDigest, cooked, admitted).status == cooker::ReadStatus::Valid,
         "native reader admits the actual Node cooker output");
}

void test_structural_rejections() {
  const auto good = fixture_bytes();
  expect_reject_unchanged({}, cooker::ReadStatus::EmptyInput, "empty input rejects");
  std::vector<std::byte> oversized(catalog::kMaximumCanonicalBytes + 1U);
  expect_reject_unchanged(oversized, cooker::ReadStatus::InputTooLarge, "oversized input rejects before parsing");
  expect_reject_unchanged(std::span<const std::byte>(good).first(3U), cooker::ReadStatus::Truncated,
                          "truncated magic rejects");
  expect_reject_unchanged(std::span<const std::byte>(good).first(good.size() - 1U),
                          cooker::ReadStatus::Truncated, "truncated final reference rejects");

  auto bad_magic = good;
  bad_magic[0] ^= std::byte{1U};
  expect_reject_unchanged(bad_magic, cooker::ReadStatus::BadMagic, "unknown magic rejects");

  auto version = good;
  version[4] = std::byte{2U};
  expect_reject_unchanged(version, cooker::ReadStatus::UnsupportedEncodingVersion,
                          "unknown encoding version rejects");

  auto trailing = good;
  trailing.push_back(std::byte{0U});
  expect_reject_unchanged(trailing, cooker::ReadStatus::TrailingData,
                          "dirty trailing byte rejects rather than being ignored");

  const auto count_offset = entry_count_offset(good);
  auto count_bomb = good;
  count_bomb[count_offset] = std::byte{97U};
  expect_reject_unchanged(count_bomb, cooker::ReadStatus::CountLimitExceeded,
                          "entry count bomb rejects before entry loop");

  auto dirty_boolean = good;
  dirty_boolean[count_offset - 1U] = std::byte{2U};
  expect_reject_unchanged(dirty_boolean, cooker::ReadStatus::MalformedField,
                          "noncanonical boolean byte rejects");
}

void test_semantic_and_canonical_rejections() {
  const auto good = fixture_bytes();
  const auto count_offset = entry_count_offset(good);
  const auto first_entry = count_offset + 1U;

  auto category = good;
  category[first_entry] = std::byte{0xffU};
  expect_reject_unchanged(category, cooker::ReadStatus::UnknownCategory,
                          "unknown entry category rejects");

  auto semantic = good;
  semantic[first_entry + 4U] |= std::byte{0x80U};
  expect_reject_unchanged(semantic, cooker::ReadStatus::UnknownSemantic,
                          "unknown semantic bit rejects");

  auto malformed_identity = good;
  const auto first_id_size = first_entry + 1U + 4U;
  const auto first_id = first_id_size + 1U;
  malformed_identity[first_id] = std::byte{'A'};
  expect_reject_unchanged(malformed_identity, cooker::ReadStatus::AdmissionRejected,
                          "malformed stable identity rejects through admission");

  auto broken_parent = good;
  broken_parent[6] = std::byte{2U};
  expect_reject_unchanged(broken_parent, cooker::ReadStatus::AdmissionRejected,
                          "generation without an immediate parent rejects");

  const auto ranges = entry_ranges(good);
  expect(ranges.size() == 67U, "test parser locates every encoded entry");
  auto reordered = good;
  const auto [first_start, first_end] = ranges[0];
  const auto [second_start, second_end] = ranges[1];
  std::vector<std::byte> swapped;
  swapped.reserve(good.size());
  swapped.insert(swapped.end(), good.begin(), good.begin() + static_cast<std::ptrdiff_t>(first_start));
  swapped.insert(swapped.end(), good.begin() + static_cast<std::ptrdiff_t>(second_start),
                 good.begin() + static_cast<std::ptrdiff_t>(second_end));
  swapped.insert(swapped.end(), good.begin() + static_cast<std::ptrdiff_t>(first_start),
                 good.begin() + static_cast<std::ptrdiff_t>(first_end));
  swapped.insert(swapped.end(), good.begin() + static_cast<std::ptrdiff_t>(second_end), good.end());
  expect_reject_unchanged(swapped, cooker::ReadStatus::NonCanonicalEncoding,
                          "valid but reordered entry stream rejects as noncanonical");
}

}  // namespace

int main(int argc, char** argv) {
  test_round_trip();
  test_receipt_identity_rejection();
  test_structural_rejections();
  test_semantic_and_canonical_rejections();
  if (argc == 2) test_external_cooker_output(argv[1]);
  else expect(argc == 1, "test accepts at most one external cooked object path");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
