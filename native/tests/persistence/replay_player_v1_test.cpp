#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>
#include <vector>

#include "persistence/artifact.hpp"
#include "persistence/replay_player/replay_player_v1.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

using latticewake::persistence::ArtifactError;
using latticewake::persistence::HashCheckpoint;
using latticewake::persistence::Replay;
using latticewake::persistence::ReplayTick;
using latticewake::persistence::replay_player::ReplayPlayerOperationV1;
using latticewake::persistence::replay_player::ReplayPlayerStatusV1;
using latticewake::persistence::replay_player::ReplayPlayerV1;
using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
namespace catalog = latticewake::content::catalog;
namespace progression = latticewake::sim::progression;
namespace worldgen = latticewake::universe::worldgen;
namespace universe_progression = latticewake::universe::progression;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

SimulationConfig config() {
  return {.session_id = 91U,
          .master_seed = UINT64_C(0x123456789abcdef0),
          .ruleset_generation = 1U,
          .content_compatibility_generation = 1U,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion};
}

Command command_for(std::uint64_t tick, std::uint64_t sequence, ActionKind kind) {
  Command command{};
  command.session_id = 91U;
  command.target_tick = tick;
  command.issuer_id = 0U;
  command.issuer_sequence = sequence;
  command.kind = kind;
  command.actor_id = 0U;
  command.tick_pipeline_version = latticewake::sim::kTickPipelineVersion;
  return command;
}

Replay valid_replay(std::uint64_t& terminal_hash) {
  Simulation simulation(config());
  const std::array first = {command_for(1U, 1U, ActionKind::MovePositiveAxis0)};
  const std::array second = {command_for(2U, 2U, ActionKind::CombatProbe)};
  const auto first_receipt = simulation.advance_one_tick(first);
  const auto second_receipt = simulation.advance_one_tick(second);
  terminal_hash = second_receipt.canonical_hash;
  return {.configuration = config(),
          .ticks = {ReplayTick{.tick = 1U, .commands = {first[0]}},
                    ReplayTick{.tick = 2U, .commands = {second[0]}}},
          .checkpoints = {HashCheckpoint{.tick = 1U,
                                         .canonical_hash = first_receipt.canonical_hash},
                          HashCheckpoint{.tick = 2U,
                                         .canonical_hash = second_receipt.canonical_hash}}};
}

catalog::Catalog campaign_catalog() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) ==
             catalog::AdmissionStatus::Valid,
         "D5 replay fixture admits the D4 catalog");
  return result;
}

latticewake::sim::D4ContentSetup campaign_content_setup(
    const catalog::Catalog& value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(value, bytes) == catalog::AdmissionStatus::Valid,
         "D5 replay fixture canonicalizes the D4 catalog");
  return {.contract_version = latticewake::sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = value.header.content_generation,
          .canonical_bytes = static_cast<std::uint32_t>(bytes.size),
          .active_controls = {{{.control = latticewake::sim::D4ContentControl::Q,
                                .action = ActionKind::TargetedQStrike,
                                .content_entry = 1U},
                               {.control = latticewake::sim::D4ContentControl::W,
                                .action = ActionKind::RoutePulse,
                                .content_entry = 1U},
                               {.control = latticewake::sim::D4ContentControl::D,
                                .action = ActionKind::CausalBandage,
                                .content_entry = 1U}}}};
}

struct WorldgenEvidence final {
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
};

WorldgenEvidence campaign_worldgen(const catalog::Catalog& content) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto contract = universe_progression::d5_live_product_contract();
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema,
      .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  WorldgenEvidence result{};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(worldgen::generate_world_candidate(request, content, proof, result.candidate) ==
                 worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(result.candidate, content, proof,
                                             result.admission) ==
                 worldgen::WorldgenStatus::Valid,
         "D5 replay fixture admits world-generation evidence");
  return result;
}

Command transition_command(Simulation& simulation, std::uint64_t tick,
                           std::uint64_t sequence) {
  Command command = command_for(tick, sequence, ActionKind::MovePositiveAxis0);
  expect(latticewake::sim::integration::write_transition_payload(
             simulation.preview_d4_transition(), command),
         "D5 replay fixture writes a D4 transition command");
  return command;
}

Command objective_command(
    std::uint64_t tick, std::uint32_t issuer, std::uint64_t sequence,
    ActionKind kind,
    const latticewake::sim::checkpoint::CanonicalBaseState& source) {
  Command command = command_for(tick, sequence, kind);
  command.issuer_id = issuer;
  command.actor_id = issuer;
  latticewake::sim::encode_action_payload(
      command, latticewake::sim::ObjectivePayload{
                   .objective_id = source.d4.encounter.objective_id,
                   .objective_head = source.d4.encounter.objective_head});
  return command;
}

