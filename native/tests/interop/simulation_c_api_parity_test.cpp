#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <span>
#include <thread>
#include <vector>

#include "ai/runtime/live_d4_tick_v6.hpp"
#include "arena/d5_consequence_v1.h"
#include "arena/d5_projection_v1.h"
#include "arena/d6_v1.h"
#include "arena/d6_intents_v1.h"
#include "arena/simulation.h"
#include "content/catalog/d4_fixture.hpp"
#include "persistence/artifact.hpp"
#include "render/adapters/d4_slice_adapter.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

arena_simulation_config_v1 c_config() {
  return arena_simulation_config_v1{
      .struct_size = sizeof(arena_simulation_config_v1),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V1,
      .session_id = 77,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
      .reserved_must_be_zero = 0,
  };
}

latticewake::sim::D4ContentSetup product_content_setup() {
  namespace catalog = latticewake::content::catalog;
  catalog::Catalog admitted{};
  const auto status = catalog::admit(catalog::make_d4_fixture(), admitted);
  expect(status == catalog::AdmissionStatus::Valid,
         "D5 ABI parity admits the sealed D4 product catalog");
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(admitted, bytes) == catalog::AdmissionStatus::Valid,
         "D5 ABI parity canonicalizes the sealed D4 product catalog");
  return {.contract_version = latticewake::sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = admitted.header.content_generation,
          .canonical_bytes = static_cast<std::uint32_t>(bytes.size),
          .active_controls = {{{.control = latticewake::sim::D4ContentControl::Q,
                                .action = latticewake::sim::ActionKind::TargetedQStrike,
                                .content_entry = 1U},
                               {.control = latticewake::sim::D4ContentControl::W,
                                .action = latticewake::sim::ActionKind::RoutePulse,
                                .content_entry = 1U},
                               {.control = latticewake::sim::D4ContentControl::D,
                                .action = latticewake::sim::ActionKind::CausalBandage,
                                .content_entry = 1U}}}};
}

latticewake::sim::Command product_command(std::uint64_t tick, std::uint64_t sequence,
                                          latticewake::sim::ActionKind action) {
  return {.session_id = 9001U, .target_tick = tick, .issuer_id = 0U,
          .issuer_sequence = sequence, .kind = action, .actor_id = 0U,
          .ruleset_generation = 1U, .content_compatibility_generation = 1U,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion};
}

bool complete_product_d4(latticewake::sim::Simulation& simulation) {
  using namespace latticewake::sim;
  auto command = product_command(1U, 1U, ActionKind::MovePositiveAxis0);
  if (!simulation.advance_one_tick(std::span(&command, 1U)).committed) return false;
  command = product_command(2U, 2U, ActionKind::MovePositiveAxis0);
  if (!integration::write_transition_payload(simulation.preview_d4_transition(), command) ||
      !simulation.advance_one_tick(std::span(&command, 1U)).committed ||
      !simulation.advance_one_tick({}).committed) return false;
  command = product_command(4U, 3U, ActionKind::MovePositiveAxis0);
  if (!integration::write_transition_payload(simulation.preview_d4_transition(), command) ||
      !simulation.advance_one_tick(std::span(&command, 1U)).committed ||
      !simulation.advance_one_tick({}).committed) return false;
  command = product_command(6U, 4U, ActionKind::MoveNegativeAxis0);
  if (!simulation.advance_one_tick(std::span(&command, 1U)).committed) return false;
  latticewake::sim::checkpoint::CanonicalBaseState state{};
  if (!simulation.export_base_state(state) || !state.d4.return_vow.forward_settled ||
      !state.d4.return_vow.return_settled) return false;
  command = product_command(7U, 1U, ActionKind::TelegraphBossStrike);
  command.issuer_id = command.actor_id = 1U;
  encode_action_payload(command, ObjectivePayload{.objective_id = state.d4.encounter.objective_id,
                                                   .objective_head = state.d4.encounter.objective_head});
  if (!simulation.advance_one_tick(std::span(&command, 1U)).committed ||
      !simulation.export_base_state(state)) return false;
  command = product_command(8U, 5U, ActionKind::GuardObjective);
  encode_action_payload(command, ObjectivePayload{.objective_id = state.d4.encounter.objective_id,
                                                   .objective_head = state.d4.encounter.objective_head});
  if (!simulation.advance_one_tick(std::span(&command, 1U)).committed ||
      !simulation.export_base_state(state)) return false;
  command = product_command(9U, 2U, ActionKind::CommitBossStrike);
  command.issuer_id = command.actor_id = 1U;
  encode_action_payload(command, ObjectivePayload{.objective_id = state.d4.encounter.objective_id,
                                                   .objective_head = state.d4.encounter.objective_head});
  return simulation.advance_one_tick(std::span(&command, 1U)).committed &&
         simulation.export_base_state(state) && state.d4.completion.event_count == 1U;
}

arena_command_v1 c_command() {
  return arena_command_v1{
      .struct_size = sizeof(arena_command_v1),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V1,
      .session_id = 77,
      .target_tick = 1,
      .issuer_id = 0,
      .actor_id = 0,
      .issuer_sequence = 1,
      .action_kind = ARENA_ACTION_COMBAT_PROBE_V1,
      .payload_size = 0,
      .tick_pipeline_version = 1,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .payload = {},
  };
}

arena_command_v2 c_command_v2(std::uint64_t tick, std::uint64_t sequence,
                              arena_action_kind_v2 action) {
  return arena_command_v2{
      .struct_size = sizeof(arena_command_v2),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V2,
      .session_id = 77,
      .target_tick = tick,
      .issuer_id = 0,
      .actor_id = 0,
      .issuer_sequence = sequence,
      .action_kind = action,
      .tick_pipeline_version = 1,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
  };
}

arena_semantic_command_v4 c_semantic_command_v4(
    std::uint64_t tick, std::uint64_t sequence, arena_action_kind_v4 action) {
  return arena_semantic_command_v4{
      .struct_size = sizeof(arena_semantic_command_v4),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V4,
      .session_id = 77,
      .target_tick = tick,
      .issuer_id = 0,
      .actor_id = 0,
      .issuer_sequence = sequence,
      .action_kind = action,
      .tick_pipeline_version = 1,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
  };
}

latticewake::sim::Command kernel_command(std::uint64_t tick,
                                         std::uint64_t sequence,
                                         latticewake::sim::ActionKind action) {
  return latticewake::sim::Command{
      .envelope_version = 1,
      .session_id = 77,
      .target_tick = tick,
      .issuer_id = 0,
      .issuer_sequence = sequence,
      .kind = action,
      .actor_id = 0,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
      .payload_size = 0,
      .payload = {},
  };
}

arena_d4_render_request_v3 c_render_request(std::uint64_t camera_id,
                                             std::uint64_t camera_revision) {
  return arena_d4_render_request_v3{
      .struct_size = sizeof(arena_d4_render_request_v3),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V3,
      .width = ARENA_D4_RENDER_SAFE_WIDTH_V3,
      .height = ARENA_D4_RENDER_SAFE_HEIGHT_V3,
      .row_stride_bytes = ARENA_D4_RENDER_SAFE_ROW_BYTES_V3,
      .cancellation_requested = 0,
      .camera_id = camera_id,
      .camera_revision = camera_revision,
      .camera_axes = {0, 1, 2},
      .camera_signs = {1, 1, 1},
      .reserved_must_be_zero = {},
  };
}

void test_c_abi_matches_kernel() {
  latticewake::sim::Simulation kernel(latticewake::sim::SimulationConfig{
      .session_id = 77,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
  });
  const std::array kernel_commands = {latticewake::sim::Command{
      .envelope_version = 1,
      .session_id = 77,
      .target_tick = 1,
      .issuer_id = 0,
      .issuer_sequence = 1,
      .kind = latticewake::sim::ActionKind::CombatProbe,
      .actor_id = 0,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
      .payload_size = 0,
      .payload = {},
  }};
  const auto expected_receipt = kernel.advance_one_tick(kernel_commands);
  const auto expected_snapshot = kernel.snapshot();

  arena_simulation_handle handle = 0;
  const auto config = c_config();
  const auto command = c_command();
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK, "C ABI creates parity handle");
  expect(arena_simulation_submit_commands(handle, &command, 1) == ARENA_RESULT_OK,
         "C ABI queues parity command");

  arena_tick_receipt_v1 actual_receipt{};
  uint32_t required = 0;
  expect(arena_simulation_advance_one_tick(handle, &actual_receipt, sizeof(actual_receipt), &required) ==
             ARENA_RESULT_OK,
         "C ABI advances parity tick");
  arena_snapshot_v1 actual_snapshot{};
  expect(arena_simulation_copy_snapshot(handle, &actual_snapshot, sizeof(actual_snapshot), &required) ==
             ARENA_RESULT_OK,
         "C ABI copies parity snapshot");

  expect(actual_receipt.committed == static_cast<uint32_t>(expected_receipt.committed) &&
             actual_receipt.command_rejection == static_cast<uint32_t>(expected_receipt.rejection) &&
             actual_receipt.committed_tick == expected_receipt.committed_tick &&
             actual_receipt.canonical_hash == expected_receipt.canonical_hash &&
             actual_receipt.phase_count == expected_receipt.phase_count,
         "C ABI receipt matches C++ kernel receipt");
  expect(actual_snapshot.tick == expected_snapshot.tick &&
             actual_snapshot.actor0_axis0 == expected_snapshot.actor0_axis0 &&
             actual_snapshot.canonical_hash == expected_snapshot.canonical_hash,
         "C ABI snapshot matches C++ kernel snapshot");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "C ABI destroys parity handle");
}

void test_v2_d4_abi_matches_kernel_journey() {
  latticewake::sim::Simulation kernel(latticewake::sim::SimulationConfig{
      .session_id = 77,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
  });
  arena_simulation_handle handle = 0;
  const auto config = c_config();
  std::uint32_t required = 0;
  arena_tick_receipt_v2 receipt{};
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v2 parity creates a v1-compatible handle");
  auto move = c_command_v2(1, 1, ARENA_ACTION_MOVE_POSITIVE_AXIS0_V2);
  const std::array kernel_move = {
      kernel_command(1, 1, latticewake::sim::ActionKind::MovePositiveAxis0)};
  expect(arena_simulation_submit_commands_v2(handle, &move, 1) == ARENA_RESULT_OK,
         "v2 parity queues semantic D4 move");
  const auto kernel_move_receipt = kernel.advance_one_tick(kernel_move);
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == static_cast<std::uint32_t>(kernel_move_receipt.committed) &&
             receipt.canonical_hash == kernel_move_receipt.canonical_hash &&
             receipt.d4_rejection == static_cast<std::uint32_t>(kernel_move_receipt.d4_rejection),
         "v2 movement receipt is a C++ tick receipt projection");

  arena_d4_transition_preview_v2 preview{};
  expect(arena_simulation_acquire_d4_transition_preview_v2(handle, &preview, sizeof(preview), &required) ==
             ARENA_RESULT_OK,
         "v2 parity acquires C ABI transition receipt");
  const auto kernel_preview = kernel.preview_d4_transition();
  expect(preview.ready == static_cast<std::uint32_t>(kernel_preview.ready) &&
             preview.seam_id == kernel_preview.seam_id &&
             preview.actor_state_head == kernel_preview.actor_state_head &&
             preview.destination_axes[3] == kernel_preview.destination_axes[3],
         "C ABI preview copies the simulation-owned receipt fields");
  auto transition = c_command_v2(2, 2, ARENA_ACTION_D4_TRANSITION_V2);
  auto kernel_transition =
      kernel_command(2, 2, latticewake::sim::ActionKind::MovePositiveAxis0);
  expect(latticewake::sim::integration::write_transition_payload(kernel_preview, kernel_transition),
         "kernel transition receipt encodes for parity control only");
  expect(arena_simulation_submit_d4_transition_v2(handle, &transition, &preview) == ARENA_RESULT_OK,
         "C ABI transition revalidates and encodes its own payload");
  const std::array kernel_transition_batch = {kernel_transition};
  const auto kernel_departure = kernel.advance_one_tick(kernel_transition_batch);
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == static_cast<std::uint32_t>(kernel_departure.committed) &&
             receipt.canonical_hash == kernel_departure.canonical_hash,
         "C ABI departure matches kernel authority");
  const auto kernel_arrival = kernel.advance_one_tick({});
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == static_cast<std::uint32_t>(kernel_arrival.committed) &&
             receipt.canonical_hash == kernel_arrival.canonical_hash,
         "C ABI arrival matches kernel authority");

  auto q = c_command_v2(4, 3, ARENA_ACTION_Q_SPECTRAL_STRIKE_V2);
  const std::array kernel_q = {
      kernel_command(4, 3, latticewake::sim::ActionKind::CombatProbe)};
  expect(arena_simulation_submit_commands_v2(handle, &q, 1) == ARENA_RESULT_OK,
         "semantic Q is accepted by v2 C ABI");
  const auto kernel_q_receipt = kernel.advance_one_tick(kernel_q);
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == static_cast<std::uint32_t>(kernel_q_receipt.committed) &&
             receipt.canonical_hash == kernel_q_receipt.canonical_hash &&
             receipt.d4_rejection == static_cast<std::uint32_t>(kernel_q_receipt.d4_rejection),
         "semantic Q receipt matches authoritative combat resolution");
  arena_snapshot_v2 c_snapshot{};
  const auto kernel_snapshot = kernel.snapshot();
  expect(arena_simulation_copy_snapshot_v2(handle, &c_snapshot, sizeof(c_snapshot), &required) ==
             ARENA_RESULT_OK && c_snapshot.dimension == kernel_snapshot.dimension &&
             c_snapshot.player_axes[3] == kernel_snapshot.player_axes[3] &&
             c_snapshot.ghost_vitality_milliunits == kernel_snapshot.ghost_vitality_milliunits &&
             c_snapshot.ghost_status_count == kernel_snapshot.ghost_status_count &&
             c_snapshot.combat_event_count == kernel_snapshot.combat_event_count &&
             c_snapshot.proper_subticks == kernel_snapshot.proper_subticks &&
             c_snapshot.last_causal_observation_tick == kernel_snapshot.last_causal_observation_tick,
         "disclosed D4 snapshot remains a complete C++ snapshot projection");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "v2 parity cleanup");
}

