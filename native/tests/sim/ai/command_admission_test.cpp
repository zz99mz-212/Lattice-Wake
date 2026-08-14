#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>

#include "ai/command_admission/command_admission.hpp"

namespace {
std::size_t allocations = 0;
}

void *operator new(std::size_t size) {
  ++allocations;
  if (void *value = std::malloc(size)) return value;
  throw std::bad_alloc();
}
void operator delete(void *value) noexcept { std::free(value); }
void operator delete(void *value, std::size_t) noexcept { std::free(value); }

namespace {
using namespace latticewake::ai;
using namespace latticewake::ai::command_admission;

int failures = 0;
void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

constexpr policy::ObservationProof proof() noexcept {
  return {.instrument_id = 1,
          .source_tick = 0,
          .delivery_tick = 0,
          .frame_id = 1,
          .source_state_digest = 1,
          .horizon_units = 1,
          .precision_units = 1,
          .uncertainty_units = 0,
          .age_ticks = 0,
          .access = policy::ObservationAccess::AdmittedLocal,
          .occlusion = policy::OcclusionResult::Clear};
}

struct Fixture final {
  policy::ObservationHeads heads{.universe_tick = 0,
                                 .topology_head = 1,
                                 .actor_head = 2,
                                 .weather_head = 3,
                                 .objective_head = 4,
                                 .ruleset_head = 5};
  std::array<policy::ObservedEdge, 1> edges{{
      {.edge_id = 10,
       .source_node_id = 100,
       .destination_node_id = 101,
       .traversal_cost_units = 1,
       .hazard_units = 0,
       .evidence_age_ticks = 0,
       .active_axis_mask = 1,
       .flags = policy::EdgeTraversable | policy::EdgeTrailEvidence |
                policy::EdgeSeam | policy::EdgeDefensible,
       .proof = proof()},
  }};
  std::array<policy::ObservedObjective, 1> objectives{{
      {.objective_id = 30,
       .state = policy::ObjectiveState::Active,
       .node_id = 101,
       .priority_units = 1,
       .proof = proof()},
  }};
  std::array<policy::ObservedActor, 2> actors{{
      {.actor = {1, 1},
       .role = policy::ActorRole::AlliedChampion,
       .relation = policy::Relation::Self,
       .node_id = 100,
       .vitality_milliunits = 10,
       .maximum_vitality_milliunits = 10,
       .stability_milliunits = 10,
       .threat_units = 0,
       .flags = 0,
       .proof = proof()},
      {.actor = {1, 2},
       .role = policy::ActorRole::EnemyChampion,
       .relation = policy::Relation::Hostile,
       .node_id = 101,
       .vitality_milliunits = 10,
       .maximum_vitality_milliunits = 10,
       .stability_milliunits = 10,
       .threat_units = 1,
       .flags = 0,
       .proof = proof()},
  }};
  std::array<policy::LegalIntent, 1> intents{{
      {.intent_id = 1,
       .issuer = {1, 1},
       .kind = policy::IntentKind::TraverseObservedEdge,
       .target_kind = policy::IntentTarget::Edge,
       .target_id = 10},
  }};
  std::array<CanonicalActorBinding, 1> actor_bindings{{
      {.policy_actor = {1, 1}, .issuer_id = 0, .actor_id = 0, .active = true},
  }};
  std::array<CanonicalIntentBinding, 1> intent_bindings{{
      {.intent = intents[0], .mapping = CommandMapping::TraversePositiveAxis0},
  }};
  policy::PolicyIdentity policy_identity =
      policy::PolicyIdentity::PathfinderRouteWarden;

  [[nodiscard]] policy::ObservationPage observation() const noexcept {
    return {.heads = heads,
            .observer = {1, 1},
            .policy = policy_identity,
            .canonical_seed = 1,
            .edges = edges,
            .actors = actors,
            .weather = {},
            .objectives = objectives};
  }

  [[nodiscard]] policy::DecisionReceipt decision() const noexcept {
    const auto page = observation();
    return policy::decide_scalar({.observation = page,
                                  .expected_heads = heads,
                                  .legal_intents = intents,
                                  .deadline_universe_tick = 0,
                                  .work_budget_units = 8,
                                  .cancel_after_work_units = UINT64_MAX,
                                  .cancellation_poll_work_units = 1,
                                  .logical_worker_count = 1});
  }

