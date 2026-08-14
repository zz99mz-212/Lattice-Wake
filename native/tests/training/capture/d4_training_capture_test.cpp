#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "ai/runtime/d4_runtime_bridge.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/tick/simulation.hpp"
#include "training/capture/d4_training_capture.hpp"
#include "training/selfplay/training_factory.hpp"

namespace {

using namespace latticewake;
using namespace latticewake::training::capture;
namespace admission = latticewake::ai::command_admission;
namespace policy = latticewake::ai::policy;
namespace runtime = latticewake::ai::runtime;
namespace selfplay = latticewake::training::selfplay;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

sim::SimulationConfig simulation_config() {
  return {.session_id = 0x7431U,
          .master_seed = UINT64_C(0x5f2c17a903d86be1),
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = sim::kTickPipelineVersion};
}

sim::Command player_command(std::uint64_t tick, std::uint64_t sequence,
                            sim::ActionKind kind) {
  sim::Command command{};
  command.session_id = simulation_config().session_id;
  command.target_tick = tick;
  command.issuer_id = 0;
  command.issuer_sequence = sequence;
  command.kind = kind;
  command.actor_id = 0;
  command.ruleset_generation = simulation_config().ruleset_generation;
  command.content_compatibility_generation =
      simulation_config().content_compatibility_generation;
  command.tick_pipeline_version = simulation_config().tick_pipeline_version;
  return command;
}

sim::Command transition_command(
    std::uint64_t tick, std::uint64_t sequence,
    const sim::integration::D4TransitionPreview &preview) {
  auto command = player_command(tick, sequence,
                                sim::ActionKind::MovePositiveAxis0);
  expect(sim::integration::write_transition_payload(preview, command),
         "Return Vow transition command encodes");
  return command;
}

policy::StableActorId policy_id(sim::actors::StableActorIdentity actor) {
  return {actor.universe_generation, actor.spawn_serial};
}

std::uint64_t node_for(const sim::checkpoint::CanonicalBaseState &state,
                       sim::actors::StableActorIdentity identity) {
  for (const auto &transit : state.d4.transit) {
    if (transit.actor_id == identity.spawn_serial) return transit.node_id;
  }
  return 0;
}

std::uint16_t actor_flags(const sim::actors::ActorView &actor) {
  std::uint16_t flags = actor.defeated
                            ? static_cast<std::uint16_t>(
                                  policy::ActorDefeated)
                            : 0U;
  for (std::size_t index = 0; index < actor.status_count; ++index) {
    if (actor.statuses[index].kind == sim::actors::StatusKind::Bleeding)
      flags |= policy::ActorBleeding;
  }
  return flags;
}

policy::ObservationProof proof_for(
    const sim::checkpoint::CanonicalBaseState &state,
    std::uint64_t instrument) {
  return {.instrument_id = instrument,
          .source_tick = state.canonical.tick,
          .delivery_tick = state.canonical.tick,
          .frame_id = state.state_digest,
          .source_state_digest = state.state_digest,
          .horizon_units = 1,
          .precision_units = 1,
          .uncertainty_units = 0,
          .age_ticks = 0,
          .access = policy::ObservationAccess::AdmittedLocal,
          .occlusion = policy::OcclusionResult::Clear};
}

struct StepMaterial final {
  sim::checkpoint::CanonicalBaseState state{};
  std::array<policy::ObservedActor, 2> actors{};
  std::array<policy::ObservedObjective, 1> objectives{};
  std::size_t objective_count = 0;
  std::array<policy::LegalIntent, 1> intents{};
  std::array<admission::CanonicalActorBinding, 1> actor_bindings{};
  std::array<admission::CanonicalIntentBinding, 1> intent_bindings{};
  runtime::RuntimeRequest runtime_request{};
  runtime::RuntimeReceipt runtime_receipt{};
  D4CaptureStep capture_step{};