bool append_d4_tick(Replay& replay, Simulation& simulation,
                    std::span<const Command> commands) {
  const auto receipt = simulation.advance_one_tick(commands);
  if (!receipt.committed) return false;
  ReplayTick tick{};
  tick.tick = receipt.committed_tick;
  tick.commands.assign(commands.begin(), commands.end());
  replay.ticks.push_back(std::move(tick));
  replay.checkpoints.push_back(
      {.tick = receipt.committed_tick, .canonical_hash = receipt.canonical_hash});
  return true;
}

Replay d5_replay_fixture() {
  const auto content = campaign_catalog();
  const auto evidence = campaign_worldgen(content);
  const SimulationConfig campaign_config{
      .session_id = 91U,
      .master_seed = UINT64_C(0x123456789abcdef0),
      .ruleset_generation = 1U,
      .content_compatibility_generation = 1U,
      .tick_pipeline_version = latticewake::sim::kTickPipelineVersion,
      .content_setup = campaign_content_setup(content)};
  Simulation live(campaign_config);
  Replay replay{.configuration = campaign_config};
  latticewake::sim::checkpoint::CanonicalBaseState state{};
  const Command move = command_for(1U, 1U, ActionKind::MovePositiveAxis0);
  expect(append_d4_tick(replay, live, std::span(&move, 1U)),
         "D5 replay fixture commits ingress movement");
  const Command forward = transition_command(live, 2U, 2U);
  expect(append_d4_tick(replay, live, std::span(&forward, 1U)) &&
             append_d4_tick(replay, live, {}),
         "D5 replay fixture settles forward Return Vow");
  const Command returned = transition_command(live, 4U, 3U);
  expect(append_d4_tick(replay, live, std::span(&returned, 1U)) &&
             append_d4_tick(replay, live, {}),
         "D5 replay fixture settles return Return Vow");
  const Command restore_origin =
      command_for(6U, 4U, ActionKind::MoveNegativeAxis0);
  expect(append_d4_tick(replay, live, std::span(&restore_origin, 1U)) &&
             live.export_base_state(state),
         "D5 replay fixture returns to the successor ingress");
  const Command telegraph = objective_command(
      7U, 1U, 1U, ActionKind::TelegraphBossStrike, state);
  expect(append_d4_tick(replay, live, std::span(&telegraph, 1U)) &&
             live.export_base_state(state),
         "D5 replay fixture commits objective telegraph");
  const Command guard = objective_command(8U, 0U, 5U, ActionKind::GuardObjective,
                                          state);
  expect(append_d4_tick(replay, live, std::span(&guard, 1U)) &&
             live.export_base_state(state),
         "D5 replay fixture commits objective guard");
  const Command strike = objective_command(9U, 1U, 2U,
                                           ActionKind::CommitBossStrike, state);
  expect(append_d4_tick(replay, live, std::span(&strike, 1U)),
         "D5 replay fixture commits the D4 completion event");

  const auto policy = universe_progression::make_d5_live_product_fixture();
  const progression::D5CutoverRequest cutover{
      .expected_d4_canonical_hash = live.canonical_hash(),
      .world_candidate = &evidence.candidate,
      .world_admission = &evidence.admission,
      .projection = {.schema_id = policy.projection.schema_id,
                     .hidden_axis_mask = policy.projection.hidden_axis_mask,
                     .route_preview_capacity = policy.projection.required_route_previews,
                     .disclosure_flags = policy.projection.disclosure_flags}};
  latticewake::sim::progression::D5ReplayCutoverImage image{};
  const bool cut_over =
      live.cut_over_to_d5(cutover) == progression::D4ToD5CutoverStatus::CutOver;
  auto consequence = live.campaign_snapshot();
  const bool confronted = cut_over &&
      live.confront_d5_deception(consequence.campaign_hash,
                                 consequence.d5_evidence_chain_head) ==
          progression::D5DeceptionStatus::Confronted;
  consequence = live.campaign_snapshot();
  const bool chose = confronted &&
      live.choose_d5_aftermath(progression::D5AftermathChoice::BindWitness,
                               consequence.campaign_hash,
                               consequence.d5_consequence_head) ==
          progression::D5ConsequenceStatus::Selected;
  expect(cut_over && chose &&
             live.export_d5_replay_cutover(image),
         "D5 replay fixture exports only the simulation-admitted cutover image");
  replay.d5_cutover = image;
  const auto route = live.d5_route_previews()[0];
  const progression::D5Intent select{.kind = progression::D5IntentKind::SelectRoute,
                                     .route_id = route.route_id,
                                     .authority_head = route.authority_head};
  expect(route.ready && live.submit_d5_intent(select).status ==
                            progression::D5IntentStatus::Committed,
         "D5 replay fixture records one legal D5 intent");
  replay.d5_intents.push_back(
      {.sequence = 1U, .intent = select, .canonical_hash = live.canonical_hash()});
  replay.d5_final_checkpoint = {
      .intent_count = replay.d5_intents.size(), .canonical_hash = live.canonical_hash()};
  return replay;
}