void test_v4_semantic_abi_matches_kernel_journey() {
  latticewake::sim::Simulation kernel(latticewake::sim::SimulationConfig{
      .session_id = 77,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
  });
  arena_simulation_handle handle = 0;
  std::uint32_t required = 0;
  arena_tick_receipt_v2 receipt{};
  arena_semantic_action_preview_v4 preview{};
  const auto config = c_config();
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v4 parity creates a v1 lifecycle handle");

  auto edge = c_semantic_command_v4(
      1, 1, ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4);
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, edge.action_kind, &preview, sizeof(preview), &required) ==
             ARENA_RESULT_OK &&
             arena_simulation_submit_semantic_action_v4(handle, &edge, &preview) ==
                 ARENA_RESULT_OK,
         "v4 parity acquires and atomically encodes an observed-edge command");
  auto kernel_edge = kernel_command(
      1, 1, latticewake::sim::ActionKind::TraverseObservedEdge);
  latticewake::sim::encode_action_payload(
      kernel_edge, {.edge_id = preview.primary_id,
                    .topology_head = preview.secondary_id});
  const auto kernel_edge_receipt = kernel.advance_one_tick(std::span(&kernel_edge, 1));
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == static_cast<std::uint32_t>(kernel_edge_receipt.committed) &&
             receipt.canonical_hash == kernel_edge_receipt.canonical_hash,
         "v4 observed-edge receipt matches the canonical payload control");

  auto seam = c_semantic_command_v4(
      2, 2, ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4);
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, seam.action_kind, &preview, sizeof(preview), &required) ==
             ARENA_RESULT_OK && preview.ready == 1 &&
             arena_simulation_submit_semantic_action_v4(handle, &seam, &preview) ==
                 ARENA_RESULT_OK,
         "v4 parity acquires the current semantic seam receipt");
  auto kernel_seam = kernel_command(
      2, 2, latticewake::sim::ActionKind::TransitionObservedSeam);
  latticewake::sim::encode_action_payload(
      kernel_seam, {.seam_transition_receipt_id = preview.primary_id,
                    .topology_head = preview.secondary_id});
  const auto kernel_seam_receipt = kernel.advance_one_tick(std::span(&kernel_seam, 1));
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.committed == static_cast<std::uint32_t>(kernel_seam_receipt.committed) &&
             receipt.canonical_hash == kernel_seam_receipt.canonical_hash,
         "v4 seam receipt matches a direct semantic command control");
  const auto kernel_arrival = kernel.advance_one_tick({});
  expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK && receipt.canonical_hash == kernel_arrival.canonical_hash,
         "v4 fixed-step settlement remains kernel-authoritative");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "v4 seam parity cleanup");

  latticewake::sim::Simulation ability_kernel(latticewake::sim::SimulationConfig{
      .session_id = 77, .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1, .content_compatibility_generation = 1,
      .tick_pipeline_version = 1});
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v4 ability parity creates an independent handle");
  const std::array actions = std::array{
      ARENA_ACTION_TARGETED_Q_STRIKE_V4, ARENA_ACTION_CAUSAL_BANDAGE_V4,
      ARENA_ACTION_ROUTE_PULSE_V4, ARENA_ACTION_WAIT_V4};
  const std::array kernel_actions = std::array{
      latticewake::sim::ActionKind::TargetedQStrike,
      latticewake::sim::ActionKind::CausalBandage,
      latticewake::sim::ActionKind::RoutePulse, latticewake::sim::ActionKind::Wait};
  for (std::size_t index = 0; index < actions.size(); ++index) {
    const auto tick = static_cast<std::uint64_t>(index + 1);
    auto action = c_semantic_command_v4(tick, tick, actions[index]);
    const bool needs_preview = actions[index] == ARENA_ACTION_TARGETED_Q_STRIKE_V4 ||
                               actions[index] == ARENA_ACTION_CAUSAL_BANDAGE_V4;
    if (needs_preview) {
      expect(arena_simulation_acquire_semantic_action_preview_v4(
                 handle, action.action_kind, &preview, sizeof(preview), &required) ==
                 ARENA_RESULT_OK,
             "v4 ability parity acquires target facts");
    }
    expect(arena_simulation_submit_semantic_action_v4(
               handle, &action, needs_preview ? &preview : nullptr) == ARENA_RESULT_OK,
           "v4 ability parity submits a payload-free semantic command");
    auto kernel_action = kernel_command(tick, tick, kernel_actions[index]);
    if (needs_preview) {
      latticewake::sim::encode_action_payload(
          kernel_action, {.target_universe_generation = preview.primary_id,
                          .target_spawn_serial = preview.secondary_id});
    }
    const auto expected = ability_kernel.advance_one_tick(std::span(&kernel_action, 1));
    expect(arena_simulation_advance_one_tick_v2(handle, &receipt, sizeof(receipt), &required) ==
               ARENA_RESULT_OK && receipt.committed == static_cast<std::uint32_t>(expected.committed) &&
               receipt.canonical_hash == expected.canonical_hash,
           "v4 action receipt equals the direct canonical semantic command");
  }
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "v4 ability parity cleanup");
}

void test_concurrent_stale_handle_is_safe() {
  const auto config = c_config();
  arena_simulation_handle handle = 0;
  std::uint32_t required = 0;
  arena_semantic_action_preview_v4 preview{};
  std::atomic<bool> start{false};
  arena_result concurrent_result = ARENA_RESULT_INTERNAL_FAILURE;
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "concurrent stale-handle test creates handle");
  std::thread reader([&] {
    while (!start.load(std::memory_order_acquire)) {
    }
    concurrent_result = arena_simulation_acquire_semantic_action_preview_v4(
        handle, ARENA_ACTION_WAIT_V4, &preview, sizeof(preview), &required);
  });
  start.store(true, std::memory_order_release);
  const auto destroy_result = arena_simulation_destroy(handle);
  reader.join();
  expect(destroy_result == ARENA_RESULT_OK &&
             (concurrent_result == ARENA_RESULT_OK ||
              concurrent_result == ARENA_RESULT_INVALID_HANDLE) &&
             arena_simulation_acquire_semantic_action_preview_v4(
                 handle, ARENA_ACTION_WAIT_V4, &preview, sizeof(preview), &required) ==
                 ARENA_RESULT_INVALID_HANDLE,
         "v4 semantic observation is serialized with destroy and stale handles");
}

void test_v3_render_matches_the_projection_adapter() {
  using latticewake::render::adapters::D4SliceRenderAdapter;
  using latticewake::render::adapters::default_d4_slice_frame;
  using latticewake::render::core::ImageTarget;
  using latticewake::sim::Simulation;

  Simulation kernel(latticewake::sim::SimulationConfig{
      .session_id = 77,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
  });
  D4SliceRenderAdapter adapter{};
  std::array<std::uint8_t, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3> kernel_pixels{};
  const ImageTarget kernel_target{
      .rgba = kernel_pixels.data(),
      .byte_length = kernel_pixels.size(),
      .row_stride = ARENA_D4_RENDER_SAFE_ROW_BYTES_V3,
      .width = ARENA_D4_RENDER_SAFE_WIDTH_V3,
      .height = ARENA_D4_RENDER_SAFE_HEIGHT_V3,
  };
  const auto kernel_before = kernel.snapshot();
  const auto kernel_receipt = adapter.render(kernel, default_d4_slice_frame(1, 1), kernel_target);
  const auto kernel_after = kernel.snapshot();

  arena_simulation_handle handle = 0;
  const auto config = c_config();
  auto request = c_render_request(1, 1);
  std::array<std::uint8_t, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3> abi_pixels{};
  arena_d4_render_receipt_v3 abi_receipt{};
  std::uint32_t required_rgba = 0;
  std::uint32_t required_receipt = 0;
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK && kernel_receipt.ok(),
         "v3 render parity creates independent authoritative and ABI sources");
  expect(arena_simulation_render_d4_slice_v3(
             handle, &request, abi_pixels.data(), abi_pixels.size(), &abi_receipt,
             sizeof(abi_receipt), &required_rgba, &required_receipt) == ARENA_RESULT_OK &&
             abi_receipt.source_generation == kernel_receipt.source_generation &&
             abi_receipt.simulation_tick == kernel_receipt.simulation_tick &&
             abi_receipt.canonical_hash == kernel_receipt.canonical_hash &&
             abi_receipt.projection_hash == kernel_receipt.projection_hash &&
             abi_receipt.rgba_hash == kernel_receipt.rgba_hash &&
             abi_receipt.segment_count == kernel_receipt.segment_count &&
             abi_receipt.actor_count == kernel_receipt.actor_count &&
             abi_receipt.portal_preview_count == kernel_receipt.portal_preview_count &&
             abi_receipt.draw_record_count == kernel_receipt.draw_record_count &&
             abi_pixels == kernel_pixels && required_rgba == abi_pixels.size() &&
             required_receipt == sizeof(abi_receipt) &&
             kernel_before.canonical_hash == kernel_after.canonical_hash,
         "v3 C handoff exactly copies the same adapter projection and RGBA bytes");

  const auto canonical_before_camera = kernel.snapshot();
  auto alternate_frame = default_d4_slice_frame(2, 1);
  alternate_frame.axes[0].schema_axis = 3;
  alternate_frame.axes[0].axis_id = 1004;
  std::array<std::uint8_t, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3> alternate_kernel_pixels{};
  const ImageTarget alternate_target{
      .rgba = alternate_kernel_pixels.data(),
      .byte_length = alternate_kernel_pixels.size(),
      .row_stride = ARENA_D4_RENDER_SAFE_ROW_BYTES_V3,
      .width = ARENA_D4_RENDER_SAFE_WIDTH_V3,
      .height = ARENA_D4_RENDER_SAFE_HEIGHT_V3,
  };
  const auto alternate_kernel_receipt = adapter.render(kernel, alternate_frame, alternate_target);
  request.camera_id = 2;
  request.camera_axes[0] = 3;
  expect(alternate_kernel_receipt.ok() &&
             arena_simulation_render_d4_slice_v3(
                 handle, &request, abi_pixels.data(), abi_pixels.size(), &abi_receipt,
                 sizeof(abi_receipt), &required_rgba, &required_receipt) == ARENA_RESULT_OK &&
             abi_receipt.projection_hash == alternate_kernel_receipt.projection_hash &&
             abi_receipt.rgba_hash == alternate_kernel_receipt.rgba_hash &&
             abi_pixels == alternate_kernel_pixels &&
             kernel.snapshot().canonical_hash == canonical_before_camera.canonical_hash,
         "v3 camera changes remain projection-only and preserve adapter parity");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK, "v3 render parity cleanup");
}

