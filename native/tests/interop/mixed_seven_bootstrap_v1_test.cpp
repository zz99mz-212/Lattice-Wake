#include "arena/mixed_seven_bootstrap_v1.h"
#include "arena/mixed_seven_semantic_v1.h"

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

#include <sys/stat.h>
#include <unistd.h>

#include "content/mixed_v2/mixed_seven_reader_v1.hpp"
#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/tick/simulation.hpp"

namespace {

namespace mixed = latticewake::content::mixed_v2;
int failures = 0;

void expect(const bool value, const char* message) {
  if (!value) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}

std::vector<std::byte> read_file(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::vector<char> chars((std::istreambuf_iterator<char>(stream)), {});
  std::vector<std::byte> result(chars.size());
  for (std::size_t index = 0U; index < chars.size(); ++index) result[index] = static_cast<std::byte>(static_cast<unsigned char>(chars[index]));
  return result;
}

std::string hex(const mixed::DigestV1& digest) {
  constexpr char digits[] = "0123456789abcdef";
  std::string result;
  result.reserve(64U);
  for (const auto value : digest.bytes) { result.push_back(digits[value >> 4U]); result.push_back(digits[value & 0x0fU]); }
  return result;
}

struct Publication final {
  std::filesystem::path root;
  std::vector<std::byte> bytes;

  Publication() {
    std::array<char, 64U> temporary{};
    std::strcpy(temporary.data(), "/tmp/latticewake-mixed-seven-v1-XXXXXX");
    root = ::mkdtemp(temporary.data());
    const auto cooked = root / "input.msv2";
    const std::string command = "node --input-type=module -e \"import fs from 'node:fs';import {cookMixedSeven} from './tools/content/mixed-seven-v2-cooker.mjs';const c=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/catalog.json');const l=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/localization/en-US.json');fs.writeFileSync(process.argv[1],cookMixedSeven({catalogBytes:c,localizationBytes:l}).bytes);\" " + cooked.string();
    expect(std::system(command.c_str()) == 0, "cooker emits exact MSV2 bytes");
    bytes = read_file(cooked);
    std::array<std::byte, mixed::kMaximumStringBytes> scratch{};
    mixed::BindingProposalV1 proposal{};
    mixed::ReceiptV1 receipt{};
    expect(mixed::read_mixed_seven_v1(bytes, scratch, proposal, receipt).status == mixed::ReadStatusV1::Valid,
           "fixture is reader-valid before publication");
    const auto digest = hex(receipt.transport_sha256);
    std::filesystem::create_directory(root / "objects");
    std::filesystem::rename(cooked, root / "objects" / (digest + ".msv2"));
    std::ofstream publication(root / "mixed-seven.receipt.json", std::ios::binary);
    publication << "{\"schema\":\"latticewake/mixed-seven-publication/v1\",\"format_version\":1,\"profile\":\"d4-mixed-seven\",\"object\":\"objects/"
                << digest << ".msv2\",\"bytes\":" << bytes.size() << ",\"sha256\":\"" << digest << "\"}";
    publication.close();
    ::chmod(root.c_str(), 0700);
    ::chmod((root / "objects").c_str(), 0700);
    ::chmod((root / "mixed-seven.receipt.json").c_str(), 0600);
    ::chmod((root / "objects" / (digest + ".msv2")).c_str(), 0600);
  }

