#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>

#include "ai/runtime/live_d4_tick_v6.hpp"
#include "content/catalog/d4_fixture.hpp"

namespace {

using namespace latticewake;
using namespace latticewake::ai::runtime;

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

arena_simulation_config_v1 config(std::uint64_t session) {
  return {.struct_size = sizeof(arena_simulation_config_v1),
          .abi_version = ARENA_SIMULATION_ABI_VERSION_V1,
          .session_id = session,
          .master_seed = 99,
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = 1,
          .reserved_must_be_zero = 0};
}

content::catalog::Catalog catalog() {
  content::catalog::Catalog result{};
  const auto cooked = content::catalog::make_d4_fixture();
  expect(content::catalog::admit(cooked, result) ==
             content::catalog::AdmissionStatus::Valid,
         "live AI fixture catalog admits");
  return result;
}

LiveD4GhostAiConfigV6 ai_config(std::uint32_t workers = 1) {
  LiveD4GhostAiConfigV6 result{};
  result.logical_worker_count = workers;
  result.candidates[0] = result.scalar_fallback;
  return result;
}

arena_simulation_handle create(std::uint64_t session) {
  arena_simulation_handle handle = 0;
  const auto value = config(session);
  expect(arena_simulation_create(&value, &handle) == ARENA_RESULT_OK,
         "live AI handle creates");
  return handle;
}

arena_snapshot_v1 snapshot(arena_simulation_handle handle) {
  arena_snapshot_v1 result{};
  std::uint32_t required = 0;
  expect(arena_simulation_copy_snapshot(handle, &result, sizeof(result),
                                        &required) == ARENA_RESULT_OK,
         "live AI snapshot copies");
  return result;
}

void test_opt_in_policy_and_cancel_fallback() {
  const auto admitted = catalog();
  auto handle = create(77);
  expect(advance_live_d4_ghost_ai_tick_v6(handle).status ==
             LiveD4GhostAiTickStatusV6::NotEnabled,
         "legacy handle does not silently run AI");
  auto selected = ai_config();
  expect(enable_live_d4_ghost_ai_v6(handle, admitted, selected) ==
             ARENA_RESULT_OK,
         "live ghost AI explicitly enables");
  const auto first = advance_live_d4_ghost_ai_tick_v6(handle);
  expect(first.status == LiveD4GhostAiTickStatusV6::PolicyCommandCommitted &&
             first.used_policy_command && !first.used_wait_fallback &&
             first.tick.committed && first.source_tick == 0 &&
             first.submitted_command_count == 1 &&
             first.policy_identity == kLiveD4GhostAiPolicyIdentityV6,
         "bounded policy command commits in the real fixed tick");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "policy handle destroys");

  handle = create(78);
  selected = ai_config();
  selected.cancel_after_work_units = 0;
  expect(enable_live_d4_ghost_ai_v6(handle, admitted, selected) ==
             ARENA_RESULT_OK,
         "cancel fixture enables");
  const auto cancelled = advance_live_d4_ghost_ai_tick_v6(handle);
  expect(cancelled.status ==
                 LiveD4GhostAiTickStatusV6::FallbackCommandCommitted &&
             cancelled.policy.status == RuntimeStatus::PolicyRejected &&
             cancelled.used_wait_fallback && cancelled.tick.committed,
         "cancelled policy commits deterministic ghost Wait fallback");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "fallback handle destroys");
}

void test_preflight_failures_preserve_pending_batch() {
  const auto admitted = catalog();
  auto handle = create(79);
  const auto selected = ai_config();
  expect(enable_live_d4_ghost_ai_v6(handle, admitted, selected) ==
             ARENA_RESULT_OK,
         "preflight fixture enables");
  std::array<arena_command_v1, ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1> full{};
  for (std::size_t index = 0; index < full.size(); ++index) {
    full[index] = {.struct_size = sizeof(arena_command_v1),
                   .abi_version = ARENA_SIMULATION_ABI_VERSION_V1,
                   .session_id = 79,
                   .target_tick = 1,
                   .issuer_id = 0,
                   .actor_id = 0,
                   .issuer_sequence = index + 1U,
                   .action_kind = ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1,
                   .payload_size = 0,
                   .tick_pipeline_version = 1,
                   .ruleset_generation = 1,
                   .content_compatibility_generation = 1,
                   .payload = {}};
  }
  expect(arena_simulation_submit_commands(handle, full.data(), full.size()) ==
             ARENA_RESULT_OK,
         "full caller batch queues");
  const auto before = snapshot(handle);
  const auto full_receipt = advance_live_d4_ghost_ai_tick_v6(handle);
  const auto after = snapshot(handle);
  expect(full_receipt.status == LiveD4GhostAiTickStatusV6::CommandBatchFull &&
             before.tick == after.tick &&
             before.canonical_hash == after.canonical_hash,
         "full batch fails before policy and canonical mutation");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "full batch handle destroys");

  handle = create(80);
  expect(enable_live_d4_ghost_ai_v6(handle, admitted, selected) ==
             ARENA_RESULT_OK,
         "issuer conflict fixture enables");
  auto conflict = full[0];
  conflict.session_id = 80;
  conflict.issuer_id = 1;
  conflict.actor_id = 1;
  expect(arena_simulation_submit_commands(handle, &conflict, 1) ==
             ARENA_RESULT_OK &&
             advance_live_d4_ghost_ai_tick_v6(handle).status ==
                 LiveD4GhostAiTickStatusV6::GhostIssuerConflict,
         "caller cannot race the configured ghost issuer lane");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "issuer conflict handle destroys");
}

void test_stale_hash_and_worker_parity() {
  const auto admitted = catalog();
  std::array<arena_simulation_handle, 3> handles{
      create(81), create(81), create(81)};
  const std::array workers{1U, 2U, 4U};
  std::array<LiveD4GhostAiTickReceiptV6, 3> receipts{};
  for (std::size_t index = 0; index < handles.size(); ++index) {
    const auto selected = ai_config(workers[index]);
    expect(enable_live_d4_ghost_ai_v6(handles[index], admitted, selected) ==
               ARENA_RESULT_OK,
           "worker parity fixture enables");
    receipts[index] = advance_live_d4_ghost_ai_tick_v6(handles[index]);
  }
  expect(receipts[0].tick.canonical_hash == receipts[1].tick.canonical_hash &&
             receipts[0].tick.canonical_hash == receipts[2].tick.canonical_hash &&
             receipts[0].policy.decision.intent_digest ==
                 receipts[2].policy.decision.intent_digest,
         "logical 1/2/4 worker choices preserve canonical and intent hashes");
  const auto current = snapshot(handles[0]);
  const auto stale = advance_live_d4_ghost_ai_tick_v6(
      handles[0], {.expected_canonical_hash = current.canonical_hash + 1U});
  expect(stale.status ==
                 LiveD4GhostAiTickStatusV6::StaleExpectedCanonicalHash &&
             snapshot(handles[0]).canonical_hash == current.canonical_hash,
         "stale expected hash cannot advance the live authority");
  for (const auto handle : handles)
    expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
           "worker parity handle destroys");
}

} // namespace

int main() {
  test_opt_in_policy_and_cancel_fallback();
  test_preflight_failures_preserve_pending_batch();
  test_stale_hash_and_worker_parity();
  if (failures == 0) std::cout << "live D4 ghost AI v6 tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
