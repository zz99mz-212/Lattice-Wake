#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <string_view>
#include <type_traits>

#include "ai/doctrines/d4_doctrine_pack.hpp"

namespace {

std::size_t allocations = 0U;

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

using namespace latticewake::ai::doctrines;
using namespace latticewake::ai::policy;
namespace binding = latticewake::content::binding;
namespace catalog = latticewake::content::catalog;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

constexpr ObservationProof proof() noexcept {
  return {.instrument_id = 41U,
          .source_tick = 0U,
          .delivery_tick = 0U,
          .frame_id = 42U,
          .source_state_digest = 43U,
          .horizon_units = 8U,
          .precision_units = 1U,
          .uncertainty_units = 0U,
          .age_ticks = 0U,
          .access = ObservationAccess::AdmittedLocal,
          .occlusion = OcclusionResult::Clear};
}

struct Fixture final {
  binding::BindingImage binding_image{};
  std::array<ObservedEdge, 2U> edges{{
      {.edge_id = 10U,
       .source_node_id = 100U,
       .destination_node_id = 101U,
       .traversal_cost_units = 20U,
       .hazard_units = 5U,
       .evidence_age_ticks = 2U,
       .active_axis_mask = 0x9U,
       .flags = EdgeTraversable | EdgeTrailEvidence | EdgeObjectiveRoute,
       .proof = proof()},
      {.edge_id = 20U,
       .source_node_id = 100U,
       .destination_node_id = 102U,
       .traversal_cost_units = 10U,
       .hazard_units = 0U,
       .evidence_age_ticks = 0U,
       .active_axis_mask = 0x9U,
       .flags = EdgeTraversable | EdgeSeam | EdgeDefensible | EdgeReturnRoute,
       .proof = proof()},
  }};
  std::array<ObservedActor, 2U> actors{{
      {.actor = {1U, 1U},
       .role = ActorRole::AlliedChampion,
       .relation = Relation::Self,
       .node_id = 100U,
       .vitality_milliunits = 700,
       .maximum_vitality_milliunits = 1000,
       .stability_milliunits = 500,
       .threat_units = 10U,
       .flags = ActorBleeding,
       .proof = proof()},
      {.actor = {1U, 2U},
       .role = ActorRole::EnemyChampion,
       .relation = Relation::Hostile,
       .node_id = 102U,
       .vitality_milliunits = 900,
       .maximum_vitality_milliunits = 1000,
       .stability_milliunits = 600,
       .threat_units = 500U,
       .flags = ActorTelegraphVisible,
       .proof = proof()},
  }};
  std::array<ObservedWeather, 1U> weather{{
      {.event_id = 30U,
       .kind = WeatherKind::EchoDust,
       .region_id = 4U,
       .remaining_ticks = 30U,
       .intensity_units = 5U,
       .proof = proof()},
  }};
  std::array<ObservedObjective, 1U> objectives{{
      {.objective_id = 40U,
       .state = ObjectiveState::Active,
       .node_id = 102U,
       .priority_units = 700U,
       .proof = proof()},
  }};
  std::array<LegalIntent, 10U> legal{{
      {.intent_id = 1U,
       .issuer = {1U, 1U},
       .kind = IntentKind::Wait,
       .target_kind = IntentTarget::None},
      {.intent_id = 2U,
       .issuer = {1U, 1U},
       .kind = IntentKind::TraverseObservedEdge,
       .target_kind = IntentTarget::Edge,
       .target_id = 20U},
      {.intent_id = 3U,
       .issuer = {1U, 1U},
       .kind = IntentKind::InvokeRoutePulse,
       .target_kind = IntentTarget::None},
      {.intent_id = 4U,
       .issuer = {1U, 1U},
       .kind = IntentKind::ApplyCausalBandage,
       .target_kind = IntentTarget::Actor,
       .target_id = 1U,
       .target_generation = 1U},
      {.intent_id = 5U,
       .issuer = {1U, 1U},
       .kind = IntentKind::StrikeObservedActor,
       .target_kind = IntentTarget::Actor,
       .target_id = 2U,
       .target_generation = 1U},
      {.intent_id = 6U,
       .issuer = {1U, 1U},
       .kind = IntentKind::TrackObservedTrail,
       .target_kind = IntentTarget::Edge,
       .target_id = 10U},
      {.intent_id = 7U,
       .issuer = {1U, 1U},
       .kind = IntentKind::DenyObservedSeam,
       .target_kind = IntentTarget::Edge,
       .target_id = 20U},
      {.intent_id = 8U,
       .issuer = {1U, 1U},
       .kind = IntentKind::GuardObservedObjective,
       .target_kind = IntentTarget::Objective,
       .target_id = 40U},
      {.intent_id = 9U,
       .issuer = {1U, 1U},
       .kind = IntentKind::TelegraphAnchorStrike,
       .target_kind = IntentTarget::Objective,
       .target_id = 40U},
      {.intent_id = 10U,
       .issuer = {1U, 1U},
       .kind = IntentKind::RetreatObservedEdge,
       .target_kind = IntentTarget::Edge,
       .target_id = 20U},
  }};

