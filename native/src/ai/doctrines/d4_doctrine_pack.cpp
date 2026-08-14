#include "ai/doctrines/d4_doctrine_pack.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace latticewake::ai::doctrines {
namespace {

using content::binding::Dimension;
using content::binding::Feature;
using content::binding::SemanticRole;
using content::catalog::EntryCategory;
using policy::ActorDefeated;
using policy::ActorRole;
using policy::ActorTelegraphVisible;
using policy::EdgeDefensible;
using policy::EdgeReturnRoute;
using policy::EdgeSeam;
using policy::EdgeTrailEvidence;
using policy::EdgeTraversable;
using policy::IntentKind;
using policy::IntentTarget;
using policy::LegalIntent;
using policy::ObjectiveState;
using policy::ObservationAccess;
using policy::ObservationProof;
using policy::PolicyIdentity;
using policy::Relation;

constexpr std::uint16_t kKnownEdgeFlags =
    policy::EdgeTraversable | policy::EdgeTrailEvidence | policy::EdgeSeam |
    policy::EdgeDefensible | policy::EdgeObjectiveRoute |
    policy::EdgeReturnRoute;
constexpr std::uint16_t kKnownActorFlags = policy::ActorDefeated |
                                           policy::ActorBleeding |
                                           policy::ActorTelegraphVisible;

constexpr std::array<DoctrineDescriptor, kDoctrineCount> kDoctrines{{
    {DoctrineIdentity::PathfinderRouteSinger,
     DoctrineRole::AlliedChampion,
     "champion.pathfinder",
     "route-song.publish-bounded-rescue-forecast",
     "age-the-pulse-or-take-the-disclosed-covered-route",
     "wait-at-the-last-verified-return",
     IntentKind::InvokeRoutePulse,
     IntentKind::Wait,
     {"open contour fan", "Pathfinder route pulse", "rising interval",
      "two short pulses"},
     12U},
    {DoctrineIdentity::OraCounterfoldAdversary,
     DoctrineRole::EnemyChampion,
     "proposal.enemy.ora-counterfold",
     "counterfold.close-one-published-return",
     "publish-an-alternate-return-or-force-the-guard-off-anchor",
     "retreat-through-a-disclosed-return-edge",
     IntentKind::DenyObservedSeam,
     IntentKind::RetreatObservedEdge,
     {"bracket closing around one seam", "Ora closes the named return",
      "descending split interval", "one long then one short pulse"},
     10U},
    {DoctrineIdentity::VesperAnchorAdversary,
     DoctrineRole::EnemyChampion,
     "champion.rival.vesper",
     "anchor-oath.guard-visible-objective",
     "draw-vesper-from-the-anchor-or-end-its-causal-justification",
     "yield-along-a-defensible-return",
     IntentKind::GuardObservedObjective,
     IntentKind::RetreatObservedEdge,
     {"closed angular bastion", "Vesper guards the named anchor",
      "steady low interval", "three even pulses"},
     16U},
    {DoctrineIdentity::TrailseekerDebtEcho,
     DoctrineRole::Echo,
     "ghost.trailseeker",
     "echo-debt.follow-admitted-harm-proof",
     "reconcile-shelter-or-publish-a-safer-trail",
     "lose-the-aged-trail-and-hold",
     IntentKind::TrackObservedTrail,
     IntentKind::Wait,
     {"segmented trail chevrons", "Trailseeker follows disclosed harm",
      "paced granular scrape", "repeating short pulse"},
     8U},
    {DoctrineIdentity::MirrorwakeFoldEcho,
     DoctrineRole::Echo,
     "ghost.mirrorwake",
     "mirrorwake.enter-only-the-published-x4-fold",
     "vary-the-route-sheet-or-let-the-fold-preview-expire",
     "withdraw-from-the-unmatched-fold",
     IntentKind::TraverseObservedEdge,
     IntentKind::RetreatObservedEdge,
     {"paired offset contours", "Mirrorwake matches the named fold",
      "alternating interval pair", "left-right pulse pair"},
     6U},
    {DoctrineIdentity::QuietBellThresholdEcho,
     DoctrineRole::Echo,
     "ghost.quiet-bell",
     "quiet-bell.answer-only-a-visible-commit-tell",
     "break-line-or-finish-the-telegraphed-action-before-the-answer",
     "remain-silent-with-no-lawful-answer",
     IntentKind::StrikeObservedActor,
     IntentKind::Wait,
     {"expanding hollow ring", "Quiet-Bell answers a visible commitment",
      "single damped bell", "one expanding pulse"},
     7U},
    {DoctrineIdentity::AnchorColossusSentinel,
     DoctrineRole::Boss,
     "boss.anchor-colossus",
     "stale-order.forward-only-phase-graph",
     "answer-the-named-objective-during-its-guard-window",
     "return-to-a-readable-opening",
     IntentKind::TelegraphAnchorStrike,
     IntentKind::GuardObservedObjective,
     {"faceted objective bracket", "Anchor Colossus names its next phase",
      "six-step descending interval", "phase-count pulse"},
     24U},
}};

constexpr std::array<AnchorPhaseRule, 6U> kAnchorPhases{{
    {AnchorPhase::Investigation, AnchorPhase::AnchorTelegraph,
     IntentKind::InvokeRoutePulse, 24U, false, false},
    {AnchorPhase::AnchorTelegraph, AnchorPhase::GuardWindow,
     IntentKind::TelegraphAnchorStrike, 12U, true, true},
    {AnchorPhase::GuardWindow, AnchorPhase::CommittedStrike, IntentKind::Wait,
     1U, true, true},
    {AnchorPhase::CommittedStrike, AnchorPhase::RecoveryOpening,
     IntentKind::StrikeObservedActor, 4U, true, false},
    {AnchorPhase::RecoveryOpening, AnchorPhase::Aftermath,
     IntentKind::RetreatObservedEdge, 12U, false, true},
    {AnchorPhase::Aftermath, AnchorPhase::Complete, IntentKind::Wait, 1U, false,
     false},
}};

[[nodiscard]] constexpr bool nonzero(policy::StableActorId id) noexcept {
  return id.universe_generation != 0U && id.spawn_serial != 0U;
}

[[nodiscard]] constexpr bool valid_intent_kind(IntentKind kind) noexcept {
  return kind >= IntentKind::Wait && kind <= IntentKind::RetreatObservedEdge;
}

[[nodiscard]] constexpr bool valid_target_kind(IntentTarget target) noexcept {
  return target >= IntentTarget::None && target <= IntentTarget::Objective;
}

[[nodiscard]] constexpr bool valid_role(DoctrineRole role) noexcept {
  return role >= DoctrineRole::AlliedChampion && role <= DoctrineRole::Boss;
}

[[nodiscard]] constexpr PolicyIdentity
carrier_policy(DoctrineIdentity identity) noexcept {
  switch (identity) {
  case DoctrineIdentity::PathfinderRouteSinger:
    return PolicyIdentity::PathfinderRouteWarden;
  case DoctrineIdentity::OraCounterfoldAdversary:
  case DoctrineIdentity::VesperAnchorAdversary:
    return PolicyIdentity::VesperAnchorRival;
  case DoctrineIdentity::TrailseekerDebtEcho:
  case DoctrineIdentity::MirrorwakeFoldEcho:
  case DoctrineIdentity::QuietBellThresholdEcho:
    return PolicyIdentity::TrailseekerEchoHunter;
  case DoctrineIdentity::AnchorColossusSentinel:
    return PolicyIdentity::AnchorColossusGardenSentinel;
  }
  return static_cast<PolicyIdentity>(0U);
}

[[nodiscard]] constexpr ActorRole observation_role(DoctrineRole role) noexcept {
  switch (role) {
  case DoctrineRole::AlliedChampion:
    return ActorRole::AlliedChampion;
  case DoctrineRole::EnemyChampion:
    return ActorRole::EnemyChampion;
  case DoctrineRole::Echo:
    return ActorRole::TrailseekerGhost;
  case DoctrineRole::Boss:
    return ActorRole::AnchorBoss;
  }
  return static_cast<ActorRole>(0U);
}

struct BindingRequirement final {
  Feature feature = Feature::Player;
  SemanticRole role = SemanticRole::Player;
  EntryCategory category = EntryCategory::Champion;
};

[[nodiscard]] constexpr BindingRequirement
binding_requirement(DoctrineIdentity identity) noexcept {
  switch (identity) {
  case DoctrineIdentity::PathfinderRouteSinger:
    return {Feature::Player, SemanticRole::Player, EntryCategory::Champion};
  case DoctrineIdentity::OraCounterfoldAdversary:
  case DoctrineIdentity::VesperAnchorAdversary:
    return {Feature::EnemyChampions, SemanticRole::EnemyChampion,
            EntryCategory::Champion};
  case DoctrineIdentity::TrailseekerDebtEcho:
  case DoctrineIdentity::MirrorwakeFoldEcho:
  case DoctrineIdentity::QuietBellThresholdEcho:
    return {Feature::Ghosts, SemanticRole::Ghost, EntryCategory::Ghost};
  case DoctrineIdentity::AnchorColossusSentinel:
    return {Feature::Bosses, SemanticRole::Boss, EntryCategory::Boss};
  }
  return {};
}

[[nodiscard]] bool
feature_available(const content::binding::BindingImage &binding,
                  Feature feature) noexcept {
  const auto slot = static_cast<std::size_t>(feature);
  return slot < binding.capabilities.size() &&
         binding.capabilities[slot].feature == feature &&
         binding.capabilities[slot].available;
}

[[nodiscard]] bool has_role(const content::binding::BindingImage &binding,
                            SemanticRole role,
                            EntryCategory category) noexcept {
  if (binding.role_count > binding.roles.size()) {
    return false;
  }
  for (std::size_t index = 0U; index < binding.role_count; ++index) {
    const auto &candidate = binding.roles[index];
    if (candidate.role == role && candidate.category == category &&
        candidate.entry != 0xffU) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] bool binding_admits(const content::binding::BindingImage &binding,
                                  DoctrineIdentity identity) noexcept {
  if (binding.contract_version != content::binding::kBindingContractVersion ||
      binding.dimension != Dimension::D4 || !binding.runtime_admissible ||
      binding.catalog_digest == 0U || binding.content_generation == 0U ||
      binding.canonical_bytes == 0U ||
      binding.canonical_bytes >
          content::binding::kMaximumBindingCanonicalBytes ||
      binding.sealed_mechanics_spec_digest !=
          content::binding::kD4SealedMechanicsSpecDigest) {
    return false;
  }
  const auto requirement = binding_requirement(identity);
  return feature_available(binding, requirement.feature) &&
         feature_available(binding, Feature::AccessibleTells) &&
         has_role(binding, requirement.role, requirement.category) &&
         has_role(binding, SemanticRole::Tell, EntryCategory::Tell);
}

[[nodiscard]] constexpr bool
heads_present(const policy::ObservationHeads &heads) noexcept {
  return heads.topology_head != 0U && heads.actor_head != 0U &&
         heads.weather_head != 0U && heads.objective_head != 0U &&
         heads.ruleset_head != 0U;
}

[[nodiscard]] DoctrineStatus validate_proof(const ObservationProof &proof,
                                            std::uint64_t tick) noexcept {
  if (proof.access != ObservationAccess::AdmittedLocal) {
    return DoctrineStatus::HiddenObservation;
  }
  if (proof.source_tick > proof.delivery_tick || proof.delivery_tick > tick) {
    return DoctrineStatus::FutureObservation;
  }
  const auto age = tick - proof.source_tick;
  if (age > std::numeric_limits<std::uint32_t>::max() ||
      proof.age_ticks != age || proof.instrument_id == 0U ||
      proof.frame_id == 0U || proof.source_state_digest == 0U ||
      proof.horizon_units == 0U || proof.precision_units == 0U ||
      (proof.occlusion != policy::OcclusionResult::Clear &&
       proof.occlusion != policy::OcclusionResult::PartiallyOccluded)) {
    return DoctrineStatus::InvalidObservation;
  }
  return DoctrineStatus::Ready;
}

[[nodiscard]] constexpr std::uint64_t semantic_observation_bytes(
    const policy::ObservationPage &observation) noexcept {
  constexpr std::uint64_t header = 97U;
  constexpr std::uint64_t edge = 98U;
  constexpr std::uint64_t actor = 102U;
  constexpr std::uint64_t weather = 83U;
  constexpr std::uint64_t objective = 79U;
  return header + observation.edges.size() * edge +
         observation.actors.size() * actor +
         observation.weather.size() * weather +
         observation.objectives.size() * objective;
}

struct TargetFact final {
  IntentTarget kind = IntentTarget::None;
  std::uint64_t id = 0U;
  std::uint64_t generation = 0U;
  std::uint32_t metric_a = 0U;
  std::uint32_t metric_b = 0U;
  std::uint16_t flags = 0U;
  std::uint8_t relation_or_state = 0U;
};

constexpr std::size_t kMaximumTargetFacts = policy::kMaximumObservedEdges +
                                            policy::kMaximumObservedActors +
                                            policy::kMaximumObservedObjectives;

struct Facts final {
  std::array<TargetFact, kMaximumTargetFacts> targets{};
  std::size_t target_count = 0U;
};

void add_target(Facts &facts, TargetFact target) noexcept {
  if (facts.target_count < facts.targets.size()) {
    facts.targets[facts.target_count++] = target;
  }
}

[[nodiscard]] const TargetFact *
find_target(const Facts &facts, const LegalIntent &intent) noexcept {
  for (std::size_t index = 0U; index < facts.target_count; ++index) {
    const auto &target = facts.targets[index];
    if (target.kind == intent.target_kind && target.id == intent.target_id &&
        target.generation == intent.target_generation) {
      return &target;
    }
  }
  return nullptr;
}

[[nodiscard]] constexpr bool
valid_intent_shape(const LegalIntent &intent) noexcept {
  if (intent.intent_id == 0U || !nonzero(intent.issuer) ||
      !valid_intent_kind(intent.kind) ||
      !valid_target_kind(intent.target_kind)) {
    return false;
  }
  switch (intent.kind) {
  case IntentKind::Wait:
  case IntentKind::InvokeRoutePulse:
    return intent.target_kind == IntentTarget::None && intent.target_id == 0U &&
           intent.target_generation == 0U;
  case IntentKind::TraverseObservedEdge:
  case IntentKind::TrackObservedTrail:
  case IntentKind::DenyObservedSeam:
  case IntentKind::RetreatObservedEdge:
    return intent.target_kind == IntentTarget::Edge && intent.target_id != 0U &&
           intent.target_generation == 0U;
  case IntentKind::ApplyCausalBandage:
  case IntentKind::StrikeObservedActor:
    return intent.target_kind == IntentTarget::Actor &&
           intent.target_id != 0U && intent.target_generation != 0U;
  case IntentKind::GuardObservedObjective:
  case IntentKind::TelegraphAnchorStrike:
    return intent.target_kind == IntentTarget::Objective &&
           intent.target_id != 0U && intent.target_generation == 0U;
  }
  return false;
}

[[nodiscard]] bool target_is_legal(const LegalIntent &intent,
                                   const TargetFact *target) noexcept {
  switch (intent.kind) {
  case IntentKind::Wait:
  case IntentKind::InvokeRoutePulse:
    return target == nullptr;
  case IntentKind::TraverseObservedEdge:
    return target != nullptr && (target->flags & EdgeTraversable) != 0U;
  case IntentKind::TrackObservedTrail:
    return target != nullptr && (target->flags & EdgeTrailEvidence) != 0U;
  case IntentKind::DenyObservedSeam:
    return target != nullptr && (target->flags & EdgeSeam) != 0U;
  case IntentKind::RetreatObservedEdge:
    return target != nullptr && (target->flags & EdgeTraversable) != 0U &&
           (target->flags & (EdgeReturnRoute | EdgeDefensible)) != 0U;
  case IntentKind::ApplyCausalBandage:
    return target != nullptr &&
           target->relation_or_state !=
               static_cast<std::uint8_t>(Relation::Hostile) &&
           (target->flags & policy::ActorBleeding) != 0U;
  case IntentKind::StrikeObservedActor:
    return target != nullptr &&
           target->relation_or_state ==
               static_cast<std::uint8_t>(Relation::Hostile) &&
           (target->flags & ActorDefeated) == 0U;
  case IntentKind::GuardObservedObjective:
  case IntentKind::TelegraphAnchorStrike:
    return target != nullptr &&
           (target->relation_or_state ==
                static_cast<std::uint8_t>(ObjectiveState::Pending) ||
            target->relation_or_state ==
                static_cast<std::uint8_t>(ObjectiveState::Active));
  }
  return false;
}

[[nodiscard]] const AnchorPhaseRule *phase_rule(AnchorPhase phase) noexcept {
  for (const auto &rule : kAnchorPhases) {
    if (rule.phase == phase) {
      return &rule;
    }
  }
  return nullptr;
}

[[nodiscard]] bool primary_condition(DoctrineIdentity doctrine,
                                     AnchorPhase phase,
                                     const LegalIntent &intent,
                                     const TargetFact *target) noexcept {
  switch (doctrine) {
  case DoctrineIdentity::PathfinderRouteSinger:
    return intent.kind == IntentKind::InvokeRoutePulse;
  case DoctrineIdentity::OraCounterfoldAdversary:
    return intent.kind == IntentKind::DenyObservedSeam && target != nullptr &&
           (target->flags & EdgeSeam) != 0U;
  case DoctrineIdentity::VesperAnchorAdversary:
    return intent.kind == IntentKind::GuardObservedObjective;
  case DoctrineIdentity::TrailseekerDebtEcho:
    return intent.kind == IntentKind::TrackObservedTrail && target != nullptr &&
           (target->flags & EdgeTrailEvidence) != 0U;
  case DoctrineIdentity::MirrorwakeFoldEcho:
    return intent.kind == IntentKind::TraverseObservedEdge &&
           target != nullptr && (target->flags & EdgeSeam) != 0U &&
           (target->metric_b & 0x8U) != 0U;
  case DoctrineIdentity::QuietBellThresholdEcho:
    return intent.kind == IntentKind::StrikeObservedActor &&
           target != nullptr && (target->flags & ActorTelegraphVisible) != 0U;
  case DoctrineIdentity::AnchorColossusSentinel: {
    const auto *rule = phase_rule(phase);
    return rule != nullptr && intent.kind == rule->proposed_intent;
  }
  }
  return false;
}

[[nodiscard]] std::int64_t tactical_score(const DoctrineDescriptor &descriptor,
                                          AnchorPhase phase,
                                          const LegalIntent &intent,
                                          const TargetFact *target) noexcept {
  if (primary_condition(descriptor.identity, phase, intent, target)) {
    std::int64_t score = 100000;
    if (target != nullptr) {
      switch (descriptor.identity) {
      case DoctrineIdentity::OraCounterfoldAdversary:
      case DoctrineIdentity::VesperAnchorAdversary:
      case DoctrineIdentity::QuietBellThresholdEcho:
      case DoctrineIdentity::AnchorColossusSentinel:
        score += target->metric_a;
        break;
      case DoctrineIdentity::TrailseekerDebtEcho:
      case DoctrineIdentity::MirrorwakeFoldEcho:
        score -= target->metric_a;
        break;
      case DoctrineIdentity::PathfinderRouteSinger:
        break;
      }
    }
    return score;
  }
  if (intent.kind == descriptor.fallback_intent) {
    return 1000;
  }
  if (intent.kind == IntentKind::Wait) {
    return 100;
  }
  return 1;
}

class Digest final {
public:
  void add(std::uint64_t value) noexcept {
    for (std::uint32_t byte = 0U; byte < 8U; ++byte) {
      value_ ^= static_cast<std::uint8_t>(value >> (byte * 8U));
      value_ *= UINT64_C(1099511628211);
    }
  }

  [[nodiscard]] std::uint64_t value() const noexcept { return value_; }

private:
  std::uint64_t value_ = UINT64_C(1469598103934665603);
};

} // namespace

const DoctrineDescriptor *
describe_doctrine(DoctrineIdentity identity) noexcept {
  for (const auto &descriptor : kDoctrines) {
    if (descriptor.identity == identity) {
      return &descriptor;
    }
  }
  return nullptr;
}

DoctrineStatus
validate_doctrine_descriptor(const DoctrineDescriptor &descriptor) noexcept {
  if (describe_doctrine(descriptor.identity) == nullptr ||
      !valid_role(descriptor.role) || descriptor.content_id.empty() ||
      descriptor.tactic_id.empty() || descriptor.maximum_commit_ticks == 0U ||
      descriptor.maximum_commit_ticks > 64U ||
      !valid_intent_kind(descriptor.primary_intent)) {
    return DoctrineStatus::InvalidRequest;
  }
  if (descriptor.tell.shape.empty() || descriptor.tell.text.empty() ||
      descriptor.tell.tone.empty() || descriptor.tell.haptic.empty()) {
    return DoctrineStatus::MissingTell;
  }
  if (descriptor.counter_id.empty()) {
    return DoctrineStatus::MissingCounter;
  }
  if (descriptor.recovery_id.empty() ||
      !valid_intent_kind(descriptor.fallback_intent)) {
    return DoctrineStatus::MissingFallback;
  }
  return DoctrineStatus::Ready;
}

std::span<const AnchorPhaseRule> anchor_colossus_phase_graph() noexcept {
  return kAnchorPhases;
}

DoctrineStatus
validate_anchor_phase_graph(std::span<const AnchorPhaseRule> graph) noexcept {
  if (graph.size() != kAnchorPhases.size()) {
    return DoctrineStatus::InvalidRequest;
  }
  for (std::size_t index = 0U; index < graph.size(); ++index) {
    const auto &rule = graph[index];
    if (rule.phase != static_cast<AnchorPhase>(index) ||
        rule.next != static_cast<AnchorPhase>(index + 1U) ||
        rule.maximum_phase_ticks == 0U || rule.maximum_phase_ticks > 64U ||
        !valid_intent_kind(rule.proposed_intent)) {
      return DoctrineStatus::InvalidRequest;
    }
  }
  return DoctrineStatus::Ready;
}

DoctrineReceipt
propose_d4_doctrine_intent(const DoctrineRequest &request) noexcept {
  DoctrineReceipt receipt{};
  receipt.doctrine = request.doctrine;
  receipt.role = request.declared_role;
  receipt.heads = request.observation.heads;
  receipt.anchor_phase = request.anchor_phase;
  receipt.proposed_next_phase = request.anchor_phase;
  receipt.scalar_cpu_reference = true;

  const auto *descriptor = describe_doctrine(request.doctrine);
  if (descriptor == nullptr ||
      validate_doctrine_descriptor(*descriptor) != DoctrineStatus::Ready ||
      request.binding == nullptr || !nonzero(request.observation.observer) ||
      !heads_present(request.observation.heads) ||
      request.observation.canonical_seed == 0U) {
    receipt.status = DoctrineStatus::InvalidRequest;
    return receipt;
  }
  if (!binding_admits(*request.binding, request.doctrine)) {
    receipt.status = DoctrineStatus::BindingRejected;
    return receipt;
  }
  if (request.declared_role != descriptor->role ||
      request.observation.policy != carrier_policy(request.doctrine)) {
    receipt.status = DoctrineStatus::RoleMismatch;
    return receipt;
  }
  if (!(request.observation.heads == request.expected_heads)) {
    receipt.status = DoctrineStatus::StaleHead;
    return receipt;
  }
  if (request.deadline_universe_tick != 0U &&
      request.observation.heads.universe_tick >
          request.deadline_universe_tick) {
    receipt.status = DoctrineStatus::DeadlineExpired;
    return receipt;
  }
  if (request.observation.edges.size() > policy::kMaximumObservedEdges ||
      request.observation.actors.empty() ||
      request.observation.actors.size() > policy::kMaximumObservedActors ||
      request.observation.weather.size() > policy::kMaximumObservedWeather ||
      request.observation.objectives.size() >
          policy::kMaximumObservedObjectives ||
      request.legal_intents.empty() ||
      request.legal_intents.size() > kMaximumDoctrineIntents) {
    receipt.status = DoctrineStatus::CapacityExceeded;
    return receipt;
  }
  const auto observation_bytes =
      semantic_observation_bytes(request.observation);
  if (observation_bytes > kMaximumDoctrineObservationBytes) {
    receipt.status = DoctrineStatus::CapacityExceeded;
    return receipt;
  }
  receipt.observation_bytes = static_cast<std::uint32_t>(observation_bytes);
  receipt.maximum_operation_count =
      request.observation.edges.size() + request.observation.actors.size() +
      request.observation.weather.size() +
      request.observation.objectives.size() + request.legal_intents.size();
  if (receipt.maximum_operation_count > kMaximumDoctrineWorkUnits) {
    receipt.status = DoctrineStatus::CapacityExceeded;
    return receipt;
  }
  if (request.work_budget_units == 0U ||
      request.cancellation_poll_work_units == 0U ||
      request.cancellation_poll_work_units > receipt.maximum_operation_count) {
    receipt.status = DoctrineStatus::InvalidBudget;
    return receipt;
  }
  if (request.work_budget_units < receipt.maximum_operation_count) {
    receipt.status = DoctrineStatus::BudgetExceeded;
    return receipt;
  }

  const AnchorPhaseRule *boss_rule = nullptr;
  if (request.doctrine == DoctrineIdentity::AnchorColossusSentinel) {
    if (validate_anchor_phase_graph(kAnchorPhases) != DoctrineStatus::Ready ||
        request.anchor_phase == AnchorPhase::Complete ||
        (boss_rule = phase_rule(request.anchor_phase)) == nullptr) {
      receipt.status = DoctrineStatus::InvalidRequest;
      return receipt;
    }
    if (request.anchor_phase_elapsed_ticks > boss_rule->maximum_phase_ticks) {
      receipt.status = DoctrineStatus::PhaseExpired;
      return receipt;
    }
    receipt.proposed_next_phase = boss_rule->next;
  }

  const auto poll_cancel = [&]() noexcept {
    const auto completed = receipt.operations.records_examined();
    if (completed % request.cancellation_poll_work_units != 0U) {
      return false;
    }
    ++receipt.operations.cancellation_polls;
    return request.cancel_after_work_units != UINT64_MAX &&
           completed >= request.cancel_after_work_units;
  };

  Facts facts{};
  std::uint64_t prior_edge = 0U;
  for (const auto &edge : request.observation.edges) {
    if (poll_cancel()) {
      receipt.status = DoctrineStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.observations_examined;
    const auto proof_status =
        validate_proof(edge.proof, request.observation.heads.universe_tick);
    if (proof_status != DoctrineStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (edge.edge_id == 0U || edge.edge_id <= prior_edge ||
        edge.source_node_id == 0U || edge.destination_node_id == 0U ||
        edge.source_node_id == edge.destination_node_id ||
        edge.active_axis_mask == 0U ||
        (edge.active_axis_mask & UINT16_C(0xfff0)) != 0U ||
        (edge.flags & ~kKnownEdgeFlags) != 0U) {
      receipt.status = DoctrineStatus::InvalidObservation;
      return receipt;
    }
    prior_edge = edge.edge_id;
    add_target(facts,
               {IntentTarget::Edge, edge.edge_id, 0U, edge.evidence_age_ticks,
                edge.active_axis_mask, edge.flags, 0U});
  }

  policy::StableActorId prior_actor{};
  bool have_prior_actor = false;
  bool found_observer = false;
  for (const auto &actor : request.observation.actors) {
    if (poll_cancel()) {
      receipt.status = DoctrineStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.observations_examined;
    const auto proof_status =
        validate_proof(actor.proof, request.observation.heads.universe_tick);
    if (proof_status != DoctrineStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (!nonzero(actor.actor) || actor.role < ActorRole::AlliedChampion ||
        actor.role > ActorRole::AnchorBoss || actor.relation < Relation::Self ||
        actor.relation > Relation::Neutral || actor.node_id == 0U ||
        actor.maximum_vitality_milliunits <= 0 ||
        actor.vitality_milliunits < 0 ||
        actor.vitality_milliunits > actor.maximum_vitality_milliunits ||
        actor.stability_milliunits < 0 ||
        (actor.flags & ~kKnownActorFlags) != 0U) {
      receipt.status = DoctrineStatus::InvalidObservation;
      return receipt;
    }
    if (have_prior_actor &&
        (prior_actor.universe_generation > actor.actor.universe_generation ||
         (prior_actor.universe_generation == actor.actor.universe_generation &&
          prior_actor.spawn_serial >= actor.actor.spawn_serial))) {
      receipt.status = DoctrineStatus::InvalidObservation;
      return receipt;
    }
    have_prior_actor = true;
    prior_actor = actor.actor;
    if (actor.actor == request.observation.observer) {
      if (found_observer || actor.relation != Relation::Self ||
          actor.role != observation_role(descriptor->role)) {
        receipt.status = DoctrineStatus::RoleMismatch;
        return receipt;
      }
      found_observer = true;
    } else if (actor.relation == Relation::Self) {
      receipt.status = DoctrineStatus::InvalidObservation;
      return receipt;
    }
    add_target(facts, {IntentTarget::Actor, actor.actor.spawn_serial,
                       actor.actor.universe_generation, actor.threat_units, 0U,
                       actor.flags, static_cast<std::uint8_t>(actor.relation)});
  }
  if (!found_observer) {
    receipt.status = DoctrineStatus::InvalidObservation;
    return receipt;
  }

  std::uint64_t prior_weather = 0U;
  for (const auto &weather : request.observation.weather) {
    if (poll_cancel()) {
      receipt.status = DoctrineStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.observations_examined;
    const auto proof_status =
        validate_proof(weather.proof, request.observation.heads.universe_tick);
    if (proof_status != DoctrineStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (weather.event_id == 0U || weather.event_id <= prior_weather ||
        weather.kind < policy::WeatherKind::GlassRain ||
        weather.kind > policy::WeatherKind::EchoDust ||
        weather.region_id == 0U || weather.remaining_ticks == 0U) {
      receipt.status = DoctrineStatus::InvalidObservation;
      return receipt;
    }
    prior_weather = weather.event_id;
  }

  std::uint64_t prior_objective = 0U;
  for (const auto &objective : request.observation.objectives) {
    if (poll_cancel()) {
      receipt.status = DoctrineStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.observations_examined;
    const auto proof_status = validate_proof(
        objective.proof, request.observation.heads.universe_tick);
    if (proof_status != DoctrineStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (objective.objective_id == 0U ||
        objective.objective_id <= prior_objective ||
        objective.state < ObjectiveState::Pending ||
        objective.state > ObjectiveState::Failed || objective.node_id == 0U) {
      receipt.status = DoctrineStatus::InvalidObservation;
      return receipt;
    }
    prior_objective = objective.objective_id;
    add_target(facts, {IntentTarget::Objective, objective.objective_id, 0U,
                       objective.priority_units, 0U, 0U,
                       static_cast<std::uint8_t>(objective.state)});
  }

  const LegalIntent *winner = nullptr;
  std::int64_t winner_score = std::numeric_limits<std::int64_t>::min();
  std::uint64_t prior_intent = 0U;
  for (const auto &intent : request.legal_intents) {
    if (poll_cancel()) {
      receipt.status = DoctrineStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.legal_intents_examined;
    if (!valid_intent_shape(intent) ||
        intent.issuer != request.observation.observer ||
        intent.intent_id <= prior_intent) {
      receipt.status = DoctrineStatus::InvalidLegalIntent;
      return receipt;
    }
    prior_intent = intent.intent_id;
    const auto *target = find_target(facts, intent);
    if (!target_is_legal(intent, target)) {
      receipt.status = DoctrineStatus::IllegalTarget;
      return receipt;
    }
    const auto score =
        tactical_score(*descriptor, request.anchor_phase, intent, target);
    if (winner == nullptr || score > winner_score ||
        (score == winner_score && intent.intent_id < winner->intent_id)) {
      winner = &intent;
      winner_score = score;
    }
  }

  if (winner == nullptr) {
    receipt.status = DoctrineStatus::InvalidRequest;
    return receipt;
  }
  receipt.intent = *winner;
  receipt.legal_catalog_member = true;
  receipt.deterministic_fallback_used =
      !primary_condition(request.doctrine, request.anchor_phase, *winner,
                         find_target(facts, *winner));
  Digest digest;
  digest.add(kD4DoctrinePackContractVersion);
  digest.add(static_cast<std::uint8_t>(request.doctrine));
  digest.add(request.observation.canonical_seed);
  digest.add(request.observation.heads.universe_tick);
  digest.add(request.observation.heads.topology_head);
  digest.add(request.observation.heads.actor_head);
  digest.add(request.observation.heads.objective_head);
  digest.add(static_cast<std::uint8_t>(request.anchor_phase));
  digest.add(winner->intent_id);
  digest.add(static_cast<std::uint8_t>(winner->kind));
  digest.add(winner->target_id);
  digest.add(winner->target_generation);
  receipt.decision_digest = digest.value();
  receipt.status = DoctrineStatus::Ready;
  return receipt;
}

} // namespace latticewake::ai::doctrines