  void build(const content::catalog::Catalog &catalog, std::uint64_t job_id) {
    runtime_request = {
        .identity = runtime::D4RuntimeIdentity::ResidentGhost,
        .deadline_universe_tick = state.canonical.tick + 1U,
        .work_budget_units = 8,
        .cancel_after_work_units = UINT64_MAX,
        .cancellation_poll_work_units = 1,
        .logical_worker_count = 1,
        .job_id = job_id,
        .job_submission_sequence = state.canonical.tick,
        .candidate_count = 1,
        .scalar_fallback = {hpc::ExecutorId::ScalarCpu, 1},
    };
    runtime_request.candidates[0] = runtime_request.scalar_fallback;
    const auto pending = runtime::decide_d4_command_candidate(
        state, catalog, runtime_request);
    expect(pending.status ==
                   runtime::RuntimeStatus::CanonicalActorAdmissionRequired &&
               pending.candidate_ready,
           "real runtime builds an observation/admission candidate");
    runtime_request.actor_admission = {
        .canonical_hash = state.canonical_hash,
        .actor = pending.identity.resident_actor,
        .issuer_id = state.d4.ghost.slot,
        .actor_id = state.d4.ghost.slot,
        .next_issuer_sequence = pending.next_issuer_sequence,
        .admitted = true,
    };
    runtime_receipt = runtime::decide_d4_command_candidate(
        state, catalog, runtime_request);
    expect(runtime_receipt.status == runtime::RuntimeStatus::Ready &&
               runtime_receipt.simulation_submission_ready,
           "real runtime receipt is ready for canonical Simulation admission");

    std::size_t actor_count = 0;
    const std::array resident_ids{state.d4.player, state.d4.ghost};
    for (const auto resident_id : resident_ids) {
      const auto &slot = state.d4.roster.slots[resident_id.slot];
      const auto stable = policy_id(slot.actor.identity);
      actors[actor_count++] = {
          .actor = stable,
          .role = stable == runtime_receipt.identity.resident_actor
                      ? policy::ActorRole::TrailseekerGhost
                      : policy::ActorRole::AlliedChampion,
          .relation = stable == runtime_receipt.identity.resident_actor
                          ? policy::Relation::Self
                          : policy::Relation::Hostile,
          .node_id = node_for(state, slot.actor.identity),
          .vitality_milliunits =
              slot.actor.resources.vitality.current.milli_units,
          .maximum_vitality_milliunits =
              slot.actor.resources.vitality.maximum.milli_units,
          .stability_milliunits =
              slot.actor.resources.stability.current.milli_units,
          .threat_units = slot.actor.team == sim::actors::Team::Hostile ? 1U
                                                                        : 0U,
          .flags = actor_flags(slot.actor),
          .proof = proof_for(state, state.d4.encounter.roster_head),
      };
    }
    std::sort(actors.begin(), actors.end(),
              [](const policy::ObservedActor &left,
                 const policy::ObservedActor &right) {
                return left.actor.universe_generation <
                           right.actor.universe_generation ||
                       (left.actor.universe_generation ==
                            right.actor.universe_generation &&
                        left.actor.spawn_serial < right.actor.spawn_serial);
              });
    if (runtime_receipt.decision.intent.kind ==
        policy::IntentKind::TelegraphAnchorStrike) {
      objectives[0] = {
          .objective_id = state.d4.encounter.objective_id,
          .state = policy::ObjectiveState::Active,
          .node_id = node_for(
              state,
              state.d4.roster.slots[state.d4.ghost.slot].actor.identity),
          .priority_units = 1,
          .proof = proof_for(state, state.d4.encounter.objective_head),
      };
      objective_count = 1;
    }
    intents[0] = runtime_receipt.decision.intent;
    actor_bindings[0] = {
        .policy_actor = runtime_receipt.identity.resident_actor,
        .issuer_id = state.d4.ghost.slot,
        .actor_id = state.d4.ghost.slot,
        .active = true,
    };
    intent_bindings[0] = {
        .intent = intents[0],
        .mapping = intents[0].kind == policy::IntentKind::Wait
                       ? admission::CommandMapping::Wait
                       : admission::CommandMapping::TelegraphBossStrike,
    };
    const policy::ObservationPage observation{
        .heads = runtime_receipt.heads,
        .observer = runtime_receipt.identity.resident_actor,
        .policy = runtime_receipt.identity.policy,
        .canonical_seed = state.state_digest,
        .edges = {},
        .actors = actors,
        .weather = {},
        .objectives =
            std::span(objectives.data(), objective_count),
    };
    const admission::CanonicalAdmissionFacts facts{
        .current_tick = state.canonical.tick,
        .canonical_hash = state.canonical_hash,
        .heads = runtime_receipt.heads,
        .session_id = state.configuration.session_id,
        .ruleset_generation = state.configuration.ruleset_generation,
        .content_compatibility_generation =
            state.configuration.content_compatibility_generation,
        .tick_pipeline_version = state.configuration.tick_pipeline_version,
        .actors = actor_bindings,
        .intent_bindings = intent_bindings,
    };
    capture_step = {
        .source_state = &state,
        .observation = observation,
        .legal_intents = intents,
        .canonical_admission = facts,
        .runtime_request = runtime_request,
        .runtime_receipt = runtime_receipt,
        .reward_contract_digest = UINT64_C(0x9917a401),
        .reward_microunits = 25,
    };
    std::array<std::byte, policy::kMaximumCanonicalObservationBytes> bytes{};
    expect(policy::encode_observation_le(observation, bytes).digest ==
               runtime_receipt.decision.observation_digest,
           "test copies the exact real runtime observation page");
  }
};

struct Fixture final {
  content::catalog::Catalog catalog{};
  persistence::Replay replay{};
  sim::SimulationCheckpoint checkpoint{};
  sim::checkpoint::CanonicalBaseState terminal{};
  std::array<StepMaterial, 2> materials{};
  std::array<D4CaptureStep, 2> steps{};