void test_v3_render_lifecycle_source_lock() {
  const auto config = c_config();
  arena_simulation_handle handle = 0;
  auto request = c_render_request(1, 1);
  std::array<std::uint8_t, ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3> pixels{};
  arena_d4_render_receipt_v3 receipt{};
  std::uint32_t required_rgba = 0;
  std::uint32_t required_receipt = 0;
  std::atomic<bool> start{false};
  arena_result rendered = ARENA_RESULT_INTERNAL_FAILURE;
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v3 source-lock test creates a handle");
  std::thread renderer([&] {
    while (!start.load(std::memory_order_acquire)) {
    }
    rendered = arena_simulation_render_d4_slice_v3(
        handle, &request, pixels.data(), pixels.size(), &receipt, sizeof(receipt),
        &required_rgba, &required_receipt);
  });
  start.store(true, std::memory_order_release);
  const auto destroyed = arena_simulation_destroy(handle);
  renderer.join();
  expect(destroyed == ARENA_RESULT_OK &&
             (rendered == ARENA_RESULT_OK || rendered == ARENA_RESULT_INVALID_HANDLE) &&
             arena_simulation_render_d4_slice_v3(
                 handle, &request, pixels.data(), pixels.size(), &receipt, sizeof(receipt),
                 &required_rgba, &required_receipt) == ARENA_RESULT_INVALID_HANDLE,
         "render and destroy serialize source ownership without stale-pointer access");
}

void test_v5_persistence_lifecycle_source_lock() {
  const auto config = c_config();
  arena_simulation_handle handle = 0;
  std::uint32_t required = 0;
  std::atomic<bool> start{false};
  arena_result exported = ARENA_RESULT_INTERNAL_FAILURE;
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK,
         "v5 persistence lifecycle test creates a handle");
  std::thread exporter([&] {
    while (!start.load(std::memory_order_acquire)) {
    }
    exported = arena_simulation_export_resumable_v5(handle, nullptr, 0, &required);
  });
  start.store(true, std::memory_order_release);
  const auto destroyed = arena_simulation_destroy(handle);
  exporter.join();
  expect(destroyed == ARENA_RESULT_OK &&
             (exported == ARENA_RESULT_BUFFER_TOO_SMALL ||
              exported == ARENA_RESULT_INVALID_HANDLE) &&
             arena_simulation_export_resumable_v5(handle, nullptr, 0, &required) ==
                 ARENA_RESULT_INVALID_HANDLE,
         "v5 persistence export and destroy serialize without stale source access");
}

void test_v6_bootstrap_publication_hook_preserves_authority_contracts() {
  using latticewake::sim::Simulation;
  const auto config = latticewake::sim::SimulationConfig{
      .session_id = 91,
      .master_seed = 0x0f0e0d0c0b0a0908ULL,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
  };
  Simulation candidate(config);
  const auto expected = candidate.snapshot();
  arena_simulation_handle handle = 0;
  expect(latticewake::interop::publish_bootstrapped_simulation_v6(
             std::move(candidate), &handle) == ARENA_RESULT_OK && handle != 0,
         "v6 bootstrap publication atomically admits one already-validated simulation");

  arena_snapshot_v1 snapshot{};
  std::uint32_t required = 0;
  expect(arena_simulation_copy_snapshot(handle, &snapshot, sizeof(snapshot), &required) ==
             ARENA_RESULT_OK && snapshot.tick == expected.tick &&
             snapshot.canonical_hash == expected.canonical_hash,
         "v6 published handle preserves bootstrap content hash as canonical authority");
  expect(arena_simulation_export_resumable_v5(handle, nullptr, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required != 0,
         "v6 published handle reaches the existing copied save consumer");

  auto request = arena_scene3d_render_request_v5{
      .struct_size = sizeof(arena_scene3d_render_request_v5),
      .abi_version = ARENA_SCENE3D_ABI_VERSION_V5,
      .requested_width = 640,
      .requested_height = 360,
      .requested_row_stride_bytes = 2560,
      .detail_preference = ARENA_SCENE3D_DETAIL_PERFORMANCE_V5,
      .accessibility_flags = 0,
      .camera_projection = ARENA_SCENE3D_CAMERA_PERSPECTIVE_V5,
      .camera_view = ARENA_SCENE3D_CAMERA_FORWARD_COMFORT_V5,
      .field_of_view_degrees = 70,
      .near_plane_units = 1,
      .far_plane_units = 96,
      .orthographic_span_units = 64,
      .cancellation_requested = 0,
      .camera_id = 1,
      .camera_revision = 1,
      .presentation_revision = 1,
  };
  std::vector<std::uint8_t> pixels(640U * 360U * 4U);
  arena_scene3d_render_receipt_v5 scene_receipt{};
  std::uint32_t required_rgba = 0;
  std::uint32_t required_receipt = 0;
  expect(arena_simulation_render_scene3d_v5(
             handle, &request, pixels.data(), static_cast<std::uint32_t>(pixels.size()),
             &scene_receipt, sizeof(scene_receipt), &required_rgba,
             &required_receipt) == ARENA_RESULT_OK &&
             scene_receipt.canonical_hash == expected.canonical_hash,
         "v6 published handle reaches the adapter-authoritative Scene3D consumer");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK &&
             arena_simulation_copy_snapshot(handle, &snapshot, sizeof(snapshot), &required) ==
                 ARENA_RESULT_INVALID_HANDLE,
         "v6 published handle retains normal generation-tagged lifecycle semantics");

  Simulation unadmitted(config);
  arena_simulation_handle untouched = UINT64_C(0x5566778811223344);
  expect(latticewake::interop::publish_bootstrapped_simulation_v6(
             std::move(unadmitted), nullptr) == ARENA_RESULT_INVALID_ARGUMENT &&
             untouched == UINT64_C(0x5566778811223344),
         "v6 publication null output rejects before consuming a candidate or publishing a handle");
}

