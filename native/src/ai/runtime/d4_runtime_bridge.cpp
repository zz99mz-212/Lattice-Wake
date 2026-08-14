#include "ai/runtime/d4_runtime_bridge.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <type_traits>

namespace latticewake::ai::runtime {
namespace {

constexpr std::uint32_t kReceiptMagic = UINT32_C(0x5452574c); // LWRT in LE.
constexpr auto kRequiredContentSemantics =
    content::catalog::Semantic::BoundedAiAndFallback |
    content::catalog::Semantic::LegalIntentBoundary;

struct IdentitySpec final {
  D4RuntimeIdentity identity;
  content::catalog::EntryCategory category;
  policy::PolicyIdentity policy;
  std::string_view content_id;
};

constexpr std::array<IdentitySpec, 4> kIdentitySpecs{{
    {D4RuntimeIdentity::PlayerChampion,
     content::catalog::EntryCategory::Champion,
     policy::PolicyIdentity::PathfinderRouteWarden, "champion.pathfinder"},
    {D4RuntimeIdentity::ResidentGhost,
     content::catalog::EntryCategory::Ghost,
     policy::PolicyIdentity::TrailseekerEchoHunter, "ghost.counterfold"},
    {D4RuntimeIdentity::EnemyChampion,
     content::catalog::EntryCategory::Champion,
     policy::PolicyIdentity::VesperAnchorRival,
     "champion.enemy.prism-herald"},
    {D4RuntimeIdentity::AnchorBoss, content::catalog::EntryCategory::Boss,
     policy::PolicyIdentity::AnchorColossusGardenSentinel,
     "boss.counterfold.judge"},
}};

[[nodiscard]] constexpr const IdentitySpec *
find_spec(D4RuntimeIdentity identity) noexcept {
  for (const auto &spec : kIdentitySpecs)
    if (spec.identity == identity) return &spec;
  return nullptr;
}

[[nodiscard]] constexpr bool nonzero(policy::StableActorId actor) noexcept {
  return actor.universe_generation != 0 && actor.spawn_serial != 0;
}

[[nodiscard]] bool valid_canonical_copy(
    const sim::checkpoint::CanonicalBaseState &state) noexcept {
  return state.version == sim::checkpoint::kCanonicalBaseStateVersion &&
         state.configuration.session_id != 0 &&
         state.configuration.ruleset_generation != 0 &&
         state.configuration.content_compatibility_generation != 0 &&
         state.configuration.tick_pipeline_version ==
             sim::kInitialTickPipelineVersion &&
         state.canonical.session_id == state.configuration.session_id &&
         state.canonical.ruleset_generation ==
             state.configuration.ruleset_generation &&
         state.canonical.content_compatibility_generation ==
             state.configuration.content_compatibility_generation &&
         state.canonical.tick_pipeline_version ==
             state.configuration.tick_pipeline_version &&
         state.canonical.tick != std::numeric_limits<std::uint64_t>::max() &&
         state.environment.seam_topology_head != 0 &&
         state.environment.environment_digest != 0 &&
         state.d4.encounter.roster_head != 0 &&
         state.d4.encounter.objective_head != 0 &&
         state.canonical_hash != 0 && state.state_digest != 0 &&
         state.state_digest ==
             sim::checkpoint::compute_base_state_digest(state);
}

[[nodiscard]] constexpr std::uint64_t
weather_head(const sim::checkpoint::CanonicalBaseState &state) noexcept {
  if (state.d4.climate.enabled && state.d4.climate.output_digest != 0)
    return state.d4.climate.output_digest;
  // A disabled climate is still a pinned canonical state. The immutable D4
  // environment digest is its clear-weather revision, never a presentation id.
  return state.environment.environment_digest;
}

[[nodiscard]] policy::ObservationHeads heads_for(
    const sim::checkpoint::CanonicalBaseState &state) noexcept {
  return {.universe_tick = state.canonical.tick,
          .topology_head = state.environment.seam_topology_head,
          .actor_head = state.d4.encounter.roster_head,
          .weather_head = weather_head(state),
          .objective_head = state.d4.encounter.objective_head,
          .ruleset_head = state.configuration.ruleset_generation};
}

[[nodiscard]] constexpr policy::StableActorId policy_id(
    sim::actors::StableActorIdentity actor) noexcept {
  return {actor.universe_generation, actor.spawn_serial};
}

[[nodiscard]] const sim::checkpoint::ActorSlotImage *resident_slot(
    const sim::checkpoint::CanonicalBaseState &state,
    sim::actors::ActorId actor) noexcept {
  if (actor.slot >= state.d4.roster.slots.size()) return nullptr;
  const auto &slot = state.d4.roster.slots[actor.slot];
  if (!slot.occupied || slot.generation != actor.generation ||
      slot.actor.id != actor || !nonzero(policy_id(slot.actor.identity)))
    return nullptr;
  return &slot;
}

[[nodiscard]] constexpr std::uint64_t canonical_content_identity(
    const sim::checkpoint::D4EncounterImage &encounter,
    D4RuntimeIdentity identity) noexcept {
  switch (identity) {
  case D4RuntimeIdentity::PlayerChampion:
    return encounter.player_champion_id;
  case D4RuntimeIdentity::ResidentGhost:
    return encounter.ghost_id;
  case D4RuntimeIdentity::EnemyChampion:
    return encounter.enemy_champion_id;
  case D4RuntimeIdentity::AnchorBoss:
    return encounter.boss_id;
  }
  return 0;
}

[[nodiscard]] constexpr sim::actors::ActorId resident_actor_id(
    const sim::checkpoint::CanonicalBaseState &state,
    D4RuntimeIdentity identity) noexcept {
  switch (identity) {
  case D4RuntimeIdentity::PlayerChampion:
    return state.d4.player;
  case D4RuntimeIdentity::ResidentGhost:
    return state.d4.ghost;
  case D4RuntimeIdentity::EnemyChampion:
  case D4RuntimeIdentity::AnchorBoss:
    return sim::actors::kInvalidActorId;
  }
  return sim::actors::kInvalidActorId;
}

[[nodiscard]] constexpr policy::ActorRole role_for(
    sim::actors::ArchetypeClass classification) noexcept {
  switch (classification) {
  case sim::actors::ArchetypeClass::Player:
  case sim::actors::ArchetypeClass::Champion:
    return policy::ActorRole::AlliedChampion;
  case sim::actors::ArchetypeClass::Ghost:
    return policy::ActorRole::TrailseekerGhost;
  case sim::actors::ArchetypeClass::Boss:
    return policy::ActorRole::AnchorBoss;
  }
  return static_cast<policy::ActorRole>(0);
}

[[nodiscard]] constexpr policy::Relation relation_for(
    sim::actors::Team observer, sim::actors::Team candidate,
    bool self) noexcept {
  if (self) return policy::Relation::Self;
  if (observer == candidate) return policy::Relation::Allied;
  if ((observer == sim::actors::Team::Hostile &&
       candidate != sim::actors::Team::Hostile) ||
      (candidate == sim::actors::Team::Hostile &&
       observer != sim::actors::Team::Hostile))
    return policy::Relation::Hostile;
  return policy::Relation::Neutral;
}

[[nodiscard]] constexpr std::uint64_t node_for(
    const sim::checkpoint::CanonicalBaseState &state,
    sim::actors::StableActorIdentity identity) noexcept {
  for (const auto &transit : state.d4.transit)
    if (transit.actor_id == identity.spawn_serial) return transit.node_id;
  return 0;
}

[[nodiscard]] policy::ObservationProof proof_for(
    const sim::checkpoint::CanonicalBaseState &state,
    std::uint64_t instrument_id) noexcept {
  return {.instrument_id = instrument_id,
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

[[nodiscard]] std::uint16_t actor_flags(
    const sim::actors::ActorView &actor) noexcept {
  std::uint16_t flags = actor.defeated ? policy::ActorDefeated : 0;
  for (std::size_t index = 0; index < actor.status_count; ++index)
    if (actor.statuses[index].kind == sim::actors::StatusKind::Bleeding)
      flags |= policy::ActorBleeding;
  return flags;
}

[[nodiscard]] bool counterfold_objective_action(
    const sim::checkpoint::CanonicalBaseState &state,
    D4RuntimeIdentity identity,
    const D4RuntimeIdentityDescriptor &identity_descriptor,
    const sim::checkpoint::ActorSlotImage &observer_slot,
    policy::IntentKind &intent,
    command_admission::CommandMapping &mapping,
    std::uint64_t &objective_id) noexcept {
  // This gate derives a closed encounter action from one copied canonical
  // phase plus an admitted resident identity. It cannot infer a route, create
  // an objective, or bypass the final Simulation command admission.
  const auto phase = static_cast<sim::integration::D4BossPhase>(
      state.d4.encounter.boss_phase);
  if (state.d4.encounter.objective_id == 0 ||
      state.d4.encounter.objective_head == 0) {
    return false;
  }
  if (identity == D4RuntimeIdentity::PlayerChampion) {
    if (identity_descriptor.policy !=
            policy::PolicyIdentity::PathfinderRouteWarden ||
        identity_descriptor.content_id != "champion.pathfinder" ||
        observer_slot.actor.team != sim::actors::Team::Player ||
        observer_slot.actor.archetype.classification !=
            sim::actors::ArchetypeClass::Player ||
        observer_slot.actor.defeated ||
        phase != sim::integration::D4BossPhase::TelegraphVisible ||
        state.d4.encounter.telegraph_tick == 0 ||
        state.d4.encounter.guard_tick != 0) {
      return false;
    }
    intent = policy::IntentKind::GuardObservedObjective;
    mapping = command_admission::CommandMapping::GuardObjective;
  } else if (identity == D4RuntimeIdentity::ResidentGhost) {
    if (identity_descriptor.policy !=
            policy::PolicyIdentity::TrailseekerEchoHunter ||
        identity_descriptor.content_id != "ghost.counterfold" ||
        observer_slot.actor.team != sim::actors::Team::Hostile ||
        observer_slot.actor.archetype.classification !=
            sim::actors::ArchetypeClass::Ghost ||
        observer_slot.actor.defeated) {
      return false;
    }
    if ((phase == sim::integration::D4BossPhase::WeatherClaim ||
         phase == sim::integration::D4BossPhase::StrikeResolved) &&
        state.d4.encounter.telegraph_tick == 0 &&
        state.d4.encounter.guard_tick == 0) {
      intent = policy::IntentKind::TelegraphAnchorStrike;
      mapping = command_admission::CommandMapping::TelegraphBossStrike;
    } else if (phase == sim::integration::D4BossPhase::TelegraphGuarded &&
               state.d4.encounter.telegraph_tick != 0 &&
               state.d4.encounter.guard_tick != 0) {
      // The existing policy vocabulary's objective-bound strike intent is
      // deliberately reused here: CommandMapping disambiguates its canonical
      // execution phase, and both action payload fields remain the exact
      // objective identity and current objective head Simulation resolves.
      intent = policy::IntentKind::TelegraphAnchorStrike;
      mapping = command_admission::CommandMapping::CommitBossStrike;
    } else {
      return false;
    }
  } else {
    return false;
  }
  objective_id = state.d4.encounter.objective_id;
  return true;
}

[[nodiscard]] constexpr bool map_runtime_intent(
    policy::IntentKind intent,
    command_admission::CommandMapping &mapping) noexcept {
  switch (intent) {
  case policy::IntentKind::Wait:
    mapping = command_admission::CommandMapping::Wait;
    return true;
  case policy::IntentKind::TelegraphAnchorStrike:
    // A canonical phase gate assigns Telegraph versus Commit before this
    // fallback mapper is used. Retain a fail-closed default for malformed
    // state/action pairs.
    mapping = command_admission::CommandMapping::TelegraphBossStrike;
    return true;
  case policy::IntentKind::GuardObservedObjective:
    mapping = command_admission::CommandMapping::GuardObjective;
    return true;
  default:
    return false;
  }
}

[[nodiscard]] bool same_decision(const policy::DecisionReceipt &left,
                                 const policy::DecisionReceipt &right) noexcept {
  return left.status == policy::DecisionStatus::Ready &&
         right.status == policy::DecisionStatus::Ready &&
         left.policy == right.policy && left.observer == right.observer &&
         left.heads == right.heads &&
         left.observation_digest == right.observation_digest &&
         left.legal_catalog_digest == right.legal_catalog_digest &&
         left.intent_digest == right.intent_digest &&
         left.decision_seed == right.decision_seed &&
         left.winning_tie_break == right.winning_tie_break &&
         left.maximum_operation_count == right.maximum_operation_count &&
         left.intent == right.intent && left.scalar_cpu_reference &&
         right.scalar_cpu_reference && left.legal_catalog_member &&
         right.legal_catalog_member &&
         left.operations.records_examined() ==
             right.operations.records_examined();
}

[[nodiscard]] constexpr bool valid_worker_count(std::uint32_t workers) noexcept {
  return workers == 1 || workers == 2 || workers == 4;
}

class Digest final {
public:
  void u8(std::uint8_t value) noexcept { byte(value); }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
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
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      append(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      append(static_cast<std::uint8_t>(value >> shift));
  }
  [[nodiscard]] bool ok() const noexcept { return ok_; }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] std::uint64_t digest() const noexcept { return digest_.value(); }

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

template <std::size_t Capacity>
void emit_command(Writer<Capacity> &writer, const sim::Command &command) noexcept {
  writer.u32(command.envelope_version);
  writer.u64(command.session_id);
  writer.u64(command.target_tick);
  writer.u32(command.issuer_id);
  writer.u64(command.issuer_sequence);
  writer.u32(static_cast<std::uint16_t>(command.kind));
  writer.u32(command.actor_id);
  writer.u64(command.ruleset_generation);
  writer.u64(command.content_compatibility_generation);
  writer.u32(command.tick_pipeline_version);
  writer.u8(command.payload_size);
  for (const auto value : command.payload)
    writer.u8(static_cast<std::uint8_t>(value));
}

} // namespace

D4RuntimeIdentityDescriptor describe_d4_identity(
    const sim::checkpoint::CanonicalBaseState &state,
    const content::catalog::Catalog &catalog,
    D4RuntimeIdentity identity) noexcept {
  D4RuntimeIdentityDescriptor result{.identity = identity};
  const auto *spec = find_spec(identity);
  if (spec == nullptr) return result;
  result.category = spec->category;
  result.policy = spec->policy;
  result.content_id = spec->content_id;
  result.canonical_content_identity =
      canonical_content_identity(state.d4.encounter, identity);
  const auto *entry = content::catalog::find(catalog, spec->category,
                                              spec->content_id);
  result.content_admitted =
      entry != nullptr &&
      content::catalog::has_all(entry->semantic, kRequiredContentSemantics) &&
      result.canonical_content_identity != 0;
  const auto actor_id = resident_actor_id(state, identity);
  const auto *slot = resident_slot(state, actor_id);
  if (slot != nullptr) {
    result.resident_actor = policy_id(slot->actor.identity);
    result.resident = true;
  }
  return result;
}

RuntimeReceipt decide_d4_command_candidate(
    const sim::checkpoint::CanonicalBaseState &state,
    const content::catalog::Catalog &catalog,
    const RuntimeRequest &request) noexcept {
  RuntimeReceipt result{};
  result.source_state_digest = state.state_digest;
  result.source_canonical_hash = state.canonical_hash;
  result.identity = describe_d4_identity(state, catalog, request.identity);
  if (!valid_canonical_copy(state)) return result;
  if (catalog.header.content_generation !=
          state.configuration.content_compatibility_generation ||
      catalog.header.dimension != 4 || catalog.entry_count == 0) {
    result.status = RuntimeStatus::InvalidContentCatalog;
    return result;
  }
  if (find_spec(request.identity) == nullptr) {
    result.status = RuntimeStatus::UnknownIdentity;
    return result;
  }
  if (!result.identity.content_admitted) {
    result.status = RuntimeStatus::ContentIdentityMissing;
    return result;
  }
  if (!result.identity.resident) {
    result.status = RuntimeStatus::NonResidentIdentity;
    return result;
  }

  const auto actor_id = resident_actor_id(state, request.identity);
  const auto *observer_slot = resident_slot(state, actor_id);
  if (observer_slot == nullptr || actor_id.slot >= state.issuer_sequences.size()) {
    result.status = RuntimeStatus::ResidentActorMissing;
    return result;
  }
  if (state.issuer_sequences[actor_id.slot] ==
      std::numeric_limits<std::uint64_t>::max()) {
    result.status = RuntimeStatus::IssuerSequenceOverflow;
    return result;
  }
  result.next_issuer_sequence = state.issuer_sequences[actor_id.slot] + 1U;
  result.heads = heads_for(state);

  std::array<policy::ObservedActor, kMaximumRuntimeActors> observed_actors{};
  std::size_t observed_actor_count = 0;
  const std::array resident_ids{state.d4.player, state.d4.ghost};
  for (const auto resident_id : resident_ids) {
    ++result.operations.canonical_actor_slots_examined;
    const auto *slot = resident_slot(state, resident_id);
    if (slot == nullptr || observed_actor_count == observed_actors.size()) {
      result.status = RuntimeStatus::ResidentActorMissing;
      return result;
    }
    const auto stable = policy_id(slot->actor.identity);
    const auto node_id = node_for(state, slot->actor.identity);
    if (node_id == 0 || slot->actor.resources.vitality.maximum.milli_units <= 0 ||
        slot->actor.resources.vitality.current.milli_units < 0 ||
        slot->actor.resources.stability.current.milli_units < 0) {
      result.status = RuntimeStatus::ResidentActorMissing;
      return result;
    }
    observed_actors[observed_actor_count++] = {
        .actor = stable,
        .role = stable == result.identity.resident_actor
                    ? policy::describe_policy(result.identity.policy).required_role
                    : role_for(slot->actor.archetype.classification),
        .relation = relation_for(observer_slot->actor.team, slot->actor.team,
                                 stable == result.identity.resident_actor),
        .node_id = node_id,
        .vitality_milliunits =
            slot->actor.resources.vitality.current.milli_units,
        .maximum_vitality_milliunits =
            slot->actor.resources.vitality.maximum.milli_units,
        .stability_milliunits =
            slot->actor.resources.stability.current.milli_units,
        .threat_units = slot->actor.team == sim::actors::Team::Hostile ? 1U : 0U,
        .flags = actor_flags(slot->actor),
        .proof = proof_for(state, state.d4.encounter.roster_head),
    };
  }
  // The D4 observation page has exactly two resident actors. One comparison
  // is the complete stable ordering operation, preserving O(A) work and
  // avoiding a library sort's wider thresholds on a tiny fixed array.
  if (observed_actor_count == 2) {
    const auto &left = observed_actors[0].actor;
    const auto &right = observed_actors[1].actor;
    if (right.universe_generation < left.universe_generation ||
        (right.universe_generation == left.universe_generation &&
         right.spawn_serial < left.spawn_serial)) {
      std::swap(observed_actors[0], observed_actors[1]);
    }
  }

  std::array<policy::ObservedObjective, 1> observed_objectives{};
  std::size_t observed_objective_count = 0;
  std::uint64_t objective_id = 0;
  policy::IntentKind objective_intent = policy::IntentKind::Wait;
  command_admission::CommandMapping objective_mapping =
      command_admission::CommandMapping::Wait;
  const bool objective_action = counterfold_objective_action(
      state, request.identity, result.identity, *observer_slot,
      objective_intent, objective_mapping, objective_id);
  if (objective_action) {
    const auto objective_node = node_for(state, observer_slot->actor.identity);
    if (objective_node == 0) {
      result.status = RuntimeStatus::ResidentActorMissing;
      return result;
    }
    observed_objectives[observed_objective_count++] = {
        .objective_id = objective_id,
        .state = policy::ObjectiveState::Active,
        .node_id = objective_node,
        .priority_units = 1,
        .proof = proof_for(state, state.d4.encounter.objective_head),
    };
  }
  std::array<policy::LegalIntent, kMaximumRuntimeIntents> intents{{
      {.intent_id = 1,
       .issuer = result.identity.resident_actor,
       .kind = objective_action ? objective_intent : policy::IntentKind::Wait,
       .target_kind = objective_action ? policy::IntentTarget::Objective
                                       : policy::IntentTarget::None,
       .target_id = objective_action ? objective_id : 0,
       .target_generation = 0},
  }};
  const policy::ObservationPage page{
      .heads = result.heads,
      .observer = result.identity.resident_actor,
      .policy = result.identity.policy,
      .canonical_seed = state.state_digest,
      .edges = {},
      .actors = std::span(observed_actors).first(observed_actor_count),
      .weather = {},
      .objectives = std::span(observed_objectives).first(observed_objective_count),
  };
  result.operations.observation_records =
      observed_actor_count + observed_objective_count;
  const auto policy_request = [&](std::uint32_t workers) {
    return policy::PolicyRequest{
        .observation = page,
        .expected_heads = result.heads,
        .legal_intents = intents,
        .deadline_universe_tick = request.deadline_universe_tick,
        .work_budget_units = request.work_budget_units,
        .cancel_after_work_units = request.cancel_after_work_units,
        .cancellation_poll_work_units = request.cancellation_poll_work_units,
        .logical_worker_count = workers,
    };
  };
  if (!valid_worker_count(request.logical_worker_count)) {
    result.status = RuntimeStatus::PolicyRejected;
    result.decision = policy::decide_scalar(policy_request(
        request.logical_worker_count));
    return result;
  }
  const auto one = policy::decide_scalar(policy_request(1));
  const auto two = policy::decide_scalar(policy_request(2));
  const auto four = policy::decide_scalar(policy_request(4));
  result.operations.policy_records_examined =
      one.operations.records_examined() + two.operations.records_examined() +
      four.operations.records_examined();
  result.decision = request.logical_worker_count == 1
                        ? one
                        : (request.logical_worker_count == 2 ? two : four);
  if (one.status != policy::DecisionStatus::Ready ||
      two.status != policy::DecisionStatus::Ready ||
      four.status != policy::DecisionStatus::Ready) {
    result.status = RuntimeStatus::PolicyRejected;
    return result;
  }
  result.worker_parity_verified =
      same_decision(one, two) && same_decision(one, four);
  if (!result.worker_parity_verified) {
    result.status = RuntimeStatus::WorkerParityMismatch;
    return result;
  }

  std::array<std::byte, policy::kMaximumCanonicalObservationBytes>
      observation_bytes{};
  const auto observation_encoding =
      policy::encode_observation_le(page, observation_bytes);
  if (observation_encoding.status != policy::EncodingStatus::Ready) {
    result.status = RuntimeStatus::PolicyRejected;
    return result;
  }
  const auto job_request = policy::PolicyJobRequest{
      .job_id = request.job_id,
      .submission_sequence = request.job_submission_sequence,
      .input_digest = observation_encoding.digest,
      .deadline_universe_tick = request.deadline_universe_tick,
      .candidates = request.candidates,
      .candidate_count = request.candidate_count,
      .scalar_fallback = request.scalar_fallback,
  };
  result.scheduler_plan =
      policy::make_policy_job_plan(policy_request(request.logical_worker_count),
                                   job_request);
  if (result.scheduler_plan.status != policy::PolicyJobStatus::Ready) {
    result.status = RuntimeStatus::SchedulerRejected;
    return result;
  }

  const command_admission::CanonicalActorBinding actor_binding{
      .policy_actor = result.identity.resident_actor,
      .issuer_id = actor_id.slot,
      .actor_id = actor_id.slot,
      .active = true,
  };
  command_admission::CommandMapping intent_mapping = objective_mapping;
  if (!objective_action && !map_runtime_intent(intents[0].kind, intent_mapping)) {
    result.status = RuntimeStatus::CommandAdmissionRejected;
    return result;
  }
  const command_admission::CanonicalIntentBinding intent_binding{
      .intent = intents[0],
      .mapping = intent_mapping,
  };
  const command_admission::CanonicalAdmissionFacts facts{
      .contract_version =
          command_admission::kCommandAdmissionContractVersion,
      .current_tick = state.canonical.tick,
      .canonical_hash = state.canonical_hash,
      .heads = result.heads,
      .session_id = state.configuration.session_id,
      .ruleset_generation = state.configuration.ruleset_generation,
      .content_compatibility_generation =
          state.configuration.content_compatibility_generation,
      .tick_pipeline_version = state.configuration.tick_pipeline_version,
      .actors = std::span(&actor_binding, 1),
      .intent_bindings = std::span(&intent_binding, 1),
  };
  result.command_admission = command_admission::admit_command({
      .observation = page,
      .legal_intents = intents,
      .decision = result.decision,
      .canonical = facts,
      .issuer_sequence = result.next_issuer_sequence,
      .cancel_after_work_units = request.cancel_after_work_units,
      .cancellation_poll_work_units = request.cancellation_poll_work_units,
  });
  result.operations.command_replay_records_examined =
      result.command_admission.operations.records_examined();
  if (result.command_admission.status !=
          command_admission::CommandAdmissionStatus::Ready ||
      !result.command_admission.command_ready) {
    result.status = RuntimeStatus::CommandAdmissionRejected;
    return result;
  }
  std::array<std::byte,
             command_admission::kMaximumCanonicalAdmissionReceiptBytes>
      admission_bytes{};
  const auto admission_encoding = command_admission::encode_receipt_le(
      result.command_admission, admission_bytes);
  if (admission_encoding.status != command_admission::EncodingStatus::Ready) {
    result.status = RuntimeStatus::CommandAdmissionRejected;
    return result;
  }
  result.command_admission_receipt_digest = admission_encoding.digest;
  result.candidate = result.command_admission.command;
  result.candidate_ready = true;

  const auto &authority = request.actor_admission;
  if (!authority.admitted) {
    result.status = RuntimeStatus::CanonicalActorAdmissionRequired;
    return result;
  }
  if (authority.contract_version != kCanonicalActorAdmissionContractVersion ||
      authority.canonical_hash != state.canonical_hash ||
      authority.actor != result.identity.resident_actor ||
      authority.issuer_id != actor_id.slot || authority.actor_id != actor_id.slot ||
      authority.next_issuer_sequence != result.next_issuer_sequence) {
    result.status = RuntimeStatus::InvalidCanonicalActorAdmission;
    return result;
  }
  result.simulation_submission_ready = true;
  result.status = RuntimeStatus::Ready;
  return result;
}

WaitFallbackReceipt make_d4_wait_fallback(
    const sim::checkpoint::CanonicalBaseState &state,
    const content::catalog::Catalog &catalog) noexcept {
  WaitFallbackReceipt result{};
  result.source_canonical_hash = state.canonical_hash;
  if (!valid_canonical_copy(state)) return result;
  if (catalog.header.content_generation !=
          state.configuration.content_compatibility_generation ||
      catalog.header.dimension != 4 || catalog.entry_count == 0) {
    result.status = WaitFallbackStatus::InvalidContentCatalog;
    return result;
  }
  const auto identity = describe_d4_identity(
      state, catalog, D4RuntimeIdentity::ResidentGhost);
  const auto actor_id = resident_actor_id(
      state, D4RuntimeIdentity::ResidentGhost);
  if (!identity.content_admitted || !identity.resident ||
      resident_slot(state, actor_id) == nullptr ||
      actor_id.slot >= state.issuer_sequences.size()) {
    result.status = WaitFallbackStatus::ResidentActorMissing;
    return result;
  }
  if (state.issuer_sequences[actor_id.slot] ==
      std::numeric_limits<std::uint64_t>::max()) {
    result.status = WaitFallbackStatus::IssuerSequenceOverflow;
    return result;
  }
  result.actor = identity.resident_actor;
  result.command = {
      .envelope_version = sim::kCommandEnvelopeVersion,
      .session_id = state.configuration.session_id,
      .target_tick = state.canonical.tick + 1U,
      .issuer_id = actor_id.slot,
      .issuer_sequence = state.issuer_sequences[actor_id.slot] + 1U,
      .kind = sim::ActionKind::Wait,
      .actor_id = actor_id.slot,
      .ruleset_generation = state.configuration.ruleset_generation,
      .content_compatibility_generation =
          state.configuration.content_compatibility_generation,
      .tick_pipeline_version = state.configuration.tick_pipeline_version,
  };
  result.status = WaitFallbackStatus::Ready;
  result.simulation_submission_ready = true;
  return result;
}

EncodingReceipt encode_runtime_receipt_le(const RuntimeReceipt &receipt,
                                          std::span<std::byte> output) noexcept {
  if (static_cast<std::uint8_t>(receipt.status) >
          static_cast<std::uint8_t>(
              RuntimeStatus::InvalidCanonicalActorAdmission) ||
      (receipt.simulation_submission_ready &&
       (receipt.status != RuntimeStatus::Ready || !receipt.candidate_ready)) ||
      (receipt.candidate_ready &&
       sim::validate_action_payload(receipt.candidate) !=
           sim::ActionPayloadStatus::Ready))
    return {};
  std::array<std::byte, kMaximumRuntimeReceiptBytes> scratch{};
  Writer<kMaximumRuntimeReceiptBytes> writer(scratch);
  writer.u32(kReceiptMagic);
  writer.u32(kD4RuntimeBridgeContractVersion);
  writer.u8(static_cast<std::uint8_t>(receipt.status));
  writer.u8(static_cast<std::uint8_t>(receipt.identity.identity));
  writer.u8(static_cast<std::uint8_t>(receipt.identity.category));
  writer.u8(static_cast<std::uint8_t>(receipt.identity.policy));
  writer.u8(receipt.identity.content_admitted ? 1U : 0U);
  writer.u8(receipt.identity.resident ? 1U : 0U);
  writer.u8(receipt.worker_parity_verified ? 1U : 0U);
  writer.u8(receipt.candidate_ready ? 1U : 0U);
  writer.u8(receipt.simulation_submission_ready ? 1U : 0U);
  if (receipt.identity.content_id.size() >
      content::catalog::kMaximumIdBytes) {
    return {};
  }
  writer.u8(static_cast<std::uint8_t>(receipt.identity.content_id.size()));
  for (const char value : receipt.identity.content_id)
    writer.u8(static_cast<std::uint8_t>(value));
  writer.u64(receipt.identity.canonical_content_identity);
  writer.u64(receipt.identity.resident_actor.universe_generation);
  writer.u64(receipt.identity.resident_actor.spawn_serial);
  writer.u64(receipt.heads.universe_tick);
  writer.u64(receipt.heads.topology_head);
  writer.u64(receipt.heads.actor_head);
  writer.u64(receipt.heads.weather_head);
  writer.u64(receipt.heads.objective_head);
  writer.u64(receipt.heads.ruleset_head);
  writer.u64(receipt.source_state_digest);
  writer.u64(receipt.source_canonical_hash);
  writer.u64(receipt.next_issuer_sequence);
  writer.u8(static_cast<std::uint8_t>(receipt.decision.status));
  writer.u64(receipt.decision.observation_digest);
  writer.u64(receipt.decision.legal_catalog_digest);
  writer.u64(receipt.decision.intent_digest);
  writer.u64(receipt.command_admission_receipt_digest);
  writer.u8(static_cast<std::uint8_t>(receipt.scheduler_plan.status));
  writer.u64(receipt.scheduler_plan.descriptor.id);
  writer.u64(receipt.scheduler_plan.descriptor.input_digest);
  writer.u64(receipt.scheduler_plan.descriptor.output_contract_digest);
  writer.u32(receipt.scheduler_plan.descriptor.work_units);
  writer.u64(receipt.operations.canonical_actor_slots_examined);
  writer.u64(receipt.operations.observation_records);
  writer.u64(receipt.operations.policy_records_examined);
  writer.u64(receipt.operations.command_replay_records_examined);
  emit_command(writer, receipt.candidate);
  if (!writer.ok()) return {};
  if (output.size() < writer.size())
    return {.status = EncodingStatus::BufferTooSmall};
  std::copy_n(scratch.begin(), writer.size(), output.begin());
  return {.status = EncodingStatus::Ready,
          .bytes_written = writer.size(),
          .digest = writer.digest()};
}

static_assert(std::is_trivially_copyable_v<CanonicalActorAdmission>);
static_assert(std::is_trivially_copyable_v<RuntimeOperationCounts>);
static_assert(std::is_trivially_copyable_v<WaitFallbackReceipt>);

} // namespace latticewake::ai::runtime