void test_incremental_restart_and_cancellation() {
  std::uint64_t expected_hash = 0U;
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_replay(valid_replay(expected_hash), bytes) ==
             ArtifactError::None,
         "fixture replay encodes");

  ReplayPlayerV1 player;
  const auto load = player.load(bytes);
  expect(load.status == ReplayPlayerStatusV1::Ready && load.d4_tick_count == 2U &&
             load.terminal_canonical_hash == expected_hash && player.loaded(),
         "player loads verified replay without retaining caller bytes");
  const auto cancelled = player.advance(true);
  expect(cancelled.status == ReplayPlayerStatusV1::Cancelled,
         "advance cancellation occurs before private simulation mutation");
  const auto first = player.advance();
  expect(first.status == ReplayPlayerStatusV1::Advanced &&
             first.operation == ReplayPlayerOperationV1::D4Tick &&
             first.operation_index == 1U && !first.terminal,
         "player executes exactly one D4 tick and publishes copied snapshot");
  latticewake::sim::ImmutableSnapshot copied{};
  expect(player.copy_snapshot(copied) && copied.canonical_hash == first.canonical_hash,
         "current replay snapshot copies without exposing simulation authority");
  const auto last = player.advance();
  expect(last.status == ReplayPlayerStatusV1::Terminal && last.terminal &&
             last.canonical_hash == expected_hash && last.snapshot.canonical_hash == expected_hash &&
             player.terminal(),
         "terminal D4 checkpoint is exact");
  expect(player.advance().status == ReplayPlayerStatusV1::Terminal,
         "terminal replay cannot mutate on another advance");

  const auto restart = player.restart();
  expect(restart.status == ReplayPlayerStatusV1::Ready &&
             restart.accepted_input_bytes == bytes.size() && !player.terminal(),
         "restart recreates a deterministic private simulation and retains its bounded input receipt");
  const auto replayed_first = player.advance();
  const auto replayed_last = player.advance();
  expect(replayed_first.canonical_hash == first.canonical_hash &&
             replayed_last.canonical_hash == expected_hash && replayed_last.terminal,
         "restart reproduces each canonical checkpoint exactly");
}

void test_fail_closed_load_and_divergence() {
  std::uint64_t unused = 0U;
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_replay(valid_replay(unused), bytes) ==
             ArtifactError::None,
         "negative fixture replay encodes");
  ReplayPlayerV1 player;
  const auto initial = player.load(bytes);
  expect(initial.status == ReplayPlayerStatusV1::Ready, "initial replay loads");
  const auto cancelled = player.load(bytes, true);
  expect(cancelled.status == ReplayPlayerStatusV1::Cancelled && player.loaded(),
         "cancelled load preserves prior private session");
  std::vector<std::byte> oversized(
      latticewake::persistence::replay_player::kMaximumReplayPlayerInputBytesV1 + 1U);
  const auto rejected = player.load(oversized);
  expect(rejected.status == ReplayPlayerStatusV1::LimitExceeded && player.loaded(),
         "oversized bytes fail before decode and preserve prior session");

  Replay divergent = valid_replay(unused);
  divergent.checkpoints[0].canonical_hash ^= 1U;
  expect(latticewake::persistence::encode_replay(divergent, bytes) == ArtifactError::None,
         "divergent replay encodes as syntactically valid evidence");
  expect(player.load(bytes).status == ReplayPlayerStatusV1::Ready,
         "load does not invent a second preplayed authority");
  const auto divergence = player.advance();
  expect(divergence.status == ReplayPlayerStatusV1::ReplayDiverged &&
             divergence.artifact_error == ArtifactError::ReplayDiverged,
         "first divergent checkpoint fails closed");
  expect(player.advance().status == ReplayPlayerStatusV1::ReplayRejected,
         "failed replay session cannot advance after divergence");
}