void test_v6_c_abi_live_ghost_ai_tick_matches_native_contract() {
  using latticewake::ai::runtime::LiveD4GhostAiConfigV6;
  const auto config = c_config();
  arena_simulation_handle handle = 0;
  latticewake::content::catalog::Catalog admitted{};
  expect(arena_simulation_create(&config, &handle) == ARENA_RESULT_OK &&
             latticewake::content::catalog::admit(
                 latticewake::content::catalog::make_d4_fixture(), admitted) ==
                 latticewake::content::catalog::AdmissionStatus::Valid,
         "v6 C ABI AI test creates an authority and admitted bounded catalog");
  LiveD4GhostAiConfigV6 ai_config{};
  ai_config.candidates[0] = ai_config.scalar_fallback;
  expect(latticewake::ai::runtime::enable_live_d4_ghost_ai_v6(
             handle, admitted, ai_config) == ARENA_RESULT_OK,
         "v6 C ABI AI test enables the existing native policy route");

  arena_live_ghost_ai_tick_request_v6 request{
      .struct_size = sizeof(arena_live_ghost_ai_tick_request_v6),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V6,
      .expected_canonical_hash = 1,
  };
  arena_live_ghost_ai_tick_receipt_v6 receipt{};
  std::uint32_t required = 0;
  arena_snapshot_v1 before{};
  arena_snapshot_v1 after{};
  expect(arena_simulation_copy_snapshot(handle, &before, sizeof(before), &required) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_live_ghost_ai_tick_v6(
                 handle, &request, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK &&
             receipt.status == ARENA_LIVE_GHOST_AI_STALE_EXPECTED_CANONICAL_HASH_V6 &&
             receipt.tick_committed == 0 &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == before.canonical_hash,
         "v6 stale hash guard returns copied status without advancing canonical authority");

  request.expected_canonical_hash = 0;
  expect(arena_simulation_advance_live_ghost_ai_tick_v6(
             handle, &request, &receipt, sizeof(receipt), &required) == ARENA_RESULT_OK &&
             receipt.status == ARENA_LIVE_GHOST_AI_POLICY_COMMAND_COMMITTED_V6 &&
             receipt.tick_committed == 1 && receipt.tick_committed_tick == 1 &&
             receipt.submitted_command_count == 1 && receipt.used_policy_command == 1 &&
             receipt.tick_phase_count == ARENA_SIMULATION_PHASE_COUNT_V1 &&
             arena_simulation_copy_snapshot(handle, &after, sizeof(after), &required) ==
                 ARENA_RESULT_OK && after.canonical_hash == receipt.tick_canonical_hash,
         "v6 C ABI combines native ghost intent and fixed tick under one handle lock");
  arena_semantic_action_preview_v4 guard_preview{};
  expect(arena_simulation_acquire_semantic_action_preview_v4(
             handle, ARENA_ACTION_GUARD_OBJECTIVE_V4, &guard_preview,
             sizeof(guard_preview), &required) == ARENA_RESULT_OK &&
             guard_preview.ready == 1 && guard_preview.primary_id != 0 &&
             guard_preview.secondary_id != 0,
         "the committed Echo telegraph discloses an objective-bound player guard preview");
  auto guard = c_semantic_command_v4(2, 1, ARENA_ACTION_GUARD_OBJECTIVE_V4);
  expect(arena_simulation_submit_semantic_action_v4(handle, &guard, &guard_preview) ==
             ARENA_RESULT_OK &&
             arena_simulation_advance_live_ghost_ai_tick_v6(
                 handle, &request, &receipt, sizeof(receipt), &required) ==
                 ARENA_RESULT_OK && receipt.tick_committed == 1 &&
             receipt.tick_committed_tick == 2,
         "the exact copied player guard joins the next resident-Echo tick atomically");
  expect(arena_simulation_advance_live_ghost_ai_tick_v6(
             handle, &request, &receipt, sizeof(receipt), &required) ==
             ARENA_RESULT_OK &&
             receipt.status == ARENA_LIVE_GHOST_AI_POLICY_COMMAND_COMMITTED_V6 &&
             receipt.tick_committed == 1 && receipt.tick_committed_tick == 3,
         "the resident Echo commits its objective-bound strike only after the guard window");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v6 C ABI AI test cleanup destroys the live handle");
}

void test_v7_same_handle_d5_campaign_journey() {
  using latticewake::sim::Simulation;
  const auto setup = product_content_setup();
  const latticewake::sim::SimulationConfig product_config{
      .session_id = 9001U,
      .master_seed = 9002U,
      .ruleset_generation = 1U,
      .content_compatibility_generation = 1U,
      .tick_pipeline_version = 1U,
      .content_setup = setup};
  Simulation candidate(product_config);
  expect(complete_product_d4(candidate),
         "v7 parity completes the real Return Vow and guarded D4 objective before publication");
  const auto d4_hash = candidate.canonical_hash();
  arena_simulation_handle handle = 0;
  expect(latticewake::interop::publish_bootstrapped_simulation_v6(
             std::move(candidate), &handle) == ARENA_RESULT_OK && handle != 0,
         "v7 parity publishes the completed D4 authority as exactly one handle");
  latticewake::content::catalog::Catalog admitted{};
  latticewake::ai::runtime::LiveD4GhostAiConfigV6 ai_config{};
  ai_config.candidates[0] = ai_config.scalar_fallback;
  expect(latticewake::content::catalog::admit(
             latticewake::content::catalog::make_d4_fixture(), admitted) ==
                 latticewake::content::catalog::AdmissionStatus::Valid &&
             latticewake::ai::runtime::enable_live_d4_ghost_ai_v6(
                 handle, admitted, ai_config) == ARENA_RESULT_OK,
         "v7 composition retains only the catalog already admitted by native policy setup");

  std::uint32_t required = 0;
  arena_d5_cutover_request_v7 cutover{.struct_size = sizeof(arena_d5_cutover_request_v7),
                                      .abi_version = ARENA_SIMULATION_ABI_VERSION_V7,
                                      .expected_d4_canonical_hash = d4_hash,
                                      .cancellation_requested = 0U,
                                      .reserved_must_be_zero = 0U};
  arena_d5_cutover_receipt_v7 cutover_receipt{};
  expect(arena_simulation_cut_over_to_d5_v7(handle, &cutover, &cutover_receipt,
                                             sizeof(cutover_receipt), &required) ==
             ARENA_RESULT_OK &&
             cutover_receipt.status == ARENA_D5_CUTOVER_CUT_OVER_V7 &&
             cutover_receipt.cutover_committed == 1U &&
             cutover_receipt.source_d4_canonical_hash == d4_hash &&
             cutover_receipt.campaign_hash != d4_hash &&
             cutover_receipt.d5_canonical_head != 0U,
         "v7 atomically cuts the completed authority over to D5 on the same handle");

  arena_d5_campaign_snapshot_v7 snapshot{};
  arena_d5_route_previews_v7 routes{};
  arena_d5_consequence_v1 consequence{};
  expect(arena_simulation_copy_d5_campaign_snapshot_v7(handle, &snapshot,
                                                        sizeof(snapshot), &required) ==
             ARENA_RESULT_OK && snapshot.campaign_phase == 5U && snapshot.d5_active == 1U &&
             snapshot.axes[4] == 0 && snapshot.canonical_head == cutover_receipt.d5_canonical_head &&
             arena_simulation_copy_d5_consequence_v1(
                 handle, &consequence, sizeof(consequence), &required) == ARENA_RESULT_OK &&
             consequence.choice == ARENA_D5_AFTERMATH_UNRESOLVED_V1 &&
             consequence.route_condition == ARENA_D5_ROUTE_LOCKED_PENDING_AFTERMATH_V1 &&
             consequence.recovery_route_available == 0U &&
             consequence.continuity_digest != 0U &&
             consequence.admitted_overlay_digest != 0U &&
             consequence.consequence_head != 0U &&
             arena_simulation_copy_d5_route_previews_v7(handle, &routes, sizeof(routes), &required) ==
                 ARENA_RESULT_OK && routes.route_count == ARENA_D5_ROUTE_PREVIEW_COUNT_V7 &&
             routes.routes[0].ready == 0U && routes.routes[1].ready == 0U,
         "v7 exposes the unresolved moral aftermath and locks both routes before the player chooses");

  const auto unresolved_campaign_hash = consequence.campaign_hash;
  const auto unresolved_consequence_head = consequence.consequence_head;
  arena_d5_aftermath_request_v1 aftermath{
      .struct_size = sizeof(arena_d5_aftermath_request_v1),
      .abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1,
      .choice = ARENA_D5_AFTERMATH_BIND_WITNESS_V1,
      .reserved_must_be_zero = 0U,
      .expected_campaign_hash = unresolved_campaign_hash ^ UINT64_C(1),
      .expected_consequence_head = unresolved_consequence_head};
  arena_d5_aftermath_receipt_v1 aftermath_receipt{};
  expect(arena_simulation_choose_d5_aftermath_v1(
             handle, &aftermath, &aftermath_receipt, sizeof(aftermath_receipt),
             &required) == ARENA_RESULT_D5_AFTERMATH_REJECTED &&
             aftermath_receipt.status == ARENA_D5_CONSEQUENCE_STALE_V1 &&
             aftermath_receipt.committed == 0U &&
             arena_simulation_copy_d5_consequence_v1(
                 handle, &consequence, sizeof(consequence), &required) == ARENA_RESULT_OK &&
             consequence.campaign_hash == unresolved_campaign_hash &&
             consequence.consequence_head == unresolved_consequence_head &&
             consequence.choice == ARENA_D5_AFTERMATH_UNRESOLVED_V1,
         "v7 rejects a stale aftermath decision without changing consequence or campaign authority");
  arena_d5_deception_v1 deception{};
  required = 0U;
  expect(arena_simulation_copy_d5_deception_v1(
             handle, &deception, sizeof(deception), &required) == ARENA_RESULT_OK &&
             deception.phase == ARENA_D5_REVELATION_AWAITING_CONFRONTATION_V1 &&
             deception.available_evidence_count == 1U &&
             deception.presented_concealed_fields != 0U &&
             deception.struct_size == sizeof(deception) &&
             deception.abi_version == ARENA_D5_CONSEQUENCE_ABI_VERSION_V1,
         "v1 retains its exact bounded sanitized faction-claim ABI");
  arena_d5_deception_v2 plural{};
  std::memset(&plural, 0xa5, sizeof(plural));
  expect(arena_simulation_copy_d5_deception_v2(
             handle, &plural, sizeof(plural) - 1U, &required) ==
                 ARENA_RESULT_BUFFER_TOO_SMALL &&
             required == sizeof(plural) &&
             reinterpret_cast<const unsigned char*>(&plural)[0] == 0xa5U,
         "plural accountability v2 size-negotiates without partial publication");
  std::memset(&plural, 0xa5, sizeof(plural));
  expect(arena_simulation_copy_d5_deception_v2(
             handle, &plural, sizeof(plural), &plural.base.struct_size) ==
                 ARENA_RESULT_OUTPUT_OVERLAP &&
             reinterpret_cast<const unsigned char*>(&plural)[0] == 0xa5U,
         "plural accountability v2 rejects overlapping outputs atomically");
  plural = {};
  expect(arena_simulation_copy_d5_deception_v2(
             handle, &plural, sizeof(plural), &required) == ARENA_RESULT_OK &&
             plural.base.phase == ARENA_D5_REVELATION_AWAITING_CONFRONTATION_V1 &&
             plural.base.struct_size == sizeof(plural) &&
             plural.base.abi_version == ARENA_D5_CONSEQUENCE_ABI_VERSION_V2 &&
             plural.perspective_count == 2U &&
             plural.perspectives[0].observer_kind ==
                 ARENA_D5_ACCOUNTABILITY_PLAYER_V1 &&
             plural.perspectives[1].observer_kind ==
                 ARENA_D5_ACCOUNTABILITY_DECEIVER_FACTION_V1 &&
             plural.perspectives[1].observer_primary_id ==
                 plural.base.deceiver_faction_content_id &&
             plural.perspectives[2].known_fields == 0U &&
             plural.perspectives[3].known_fields == 0U,
         "v7 exposes only the two currently knowable accountability perspectives before confrontation");

  std::uint32_t unresolved_save_bytes = 0U;
  expect(arena_simulation_export_resumable_v5(
             handle, nullptr, 0U, &unresolved_save_bytes) ==
             ARENA_RESULT_BUFFER_TOO_SMALL &&
             unresolved_save_bytes != 0U,
         "the unresolved deception branch size-negotiates a canonical save");
  std::vector<std::uint8_t> unresolved_save(unresolved_save_bytes);
  expect(arena_simulation_export_resumable_v5(
             handle, unresolved_save.data(),
             static_cast<std::uint32_t>(unresolved_save.size()),
             &unresolved_save_bytes) == ARENA_RESULT_OK,
         "the unresolved deception branch exports before either aftermath");
  Simulation sealed_candidate(product_config);
  arena_simulation_handle sealed_handle = 0U;
  arena_simulation_restore_receipt_v5 sealed_restore{};
  expect(latticewake::interop::publish_bootstrapped_simulation_v6(
             std::move(sealed_candidate), &sealed_handle) == ARENA_RESULT_OK &&
             arena_simulation_replace_from_resumable_v5(
                 sealed_handle, unresolved_save.data(),
                 static_cast<std::uint32_t>(unresolved_save.size()),
                 &sealed_restore, sizeof(sealed_restore), &required) ==
                 ARENA_RESULT_OK,
         "a second authority cold-restores the unresolved branch for the alternate moral outcome");
  arena_d5_deception_v1 sealed_deception{};
  arena_d5_consequence_v1 sealed_consequence{};
  expect(arena_simulation_copy_d5_deception_v1(
             sealed_handle, &sealed_deception, sizeof(sealed_deception),
             &required) == ARENA_RESULT_OK &&
             arena_simulation_copy_d5_consequence_v1(
                 sealed_handle, &sealed_consequence, sizeof(sealed_consequence),
                 &required) == ARENA_RESULT_OK,
         "the alternate branch restores exact deception and consequence roots");
  arena_d5_confrontation_request_v1 sealed_confrontation{
      .struct_size = sizeof(arena_d5_confrontation_request_v1),
      .abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1,
      .expected_campaign_hash = sealed_deception.campaign_hash,
      .expected_evidence_chain_head = sealed_deception.evidence_chain_head};
  arena_d5_confrontation_receipt_v1 sealed_confrontation_receipt{};
  expect(arena_simulation_confront_d5_deception_v1(
             sealed_handle, &sealed_confrontation,
             &sealed_confrontation_receipt,
             sizeof(sealed_confrontation_receipt), &required) ==
             ARENA_RESULT_OK,
         "the cold-restored alternate branch commits the same harmed-party evidence");
  arena_d5_aftermath_request_v1 sealed_aftermath{
      .struct_size = sizeof(arena_d5_aftermath_request_v1),
      .abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1,
      .choice = ARENA_D5_AFTERMATH_SEAL_WAKE_V1,
      .reserved_must_be_zero = 0U,
      .expected_campaign_hash = sealed_confrontation_receipt.campaign_hash,
      .expected_consequence_head = sealed_consequence.consequence_head};
  arena_d5_aftermath_receipt_v1 sealed_aftermath_receipt{};
  arena_d5_deception_v2 sealed_plural{};
  expect(arena_simulation_choose_d5_aftermath_v1(
             sealed_handle, &sealed_aftermath, &sealed_aftermath_receipt,
             sizeof(sealed_aftermath_receipt), &required) == ARENA_RESULT_OK &&
             sealed_aftermath_receipt.choice ==
                 ARENA_D5_AFTERMATH_SEAL_WAKE_V1 &&
             arena_simulation_copy_d5_deception_v2(
                 sealed_handle, &sealed_plural, sizeof(sealed_plural),
                 &required) == ARENA_RESULT_OK &&
             sealed_plural.perspective_count == 4U &&
             sealed_plural.perspectives[0].complicity == 85 &&
             sealed_plural.perspectives[1].trust == 40 &&
             sealed_plural.perspectives[2].trust == -80 &&
             sealed_plural.perspectives[2].repair == -20 &&
             sealed_plural.perspectives[3].grief == 100 &&
             sealed_plural.perspectives[3].complicity == 100,
         "Seal Wake preserves plural disagreement and records severe harmed-party complicity without inventing a universal score");
  expect(arena_simulation_destroy(sealed_handle) == ARENA_RESULT_OK,
         "the alternate consequence handle releases normally");
  arena_d5_confrontation_request_v1 confrontation{
      .struct_size = sizeof(arena_d5_confrontation_request_v1),
      .abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1,
      .expected_campaign_hash = deception.campaign_hash,
      .expected_evidence_chain_head = deception.evidence_chain_head};
  arena_d5_confrontation_receipt_v1 confrontation_receipt{};
  expect(arena_simulation_confront_d5_deception_v1(
             handle, &confrontation, &confrontation_receipt,
             sizeof(confrontation_receipt), &required) == ARENA_RESULT_OK &&
             confrontation_receipt.status == ARENA_D5_CONFRONTATION_COMMITTED_V1 &&
             confrontation_receipt.available_evidence_count == 2U,
         "v7 commits the harmed faction causal revelation before aftermath choice");
  expect(arena_simulation_copy_d5_deception_v2(
             handle, &plural, sizeof(plural), &required) ==
             ARENA_RESULT_OK &&
             plural.perspective_count == 4U &&
             plural.perspectives[2].observer_kind ==
                 ARENA_D5_ACCOUNTABILITY_HARMED_FACTION_V1 &&
             plural.perspectives[2].observer_primary_id ==
                 plural.base.harmed_faction_content_id &&
             plural.perspectives[2].complicity == 70 &&
             plural.perspectives[3].observer_kind ==
                 ARENA_D5_ACCOUNTABILITY_HARMED_ACTOR_V1 &&
             plural.perspectives[3].observer_primary_id ==
                 plural.base.harmed_actor_universe_generation &&
             plural.perspectives[3].observer_secondary_id ==
                 plural.base.harmed_actor_spawn_serial &&
             plural.perspectives[3].repair == 0,
         "confrontation reveals distinct harmed-faction and harmed-survivor appraisals without collapsing them into one score");
  aftermath.expected_campaign_hash = confrontation_receipt.campaign_hash;
  expect(arena_simulation_choose_d5_aftermath_v1(
             handle, &aftermath, &aftermath_receipt, sizeof(aftermath_receipt),
             &required) == ARENA_RESULT_OK &&
             aftermath_receipt.status == ARENA_D5_CONSEQUENCE_SELECTED_V1 &&
             aftermath_receipt.committed == 1U &&
             aftermath_receipt.choice == ARENA_D5_AFTERMATH_BIND_WITNESS_V1 &&
             aftermath_receipt.route_condition == ARENA_D5_ROUTE_CONCORD_AVAILABLE_V1 &&
             aftermath_receipt.recovery_route_available == 1U &&
             aftermath_receipt.campaign_hash != unresolved_campaign_hash &&
             aftermath_receipt.consequence_head == unresolved_consequence_head &&
             aftermath_receipt.affected_faction_content_id != 0U &&
             aftermath_receipt.affected_faction_stewardship_delta == 1 &&
             aftermath_receipt.affected_scar_event_id != 0U &&
             arena_simulation_copy_d5_consequence_v1(
                 handle, &consequence, sizeof(consequence), &required) == ARENA_RESULT_OK &&
             consequence.choice == ARENA_D5_AFTERMATH_BIND_WITNESS_V1 &&
             consequence.route_condition == ARENA_D5_ROUTE_CONCORD_AVAILABLE_V1 &&
             consequence.recovery_route_available == 1U &&
             consequence.affected_actor_spawn_serial != 0U &&
             arena_simulation_copy_d5_route_previews_v7(
                 handle, &routes, sizeof(routes), &required) == ARENA_RESULT_OK &&
             routes.routes[0].ready == 1U && routes.routes[1].ready == 0U &&
             arena_simulation_copy_d5_campaign_snapshot_v7(
                 handle, &snapshot, sizeof(snapshot), &required) == ARENA_RESULT_OK &&
             snapshot.campaign_hash == consequence.campaign_hash,
         "v7 commits Bind Witness once and discloses its exact actor, faction, scar, and Concord route consequences");
  expect(arena_simulation_copy_d5_deception_v2(
             handle, &plural, sizeof(plural), &required) ==
             ARENA_RESULT_OK &&
             plural.perspective_count == 4U &&
             plural.perspectives[0].repair == 70 &&
             plural.perspectives[1].legitimacy == -40 &&
             plural.perspectives[2].trust == 30 &&
             plural.perspectives[2].repair == 65 &&
             plural.perspectives[3].grief == 80,
         "Bind Witness changes each observer's plural accountability facets while preserving grief and disagreement");
  aftermath.expected_campaign_hash = consequence.campaign_hash;
  aftermath.expected_consequence_head = consequence.consequence_head;
  expect(arena_simulation_choose_d5_aftermath_v1(
             handle, &aftermath, &aftermath_receipt, sizeof(aftermath_receipt),
             &required) == ARENA_RESULT_D5_AFTERMATH_REJECTED &&
             aftermath_receipt.status == ARENA_D5_CONSEQUENCE_DUPLICATE_CHOICE_V1 &&
             aftermath_receipt.committed == 0U &&
             aftermath_receipt.campaign_hash == consequence.campaign_hash &&
             aftermath_receipt.consequence_head == consequence.consequence_head,
         "v7 rejects a second moral choice and preserves the already committed consequence head");

  arena_d5_projection_v1 semantic{};
  std::memset(&semantic, 0xa5, sizeof(semantic));
  required = 0U;
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &semantic, sizeof(semantic) - 1U, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(semantic) &&
             reinterpret_cast<const unsigned char*>(&semantic)[0] == 0xa5U,
         "D5 semantic projection size-negotiates without publishing partial bytes");
  std::memset(&semantic, 0xa5, sizeof(semantic));
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &semantic, sizeof(semantic), &semantic.struct_size) ==
             ARENA_RESULT_OUTPUT_OVERLAP &&
             reinterpret_cast<const unsigned char*>(&semantic)[0] == 0xa5U,
         "D5 semantic projection rejects overlapping outputs atomically");
  required = 0U;
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &semantic, sizeof(semantic), &required) == ARENA_RESULT_OK &&
             required == sizeof(semantic) && semantic.struct_size == sizeof(semantic) &&
             semantic.abi_version == ARENA_D5_PROJECTION_ABI_VERSION_V1 &&
             semantic.campaign_hash == snapshot.campaign_hash &&
             semantic.d5_authority_head == snapshot.canonical_head &&
             semantic.tick == snapshot.tick && semantic.dimension == 5U &&
             semantic.disclosed_axis_mask == UINT16_C(0x1f) &&
             semantic.axes[4].axis_index == 4U &&
             semantic.axes[4].role == ARENA_D5_AXIS_ROLE_COUNTERFOLD_PURSUIT_PHASE_V1 &&
             semantic.axes[4].hidden_in_3d_projection == 1U &&
             semantic.routes[0].ready == 1U && semantic.routes[1].ready == 0U &&
             semantic.dimension_cue.text != 0U && semantic.dimension_cue.shape != 0U &&
             semantic.dimension_cue.tone != 0U && semantic.dimension_cue.haptic != 0U,
         "the public C ABI copies one exact stamped and multimodal D5 semantic projection");
  struct OversizedProjectionBuffer final {
    arena_d5_projection_v1 value{};
    std::array<unsigned char, 16> tail{};
  } oversized;
  oversized.tail.fill(0x5aU);
  required = 0U;
  expect(arena_simulation_copy_d5_projection_v1(
             handle, &oversized.value, sizeof(oversized), &required) == ARENA_RESULT_OK &&
             required == sizeof(oversized.value) &&
             std::ranges::all_of(oversized.tail, [](unsigned char byte) { return byte == 0x5aU; }),
         "D5 semantic projection preserves oversized caller-buffer tails");

  auto submit = [&](arena_d5_intent_kind_v7 kind, std::uint64_t route_id,
                    std::uint64_t transition_id, std::uint64_t authority_head,
                    std::uint64_t target_tick, const arena_d5_seam_preview_v7* preview,
                    arena_d5_intent_receipt_v7& receipt) {
    const arena_d5_intent_v7 intent{.struct_size = sizeof(arena_d5_intent_v7),
                                    .abi_version = ARENA_SIMULATION_ABI_VERSION_V7,
                                    .kind = kind,
                                    .reserved_must_be_zero = 0U,
                                    .route_id = route_id,
                                    .transition_id = transition_id,
                                    .authority_head = authority_head,
                                    .target_tick = target_tick};
    return arena_simulation_submit_d5_intent_v7(handle, &intent, preview, &receipt,
                                                sizeof(receipt), &required);
  };
  arena_d5_intent_receipt_v7 select_receipt{};
  const auto route = routes.routes[0];
  expect(submit(ARENA_D5_INTENT_SELECT_ROUTE_V7, route.route_id, 0U,
                route.authority_head, 0U, nullptr, select_receipt) == ARENA_RESULT_OK &&
             select_receipt.status == ARENA_D5_INTENT_COMMITTED_V7,
         "v7 selects a disclosed route through the canonical campaign authority");
  arena_d5_route_step_preview_v7 step{};
  arena_d5_deception_v2 selected_deception{};
  expect(arena_simulation_acquire_d5_route_step_preview_v7(
             handle, route.route_id, 0U, &step, sizeof(step), &required) == ARENA_RESULT_OK &&
             step.ready == 1U && step.route_id == route.route_id && step.step_index == 0U &&
             step.step_kind == ARENA_D5_ROUTE_STEP_ORDINARY_EDGE_V7 &&
             step.authority_head == select_receipt.canonical_head && step.transition_id != 0U &&
             step.target_disclosed == 1U && step.target_node_id != 0U,
         "v7 acquires the exact copied ordinary route step from campaign authority");
  expect(arena_simulation_copy_d5_deception_v2(
             handle, &selected_deception, sizeof(selected_deception),
             &required) == ARENA_RESULT_OK,
         "the selected live campaign exposes its stamped accountability view");
  std::uint32_t selected_save_bytes = 0U;
  expect(arena_simulation_export_resumable_v5(handle, nullptr, 0U,
                                               &selected_save_bytes) ==
                 ARENA_RESULT_BUFFER_TOO_SMALL &&
             selected_save_bytes != 0U,
         "a selected D5 campaign save size-negotiates before cold continuation");
  std::vector<std::uint8_t> selected_save(selected_save_bytes);
  expect(arena_simulation_export_resumable_v5(
             handle, selected_save.data(),
             static_cast<std::uint32_t>(selected_save.size()),
             &selected_save_bytes) == ARENA_RESULT_OK,
         "a selected D5 campaign saves before its successor intent");
  Simulation imported_candidate(product_config);
  arena_simulation_handle imported_handle = 0;
  arena_simulation_restore_receipt_v5 imported_restore{};
  expect(latticewake::interop::publish_bootstrapped_simulation_v6(
             std::move(imported_candidate), &imported_handle) == ARENA_RESULT_OK &&
             imported_handle != 0U &&
             arena_simulation_replace_from_resumable_v5(
                 imported_handle, selected_save.data(),
                 static_cast<std::uint32_t>(selected_save.size()),
                 &imported_restore, sizeof(imported_restore), &required) ==
                 ARENA_RESULT_OK,
         "a fresh handle cold-imports the selected D5 campaign");
  arena_d5_campaign_snapshot_v7 imported_snapshot{};
  arena_d5_deception_v2 imported_deception{};
  arena_d5_intent_v7 imported_edge{.struct_size = sizeof(arena_d5_intent_v7),
                                   .abi_version = ARENA_SIMULATION_ABI_VERSION_V7,
                                   .kind = ARENA_D5_INTENT_TRAVERSE_ORDINARY_EDGE_V7,
                                   .reserved_must_be_zero = 0U,
                                   .route_id = route.route_id,
                                   .transition_id = step.transition_id,
                                   .authority_head = select_receipt.canonical_head,
                                   .target_tick = 0U};
  arena_d5_intent_receipt_v7 imported_edge_receipt{};
  expect(arena_simulation_copy_d5_campaign_snapshot_v7(
             imported_handle, &imported_snapshot, sizeof(imported_snapshot),
             &required) == ARENA_RESULT_OK &&
             imported_snapshot.canonical_head == select_receipt.canonical_head &&
             arena_simulation_copy_d5_deception_v2(
                 imported_handle, &imported_deception,
                 sizeof(imported_deception), &required) == ARENA_RESULT_OK &&
             std::memcmp(&imported_deception, &selected_deception,
                         sizeof(imported_deception)) == 0 &&
             arena_simulation_submit_d5_intent_v7(
                 imported_handle, &imported_edge, nullptr, &imported_edge_receipt,
                 sizeof(imported_edge_receipt), &required) == ARENA_RESULT_OK &&
             imported_edge_receipt.status == ARENA_D5_INTENT_COMMITTED_V7 &&
             arena_simulation_copy_d5_campaign_snapshot_v7(
                 imported_handle, &imported_snapshot, sizeof(imported_snapshot),
                 &required) == ARENA_RESULT_OK,
         "a cold-imported D5 campaign reconstructs the exact plural accountability view and admits its next legal successor intent");
  std::uint32_t imported_replay_bytes = 0U;
  expect(arena_simulation_export_replay_v5(imported_handle, nullptr, 0U,
                                            &imported_replay_bytes) ==
                 ARENA_RESULT_BUFFER_TOO_SMALL &&
             imported_replay_bytes != 0U,
         "a cold-imported D5 continuation size-negotiates its replay segment");
  std::vector<std::uint8_t> imported_replay_wire(imported_replay_bytes);
  latticewake::persistence::Replay imported_replay{};
  latticewake::sim::ImmutableSnapshot imported_replayed{};
  expect(arena_simulation_export_replay_v5(
             imported_handle, imported_replay_wire.data(),
             static_cast<std::uint32_t>(imported_replay_wire.size()),
             &imported_replay_bytes) == ARENA_RESULT_OK &&
             latticewake::persistence::decode_replay(
                 std::as_bytes(std::span(imported_replay_wire)), imported_replay) ==
                 latticewake::persistence::ArtifactError::None &&
             imported_replay.d5_segment_anchor.has_value() &&
             !imported_replay.d5_cutover.has_value() &&
             latticewake::persistence::replay_cold(imported_replay,
                                                    imported_replayed) ==
                 latticewake::persistence::ArtifactError::None &&
             imported_replayed.canonical_hash == imported_snapshot.campaign_hash,
         "public replay emits and cold-replays the imported D5 segment root");
  expect(arena_simulation_destroy(imported_handle) == ARENA_RESULT_OK,
         "cold-imported D5 continuation releases its temporary handle");
  arena_d5_route_step_preview_v7 stale_step = step;
  arena_d5_intent_receipt_v7 edge_receipt{};
  expect(submit(ARENA_D5_INTENT_TRAVERSE_ORDINARY_EDGE_V7, route.route_id,
                step.transition_id, step.authority_head, 0U, nullptr, edge_receipt) ==
             ARENA_RESULT_OK &&
             edge_receipt.status == ARENA_D5_INTENT_COMMITTED_V7,
         "v7 traverses the selected ordinary D5 route step without imported fixture topology");
  arena_d5_route_step_preview_v7 unavailable_step{};
  const auto head_after_edge = edge_receipt.canonical_head;
  const auto product_policy =
      latticewake::universe::progression::make_d5_live_product_fixture();
  expect(arena_simulation_acquire_d5_route_step_preview_v7(
             handle, route.route_id, 0U, &unavailable_step, sizeof(unavailable_step), &required) ==
             ARENA_RESULT_D5_INTENT_REJECTED && unavailable_step.ready == 0U &&
             arena_simulation_acquire_d5_route_step_preview_v7(
                 handle, route.route_id, 1U, &unavailable_step, sizeof(unavailable_step),
                 &required) == ARENA_RESULT_D5_INTENT_REJECTED && unavailable_step.ready == 0U &&
             arena_simulation_acquire_d5_route_step_preview_v7(
                 handle, product_policy.routes[1].route_id, 0U, &unavailable_step,
                 sizeof(unavailable_step), &required) == ARENA_RESULT_D5_INTENT_REJECTED &&
             unavailable_step.ready == 0U &&
             submit(ARENA_D5_INTENT_TRAVERSE_ORDINARY_EDGE_V7, route.route_id,
                    stale_step.transition_id, stale_step.authority_head, 0U, nullptr,
                    edge_receipt) == ARENA_RESULT_D5_PREVIEW_STALE &&
             arena_simulation_copy_d5_campaign_snapshot_v7(handle, &snapshot,
                                                            sizeof(snapshot), &required) ==
                 ARENA_RESULT_OK && snapshot.canonical_head == head_after_edge,
         "v7 stale, wrong-route, out-of-range, and seam route-step requests fail closed without mutation");
  arena_d5_seam_preview_v7 seam{};
  expect(arena_simulation_acquire_d5_seam_preview_v7(handle, route.route_id, &seam,
                                                     sizeof(seam), &required) == ARENA_RESULT_OK &&
             seam.ready == 1U && seam.authority_head == edge_receipt.canonical_head,
         "v7 derives a copied bounded seam preview from the same campaign handle");
  arena_d5_seam_preview_v7 tampered = seam;
  ++tampered.remaining_energy;
  arena_d5_intent_receipt_v7 seam_receipt{};
  const auto head_before_tamper = edge_receipt.canonical_head;
  expect(submit(ARENA_D5_INTENT_COMMIT_SEAM_V7, route.route_id, seam.seam_id,
                seam.authority_head, seam.observation_tick, &tampered, seam_receipt) ==
             ARENA_RESULT_D5_PREVIEW_TAMPERED &&
             arena_simulation_copy_d5_campaign_snapshot_v7(handle, &snapshot,
                                                            sizeof(snapshot), &required) ==
                 ARENA_RESULT_OK && snapshot.canonical_head == head_before_tamper,
         "v7 tampered seam preview rejects atomically without changing campaign authority");
  expect(submit(ARENA_D5_INTENT_COMMIT_SEAM_V7, route.route_id, seam.seam_id,
                seam.authority_head, seam.observation_tick, &seam, seam_receipt) ==
             ARENA_RESULT_OK && seam_receipt.status == ARENA_D5_INTENT_COMMITTED_V7,
         "v7 commits only the exact native-issued seam preview");
  arena_d5_intent_receipt_v7 settle_receipt{};
  expect(submit(ARENA_D5_INTENT_SETTLE_TRANSIT_V7, route.route_id, 0U,
                seam_receipt.canonical_head, seam.arrival_tick, nullptr, settle_receipt) ==
             ARENA_RESULT_OK && settle_receipt.status == ARENA_D5_INTENT_COMMITTED_V7 &&
             arena_simulation_copy_d5_campaign_snapshot_v7(handle, &snapshot,
                                                            sizeof(snapshot), &required) ==
                 ARENA_RESULT_OK && snapshot.objective_complete == 1U && snapshot.axes[4] == 1,
         "v7 completes the D5 route with its successor axis becoming canonical state");

  const auto completed_snapshot = snapshot;
  std::uint32_t save_bytes = 0;
  expect(arena_simulation_export_resumable_v5(handle, nullptr, 0U, &save_bytes) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && save_bytes != 0U,
         "the public save boundary size-negotiates a D5 campaign artifact");
  std::vector<std::uint8_t> save(save_bytes);
  expect(arena_simulation_export_resumable_v5(handle, save.data(),
                                               static_cast<std::uint32_t>(save.size()),
                                               &save_bytes) == ARENA_RESULT_OK,
         "the public save boundary exports the complete D5 campaign image");
  latticewake::persistence::ResumableSave decoded_save{};
  expect(latticewake::persistence::decode_resumable_save(
             std::as_bytes(std::span(save)), decoded_save) ==
                 latticewake::persistence::ArtifactError::None &&
             decoded_save.phase == latticewake::sim::progression::CampaignPhase::D5 &&
             decoded_save.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::CampaignStateV11,
         "current public D5 saves identify their evidence-bearing v11 campaign schema");
  std::uint32_t replay_bytes = 0;
  expect(arena_simulation_export_replay_v5(handle, nullptr, 0U, &replay_bytes) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && replay_bytes != 0U,
         "the public replay boundary size-negotiates the D4-to-D5 transcript");
  std::vector<std::uint8_t> replay_wire(replay_bytes);
  latticewake::persistence::Replay replay{};
  latticewake::sim::ImmutableSnapshot replayed{};
  expect(arena_simulation_export_replay_v5(
             handle, replay_wire.data(), static_cast<std::uint32_t>(replay_wire.size()),
             &replay_bytes) == ARENA_RESULT_OK &&
             latticewake::persistence::decode_replay(
                 std::as_bytes(std::span(replay_wire)), replay) ==
                 latticewake::persistence::ArtifactError::None &&
             replay.d5_cutover.has_value() && !replay.d5_intents.empty() &&
             replay.d5_final_checkpoint.has_value() &&
             replay.d5_final_checkpoint->intent_count == replay.d5_intents.size() &&
             replay.d5_final_checkpoint->canonical_hash == completed_snapshot.campaign_hash &&
             latticewake::persistence::replay_cold(replay, replayed) ==
                 latticewake::persistence::ArtifactError::None &&
             replayed.dimension == 5U &&
             replayed.canonical_hash == completed_snapshot.campaign_hash,
         "public replay bytes carry the D5 cutover, intents, terminal checkpoint, and cold parity");
  auto tampered_save = save;
  tampered_save.back() ^= UINT8_C(1);
  arena_simulation_restore_receipt_v5 restore_receipt{};
  auto receipt_required = std::uint32_t{0};
  expect(arena_simulation_replace_from_resumable_v5(
             handle, tampered_save.data(), static_cast<std::uint32_t>(tampered_save.size()),
             &restore_receipt,
             sizeof(restore_receipt), &receipt_required) == ARENA_RESULT_PERSISTENCE_REJECTED &&
             arena_simulation_copy_d5_campaign_snapshot_v7(handle, &snapshot,
                                                            sizeof(snapshot), &required) ==
                 ARENA_RESULT_OK && snapshot.campaign_hash == completed_snapshot.campaign_hash &&
             snapshot.canonical_head == completed_snapshot.canonical_head,
         "a tampered public D5 save rejects without changing campaign authority");
  const auto restore_result = arena_simulation_replace_from_resumable_v5(
      handle, save.data(), static_cast<std::uint32_t>(save.size()), &restore_receipt,
      sizeof(restore_receipt), &receipt_required);
  const auto restored_snapshot_result = arena_simulation_copy_d5_campaign_snapshot_v7(
      handle, &snapshot, sizeof(snapshot), &required);
  const bool restore_matches = restore_result == ARENA_RESULT_OK &&
             restore_receipt.restored == 1U &&
             restore_receipt.canonical_hash == completed_snapshot.campaign_hash &&
             restored_snapshot_result == ARENA_RESULT_OK && snapshot.campaign_phase == 5U &&
             snapshot.campaign_hash == completed_snapshot.campaign_hash &&
             snapshot.canonical_head == completed_snapshot.canonical_head &&
             snapshot.axes[4] == completed_snapshot.axes[4] &&
             snapshot.selected_route_id == completed_snapshot.selected_route_id;
  if (!restore_matches) {
    std::cerr << "D5 restore diagnostics result=" << restore_result
              << " restored=" << restore_receipt.restored
              << " receipt_hash=" << restore_receipt.canonical_hash
              << " snapshot_result=" << restored_snapshot_result
              << " phase=" << snapshot.campaign_phase
              << " campaign_hash=" << snapshot.campaign_hash
              << " expected_campaign_hash=" << completed_snapshot.campaign_hash
              << " head=" << snapshot.canonical_head
              << " expected_head=" << completed_snapshot.canonical_head
              << " x5=" << snapshot.axes[4]
              << " expected_x5=" << completed_snapshot.axes[4]
              << " route=" << snapshot.selected_route_id
              << " expected_route=" << completed_snapshot.selected_route_id << '\n';
  }
  expect(restore_matches,
         "the public restore boundary cold-restores the exact D5 phase, route, x5, and hash");

  Simulation cold_candidate(product_config);
  arena_simulation_handle cold_handle = 0;
  arena_simulation_restore_receipt_v5 cold_restore{};
  expect(latticewake::interop::publish_bootstrapped_simulation_v6(
             std::move(cold_candidate), &cold_handle) == ARENA_RESULT_OK &&
             cold_handle != 0 &&
             arena_simulation_replace_from_resumable_v5(
                 cold_handle, save.data(), static_cast<std::uint32_t>(save.size()),
                 &cold_restore, sizeof(cold_restore), &receipt_required) == ARENA_RESULT_OK,
         "a fresh compatible authority cold-restores the public v8 D5 campaign save");
  arena_d5_campaign_snapshot_v7 cold_snapshot{};
  arena_d5_intent_v7 after_completion{.struct_size = sizeof(arena_d5_intent_v7),
                                      .abi_version = ARENA_SIMULATION_ABI_VERSION_V7,
                                      .kind = ARENA_D5_INTENT_SELECT_ROUTE_V7,
                                      .reserved_must_be_zero = 0U,
                                      .route_id = route.route_id,
                                      .transition_id = 0U,
                                      .authority_head = completed_snapshot.canonical_head,
                                      .target_tick = 0U};
  arena_d5_intent_receipt_v7 cold_continuation{};
  expect(arena_simulation_copy_d5_campaign_snapshot_v7(
             cold_handle, &cold_snapshot, sizeof(cold_snapshot), &required) ==
                 ARENA_RESULT_OK &&
             cold_snapshot.campaign_hash == completed_snapshot.campaign_hash &&
             cold_snapshot.canonical_head == completed_snapshot.canonical_head &&
             arena_simulation_submit_d5_intent_v7(
                 cold_handle, &after_completion, nullptr, &cold_continuation,
                 sizeof(cold_continuation), &required) == ARENA_RESULT_D5_INTENT_REJECTED &&
             cold_continuation.status == ARENA_D5_INTENT_ILLEGAL_ROUTE_V7 &&
             arena_simulation_copy_d5_campaign_snapshot_v7(
                 cold_handle, &cold_snapshot, sizeof(cold_snapshot), &required) ==
                 ARENA_RESULT_OK &&
             cold_snapshot.campaign_hash == completed_snapshot.campaign_hash,
         "cold-restored v8 campaign preserves post-completion continuation semantics and authority");

  arena_d6_capabilities_v1 d6_capabilities{};
  required = 0U;
  expect(arena_simulation_get_d6_capabilities_v1(
             &d6_capabilities, sizeof(d6_capabilities), &required) ==
                 ARENA_RESULT_OK &&
             required == sizeof(d6_capabilities) &&
             d6_capabilities.dimension == 6U &&
             d6_capabilities.axis_count == 6U &&
             d6_capabilities.route_count == 2U &&
             d6_capabilities.feature_flags == ARENA_D6_PUBLIC_CAPABILITIES_ALL_V1,
         "D6 public capabilities disclose the bounded product-owned topology seam");

  arena_d6_cutover_request_v1 d6_request{
      .struct_size = sizeof(d6_request),
      .abi_version = ARENA_D6_ABI_VERSION_V1,
      .expected_d5_campaign_hash = completed_snapshot.campaign_hash,
      .cancellation_requested = 0U,
      .reserved_must_be_zero = 0U};
  arena_d6_admission_receipt_v1 d6_receipt{};
  required = UINT32_C(0xabcdef01);
  auto cancelled_d6_request = d6_request;
  cancelled_d6_request.cancellation_requested = 1U;
  std::memset(&d6_receipt, 0x5a, sizeof(d6_receipt));
  const auto cancelled_d6_before = d6_receipt;
  expect(arena_simulation_cut_over_to_d6_v1(
             handle, &cancelled_d6_request, &d6_receipt, sizeof(d6_receipt),
             &required) == ARENA_RESULT_D6_CANCELLED &&
             std::memcmp(&d6_receipt, &cancelled_d6_before, sizeof(d6_receipt)) == 0 &&
             required == UINT32_C(0xabcdef01),
         "D6 public cancellation precedes admission work and preserves caller outputs");
  auto stale_d6_request = d6_request;
  ++stale_d6_request.expected_d5_campaign_hash;
  std::memset(&d6_receipt, 0xa5, sizeof(d6_receipt));
  const auto d6_receipt_before = d6_receipt;
  expect(arena_simulation_cut_over_to_d6_v1(
             handle, &stale_d6_request, &d6_receipt, sizeof(d6_receipt),
             &required) == ARENA_RESULT_D6_STALE &&
             std::memcmp(&d6_receipt, &d6_receipt_before,
                         sizeof(d6_receipt)) == 0 &&
             required == UINT32_C(0xabcdef01),
         "stale D5 freshness rejects D6 without changing any caller output");
  d6_receipt = {};
  required = 0U;
  expect(arena_simulation_cut_over_to_d6_v1(
             handle, &d6_request, &d6_receipt, sizeof(d6_receipt), &required) ==
                 ARENA_RESULT_OK &&
             required == sizeof(d6_receipt) && d6_receipt.committed == 1U &&
             d6_receipt.admission_kind == ARENA_D6_ADMISSION_KIND_LIVE_V1 &&
             d6_receipt.predecessor_campaign_hash ==
                 completed_snapshot.campaign_hash &&
             d6_receipt.d6_canonical_hash != 0U &&
             d6_receipt.authority_head == completed_snapshot.campaign_hash,
         "public D6 cutover consumes only native product trust on the same handle");

  arena_d6_semantic_v1 d6_semantic{};
  required = 0U;
  expect(arena_simulation_copy_d6_semantic_v1(
             handle, &d6_semantic, sizeof(d6_semantic), &required) ==
                 ARENA_RESULT_OK &&
             required == sizeof(d6_semantic) && d6_semantic.dimension == 6U &&
             d6_semantic.source_generation == d6_semantic.tick + 1U &&
             d6_semantic.canonical_hash == d6_receipt.d6_canonical_hash &&
             d6_semantic.projection.hidden_axis_mask == UINT16_C(0x0038) &&
             d6_semantic.projection.view_axes[0] == 0U &&
             d6_semantic.projection.view_axes[2] == 2U &&
             d6_semantic.routes[0].required_axis_mask == UINT16_C(0x0020) &&
             d6_semantic.routes[0].touched_axis_mask == UINT16_C(0x0023) &&
             d6_semantic.threat_resolution_operational == 0U &&
             d6_semantic.consequence_flags ==
                 (ARENA_D6_CONSEQUENCE_ENERGY_SPEND_ENFORCED_V1 |
                  ARENA_D6_CONSEQUENCE_COOLDOWN_ENFORCED_V1) &&
             d6_semantic.dimension_identity.pattern != 0U,
         "public D6 semantic copy preserves topology and traversal-consequence truth");

  arena_d6_intent_receipt_v1 d6_intent_receipt{};
  arena_d6_intent_v1 select_d6{.struct_size = sizeof(select_d6),
                                .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
                                .kind = ARENA_D6_INTENT_SELECT_ROUTE_V1,
                                .reserved_must_be_zero = 0U,
                                .route_id = d6_semantic.routes[0].route_id,
                                .transition_id = 0U,
                                .authority_head = d6_semantic.canonical_head,
                                .target_tick = 0U};
  auto stale_d6 = select_d6;
  stale_d6.authority_head ^= UINT64_C(1);
  const auto d6_before_stale = d6_semantic;
  expect(arena_simulation_submit_d6_intent_v1(
             handle, &stale_d6, &d6_intent_receipt,
             sizeof(d6_intent_receipt), &required) ==
                 ARENA_RESULT_D6_INTENT_REJECTED &&
             d6_intent_receipt.status == ARENA_D6_INTENT_STALE_AUTHORITY_V1 &&
             d6_intent_receipt.committed == 0U &&
             arena_simulation_copy_d6_semantic_v1(
                 handle, &d6_semantic, sizeof(d6_semantic), &required) ==
                 ARENA_RESULT_OK &&
             d6_semantic.canonical_hash == d6_before_stale.canonical_hash,
         "stale public D6 intents publish a complete rejection receipt without mutating topology");
  auto malformed_d6 = select_d6;
  malformed_d6.reserved_must_be_zero = 1U;
  std::memset(&d6_intent_receipt, 0xa5, sizeof(d6_intent_receipt));
  const auto malformed_receipt_before = d6_intent_receipt;
  required = UINT32_C(0x89abcdef);
  expect(arena_simulation_submit_d6_intent_v1(
             handle, &malformed_d6, &d6_intent_receipt,
             sizeof(d6_intent_receipt), &required) ==
                 ARENA_RESULT_INVALID_ARGUMENT &&
             std::memcmp(&d6_intent_receipt, &malformed_receipt_before,
                         sizeof(d6_intent_receipt)) == 0 &&
             required == UINT32_C(0x89abcdef),
         "malformed public D6 intents preserve receipt and required-size outputs");
  alignas(arena_d6_intent_v1)
      std::array<std::byte, sizeof(arena_d6_intent_v1)> overlapping_d6{};
  std::memcpy(overlapping_d6.data(), &select_d6, sizeof(select_d6));
  const auto overlapping_before = overlapping_d6;
  required = UINT32_C(0x10203040);
  expect(arena_simulation_submit_d6_intent_v1(
             handle,
             reinterpret_cast<const arena_d6_intent_v1*>(overlapping_d6.data()),
             reinterpret_cast<arena_d6_intent_receipt_v1*>(overlapping_d6.data()),
             sizeof(arena_d6_intent_receipt_v1), &required) ==
                 ARENA_RESULT_OUTPUT_OVERLAP &&
             overlapping_d6 == overlapping_before &&
             required == UINT32_C(0x10203040),
         "overlapping public D6 intent/receipt storage rejects without publication");
  expect(arena_simulation_submit_d6_intent_v1(
             handle, &select_d6, &d6_intent_receipt, sizeof(d6_intent_receipt),
             &required) == ARENA_RESULT_OK && d6_intent_receipt.committed == 1U,
         "public D6 route selection advances only the canonical topology authority");
  expect(arena_simulation_copy_d6_semantic_v1(
             handle, &d6_semantic, sizeof(d6_semantic), &required) == ARENA_RESULT_OK &&
             d6_semantic.transition_preview.ready == 1U,
         "selected public D6 route discloses its exact current transition");
  std::uint32_t d6_wait_count = 0U;
  if (d6_semantic.inherited_cooldown_until_tick > d6_semantic.tick) {
    const auto before_cooldown_rejections = d6_semantic;
    arena_d6_intent_v1 premature_commit{
        .struct_size = sizeof(premature_commit),
        .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
        .kind = ARENA_D6_INTENT_COMMIT_TRANSITION_V1,
        .reserved_must_be_zero = 0U,
        .route_id = d6_semantic.transition_preview.route_id,
        .transition_id = d6_semantic.transition_preview.transition_id,
        .authority_head = d6_semantic.canonical_head,
        .target_tick = d6_semantic.tick};
    expect(arena_simulation_submit_d6_intent_v1(
               handle, &premature_commit, &d6_intent_receipt,
               sizeof(d6_intent_receipt), &required) ==
                   ARENA_RESULT_D6_INTENT_REJECTED &&
               d6_intent_receipt.status == ARENA_D6_INTENT_COOLDOWN_ACTIVE_V1 &&
               arena_simulation_copy_d6_semantic_v1(
                   handle, &d6_semantic, sizeof(d6_semantic), &required) ==
                   ARENA_RESULT_OK &&
               d6_semantic.canonical_hash ==
                   before_cooldown_rejections.canonical_hash,
           "public D6 rejects transition commit during cooldown without mutation");
    arena_d6_intent_v1 wait_d6{.struct_size = sizeof(wait_d6),
                                .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
                                .kind = ARENA_D6_INTENT_ADVANCE_TO_COOLDOWN_V1,
                                .reserved_must_be_zero = 0U,
                                .route_id = 0U,
                                .transition_id = 0U,
                                .authority_head = d6_semantic.canonical_head,
                                .target_tick = d6_semantic.inherited_cooldown_until_tick};
    auto wrong_wait = wait_d6;
    ++wrong_wait.target_tick;
    expect(arena_simulation_submit_d6_intent_v1(
               handle, &wrong_wait, &d6_intent_receipt,
               sizeof(d6_intent_receipt), &required) ==
                   ARENA_RESULT_D6_INTENT_REJECTED &&
               d6_intent_receipt.status == ARENA_D6_INTENT_ILLEGAL_ADVANCE_V1 &&
               arena_simulation_copy_d6_semantic_v1(
                   handle, &d6_semantic, sizeof(d6_semantic), &required) ==
                   ARENA_RESULT_OK &&
               d6_semantic.canonical_hash ==
                   before_cooldown_rejections.canonical_hash,
           "public D6 rejects a noncanonical cooldown target without mutation");
    expect(arena_simulation_submit_d6_intent_v1(
               handle, &wait_d6, &d6_intent_receipt, sizeof(d6_intent_receipt),
               &required) == ARENA_RESULT_OK &&
               arena_simulation_copy_d6_semantic_v1(
                   handle, &d6_semantic, sizeof(d6_semantic), &required) ==
                   ARENA_RESULT_OK,
           "public D6 advances only to its exact canonical cooldown deadline");
    d6_wait_count = 1U;
  }
  const auto energy_before_commit = d6_semantic.inherited_energy;
  const auto energy_cost =
      d6_semantic.transition_preview.policy_expected_energy_cost;
  arena_d6_intent_v1 commit_d6{.struct_size = sizeof(commit_d6),
                                .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
                                .kind = ARENA_D6_INTENT_COMMIT_TRANSITION_V1,
                                .reserved_must_be_zero = 0U,
                                .route_id = d6_semantic.transition_preview.route_id,
                                .transition_id = d6_semantic.transition_preview.transition_id,
                                .authority_head = d6_semantic.canonical_head,
                                .target_tick = d6_semantic.tick};
  expect(arena_simulation_submit_d6_intent_v1(
             handle, &commit_d6, &d6_intent_receipt, sizeof(d6_intent_receipt),
             &required) == ARENA_RESULT_OK,
         "public D6 transition commit applies canonical traversal consequences");
  expect(arena_simulation_copy_d6_semantic_v1(
             handle, &d6_semantic, sizeof(d6_semantic), &required) == ARENA_RESULT_OK &&
             d6_semantic.transit_pending == 1U && d6_semantic.pending_transition_id != 0U &&
             d6_semantic.inherited_energy == energy_before_commit - energy_cost &&
             d6_semantic.consequence_flags ==
                 (ARENA_D6_CONSEQUENCE_TRANSIT_ARRIVAL_ENFORCED_V1 |
                  ARENA_D6_CONSEQUENCE_ENERGY_SPEND_ENFORCED_V1 |
                  ARENA_D6_CONSEQUENCE_COOLDOWN_ENFORCED_V1),
         "public D6 commit exposes energy spend, cooldown, and exact arrival timing");
  arena_d6_intent_v1 settle_d6{.struct_size = sizeof(settle_d6),
                                .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
                                .kind = ARENA_D6_INTENT_SETTLE_TRANSITION_V1,
                                .reserved_must_be_zero = 0U,
                                .route_id = d6_semantic.selected_route_id,
                                .transition_id = 0U,
                                .authority_head = d6_semantic.canonical_head,
                                .target_tick = d6_semantic.pending_arrival_tick};
  expect(arena_simulation_submit_d6_intent_v1(
             handle, &settle_d6, &d6_intent_receipt, sizeof(d6_intent_receipt),
             &required) == ARENA_RESULT_OK && d6_intent_receipt.committed == 1U,
         "public D6 settles only at the native-issued arrival tick");
  expect(arena_simulation_copy_d6_semantic_v1(
             handle, &d6_semantic, sizeof(d6_semantic), &required) == ARENA_RESULT_OK &&
             d6_semantic.transcript_entry_count == 3U + d6_wait_count &&
             d6_semantic.tick == d6_intent_receipt.committed_tick,
         "public D6 select/commit/settle advances the bounded canonical transcript");

  if (d6_semantic.inherited_cooldown_until_tick > d6_semantic.tick) {
    arena_d6_intent_v1 wait_d6{.struct_size = sizeof(wait_d6),
                                .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
                                .kind = ARENA_D6_INTENT_ADVANCE_TO_COOLDOWN_V1,
                                .reserved_must_be_zero = 0U,
                                .route_id = 0U,
                                .transition_id = 0U,
                                .authority_head = d6_semantic.canonical_head,
                                .target_tick = d6_semantic.inherited_cooldown_until_tick};
    expect(arena_simulation_submit_d6_intent_v1(
               handle, &wait_d6, &d6_intent_receipt, sizeof(d6_intent_receipt),
               &required) == ARENA_RESULT_OK &&
               arena_simulation_copy_d6_semantic_v1(
                   handle, &d6_semantic, sizeof(d6_semantic), &required) ==
                   ARENA_RESULT_OK &&
               d6_semantic.tick == d6_semantic.inherited_cooldown_until_tick,
           "settled D6 state can advance to the next lawful cooldown boundary");
  }

  std::uint32_t d6_wire_bytes = 0U;
  expect(arena_simulation_export_d6_wire_v1(handle, nullptr, 0U,
                                             &d6_wire_bytes) ==
                 ARENA_RESULT_BUFFER_TOO_SMALL &&
             d6_wire_bytes > 60U &&
             d6_wire_bytes <= ARENA_D6_MAX_WIRE_BYTES_V1,
         "public D6 persistence size-negotiates its bounded wire image");
  std::vector<std::uint8_t> d6_wire(d6_wire_bytes);
  expect(arena_simulation_export_d6_wire_v1(
             handle, d6_wire.data(), static_cast<std::uint32_t>(d6_wire.size()),
             &d6_wire_bytes) == ARENA_RESULT_OK,
         "public D6 persistence exports only the product-owned package");

  Simulation d6_cold_candidate(product_config);
  arena_simulation_handle d6_cold_handle = 0U;
  arena_d6_import_request_v1 d6_import{
      .struct_size = sizeof(d6_import),
      .abi_version = ARENA_D6_ABI_VERSION_V1,
      .cancellation_requested = 0U,
      .reserved_must_be_zero = 0U};
  arena_d6_admission_receipt_v1 d6_cold_receipt{};
  expect(latticewake::interop::publish_bootstrapped_simulation_v6(
             std::move(d6_cold_candidate), &d6_cold_handle) == ARENA_RESULT_OK,
         "fresh compatible handle is available for hostile D6 cold controls");
  auto cancelled_import = d6_import;
  cancelled_import.cancellation_requested = 1U;
  std::memset(&d6_cold_receipt, 0xa5, sizeof(d6_cold_receipt));
  const auto cancelled_import_before = d6_cold_receipt;
  required = UINT32_C(0x12345678);
  expect(arena_simulation_import_d6_wire_v1(
             d6_cold_handle, d6_wire.data(), static_cast<std::uint32_t>(d6_wire.size()),
             &cancelled_import, &d6_cold_receipt, sizeof(d6_cold_receipt), &required) ==
                 ARENA_RESULT_D6_CANCELLED &&
             std::memcmp(&d6_cold_receipt, &cancelled_import_before, sizeof(d6_cold_receipt)) == 0 &&
             required == UINT32_C(0x12345678),
         "D6 cold cancellation precedes decoding and preserves its fresh target and outputs");
  auto malformed_wire = d6_wire;
  malformed_wire.back() ^= UINT8_C(0x01);
  expect(arena_simulation_import_d6_wire_v1(
             d6_cold_handle, malformed_wire.data(), static_cast<std::uint32_t>(malformed_wire.size()),
             &d6_import, &d6_cold_receipt, sizeof(d6_cold_receipt), &required) ==
                 ARENA_RESULT_D6_PERSISTENCE_REJECTED,
         "tampered D6 wire rejects before cold authority publication");
  d6_cold_receipt = {};
  expect(
             arena_simulation_import_d6_wire_v1(
                 d6_cold_handle, d6_wire.data(),
                 static_cast<std::uint32_t>(d6_wire.size()), &d6_import,
                 &d6_cold_receipt, sizeof(d6_cold_receipt), &required) ==
                 ARENA_RESULT_OK &&
             d6_cold_receipt.admission_kind == ARENA_D6_ADMISSION_KIND_COLD_V1 &&
             d6_cold_receipt.d6_canonical_hash == d6_semantic.canonical_hash,
         "fresh public handle cold-imports D6 without caller trust material");
  arena_d6_semantic_v1 d6_cold_semantic{};
  std::uint32_t d6_cold_wire_bytes = 0U;
  expect(arena_simulation_copy_d6_semantic_v1(
             d6_cold_handle, &d6_cold_semantic, sizeof(d6_cold_semantic),
             &required) == ARENA_RESULT_OK &&
             d6_cold_semantic.canonical_hash == d6_semantic.canonical_hash &&
             arena_simulation_export_d6_wire_v1(
                 d6_cold_handle, nullptr, 0U, &d6_cold_wire_bytes) ==
                 ARENA_RESULT_BUFFER_TOO_SMALL &&
             d6_cold_wire_bytes == d6_wire.size(),
         "cold D6 semantic state and persistence size match the live authority");
  std::vector<std::uint8_t> d6_cold_wire(d6_cold_wire_bytes);
  expect(arena_simulation_export_d6_wire_v1(
             d6_cold_handle, d6_cold_wire.data(),
             static_cast<std::uint32_t>(d6_cold_wire.size()),
             &d6_cold_wire_bytes) == ARENA_RESULT_OK &&
             d6_cold_wire == d6_wire,
         "public D6 cold import re-exports byte-identical evidence");
  arena_d6_intent_v1 cold_continue{
      .struct_size = sizeof(cold_continue),
      .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
      .kind = ARENA_D6_INTENT_COMMIT_TRANSITION_V1,
      .reserved_must_be_zero = 0U,
      .route_id = d6_cold_semantic.transition_preview.route_id,
      .transition_id = d6_cold_semantic.transition_preview.transition_id,
      .authority_head = d6_cold_semantic.canonical_head,
      .target_tick = d6_cold_semantic.tick};
  const auto cold_continue_result = arena_simulation_submit_d6_intent_v1(
             d6_cold_handle, &cold_continue, &d6_intent_receipt,
             sizeof(d6_intent_receipt), &required);
  expect(d6_cold_semantic.topology_objective_complete == 0U &&
             d6_cold_semantic.transition_preview.ready == 1U &&
             cold_continue_result == ARENA_RESULT_OK &&
             d6_intent_receipt.status == ARENA_D6_INTENT_COMMITTED_V1 &&
             d6_intent_receipt.committed == 1U,
         "a cold-imported D6 handle continues the selected route through the exact next transition");
  expect(arena_simulation_destroy(d6_cold_handle) == ARENA_RESULT_OK,
         "public D6 cold handle retains normal lifecycle cleanup");
  std::memset(&d6_intent_receipt, 0xa5, sizeof(d6_intent_receipt));
  const auto stale_intent_before = d6_intent_receipt;
  required = UINT32_C(0x55667788);
  expect(arena_simulation_submit_d6_intent_v1(
             d6_cold_handle, &cold_continue, &d6_intent_receipt,
             sizeof(d6_intent_receipt), &required) == ARENA_RESULT_INVALID_HANDLE &&
             std::memcmp(&d6_intent_receipt, &stale_intent_before,
                         sizeof(d6_intent_receipt)) == 0 &&
             required == UINT32_C(0x55667788),
         "stale D6 intent handles reject before touching caller outputs");
  arena_d6_semantic_v1 stale_semantic{};
  required = UINT32_C(0x76543210);
  expect(arena_simulation_copy_d6_semantic_v1(
             d6_cold_handle, &stale_semantic, 1U, &required) == ARENA_RESULT_INVALID_HANDLE &&
             required == UINT32_C(0x76543210),
         "stale D6 handles reject before undersized-output negotiation and preserve required size");

  expect(arena_simulation_destroy(cold_handle) == ARENA_RESULT_OK,
         "cold-restored public D5 authority retains normal handle cleanup");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK,
         "v7 same-handle campaign journey cleanup preserves normal lifecycle semantics");
}

}  // namespace

int main() {
  test_c_abi_matches_kernel();
  test_v2_d4_abi_matches_kernel_journey();
  test_v4_semantic_abi_matches_kernel_journey();
  test_concurrent_stale_handle_is_safe();
  test_v3_render_matches_the_projection_adapter();
  test_v3_render_lifecycle_source_lock();
  test_v5_persistence_lifecycle_source_lock();
  test_v6_bootstrap_publication_hook_preserves_authority_contracts();
  test_v6_c_abi_live_ghost_ai_tick_matches_native_contract();
  test_v7_same_handle_d5_campaign_journey();
  if (failures == 0) std::cout << "C ABI/kernel parity test passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
