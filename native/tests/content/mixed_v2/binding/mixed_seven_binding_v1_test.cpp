#include "content/mixed_v2/binding/mixed_seven_binding_v1.hpp"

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

namespace mixed = latticewake::content::mixed_v2;
namespace binding = latticewake::content::mixed_v2::binding;

[[noreturn]] void fail(const char* message) {
  std::cerr << "FAIL: " << message << '\n';
  std::exit(1);
}

void expect(const bool condition, const char* message) {
  if (!condition) fail(message);
}

std::vector<std::byte> read_bytes(const std::filesystem::path& file) {
  std::ifstream input(file, std::ios::binary);
  expect(static_cast<bool>(input), "fixture opens");
  std::vector<char> chars((std::istreambuf_iterator<char>(input)), {});
  std::vector<std::byte> bytes(chars.size());
  for (std::size_t index = 0U; index < chars.size(); ++index) {
    bytes[index] = static_cast<std::byte>(static_cast<unsigned char>(chars[index]));
  }
  return bytes;
}

std::vector<std::byte> cooked_fixture(const std::filesystem::path& file) {
  const std::string command =
      "node --input-type=module -e \"import fs from 'node:fs';import {cookMixedSeven} from './tools/content/mixed-seven-v2-cooker.mjs';const c=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/catalog.json');const l=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/localization/en-US.json');fs.writeFileSync(process.argv[1],cookMixedSeven({catalogBytes:c,localizationBytes:l}).bytes);\" " +
      file.string();
  expect(std::system(command.c_str()) == 0, "fixture cooker succeeds");
  return read_bytes(file);
}

struct Source final {
  mixed::BindingProposalV1 proposal{};
  mixed::ReceiptV1 receipt{};
  std::array<std::byte, mixed::kMaximumStringBytes> scratch{};
};

Source source(const std::vector<std::byte>& fixture) {
  Source value{};
  const auto result = mixed::read_mixed_seven_v1(fixture, value.scratch, value.proposal, value.receipt);
  expect(result.status == mixed::ReadStatusV1::Valid, "reader produces authoring proposal");
  return value;
}

std::uint16_t index_of(const Source& value, const std::string_view needle) {
  for (std::uint16_t index = 0U; index < value.proposal.string_count; ++index) {
    if (mixed::string_view(value.proposal, value.scratch, index) == needle) return index;
  }
  fail("string exists in fixture");
}

mixed::RecordProposalV1& record(Source& value, const std::string_view category,
                                const std::string_view id) {
  for (std::size_t index = 0U; index < value.proposal.record_count; ++index) {
    auto& candidate = value.proposal.records[index];
    if (mixed::string_view(value.proposal, value.scratch, candidate.category) == category &&
        mixed::string_view(value.proposal, value.scratch, candidate.id) == id) return candidate;
  }
  fail("record exists in fixture");
}

mixed::FieldProposalV1& field_proposal(Source& value, mixed::RecordProposalV1& record_value,
                                       const std::string_view key) {
  for (std::size_t index = 0U; index < record_value.field_count; ++index) {
    auto& candidate = value.proposal.fields[record_value.first_field + index];
    if (mixed::string_view(value.proposal, value.scratch, candidate.key) == key) return candidate;
  }
  fail("field exists in fixture");
}

std::uint16_t& field(Source& value, mixed::RecordProposalV1& record_value,
                     const std::string_view key) {
  return field_proposal(value, record_value, key).value;
}

mixed::ReferenceProposalV1& reference(Source& value, const std::string_view from,
                                      const std::string_view kind,
                                      const std::string_view target) {
  for (std::size_t index = 0U; index < value.proposal.reference_count; ++index) {
    auto& candidate = value.proposal.references[index];
    if (mixed::string_view(value.proposal, value.scratch, candidate.from) == from &&
        mixed::string_view(value.proposal, value.scratch, candidate.kind) == kind &&
        mixed::string_view(value.proposal, value.scratch, candidate.target) == target) return candidate;
  }
  fail("reference exists in fixture");
}

binding::MixedSevenBindingStatusV1 bind(const Source& value,
                                        binding::MixedSevenBindingProposalV1& proposal,
                                        binding::MixedSevenBindingReceiptV1& receipt,
                                        binding::MixedSevenBindingOptionsV1 options = {}) {
  return binding::bind_mixed_seven_v1(value.proposal, value.receipt, value.scratch, proposal, receipt, options).status;
}

void expect_rejection_unchanged(const Source& value, const binding::MixedSevenBindingStatusV1 expected,
                                const char* message) {
  binding::MixedSevenBindingProposalV1 output{};
  binding::MixedSevenBindingReceiptV1 receipt{};
  output.catalog_generation = 0x5a5aU;
  output.embodiment_request_count = 6U;
  output.lanes[3].content_identity.string_index = 37U;
  receipt.catalog_generation = 0xa5a5U;
  receipt.work_units = 0x01020304U;
  const auto output_before = output;
  const auto receipt_before = receipt;
  expect(bind(value, output, receipt) == expected, message);
  expect(std::memcmp(&output, &output_before, sizeof(output)) == 0 &&
             std::memcmp(&receipt, &receipt_before, sizeof(receipt)) == 0,
         "failed binding is atomic");
}

