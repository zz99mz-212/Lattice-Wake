#include "content/enemy_codex/v1/enemy_champion_codex_reader_v1.hpp"

#include <algorithm>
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
namespace codex = latticewake::content::enemy_codex::v1;
[[noreturn]] void fail(const char* message) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
void expect(bool value, const char* message) { if (!value) fail(message); }
std::vector<std::byte> bytes(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary); expect(static_cast<bool>(input), "fixture opens");
  std::vector<char> raw((std::istreambuf_iterator<char>(input)), {}); std::vector<std::byte> output(raw.size());
  for (std::size_t i = 0U; i < raw.size(); ++i) output[i] = static_cast<std::byte>(static_cast<unsigned char>(raw[i]));
  return output;
}
std::uint8_t hex(char value) {
  if (value >= '0' && value <= '9') return static_cast<std::uint8_t>(value - '0');
  if (value >= 'a' && value <= 'f') return static_cast<std::uint8_t>(10 + value - 'a');
  fail("receipt SHA is lowercase hexadecimal");
}
codex::DigestV1 receipt_digest(const std::filesystem::path& receipt) {
  std::ifstream input(receipt); expect(static_cast<bool>(input), "receipt opens"); std::string text((std::istreambuf_iterator<char>(input)), {});
  const std::string key = "\"cooked_sha256\":\""; const auto at = text.find(key); expect(at != std::string::npos && at + key.size() + 64U <= text.size(), "receipt carries cooked SHA-256");
  codex::DigestV1 digest{}; for (std::size_t i = 0U; i < digest.bytes.size(); ++i) digest.bytes[i] = static_cast<std::uint8_t>((hex(text[at + key.size() + i * 2U]) << 4U) | hex(text[at + key.size() + i * 2U + 1U])); return digest;
}
codex::DigestV1 digest_for_file(const std::filesystem::path& input_path, const std::filesystem::path& digest_path) {
  const std::string command = "node -e \"const fs=require('fs'),c=require('crypto');fs.writeFileSync(process.argv[2], '\\\"cooked_sha256\\\":\\\"'+c.createHash('sha256').update(fs.readFileSync(process.argv[1])).digest('hex')+'\\\"');\" " + input_path.string() + " " + digest_path.string();
  expect(std::system(command.c_str()) == 0, "Node writes a controlled hostile-artifact digest"); return receipt_digest(digest_path);
}
std::vector<std::byte> cook(const std::filesystem::path& cooked, const std::filesystem::path& receipt) {
  const std::string command = "node tools/content/enemy-champion-codex-v1-cooker.mjs data/content/v3/enemy_champion_codex/catalog.json data/content/v3/enemy_champion_codex/localization/en-US.json " + cooked.string() + " " + receipt.string();
  expect(std::system(command.c_str()) == 0, "Node cooker writes current deterministic review artifact"); return bytes(cooked);
}
std::vector<std::byte> cook_escaped_origin(const std::filesystem::path& cooked, const std::filesystem::path& receipt) {
  const std::string command = "node --input-type=module -e \"import fs from 'node:fs';import {cookEnemyChampionCodex} from './tools/content/enemy-champion-codex-v1-cooker.mjs';const catalog=JSON.parse(fs.readFileSync('data/content/v3/enemy_champion_codex/catalog.json','utf8'));const localization=JSON.parse(fs.readFileSync('data/content/v3/enemy_champion_codex/localization/en-US.json','utf8'));catalog.champions[0].origin+=' \\\"review quote\\\"';const result=cookEnemyChampionCodex({catalog,localization});fs.writeFileSync(process.argv[1],result.bytes);fs.writeFileSync(process.argv[2],JSON.stringify(result.receipt));\" " + cooked.string() + " " + receipt.string();
  expect(std::system(command.c_str()) == 0, "Node cooker accepts and escapes a valid quoted origin"); return bytes(cooked);
}
std::vector<std::byte> malformed_kit_slot(const std::filesystem::path& source, const std::filesystem::path& output) {
  const std::string command = "node -e \"const fs=require('fs');const value=JSON.parse(fs.readFileSync(process.argv[1]));value.catalog.champions.find((entry)=>entry.id==='champion.vesa-hinge').kit.W=true;fs.writeFileSync(process.argv[2],JSON.stringify(value));\" " + source.string() + " " + output.string();
  expect(std::system(command.c_str()) == 0, "controlled malformed kit payload is written"); return bytes(output);
}
bool cancelled(void*) noexcept { return true; }
struct Output final { codex::ProposalV1 proposal{}; codex::ReceiptV1 receipt{}; std::array<std::byte, codex::kMaximumScratchBytes> scratch{}; };
void atomic_rejection(const std::vector<std::byte>& input, const codex::DigestV1& digest, codex::ReadStatusV1 expected) {
  Output output{}; output.proposal.record_count = 491U; output.receipt.input_bytes = 0xdecafbadU; const auto proposal_before = output.proposal; const auto receipt_before = output.receipt;
  const codex::ReadOptionsV1 options{.expected_cooked_sha256 = &digest}; const auto result = codex::read_enemy_champion_codex_v1(input, output.scratch, output.proposal, output.receipt, options);
  expect(result.status == expected, "negative control rejects with its typed status"); expect(std::memcmp(&output.proposal, &proposal_before, sizeof(output.proposal)) == 0 && std::memcmp(&output.receipt, &receipt_before, sizeof(output.receipt)) == 0, "proposal and receipt commit atomically");
}
}  // namespace