  ~Publication() { std::error_code ignored{}; std::filesystem::remove_all(root, ignored); }
};

arena_mixed_seven_bootstrap_request_v1 request_for(const Publication& publication) {
  arena_mixed_seven_bootstrap_request_v1 request{};
  request.struct_size = sizeof(request);
  request.abi_version = ARENA_MIXED_SEVEN_BOOTSTRAP_ABI_VERSION_V1;
  request.content_root_byte_count = static_cast<std::uint32_t>(publication.root.string().size());
  request.user_policy = ARENA_MIXED_SEVEN_USER_POLICY_OPT_IN_V1;
  request.session_id = 0x101U;
  request.master_seed = 0x202U;
  std::memcpy(request.content_root_bytes, publication.root.string().data(), request.content_root_byte_count);
  return request;
}

void test_production_route_and_controls() {
  Publication publication{};
  auto request = request_for(publication);
  arena_simulation_handle handle = 0U;
  arena_mixed_seven_bootstrap_handoff_v1 handoff{};
  const auto result = arena_simulation_create_mixed_seven_bootstrap_v1(
      &request, sizeof(request), &handle, &handoff, sizeof(handoff));
  if (result != ARENA_MIXED_SEVEN_BOOTSTRAP_READY_V1)
    std::cerr << "MixedSeven production status: " << result << '\n';
  expect(result == ARENA_MIXED_SEVEN_BOOTSTRAP_READY_V1 && handle != 0U &&
      handoff.struct_size == sizeof(handoff) && handoff.content_generation == 2U &&
      handoff.universe_id != 0U && handoff.world_id != 0U && handoff.axis_schema_digest != 0U &&
      handoff.d4_law_head != 0U && handoff.bootstrap_proposal_digest != 0U &&
      handoff.msv2_transport_sha256[0] != 0U, "native-only MSV2 reader/binding/environment/assembly publishes one handle");
  const latticewake::sim::integration::D4Environment environment{latticewake::sim::kRulesetGeneration};
  expect(environment.ready && handoff.universe_id == environment.schema.universe_id &&
      handoff.world_id == environment.schema.world_id && handoff.axis_schema_digest == environment.schema.schema_digest &&
      handoff.d4_law_head == environment.law_spec.law_head,
      "handoff proves native-resolved D4 universe/world/axis/law rather than managed identities");
  arena_mixed_seven_semantic_v1 semantic{};
  std::uint32_t required = 0U;
  expect(arena_simulation_copy_mixed_seven_semantic_v1(
             handle, &semantic, sizeof(semantic), &required) == ARENA_RESULT_OK &&
             required == sizeof(semantic) && semantic.struct_size == sizeof(semantic) &&
             semantic.abi_version == ARENA_MIXED_SEVEN_SEMANTIC_ABI_VERSION_V1 &&
             semantic.active_lane_count == ARENA_MIXED_SEVEN_SEMANTIC_LANE_COUNT_V1 &&
             semantic.canonical_hash == handoff.canonical_hash && semantic.tick == 0U &&
             semantic.source_generation == 1U && semantic.resident_state_digest != 0U &&
             semantic.bootstrap_proposal_digest == handoff.bootstrap_proposal_digest &&
             semantic.bootstrap_receipt_digest == handoff.bootstrap_receipt_digest,
         "published handle exposes one atomic semantic copy of its canonical seven-resident authority");
  constexpr std::array<std::uint8_t, 7U> roles{
      ARENA_MIXED_SEVEN_ROLE_WAYFARER_V1,
      ARENA_MIXED_SEVEN_ROLE_ALLIED_CHAMPION_V1,
      ARENA_MIXED_SEVEN_ROLE_ORDINARY_HOSTILE_V1,
      ARENA_MIXED_SEVEN_ROLE_ENEMY_CHAMPION_V1,
      ARENA_MIXED_SEVEN_ROLE_ECHO_V1,
      ARENA_MIXED_SEVEN_ROLE_BOSS_COMPONENT_A_V1,
      ARENA_MIXED_SEVEN_ROLE_BOSS_COMPONENT_B_V1};
  for (std::size_t lane = 0U; lane < roles.size(); ++lane) {
    expect(semantic.lanes[lane].lane == lane && semantic.lanes[lane].role == roles[lane] &&
               semantic.lanes[lane].stable_identity != 0U &&
               semantic.lanes[lane].faction_binding_identity != 0U &&
               semantic.lanes[lane].current_health != 0U &&
               semantic.lanes[lane].maximum_health >= semantic.lanes[lane].current_health,
           "each semantic lane retains canonical role, identity, faction and health");
  }
  expect(semantic.lanes[5].team == ARENA_MIXED_SEVEN_TEAM_BOSS_V1 &&
             semantic.lanes[6].team == ARENA_MIXED_SEVEN_TEAM_BOSS_V1 &&
             semantic.lanes[5].boss_parent_identity != 0U &&
             semantic.lanes[5].boss_parent_identity == semantic.lanes[6].boss_parent_identity &&
             semantic.lanes[5].boss_component_ordinal == 0U &&
             semantic.lanes[6].boss_component_ordinal == 1U,
         "two boss components disclose one bounded parent and distinct component ordinals");
  expect(semantic.lanes[0].content_semantic_id == ARENA_MIXED_SEVEN_CONTENT_PATHFINDER_V1 &&
             semantic.lanes[2].content_semantic_id == ARENA_MIXED_SEVEN_CONTENT_GARDEN_RAIDER_V1 &&
             semantic.lanes[3].content_semantic_id == ARENA_MIXED_SEVEN_CONTENT_PRISM_HERALD_V1 &&
             semantic.lanes[4].content_semantic_id == ARENA_MIXED_SEVEN_CONTENT_COUNTERFOLD_V1 &&
             semantic.lanes[5].content_semantic_id == ARENA_MIXED_SEVEN_CONTENT_JUDGE_FORECAST_DAIS_V1 &&
             semantic.lanes[6].content_semantic_id == ARENA_MIXED_SEVEN_CONTENT_JUDGE_RETURN_WARD_V1 &&
             semantic.lanes[3].faction_semantic_id == ARENA_MIXED_SEVEN_FACTION_PRISM_COURT_V1 &&
             semantic.lanes[3].primary_action_semantic_id == ARENA_MIXED_SEVEN_ACTION_PRISM_SHEAR_V1 &&
             semantic.lanes[3].primary_tell_semantic_id == ARENA_MIXED_SEVEN_TELL_PRISM_SHEAR_V1 &&
             semantic.lanes[3].counterplay_semantic_id == ARENA_MIXED_SEVEN_COUNTER_VERIFY_FORECAST_V1 &&
             semantic.lanes[3].moral_tension_semantic_id == ARENA_MIXED_SEVEN_TENSION_WITHHELD_FORECAST_V1,
         "semantic copy preserves the exact admitted names, faction, action, tell, counterplay and moral tension taxonomy");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "MixedSeven startup handle uses the existing paired destroy");
  const auto semantic_before = semantic;
  const auto required_before = required;
  expect(arena_simulation_copy_mixed_seven_semantic_v1(
             handle, &semantic, sizeof(semantic), &required) == ARENA_RESULT_INVALID_HANDLE &&
             std::memcmp(&semantic, &semantic_before, sizeof(semantic)) == 0 &&
             required == required_before,
         "destroyed MixedSeven handles cannot mutate semantic outputs");

