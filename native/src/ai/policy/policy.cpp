#include "ai/policy/policy.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <type_traits>

namespace latticewake::ai::policy {
namespace {

constexpr std::uint32_t kObservationMagic = UINT32_C(0x4f41574c); // LWAO in LE.
constexpr std::uint32_t kIntentMagic = UINT32_C(0x4941574c);      // LWAI in LE.
constexpr std::uint32_t kReceiptMagic = UINT32_C(0x5241574c);     // LWAR in LE.
constexpr std::uint32_t kCatalogMagic = UINT32_C(0x4341574c);     // LWAC in LE.
constexpr std::size_t kTargetTableSize = 128;
constexpr std::uint16_t kAllEdgeFlags = EdgeTraversable | EdgeTrailEvidence |
                                        EdgeSeam | EdgeDefensible |
                                        EdgeObjectiveRoute | EdgeReturnRoute;
constexpr std::uint16_t kAllActorFlags =
    ActorDefeated | ActorBleeding | ActorTelegraphVisible;

[[nodiscard]] constexpr bool nonzero(StableActorId actor) noexcept {
  return actor.universe_generation != 0 && actor.spawn_serial != 0;
}

[[nodiscard]] constexpr bool less(StableActorId left,
                                  StableActorId right) noexcept {
  return left.universe_generation < right.universe_generation ||
         (left.universe_generation == right.universe_generation &&
          left.spawn_serial < right.spawn_serial);
}

[[nodiscard]] constexpr bool valid_policy(PolicyIdentity policy) noexcept {
  const auto raw = static_cast<std::uint8_t>(policy);
  return raw >=
             static_cast<std::uint8_t>(PolicyIdentity::PathfinderRouteWarden) &&
         raw <= static_cast<std::uint8_t>(
                    PolicyIdentity::AnchorColossusGardenSentinel);
}

[[nodiscard]] constexpr bool valid_role(ActorRole role) noexcept {
  const auto raw = static_cast<std::uint8_t>(role);
  return raw >= static_cast<std::uint8_t>(ActorRole::AlliedChampion) &&
         raw <= static_cast<std::uint8_t>(ActorRole::AnchorBoss);
}

[[nodiscard]] constexpr bool valid_relation(Relation relation) noexcept {
  const auto raw = static_cast<std::uint8_t>(relation);
  return raw >= static_cast<std::uint8_t>(Relation::Self) &&
         raw <= static_cast<std::uint8_t>(Relation::Neutral);
}

[[nodiscard]] constexpr bool valid_weather(WeatherKind weather) noexcept {
  return weather == WeatherKind::GlassRain || weather == WeatherKind::EchoDust;
}

[[nodiscard]] constexpr bool
valid_objective_state(ObjectiveState state) noexcept {
  const auto raw = static_cast<std::uint8_t>(state);
  return raw >= static_cast<std::uint8_t>(ObjectiveState::Pending) &&
         raw <= static_cast<std::uint8_t>(ObjectiveState::Failed);
}

[[nodiscard]] constexpr bool valid_intent_kind(IntentKind intent) noexcept {
  const auto raw = static_cast<std::uint8_t>(intent);
  return raw >= static_cast<std::uint8_t>(IntentKind::Wait) &&
         raw <= static_cast<std::uint8_t>(IntentKind::RetreatObservedEdge);
}

[[nodiscard]] constexpr bool
valid_decision_status(DecisionStatus status) noexcept {
  return static_cast<std::uint8_t>(status) <=
         static_cast<std::uint8_t>(DecisionStatus::BudgetExceeded);
}

[[nodiscard]] constexpr bool valid_target_kind(IntentTarget target) noexcept {
  return static_cast<std::uint8_t>(target) <=
         static_cast<std::uint8_t>(IntentTarget::Objective);
}

[[nodiscard]] constexpr ActorRole role_for(PolicyIdentity policy) noexcept {
  switch (policy) {
  case PolicyIdentity::PathfinderRouteWarden:
    return ActorRole::AlliedChampion;
  case PolicyIdentity::TrailseekerEchoHunter:
    return ActorRole::TrailseekerGhost;
  case PolicyIdentity::VesperAnchorRival:
    return ActorRole::EnemyChampion;
  case PolicyIdentity::AnchorColossusGardenSentinel:
    return ActorRole::AnchorBoss;
  }
  return static_cast<ActorRole>(0);
}

[[nodiscard]] constexpr std::size_t
maximum_edges_for(PolicyIdentity policy) noexcept {
  switch (policy) {
  case PolicyIdentity::PathfinderRouteWarden:
    return 12;
  case PolicyIdentity::TrailseekerEchoHunter:
    return 32;
  case PolicyIdentity::VesperAnchorRival:
    return 10;
  case PolicyIdentity::AnchorColossusGardenSentinel:
    return 16;
  }
  return 0;
}

[[nodiscard]] constexpr bool
heads_present(const ObservationHeads &heads) noexcept {
  return heads.topology_head != 0 && heads.actor_head != 0 &&
         heads.weather_head != 0 && heads.objective_head != 0 &&
         heads.ruleset_head != 0;
}

[[nodiscard]] constexpr bool
allowed_worker_count(std::uint32_t workers) noexcept {
  return workers == 1 || workers == 2 || workers == 4;
}

[[nodiscard]] constexpr std::uint64_t mix64(std::uint64_t value) noexcept {
  value += UINT64_C(0x9e3779b97f4a7c15);
  value = (value ^ (value >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27U)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

class Digest final {
public:
  void u8(std::uint8_t value) noexcept { byte(value); }

  void u16(std::uint16_t value) noexcept {
    for (unsigned shift = 0; shift < 16; shift += 8) {
      byte(static_cast<std::uint8_t>(value >> shift));
    }
  }

  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32; shift += 8) {
      byte(static_cast<std::uint8_t>(value >> shift));
    }
  }

  void i32(std::int32_t value) noexcept {
    u32(std::bit_cast<std::uint32_t>(value));
  }

  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64; shift += 8) {
      byte(static_cast<std::uint8_t>(value >> shift));
    }
  }

  [[nodiscard]] std::uint64_t value() const noexcept { return value_; }

private:
  void byte(std::uint8_t value) noexcept {
    value_ ^= value;
    value_ *= UINT64_C(1099511628211);
  }

  std::uint64_t value_ = UINT64_C(14695981039346656037);
};

template <std::size_t Capacity> class Writer final {
public:
  explicit Writer(std::array<std::byte, Capacity> &bytes) noexcept
      : bytes_(bytes) {}

  void u8(std::uint8_t value) noexcept { append(value); }

  void u16(std::uint16_t value) noexcept {
    for (unsigned shift = 0; shift < 16; shift += 8) {
      append(static_cast<std::uint8_t>(value >> shift));
    }
  }

  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32; shift += 8) {
      append(static_cast<std::uint8_t>(value >> shift));
    }
  }

  void i32(std::int32_t value) noexcept {
    u32(std::bit_cast<std::uint32_t>(value));
  }

  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64; shift += 8) {
      append(static_cast<std::uint8_t>(value >> shift));
    }
  }

  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] bool ok() const noexcept { return ok_; }
  [[nodiscard]] std::uint64_t digest() const noexcept {
    return digest_.value();
  }

