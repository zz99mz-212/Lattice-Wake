#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
#include <type_traits>

#include "ai/policy/policy.hpp"

namespace {

std::size_t allocations = 0;

} // namespace

void *operator new(std::size_t size) {
  ++allocations;
  if (void *value = std::malloc(size)) {
    return value;
  }
  throw std::bad_alloc();
}

void operator delete(void *value) noexcept { std::free(value); }
void operator delete(void *value, std::size_t) noexcept { std::free(value); }

namespace {

using namespace latticewake::ai::policy;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

constexpr ObservationProof proof() noexcept {
  return {.instrument_id = 91,
          .source_tick = 0,
          .delivery_tick = 0,
          .frame_id = 92,
          .source_state_digest = 93,
          .horizon_units = 100,
          .precision_units = 1,
          .uncertainty_units = 0,
          .age_ticks = 0,
          .access = ObservationAccess::AdmittedLocal,
          .occlusion = OcclusionResult::Clear};
}

struct Fixture final {
  std::array<ObservedEdge, 2> edges{{
      {.edge_id = 10,
       .source_node_id = 100,
       .destination_node_id = 101,
       .traversal_cost_units = 20,
       .hazard_units = 5,
       .evidence_age_ticks = 20,
       .active_axis_mask = 0x9,
       .flags = EdgeTraversable | EdgeTrailEvidence | EdgeObjectiveRoute,
       .proof = proof()},
      {.edge_id = 20,
       .source_node_id = 100,
       .destination_node_id = 102,
       .traversal_cost_units = 10,
       .hazard_units = 0,
       .evidence_age_ticks = 0,
       .active_axis_mask = 0x9,
       .flags = EdgeTraversable | EdgeSeam | EdgeDefensible | EdgeReturnRoute,
       .proof = proof()},
  }};
  std::array<ObservedActor, 2> actors{{
      {.actor = {1, 1},
       .role = ActorRole::AlliedChampion,
       .relation = Relation::Self,
       .node_id = 100,
       .vitality_milliunits = 200,
       .maximum_vitality_milliunits = 1000,
       .stability_milliunits = 500,
       .threat_units = 10,
       .flags = ActorBleeding,
       .proof = proof()},
      {.actor = {1, 2},
       .role = ActorRole::EnemyChampion,
       .relation = Relation::Hostile,
       .node_id = 102,
       .vitality_milliunits = 900,
       .maximum_vitality_milliunits = 1000,
       .stability_milliunits = 600,
       .threat_units = 500,
       .flags = ActorTelegraphVisible,
       .proof = proof()},
  }};
  std::array<ObservedWeather, 1> weather{{
      {.event_id = 40,
       .kind = WeatherKind::EchoDust,
       .region_id = 4,
       .remaining_ticks = 300,
       .intensity_units = 25,
       .proof = proof()},
  }};
  std::array<ObservedObjective, 1> objectives{{
      {.objective_id = 30,
       .state = ObjectiveState::Active,
       .node_id = 102,
       .priority_units = 700,
       .proof = proof()},
  }};
  std::array<LegalIntent, 10> legal{{
      {.intent_id = 1,
       .issuer = {1, 1},
       .kind = IntentKind::Wait,
       .target_kind = IntentTarget::None},
      {.intent_id = 2,
       .issuer = {1, 1},
       .kind = IntentKind::TraverseObservedEdge,
       .target_kind = IntentTarget::Edge,
       .target_id = 10},
      {.intent_id = 3,
       .issuer = {1, 1},
       .kind = IntentKind::InvokeRoutePulse,
       .target_kind = IntentTarget::None},
      {.intent_id = 4,
       .issuer = {1, 1},
       .kind = IntentKind::ApplyCausalBandage,
       .target_kind = IntentTarget::Actor,
       .target_id = 1,
       .target_generation = 1},
      {.intent_id = 5,
       .issuer = {1, 1},
       .kind = IntentKind::StrikeObservedActor,
       .target_kind = IntentTarget::Actor,
       .target_id = 2,
       .target_generation = 1},
      {.intent_id = 6,
       .issuer = {1, 1},
       .kind = IntentKind::TrackObservedTrail,
       .target_kind = IntentTarget::Edge,
       .target_id = 10},
      {.intent_id = 7,
       .issuer = {1, 1},
       .kind = IntentKind::DenyObservedSeam,
       .target_kind = IntentTarget::Edge,
       .target_id = 20},
      {.intent_id = 8,
       .issuer = {1, 1},
       .kind = IntentKind::GuardObservedObjective,
       .target_kind = IntentTarget::Objective,
       .target_id = 30},
      {.intent_id = 9,
       .issuer = {1, 1},
       .kind = IntentKind::TelegraphAnchorStrike,
       .target_kind = IntentTarget::Objective,
       .target_id = 30},
      {.intent_id = 10,
       .issuer = {1, 1},
       .kind = IntentKind::RetreatObservedEdge,
       .target_kind = IntentTarget::Edge,
       .target_id = 20},
  }};