  Fixture() {
    expect(content::catalog::admit(content::catalog::make_d4_fixture(),
                                   catalog) ==
               content::catalog::AdmissionStatus::Valid,
           "D4 content catalog admits");
    sim::Simulation simulation(simulation_config());
    replay.configuration = simulation_config();
    const auto commit = [&](std::span<const sim::Command> commands) {
      const auto receipt = simulation.advance_one_tick(commands);
      expect(receipt.committed, "fixture tick commits through Simulation");
      replay.ticks.push_back({.tick = receipt.committed_tick,
                              .commands = {commands.begin(), commands.end()}});
      replay.checkpoints.push_back(
          {.tick = receipt.committed_tick,
           .canonical_hash = receipt.canonical_hash});
    };

    const std::array move = {
        player_command(1, 1, sim::ActionKind::MovePositiveAxis0)};
    commit(move);
    const std::array forward = {
        transition_command(2, 2, simulation.preview_d4_transition())};
    commit(forward);
    commit({});
    const std::array returned = {
        transition_command(4, 3, simulation.preview_d4_transition())};
    commit(returned);
    commit({});
    expect(simulation.export_base_state(materials[0].state) &&
               materials[0].state.d4.return_vow.forward_settled &&
               materials[0].state.d4.return_vow.return_settled,
           "real capture segment begins after the settled Return Vow");
    materials[0].build(catalog, 9001);
    const std::array first_ai = {materials[0].runtime_receipt.candidate};
    commit(first_ai);
    expect(simulation.export_base_state(materials[1].state),
           "second real runtime source state exports");
    materials[1].build(catalog, 9002);
    const std::array second_ai = {materials[1].runtime_receipt.candidate};
    commit(second_ai);
    expect(simulation.export_base_state(terminal) &&
               simulation.export_checkpoint(checkpoint),
           "terminal base and full replay checkpoint export");
    for (std::size_t index = 0; index < materials.size(); ++index) {
      steps[index] = materials[index].capture_step;
    }
  }