private:
  void append(std::uint8_t value) noexcept {
    if (size_ >= Capacity) {
      ok_ = false;
      return;
    }
    bytes_[size_++] = static_cast<std::byte>(value);
    digest_.u8(value);
  }

  std::array<std::byte, Capacity> &bytes_;
  Digest digest_{};
  std::size_t size_ = 0;
  bool ok_ = true;
};

template <typename Sink>
void emit_actor_id(Sink &sink, StableActorId actor) noexcept {
  sink.u64(actor.universe_generation);
  sink.u64(actor.spawn_serial);
}

template <typename Sink>
void emit_heads(Sink &sink, const ObservationHeads &heads) noexcept {
  sink.u64(heads.universe_tick);
  sink.u64(heads.topology_head);
  sink.u64(heads.actor_head);
  sink.u64(heads.weather_head);
  sink.u64(heads.objective_head);
  sink.u64(heads.ruleset_head);
}

template <typename Sink>
void emit_proof(Sink &sink, const ObservationProof &proof) noexcept {
  sink.u64(proof.instrument_id);
  sink.u64(proof.source_tick);
  sink.u64(proof.delivery_tick);
  sink.u64(proof.frame_id);
  sink.u64(proof.source_state_digest);
  sink.u32(proof.horizon_units);
  sink.u32(proof.precision_units);
  sink.u32(proof.uncertainty_units);
  sink.u32(proof.age_ticks);
  sink.u8(static_cast<std::uint8_t>(proof.access));
  sink.u8(static_cast<std::uint8_t>(proof.occlusion));
}

template <typename Sink>
void emit_edge(Sink &sink, const ObservedEdge &edge) noexcept {
  sink.u64(edge.edge_id);
  sink.u64(edge.source_node_id);
  sink.u64(edge.destination_node_id);
  sink.u32(edge.traversal_cost_units);
  sink.u32(edge.hazard_units);
  sink.u32(edge.evidence_age_ticks);
  sink.u16(edge.active_axis_mask);
  sink.u16(edge.flags);
  emit_proof(sink, edge.proof);
}

template <typename Sink>
void emit_actor(Sink &sink, const ObservedActor &actor) noexcept {
  emit_actor_id(sink, actor.actor);
  sink.u8(static_cast<std::uint8_t>(actor.role));
  sink.u8(static_cast<std::uint8_t>(actor.relation));
  sink.u64(actor.node_id);
  sink.i32(actor.vitality_milliunits);
  sink.i32(actor.maximum_vitality_milliunits);
  sink.i32(actor.stability_milliunits);
  sink.u32(actor.threat_units);
  sink.u16(actor.flags);
  emit_proof(sink, actor.proof);
}

template <typename Sink>
void emit_weather(Sink &sink, const ObservedWeather &weather) noexcept {
  sink.u64(weather.event_id);
  sink.u8(static_cast<std::uint8_t>(weather.kind));
  sink.u64(weather.region_id);
  sink.u32(weather.remaining_ticks);
  sink.u32(weather.intensity_units);
  emit_proof(sink, weather.proof);
}

template <typename Sink>
void emit_objective(Sink &sink, const ObservedObjective &objective) noexcept {
  sink.u64(objective.objective_id);
  sink.u8(static_cast<std::uint8_t>(objective.state));
  sink.u64(objective.node_id);
  sink.u32(objective.priority_units);
  emit_proof(sink, objective.proof);
}

[[nodiscard]] DecisionStatus
validate_proof(const ObservationProof &proof,
               std::uint64_t current_tick) noexcept {
  if (proof.access != ObservationAccess::AdmittedLocal) {
    return DecisionStatus::HiddenObservation;
  }
  if (proof.source_tick > proof.delivery_tick ||
      proof.delivery_tick > current_tick) {
    return DecisionStatus::FutureObservation;
  }
  const auto exact_age = current_tick - proof.source_tick;
  if (exact_age > std::numeric_limits<std::uint32_t>::max() ||
      proof.age_ticks != exact_age || proof.instrument_id == 0 ||
      proof.frame_id == 0 || proof.source_state_digest == 0 ||
      proof.horizon_units == 0 || proof.precision_units == 0 ||
      (proof.occlusion != OcclusionResult::Clear &&
       proof.occlusion != OcclusionResult::PartiallyOccluded)) {
    return DecisionStatus::InvalidObservation;
  }
  return DecisionStatus::Ready;
}

template <typename Sink>
void emit_intent_fields(Sink &sink, const LegalIntent &intent) noexcept {
  sink.u64(intent.intent_id);
  emit_actor_id(sink, intent.issuer);
  sink.u8(static_cast<std::uint8_t>(intent.kind));
  sink.u8(static_cast<std::uint8_t>(intent.target_kind));
  sink.u64(intent.target_id);
  sink.u64(intent.target_generation);
  sink.u32(intent.semantic_parameter);
}

template <typename Sink>
void emit_observation(Sink &sink, const ObservationPage &observation) noexcept {
  sink.u32(kObservationMagic);
  sink.u32(kPolicyContractVersion);
  sink.u8(static_cast<std::uint8_t>(observation.policy));
  emit_actor_id(sink, observation.observer);
  emit_heads(sink, observation.heads);
  sink.u64(observation.canonical_seed);
  sink.u32(static_cast<std::uint32_t>(observation.edges.size()));
  sink.u32(static_cast<std::uint32_t>(observation.actors.size()));
  sink.u32(static_cast<std::uint32_t>(observation.weather.size()));
  sink.u32(static_cast<std::uint32_t>(observation.objectives.size()));
  for (const auto &edge : observation.edges) {
    emit_edge(sink, edge);
  }
  for (const auto &actor : observation.actors) {
    emit_actor(sink, actor);
  }
  for (const auto &weather : observation.weather) {
    emit_weather(sink, weather);
  }
  for (const auto &objective : observation.objectives) {
    emit_objective(sink, objective);
  }
}