  Fixture() noexcept {
    binding_image.contract_version = binding::kBindingContractVersion;
    binding_image.dimension = binding::Dimension::D4;
    binding_image.runtime_admissible = true;
    binding_image.catalog_digest = UINT64_C(0x12345678);
    binding_image.content_generation = 3U;
    binding_image.canonical_bytes = 256U;
    binding_image.sealed_mechanics_spec_digest =
        binding::kD4SealedMechanicsSpecDigest;
    for (std::size_t index = 0U; index < binding_image.capabilities.size();
         ++index) {
      binding_image.capabilities[index].feature =
          static_cast<binding::Feature>(index);
      binding_image.capabilities[index].available = true;
      binding_image.capabilities[index].dormant_reason =
          binding::DormantReason::None;
    }
    binding_image.role_count = 5U;
    binding_image.roles[0] = {binding::SemanticRole::Player,
                              catalog::EntryCategory::Champion, 1U};
    binding_image.roles[1] = {binding::SemanticRole::EnemyChampion,
                              catalog::EntryCategory::Champion, 2U};
    binding_image.roles[2] = {binding::SemanticRole::Ghost,
                              catalog::EntryCategory::Ghost, 3U};
    binding_image.roles[3] = {binding::SemanticRole::Boss,
                              catalog::EntryCategory::Boss, 4U};
    binding_image.roles[4] = {binding::SemanticRole::Tell,
                              catalog::EntryCategory::Tell, 5U};
  }