  [[nodiscard]] PolicyRequest
  request(PolicyIdentity policy = PolicyIdentity::PathfinderRouteWarden,
          std::uint32_t workers = 1) noexcept {
    actors[0].role = describe_policy(policy).required_role;
    const ObservationHeads heads{.universe_tick = 0,
                                 .topology_head = 11,
                                 .actor_head = 12,
                                 .weather_head = 13,
                                 .objective_head = 14,
                                 .ruleset_head = 15};
    return {.observation = {.heads = heads,
                            .observer = {1, 1},
                            .policy = policy,
                            .canonical_seed = UINT64_C(0xabcdef0123456789),
                            .edges = edges,
                            .actors = actors,
                            .weather = weather,
                            .objectives = objectives},
            .expected_heads = heads,
            .legal_intents = legal,
            .deadline_universe_tick = 1,
            .work_budget_units = 100,
            .cancel_after_work_units = UINT64_MAX,
            .cancellation_poll_work_units = 1,
            .logical_worker_count = workers};
  }
};

void test_lore_identity_and_distinct_tactics() {
  Fixture fixture;
  const auto pathfinder =
      decide_scalar(fixture.request(PolicyIdentity::PathfinderRouteWarden));
  const auto trailseeker =
      decide_scalar(fixture.request(PolicyIdentity::TrailseekerEchoHunter));
  const auto vesper =
      decide_scalar(fixture.request(PolicyIdentity::VesperAnchorRival));
  const auto colossus = decide_scalar(
      fixture.request(PolicyIdentity::AnchorColossusGardenSentinel));
  expect(pathfinder.status == DecisionStatus::Ready &&
             pathfinder.intent.kind == IntentKind::ApplyCausalBandage,
         "Pathfinder prioritizes the disclosed bleeding rescue");
  expect(trailseeker.status == DecisionStatus::Ready &&
             trailseeker.intent.kind == IntentKind::TrackObservedTrail,
         "Trailseeker follows emitted trail evidence rather than hidden state");
  expect(vesper.status == DecisionStatus::Ready &&
             vesper.intent.kind == IntentKind::RetreatObservedEdge,
         "low-vitality Vesper retreats through a defensible anchor route");
  expect(colossus.status == DecisionStatus::Ready &&
             colossus.intent.kind == IntentKind::TelegraphAnchorStrike,
         "Anchor Colossus phase zero emits its disclosed strike tell");

  const auto descriptor =
      describe_policy(PolicyIdentity::TrailseekerEchoHunter);
  expect(descriptor.content_id == "ghost.trailseeker" &&
             !descriptor.tactical_identity.empty(),
         "policy identity is lore-facing and pinned to current D4 content");
}

void test_fallback_and_worker_determinism() {
  Fixture fixture;
  std::array<LegalIntent, 1> only_wait{{fixture.legal[0]}};
  auto fallback_request =
      fixture.request(PolicyIdentity::TrailseekerEchoHunter);
  fallback_request.legal_intents = only_wait;
  fallback_request.work_budget_units = 10;
  const auto fallback = decide_scalar(fallback_request);
  expect(fallback.status == DecisionStatus::Ready &&
             fallback.intent.kind == IntentKind::Wait,
         "policy deterministically falls back to the only legal candidate");

  std::array<LegalIntent, 2> counterfold_window{{fixture.legal[0],
                                                   fixture.legal[8]}};
  auto counterfold_request =
      fixture.request(PolicyIdentity::TrailseekerEchoHunter);
  counterfold_request.legal_intents = counterfold_window;
  counterfold_request.work_budget_units = 10;
  const auto telegraph = decide_scalar(counterfold_request);
  expect(telegraph.status == DecisionStatus::Ready &&
             telegraph.intent.kind == IntentKind::TelegraphAnchorStrike &&
             telegraph.intent.target_id == 30 &&
             telegraph.intent.target_generation == 0,
         "Counterfold's disclosed strike window binds the observed objective and its pinned head");

  const auto one =
      decide_scalar(fixture.request(PolicyIdentity::PathfinderRouteWarden, 1));
  const auto two =
      decide_scalar(fixture.request(PolicyIdentity::PathfinderRouteWarden, 2));
  const auto four =
      decide_scalar(fixture.request(PolicyIdentity::PathfinderRouteWarden, 4));
  expect(one.intent == two.intent && one.intent == four.intent &&
             one.observation_digest == two.observation_digest &&
             one.observation_digest == four.observation_digest &&
             one.legal_catalog_digest == two.legal_catalog_digest &&
             one.legal_catalog_digest == four.legal_catalog_digest &&
             one.decision_seed == two.decision_seed &&
             one.decision_seed == four.decision_seed,
         "logical 1/2/4 worker receipts cannot perturb a scalar decision");
  auto invalid_workers = fixture.request();
  invalid_workers.logical_worker_count = 3;
  expect(decide_scalar(invalid_workers).status ==
             DecisionStatus::InvalidWorkerCount,
         "non-contract worker counts fail closed");
}

void test_hidden_illegal_unknown_and_stale_negatives() {
  Fixture fixture;
  auto request = fixture.request();
  fixture.edges[0].proof.access = ObservationAccess::HiddenCanonical;
  expect(decide_scalar(request).status == DecisionStatus::HiddenObservation,
         "hidden canonical edge is rejected");
  fixture.edges[0].proof.access = ObservationAccess::AdmittedLocal;

  request = fixture.request();
  fixture.edges[0].proof.source_tick = 1;
  expect(decide_scalar(request).status == DecisionStatus::FutureObservation,
         "future source evidence cannot leak into the policy");
  fixture.edges[0].proof.source_tick = 0;

  request = fixture.request();
  fixture.edges[0].proof.age_ticks = 1;
  expect(decide_scalar(request).status == DecisionStatus::InvalidObservation,
         "declared measurement age must match its canonical source tick");
  fixture.edges[0].proof.age_ticks = 0;

  request = fixture.request();
  fixture.legal.back().target_id = 999;
  const auto illegal_late = decide_scalar(request);
  expect(illegal_late.status == DecisionStatus::IllegalTarget,
         "intent targeting an unobserved edge is rejected");
  expect(illegal_late.intent == LegalIntent{} &&
             illegal_late.intent_digest == 0 &&
             !illegal_late.legal_catalog_member,
         "a late invalid catalog entry cannot publish a partial winner");
  fixture.legal.back().target_id = 20;

  request = fixture.request();
  fixture.legal[1].kind = static_cast<IntentKind>(250);
  expect(decide_scalar(request).status == DecisionStatus::InvalidLegalIntent,
         "unknown intent vocabulary is rejected");
  fixture.legal[1].kind = IntentKind::TraverseObservedEdge;

  fixture.legal[8].target_kind = IntentTarget::Actor;
  fixture.legal[8].target_id = 2;
  fixture.legal[8].target_generation = 1;
  request = fixture.request();
  expect(decide_scalar(request).status == DecisionStatus::InvalidLegalIntent,
         "telegraph actor targets fail closed after objective-bound semantics");
  fixture.legal[8].target_kind = IntentTarget::Objective;
  fixture.legal[8].target_id = 30;
  fixture.legal[8].target_generation = 0;

  request = fixture.request();
  request.observation.policy = static_cast<PolicyIdentity>(200);
  expect(decide_scalar(request).status == DecisionStatus::UnknownPolicy,
         "unknown policy identity is rejected");

  request = fixture.request();
  request.observation.observer = {9, 9};
  fixture.actors[0].relation = Relation::Allied;
  for (auto &intent : fixture.legal) {
    intent.issuer = {9, 9};
  }
  expect(decide_scalar(request).status == DecisionStatus::ObserverMissing,
         "unknown observing actor is rejected");
  for (auto &intent : fixture.legal) {
    intent.issuer = {1, 1};
  }
  fixture.actors[0].relation = Relation::Self;

  request = fixture.request();
  ++request.expected_heads.actor_head;
  expect(decide_scalar(request).status == DecisionStatus::StaleHead,
         "stale canonical actor head is rejected before policy work");

  request = fixture.request();
  request.observation.heads.universe_tick = 2;
  request.expected_heads.universe_tick = 2;
  request.deadline_universe_tick = 1;
  expect(decide_scalar(request).status == DecisionStatus::DeadlineExpired,
         "expired universe-time decision is rejected");
}

void test_budgets_cancellation_linear_work_and_no_mutation() {
  Fixture fixture;
  const auto edges_before = fixture.edges;
  const auto actors_before = fixture.actors;
  const auto weather_before = fixture.weather;
  const auto objectives_before = fixture.objectives;
  const auto legal_before = fixture.legal;

  auto request = fixture.request();
  request.work_budget_units = 1;
  expect(decide_scalar(request).status == DecisionStatus::BudgetExceeded,
         "insufficient declared work budget fails before scanning");

  request = fixture.request();
  request.cancel_after_work_units = 3;
  request.cancellation_poll_work_units = 1;
  const auto cancelled = decide_scalar(request);
  expect(cancelled.status == DecisionStatus::Cancelled &&
             cancelled.operations.records_examined() == 3 &&
             !cancelled.legal_catalog_member,
         "cancellation latches at an exact deterministic record boundary");

  request = fixture.request();
  request.cancel_after_work_units =
      fixture.edges.size() + fixture.actors.size() + fixture.weather.size() +
      fixture.objectives.size() + 2;
  const auto cancelled_during_catalog = decide_scalar(request);
  expect(cancelled_during_catalog.status == DecisionStatus::Cancelled &&
             cancelled_during_catalog.intent == LegalIntent{} &&
             cancelled_during_catalog.intent_digest == 0 &&
             !cancelled_during_catalog.legal_catalog_member,
         "cancellation during catalog scoring publishes no partial intent");

  request = fixture.request();
  const auto allocation_baseline = allocations;
  const auto ready = decide_scalar(request);
  expect(allocations == allocation_baseline,
         "scalar hot path performs no heap allocation");
  expect(ready.status == DecisionStatus::Ready &&
             ready.maximum_operation_count ==
                 fixture.edges.size() + fixture.actors.size() +
                     fixture.weather.size() + fixture.objectives.size() +
                     fixture.legal.size() &&
             ready.operations.records_examined() ==
                 ready.maximum_operation_count,
         "observed work is exactly O(edges+actors+weather+objectives+legal "
         "intents)");
  expect(fixture.edges == edges_before && fixture.actors == actors_before &&
             fixture.weather == weather_before &&
             fixture.objectives == objectives_before &&
             fixture.legal == legal_before,
         "read-only policy cannot directly mutate observation or canonical "
         "inputs");
}

void test_canonical_little_endian_encodings_and_presentation_irrelevance() {
  Fixture fixture;
  const auto decision = decide_scalar(fixture.request());
  std::array<std::byte, kMaximumCanonicalObservationBytes> observation_bytes{};
  const auto observation_encoding =
      encode_observation_le(fixture.request().observation, observation_bytes);
  expect(observation_encoding.status == EncodingStatus::Ready &&
             observation_encoding.digest == decision.observation_digest,
         "decision receipt pins the exact canonical observation encoding");
  expect(observation_bytes[0] == std::byte{0x4c} &&
             observation_bytes[1] == std::byte{0x57} &&
             observation_bytes[2] == std::byte{0x41} &&
             observation_bytes[3] == std::byte{0x4f} &&
             observation_bytes[4] == std::byte{0x01} &&
             observation_bytes[5] == std::byte{0x00},
         "canonical observation magic/version are packed little-endian");

  std::array<std::byte, kMaximumCanonicalIntentBytes> intent_bytes{};
  const auto intent_encoding = encode_intent_le(decision.intent, intent_bytes);
  expect(intent_encoding.status == EncodingStatus::Ready &&
             intent_encoding.digest == decision.intent_digest &&
             intent_bytes[0] == std::byte{0x4c} &&
             intent_bytes[3] == std::byte{0x49},
         "selected intent has a matching packed little-endian digest");

  std::array<std::byte, kMaximumCanonicalReceiptBytes> receipt_one{};
  std::array<std::byte, kMaximumCanonicalReceiptBytes> receipt_two{};
  const auto encoded_one = encode_decision_receipt_le(decision, receipt_one);
  const auto encoded_two = encode_decision_receipt_le(decision, receipt_two);
  expect(encoded_one.status == EncodingStatus::Ready &&
             encoded_one.bytes_written == encoded_two.bytes_written &&
             encoded_one.digest == encoded_two.digest &&
             receipt_one == receipt_two,
         "decision receipt encoding is exact and repeatable");

  std::array<std::byte, 2> too_small{std::byte{0xaa}, std::byte{0xbb}};
  const auto rejected =
      encode_observation_le(fixture.request().observation, too_small);
  expect(rejected.status == EncodingStatus::BufferTooSmall &&
             too_small[0] == std::byte{0xaa} && too_small[1] == std::byte{0xbb},
         "failed encoding is atomic and leaves caller bytes untouched");

  // Accessibility and presentation settings deliberately have no field in
  // PolicyRequest. Changing a consumer-only value cannot alter the decision.
  std::uint64_t presentation_profile = 1;
  const auto first = decide_scalar(fixture.request());
  presentation_profile = 999;
  const auto second = decide_scalar(fixture.request());
  expect(presentation_profile == 999 && first.intent == second.intent &&
             first.observation_digest == second.observation_digest,
         "presentation/accessibility consumer state is outside AI authority");
}

void test_scheduler_plan_and_spirv_metadata_gate() {
  Fixture fixture;
  const auto decision = decide_scalar(fixture.request());
  auto policy_request = fixture.request();
  PolicyJobRequest job{
      .job_id = 71,
      .submission_sequence = 4,
      .input_digest = decision.observation_digest,
      .deadline_universe_tick = 1,
      .candidates = {{{latticewake::hpc::ExecutorId::ScalarCpu, 1},
                      {latticewake::hpc::ExecutorId::SpirvCompute, 2}}},
      .candidate_count = 2,
      .scalar_fallback = {latticewake::hpc::ExecutorId::ScalarCpu, 1}};
  const auto plan = make_policy_job_plan(policy_request, job);
  expect(plan.status == PolicyJobStatus::Ready &&
             plan.descriptor.workload ==
                 latticewake::hpc::WorkloadKind::AiInference &&
             plan.descriptor.output_admission ==
                 latticewake::hpc::OutputAdmission::DerivedConsumer &&
             plan.descriptor.scalar_fallback.id ==
                 latticewake::hpc::ExecutorId::ScalarCpu &&
             plan.descriptor.resources.get(
                 latticewake::hpc::ResourceKind::CpuSlots) == 1 &&
             plan.descriptor.resources.get(
                 latticewake::hpc::ResourceKind::NativeThreads) == 1 &&
             plan.descriptor.resources.get(
                 latticewake::hpc::ResourceKind::ScratchBytes) ==
                 kScalarScratchBytes &&
             plan.maximum_operation_count == decision.maximum_operation_count,
         "AI work has a bounded common-scheduler descriptor and CPU fallback");
  job.scalar_fallback = {latticewake::hpc::ExecutorId::SpirvCompute, 2};
  expect(make_policy_job_plan(policy_request, job).status ==
             PolicyJobStatus::MissingCpuFallback,
         "scheduler plan rejects an accelerator-only policy job");

  SpirvPolicyModuleMetadata metadata{
      .module_digest = 1,
      .interface_digest = 2,
      .device_capability_digest = 3,
      .driver_version_digest = 4,
      .scalar_reference_digest = decision.intent_digest,
      .parity_evidence_digest = 5,
      .measurement_digest = 6,
      .compile_warmup_ns = 10,
      .upload_ns = 10,
      .dispatch_ns = 10,
      .synchronization_ns = 10,
      .readback_ns = 10,
      .total_path_p95_ns = 50,
      .scalar_path_p95_ns = 100,
      .peak_device_bytes = 4096,
      .spirv_version = 0x00010600,
      .local_size_x = 32,
      .maximum_edges = 32,
      .maximum_actors = 4,
      .maximum_legal_intents = 16,
      .module_present = true,
      .portable_integer_kernel = true,
      .bounds_checked = true,
      .admitted_observations_only = true,
      .legal_intent_output_only = true,
      .deterministic_tie_break = true,
      .worker_count_parity_tested = true,
      .device_loss_cpu_fallback_tested = true,
  };
  expect(validate_spirv_policy_candidate(
             metadata, decision.intent_digest, fixture.edges.size(),
             fixture.actors.size(), fixture.legal.size(),
             {latticewake::hpc::ExecutorId::ScalarCpu, 1}) ==
             SpirvPolicyStatus::MetadataAdmissible,
         "complete parity/capability/measurement metadata is admissible only "
         "as metadata");
  metadata.parity_evidence_digest = 0;
  expect(validate_spirv_policy_candidate(
             metadata, decision.intent_digest, fixture.edges.size(),
             fixture.actors.size(), fixture.legal.size(),
             {latticewake::hpc::ExecutorId::ScalarCpu, 1}) ==
             SpirvPolicyStatus::MissingParity,
         "SPIR-V candidate without exact scalar parity fails closed");
  metadata.parity_evidence_digest = 5;
  metadata.total_path_p95_ns = 150;
  expect(validate_spirv_policy_candidate(
             metadata, decision.intent_digest, fixture.edges.size(),
             fixture.actors.size(), fixture.legal.size(),
             {latticewake::hpc::ExecutorId::ScalarCpu, 1}) ==
             SpirvPolicyStatus::NoMeasuredBenefit,
         "slower end-to-end SPIR-V metadata cannot displace CPU");
}

static_assert(std::is_trivially_copyable_v<ObservationPage>);
static_assert(std::is_trivially_copyable_v<PolicyRequest>);

} // namespace

int main() {
  test_lore_identity_and_distinct_tactics();
  test_fallback_and_worker_determinism();
  test_hidden_illegal_unknown_and_stale_negatives();
  test_budgets_cancellation_linear_work_and_no_mutation();
  test_canonical_little_endian_encodings_and_presentation_irrelevance();
  test_scheduler_plan_and_spirv_metadata_gate();
  if (failures != 0) {
    std::cerr << failures << " AI policy contract test(s) failed\n";
    return 1;
  }
  std::cout << "AI policy contract tests passed\n";
  return 0;
}