int main() {
  const auto base = std::filesystem::temp_directory_path() / "latticewake-enemy-champion-codex-v1";
  const auto cooked = base.string() + ".json"; const auto receipt = base.string() + ".receipt.json";
  const auto input = cook(cooked, receipt); const auto digest = receipt_digest(receipt); Output output{};
  const codex::ReadOptionsV1 options{.expected_cooked_sha256 = &digest}; const auto valid = codex::read_enemy_champion_codex_v1(input, output.scratch, output.proposal, output.receipt, options);
  if (valid.status != codex::ReadStatusV1::Valid) {
    std::cerr << "reader status=" << static_cast<int>(valid.status) << " work=" << valid.work_units << '\n';
    fail("runtime-cooked deterministic proposal validates");
  }
  expect(!output.proposal.runtime_authority && output.proposal.proposal_only && output.proposal.continuation_required_for_more_content && !output.receipt.runtime_authority && output.receipt.champion_count == 13U && output.receipt.echo_type_count == 3U && output.receipt.boss_count == 3U && output.receipt.faction_count == 6U && output.receipt.tell_count == 8U, "receipt retains non-authoritative one-page roster facts");
  std::size_t champions=0U, echoes=0U, bosses=0U, components=0U, phases=0U, factions=0U, tells=0U, kits=0U, prohibitions=0U, counterplay=0U, evidence=0U;
  for (std::size_t i = 0U; i < output.proposal.record_count; ++i) { const auto& record = output.proposal.records[i]; if (record.category == codex::RecordCategoryV1::BossComponent || record.category == codex::RecordCategoryV1::BossPhase) expect(record.owner < output.proposal.record_count && output.proposal.records[record.owner].category == codex::RecordCategoryV1::Boss, "boss children retain their typed Boss owner"); switch (record.category) { case codex::RecordCategoryV1::Champion: ++champions; break; case codex::RecordCategoryV1::EchoType: ++echoes; break; case codex::RecordCategoryV1::Boss: ++bosses; break; case codex::RecordCategoryV1::BossComponent: ++components; break; case codex::RecordCategoryV1::BossPhase: ++phases; break; case codex::RecordCategoryV1::Faction: ++factions; break; case codex::RecordCategoryV1::AccessibleTell: ++tells; break; case codex::RecordCategoryV1::KitAction: ++kits; break; case codex::RecordCategoryV1::ObservationProhibition: ++prohibitions; break; case codex::RecordCategoryV1::Counterplay: ++counterplay; break; case codex::RecordCategoryV1::NarrativeEvidence: ++evidence; break; } }
  expect(champions == 13U && echoes == 3U && bosses == 3U && components >= 9U && phases >= 6U && factions == 6U && tells == 8U && kits == 114U && prohibitions >= 38U && counterplay >= 38U && evidence >= 4U, "typed proposal preserves enemy, Echo, boss, faction, kit, tell, counterplay, observation, and lore evidence identities");
  auto altered = input; altered[1U] ^= std::byte{1U}; atomic_rejection(altered, digest, codex::ReadStatusV1::DigestMismatch);
  auto authority_claim = input; const std::string needle = "proposal-only"; const auto authority_offset = std::search(authority_claim.begin(), authority_claim.end(), reinterpret_cast<const std::byte*>(needle.data()), reinterpret_cast<const std::byte*>(needle.data()) + needle.size()); expect(authority_offset != authority_claim.end(), "cooked proposal-only marker exists"); const auto marker_offset = static_cast<std::size_t>(authority_offset - authority_claim.begin()); authority_claim[marker_offset + 8U] = std::byte{'x'};
  const auto hostile_path = base.string() + ".hostile.json"; const auto hostile_digest_path = base.string() + ".hostile.digest.json"; { std::ofstream hostile(hostile_path, std::ios::binary); for (const auto byte : authority_claim) hostile.put(static_cast<char>(std::to_integer<unsigned char>(byte))); }
  atomic_rejection(authority_claim, digest_for_file(hostile_path, hostile_digest_path), codex::ReadStatusV1::SchemaMismatch);
  std::string duplicate_text(reinterpret_cast<const char*>(input.data()), input.size()); const std::string old_id = "faction.ember-archive", duplicate_id = "faction.gloam-concord"; for (std::size_t at = 0U; (at = duplicate_text.find(old_id, at)) != std::string::npos; at += duplicate_id.size()) duplicate_text.replace(at, old_id.size(), duplicate_id); std::vector<std::byte> duplicate(duplicate_text.size()); for (std::size_t i = 0U; i < duplicate.size(); ++i) duplicate[i] = static_cast<std::byte>(static_cast<unsigned char>(duplicate_text[i])); const auto duplicate_path = base.string() + ".duplicate.json"; const auto duplicate_digest_path = base.string() + ".duplicate.digest.json"; { std::ofstream hostile(duplicate_path, std::ios::binary); hostile.write(duplicate_text.data(), static_cast<std::streamsize>(duplicate_text.size())); } atomic_rejection(duplicate, digest_for_file(duplicate_path, duplicate_digest_path), codex::ReadStatusV1::SchemaMismatch);
  std::string missing_id_text(reinterpret_cast<const char*>(input.data()), input.size()); const std::string id_key = "\"id\":\"champion.vesa-hinge\""; const auto id_key_offset = missing_id_text.find(id_key); expect(id_key_offset != std::string::npos, "champion id key exists for malformed-schema control"); missing_id_text[id_key_offset + 2U] = 'x'; std::vector<std::byte> missing_id(missing_id_text.size()); for (std::size_t i = 0U; i < missing_id.size(); ++i) missing_id[i] = static_cast<std::byte>(static_cast<unsigned char>(missing_id_text[i])); const auto missing_id_path = base.string() + ".missing-id.json"; const auto missing_id_digest_path = base.string() + ".missing-id.digest.json"; { std::ofstream hostile(missing_id_path, std::ios::binary); hostile.write(missing_id_text.data(), static_cast<std::streamsize>(missing_id_text.size())); } atomic_rejection(missing_id, digest_for_file(missing_id_path, missing_id_digest_path), codex::ReadStatusV1::SchemaMismatch);
  const auto malformed_kit_path = base.string() + ".malformed-kit.json"; const auto malformed_kit_digest_path = base.string() + ".malformed-kit.digest.json"; const auto malformed_kit = malformed_kit_slot(cooked, malformed_kit_path); atomic_rejection(malformed_kit, digest_for_file(malformed_kit_path, malformed_kit_digest_path), codex::ReadStatusV1::SchemaMismatch);
  const auto escaped_path = base.string() + ".escaped.json"; const auto escaped_receipt = base.string() + ".escaped.receipt.json"; const auto escaped = cook_escaped_origin(escaped_path, escaped_receipt); const auto escaped_digest = receipt_digest(escaped_receipt); Output escaped_output{}; const auto escaped_options = codex::ReadOptionsV1{.expected_cooked_sha256 = &escaped_digest}; expect(codex::read_enemy_champion_codex_v1(escaped, escaped_output.scratch, escaped_output.proposal, escaped_output.receipt, escaped_options).status == codex::ReadStatusV1::Valid, "Node-cooked JSON escapes decode into the bounded copied proposal");
  Output no_digest{}; expect(codex::read_enemy_champion_codex_v1(input, no_digest.scratch, no_digest.proposal, no_digest.receipt).status == codex::ReadStatusV1::DigestRequired, "unbound cooked JSON has no admission path");
  Output cancelled_output{}; cancelled_output.proposal.record_count = 7U; const auto before = cancelled_output.proposal; const codex::ReadOptionsV1 cancelled_options{.expected_cooked_sha256 = &digest, .cancellation = cancelled}; expect(codex::read_enemy_champion_codex_v1(input, cancelled_output.scratch, cancelled_output.proposal, cancelled_output.receipt, cancelled_options).status == codex::ReadStatusV1::Cancelled && std::memcmp(&before, &cancelled_output.proposal, sizeof(before)) == 0, "cancellation is atomic");
  std::error_code ignored{}; std::filesystem::remove(cooked, ignored); std::filesystem::remove(receipt, ignored); std::filesystem::remove(hostile_path, ignored); std::filesystem::remove(hostile_digest_path, ignored); std::filesystem::remove(duplicate_path, ignored); std::filesystem::remove(duplicate_digest_path, ignored); std::filesystem::remove(missing_id_path, ignored); std::filesystem::remove(missing_id_digest_path, ignored); std::filesystem::remove(malformed_kit_path, ignored); std::filesystem::remove(malformed_kit_digest_path, ignored); std::filesystem::remove(escaped_path, ignored); std::filesystem::remove(escaped_receipt, ignored); std::cout << "enemy_champion_codex_reader_v1_test passed\n";
}