[[nodiscard]] constexpr bool
valid_intent_shape(const LegalIntent &intent) noexcept {
  if (intent.intent_id == 0 || !nonzero(intent.issuer) ||
      !valid_intent_kind(intent.kind) ||
      !valid_target_kind(intent.target_kind)) {
    return false;
  }
  switch (intent.kind) {
  case IntentKind::Wait:
  case IntentKind::InvokeRoutePulse:
    return intent.target_kind == IntentTarget::None && intent.target_id == 0 &&
           intent.target_generation == 0;
  case IntentKind::TraverseObservedEdge:
  case IntentKind::TrackObservedTrail:
  case IntentKind::DenyObservedSeam:
  case IntentKind::RetreatObservedEdge:
    return intent.target_kind == IntentTarget::Edge && intent.target_id != 0 &&
           intent.target_generation == 0;
  case IntentKind::ApplyCausalBandage:
  case IntentKind::StrikeObservedActor:
    return intent.target_kind == IntentTarget::Actor && intent.target_id != 0 &&
           intent.target_generation != 0;
  case IntentKind::TelegraphAnchorStrike:
  case IntentKind::GuardObservedObjective:
    return intent.target_kind == IntentTarget::Objective &&
           intent.target_id != 0 && intent.target_generation == 0;
  }
  return false;
}

[[nodiscard]] DecisionStatus
validate_observation_structure(const ObservationPage &observation) noexcept {
  if (!valid_policy(observation.policy)) {
    return DecisionStatus::UnknownPolicy;
  }
  if (!nonzero(observation.observer) || observation.canonical_seed == 0 ||
      !heads_present(observation.heads)) {
    return DecisionStatus::MissingIdentity;
  }
  if (observation.edges.size() > kMaximumObservedEdges ||
      observation.edges.size() > maximum_edges_for(observation.policy) ||
      observation.actors.empty() ||
      observation.actors.size() > kMaximumObservedActors ||
      observation.weather.size() > kMaximumObservedWeather ||
      observation.objectives.size() > kMaximumObservedObjectives) {
    return DecisionStatus::CapacityExceeded;
  }

  std::uint64_t prior_edge = 0;
  for (const auto &edge : observation.edges) {
    const auto proof_status =
        validate_proof(edge.proof, observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      return proof_status;
    }
    if (edge.edge_id == 0 || edge.edge_id <= prior_edge ||
        edge.source_node_id == 0 || edge.destination_node_id == 0 ||
        edge.source_node_id == edge.destination_node_id ||
        edge.active_axis_mask == 0 ||
        (edge.active_axis_mask & UINT16_C(0xfff0)) != 0 ||
        (edge.flags & ~kAllEdgeFlags) != 0) {
      return edge.edge_id != 0 && edge.edge_id <= prior_edge
                 ? DecisionStatus::NotStrictlyOrdered
                 : DecisionStatus::InvalidObservation;
    }
    prior_edge = edge.edge_id;
  }

  StableActorId prior_actor{};
  bool have_prior_actor = false;
  bool found_observer = false;
  for (const auto &actor : observation.actors) {
    const auto proof_status =
        validate_proof(actor.proof, observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      return proof_status;
    }
    if (!nonzero(actor.actor) || !valid_role(actor.role) ||
        !valid_relation(actor.relation) || actor.node_id == 0 ||
        actor.maximum_vitality_milliunits <= 0 ||
        actor.vitality_milliunits < 0 ||
        actor.vitality_milliunits > actor.maximum_vitality_milliunits ||
        actor.stability_milliunits < 0 ||
        (actor.flags & ~kAllActorFlags) != 0) {
      return DecisionStatus::InvalidObservation;
    }
    if (have_prior_actor && !less(prior_actor, actor.actor)) {
      return DecisionStatus::NotStrictlyOrdered;
    }
    have_prior_actor = true;
    prior_actor = actor.actor;
    if (actor.actor == observation.observer) {
      if (found_observer || actor.relation != Relation::Self) {
        return DecisionStatus::InvalidObservation;
      }
      if (actor.role != role_for(observation.policy)) {
        return DecisionStatus::ObserverRoleMismatch;
      }
      found_observer = true;
    } else if (actor.relation == Relation::Self) {
      return DecisionStatus::InvalidObservation;
    }
  }
  if (!found_observer) {
    return DecisionStatus::ObserverMissing;
  }

  std::uint64_t prior_weather = 0;
  for (const auto &weather : observation.weather) {
    const auto proof_status =
        validate_proof(weather.proof, observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      return proof_status;
    }
    if (weather.event_id == 0 || weather.event_id <= prior_weather) {
      return weather.event_id != 0 ? DecisionStatus::NotStrictlyOrdered
                                   : DecisionStatus::InvalidObservation;
    }
    if (!valid_weather(weather.kind) || weather.region_id == 0 ||
        weather.remaining_ticks == 0) {
      return DecisionStatus::InvalidObservation;
    }
    prior_weather = weather.event_id;
  }

  std::uint64_t prior_objective = 0;
  for (const auto &objective : observation.objectives) {
    const auto proof_status =
        validate_proof(objective.proof, observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      return proof_status;
    }
    if (objective.objective_id == 0 ||
        objective.objective_id <= prior_objective) {
      return objective.objective_id != 0 ? DecisionStatus::NotStrictlyOrdered
                                         : DecisionStatus::InvalidObservation;
    }
    if (!valid_objective_state(objective.state) || objective.node_id == 0) {
      return DecisionStatus::InvalidObservation;
    }
    prior_objective = objective.objective_id;
  }
  return DecisionStatus::Ready;
}

struct TargetFact final {
  bool used = false;
  IntentTarget kind = IntentTarget::None;
  std::uint64_t id = 0;
  std::uint64_t generation = 0;
  std::uint32_t metric_a = 0;
  std::uint32_t metric_b = 0;
  std::uint16_t flags = 0;
  std::uint8_t relation_or_state = 0;
};

class TargetTable final {
public:
  void insert(TargetFact fact) noexcept {
    auto slot = hash(fact.kind, fact.id, fact.generation);
    for (std::size_t probe = 0; probe < table_.size(); ++probe) {
      auto &candidate = table_[(slot + probe) & (table_.size() - 1U)];
      if (!candidate.used) {
        candidate = fact;
        candidate.used = true;
        return;
      }
    }
  }

  [[nodiscard]] const TargetFact *
  find(IntentTarget kind, std::uint64_t id,
       std::uint64_t generation) const noexcept {
    const auto slot = hash(kind, id, generation);
    for (std::size_t probe = 0; probe < table_.size(); ++probe) {
      const auto &candidate = table_[(slot + probe) & (table_.size() - 1U)];
      if (!candidate.used) {
        return nullptr;
      }
      if (candidate.kind == kind && candidate.id == id &&
          candidate.generation == generation) {
        return &candidate;
      }
    }
    return nullptr;
  }

private:
  [[nodiscard]] static std::size_t hash(IntentTarget kind, std::uint64_t id,
                                        std::uint64_t generation) noexcept {
    return static_cast<std::size_t>(
               mix64(id ^ std::rotl(generation, 17) ^
                     (static_cast<std::uint64_t>(kind) << 56U))) &
           (kTargetTableSize - 1U);
  }

  static_assert((kTargetTableSize & (kTargetTableSize - 1U)) == 0);
  std::array<TargetFact, kTargetTableSize> table_{};
};