  [[nodiscard]] CommandAdmissionRequest request() const noexcept {
    const auto page = observation();
    return {.observation = page,
            .legal_intents = intents,
            .decision = decision(),
            .canonical = {.contract_version = kCommandAdmissionContractVersion,
                          .current_tick = 0,
                          .canonical_hash = UINT64_C(0x123456789abcdef0),
                          .heads = heads,
                          .session_id = 7,
                          .ruleset_generation = latticewake::sim::kRulesetGeneration,
                          .content_compatibility_generation =
                              latticewake::sim::kContentCompatibilityGeneration,
                          .tick_pipeline_version =
                              latticewake::sim::kInitialTickPipelineVersion,
                          .actors = actor_bindings,
                          .intent_bindings = intent_bindings},
            .issuer_sequence = 1,
            .cancel_after_work_units = UINT64_MAX,
            .cancellation_poll_work_units = 1};
  }
};

void test_faithful_translation_and_le_receipt() {
  Fixture fixture;
  const auto before_allocations = allocations;
  const auto result = admit_command(fixture.request());
  expect(allocations == before_allocations, "adapter has no heap allocation");
  expect(result.status == CommandAdmissionStatus::Ready && result.command_ready &&
             result.command.kind == latticewake::sim::ActionKind::MovePositiveAxis0 &&
             result.command.session_id == 7 && result.command.target_tick == 1 &&
             result.command.issuer_id == 0 && result.command.actor_id == 0 &&
             result.command.payload_size == 0,
         "exact bound traversal becomes only an ordinary axis-0 command");
  const auto replayed = admit_command(fixture.request());
  expect(replayed.status == CommandAdmissionStatus::Ready &&
             replayed.command.kind == result.command.kind &&
             replayed.command.target_tick == result.command.target_tick &&
             replayed.policy_receipt_digest == result.policy_receipt_digest,
         "the same policy receipt and canonical facts replay identically");
  fixture.intent_bindings[0].mapping = CommandMapping::TraverseNegativeAxis0;
  const auto negative = admit_command(fixture.request());
  expect(negative.status == CommandAdmissionStatus::Ready &&
             negative.command.kind == latticewake::sim::ActionKind::MoveNegativeAxis0,
         "an exact canonical traversal binding can select negative axis-0");
  fixture.intents[0] = {.intent_id = 1,
                        .issuer = {1, 1},
                        .kind = policy::IntentKind::StrikeObservedActor,
                        .target_kind = policy::IntentTarget::Actor,
                        .target_id = 2,
                        .target_generation = 1};
  fixture.intent_bindings[0] = {
      .intent = fixture.intents[0],
      .mapping = CommandMapping::StrikeCurrentCombatProbeTarget};
  const auto probe = admit_command(fixture.request());
  expect(probe.status == CommandAdmissionStatus::Ready &&
             probe.command.kind == latticewake::sim::ActionKind::CombatProbe &&
             probe.command.payload_size == 0,
         "only an exact current combat-target binding can select CombatProbe");
  std::array<std::byte, kMaximumCanonicalAdmissionReceiptBytes> first{};
  std::array<std::byte, kMaximumCanonicalAdmissionReceiptBytes> second{};
  const auto one = encode_receipt_le(result, first);
  const auto two = encode_receipt_le(result, second);
  expect(one.status == EncodingStatus::Ready && one.bytes_written == two.bytes_written &&
             one.digest == two.digest && first == second && first[0] == std::byte{0x4c} &&
             first[1] == std::byte{0x57} && first[2] == std::byte{0x41} &&
             first[3] == std::byte{0x41},
         "admission receipt is repeatable packed little-endian data");
  std::array<std::byte, 1> small{std::byte{0xaa}};
  expect(encode_receipt_le(result, small).status == EncodingStatus::BufferTooSmall &&
             small[0] == std::byte{0xaa},
         "failed receipt encoding preserves caller output atomically");
}

void test_stale_hidden_future_and_tamper_fail_closed() {
  Fixture fixture;
  auto request = fixture.request();
  ++request.canonical.heads.actor_head;
  expect(admit_command(request).status == CommandAdmissionStatus::StaleCanonicalFacts,
         "current canonical head mismatch rejects stale decision");

  request = fixture.request();
  fixture.edges[0].proof.access = policy::ObservationAccess::HiddenCanonical;
  request.observation = fixture.observation();
  expect(admit_command(request).status == CommandAdmissionStatus::HiddenObservation,
         "hidden canonical observation cannot enter command admission");
  fixture.edges[0].proof.access = policy::ObservationAccess::AdmittedLocal;

  fixture.intents[0] = {.intent_id = 1,
                        .issuer = {1, 1},
                        .kind = policy::IntentKind::GuardObservedObjective,
                        .target_kind = policy::IntentTarget::Objective,
                        .target_id = 30};
  fixture.intent_bindings[0] = {.intent = fixture.intents[0],
                                .mapping = CommandMapping::GuardObjective};
  request = fixture.request();
  fixture.objectives[0].proof.access = policy::ObservationAccess::HiddenCanonical;
  request.observation = fixture.observation();
  expect(admit_command(request).status == CommandAdmissionStatus::HiddenObservation,
         "a hidden objective cannot manufacture the player counter opportunity");
  fixture.objectives[0].proof.access = policy::ObservationAccess::AdmittedLocal;
  fixture.intents[0] = {.intent_id = 1,
                        .issuer = {1, 1},
                        .kind = policy::IntentKind::TraverseObservedEdge,
                        .target_kind = policy::IntentTarget::Edge,
                        .target_id = 10};
  fixture.intent_bindings[0] = {.intent = fixture.intents[0],
                                .mapping = CommandMapping::TraversePositiveAxis0};

  request = fixture.request();
  fixture.edges[0].proof.source_tick = 1;
  request.observation = fixture.observation();
  expect(admit_command(request).status == CommandAdmissionStatus::FutureObservation,
         "future evidence cannot enter command admission");
  fixture.edges[0].proof.source_tick = 0;

  request = fixture.request();
  ++request.decision.intent.intent_id;
  expect(admit_command(request).status == CommandAdmissionStatus::ReceiptMismatch,
         "tampered decision receipt cannot be translated");

  request = fixture.request();
  fixture.intents[0].kind = static_cast<policy::IntentKind>(250);
  request.legal_intents = fixture.intents;
  expect(admit_command(request).status == CommandAdmissionStatus::UnknownIntent,
         "unknown policy intent vocabulary rejects before native translation");
  fixture.intents[0].kind = policy::IntentKind::TraverseObservedEdge;
}

void test_cross_actor_cancellation_and_unrepresentable_intents() {
  Fixture fixture;
  fixture.actor_bindings[0].issuer_id = 1;
  auto request = fixture.request();
  expect(admit_command(request).status == CommandAdmissionStatus::CrossActor,
         "policy identity cannot be rebound across command actors");

  fixture.actor_bindings[0].issuer_id = 0;
  request = fixture.request();
  request.cancel_after_work_units = 0;
  const auto cancelled = admit_command(request);
  expect(cancelled.status == CommandAdmissionStatus::Cancelled && !cancelled.command_ready &&
             cancelled.command.target_tick == 0,
         "cancellation publishes no partial command");

  fixture.intents[0] = {.intent_id = 1,
                        .issuer = {1, 1},
                        .kind = policy::IntentKind::Wait,
                        .target_kind = policy::IntentTarget::None};
  fixture.intent_bindings[0].intent = fixture.intents[0];
  const auto unrepresentable = admit_command(fixture.request());
  expect(unrepresentable.status == CommandAdmissionStatus::IllegalCanonicalBinding,
         "rich or wait tactics are never coerced into a current ActionKind");
}

void test_v2_closed_actions_and_canonical_payloads() {
  Fixture fixture;
  const auto bind = [&fixture](policy::LegalIntent intent, CommandMapping mapping,
                               CanonicalSeamTransitionReceipt seam = {}) {
    fixture.intents[0] = intent;
    fixture.intent_bindings[0] = {.intent = intent,
                                  .mapping = mapping,
                                  .seam_receipt = seam};
  };
  const auto issue = [&fixture]() { return admit_command(fixture.request()); };
  const auto self = policy::StableActorId{1, 1};
  const auto hostile = policy::StableActorId{1, 2};

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::TraverseObservedEdge,
       .target_kind = policy::IntentTarget::Edge,
       .target_id = 10},
       CommandMapping::TraverseObservedEdge);
  const auto before_allocations = allocations;
  auto result = issue();
  expect(result.status == CommandAdmissionStatus::Ready && result.command_ready &&
             result.command.kind == latticewake::sim::ActionKind::TraverseObservedEdge &&
             result.command.payload_size == 16 &&
             latticewake::sim::validate_action_payload(result.command) ==
                 latticewake::sim::ActionPayloadStatus::Ready &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 0) == 10 &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 8) == 1,
         "v2 observed-edge traversal carries exact edge id and topology head in LE");
  expect(allocations == before_allocations,
         "v2 payload translation uses no heap allocation");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::TraverseObservedEdge,
        .target_kind = policy::IntentTarget::Edge,
        .target_id = 10},
       CommandMapping::TransitionObservedSeam,
       {.receipt_id = 90,
        .seam_id = 10,
        .source_node_id = 100,
        .destination_node_id = 101,
        .topology_head = 1,
        .issued_tick = 0,
        .expires_tick = 1});
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::TransitionObservedSeam &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 0) == 90 &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 8) == 1,
         "seam transit carries only the named semantic receipt id and topology head");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::StrikeObservedActor,
        .target_kind = policy::IntentTarget::Actor,
        .target_id = hostile.spawn_serial,
        .target_generation = hostile.universe_generation},
       CommandMapping::TargetedQStrike);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::TargetedQStrike &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 0) == 1 &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 8) == 2,
         "targeted Q strike carries the exact stable actor generation and serial");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::InvokeRoutePulse,
        .target_kind = policy::IntentTarget::None},
       CommandMapping::RoutePulse);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::RoutePulse &&
             result.command.payload_size == 0,
         "Route Pulse is a closed zero-payload v2 action");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::ApplyCausalBandage,
        .target_kind = policy::IntentTarget::Actor,
        .target_id = self.spawn_serial,
        .target_generation = self.universe_generation},
       CommandMapping::CausalBandage);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::CausalBandage,
         "Bandage binds an observed actor rather than mutable combat state");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::TrackObservedTrail,
        .target_kind = policy::IntentTarget::Edge,
        .target_id = 10},
       CommandMapping::TrackTrail);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::TrackTrail,
         "trail tracking binds the observed edge and topology head");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::DenyObservedSeam,
        .target_kind = policy::IntentTarget::Edge,
        .target_id = 10},
       CommandMapping::DenySeam);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::DenySeam,
         "seam denial binds the observed seam id and topology head");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::GuardObservedObjective,
        .target_kind = policy::IntentTarget::Objective,
        .target_id = 30},
       CommandMapping::GuardObjective);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::GuardObjective &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 8) == 4,
         "objective guard binds the exact objective and objective head");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::TelegraphAnchorStrike,
        .target_kind = policy::IntentTarget::Objective,
        .target_id = 30},
       CommandMapping::TelegraphBossStrike);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::TelegraphBossStrike &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 0) == 30 &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 8) == 4,
         "boss telegraph binds the exact observed objective and objective head");
  auto malformed_telegraph = result.command;
  malformed_telegraph.payload_size = 8;
  expect(latticewake::sim::validate_action_payload(malformed_telegraph) ==
             latticewake::sim::ActionPayloadStatus::WrongSize,
         "telegraph payload truncation fails before it can reach Simulation");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::TelegraphAnchorStrike,
        .target_kind = policy::IntentTarget::Objective,
        .target_id = 31},
       CommandMapping::TelegraphBossStrike);
  result = issue();
  expect(result.status == CommandAdmissionStatus::ReceiptNotReady &&
             result.policy_status == policy::DecisionStatus::IllegalTarget &&
             !result.command_ready,
         "telegraph cannot substitute an unobserved objective identity");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::TelegraphAnchorStrike,
        .target_kind = policy::IntentTarget::Objective,
        .target_id = 30},
       CommandMapping::TelegraphBossStrike);
  auto stale_objective_head = fixture.request();
  ++stale_objective_head.canonical.heads.objective_head;
  result = admit_command(stale_objective_head);
  expect(result.status == CommandAdmissionStatus::StaleCanonicalFacts &&
             !result.command_ready,
         "telegraph cannot replay against a stale canonical objective head");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::TelegraphAnchorStrike,
        .target_kind = policy::IntentTarget::Objective,
        .target_id = 30},
       CommandMapping::CommitBossStrike);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::CommitBossStrike &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 0) == 30 &&
             latticewake::sim::detail::read_u64_le(result.command.payload, 8) == 4,
         "boss commit binds the exact observed objective and objective head");
  auto malformed_commit = result.command;
  latticewake::sim::encode_action_payload(
      malformed_commit,
      latticewake::sim::TargetActorPayload{.target_universe_generation = 1,
                                            .target_spawn_serial = 2});
  expect(latticewake::sim::detail::read_u64_le(malformed_commit.payload, 0) != 30 ||
             latticewake::sim::detail::read_u64_le(malformed_commit.payload, 8) != 4,
         "actor-shaped bytes cannot masquerade as the admitted objective commit");

  bind({.intent_id = 1,
        .issuer = self,
        .kind = policy::IntentKind::Wait,
        .target_kind = policy::IntentTarget::None},
       CommandMapping::Wait);
  result = issue();
  expect(result.status == CommandAdmissionStatus::Ready &&
             result.command.kind == latticewake::sim::ActionKind::Wait &&
             result.command.payload_size == 0 &&
             result.operations.records_examined() == result.maximum_operation_count,
         "Wait is a closed action and admission remains bounded by input records");
}