  [[nodiscard]] DoctrineRequest request(DoctrineIdentity doctrine) noexcept {
    DoctrineRole role = DoctrineRole::AlliedChampion;
    PolicyIdentity carrier = PolicyIdentity::PathfinderRouteWarden;
    ActorRole actor_role = ActorRole::AlliedChampion;
    switch (doctrine) {
    case DoctrineIdentity::PathfinderRouteSinger:
      break;
    case DoctrineIdentity::OraCounterfoldAdversary:
    case DoctrineIdentity::VesperAnchorAdversary:
      role = DoctrineRole::EnemyChampion;
      carrier = PolicyIdentity::VesperAnchorRival;
      actor_role = ActorRole::EnemyChampion;
      break;
    case DoctrineIdentity::TrailseekerDebtEcho:
    case DoctrineIdentity::MirrorwakeFoldEcho:
    case DoctrineIdentity::QuietBellThresholdEcho:
      role = DoctrineRole::Echo;
      carrier = PolicyIdentity::TrailseekerEchoHunter;
      actor_role = ActorRole::TrailseekerGhost;
      break;
    case DoctrineIdentity::AnchorColossusSentinel:
      role = DoctrineRole::Boss;
      carrier = PolicyIdentity::AnchorColossusGardenSentinel;
      actor_role = ActorRole::AnchorBoss;
      break;
    }
    actors[0].role = actor_role;
    const ObservationHeads heads{.universe_tick = 0U,
                                 .topology_head = 11U,
                                 .actor_head = 12U,
                                 .weather_head = 13U,
                                 .objective_head = 14U,
                                 .ruleset_head = 15U};
    return {.binding = &binding_image,
            .doctrine = doctrine,
            .declared_role = role,
            .observation = {.heads = heads,
                            .observer = {1U, 1U},
                            .policy = carrier,
                            .canonical_seed = UINT64_C(0xabcdef0123456789),
                            .edges = edges,
                            .actors = actors,
                            .weather = weather,
                            .objectives = objectives},
            .expected_heads = heads,
            .legal_intents = legal,
            .deadline_universe_tick = 1U,
            .work_budget_units = kMaximumDoctrineWorkUnits,
            .cancel_after_work_units = UINT64_MAX,
            .cancellation_poll_work_units = 1U,
            .anchor_phase = AnchorPhase::AnchorTelegraph,
            .anchor_phase_elapsed_ticks = 0U};
  }
};

void test_distinct_doctrines_same_facts_ablation() {
  Fixture fixture;
  constexpr std::array<DoctrineIdentity, kDoctrineCount> identities{{
      DoctrineIdentity::PathfinderRouteSinger,
      DoctrineIdentity::OraCounterfoldAdversary,
      DoctrineIdentity::VesperAnchorAdversary,
      DoctrineIdentity::TrailseekerDebtEcho,
      DoctrineIdentity::MirrorwakeFoldEcho,
      DoctrineIdentity::QuietBellThresholdEcho,
      DoctrineIdentity::AnchorColossusSentinel,
  }};
  constexpr std::array<IntentKind, kDoctrineCount> expected{{
      IntentKind::InvokeRoutePulse,
      IntentKind::DenyObservedSeam,
      IntentKind::GuardObservedObjective,
      IntentKind::TrackObservedTrail,
      IntentKind::TraverseObservedEdge,
      IntentKind::StrikeObservedActor,
      IntentKind::TelegraphAnchorStrike,
  }};
  std::array<std::uint64_t, kDoctrineCount> digests{};
  for (std::size_t index = 0U; index < identities.size(); ++index) {
    const auto receipt =
        propose_d4_doctrine_intent(fixture.request(identities[index]));
    expect(receipt.status == DoctrineStatus::Ready &&
               receipt.intent.kind == expected[index] &&
               receipt.legal_catalog_member &&
               !receipt.deterministic_fallback_used,
           "same facts retain a mechanically distinct doctrine action");
    digests[index] = receipt.decision_digest;
  }
  for (std::size_t left = 0U; left < digests.size(); ++left) {
    for (std::size_t right = left + 1U; right < digests.size(); ++right) {
      expect(digests[left] != digests[right],
             "doctrine identity participates in the deterministic receipt");
    }
  }
}

void test_descriptors_counters_tells_and_fallbacks() {
  for (std::uint8_t raw = 1U; raw <= kDoctrineCount; ++raw) {
    const auto *descriptor =
        describe_doctrine(static_cast<DoctrineIdentity>(raw));
    expect(descriptor != nullptr && validate_doctrine_descriptor(*descriptor) ==
                                        DoctrineStatus::Ready,
           "every doctrine has finite cue, counter, and fallback metadata");
  }
  auto descriptor = *describe_doctrine(DoctrineIdentity::MirrorwakeFoldEcho);
  descriptor.tell.text = {};
  expect(validate_doctrine_descriptor(descriptor) ==
             DoctrineStatus::MissingTell,
         "a missing accessible tell channel rejects the doctrine");
  descriptor = *describe_doctrine(DoctrineIdentity::MirrorwakeFoldEcho);
  descriptor.counter_id = {};
  expect(validate_doctrine_descriptor(descriptor) ==
             DoctrineStatus::MissingCounter,
         "a missing counter rejects the doctrine");
  descriptor = *describe_doctrine(DoctrineIdentity::MirrorwakeFoldEcho);
  descriptor.recovery_id = {};
  expect(validate_doctrine_descriptor(descriptor) ==
             DoctrineStatus::MissingFallback,
         "a missing recovery/fallback rejects the doctrine");

  const auto graph = anchor_colossus_phase_graph();
  expect(validate_anchor_phase_graph(graph) == DoctrineStatus::Ready &&
             graph.front().phase == AnchorPhase::Investigation &&
             graph[2].phase == AnchorPhase::GuardWindow &&
             graph[2].proposed_intent == IntentKind::Wait &&
             graph[2].maximum_phase_ticks == 1U &&
             graph.back().next == AnchorPhase::Complete,
         "Anchor Colossus has a finite forward-only six-phase proposal graph");
  auto bad_graph = std::array<AnchorPhaseRule, 6U>{};
  for (std::size_t index = 0U; index < graph.size(); ++index) {
    bad_graph[index] = graph[index];
  }
  bad_graph[2].next = AnchorPhase::GuardWindow;
  expect(validate_anchor_phase_graph(bad_graph) ==
             DoctrineStatus::InvalidRequest,
         "a looping boss phase graph is rejected");
}

void test_role_binding_hidden_illegal_and_stale_negatives() {
  Fixture fixture;
  auto request = fixture.request(DoctrineIdentity::OraCounterfoldAdversary);
  request.declared_role = DoctrineRole::AlliedChampion;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::RoleMismatch,
         "role swapping cannot reuse an enemy doctrine as an ally");

  request = fixture.request(DoctrineIdentity::OraCounterfoldAdversary);
  request.doctrine = DoctrineIdentity::PathfinderRouteSinger;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::RoleMismatch,
         "same-policy ablation cannot collapse an enemy role into Pathfinder");

  request = fixture.request(DoctrineIdentity::TrailseekerDebtEcho);
  fixture.edges[0].proof.access = ObservationAccess::HiddenCanonical;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::HiddenObservation,
         "hidden canonical trail evidence is rejected");
  fixture.edges[0].proof.access = ObservationAccess::AdmittedLocal;

  request = fixture.request(DoctrineIdentity::QuietBellThresholdEcho);
  fixture.legal[4].target_id = 999U;
  const auto illegal = propose_d4_doctrine_intent(request);
  expect(illegal.status == DoctrineStatus::IllegalTarget &&
             illegal.intent == LegalIntent{} && !illegal.legal_catalog_member,
         "one illegal catalog action prevents partial proposal publication");
  fixture.legal[4].target_id = 2U;

  request = fixture.request(DoctrineIdentity::PathfinderRouteSinger);
  ++request.expected_heads.actor_head;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::StaleHead,
         "stale authority heads reject before observation work");

  request = fixture.request(DoctrineIdentity::PathfinderRouteSinger);
  fixture.binding_image.runtime_admissible = false;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::BindingRejected,
         "an unadmitted binding cannot activate proposal logic");
}