struct TacticalSummary final {
  bool glass_rain = false;
  bool echo_dust = false;
  bool self_bleeding = false;
  bool self_low_vitality = false;
  bool any_hazard = false;
};

[[nodiscard]] bool legal_target(const LegalIntent &intent,
                                const TargetFact *target) noexcept {
  switch (intent.kind) {
  case IntentKind::Wait:
  case IntentKind::InvokeRoutePulse:
    return target == nullptr;
  case IntentKind::TraverseObservedEdge:
  case IntentKind::RetreatObservedEdge:
    return target != nullptr && (target->flags & EdgeTraversable) != 0;
  case IntentKind::TrackObservedTrail:
    return target != nullptr && (target->flags & EdgeTrailEvidence) != 0 &&
           (target->flags & EdgeTraversable) != 0;
  case IntentKind::DenyObservedSeam:
    return target != nullptr && (target->flags & EdgeSeam) != 0;
  case IntentKind::ApplyCausalBandage:
    return target != nullptr &&
           target->relation_or_state !=
               static_cast<std::uint8_t>(Relation::Hostile) &&
           (target->flags & ActorDefeated) == 0;
  case IntentKind::StrikeObservedActor:
    return target != nullptr &&
           target->relation_or_state ==
               static_cast<std::uint8_t>(Relation::Hostile) &&
           (target->flags & ActorDefeated) == 0;
  case IntentKind::TelegraphAnchorStrike:
  case IntentKind::GuardObservedObjective:
    return target != nullptr &&
           (target->relation_or_state ==
                static_cast<std::uint8_t>(ObjectiveState::Pending) ||
            target->relation_or_state ==
                static_cast<std::uint8_t>(ObjectiveState::Active));
  }
  return false;
}

[[nodiscard]] std::int64_t
score_pathfinder(const LegalIntent &intent, const TargetFact *target,
                 const TacticalSummary &summary) noexcept {
  switch (intent.kind) {
  case IntentKind::ApplyCausalBandage:
    return INT64_C(10000) +
           (((target->flags & ActorBleeding) != 0) ? INT64_C(2000) : 0) +
           static_cast<std::int64_t>(target->metric_b);
  case IntentKind::InvokeRoutePulse:
    return (summary.any_hazard || summary.glass_rain || summary.echo_dust)
               ? 11500
               : 7000;
  case IntentKind::GuardObservedObjective:
    return 8000 + static_cast<std::int64_t>(target->metric_a);
  case IntentKind::TraverseObservedEdge:
    return 6000 + (((target->flags & EdgeObjectiveRoute) != 0) ? 1500 : 0) -
           std::min<std::uint32_t>(target->metric_a, 1000);
  case IntentKind::StrikeObservedActor:
    return 4500 + static_cast<std::int64_t>(target->metric_a);
  case IntentKind::RetreatObservedEdge:
    return 3500 + (((target->flags & EdgeReturnRoute) != 0) ? 1000 : 0);
  case IntentKind::Wait:
    return 100;
  default:
    return 500;
  }
}

[[nodiscard]] std::int64_t
score_trailseeker(const LegalIntent &intent, const TargetFact *target,
                  const TacticalSummary &summary) noexcept {
  switch (intent.kind) {
  case IntentKind::TrackObservedTrail:
    return 13000 - std::min<std::uint32_t>(target->metric_b, 2000) +
           (summary.echo_dust ? 250 : 0);
  case IntentKind::StrikeObservedActor:
    return 9000 + static_cast<std::int64_t>(target->metric_a) +
           (((target->flags & ActorBleeding) != 0) ? 2500 : 0);
  case IntentKind::TelegraphAnchorStrike:
    // Counterfold's disclosed ambush is a tell, not an invented movement.
    // Keep it below trail pursuit while making it a real legal choice when
    // the canonical ghost-resident bridge exposes only this action.
    return 7000 + static_cast<std::int64_t>(target->metric_a) +
           (((target->flags & ActorTelegraphVisible) != 0) ? 500 : 0);
  case IntentKind::TraverseObservedEdge:
    return 7000 + (((target->flags & EdgeTrailEvidence) != 0) ? 2500 : 0);
  case IntentKind::DenyObservedSeam:
    return 4000;
  case IntentKind::Wait:
    return 100;
  default:
    return 500;
  }
}

[[nodiscard]] std::int64_t
score_vesper(const LegalIntent &intent, const TargetFact *target,
             const TacticalSummary &summary) noexcept {
  switch (intent.kind) {
  case IntentKind::RetreatObservedEdge:
    return (summary.self_low_vitality ? 13500 : 4500) +
           (((target->flags & EdgeDefensible) != 0) ? 1000 : 0);
  case IntentKind::DenyObservedSeam:
    return 12500 + (((target->flags & EdgeDefensible) != 0) ? 500 : 0);
  case IntentKind::GuardObservedObjective:
    return 10000 + static_cast<std::int64_t>(target->metric_a);
  case IntentKind::StrikeObservedActor:
    return 8000 + static_cast<std::int64_t>(target->metric_a);
  case IntentKind::TraverseObservedEdge:
    return 6500 + (((target->flags & EdgeDefensible) != 0) ? 1500 : 0);
  case IntentKind::Wait:
    return 100;
  default:
    return 500;
  }
}

[[nodiscard]] std::int64_t
score_colossus(const LegalIntent &intent, const TargetFact *target,
               const TacticalSummary &, std::uint64_t universe_tick) noexcept {
  const auto phase = (universe_tick / UINT64_C(120)) % UINT64_C(3);
  switch (intent.kind) {
  case IntentKind::TelegraphAnchorStrike:
    return (phase == 0 ? 15000 : 8500) +
           static_cast<std::int64_t>(target->metric_a);
  case IntentKind::GuardObservedObjective:
    return (phase == 1 ? 15000 : 9000) +
           static_cast<std::int64_t>(target->metric_a);
  case IntentKind::StrikeObservedActor:
    return (phase == 2 ? 15000 : 8000) +
           static_cast<std::int64_t>(target->metric_a);
  case IntentKind::DenyObservedSeam:
    return 7500;
  case IntentKind::Wait:
    return 100;
  default:
    return 500;
  }
}

[[nodiscard]] std::int64_t score(const LegalIntent &intent,
                                 const TargetFact *target,
                                 const TacticalSummary &summary,
                                 PolicyIdentity policy,
                                 std::uint64_t universe_tick) noexcept {
  switch (policy) {
  case PolicyIdentity::PathfinderRouteWarden:
    return score_pathfinder(intent, target, summary);
  case PolicyIdentity::TrailseekerEchoHunter:
    return score_trailseeker(intent, target, summary);
  case PolicyIdentity::VesperAnchorRival:
    return score_vesper(intent, target, summary);
  case PolicyIdentity::AnchorColossusGardenSentinel:
    return score_colossus(intent, target, summary, universe_tick);
  }
  return std::numeric_limits<std::int64_t>::min();
}