bool always_cancel(void*) noexcept { return true; }

void valid_binding(const std::vector<std::byte>& fixture) {
  const auto value = source(fixture);
  binding::MixedSevenBindingProposalV1 output{};
  binding::MixedSevenBindingReceiptV1 receipt{};
  expect(bind(value, output, receipt) == binding::MixedSevenBindingStatusV1::Ready,
         "valid reader proposal binds");
  expect(!receipt.runtime_authority && receipt.active_lane_count == 7U &&
             receipt.catalog_generation == 2U && receipt.work_units > 0U &&
             output.embodiment_request_count == 5U,
         "binding remains authoring-only and exposes five actor adapter requests");
  expect(mixed::string_view(value.proposal, value.scratch, output.lanes[0].faction_identity.string_index) ==
             "faction.route-song" &&
             mixed::string_view(value.proposal, value.scratch, output.lanes[3].faction_identity.string_index) ==
                 "faction.prism-court" &&
             mixed::string_view(value.proposal, value.scratch, output.lanes[6].faction_identity.string_index) ==
                 "faction.foldwardens",
         "every active lane retains its own faction identity");
  expect(output.lanes[5].boss_parent_identity.string_index != 0U &&
             output.lanes[5].tell_count == 1U && output.lanes[6].tell_count == 1U &&
             output.lanes[7].active == 0U,
         "boss components retain parent/action/tell facts and lane seven stays reserved");
  expect(output.embodiment_requests[0].actor_identity == output.lanes[0].content_identity &&
             output.embodiment_requests[0].content_head_identity.string_index != 0U,
         "adapter requests describe generation inputs without creating actors");
}

void negative_controls(const std::vector<std::byte>& fixture) {
  auto value = source(fixture);
  auto& roster = record(value, "encounter_roster", "encounter.d4.counterfold-judge");
  field_proposal(value, roster, ".0.lane").key = index_of(value, ".0.role");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::MissingLane,
                             "missing roster lane rejects");

  value = source(fixture);
  auto& duplicate_roster = record(value, "encounter_roster", "encounter.d4.counterfold-judge");
  field(value, duplicate_roster, ".1.lane") = index_of(value, "0");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::DuplicateLane,
                             "duplicate roster lane rejects");

  value = source(fixture);
  auto& wrong_roster = record(value, "encounter_roster", "encounter.d4.counterfold-judge");
  field(value, wrong_roster, ".1.lane") = index_of(value, "active");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::WrongLane,
                             "wrong lane value rejects");

  value = source(fixture);
  auto& alias_roster = record(value, "encounter_roster", "encounter.d4.counterfold-judge");
  field(value, alias_roster, ".1.actor_id") = index_of(value, "actor.pathfinder");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::IdentityAlias,
                             "identity alias rejects");

  value = source(fixture);
  auto& pathfinder = record(value, "actors", "actor.pathfinder");
  field(value, pathfinder, "faction_id") = index_of(value, "faction.foldwardens");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::FactionLaundering,
                             "shared-faction laundering rejects");

  value = source(fixture);
  reference(value, "actor.pathfinder", "tell", "tell.spectral-strike").target =
      index_of(value, "tell.route-pulse");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::UnboundReference,
                             "unbound typed tell reference rejects");

  value = source(fixture);
  auto& boss = record(value, "bosses", "boss.counterfold.judge");
  field(value, boss, "parent_encounter_id") = index_of(value, "profile.d4.mixed-seven");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::InvalidBossParent,
                             "boss parent rejects");

  value = source(fixture);
  auto& component_boss = record(value, "bosses", "boss.counterfold.judge");
  field(value, component_boss, "components.0.id") = index_of(value, "boss-component.judge.return-ward");
  expect_rejection_unchanged(value, binding::MixedSevenBindingStatusV1::InvalidBossComponent,
                             "boss components reject");
}

void cancellation_is_atomic(const std::vector<std::byte>& fixture) {
  const auto value = source(fixture);
  binding::MixedSevenBindingProposalV1 output{};
  binding::MixedSevenBindingReceiptV1 receipt{};
  expect(bind(value, output, receipt) == binding::MixedSevenBindingStatusV1::Ready,
         "baseline binding for cancellation");
  const auto output_before = output;
  const auto receipt_before = receipt;
  const binding::MixedSevenBindingOptionsV1 options{.cancellation = always_cancel};
  expect(bind(value, output, receipt, options) == binding::MixedSevenBindingStatusV1::Cancelled,
         "cancellation reports cancelled");
  expect(std::memcmp(&output, &output_before, sizeof(output)) == 0 &&
             std::memcmp(&receipt, &receipt_before, sizeof(receipt)) == 0,
         "cancellation leaves both output values intact");
}

}  // namespace

int main() {
  const auto file = std::filesystem::temp_directory_path() / "latticewake-mixed-seven-binding-v1-test.msv";
  const auto fixture = cooked_fixture(file);
  valid_binding(fixture);
  negative_controls(fixture);
  cancellation_is_atomic(fixture);
  std::error_code ignored{};
  std::filesystem::remove(file, ignored);
  std::cout << "mixed_seven_binding_v1_test passed\n";
  return 0;
}