void test_deadline_cancellation_and_resource_caps() {
  Fixture fixture;
  auto request = fixture.request(DoctrineIdentity::MirrorwakeFoldEcho);
  request.cancel_after_work_units = 0U;
  const auto cancelled = propose_d4_doctrine_intent(request);
  expect(cancelled.status == DoctrineStatus::Cancelled &&
             cancelled.intent == LegalIntent{} &&
             !cancelled.legal_catalog_member,
         "deterministic cancellation publishes no partial action");

  request = fixture.request(DoctrineIdentity::PathfinderRouteSinger);
  request.observation.heads.universe_tick = 2U;
  request.expected_heads.universe_tick = 2U;
  request.deadline_universe_tick = 1U;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::DeadlineExpired,
         "universe-tick deadline failure is wall-clock independent");

  request = fixture.request(DoctrineIdentity::VesperAnchorAdversary);
  request.work_budget_units = 1U;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::BudgetExceeded,
         "insufficient bounded work fails before scanning inputs");

  std::array<LegalIntent, 17U> too_many{};
  for (std::size_t index = 0U; index < too_many.size(); ++index) {
    too_many[index] = fixture.legal[0];
    too_many[index].intent_id = index + 1U;
  }
  request = fixture.request(DoctrineIdentity::PathfinderRouteSinger);
  request.legal_intents = too_many;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::CapacityExceeded,
         "more than sixteen legal intents is rejected");

  request = fixture.request(DoctrineIdentity::AnchorColossusSentinel);
  request.anchor_phase = AnchorPhase::CommittedStrike;
  request.anchor_phase_elapsed_ticks = 5U;
  expect(propose_d4_doctrine_intent(request).status ==
             DoctrineStatus::PhaseExpired,
         "an expired boss phase cannot create an untimely proposal");

  request = fixture.request(DoctrineIdentity::PathfinderRouteSinger);
  const auto receipt = propose_d4_doctrine_intent(request);
  expect(
      receipt.status == DoctrineStatus::Ready &&
          receipt.observation_bytes <= kMaximumDoctrineObservationBytes &&
          receipt.maximum_operation_count <= kMaximumDoctrineWorkUnits &&
          receipt.operations.records_examined() ==
              receipt.maximum_operation_count,
      "successful work reports exact bounded observation and operation costs");
}

void test_deterministic_fallback_no_allocation_or_input_mutation() {
  Fixture fixture;
  std::array<LegalIntent, 1U> only_wait{{fixture.legal[0]}};
  auto request = fixture.request(DoctrineIdentity::TrailseekerDebtEcho);
  request.legal_intents = only_wait;
  request.work_budget_units = 8U;
  const auto edges_before = fixture.edges;
  const auto actors_before = fixture.actors;
  const auto legal_before = only_wait;
  const auto binding_before = fixture.binding_image;
  const auto allocations_before = allocations;
  const auto first = propose_d4_doctrine_intent(request);
  const auto second = propose_d4_doctrine_intent(request);
  expect(first.status == DoctrineStatus::Ready &&
             first.intent.kind == IntentKind::Wait &&
             first.deterministic_fallback_used &&
             first.decision_digest == second.decision_digest,
         "missing primary action uses a reproducible legal scalar fallback");
  expect(allocations == allocations_before,
         "the doctrine hot path performs no heap allocation");
  expect(fixture.edges == edges_before && fixture.actors == actors_before &&
             only_wait == legal_before &&
             std::memcmp(&fixture.binding_image, &binding_before,
                         sizeof(binding_before)) == 0,
         "proposal evaluation does not mutate observations, legal intents, or "
         "binding");
}

static_assert(std::is_trivially_copyable_v<DoctrineReceipt>);
static_assert(kMaximumDoctrineIntents == 16U);
static_assert(kMaximumDoctrineObservationBytes == 4096U);

} // namespace

int main() {
  test_distinct_doctrines_same_facts_ablation();
  test_descriptors_counters_tells_and_fallbacks();
  test_role_binding_hidden_illegal_and_stale_negatives();
  test_deadline_cancellation_and_resource_caps();
  test_deterministic_fallback_no_allocation_or_input_mutation();
  if (failures != 0) {
    std::cerr << failures << " doctrine pack test(s) failed\n";
    return 1;
  }
  std::cout << "d4 doctrine pack tests passed\n";
  return 0;
}
