#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>

#include "ai/runtime/d4_runtime_bridge.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "sim/tick/simulation.hpp"

namespace {

std::size_t allocations = 0;

} // namespace

void *operator new(std::size_t size) {
  ++allocations;
  if (void *value = std::malloc(size)) return value;
  throw std::bad_alloc();
}
void operator delete(void *value) noexcept { std::free(value); }
void operator delete(void *value, std::size_t) noexcept { std::free(value); }

namespace {

using namespace latticewake;
using namespace latticewake::ai::runtime;
namespace policy = latticewake::ai::policy;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

struct Fixture final {
  content::catalog::Catalog catalog{};
  sim::Simulation simulation{{.session_id = 77, .master_seed = 99}};
  sim::checkpoint::CanonicalBaseState state{};

  Fixture() {
    const auto cooked = content::catalog::make_d4_fixture();
    if (content::catalog::admit(cooked, catalog) !=
            content::catalog::AdmissionStatus::Valid ||
        !simulation.export_base_state(state)) {
      std::cerr << "FAILED: fixture setup\n";
      ++failures;
    }
  }

  [[nodiscard]] RuntimeRequest request(std::uint32_t workers = 1) const noexcept {
    RuntimeRequest result{
        .identity = D4RuntimeIdentity::ResidentGhost,
        .deadline_universe_tick = state.canonical.tick + 1U,
        .work_budget_units = 4,
        .cancel_after_work_units = UINT64_MAX,
        .cancellation_poll_work_units = 1,
        .logical_worker_count = workers,
        .job_id = 900,
        .job_submission_sequence = 1,
        .candidate_count = 1,
        .scalar_fallback = {hpc::ExecutorId::ScalarCpu, 1},
    };
    result.candidates[0] = result.scalar_fallback;
    return result;
  }
};

RuntimeRequest admitted_request(const Fixture &fixture,
                                const sim::checkpoint::CanonicalBaseState &state,
                                D4RuntimeIdentity identity,
                                std::uint32_t workers = 1) noexcept {
  auto request = fixture.request(workers);
  request.identity = identity;
  request.deadline_universe_tick = state.canonical.tick + 1U;
  const auto descriptor = describe_d4_identity(state, fixture.catalog, identity);
  const auto slot = identity == D4RuntimeIdentity::PlayerChampion
                        ? state.d4.player.slot
                        : state.d4.ghost.slot;
  if (descriptor.resident && slot < state.issuer_sequences.size()) {
    request.actor_admission = {
        .canonical_hash = state.canonical_hash,
        .actor = descriptor.resident_actor,
        .issuer_id = slot,
        .actor_id = slot,
        .next_issuer_sequence = state.issuer_sequences[slot] + 1U,
        .admitted = descriptor.content_admitted,
    };
  }
  return request;
}

sim::Command player_command(std::uint64_t tick, std::uint64_t sequence,
                            sim::ActionKind kind) noexcept {
  return {.session_id = 77,
          .target_tick = tick,
          .issuer_id = 0,
          .issuer_sequence = sequence,
          .kind = kind,
          .actor_id = 0,
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = sim::kTickPipelineVersion};
}

bool same_command(const sim::Command &left, const sim::Command &right) noexcept {
  return left.envelope_version == right.envelope_version &&
         left.session_id == right.session_id &&
         left.target_tick == right.target_tick &&
         left.issuer_id == right.issuer_id &&
         left.issuer_sequence == right.issuer_sequence &&
         left.kind == right.kind && left.actor_id == right.actor_id &&
         left.ruleset_generation == right.ruleset_generation &&
         left.content_compatibility_generation ==
             right.content_compatibility_generation &&
         left.tick_pipeline_version == right.tick_pipeline_version &&
         left.payload_size == right.payload_size && left.payload == right.payload;
}

bool complete_return_vow(Fixture &fixture) {
  auto command = player_command(1, 1, sim::ActionKind::MovePositiveAxis0);
  if (!fixture.simulation.advance_one_tick(std::span(&command, 1)).committed)
    return false;
  command = player_command(2, 2, sim::ActionKind::MovePositiveAxis0);
  if (!sim::integration::write_transition_payload(
          fixture.simulation.preview_d4_transition(), command) ||
      !fixture.simulation.advance_one_tick(std::span(&command, 1)).committed ||
      !fixture.simulation.advance_one_tick({}).committed)
    return false;
  command = player_command(4, 3, sim::ActionKind::MovePositiveAxis0);
  if (!sim::integration::write_transition_payload(
          fixture.simulation.preview_d4_transition(), command) ||
      !fixture.simulation.advance_one_tick(std::span(&command, 1)).committed ||
      !fixture.simulation.advance_one_tick({}).committed)
    return false;
  command = player_command(6, 4, sim::ActionKind::MoveNegativeAxis0);
  return fixture.simulation.advance_one_tick(std::span(&command, 1)).committed;
}

void test_real_copy_candidate_and_identity_bound_submission() {
  Fixture fixture;
  const auto before = allocations;
  const auto missing_authority =
      decide_d4_command_candidate(fixture.state, fixture.catalog,
                                  fixture.request());
  expect(allocations == before,
         "canonical observation, policy, admission and receipt use no heap");
  expect(missing_authority.status ==
                 RuntimeStatus::CanonicalActorAdmissionRequired &&
             missing_authority.identity.content_admitted &&
             missing_authority.identity.resident &&
             missing_authority.identity.content_id == "ghost.counterfold" &&
             missing_authority.identity.resident_actor ==
                 policy::StableActorId{1, 2},
         "resident actor 2 is copied and content-bound, then awaits authority");
  expect(missing_authority.heads.universe_tick == fixture.state.canonical.tick &&
             missing_authority.heads.topology_head ==
                 fixture.state.environment.seam_topology_head &&
             missing_authority.heads.actor_head ==
                 fixture.state.d4.encounter.roster_head &&
             missing_authority.heads.objective_head ==
                 fixture.state.d4.encounter.objective_head &&
             missing_authority.source_canonical_hash ==
                 fixture.state.canonical_hash &&
             missing_authority.source_state_digest == fixture.state.state_digest,
         "observation and admission heads are exact copied canonical fields");
  expect(missing_authority.worker_parity_verified &&
             missing_authority.candidate_ready &&
             !missing_authority.simulation_submission_ready &&
             missing_authority.candidate.session_id ==
                 fixture.state.configuration.session_id &&
             missing_authority.candidate.target_tick ==
                 fixture.state.canonical.tick + 1U &&
             missing_authority.candidate.issuer_id ==
                 fixture.state.d4.ghost.slot &&
             missing_authority.candidate.actor_id ==
                 fixture.state.d4.ghost.slot &&
             missing_authority.candidate.issuer_sequence == 1 &&
             missing_authority.decision.intent.kind ==
                 policy::IntentKind::TelegraphAnchorStrike &&
             missing_authority.decision.intent.target_kind ==
                 policy::IntentTarget::Objective &&
             missing_authority.decision.intent.target_id ==
                 fixture.state.d4.encounter.objective_id &&
             missing_authority.decision.intent.target_generation == 0 &&
             missing_authority.candidate.kind ==
                 sim::ActionKind::TelegraphBossStrike &&
             sim::detail::read_u64_le(missing_authority.candidate.payload, 0) ==
                 fixture.state.d4.encounter.objective_id &&
             sim::detail::read_u64_le(missing_authority.candidate.payload, 8) ==
                 fixture.state.d4.encounter.objective_head,
         "closed Counterfold telegraph binds the observed canonical objective payload");
  expect(missing_authority.scheduler_plan.status ==
                 policy::PolicyJobStatus::Ready &&
             missing_authority.scheduler_plan.descriptor.workload ==
                 hpc::WorkloadKind::AiInference &&
             missing_authority.scheduler_plan.descriptor.output_admission ==
                 hpc::OutputAdmission::DerivedConsumer &&
             missing_authority.scheduler_plan.descriptor.scalar_fallback ==
                 hpc::ExecutorRef{hpc::ExecutorId::ScalarCpu, 1},
         "candidate publishes a bounded CPU-fallback scheduler descriptor");
  expect(missing_authority.operations.canonical_actor_slots_examined == 2 &&
             missing_authority.operations.observation_records == 3 &&
             missing_authority.operations.policy_records_examined == 12 &&
             missing_authority.operations.command_replay_records_examined == 4,
         "operation receipt is a fixed linear multiple of actors, objectives and one intent");

  auto admitted_request = fixture.request();
  admitted_request.actor_admission = {
      .canonical_hash = fixture.state.canonical_hash,
      .actor = missing_authority.identity.resident_actor,
      .issuer_id = fixture.state.d4.ghost.slot,
      .actor_id = fixture.state.d4.ghost.slot,
      .next_issuer_sequence = missing_authority.next_issuer_sequence,
      .admitted = true,
  };
  const auto admitted = decide_d4_command_candidate(
      fixture.state, fixture.catalog, admitted_request);
  expect(admitted.status == RuntimeStatus::Ready && admitted.candidate_ready &&
             admitted.simulation_submission_ready &&
             admitted.decision.intent.kind ==
                 policy::IntentKind::TelegraphAnchorStrike &&
             admitted.candidate.kind == sim::ActionKind::TelegraphBossStrike &&
             admitted.candidate.issuer_id == 1 &&
             admitted.candidate.actor_id == 1 &&
             admitted.candidate.issuer_sequence == 1,
         "exact resident authority releases the objective-bound ghost telegraph");
}

void test_worker_parity_and_replay_encoding() {
  Fixture fixture;
  const auto one = decide_d4_command_candidate(fixture.state, fixture.catalog,
                                                fixture.request(1));
  const auto two = decide_d4_command_candidate(fixture.state, fixture.catalog,
                                                fixture.request(2));
  const auto four = decide_d4_command_candidate(fixture.state, fixture.catalog,
                                                 fixture.request(4));
  expect(one.status == RuntimeStatus::CanonicalActorAdmissionRequired &&
             two.status == one.status && four.status == one.status &&
             one.decision.intent == two.decision.intent &&
             one.decision.intent == four.decision.intent &&
             one.decision.observation_digest == two.decision.observation_digest &&
             one.decision.observation_digest == four.decision.observation_digest &&
             one.candidate.session_id == two.candidate.session_id &&
             one.candidate.target_tick == four.candidate.target_tick &&
             one.candidate.issuer_sequence == two.candidate.issuer_sequence &&
             one.candidate.issuer_sequence == four.candidate.issuer_sequence &&
             one.command_admission_receipt_digest != 0 &&
             two.command_admission_receipt_digest != 0 &&
             four.command_admission_receipt_digest != 0,
         "logical worker receipts preserve the exact policy and command candidate");

  std::array<std::byte, kMaximumRuntimeReceiptBytes> first{};
  std::array<std::byte, kMaximumRuntimeReceiptBytes> second{};
  const auto first_encoding = encode_runtime_receipt_le(one, first);
  const auto second_encoding = encode_runtime_receipt_le(one, second);
  expect(first_encoding.status == EncodingStatus::Ready &&
             first_encoding.bytes_written == second_encoding.bytes_written &&
             first_encoding.digest == second_encoding.digest && first == second &&
             first[0] == std::byte{0x4c} && first[1] == std::byte{0x57} &&
             first[2] == std::byte{0x52} && first[3] == std::byte{0x54},
         "runtime replay receipt is stable packed little-endian data");
  std::array<std::byte, 1> short_output{std::byte{0x7a}};
  expect(encode_runtime_receipt_le(one, short_output).status ==
                 EncodingStatus::BufferTooSmall &&
             short_output[0] == std::byte{0x7a},
         "short receipt buffer remains unchanged");
}

void test_return_vow_counterfold_completion_journey() {
  Fixture fixture;
  expect(complete_return_vow(fixture),
         "real D4 journey settles the forward seam and its exact Return Vow before encounter completion");
  sim::checkpoint::CanonicalBaseState state{};
  expect(fixture.simulation.export_base_state(state) &&
             state.d4.return_vow.forward_settled &&
             state.d4.return_vow.return_settled,
         "counterfold journey starts only from settled canonical Return Vow evidence");

  const auto telegraph = decide_d4_command_candidate(
      state, fixture.catalog,
      admitted_request(fixture, state, D4RuntimeIdentity::ResidentGhost));
  expect(telegraph.status == RuntimeStatus::Ready &&
             telegraph.simulation_submission_ready && telegraph.candidate_ready &&
             telegraph.candidate.kind == sim::ActionKind::TelegraphBossStrike &&
             sim::detail::read_u64_le(telegraph.candidate.payload, 0) ==
                 state.d4.encounter.objective_id &&
             sim::detail::read_u64_le(telegraph.candidate.payload, 8) ==
                 state.d4.encounter.objective_head,
         "resident Echo emits only an objective-bound telegraph from the settled route state");

  auto stale = telegraph.candidate;
  sim::encode_action_payload(
      stale, sim::ObjectivePayload{.objective_id = state.d4.encounter.objective_id,
                                    .objective_head = state.d4.encounter.objective_head + 1U});
  const auto stale_hash = fixture.simulation.canonical_hash();
  const auto stale_receipt = fixture.simulation.advance_one_tick(std::span(&stale, 1));
  expect(!stale_receipt.committed &&
             stale_receipt.d4_rejection == sim::integration::D4Rejection::StaleObjective &&
             fixture.simulation.canonical_hash() == stale_hash,
         "stale objective evidence rejects atomically without canonical hash drift");

  expect(fixture.simulation.advance_one_tick(std::span(&telegraph.candidate, 1)).committed &&
             fixture.simulation.export_base_state(state),
         "the canonical telegraph commits after the stale negative control");
  const auto unguarded = decide_d4_command_candidate(
      state, fixture.catalog,
      admitted_request(fixture, state, D4RuntimeIdentity::ResidentGhost));
  expect(unguarded.status == RuntimeStatus::Ready && unguarded.candidate_ready &&
             unguarded.candidate.kind == sim::ActionKind::Wait &&
             state.d4.completion.event_count == 0,
         "an unguarded visible telegraph cannot be reinterpreted as a resident commit");

  const auto guard = decide_d4_command_candidate(
      state, fixture.catalog,
      admitted_request(fixture, state, D4RuntimeIdentity::PlayerChampion));
  expect(guard.status == RuntimeStatus::Ready && guard.candidate_ready &&
             guard.simulation_submission_ready &&
             guard.decision.intent.kind == policy::IntentKind::GuardObservedObjective &&
             guard.candidate.kind == sim::ActionKind::GuardObjective &&
             sim::detail::read_u64_le(guard.candidate.payload, 0) ==
                 state.d4.encounter.objective_id,
         "the player receives a visible objective-bound counter opportunity through the same admission boundary");
  expect(fixture.simulation.advance_one_tick(std::span(&guard.candidate, 1)).committed &&
             fixture.simulation.export_base_state(state),
         "the admitted player guard advances the canonical objective head");

  auto cancelled_request =
      admitted_request(fixture, state, D4RuntimeIdentity::ResidentGhost);
  cancelled_request.cancel_after_work_units = 0;
  const auto before_cancel_hash = fixture.simulation.canonical_hash();
  const auto cancelled = decide_d4_command_candidate(state, fixture.catalog,
                                                      cancelled_request);
  expect(cancelled.status == RuntimeStatus::PolicyRejected &&
             cancelled.decision.status == policy::DecisionStatus::Cancelled &&
             !cancelled.candidate_ready &&
             fixture.simulation.canonical_hash() == before_cancel_hash,
         "cancelled bridge work publishes no command and cannot drift canonical state");

  const auto commit_one = decide_d4_command_candidate(
      state, fixture.catalog,
      admitted_request(fixture, state, D4RuntimeIdentity::ResidentGhost, 1));
  const auto commit_two = decide_d4_command_candidate(
      state, fixture.catalog,
      admitted_request(fixture, state, D4RuntimeIdentity::ResidentGhost, 2));
  const auto commit_four = decide_d4_command_candidate(
      state, fixture.catalog,
      admitted_request(fixture, state, D4RuntimeIdentity::ResidentGhost, 4));
  expect(commit_one.status == RuntimeStatus::Ready &&
             commit_one.candidate.kind == sim::ActionKind::CommitBossStrike &&
             sim::detail::read_u64_le(commit_one.candidate.payload, 0) ==
                 state.d4.encounter.objective_id &&
             sim::detail::read_u64_le(commit_one.candidate.payload, 8) ==
                 state.d4.encounter.objective_head &&
             same_command(commit_one.candidate, commit_two.candidate) &&
             same_command(commit_one.candidate, commit_four.candidate),
         "guarded Echo commit is objective-shaped and deterministic at logical workers 1/2/4");
  expect(fixture.simulation.advance_one_tick(std::span(&commit_one.candidate, 1)).committed &&
             fixture.simulation.export_base_state(state) &&
             state.d4.completion.event_count == 1U &&
             state.d4.completion.boss_strike_count == 1U,
         "guarded strike produces exactly one canonical completion event");
  sim::progression::D4CompletionAttestation first{};
  sim::progression::D4CompletionAttestation second{};
  expect(fixture.simulation.issue_d4_completion_attestation({}, first) ==
                 sim::progression::TrustedD4CompletionIssueStatus::Issued &&
             fixture.simulation.issue_d4_completion_attestation({}, second) ==
                 sim::progression::TrustedD4CompletionIssueStatus::Issued &&
             first == second,
         "the one-shot completion event issues an idempotent canonical attestation");
}

void test_content_roster_and_negative_controls() {
  Fixture fixture;
  const auto player = describe_d4_identity(
      fixture.state, fixture.catalog, D4RuntimeIdentity::PlayerChampion);
  const auto ghost = describe_d4_identity(
      fixture.state, fixture.catalog, D4RuntimeIdentity::ResidentGhost);
  const auto champion = describe_d4_identity(
      fixture.state, fixture.catalog, D4RuntimeIdentity::EnemyChampion);
  const auto boss = describe_d4_identity(
      fixture.state, fixture.catalog, D4RuntimeIdentity::AnchorBoss);
  expect(player.content_admitted && player.resident &&
             player.resident_actor == policy::StableActorId{1, 1} &&
             ghost.content_admitted && ghost.resident &&
             champion.content_admitted && !champion.resident &&
             champion.content_id == "champion.enemy.prism-herald" &&
             boss.content_admitted && !boss.resident &&
             boss.content_id == "boss.counterfold.judge",
         "bounded champion, ghost, enemy and boss identities resolve from content");

  auto request = fixture.request();
  request.identity = D4RuntimeIdentity::EnemyChampion;
  expect(decide_d4_command_candidate(fixture.state, fixture.catalog, request)
             .status == RuntimeStatus::NonResidentIdentity,
         "encounter-only enemy champion cannot impersonate a resident actor");
  request.identity = D4RuntimeIdentity::AnchorBoss;
  expect(decide_d4_command_candidate(fixture.state, fixture.catalog, request)
             .status == RuntimeStatus::NonResidentIdentity,
         "encounter-only boss cannot invent a stable resident actor");

  request = fixture.request();
  request.cancel_after_work_units = 0;
  const auto cancelled =
      decide_d4_command_candidate(fixture.state, fixture.catalog, request);
  expect(cancelled.status == RuntimeStatus::PolicyRejected &&
             cancelled.decision.status == policy::DecisionStatus::Cancelled &&
             !cancelled.candidate_ready,
         "deterministic cancellation publishes no command candidate");

  request = fixture.request();
  request.actor_admission = {
      .canonical_hash = fixture.state.canonical_hash + 1U,
      .actor = {1, 2},
      .issuer_id = 1,
      .actor_id = 1,
      .next_issuer_sequence = 1,
      .admitted = true,
  };
  const auto stale_authority =
      decide_d4_command_candidate(fixture.state, fixture.catalog, request);
  expect(stale_authority.status ==
                 RuntimeStatus::InvalidCanonicalActorAdmission &&
             stale_authority.candidate_ready &&
             !stale_authority.simulation_submission_ready,
         "stale actor authority cannot release a candidate");

  auto tampered = fixture.state;
  ++tampered.d4.encounter.roster_head;
  expect(decide_d4_command_candidate(tampered, fixture.catalog,
                                     fixture.request())
             .status == RuntimeStatus::InvalidCanonicalCopy,
         "self-digest mismatch rejects a tampered canonical copy");

  expect(fixture.simulation.advance_one_tick({}).committed &&
             fixture.simulation.advance_one_tick({}).committed,
         "deadline fixture advances through normal empty canonical ticks");
  sim::checkpoint::CanonicalBaseState later{};
  expect(fixture.simulation.export_base_state(later),
         "later canonical copy exports for deadline check");
  request = fixture.request();
  request.deadline_universe_tick = 1;
  const auto expired =
      decide_d4_command_candidate(later, fixture.catalog, request);
  expect(expired.status == RuntimeStatus::PolicyRejected &&
             expired.decision.status == policy::DecisionStatus::DeadlineExpired &&
             !expired.candidate_ready,
         "expired canonical deadline publishes no command candidate");
}

void test_deterministic_wait_fallback() {
  Fixture fixture;
  const auto before = allocations;
  const auto fallback = make_d4_wait_fallback(fixture.state, fixture.catalog);
  expect(allocations == before && fallback.status == WaitFallbackStatus::Ready &&
             fallback.simulation_submission_ready &&
             fallback.source_canonical_hash == fixture.state.canonical_hash &&
             fallback.actor == policy::StableActorId{1, 2} &&
             fallback.command.kind == sim::ActionKind::Wait &&
             fallback.command.issuer_id == 1 &&
             fallback.command.actor_id == 1 &&
             fallback.command.issuer_sequence == 1,
         "deterministic fallback derives only the next canonical ghost Wait without heap");
  auto stale = fixture.state;
  ++stale.d4.encounter.roster_head;
  expect(make_d4_wait_fallback(stale, fixture.catalog).status ==
                 WaitFallbackStatus::InvalidCanonicalCopy,
         "fallback rejects a stale/tampered canonical copy");
}

} // namespace

int main() {
  test_real_copy_candidate_and_identity_bound_submission();
  test_worker_parity_and_replay_encoding();
  test_return_vow_counterfold_completion_journey();
  test_content_roster_and_negative_controls();
  test_deterministic_wait_fallback();
  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return 1;
  }
  std::cout << "D4 AI runtime bridge tests passed\n";
  return 0;
}
