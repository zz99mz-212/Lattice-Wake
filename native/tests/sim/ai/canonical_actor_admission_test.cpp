#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>

#include "sim/checkpoint/canonical_state.hpp"
#include "sim/combat/combat.hpp"
#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/tick/simulation.hpp"

namespace {

using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::CommandRejection;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
using latticewake::sim::checkpoint::BaseStateImportStatus;
using latticewake::sim::integration::D4ResidentCommandAdmission;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

SimulationConfig config() {
  return {.session_id = 0xA17U,
          .master_seed = UINT64_C(0x71e5d4b9c0231a6f),
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion};
}

Command command_for(std::uint64_t tick, std::uint32_t issuer,
                    std::uint64_t sequence, ActionKind kind) {
  Command command{};
  command.session_id = config().session_id;
  command.target_tick = tick;
  command.issuer_id = issuer;
  command.issuer_sequence = sequence;
  command.actor_id = issuer;
  command.kind = kind;
  command.ruleset_generation = config().ruleset_generation;
  command.content_compatibility_generation =
      config().content_compatibility_generation;
  command.tick_pipeline_version = config().tick_pipeline_version;
  return command;
}

void test_resident_identity_allowlist_and_defeat() {
  latticewake::sim::integration::D4Environment environment(1);
  latticewake::sim::integration::D4State state(1, environment);
  expect(environment.ready && state.ready, "D4 fixture creates the fixed resident roster");
  expect(latticewake::sim::integration::admit_resident_command(
             state, 1, 1, ActionKind::Wait) == D4ResidentCommandAdmission::Ready,
         "hostile stable identity admits its explicit Wait action");
  expect(latticewake::sim::integration::admit_resident_command(
             state, 1, 1, ActionKind::CombatProbe) ==
             D4ResidentCommandAdmission::IllegalAction,
         "hostile stable identity cannot emit player-only combat probe");
  expect(latticewake::sim::integration::admit_resident_command(
             state, 1, 0, ActionKind::Wait) ==
             D4ResidentCommandAdmission::UnauthorizedIssuer,
         "cross-actor issuer binding rejects before action execution");
  expect(latticewake::sim::integration::admit_resident_command(
             state, 2, 2, ActionKind::Wait) ==
             D4ResidentCommandAdmission::UnknownOrInactiveActor,
         "undeclared actor lane cannot manufacture a resident issuer");

  latticewake::sim::combat::CombatResolver resolver;
  const auto defeat = resolver.apply_damage(
      state.roster, state.combat_ledger,
      {.causation_id = 1,
       .source = state.player,
       .target = state.ghost,
       .type = latticewake::sim::combat::DamageType::Spectral,
       .time_basis = latticewake::sim::combat::CombatTimeBasis::ProperTime,
       .vitality_damage = {.milli_units = 6000},
       .stability_damage = {.milli_units = 0},
       .mitigation_permille = 0});
  expect(defeat.committed,
         "focused fixture can defeat the resident without a simulation bypass");
  expect(latticewake::sim::integration::admit_resident_command(
             state, 1, 1, ActionKind::Wait) ==
             D4ResidentCommandAdmission::UnknownOrInactiveActor,
         "defeated resident cannot advance its issuer head");
}

void test_live_admission_order_replay_and_cold_import() {
  Simulation left(config());
  Simulation right(config());
  const auto player_wait = command_for(1, 0, 1, ActionKind::Wait);
  const auto ghost_wait = command_for(1, 1, 1, ActionKind::Wait);
  const std::array left_order = {ghost_wait, player_wait};
  const std::array right_order = {player_wait, ghost_wait};
  const auto left_receipt = left.advance_one_tick(left_order);
  const auto right_receipt = right.advance_one_tick(right_order);
  expect(left_receipt.committed && right_receipt.committed &&
             left_receipt.canonical_hash == right_receipt.canonical_hash,
         "resident issuer order is canonicalized before hash publication");

  latticewake::sim::SimulationCheckpoint replay{};
  expect(left.export_checkpoint(replay),
         "admitted resident Wait transcript remains checkpointable");
  Simulation replayed(config());
  expect(replayed.import_checkpoint(replay) ==
                 latticewake::sim::CheckpointImportStatus::Imported &&
             replayed.canonical_hash() == left.canonical_hash(),
         "checkpoint replay reconstructs the identity-bound ghost issuer head");

  auto stale = command_for(2, 1, 1, ActionKind::Wait);
  const auto before_stale = left.canonical_hash();
  const auto stale_receipt = left.advance_one_tick(std::span(&stale, 1));
  expect(!stale_receipt.committed &&
             stale_receipt.rejection == CommandRejection::DuplicateIssuerSequence &&
             left.canonical_hash() == before_stale,
         "stale ghost issuer sequence rejects atomically");

  auto cross = command_for(2, 1, 2, ActionKind::Wait);
  cross.actor_id = 0;
  const auto cross_receipt = left.advance_one_tick(std::span(&cross, 1));
  expect(!cross_receipt.committed &&
             cross_receipt.rejection == CommandRejection::UnauthorizedIssuer,
         "cross-actor ghost command rejects without consuming sequence");

  const auto unknown = command_for(2, 2, 1, ActionKind::Wait);
  const auto unknown_receipt = left.advance_one_tick(std::span(&unknown, 1));
  expect(!unknown_receipt.committed &&
             unknown_receipt.rejection == CommandRejection::UnknownActor,
         "undeclared actor lane rejects without creating an issuer head");

  const auto illegal = command_for(2, 1, 2, ActionKind::CombatProbe);
  const auto illegal_receipt = left.advance_one_tick(std::span(&illegal, 1));
  expect(!illegal_receipt.committed &&
             illegal_receipt.rejection == CommandRejection::UnknownAction,
         "known action outside the ghost allowlist rejects without mutation");

  const auto second_wait = command_for(2, 1, 2, ActionKind::Wait);
  expect(left.advance_one_tick(std::span(&second_wait, 1)).committed,
         "rejected hostile intents leave the next legal ghost sequence retryable");

  latticewake::sim::checkpoint::CanonicalBaseState state{};
  expect(left.export_base_state(state) && state.issuer_sequences[1] == 2,
         "base state checkpoints the ghost issuer head");
  Simulation cold(config());
  expect(cold.import_base_state(state) == BaseStateImportStatus::Imported &&
             cold.canonical_hash() == left.canonical_hash(),
         "cold import rebinds the ghost head to the same stable resident");
  const auto continuation = command_for(3, 1, 3, ActionKind::Wait);
  const auto warm_receipt = left.advance_one_tick(std::span(&continuation, 1));
  const auto cold_receipt = cold.advance_one_tick(std::span(&continuation, 1));
  expect(warm_receipt.committed && cold_receipt.committed &&
             warm_receipt.canonical_hash == cold_receipt.canonical_hash,
         "cold continuation preserves resident issuer sequencing and hash");
}

} // namespace

int main() {
  test_resident_identity_allowlist_and_defeat();
  test_live_admission_order_replay_and_cold_import();
  if (failures == 0) {
    std::cout << "canonical resident actor admission focused tests passed\n";
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