[[nodiscard]] constexpr std::uint64_t
maximum_operations(const PolicyRequest &request) noexcept {
  return static_cast<std::uint64_t>(request.observation.edges.size()) +
         static_cast<std::uint64_t>(request.observation.actors.size()) +
         static_cast<std::uint64_t>(request.observation.weather.size()) +
         static_cast<std::uint64_t>(request.observation.objectives.size()) +
         static_cast<std::uint64_t>(request.legal_intents.size());
}

[[nodiscard]] std::uint64_t intent_digest(const LegalIntent &intent) noexcept {
  Digest digest;
  digest.u32(kIntentMagic);
  digest.u32(kPolicyContractVersion);
  emit_intent_fields(digest, intent);
  return digest.value();
}

[[nodiscard]] std::uint64_t output_contract_digest() noexcept {
  Digest digest;
  digest.u32(kPolicyContractVersion);
  digest.u32(kIntentMagic);
  digest.u32(kReceiptMagic);
  digest.u8(static_cast<std::uint8_t>(IntentKind::RetreatObservedEdge));
  return digest.value();
}

[[nodiscard]] bool checked_add(std::uint64_t left, std::uint64_t right,
                               std::uint64_t &result) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    return false;
  }
  result = left + right;
  return true;
}

template <typename Value>
[[nodiscard]] bool checked_bytes(std::size_t count,
                                 std::uint64_t &result) noexcept {
  if (count > std::numeric_limits<std::uint64_t>::max() / sizeof(Value)) {
    return false;
  }
  result = static_cast<std::uint64_t>(count) * sizeof(Value);
  return true;
}

} // namespace

PolicyDescriptor describe_policy(PolicyIdentity identity) noexcept {
  switch (identity) {
  case PolicyIdentity::PathfinderRouteWarden:
    return {identity, ActorRole::AlliedChampion, "champion.pathfinder",
            "route-warden-rescue-before-glory"};
  case PolicyIdentity::TrailseekerEchoHunter:
    return {identity, ActorRole::TrailseekerGhost, "ghost.trailseeker",
            "echo-debt-hunter-follows-disclosed-trails"};
  case PolicyIdentity::VesperAnchorRival:
    return {identity, ActorRole::EnemyChampion, "champion.rival.vesper",
            "anchor-rival-denies-uncertain-seams"};
  case PolicyIdentity::AnchorColossusGardenSentinel:
    return {identity, ActorRole::AnchorBoss, "boss.anchor-colossus",
            "inherited-sentinel-telegraphs-anchor-phases"};
  }
  return {identity, static_cast<ActorRole>(0), {}, {}};
}