  request = request_for(publication);
  request.cancellation_requested = 1U;
  handle = UINT64_C(0xdecafbad);
  handoff.status = UINT32_C(0xa5a5a5a5);
  const auto before_handle = handle;
  const auto before_handoff = handoff;
  expect(arena_simulation_create_mixed_seven_bootstrap_v1(&request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
      ARENA_MIXED_SEVEN_BOOTSTRAP_CANCELLED_V1 && handle == before_handle &&
      std::memcmp(&handoff, &before_handoff, sizeof(handoff)) == 0, "cancellation is atomic before content publication");

  request = request_for(publication);
  request.content_root_bytes[0] = '.';
  expect(arena_simulation_create_mixed_seven_bootstrap_v1(&request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
      ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_REJECTED_V1, "relative root rejects");

  request = request_for(publication);
  request.user_policy = 0U;
  expect(arena_simulation_create_mixed_seven_bootstrap_v1(&request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
      ARENA_MIXED_SEVEN_BOOTSTRAP_INVALID_REQUEST_V1, "unknown user policy cannot select a production identity");

  const auto link = publication.root.parent_path() / "latticewake-mixed-seven-publication-link";
  std::error_code link_error{};
  std::filesystem::create_directory_symlink(publication.root, link, link_error);
  if (!link_error) {
    auto symlink_request = request_for(publication);
    const auto link_text = link.string();
    std::memset(symlink_request.content_root_bytes, 0, sizeof(symlink_request.content_root_bytes));
    symlink_request.content_root_byte_count = static_cast<std::uint32_t>(link_text.size());
    std::memcpy(symlink_request.content_root_bytes, link_text.data(), link_text.size());
    expect(arena_simulation_create_mixed_seven_bootstrap_v1(&symlink_request, sizeof(symlink_request), &handle, &handoff, sizeof(handoff)) ==
        ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_REJECTED_V1, "symlink root rejects before publication loading");
    std::filesystem::remove(link, link_error);
  }

  const auto receipt = publication.root / "mixed-seven.receipt.json";
  ::chmod(receipt.c_str(), 0660);
  request = request_for(publication);
  expect(arena_simulation_create_mixed_seven_bootstrap_v1(&request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
      ARENA_MIXED_SEVEN_BOOTSTRAP_PUBLICATION_REJECTED_V1, "group-writable publication receipt rejects");

  ::chmod(receipt.c_str(), 0600);
  std::string receipt_text;
  {
    std::ifstream stream(receipt, std::ios::binary);
    receipt_text.assign((std::istreambuf_iterator<char>(stream)), {});
  }
  const auto version = receipt_text.find("\"format_version\":1");
  expect(version != std::string::npos, "test publication contains the receipt format version");
  receipt_text[version + std::strlen("\"format_version\":")] = '2';
  {
    std::ofstream stream(receipt, std::ios::binary | std::ios::trunc);
    stream << receipt_text;
  }
  request = request_for(publication);
  expect(arena_simulation_create_mixed_seven_bootstrap_v1(&request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
      ARENA_MIXED_SEVEN_BOOTSTRAP_PUBLICATION_REJECTED_V1, "unknown publication receipt version rejects");

  Publication tampered{};
  const auto object = *std::filesystem::directory_iterator(tampered.root / "objects");
  {
    std::fstream stream(object.path(), std::ios::binary | std::ios::in | std::ios::out);
    stream.seekg(-1, std::ios::end);
    char value = 0;
    stream.read(&value, 1);
    value ^= 1;
    stream.seekp(-1, std::ios::end);
    stream.write(&value, 1);
  }
  request = request_for(tampered);
  expect(arena_simulation_create_mixed_seven_bootstrap_v1(&request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
      ARENA_MIXED_SEVEN_BOOTSTRAP_READER_REJECTED_V1, "tampered exact MSV2 object rejects before assembly");
}

}  // namespace

int main() {
  test_production_route_and_controls();
  if (failures != 0) return 1;
  std::cout << "mixed_seven_bootstrap_v1_test passed\n";
  return 0;
}
