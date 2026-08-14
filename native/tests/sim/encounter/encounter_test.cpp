#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

#include "sim/checkpoint/canonical_state.hpp"
#include "sim/tick/simulation.hpp"

namespace {

using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::CommandRejection;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
using latticewake::sim::TargetActorPayload;
using latticewake::sim::ObjectivePayload;
using latticewake::sim::checkpoint::BaseStateImportStatus;
using latticewake::sim::checkpoint::CanonicalBaseState;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

SimulationConfig config() {
  return {.session_id = 91,
          .master_seed = UINT64_C(0x71e5d4b9c0231a6f),
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion};
}

Command command_for(std::uint64_t tick, std::uint64_t issuer,
                    std::uint64_t sequence, ActionKind kind) {
  Command command{};
  command.session_id = config().session_id;
  command.target_tick = tick;
  command.issuer_id = static_cast<std::uint32_t>(issuer);
  command.issuer_sequence = sequence;
  command.actor_id = static_cast<std::uint32_t>(issuer);
  command.kind = kind;
  command.ruleset_generation = config().ruleset_generation;
  command.content_compatibility_generation = config().content_compatibility_generation;
  command.tick_pipeline_version = config().tick_pipeline_version;
  return command;
}

CanonicalBaseState state_of(const Simulation &simulation) {
  CanonicalBaseState state{};
  expect(simulation.export_base_state(state), "encounter state exports");
  return state;
}

Command objective_command(std::uint64_t tick, std::uint64_t issuer,
                          std::uint64_t sequence, ActionKind kind,
                          const CanonicalBaseState &state) {
  auto command = command_for(tick, issuer, sequence, kind);
  latticewake::sim::encode_action_payload(
      command, ObjectivePayload{.objective_id = state.d4.encounter.objective_id,
                                .objective_head = state.d4.encounter.objective_head});
  return command;
}

void expect_atomic_rejection(Simulation &simulation, const Command &command,
                             latticewake::sim::integration::D4Rejection expected,
                             std::string_view message) {
  const auto before_tick = simulation.tick();
  const auto before_hash = simulation.canonical_hash();
  const auto receipt = simulation.advance_one_tick(std::span(&command, 1));
  expect(!receipt.committed && receipt.rejection == CommandRejection::MalformedPayload &&
             receipt.d4_rejection == expected && simulation.tick() == before_tick &&
             simulation.canonical_hash() == before_hash,
         message);
}

void test_counterfold_telegraph_guard_commit_fountain_and_save() {
  Simulation simulation(config());
  const auto initial = state_of(simulation);
  expect(initial.d4.encounter.version ==
             latticewake::sim::integration::kD4EncounterStateVersion &&
             initial.d4.encounter.fountain_stock ==
                 latticewake::sim::integration::kD4FountainStockCapacity &&
             initial.d4.encounter.boss_id != 0 && initial.d4.encounter.objective_id != 0,
         "initial encounter binds a compact content-stable roster/objective/boss/fountain image");

  const auto telegraph = objective_command(1, 1, 1, ActionKind::TelegraphBossStrike,
                                           initial);
  expect(simulation.advance_one_tick(std::span(&telegraph, 1)).committed,
         "boss telegraph commits through the canonical combat phase");
  const auto telegraphed = state_of(simulation);
  expect(telegraphed.d4.encounter.telegraph_tick == 1 &&
             telegraphed.d4.encounter.boss_phase == static_cast<std::uint8_t>(
                 latticewake::sim::integration::D4BossPhase::TelegraphVisible),
         "telegraph state is canonical and checkpoint-visible");

  const auto guard = objective_command(2, 0, 1, ActionKind::GuardObjective,
                                       telegraphed);
  expect(simulation.advance_one_tick(std::span(&guard, 1)).committed,
         "player guard commits through the objective phase");
  const auto guarded = state_of(simulation);
  expect(guarded.d4.encounter.objective_guard_count == 1 &&
             guarded.d4.encounter.objective_head ==
                 telegraphed.d4.encounter.objective_head + 1U,
         "guard advances the exact objective head before boss commit");

  const auto commit = objective_command(3, 1, 2, ActionKind::CommitBossStrike,
                                        guarded);
  expect(simulation.advance_one_tick(std::span(&commit, 1)).committed,
         "telegraphed boss strike commits after its warning window");
  const auto struck = state_of(simulation);
  expect(struck.d4.encounter.boss_strike_count == 1 &&
             struck.d4.combat.event_count != 0,
         "boss commit mutates both encounter and canonical combat trail");

  auto bandage = command_for(4, 0, 2, ActionKind::CausalBandage);
  latticewake::sim::encode_action_payload(
      bandage, TargetActorPayload{.target_universe_generation = 1, .target_spawn_serial = 1});
  expect(simulation.advance_one_tick(std::span(&bandage, 1)).committed,
         "fountain-gated causal bandage admits only after a real strike");
  const auto recovered = state_of(simulation);
  expect(recovered.d4.encounter.fountain_stock + 1U == struck.d4.encounter.fountain_stock &&
             recovered.d4.combat.event_count > struck.d4.combat.event_count,
         "fountain recovery consumes stock and records healing canonically");

  Simulation cold(config());
  expect(cold.import_base_state(recovered) == BaseStateImportStatus::Imported &&
             cold.canonical_hash() == simulation.canonical_hash(),
         "cold import reproduces encounter state and canonical hash");
  const auto next_live = simulation.advance_one_tick({});
  const auto next_cold = cold.advance_one_tick({});
  expect(next_live.committed && next_cold.committed &&
             next_live.canonical_hash == next_cold.canonical_hash,
         "encounter continuation remains deterministic after cold load");
}

void test_encounter_negatives_are_atomic_and_retryable() {
  Simulation simulation(config());
  const auto initial = state_of(simulation);
  auto hidden = objective_command(1, 1, 1, ActionKind::TelegraphBossStrike, initial);
  hidden.payload[0] = std::byte{0};
  expect_atomic_rejection(simulation, hidden,
                           latticewake::sim::integration::D4Rejection::StaleObjective,
                           "hidden/unknown objective identity rejects atomically");

  auto stale = objective_command(1, 1, 1, ActionKind::TelegraphBossStrike, initial);
  stale.payload[8] = std::byte{0};
  expect_atomic_rejection(simulation, stale,
                           latticewake::sim::integration::D4Rejection::StaleObjective,
                           "stale objective head rejects atomically");

  const auto early = objective_command(1, 1, 1, ActionKind::CommitBossStrike, initial);
  expect_atomic_rejection(simulation, early,
                           latticewake::sim::integration::D4Rejection::TelegraphMissing,
                           "untelegraphed boss commit rejects atomically");

  const auto illegal_guard = objective_command(1, 0, 1, ActionKind::GuardObjective, initial);
  expect_atomic_rejection(simulation, illegal_guard,
                           latticewake::sim::integration::D4Rejection::TelegraphMissing,
                           "guard without an exposed telegraph rejects atomically");

  const auto retry = objective_command(1, 1, 1, ActionKind::TelegraphBossStrike, initial);
  expect(simulation.advance_one_tick(std::span(&retry, 1)).committed,
         "same issuer sequence remains retryable after rejected encounter intents");

  Simulation same_tick(config());
  const auto same_initial = state_of(same_tick);
  const auto telegraph = objective_command(1, 1, 1, ActionKind::TelegraphBossStrike,
                                           same_initial);
  const auto commit = objective_command(1, 1, 2, ActionKind::CommitBossStrike,
                                        same_initial);
  const auto before_hash = same_tick.canonical_hash();
  const std::array batch = {telegraph, commit};
  const auto receipt = same_tick.advance_one_tick(batch);
  expect(!receipt.committed &&
             receipt.d4_rejection == latticewake::sim::integration::D4Rejection::TelegraphEarly &&
             same_tick.tick() == 0 && same_tick.canonical_hash() == before_hash,
         "same-tick telegraph/commit is early and copy-before-commit atomic");

  std::uint64_t next = 1;
  expect(!latticewake::sim::detail::try_next_tick(
                 std::numeric_limits<std::uint64_t>::max(), next) && next == 1,
         "tick overflow primitive leaves the output and canonical candidate unchanged");
}

} // namespace

int main() {
  test_counterfold_telegraph_guard_commit_fountain_and_save();
  test_encounter_negatives_are_atomic_and_retryable();
  if (failures == 0) {
    std::cout << "canonical D4 encounter focused tests passed\n";
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