DecisionReceipt decide_scalar(const PolicyRequest &request) noexcept {
  DecisionReceipt receipt{};
  receipt.policy = request.observation.policy;
  receipt.observer = request.observation.observer;
  receipt.heads = request.observation.heads;
  receipt.logical_worker_count = request.logical_worker_count;
  receipt.scalar_cpu_reference = true;

  if (!valid_policy(request.observation.policy)) {
    receipt.status = DecisionStatus::UnknownPolicy;
    return receipt;
  }
  if (!allowed_worker_count(request.logical_worker_count)) {
    receipt.status = DecisionStatus::InvalidWorkerCount;
    return receipt;
  }
  if (request.observation.edges.size() > kMaximumObservedEdges ||
      request.observation.edges.size() >
          maximum_edges_for(request.observation.policy) ||
      request.observation.actors.empty() ||
      request.observation.actors.size() > kMaximumObservedActors ||
      request.observation.weather.size() > kMaximumObservedWeather ||
      request.observation.objectives.size() > kMaximumObservedObjectives ||
      request.legal_intents.empty() ||
      request.legal_intents.size() > kMaximumLegalIntents) {
    receipt.status = DecisionStatus::CapacityExceeded;
    return receipt;
  }
  if (!nonzero(request.observation.observer) ||
      request.observation.canonical_seed == 0 ||
      !heads_present(request.observation.heads)) {
    receipt.status = DecisionStatus::MissingIdentity;
    return receipt;
  }
  if (request.observation.heads != request.expected_heads) {
    receipt.status = DecisionStatus::StaleHead;
    return receipt;
  }
  if (request.deadline_universe_tick != 0 &&
      request.observation.heads.universe_tick >
          request.deadline_universe_tick) {
    receipt.status = DecisionStatus::DeadlineExpired;
    return receipt;
  }

  receipt.maximum_operation_count = maximum_operations(request);
  if (request.work_budget_units == 0 ||
      request.cancellation_poll_work_units == 0 ||
      request.cancellation_poll_work_units > receipt.maximum_operation_count) {
    receipt.status = DecisionStatus::InvalidBudget;
    return receipt;
  }
  if (request.work_budget_units < receipt.maximum_operation_count) {
    receipt.status = DecisionStatus::BudgetExceeded;
    return receipt;
  }

  const auto poll_cancel = [&]() noexcept {
    const auto completed = receipt.operations.records_examined();
    if (completed % request.cancellation_poll_work_units != 0) {
      return false;
    }
    ++receipt.operations.cancellation_polls;
    return request.cancel_after_work_units != UINT64_MAX &&
           completed >= request.cancel_after_work_units;
  };

  Digest observation_digest;
  observation_digest.u32(kObservationMagic);
  observation_digest.u32(kPolicyContractVersion);
  observation_digest.u8(static_cast<std::uint8_t>(request.observation.policy));
  emit_actor_id(observation_digest, request.observation.observer);
  emit_heads(observation_digest, request.observation.heads);
  observation_digest.u64(request.observation.canonical_seed);
  observation_digest.u32(
      static_cast<std::uint32_t>(request.observation.edges.size()));
  observation_digest.u32(
      static_cast<std::uint32_t>(request.observation.actors.size()));
  observation_digest.u32(
      static_cast<std::uint32_t>(request.observation.weather.size()));
  observation_digest.u32(
      static_cast<std::uint32_t>(request.observation.objectives.size()));

  TargetTable targets;
  TacticalSummary summary{};
  std::uint64_t prior_edge = 0;
  for (const auto &edge : request.observation.edges) {
    if (poll_cancel()) {
      receipt.status = DecisionStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.edges_examined;
    const auto proof_status =
        validate_proof(edge.proof, request.observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (edge.edge_id == 0 || edge.edge_id <= prior_edge) {
      receipt.status = edge.edge_id != 0 ? DecisionStatus::NotStrictlyOrdered
                                         : DecisionStatus::InvalidObservation;
      return receipt;
    }
    if (edge.source_node_id == 0 || edge.destination_node_id == 0 ||
        edge.source_node_id == edge.destination_node_id ||
        edge.active_axis_mask == 0 ||
        (edge.active_axis_mask & UINT16_C(0xfff0)) != 0 ||
        (edge.flags & ~kAllEdgeFlags) != 0) {
      receipt.status = DecisionStatus::InvalidObservation;
      return receipt;
    }
    prior_edge = edge.edge_id;
    summary.any_hazard = summary.any_hazard || edge.hazard_units != 0;
    targets.insert({true, IntentTarget::Edge, edge.edge_id, 0,
                    edge.traversal_cost_units, edge.evidence_age_ticks,
                    edge.flags, 0});
    emit_edge(observation_digest, edge);
  }

  StableActorId prior_actor{};
  bool have_prior_actor = false;
  bool found_observer = false;
  for (const auto &actor : request.observation.actors) {
    if (poll_cancel()) {
      receipt.status = DecisionStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.actors_examined;
    const auto proof_status =
        validate_proof(actor.proof, request.observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (!nonzero(actor.actor) || !valid_role(actor.role) ||
        !valid_relation(actor.relation) || actor.node_id == 0 ||
        actor.maximum_vitality_milliunits <= 0 ||
        actor.vitality_milliunits < 0 ||
        actor.vitality_milliunits > actor.maximum_vitality_milliunits ||
        actor.stability_milliunits < 0 ||
        (actor.flags & ~kAllActorFlags) != 0) {
      receipt.status = DecisionStatus::InvalidObservation;
      return receipt;
    }
    if (have_prior_actor && !less(prior_actor, actor.actor)) {
      receipt.status = DecisionStatus::NotStrictlyOrdered;
      return receipt;
    }
    have_prior_actor = true;
    prior_actor = actor.actor;
    if (actor.actor == request.observation.observer) {
      if (found_observer || actor.relation != Relation::Self) {
        receipt.status = DecisionStatus::InvalidObservation;
        return receipt;
      }
      if (actor.role != role_for(request.observation.policy)) {
        receipt.status = DecisionStatus::ObserverRoleMismatch;
        return receipt;
      }
      found_observer = true;
      summary.self_bleeding = (actor.flags & ActorBleeding) != 0;
      summary.self_low_vitality =
          static_cast<std::int64_t>(actor.vitality_milliunits) * 4 <
          actor.maximum_vitality_milliunits;
    } else if (actor.relation == Relation::Self) {
      receipt.status = DecisionStatus::InvalidObservation;
      return receipt;
    }
    const auto missing_vitality = static_cast<std::uint32_t>(
        actor.maximum_vitality_milliunits - actor.vitality_milliunits);
    targets.insert({true, IntentTarget::Actor, actor.actor.spawn_serial,
                    actor.actor.universe_generation, actor.threat_units,
                    missing_vitality, actor.flags,
                    static_cast<std::uint8_t>(actor.relation)});
    emit_actor(observation_digest, actor);
  }
  if (!found_observer) {
    receipt.status = DecisionStatus::ObserverMissing;
    return receipt;
  }

  std::uint64_t prior_weather = 0;
  for (const auto &weather : request.observation.weather) {
    if (poll_cancel()) {
      receipt.status = DecisionStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.weather_examined;
    const auto proof_status =
        validate_proof(weather.proof, request.observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (weather.event_id == 0 || weather.event_id <= prior_weather) {
      receipt.status = weather.event_id != 0
                           ? DecisionStatus::NotStrictlyOrdered
                           : DecisionStatus::InvalidObservation;
      return receipt;
    }
    if (!valid_weather(weather.kind) || weather.region_id == 0 ||
        weather.remaining_ticks == 0) {
      receipt.status = DecisionStatus::InvalidObservation;
      return receipt;
    }
    prior_weather = weather.event_id;
    summary.glass_rain =
        summary.glass_rain || weather.kind == WeatherKind::GlassRain;
    summary.echo_dust =
        summary.echo_dust || weather.kind == WeatherKind::EchoDust;
    emit_weather(observation_digest, weather);
  }

  std::uint64_t prior_objective = 0;
  for (const auto &objective : request.observation.objectives) {
    if (poll_cancel()) {
      receipt.status = DecisionStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.objectives_examined;
    const auto proof_status = validate_proof(
        objective.proof, request.observation.heads.universe_tick);
    if (proof_status != DecisionStatus::Ready) {
      receipt.status = proof_status;
      return receipt;
    }
    if (objective.objective_id == 0 ||
        objective.objective_id <= prior_objective) {
      receipt.status = objective.objective_id != 0
                           ? DecisionStatus::NotStrictlyOrdered
                           : DecisionStatus::InvalidObservation;
      return receipt;
    }
    if (!valid_objective_state(objective.state) || objective.node_id == 0) {
      receipt.status = DecisionStatus::InvalidObservation;
      return receipt;
    }
    prior_objective = objective.objective_id;
    targets.insert({true, IntentTarget::Objective, objective.objective_id, 0,
                    objective.priority_units, 0, 0,
                    static_cast<std::uint8_t>(objective.state)});
    emit_objective(observation_digest, objective);
  }
  receipt.observation_digest = observation_digest.value();

  receipt.decision_seed =
      mix64(request.observation.canonical_seed ^
            std::rotl(request.observation.observer.universe_generation, 7) ^
            std::rotl(request.observation.observer.spawn_serial, 29) ^
            request.observation.heads.universe_tick ^
            (static_cast<std::uint64_t>(request.observation.policy) << 56U));

  Digest catalog_digest;
  catalog_digest.u32(kCatalogMagic);
  catalog_digest.u32(kPolicyContractVersion);
  catalog_digest.u32(static_cast<std::uint32_t>(request.legal_intents.size()));

  std::uint64_t prior_intent = 0;
  bool have_winner = false;
  std::int64_t best_score = std::numeric_limits<std::int64_t>::min();
  std::uint64_t best_tie = std::numeric_limits<std::uint64_t>::max();
  LegalIntent winning_intent{};
  for (const auto &intent : request.legal_intents) {
    if (poll_cancel()) {
      receipt.status = DecisionStatus::Cancelled;
      return receipt;
    }
    ++receipt.operations.legal_intents_examined;
    if (!valid_intent_shape(intent) ||
        intent.issuer != request.observation.observer) {
      receipt.status = DecisionStatus::InvalidLegalIntent;
      return receipt;
    }
    if (intent.intent_id <= prior_intent) {
      receipt.status = DecisionStatus::NotStrictlyOrdered;
      return receipt;
    }
    prior_intent = intent.intent_id;
    const auto *target =
        intent.target_kind == IntentTarget::None
            ? nullptr
            : targets.find(intent.target_kind, intent.target_id,
                           intent.target_generation);
    if (!legal_target(intent, target)) {
      receipt.status = DecisionStatus::IllegalTarget;
      return receipt;
    }
    emit_intent_fields(catalog_digest, intent);
    const auto candidate_score =
        score(intent, target, summary, request.observation.policy,
              request.observation.heads.universe_tick);
    const auto tie = mix64(receipt.decision_seed ^ intent.intent_id);
    if (!have_winner || candidate_score > best_score ||
        (candidate_score == best_score &&
         (tie < best_tie ||
          (tie == best_tie && intent.intent_id < winning_intent.intent_id)))) {
      winning_intent = intent;
      best_score = candidate_score;
      best_tie = tie;
      have_winner = true;
    }
  }

  if (!have_winner) {
    receipt.status = DecisionStatus::InvalidRequest;
    return receipt;
  }
  receipt.legal_catalog_digest = catalog_digest.value();
  receipt.intent = winning_intent;
  receipt.intent_digest = intent_digest(receipt.intent);
  receipt.winning_tie_break = best_tie;
  receipt.legal_catalog_member = true;
  receipt.status = DecisionStatus::Ready;
  return receipt;
}

EncodingReceipt encode_observation_le(const ObservationPage &observation,
                                      std::span<std::byte> output) noexcept {
  const auto validation = validate_observation_structure(observation);
  if (validation != DecisionStatus::Ready) {
    return {validation == DecisionStatus::CapacityExceeded
                ? EncodingStatus::CapacityExceeded
                : EncodingStatus::InvalidValue,
            0, 0};
  }
  std::array<std::byte, kMaximumCanonicalObservationBytes> scratch{};
  Writer writer(scratch);
  emit_observation(writer, observation);
  if (!writer.ok()) {
    return {EncodingStatus::CapacityExceeded, 0, 0};
  }
  if (output.size() < writer.size()) {
    return {EncodingStatus::BufferTooSmall, 0, 0};
  }
  std::copy_n(scratch.begin(), writer.size(), output.begin());
  return {EncodingStatus::Ready, writer.size(), writer.digest()};
}

EncodingReceipt encode_intent_le(const LegalIntent &intent,
                                 std::span<std::byte> output) noexcept {
  if (!valid_intent_shape(intent)) {
    return {EncodingStatus::InvalidValue, 0, 0};
  }
  std::array<std::byte, kMaximumCanonicalIntentBytes> scratch{};
  Writer writer(scratch);
  writer.u32(kIntentMagic);
  writer.u32(kPolicyContractVersion);
  emit_intent_fields(writer, intent);
  if (!writer.ok()) {
    return {EncodingStatus::CapacityExceeded, 0, 0};
  }
  if (output.size() < writer.size()) {
    return {EncodingStatus::BufferTooSmall, 0, 0};
  }
  std::copy_n(scratch.begin(), writer.size(), output.begin());
  return {EncodingStatus::Ready, writer.size(), writer.digest()};
}

EncodingReceipt
encode_decision_receipt_le(const DecisionReceipt &receipt,
                           std::span<std::byte> output) noexcept {
  if (!valid_decision_status(receipt.status) || !valid_policy(receipt.policy) ||
      !nonzero(receipt.observer) || !heads_present(receipt.heads)) {
    return {EncodingStatus::InvalidValue, 0, 0};
  }
  if (receipt.status == DecisionStatus::Ready &&
      (!receipt.scalar_cpu_reference || !receipt.legal_catalog_member ||
       !valid_intent_shape(receipt.intent) || receipt.intent_digest == 0 ||
       receipt.observation_digest == 0 || receipt.legal_catalog_digest == 0)) {
    return {EncodingStatus::InvalidValue, 0, 0};
  }
  std::array<std::byte, kMaximumCanonicalReceiptBytes> scratch{};
  Writer writer(scratch);
  writer.u32(kReceiptMagic);
  writer.u32(kPolicyContractVersion);
  writer.u8(static_cast<std::uint8_t>(receipt.status));
  writer.u8(static_cast<std::uint8_t>(receipt.policy));
  emit_actor_id(writer, receipt.observer);
  emit_heads(writer, receipt.heads);
  writer.u64(receipt.observation_digest);
  writer.u64(receipt.legal_catalog_digest);
  writer.u64(receipt.intent_digest);
  writer.u64(receipt.decision_seed);
  writer.u64(receipt.winning_tie_break);
  writer.u64(receipt.maximum_operation_count);
  writer.u32(receipt.logical_worker_count);
  emit_intent_fields(writer, receipt.intent);
  writer.u8(receipt.scalar_cpu_reference ? 1 : 0);
  writer.u8(receipt.legal_catalog_member ? 1 : 0);
  writer.u64(receipt.operations.edges_examined);
  writer.u64(receipt.operations.actors_examined);
  writer.u64(receipt.operations.weather_examined);
  writer.u64(receipt.operations.objectives_examined);
  writer.u64(receipt.operations.legal_intents_examined);
  writer.u64(receipt.operations.cancellation_polls);
  if (!writer.ok()) {
    return {EncodingStatus::CapacityExceeded, 0, 0};
  }
  if (output.size() < writer.size()) {
    return {EncodingStatus::BufferTooSmall, 0, 0};
  }
  std::copy_n(scratch.begin(), writer.size(), output.begin());
  return {EncodingStatus::Ready, writer.size(), writer.digest()};
}

PolicyJobPlan
make_policy_job_plan(const PolicyRequest &policy_request,
                     const PolicyJobRequest &job_request) noexcept {
  PolicyJobPlan plan{};
  const auto operations = maximum_operations(policy_request);
  if (job_request.job_id == 0 || job_request.submission_sequence == 0 ||
      job_request.input_digest == 0 || operations == 0 ||
      !allowed_worker_count(policy_request.logical_worker_count) ||
      policy_request.work_budget_units < operations ||
      policy_request.cancellation_poll_work_units == 0 ||
      policy_request.cancellation_poll_work_units > operations ||
      job_request.candidate_count == 0 ||
      job_request.candidate_count > hpc::kMaximumCandidates) {
    return plan;
  }
  if (policy_request.observation.edges.size() > kMaximumObservedEdges ||
      policy_request.observation.actors.size() > kMaximumObservedActors ||
      policy_request.observation.weather.size() > kMaximumObservedWeather ||
      policy_request.observation.objectives.size() >
          kMaximumObservedObjectives ||
      policy_request.legal_intents.size() > kMaximumLegalIntents ||
      operations > std::numeric_limits<std::uint32_t>::max()) {
    plan.status = PolicyJobStatus::CapacityExceeded;
    return plan;
  }
  if (job_request.scalar_fallback.id != hpc::ExecutorId::ScalarCpu ||
      job_request.scalar_fallback.generation == 0) {
    plan.status = PolicyJobStatus::MissingCpuFallback;
    return plan;
  }

  std::uint64_t edge_bytes = 0;
  std::uint64_t actor_bytes = 0;
  std::uint64_t weather_bytes = 0;
  std::uint64_t objective_bytes = 0;
  std::uint64_t intent_bytes = 0;
  if (!checked_bytes<ObservedEdge>(policy_request.observation.edges.size(),
                                   edge_bytes) ||
      !checked_bytes<ObservedActor>(policy_request.observation.actors.size(),
                                    actor_bytes) ||
      !checked_bytes<ObservedWeather>(policy_request.observation.weather.size(),
                                      weather_bytes) ||
      !checked_bytes<ObservedObjective>(
          policy_request.observation.objectives.size(), objective_bytes) ||
      !checked_bytes<LegalIntent>(policy_request.legal_intents.size(),
                                  intent_bytes)) {
    plan.status = PolicyJobStatus::CapacityExceeded;
    return plan;
  }
  std::uint64_t input_bytes = sizeof(PolicyRequest);
  if (!checked_add(input_bytes, edge_bytes, input_bytes) ||
      !checked_add(input_bytes, actor_bytes, input_bytes) ||
      !checked_add(input_bytes, weather_bytes, input_bytes) ||
      !checked_add(input_bytes, objective_bytes, input_bytes) ||
      !checked_add(input_bytes, intent_bytes, input_bytes)) {
    plan.status = PolicyJobStatus::CapacityExceeded;
    return plan;
  }

  hpc::ResourceVector resources{};
  resources.set(hpc::ResourceKind::CpuSlots, 1);
  resources.set(hpc::ResourceKind::NativeThreads, 1);
  resources.set(hpc::ResourceKind::InputBytes, input_bytes);
  resources.set(hpc::ResourceKind::OutputBytes,
                sizeof(LegalIntent) + sizeof(DecisionReceipt));
  resources.set(hpc::ResourceKind::ScratchBytes, kScalarScratchBytes);
  resources.set(hpc::ResourceKind::ControlBytes,
                sizeof(PolicyRequest) + sizeof(PolicyJobRequest));

  const auto work_units = static_cast<std::uint32_t>(operations);
  const auto maximum_batch = std::max<std::uint32_t>(1, work_units);
  plan.descriptor = {
      .id = job_request.job_id,
      .workload = hpc::WorkloadKind::AiInference,
      .service_class = hpc::ServiceClass::Simulation,
      .fair_lane = 0,
      .fair_weight = 1,
      .submission_sequence = job_request.submission_sequence,
      .deadline_tick = job_request.deadline_universe_tick,
      .expected_duration_ns = std::max<std::uint64_t>(1, operations),
      .reproducibility_key =
          mix64(policy_request.observation.canonical_seed ^
                policy_request.observation.heads.ruleset_head),
      .input_digest = job_request.input_digest,
      .output_contract_digest = output_contract_digest(),
      .work_units = work_units,
      .maximum_batch_units = maximum_batch,
      .cancellation_poll_units = std::min<std::uint32_t>(
          policy_request.cancellation_poll_work_units, maximum_batch),
      .output_admission = hpc::OutputAdmission::DerivedConsumer,
      .resources = resources,
      .candidates = job_request.candidates,
      .candidate_count = job_request.candidate_count,
      .scalar_fallback = job_request.scalar_fallback,
  };
  plan.maximum_operation_count = operations;
  plan.status = PolicyJobStatus::Ready;
  return plan;
}

SpirvPolicyStatus validate_spirv_policy_candidate(
    const SpirvPolicyModuleMetadata &metadata,
    std::uint64_t expected_scalar_reference_digest,
    std::size_t observed_edge_count, std::size_t observed_actor_count,
    std::size_t legal_intent_count, hpc::ExecutorRef scalar_fallback) noexcept {
  if (expected_scalar_reference_digest == 0 ||
      scalar_fallback.id != hpc::ExecutorId::ScalarCpu ||
      scalar_fallback.generation == 0) {
    return SpirvPolicyStatus::MissingCpuFallback;
  }
  if (metadata.interface_version != kPolicySpirvInterfaceVersion ||
      metadata.policy_contract_version != kPolicyContractVersion ||
      metadata.scheduler_contract_version != hpc::kSchedulerContractVersion ||
      metadata.spirv_version == 0) {
    return SpirvPolicyStatus::UnsupportedContract;
  }
  if (!metadata.module_present || metadata.module_digest == 0 ||
      metadata.interface_digest == 0 ||
      metadata.device_capability_digest == 0 ||
      metadata.driver_version_digest == 0) {
    return SpirvPolicyStatus::MissingModule;
  }
  if (!metadata.portable_integer_kernel || !metadata.bounds_checked ||
      !metadata.admitted_observations_only ||
      !metadata.legal_intent_output_only || !metadata.deterministic_tie_break ||
      metadata.local_size_x == 0 || metadata.local_size_x > 256) {
    return SpirvPolicyStatus::CapabilityOnly;
  }
  if (observed_edge_count > kMaximumObservedEdges ||
      observed_actor_count > kMaximumObservedActors ||
      legal_intent_count > kMaximumLegalIntents ||
      observed_edge_count > metadata.maximum_edges ||
      observed_actor_count > metadata.maximum_actors ||
      legal_intent_count > metadata.maximum_legal_intents) {
    return SpirvPolicyStatus::CapacityExceeded;
  }
  if (metadata.scalar_reference_digest != expected_scalar_reference_digest ||
      metadata.parity_evidence_digest == 0 ||
      !metadata.worker_count_parity_tested) {
    return SpirvPolicyStatus::MissingParity;
  }
  std::uint64_t component_total = metadata.compile_warmup_ns;
  if (metadata.measurement_digest == 0 || metadata.compile_warmup_ns == 0 ||
      metadata.upload_ns == 0 || metadata.dispatch_ns == 0 ||
      metadata.synchronization_ns == 0 || metadata.readback_ns == 0 ||
      metadata.total_path_p95_ns == 0 || metadata.scalar_path_p95_ns == 0 ||
      metadata.peak_device_bytes == 0 ||
      !metadata.device_loss_cpu_fallback_tested ||
      !checked_add(component_total, metadata.upload_ns, component_total) ||
      !checked_add(component_total, metadata.dispatch_ns, component_total) ||
      !checked_add(component_total, metadata.synchronization_ns,
                   component_total) ||
      !checked_add(component_total, metadata.readback_ns, component_total) ||
      metadata.total_path_p95_ns < component_total) {
    return SpirvPolicyStatus::MissingMeasurement;
  }
  if (metadata.total_path_p95_ns >= metadata.scalar_path_p95_ns) {
    return SpirvPolicyStatus::NoMeasuredBenefit;
  }
  return SpirvPolicyStatus::MetadataAdmissible;
}

static_assert(std::is_trivially_copyable_v<LegalIntent>);
static_assert(std::is_trivially_copyable_v<DecisionReceipt>);
static_assert(sizeof(TargetTable) <= kScalarScratchBytes);

} // namespace latticewake::ai::policy
