#include "content/roster_codex/v1/roster_codex_reader_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {
namespace codex = latticewake::content::roster_codex::v1;
[[noreturn]] void fail(const char* message) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
void expect(bool yes, const char* message) { if (!yes) fail(message); }
std::vector<std::byte> read_bytes(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  expect(static_cast<bool>(input), "cooked fixture opens");
  std::vector<char> chars((std::istreambuf_iterator<char>(input)), {});
  std::vector<std::byte> bytes(chars.size());
  for (std::size_t i = 0; i < chars.size(); ++i) bytes[i] = static_cast<std::byte>(static_cast<unsigned char>(chars[i]));
  return bytes;
}
std::vector<std::byte> cook_fixture(const std::filesystem::path& path) {
  const std::string command = "node --input-type=module -e \"import fs from 'node:fs';import {cookPaths} from './tools/content/roster-codex-v1-cooker.mjs';fs.writeFileSync(process.argv[1],cookPaths());\" " + path.string();
  expect(std::system(command.c_str()) == 0, "Node cooker creates golden transport");
  return read_bytes(path);
}
struct Output { codex::ProposalV1 proposal{}; codex::ReceiptV1 receipt{}; std::array<std::byte, codex::kMaximumScratchBytes> scratch{}; };
bool cancelled(void*) noexcept { return true; }
void expect_atomic_failure(const std::vector<std::byte>& bytes, codex::ReadStatusV1 expected) {
  Output output{};
  output.proposal.record_count = 97U;
  output.receipt.input_bytes = 0xdecafbadU;
  const auto before_proposal = output.proposal;
  const auto before_receipt = output.receipt;
  const auto result = codex::read_roster_codex_v1(bytes, output.scratch, output.proposal, output.receipt);
  expect(result.status == expected, "negative control returns expected status");
  expect(std::memcmp(&output.proposal, &before_proposal, sizeof(output.proposal)) == 0 &&
             std::memcmp(&output.receipt, &before_receipt, sizeof(output.receipt)) == 0,
         "rejection is atomic for proposal and receipt");
}
}  // namespace

int main() {
  const auto file = std::filesystem::temp_directory_path() / "latticewake-roster-codex-v1-test.lwrc";
  const auto bytes = cook_fixture(file);
  Output output{};
  const auto valid = codex::read_roster_codex_v1(bytes, output.scratch, output.proposal, output.receipt);
  expect(valid.status == codex::ReadStatusV1::Valid, "golden Node-cooked transport validates");
  expect(!output.proposal.runtime_authority && !output.receipt.runtime_authority && output.receipt.format_version == 1U &&
             output.receipt.header_bytes == 144U && output.receipt.semantic_bytes == 30709U && output.proposal.record_count > 90U &&
             output.proposal.field_count > 200U && output.receipt.work_units > 0U,
         "authoring receipt retains bounded non-authoritative typed proposal facts");
  bool champion = false, ability = false, boss_component = false, tell = false;
  for (std::size_t i = 0; i < output.proposal.record_count; ++i) {
    champion |= output.proposal.records[i].category == codex::RecordCategoryV1::Champion;
    ability |= output.proposal.records[i].category == codex::RecordCategoryV1::Ability;
    boss_component |= output.proposal.records[i].category == codex::RecordCategoryV1::BossComponent;
    tell |= output.proposal.records[i].category == codex::RecordCategoryV1::AccessibleTell;
  }
  expect(champion && ability && boss_component && tell, "proposal preserves future actor/ability/boss/tell binding categories");
  auto tampered = bytes; tampered[codex::kHeaderBytes + 31U] ^= std::byte{1U};
  expect_atomic_failure(tampered, codex::ReadStatusV1::DigestMismatch);
  auto flagged = bytes; flagged[12U] = std::byte{1U};
  expect_atomic_failure(flagged, codex::ReadStatusV1::InvalidHeader);
  auto trailing = bytes; trailing.push_back(std::byte{0U});
  expect_atomic_failure(trailing, codex::ReadStatusV1::InvalidLength);
  Output cancelled_output{};
  cancelled_output.proposal.record_count = 31U;
  const auto cancelled_before = cancelled_output.proposal;
  const codex::ReadOptionsV1 options{.cancellation = cancelled};
  expect(codex::read_roster_codex_v1(bytes, cancelled_output.scratch, cancelled_output.proposal, cancelled_output.receipt, options).status == codex::ReadStatusV1::Cancelled &&
             std::memcmp(&cancelled_output.proposal, &cancelled_before, sizeof(cancelled_before)) == 0,
         "cancellation is atomic");
  std::error_code ignored{};
  std::filesystem::remove(file, ignored);
  std::cout << "roster_codex_reader_v1_test passed\n";
}