void test_d5_incremental_replay_and_projection_boundary() {
  const Replay source = d5_replay_fixture();
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_replay(source, bytes) == ArtifactError::None,
         "D5 replay fixture encodes through the existing artifact writer");

  ReplayPlayerV1 player;
  const auto load = player.load(bytes);
  expect(load.status == ReplayPlayerStatusV1::Ready && load.d4_tick_count == 9U &&
             load.d5_intent_count == 1U &&
             load.terminal_canonical_hash ==
                 source.d5_final_checkpoint->canonical_hash,
         "D5 player loads one cutover and one terminal intent");
  for (std::size_t index = 0; index < source.ticks.size(); ++index) {
    const auto step = player.advance();
    expect(step.status == ReplayPlayerStatusV1::Advanced &&
               step.operation == ReplayPlayerOperationV1::D4Tick &&
               step.operation_index == static_cast<std::uint64_t>(index) + 1U &&
               step.canonical_hash == source.checkpoints[index].canonical_hash &&
               step.snapshot.dimension == 4U,
           "D5 player reproduces each D4 checkpoint before cutover");
  }
  latticewake::sim::D4ProjectionSnapshotV1 d4_projection{};
  expect(player.copy_d4_projection_snapshot_v1(d4_projection) &&
             d4_projection.canonical_hash == source.checkpoints.back().canonical_hash,
         "D4 projection remains a copied consumer image before D5 cutover");
  const auto cutover = player.advance();
  expect(cutover.status == ReplayPlayerStatusV1::Advanced &&
             cutover.operation == ReplayPlayerOperationV1::D5Cutover &&
             cutover.snapshot.dimension == 5U,
         "D5 player applies the trusted cutover after the exact D4 prefix");
  const auto projection_before_failure = d4_projection;
  expect(!player.copy_d4_projection_snapshot_v1(d4_projection) &&
             d4_projection.canonical_hash == projection_before_failure.canonical_hash &&
             d4_projection.source_generation == projection_before_failure.source_generation,
         "D4 projection export fails closed and preserves caller bytes after D5 cutover");
  const auto terminal = player.advance();
  expect(terminal.status == ReplayPlayerStatusV1::Terminal && terminal.terminal &&
             terminal.operation == ReplayPlayerOperationV1::D5Intent &&
             terminal.operation_index == 1U && terminal.snapshot.dimension == 5U &&
             terminal.canonical_hash == source.d5_intents[0].canonical_hash &&
             terminal.canonical_hash == source.d5_final_checkpoint->canonical_hash,
         "D5 intent and terminal campaign hashes reproduce exactly");

  expect(player.restart().status == ReplayPlayerStatusV1::Ready,
         "D5 replay restart resets the private authority");
  for (std::size_t index = 0; index < source.ticks.size() + 2U; ++index) {
    const auto step = player.advance();
    if (index == source.ticks.size() + 1U) {
      expect(step.status == ReplayPlayerStatusV1::Terminal &&
                 step.canonical_hash == source.d5_final_checkpoint->canonical_hash,
             "D5 restart reaches the exact terminal campaign hash");
    }
  }

  Replay tampered = source;
  tampered.d5_intents[0].canonical_hash ^= UINT64_C(1);
  expect(latticewake::persistence::encode_replay(tampered, bytes) == ArtifactError::None,
         "tampered D5 checkpoint remains syntactically encodable");
  expect(player.load(bytes).status == ReplayPlayerStatusV1::Ready,
         "tampered D5 replay loads only as unverified evidence");
  for (std::size_t index = 0; index < source.ticks.size() + 1U; ++index) {
    const auto step = player.advance();
    expect(step.status == ReplayPlayerStatusV1::Advanced,
           "tampered D5 replay preserves the verified D4 prefix and cutover");
  }
  const auto divergence = player.advance();
  expect(divergence.status == ReplayPlayerStatusV1::ReplayDiverged &&
             divergence.artifact_error == ArtifactError::ReplayDiverged,
         "tampered D5 per-intent checkpoint diverges at its first affected intent");
  expect(player.advance().status == ReplayPlayerStatusV1::ReplayRejected,
         "D5 divergence permanently closes the private replay session");
}

}  // namespace

int main() {
  test_incremental_restart_and_cancellation();
  test_fail_closed_load_and_divergence();
  test_d5_incremental_replay_and_projection_boundary();
  return failures == 0 ? 0 : 1;
}
