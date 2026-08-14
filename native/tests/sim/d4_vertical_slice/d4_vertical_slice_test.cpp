#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <span>
#include <string_view>

#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/tick/simulation.hpp"

namespace allocation_probe {
bool enabled = false;
std::size_t count = 0;
} // namespace allocation_probe

void *operator new(std::size_t size) {
  if (allocation_probe::enabled)
    ++allocation_probe::count;
  if (void *memory = std::malloc(size))
    return memory;
  throw std::bad_alloc();
}

void *operator new[](std::size_t size) { return ::operator new(size); }

void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept {
  std::free(memory);
}

namespace {

using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::CommandRejection;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
using latticewake::sim::integration::D4Rejection;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

SimulationConfig config(std::uint64_t seed = UINT64_C(0x123456789abcdef0)) {
  return {.session_id = 77,
          .master_seed = seed,
          .ruleset_generation = 1,
          .content_compatibility_generation = 1};
}

void test_default_d4_hash_uses_semantic_population_defaults() {
  Simulation simulation(config());
  expect(simulation.canonical_hash() != 0U &&
             simulation.snapshot().canonical_hash != 0U,
         "default D4 Simulation publishes a nonzero canonical hash");

  const latticewake::sim::integration::D4Environment environment(1);
  latticewake::sim::integration::D4State state(1, environment);
  const std::array<std::uint64_t, 4> issuer_sequences{};
  const auto baseline = latticewake::sim::integration::canonical_hash(
      1U, environment, state, issuer_sequences);
  expect(state.ready && baseline.encoded && baseline.value != 0U,
         "default D4 state encodes with semantic population defaults");

  state.population_admission.bindings[0].lifecycle =
      latticewake::actors::population::ResidentLifecycleV1::Active;
  const auto mutated = latticewake::sim::integration::canonical_hash(
      1U, environment, state, issuer_sequences);
  expect(!mutated.encoded,
         "a semantic default enum mutation invalidates the unadmitted D4 image");
}

Command command_for(std::uint64_t tick, std::uint64_t sequence,
                    ActionKind kind, std::uint32_t issuer_id = 0) {
  Command command;
  command.session_id = 77;
  command.target_tick = tick;
  command.issuer_id = issuer_id;
  command.issuer_sequence = sequence;
  command.kind = kind;
  command.actor_id = issuer_id;
  command.tick_pipeline_version = latticewake::sim::kTickPipelineVersion;
  return command;
}

Command objective_command(std::uint64_t tick, std::uint64_t sequence,
                          ActionKind kind, std::uint32_t issuer_id,
                          const Simulation &simulation) {
  latticewake::sim::checkpoint::CanonicalBaseState state{};
  expect(simulation.export_base_state(state),
         "boss objective commands read only the copied canonical state image");
  auto command = command_for(tick, sequence, kind, issuer_id);
  latticewake::sim::encode_action_payload(
      command, latticewake::sim::ObjectivePayload{
                   .objective_id = state.d4.encounter.objective_id,
                   .objective_head = state.d4.encounter.objective_head});
  return command;
}

Command transition_command(
    std::uint64_t tick, std::uint64_t sequence,
    const latticewake::sim::integration::D4TransitionPreview &preview) {
  auto command = command_for(tick, sequence, ActionKind::MovePositiveAxis0);
  expect(
      latticewake::sim::integration::write_transition_payload(preview, command),
      "ready preview writes an explicit transition receipt payload");
  return command;
}

void move_to_seam_source(Simulation &simulation) {
  const std::array move = {
      command_for(1, 1, ActionKind::MovePositiveAxis0),
  };
  const auto receipt = simulation.advance_one_tick(move);
  expect(receipt.committed && simulation.snapshot().player_axes[0] == 1,
         "ordinary sparse-topology movement reaches the seam source");
}

void test_real_d4_journey_and_snapshot() {
  Simulation simulation(config());
  const auto initial = simulation.snapshot();
  expect(initial.dimension == 4 &&
             initial.player_axes == std::array<std::int64_t, 4>{0, 0, 0, 0} &&
             initial.ghost_axes == std::array<std::int64_t, 4>{0, 0, 0, 1} &&
             initial.ghost_vitality_milliunits == 6000,
         "stable Pathfinder and hostile ghost have literal D4 snapshot "
         "coordinates");

  move_to_seam_source(simulation);
  const auto preview = simulation.preview_d4_transition();
  const auto before_cancel = simulation.snapshot();
  expect(preview.ready &&
             preview.seam_id == latticewake::sim::integration::kD4SeamId &&
             preview.destination_axes ==
                 std::array<std::int64_t, 4>{0, 0, 0, 1},
         "D4 coordinate-plane seam has an exact player-visible preview");
  expect(simulation.cancel_d4_transition(preview) &&
             simulation.snapshot().canonical_hash ==
                 before_cancel.canonical_hash,
         "cancelling a preview has no reservation or canonical mutation");

  const std::array transit = {transition_command(2, 2, preview)};
  const auto departure = simulation.advance_one_tick(transit);
  expect(departure.committed &&
             simulation.snapshot().player_phase ==
                 latticewake::universe::ActorTransitState::Phase::InTransit,
         "preview receipt is revalidated and commits through the transition "
         "phase");
  const auto arrival = simulation.advance_one_tick({});
  const auto arrived = simulation.snapshot();
  expect(arrival.committed &&
             arrived.player_phase ==
                 latticewake::universe::ActorTransitState::Phase::AtNode &&
             arrived.player_axes == preview.destination_axes,
         "fixed-delay seam settlement publishes the exact previewed D4 "
         "destination");

  const std::array q = {command_for(4, 3, ActionKind::CombatProbe)};
  const auto q_receipt = simulation.advance_one_tick(q);
  const auto after_q = simulation.snapshot();
  expect(q_receipt.committed && after_q.ghost_vitality_milliunits < 5000 &&
             after_q.ghost_status_count == 1 && after_q.combat_event_count == 3,
         "Q applies authoritative spectral damage, bleeding, and proper-time "
         "status advancement");
  expect(after_q.universe_ticks == 4 && after_q.proper_subticks == 8 &&
             after_q.causal_event_count == 2 &&
             after_q.last_causal_observation_tick == 4,
         "tick publishes exact universe/proper time and an admitted causal "
         "effect receipt");
  expect(q_receipt.phase_count ==
                 latticewake::sim::kCanonicalPhaseOrder.size() &&
             q_receipt.phases == latticewake::sim::kCanonicalPhaseOrder,
         "integrated journey remains inside the frozen 13-phase authority");
}

void test_transition_and_combat_failures_are_atomic() {
  Simulation wrong(config());
  move_to_seam_source(wrong);
  auto wrong_command = transition_command(2, 2, wrong.preview_d4_transition());
  wrong_command.payload[7] ^= std::byte{1};
  const auto wrong_before = wrong.snapshot();
  const auto wrong_receipt =
      wrong.advance_one_tick(std::span(&wrong_command, 1));
  expect(!wrong_receipt.committed &&
             wrong_receipt.d4_rejection == D4Rejection::WrongSeamPreview &&
             wrong.snapshot().canonical_hash == wrong_before.canonical_hash &&
             wrong.snapshot().tick == wrong_before.tick,
         "wrong seam preview rejects the whole tick without mutation");

  Simulation stale(config());
  move_to_seam_source(stale);
  auto stale_command = transition_command(2, 2, stale.preview_d4_transition());
  stale_command.payload[15] ^= std::byte{1};
  const auto stale_before = stale.snapshot();
  const auto stale_receipt =
      stale.advance_one_tick(std::span(&stale_command, 1));
  expect(!stale_receipt.committed &&
             stale_receipt.d4_rejection == D4Rejection::StaleActorPreview &&
             stale.snapshot().canonical_hash == stale_before.canonical_hash,
         "stale actor-state preview rejects without spending energy or "
         "advancing time");

  Simulation blocked(config());
  move_to_seam_source(blocked);
  const auto blocked_before = blocked.snapshot();
  auto illegal_move = command_for(2, 2, ActionKind::MovePositiveAxis0);
  const auto blocked_receipt =
      blocked.advance_one_tick(std::span(&illegal_move, 1));
  expect(
      !blocked_receipt.committed &&
          blocked_receipt.d4_rejection == D4Rejection::IllegalMovement &&
          blocked.snapshot().canonical_hash == blocked_before.canonical_hash,
      "missing ordinary adjacency cannot be inferred from coordinate bounds");

  Simulation combat(config());
  const std::array first_q = {command_for(1, 1, ActionKind::CombatProbe)};
  expect(combat.advance_one_tick(first_q).committed, "first legal Q commits");
  const auto combat_before = combat.snapshot();
  const std::array duplicate_status_q = {
      command_for(2, 2, ActionKind::CombatProbe)};
  const auto combat_receipt = combat.advance_one_tick(duplicate_status_q);
  expect(!combat_receipt.committed &&
             combat_receipt.d4_rejection == D4Rejection::CombatRejected &&
             combat.snapshot().canonical_hash == combat_before.canonical_hash &&
             combat.snapshot().combat_event_count ==
                 combat_before.combat_event_count &&
             combat.snapshot().universe_ticks == combat_before.universe_ticks,
         "failed combat publishes no RNG, damage, trail, status, sequence, or "
         "time mutation");
}

void test_return_vow_round_trip_and_completion_gate() {
  using latticewake::sim::integration::kD4ReturnVowSeamId;
  using latticewake::sim::progression::TrustedD4CompletionIssueStatus;

  Simulation direct_boss(config());
  const std::array q = {command_for(1, 1, ActionKind::CombatProbe)};
  expect(direct_boss.advance_one_tick(q).committed,
         "a lawful boss preparation can begin without a Return Vow");
  auto telegraph = objective_command(2, 1, ActionKind::TelegraphBossStrike, 1,
                                    direct_boss);
  expect(direct_boss.advance_one_tick(std::span(&telegraph, 1)).committed,
         "hostile telegraph remains a canonical command");
  auto guard = objective_command(3, 2, ActionKind::GuardObjective, 0,
                                 direct_boss);
  expect(direct_boss.advance_one_tick(std::span(&guard, 1)).committed,
         "the player can guard a disclosed objective");
  auto commit = objective_command(4, 2, ActionKind::CommitBossStrike, 1,
                                  direct_boss);
  expect(direct_boss.advance_one_tick(std::span(&commit, 1)).committed,
         "a guarded strike resolves even when campaign completion is gated");
  latticewake::sim::progression::D4CompletionAttestation attestation{};
  expect(direct_boss.issue_d4_completion_attestation({}, attestation) ==
             TrustedD4CompletionIssueStatus::Incomplete,
         "boss completion at the origin has no material x4 traversal/return evidence");

  Simulation simulation(config());
  move_to_seam_source(simulation);
  const auto forward = simulation.preview_d4_transition();
  expect(forward.ready &&
             forward.seam_id == latticewake::sim::integration::kD4SeamId &&
             forward.destination_axes[3] != 0,
         "the forward seam materially changes the operational x4 fold phase");
  const std::array forward_command = {transition_command(2, 2, forward)};
  expect(simulation.advance_one_tick(forward_command).committed &&
             simulation.advance_one_tick({}).committed,
         "the forward x1-x4 transit commits and settles canonically");

  const auto return_preview = simulation.preview_d4_transition();
  const auto destination = simulation.snapshot();
  expect(return_preview.ready && return_preview.seam_id == kD4ReturnVowSeamId &&
             return_preview.destination_axes ==
                 std::array<std::int64_t, 4>{1, 0, 0, 0} &&
             simulation.cancel_d4_transition(return_preview) &&
             simulation.snapshot().canonical_hash == destination.canonical_hash,
         "the registered Return Vow is reachable at the destination and cancellation is inert");

  auto forged_forward = return_preview;
  forged_forward.seam_id = latticewake::sim::integration::kD4SeamId;
  auto wrong_inverse = transition_command(4, 3, forged_forward);
  const auto wrong_before = simulation.snapshot();
  const auto wrong_receipt =
      simulation.advance_one_tick(std::span(&wrong_inverse, 1));
  expect(!wrong_receipt.committed &&
             wrong_receipt.d4_rejection == D4Rejection::WrongSeamPreview &&
             simulation.snapshot().canonical_hash == wrong_before.canonical_hash,
         "a forward seam receipt cannot execute from the Return Vow source");

  const std::array return_command = {transition_command(4, 3, return_preview)};
  expect(simulation.advance_one_tick(return_command).committed &&
             simulation.advance_one_tick({}).committed,
         "the exact inverse Return Vow commits and settles through canonical transit");
  const auto returned = simulation.snapshot();
  expect(returned.player_axes == std::array<std::int64_t, 4>{1, 0, 0, 0},
         "forward then inverse transit restores the lawful seam-source coordinate");

  auto double_return = transition_command(6, 4, return_preview);
  const auto double_before = simulation.snapshot();
  const auto double_receipt =
      simulation.advance_one_tick(std::span(&double_return, 1));
  expect(!double_receipt.committed &&
             double_receipt.d4_rejection == D4Rejection::StaleActorPreview &&
             simulation.snapshot().canonical_hash == double_before.canonical_hash,
         "a consumed Return Vow receipt cannot double-return or mutate authority");

  const std::array round_trip_q = {command_for(6, 4, ActionKind::CombatProbe)};
  expect(simulation.advance_one_tick(round_trip_q).committed,
         "combat remains available after the required return path");
  auto round_trip_telegraph = objective_command(
      7, 1, ActionKind::TelegraphBossStrike, 1, simulation);
  expect(simulation.advance_one_tick(std::span(&round_trip_telegraph, 1)).committed,
         "the boss telegraph follows the completed route journey");
  auto round_trip_guard =
      objective_command(8, 5, ActionKind::GuardObjective, 0, simulation);
  expect(simulation.advance_one_tick(std::span(&round_trip_guard, 1)).committed,
         "the objective guard binds the post-return state");
  auto round_trip_commit = objective_command(
      9, 2, ActionKind::CommitBossStrike, 1, simulation);
  expect(simulation.advance_one_tick(std::span(&round_trip_commit, 1)).committed &&
             simulation.issue_d4_completion_attestation({}, attestation) ==
                 TrustedD4CompletionIssueStatus::Issued,
         "completion issues only after settled x4 traversal, exact return, and guarded resolution");
  latticewake::sim::SimulationCheckpoint checkpoint{};
  Simulation replayed(config());
  expect(simulation.export_checkpoint(checkpoint) &&
             replayed.import_checkpoint(checkpoint) ==
                 latticewake::sim::CheckpointImportStatus::Imported &&
             replayed.canonical_hash() == simulation.canonical_hash() &&
             replayed.issue_d4_completion_attestation({}, attestation) ==
                 TrustedD4CompletionIssueStatus::Issued,
         "the bounded transcript replays the return evidence and completion gate identically");
}

void test_hidden_actor_and_malformed_intents_reject() {
  Simulation simulation(config());
  const auto before = simulation.snapshot();
  auto ghost_admin = command_for(1, 1, ActionKind::CombatProbe);
  ghost_admin.issuer_id = 1;
  ghost_admin.actor_id = 1;
  const auto ghost_receipt =
      simulation.advance_one_tick(std::span(&ghost_admin, 1));
  expect(!ghost_receipt.committed &&
             ghost_receipt.rejection == CommandRejection::UnknownAction &&
             simulation.snapshot().canonical_hash == before.canonical_hash,
         "hostile ghost cannot use a player-only direct-mutation command path");

  auto malformed = command_for(1, 1, ActionKind::CombatProbe);
  malformed.payload_size = 1;
  malformed.payload[0] = std::byte{0xff};
  const auto malformed_receipt =
      simulation.advance_one_tick(std::span(&malformed, 1));
  expect(!malformed_receipt.committed &&
             malformed_receipt.rejection ==
                 CommandRejection::MalformedPayload &&
             simulation.snapshot().canonical_hash == before.canonical_hash,
         "undeclared payload/admin bytes fail closed at command admission");
}

void test_order_and_cold_replay_hash_chain() {
  Simulation left(config());
  Simulation right(config());
  const auto positive = command_for(1, 2, ActionKind::MovePositiveAxis0);
  const auto negative = command_for(1, 1, ActionKind::MoveNegativeAxis0);
  const std::array first_order = {positive, negative};
  const std::array second_order = {negative, positive};
  const auto left_receipt = left.advance_one_tick(first_order);
  const auto right_receipt = right.advance_one_tick(second_order);
  expect(left_receipt.committed && right_receipt.committed &&
             left_receipt.canonical_hash == right_receipt.canonical_hash,
         "arrival order cannot choose authoritative movement results");

  const auto run = [](Simulation &simulation) {
    std::array<std::uint64_t, 4> chain{};
    const std::array move = {command_for(1, 1, ActionKind::MovePositiveAxis0)};
    chain[0] = simulation.advance_one_tick(move).canonical_hash;
    const auto preview = simulation.preview_d4_transition();
    const std::array transit = {transition_command(2, 2, preview)};
    chain[1] = simulation.advance_one_tick(transit).canonical_hash;
    chain[2] = simulation.advance_one_tick({}).canonical_hash;
    const std::array q = {command_for(4, 3, ActionKind::CombatProbe)};
    chain[3] = simulation.advance_one_tick(q).canonical_hash;
    return chain;
  };
  Simulation first(config());
  Simulation cold(config());
  const auto first_chain = run(first);
  const auto cold_chain = run(cold);
  expect(first_chain == cold_chain &&
             first.snapshot().canonical_hash == cold.snapshot().canonical_hash,
         "fresh reconstruction from the same seed and commands reproduces "
         "every hash checkpoint");
  Simulation changed_seed(config(UINT64_C(0xfeedface)));
  expect(run(changed_seed) != first_chain,
         "canonical hash chain includes deterministic gameplay RNG state");
}

void test_v2_actions_resolve_current_contracts() {
  const latticewake::sim::integration::D4Environment environment(1);
  const auto topology_head = environment.seam.topology_head;

  auto wait = std::make_unique<Simulation>(config());
  const auto empty = std::make_unique<Simulation>(config());
  const auto empty_hash = empty->canonical_hash();
  const std::array wait_command = {command_for(1, 1, ActionKind::Wait)};
  const auto wait_receipt = wait->advance_one_tick(wait_command);
  expect(wait_receipt.committed && wait->snapshot().universe_ticks == 1 &&
             wait->canonical_hash() != empty_hash,
         "v2 Wait is admitted canonically and only fixed time/command state advances");

  auto edge = std::make_unique<Simulation>(config());
  auto observed_edge = command_for(1, 1, ActionKind::TraverseObservedEdge);
  latticewake::sim::encode_action_payload(
      observed_edge,
      latticewake::sim::ObservedEdgePayload{.edge_id = 10,
                                             .topology_head = topology_head});
  const auto edge_receipt = edge->advance_one_tick(std::span(&observed_edge, 1));
  expect(edge_receipt.committed && edge->snapshot().player_axes[0] == 1,
         "v2 observed-edge movement resolves the named current local edge");

  auto stale_edge = std::make_unique<Simulation>(config());
  auto stale_edge_command = observed_edge;
  stale_edge_command.payload[8] ^= std::byte{1};
  const auto stale_before = stale_edge->snapshot();
  const auto stale_edge_receipt =
      stale_edge->advance_one_tick(std::span(&stale_edge_command, 1));
  expect(!stale_edge_receipt.committed &&
             stale_edge_receipt.d4_rejection == D4Rejection::StaleTopology &&
             stale_edge->snapshot().canonical_hash == stale_before.canonical_hash,
         "v2 observed-edge topology heads reject stale observations atomically");

  auto semantic_seam = std::make_unique<Simulation>(config());
  move_to_seam_source(*semantic_seam);
  const auto semantic_preview = semantic_seam->preview_d4_transition();
  auto seam_command = command_for(2, 2, ActionKind::TransitionObservedSeam);
  latticewake::sim::encode_action_payload(
      seam_command,
      latticewake::sim::SeamTransitionPayload{
          .seam_transition_receipt_id = semantic_preview.receipt_id,
          .topology_head = topology_head});
  const auto seam_receipt =
      semantic_seam->advance_one_tick(std::span(&seam_command, 1));
  expect(seam_receipt.committed &&
             semantic_seam->snapshot().player_phase ==
                 latticewake::universe::ActorTransitState::Phase::InTransit,
         "v2 semantic seam receipt re-resolves the immutable D4 seam at commit");

  auto expired_receipt = std::make_unique<Simulation>(config());
  move_to_seam_source(*expired_receipt);
  const auto old_preview = expired_receipt->preview_d4_transition();
  const std::array delay = {command_for(2, 2, ActionKind::Wait)};
  expect(expired_receipt->advance_one_tick(delay).committed,
         "an intervening tick advances an expiring semantic seam receipt");
  auto expired_command = command_for(3, 3, ActionKind::TransitionObservedSeam);
  latticewake::sim::encode_action_payload(
      expired_command,
      latticewake::sim::SeamTransitionPayload{
          .seam_transition_receipt_id = old_preview.receipt_id,
          .topology_head = topology_head});
  const auto expired_before = expired_receipt->snapshot();
  const auto expired =
      expired_receipt->advance_one_tick(std::span(&expired_command, 1));
  expect(!expired.committed &&
             expired.d4_rejection == D4Rejection::WrongSeamPreview &&
             expired_receipt->snapshot().canonical_hash ==
                 expired_before.canonical_hash,
         "semantic seam receipts bind their exact observation/commit tick");

  auto targeted = std::make_unique<Simulation>(config());
  auto target_q = command_for(1, 1, ActionKind::TargetedQStrike);
  latticewake::sim::encode_action_payload(
      target_q, latticewake::sim::TargetActorPayload{
                    .target_universe_generation = 1, .target_spawn_serial = 2});
  const auto target_q_receipt = targeted->advance_one_tick(std::span(&target_q, 1));
  const auto wounded = targeted->snapshot();
  expect(target_q_receipt.committed && wounded.ghost_vitality_milliunits < 6000,
         "v2 Q resolves the stable hostile identity before combat resolution");

  auto bandage = command_for(2, 2, ActionKind::CausalBandage);
  latticewake::sim::encode_action_payload(
      bandage, latticewake::sim::TargetActorPayload{
                   .target_universe_generation = 1, .target_spawn_serial = 2});
  const auto bandage_receipt = targeted->advance_one_tick(std::span(&bandage, 1));
  expect(bandage_receipt.committed &&
             targeted->snapshot().ghost_vitality_milliunits >
                 wounded.ghost_vitality_milliunits,
         "Bandage appends a predecessor-bound authoritative healing trail event");

  auto pulse = std::make_unique<Simulation>(config());
  const std::array pulse_command = {command_for(1, 1, ActionKind::RoutePulse)};
  const auto pulse_receipt = pulse->advance_one_tick(pulse_command);
  expect(pulse_receipt.committed && pulse->snapshot().causal_event_count == 2 &&
             pulse->snapshot().last_causal_observation_tick == 1,
         "Route Pulse emits a bounded canonical route observation in the causal ledger");

  auto stale_target = std::make_unique<Simulation>(config());
  auto invalid_target = target_q;
  latticewake::sim::encode_action_payload(
      invalid_target, latticewake::sim::TargetActorPayload{
                          .target_universe_generation = 1,
                          .target_spawn_serial = 99});
  const auto target_before = stale_target->snapshot();
  const auto target_receipt =
      stale_target->advance_one_tick(std::span(&invalid_target, 1));
  expect(!target_receipt.committed &&
             target_receipt.d4_rejection == D4Rejection::StaleTarget &&
             stale_target->snapshot().canonical_hash == target_before.canonical_hash,
         "stable actor targets cannot rebind across the current D4 roster");

  latticewake::sim::SimulationCheckpoint checkpoint;
  expect(targeted->export_checkpoint(checkpoint),
         "v2 action transcript remains exportable through the existing checkpoint contract");
  auto replayed = std::make_unique<Simulation>(config());
  expect(replayed->import_checkpoint(checkpoint) ==
                 latticewake::sim::CheckpointImportStatus::Imported &&
             replayed->canonical_hash() == targeted->canonical_hash(),
         "checkpoint replay re-admits v2 target actions to the identical canonical hash");
}

void test_unavailable_contracts_and_conflicts_fail_closed() {
  const latticewake::sim::integration::D4Environment environment(1);
  const auto topology_head = environment.seam.topology_head;
  const auto expect_unsupported = [topology_head](ActionKind kind) {
    Simulation simulation(config());
    auto command = command_for(1, 1, kind);
    if (kind == ActionKind::TrackTrail || kind == ActionKind::DenySeam) {
      latticewake::sim::encode_action_payload(
          command, latticewake::sim::ObservedEdgePayload{.edge_id = 10,
                                                          .topology_head = topology_head});
    } else {
      latticewake::sim::encode_action_payload(
          command, latticewake::sim::TargetActorPayload{
                       .target_universe_generation = 1, .target_spawn_serial = 2});
    }
    const auto before = simulation.snapshot();
    const auto receipt = simulation.advance_one_tick(std::span(&command, 1));
    return !receipt.committed &&
           receipt.d4_rejection == D4Rejection::UnsupportedAction &&
           simulation.snapshot().canonical_hash == before.canonical_hash;
  };
  expect(expect_unsupported(ActionKind::TrackTrail) &&
             expect_unsupported(ActionKind::DenySeam),
         "actions lacking a trail binding or seam-state contract fail closed");

  Simulation conflict(config());
  auto targeted = command_for(1, 1, ActionKind::TargetedQStrike);
  latticewake::sim::encode_action_payload(
      targeted, latticewake::sim::TargetActorPayload{
                    .target_universe_generation = 1, .target_spawn_serial = 2});
  const auto probe = command_for(1, 2, ActionKind::CombatProbe);
  const std::array conflicting = {targeted, probe};
  const auto before = conflict.snapshot();
  const auto receipt = conflict.advance_one_tick(conflicting);
  expect(!receipt.committed && receipt.d4_rejection == D4Rejection::IllegalCombat &&
             conflict.snapshot().canonical_hash == before.canonical_hash,
         "v2 and v1 combat commands cannot race in one canonical combat phase");

  Simulation cross_actor(config());
  auto command = command_for(1, 1, ActionKind::Wait);
  command.issuer_id = 1;
  command.actor_id = 1;
  const auto cross_receipt = cross_actor.advance_one_tick(std::span(&command, 1));
  expect(cross_receipt.committed,
         "the declared hostile resident can emit its canonical Wait intent");
}

void test_committed_tick_has_no_heap_allocation() {
  Simulation simulation(config());
  const std::array q = {command_for(1, 1, ActionKind::CombatProbe)};
  allocation_probe::count = 0;
  allocation_probe::enabled = true;
  const auto receipt = simulation.advance_one_tick(q);
  allocation_probe::enabled = false;
  expect(receipt.committed && allocation_probe::count == 0,
         "committed scalar tick performs no heap allocation");

  Simulation v2_simulation(config());
  auto targeted = command_for(1, 1, ActionKind::TargetedQStrike);
  latticewake::sim::encode_action_payload(
      targeted, latticewake::sim::TargetActorPayload{
                    .target_universe_generation = 1, .target_spawn_serial = 2});
  allocation_probe::count = 0;
  allocation_probe::enabled = true;
  const auto v2_receipt = v2_simulation.advance_one_tick(std::span(&targeted, 1));
  allocation_probe::enabled = false;
  expect(v2_receipt.committed && allocation_probe::count == 0,
         "v2 target resolution and combat remain fixed-capacity per tick");

  Simulation return_vow(config());
  move_to_seam_source(return_vow);
  const auto forward = return_vow.preview_d4_transition();
  const std::array forward_command = {transition_command(2, 2, forward)};
  allocation_probe::count = 0;
  allocation_probe::enabled = true;
  const auto forward_receipt = return_vow.advance_one_tick(forward_command);
  const auto forward_settlement = return_vow.advance_one_tick({});
  allocation_probe::enabled = false;
  const auto forward_allocations = allocation_probe::count;
  const auto inverse = return_vow.preview_d4_transition();
  const std::array inverse_command = {transition_command(4, 3, inverse)};
  allocation_probe::count = 0;
  allocation_probe::enabled = true;
  const auto inverse_receipt = return_vow.advance_one_tick(inverse_command);
  const auto inverse_settlement = return_vow.advance_one_tick({});
  allocation_probe::enabled = false;
  expect(forward_receipt.committed && forward_settlement.committed &&
             inverse_receipt.committed && inverse_settlement.committed &&
             forward_allocations == 0 && allocation_probe::count == 0,
         "forward and inverse sparse seam settlement add no fixed-tick heap work");
}

} // namespace

int main() {
  test_default_d4_hash_uses_semantic_population_defaults();
  test_real_d4_journey_and_snapshot();
  test_transition_and_combat_failures_are_atomic();
  test_return_vow_round_trip_and_completion_gate();
  test_hidden_actor_and_malformed_intents_reject();
  test_order_and_cold_replay_hash_chain();
  test_v2_actions_resolve_current_contracts();
  test_unavailable_contracts_and_conflicts_fail_closed();
  test_committed_tick_has_no_heap_allocation();
  if (failures == 0)
    std::cout << "D4 vertical-slice integration tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