  D4CaptureRequest request() const {
    return {
        .episode_id = 7001,
        .episode_seed = simulation_config().master_seed,
        .first_sequence_in_episode = 0,
        .replay = &replay,
        .checkpoint = &checkpoint,
        .terminal_base_state = &terminal,
        .catalog = &catalog,
        .provenance = {.source_license_digest = 11,
                       .generator_build_digest = 12,
                       .replay_verifier_digest = 13,
                       .privacy_policy_digest = 14,
                       .consent_receipt_digest = 15,
                       .poison_scan_receipt_digest = 16},
        .steps = steps,
    };
  }
};

CaptureConfig capture_config() {
  return {.maximum_records = 16,
          .maximum_retained_bytes = 4U * 1024U * 1024U,
          .maximum_work_units = 128,
          .cancel_after_work_units = UINT64_MAX,
          .cancellation_poll_work_units = 1};
}

struct Sink final : selfplay::DatasetTransaction {
  bool begin(const selfplay::EvaluationReceipt &,
             std::uint32_t) noexcept override {
    return true;
  }
  bool write_chunk(std::span<const selfplay::TrajectoryRecord> records,
                   const selfplay::ChunkReceipt &) noexcept override {
    count += records.size();
    return true;
  }
  bool commit() noexcept override { return true; }
  void rollback() noexcept override {}
  std::size_t count = 0;
};

selfplay::FactoryConfig factory_config() {
  return {.master_seed = 71,
          .dataset_contract_digest = 72,
          .maximum_records = 16,
          .chunk_records = 4,
          .maximum_retained_bytes = 4U * 1024U * 1024U,
          .maximum_work_units = 1024};
}

void test_real_capture_and_training_factory() {
  const auto fixture = std::make_unique<Fixture>();
  auto capture = std::make_unique<D4TrainingCapture>(capture_config());
  std::array<selfplay::TrajectoryRecord, 2> records{};
  const auto receipt = capture->capture(fixture->request(), records);
  expect(receipt.status == CaptureStatus::Ready &&
             receipt.record_count == 2 && receipt.output_published &&
             receipt.scalar_cpu_reference && receipt.replay_digest != 0 &&
             receipt.peak_retained_bytes <= 16U * 1024U * 1024U,
         "governed scalar capture publishes two bounded records atomically");
  expect(records[0].tick == 5 && records[1].tick == 6 &&
             records[0].authority.replay_digest ==
                 records[1].authority.replay_digest &&
             records[0].authority.canonical_checkpoint_digest ==
                 fixture->materials[0].state.state_digest &&
             records[0].legal_intents[records[0].selected_legal_intent]
                     .intent_id ==
                 fixture->materials[0].runtime_receipt.decision.intent.intent_id,
         "records bind exact replay, base-state, observation and selected intent identities");

  auto factory = std::make_unique<selfplay::TrainingFactory>(factory_config());
  expect(factory->ingest(records[0]).status == selfplay::FactoryStatus::Ready &&
             factory->ingest(records[1]).status == selfplay::FactoryStatus::Ready,
         "real capture feeds the existing TrainingFactory without an adapter bypass");
  Sink sink{};
  const auto evaluation = factory->finish(sink);
  expect(evaluation.status == selfplay::FactoryStatus::Ready &&
             evaluation.transaction_committed && sink.count == 2,
         "TrainingFactory commits the captured segment transactionally");
}

void test_receipt_hash_observation_and_legal_tamper() {
  auto fixture = std::make_unique<Fixture>();
  auto capture = std::make_unique<D4TrainingCapture>(capture_config());
  std::array<selfplay::TrajectoryRecord, 2> output{};
  output[0].record_digest = 0xa5;

  auto state = fixture->materials[0].state;
  state.canonical_hash ^= 1U;
  fixture->steps[0].source_state = &state;
  auto result = capture->capture(fixture->request(), output);
  expect((result.status == CaptureStatus::AuthorityIdentityMismatch ||
          result.status == CaptureStatus::BaseStateRejected) &&
             output[0].record_digest == 0xa5,
         "tampered canonical base hash rejects without partial output");
  fixture->steps[0].source_state = &fixture->materials[0].state;

  auto profile_mismatch = fixture->materials[0].state;
  profile_mismatch.configuration.resident_profile =
      sim::D4ResidentProfile::MixedSeven;
  fixture->steps[0].source_state = &profile_mismatch;
  const auto original_observation_seed = fixture->steps[0].observation.canonical_seed;
  fixture->steps[0].observation.canonical_seed ^= 1U;
  result = capture->capture(fixture->request(), output);
  expect(result.status == CaptureStatus::AuthorityIdentityMismatch &&
             output[0].record_digest == 0xa5,
         "profile-only state mismatch rejects at configuration identity before observation");
  fixture->steps[0].observation.canonical_seed = original_observation_seed;
  fixture->steps[0].source_state = &fixture->materials[0].state;

  auto checkpoint = fixture->checkpoint;
  checkpoint.canonical_hash ^= 1U;
  auto request = fixture->request();
  request.checkpoint = &checkpoint;
  expect(capture->capture(request, output).status ==
             CaptureStatus::CheckpointRejected,
         "tampered canonical checkpoint receipt rejects");

  auto replay = fixture->replay;
  replay.checkpoints[0].canonical_hash ^= 1U;
  request = fixture->request();
  request.replay = &replay;
  expect(capture->capture(request, output).status ==
             CaptureStatus::ReplayRejected,
         "tampered replay checkpoint hash rejects by cold replay");

  auto receipt = fixture->steps[0].runtime_receipt;
  receipt.source_state_digest ^= 1U;
  fixture->steps[0].runtime_receipt = receipt;
  expect(capture->capture(fixture->request(), output).status ==
             CaptureStatus::RuntimeReceiptMismatch,
         "tampered real runtime receipt rejects");
  fixture->steps[0].runtime_receipt =
      fixture->materials[0].runtime_receipt;

  receipt = fixture->steps[0].runtime_receipt;
  receipt.command_admission.canonical_hash ^= 1U;
  fixture->steps[0].runtime_receipt = receipt;
  expect(capture->capture(fixture->request(), output).status ==
             CaptureStatus::AdmissionReceiptMismatch,
         "tampered command-admission receipt rejects");
  fixture->steps[0].runtime_receipt =
      fixture->materials[0].runtime_receipt;

  receipt = fixture->steps[0].runtime_receipt;
  receipt.decision.intent_digest ^= 1U;
  fixture->steps[0].runtime_receipt = receipt;
  expect(capture->capture(fixture->request(), output).status ==
             CaptureStatus::DecisionReceiptMismatch,
         "tampered policy decision receipt rejects");
  fixture->steps[0].runtime_receipt =
      fixture->materials[0].runtime_receipt;

  fixture->materials[0].intents[0].intent_id += 10U;
  expect(capture->capture(fixture->request(), output).status !=
             CaptureStatus::Ready,
         "tampered legal label rejects against the real decision/catalog");
  fixture->materials[0].intents[0] =
      fixture->materials[0].runtime_receipt.decision.intent;
}

void test_runtime_identity_aliases_and_profile_are_not_promotable() {
  auto fixture = std::make_unique<Fixture>();
  auto capture = std::make_unique<D4TrainingCapture>(capture_config());
  std::array<selfplay::TrajectoryRecord, 2> output{};
  output[0].record_digest = UINT64_C(0xfeed);
  const auto original = fixture->steps[0].runtime_receipt;

  const auto expect_receipt_rejected = [&](auto mutate,
                                           std::string_view message) {
    auto forged = original;
    mutate(forged);
    fixture->steps[0].runtime_receipt = forged;
    const auto result = capture->capture(fixture->request(), output);
    expect(result.status == CaptureStatus::RuntimeReceiptMismatch &&
               output[0].record_digest == UINT64_C(0xfeed),
           message);
    fixture->steps[0].runtime_receipt = original;
  };

  // Counterfold is the admitted ghost content.  The old Trailseeker name is
  // a policy/content alias and must not be allowed to become a new training
  // identity merely because the receipt remains structurally well formed.
  expect_receipt_rejected(
      [](runtime::RuntimeReceipt &receipt) {
        receipt.identity.content_id = "ghost.trailseeker";
      },
      "Counterfold receipt rejects the stale Trailseeker content alias");

  // Prism Herald is the admitted Vesper runtime content.  The old Vesper
  // content name is intentionally a negative control, not a compatibility
  // alias for promotion.
  expect_receipt_rejected(
      [](runtime::RuntimeReceipt &receipt) {
        receipt.identity.content_id = "champion.rival.vesper";
      },
      "Prism receipt rejects the stale Vesper content alias");

  // Counterfold Judge is the admitted Anchor policy content.  The old
  // Anchor Colossus name cannot be paired with the current policy enum.
  expect_receipt_rejected(
      [](runtime::RuntimeReceipt &receipt) {
        receipt.identity.content_id = "boss.anchor-colossus";
      },
      "Judge receipt rejects the stale Anchor boss content alias");

  {
    auto forged = original;
    forged.identity.policy = policy::PolicyIdentity::PathfinderRouteWarden;
    fixture->steps[0].runtime_receipt = forged;
    expect(capture->capture(fixture->request(), output).status ==
               CaptureStatus::ObservationRejected &&
               output[0].record_digest == UINT64_C(0xfeed),
           "Counterfold receipt rejects a Pathfinder policy-enum mismatch");
    fixture->steps[0].runtime_receipt = original;
  }

  // A MixedSeven source profile belongs to the separate production bootstrap
  // contract.  D4 capture cannot silently reinterpret it as the legacy D4
  // identity just because the state bytes otherwise look similar.
  auto mixed_terminal = fixture->terminal;
  mixed_terminal.configuration.resident_profile = sim::D4ResidentProfile::MixedSeven;
  auto request = fixture->request();
  request.terminal_base_state = &mixed_terminal;
  expect(capture->capture(request, output).status ==
             CaptureStatus::BaseStateRejected &&
             output[0].record_digest == UINT64_C(0xfeed),
         "MixedSeven profile cannot enter the legacy D4 capture contract");
}

void test_hidden_future_cancel_cap_provenance_and_split_leakage() {
  auto fixture = std::make_unique<Fixture>();
  std::array<selfplay::TrajectoryRecord, 2> output{};
  output[0].record_digest = 0x5a;
  auto capture = std::make_unique<D4TrainingCapture>(capture_config());

  fixture->materials[0].actors[0].proof.access =
      policy::ObservationAccess::HiddenCanonical;
  expect(capture->capture(fixture->request(), output).status ==
             CaptureStatus::HiddenOrFutureObservation &&
             output[0].record_digest == 0x5a,
         "hidden canonical observation rejects and output stays untouched");
  fixture->materials[0].actors[0].proof.access =
      policy::ObservationAccess::AdmittedLocal;
  fixture->materials[0].actors[0].proof.delivery_tick =
      fixture->materials[0].state.canonical.tick + 1U;
  expect(capture->capture(fixture->request(), output).status ==
             CaptureStatus::HiddenOrFutureObservation,
         "future observation rejects");
  fixture->materials[0].actors[0].proof.delivery_tick =
      fixture->materials[0].state.canonical.tick;

  auto cancelled_config = capture_config();
  cancelled_config.cancel_after_work_units = 0;
  auto cancelled = std::make_unique<D4TrainingCapture>(cancelled_config);
  expect(cancelled->capture(fixture->request(), output).status ==
                 CaptureStatus::Cancelled &&
             output[0].record_digest == 0x5a,
         "deterministic cancellation publishes no record prefix");

  expect(capture->capture(fixture->request(),
                          std::span(output).first(1)).status ==
                 CaptureStatus::OutputCapacityExceeded &&
             output[0].record_digest == 0x5a,
         "short output capacity rejects atomically");
  auto request = fixture->request();
  request.provenance.poison_scan_receipt_digest = 0;
  expect(capture->capture(request, output).status ==
             CaptureStatus::ProvenanceRejected,
         "missing poison/provenance pin rejects before capture");

  expect(capture->capture(fixture->request(), output).status ==
             CaptureStatus::Ready,
         "untampered segment remains capturable after negative controls");
  bool saw_split_leakage = false;
  for (std::uint64_t seed = 1; seed < 128 && !saw_split_leakage; ++seed) {
    auto config = factory_config();
    config.master_seed = seed;
    config.holdout_world_digests[0] =
        output[0].curriculum.world_identity_digest;
    config.holdout_world_count = 1;
    auto factory = std::make_unique<selfplay::TrainingFactory>(config);
    if (factory->ingest(output[0]).status != selfplay::FactoryStatus::Ready)
      continue;
    auto leaked = output[1];
    leaked.curriculum.world_identity_digest += 1U;
    leaked.record_digest = selfplay::compute_record_digest(leaked);
    saw_split_leakage = factory->ingest(leaked).status ==
                        selfplay::FactoryStatus::SplitLeakage;
  }
  expect(saw_split_leakage,
         "TrainingFactory rejects an episode crossing its held-out world split");
}

} // namespace

int main() {
  test_real_capture_and_training_factory();
  test_receipt_hash_observation_and_legal_tamper();
  test_runtime_identity_aliases_and_profile_are_not_promotable();
  test_hidden_future_cancel_cap_provenance_and_split_leakage();
  if (failures == 0) {
    std::cout << "D4 governed training capture focused tests passed\n";
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