void test_v2_negative_payload_contracts() {
  using latticewake::sim::ActionKind;
  using latticewake::sim::ActionPayloadStatus;
  using latticewake::sim::Command;

  Command command{};
  command.kind = static_cast<ActionKind>(15);
  expect(latticewake::sim::validate_action_payload(command) ==
             ActionPayloadStatus::UnknownAction,
         "reserved action ids fail closed");

  command.kind = ActionKind::TargetedQStrike;
  command.payload_size = 8;
  expect(latticewake::sim::validate_action_payload(command) ==
             ActionPayloadStatus::WrongSize,
         "v2 target actions reject truncated payloads");

  command.kind = ActionKind::Wait;
  command.payload_size = 0;
  command.payload[0] = std::byte{1};
  expect(latticewake::sim::validate_action_payload(command) ==
             ActionPayloadStatus::NonCanonicalPadding,
         "zero-payload actions reject hidden trailing bytes");

  Fixture fixture;
  auto request = fixture.request();
  request.canonical.contract_version = 3;
  expect(admit_command(request).status == CommandAdmissionStatus::UnsupportedContract,
         "unknown command-admission contract versions fail closed");

  request = fixture.request();
  request.canonical.contract_version = 1;
  expect(admit_command(request).status == CommandAdmissionStatus::Ready &&
             request.canonical.intent_bindings[0].mapping ==
                 CommandMapping::TraversePositiveAxis0,
         "v1 admission requests retain their legacy action semantics");

  fixture.intent_bindings[0].mapping = CommandMapping::TraverseObservedEdge;
  request = fixture.request();
  request.canonical.contract_version = 1;
  expect(admit_command(request).status == CommandAdmissionStatus::UnsupportedContract,
         "v1 admission requests cannot reinterpret a v2 command mapping");

  fixture.intent_bindings[0].mapping = CommandMapping::TransitionObservedSeam;
  request = fixture.request();
  expect(admit_command(request).status == CommandAdmissionStatus::IllegalCanonicalBinding,
         "a seam mapping without a semantic receipt cannot enter admission");
}

} // namespace

int main() {
  test_faithful_translation_and_le_receipt();
  test_stale_hidden_future_and_tamper_fail_closed();
  test_cross_actor_cancellation_and_unrepresentable_intents();
  test_v2_closed_actions_and_canonical_payloads();
  test_v2_negative_payload_contracts();
  if (failures != 0) return 1;
  std::cout << "ai command admission focused tests passed\n";
  return 0;
}
