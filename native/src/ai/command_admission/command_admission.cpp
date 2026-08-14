#include "ai/command_admission/command_admission.hpp"

#include <array>
#include <bit>
#include <limits>
#include <type_traits>

namespace latticewake::ai::command_admission {
namespace {

constexpr std::uint32_t kReceiptMagic = UINT32_C(0x4141574c); // LWAA in LE.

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

[[nodiscard]] constexpr bool nonzero(policy::StableActorId id) noexcept {
  return id.universe_generation != 0 && id.spawn_serial != 0;
}

[[nodiscard]] constexpr bool heads_present(
    const policy::ObservationHeads &heads) noexcept {
  return heads.topology_head != 0 && heads.actor_head != 0 &&
         heads.weather_head != 0 && heads.objective_head != 0 &&
         heads.ruleset_head != 0;
}

[[nodiscard]] constexpr bool less(policy::StableActorId left,
                                  policy::StableActorId right) noexcept {
  return left.universe_generation < right.universe_generation ||
         (left.universe_generation == right.universe_generation &&
          left.spawn_serial < right.spawn_serial);
}

[[nodiscard]] constexpr bool valid_mapping(CommandMapping mapping) noexcept {
  return mapping == CommandMapping::TraversePositiveAxis0 ||
         mapping == CommandMapping::TraverseNegativeAxis0 ||
         mapping == CommandMapping::StrikeCurrentCombatProbeTarget ||
         mapping == CommandMapping::Wait ||
         mapping == CommandMapping::TraverseObservedEdge ||
         mapping == CommandMapping::TransitionObservedSeam ||
         mapping == CommandMapping::TargetedQStrike ||
         mapping == CommandMapping::RoutePulse ||
         mapping == CommandMapping::CausalBandage ||
         mapping == CommandMapping::TrackTrail ||
         mapping == CommandMapping::DenySeam ||
         mapping == CommandMapping::GuardObjective ||
         mapping == CommandMapping::TelegraphBossStrike ||
         mapping == CommandMapping::CommitBossStrike;
}

[[nodiscard]] constexpr bool is_v1_mapping(CommandMapping mapping) noexcept {
  return mapping == CommandMapping::TraversePositiveAxis0 ||
         mapping == CommandMapping::TraverseNegativeAxis0 ||
         mapping == CommandMapping::StrikeCurrentCombatProbeTarget;
}

[[nodiscard]] constexpr bool supported_contract_version(
    std::uint32_t version) noexcept {
  return version == 1 || version == kCommandAdmissionContractVersion;
}

[[nodiscard]] constexpr bool valid_command_payload(
    const sim::Command &command) noexcept {
  return sim::validate_action_payload(command) ==
         sim::ActionPayloadStatus::Ready;
}

[[nodiscard]] constexpr bool receipt_is_zero(
    const CanonicalSeamTransitionReceipt &receipt) noexcept {
  return receipt.receipt_id == 0 && receipt.seam_id == 0 &&
         receipt.source_node_id == 0 && receipt.destination_node_id == 0 &&
         receipt.topology_head == 0 && receipt.issued_tick == 0 &&
         receipt.expires_tick == 0;
}

[[nodiscard]] constexpr bool command_is_zero(const sim::Command &command) noexcept {
  if (command.envelope_version != sim::kCommandEnvelopeVersion ||
      command.session_id != 0 || command.target_tick != 0 ||
      command.issuer_id != 0 || command.issuer_sequence != 0 ||
      command.kind != sim::ActionKind::MovePositiveAxis0 || command.actor_id != 0 ||
      command.ruleset_generation != sim::kRulesetGeneration ||
      command.content_compatibility_generation !=
          sim::kContentCompatibilityGeneration ||
      command.tick_pipeline_version != sim::kInitialTickPipelineVersion ||
      command.payload_size != 0) {
    return false;
  }
  for (const auto byte : command.payload) {
    if (byte != std::byte{0}) return false;
  }
  return true;
}

[[nodiscard]] constexpr std::uint64_t maximum_operations(
    const CommandAdmissionRequest &request) noexcept {
  return static_cast<std::uint64_t>(request.observation.edges.size()) +
         static_cast<std::uint64_t>(request.observation.actors.size()) +
         static_cast<std::uint64_t>(request.observation.weather.size()) +
         static_cast<std::uint64_t>(request.observation.objectives.size()) +
         static_cast<std::uint64_t>(request.legal_intents.size());
}

[[nodiscard]] CommandAdmissionStatus policy_failure(
    policy::DecisionStatus status) noexcept {
  switch (status) {
  case policy::DecisionStatus::Cancelled:
    return CommandAdmissionStatus::Cancelled;
  case policy::DecisionStatus::HiddenObservation:
    return CommandAdmissionStatus::HiddenObservation;
  case policy::DecisionStatus::FutureObservation:
    return CommandAdmissionStatus::FutureObservation;
  case policy::DecisionStatus::StaleHead:
    return CommandAdmissionStatus::StaleCanonicalFacts;
  case policy::DecisionStatus::InvalidLegalIntent:
    return CommandAdmissionStatus::UnknownIntent;
  case policy::DecisionStatus::IllegalTarget:
    return CommandAdmissionStatus::IllegalIntent;
  case policy::DecisionStatus::UnknownPolicy:
    return CommandAdmissionStatus::UnknownIntent;
  case policy::DecisionStatus::Ready:
    return CommandAdmissionStatus::Ready;
  default:
    return CommandAdmissionStatus::InvalidObservation;
  }
}

[[nodiscard]] bool same_ready_receipt(const policy::DecisionReceipt &left,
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
         left.logical_worker_count == right.logical_worker_count &&
         left.intent == right.intent && left.scalar_cpu_reference &&
         right.scalar_cpu_reference && left.legal_catalog_member &&
         right.legal_catalog_member;
}

[[nodiscard]] bool valid_facts(const CanonicalAdmissionFacts &facts) noexcept {
  if (!supported_contract_version(facts.contract_version) ||
      facts.current_tick == std::numeric_limits<std::uint64_t>::max() ||
      facts.canonical_hash == 0 || !heads_present(facts.heads) ||
      facts.heads.universe_tick != facts.current_tick ||
      facts.tick_pipeline_version != sim::kInitialTickPipelineVersion ||
      facts.actors.empty() ||
      facts.actors.size() > kMaximumCanonicalActorBindings ||
      facts.intent_bindings.size() > kMaximumCanonicalIntentBindings) {
    return false;
  }
  policy::StableActorId prior_actor{};
  bool have_actor = false;
  for (const auto &actor : facts.actors) {
    if (!actor.active || !nonzero(actor.policy_actor) ||
        (have_actor && !less(prior_actor, actor.policy_actor))) {
      return false;
    }
    prior_actor = actor.policy_actor;
    have_actor = true;
  }
  std::uint64_t prior_intent = 0;
  bool have_intent = false;
  for (const auto &binding : facts.intent_bindings) {
    if (!valid_mapping(binding.mapping) || binding.intent.intent_id == 0 ||
        (have_intent && binding.intent.intent_id <= prior_intent)) {
      return false;
    }
    prior_intent = binding.intent.intent_id;
    have_intent = true;
  }
  return true;
}

[[nodiscard]] const policy::ObservedEdge *find_edge(
    std::span<const policy::ObservedEdge> edges, std::uint64_t edge_id) noexcept {
  for (const auto &edge : edges) {
    if (edge.edge_id == edge_id) return &edge;
  }
  return nullptr;
}

[[nodiscard]] const CanonicalActorBinding *find_actor(
    std::span<const CanonicalActorBinding> actors,
    policy::StableActorId actor) noexcept {
  for (const auto &candidate : actors) {
    if (candidate.policy_actor == actor) return &candidate;
  }
  return nullptr;
}

[[nodiscard]] const CanonicalIntentBinding *find_binding(
    std::span<const CanonicalIntentBinding> bindings,
    const policy::LegalIntent &intent) noexcept {
  for (const auto &candidate : bindings) {
    if (candidate.intent.intent_id == intent.intent_id) {
      return candidate.intent == intent ? &candidate : nullptr;
    }
  }
  return nullptr;
}

[[nodiscard]] constexpr bool actor_target(
    const policy::LegalIntent &intent) noexcept {
  return intent.target_kind == policy::IntentTarget::Actor &&
         intent.target_id != 0 && intent.target_generation != 0;
}

[[nodiscard]] constexpr bool edge_target(
    const policy::LegalIntent &intent) noexcept {
  return intent.target_kind == policy::IntentTarget::Edge && intent.target_id != 0 &&
         intent.target_generation == 0;
}

[[nodiscard]] constexpr bool no_target(
    const policy::LegalIntent &intent) noexcept {
  return intent.target_kind == policy::IntentTarget::None && intent.target_id == 0 &&
         intent.target_generation == 0;
}

[[nodiscard]] constexpr bool objective_target(
    const policy::LegalIntent &intent) noexcept {
  return intent.target_kind == policy::IntentTarget::Objective &&
         intent.target_id != 0 && intent.target_generation == 0;
}

[[nodiscard]] constexpr bool is_traversal_intent(
    policy::IntentKind kind) noexcept {
  return kind == policy::IntentKind::TraverseObservedEdge ||
         kind == policy::IntentKind::RetreatObservedEdge;
}

[[nodiscard]] bool valid_seam_receipt(
    const CanonicalSeamTransitionReceipt &receipt,
    const policy::LegalIntent &intent, const policy::ObservedEdge &edge,
    const CanonicalAdmissionFacts &facts) noexcept {
  return receipt.receipt_id != 0 && receipt.seam_id == intent.target_id &&
         receipt.source_node_id == edge.source_node_id &&
         receipt.destination_node_id == edge.destination_node_id &&
         receipt.topology_head == facts.heads.topology_head &&
         receipt.issued_tick <= facts.current_tick &&
         receipt.expires_tick >= facts.current_tick + 1U;
}

[[nodiscard]] bool intent_is_representable(
    const CanonicalIntentBinding &binding,
    const CommandAdmissionRequest &request) noexcept {
  const auto &intent = binding.intent;
  const auto mapping = binding.mapping;
  const auto *edge = find_edge(request.observation.edges, intent.target_id);
  if (mapping == CommandMapping::TraversePositiveAxis0 ||
      mapping == CommandMapping::TraverseNegativeAxis0) {
    return is_traversal_intent(intent.kind) && edge_target(intent) &&
           edge != nullptr && (edge->flags & policy::EdgeTraversable) != 0U &&
           (edge->active_axis_mask & 1U) != 0U &&
           receipt_is_zero(binding.seam_receipt);
  }
  if (mapping == CommandMapping::TraverseObservedEdge) {
    return is_traversal_intent(intent.kind) && edge_target(intent) &&
           edge != nullptr && (edge->flags & policy::EdgeTraversable) != 0U &&
           edge->active_axis_mask != 0U &&
           receipt_is_zero(binding.seam_receipt);
  }
  if (mapping == CommandMapping::TransitionObservedSeam) {
    return is_traversal_intent(intent.kind) && edge_target(intent) &&
           edge != nullptr && (edge->flags & policy::EdgeSeam) != 0U &&
           valid_seam_receipt(binding.seam_receipt, intent, *edge,
                              request.canonical);
  }
  if (!receipt_is_zero(binding.seam_receipt)) return false;
  switch (mapping) {
  case CommandMapping::StrikeCurrentCombatProbeTarget:
  case CommandMapping::TargetedQStrike:
    return intent.kind == policy::IntentKind::StrikeObservedActor &&
           actor_target(intent);
  case CommandMapping::Wait:
    return intent.kind == policy::IntentKind::Wait && no_target(intent);
  case CommandMapping::RoutePulse:
    return intent.kind == policy::IntentKind::InvokeRoutePulse && no_target(intent);
  case CommandMapping::CausalBandage:
    return intent.kind == policy::IntentKind::ApplyCausalBandage &&
           actor_target(intent);
  case CommandMapping::TrackTrail:
    return intent.kind == policy::IntentKind::TrackObservedTrail && edge_target(intent) &&
           edge != nullptr && (edge->flags & policy::EdgeTraversable) != 0U &&
           (edge->flags & policy::EdgeTrailEvidence) != 0U;
  case CommandMapping::DenySeam:
    return intent.kind == policy::IntentKind::DenyObservedSeam && edge_target(intent) &&
           edge != nullptr && (edge->flags & policy::EdgeSeam) != 0U;
  case CommandMapping::GuardObjective:
    return intent.kind == policy::IntentKind::GuardObservedObjective &&
           objective_target(intent);
  case CommandMapping::TelegraphBossStrike:
    return intent.kind == policy::IntentKind::TelegraphAnchorStrike &&
           objective_target(intent);
  case CommandMapping::CommitBossStrike:
    // Simulation resolves a committed Counterfold strike against its
    // currently observed objective, not an actor identity.  Keeping this
    // shape identical to Telegraph/Guard prevents an adapter from smuggling
    // an unrelated actor id into an encounter action.
    return intent.kind == policy::IntentKind::TelegraphAnchorStrike &&
           objective_target(intent);
  case CommandMapping::TraversePositiveAxis0:
  case CommandMapping::TraverseNegativeAxis0:
  case CommandMapping::TraverseObservedEdge:
  case CommandMapping::TransitionObservedSeam:
    return false;
  }
  return false;
}

[[nodiscard]] constexpr sim::ActionKind action_for(CommandMapping mapping) noexcept {
  switch (mapping) {
  case CommandMapping::TraversePositiveAxis0:
    return sim::ActionKind::MovePositiveAxis0;
  case CommandMapping::TraverseNegativeAxis0:
    return sim::ActionKind::MoveNegativeAxis0;
  case CommandMapping::StrikeCurrentCombatProbeTarget:
    return sim::ActionKind::CombatProbe;
  case CommandMapping::Wait:
    return sim::ActionKind::Wait;
  case CommandMapping::TraverseObservedEdge:
    return sim::ActionKind::TraverseObservedEdge;
  case CommandMapping::TransitionObservedSeam:
    return sim::ActionKind::TransitionObservedSeam;
  case CommandMapping::TargetedQStrike:
    return sim::ActionKind::TargetedQStrike;
  case CommandMapping::RoutePulse:
    return sim::ActionKind::RoutePulse;
  case CommandMapping::CausalBandage:
    return sim::ActionKind::CausalBandage;
  case CommandMapping::TrackTrail:
    return sim::ActionKind::TrackTrail;
  case CommandMapping::DenySeam:
    return sim::ActionKind::DenySeam;
  case CommandMapping::GuardObjective:
    return sim::ActionKind::GuardObjective;
  case CommandMapping::TelegraphBossStrike:
    return sim::ActionKind::TelegraphBossStrike;
  case CommandMapping::CommitBossStrike:
    return sim::ActionKind::CommitBossStrike;
  }
  return static_cast<sim::ActionKind>(0);
}

void encode_payload(sim::Command &command, const CanonicalIntentBinding &binding,
                    const CanonicalAdmissionFacts &facts) noexcept {
  const auto &intent = binding.intent;
  switch (binding.mapping) {
  case CommandMapping::TraverseObservedEdge:
  case CommandMapping::TrackTrail:
  case CommandMapping::DenySeam:
    sim::encode_action_payload(
        command, sim::ObservedEdgePayload{.edge_id = intent.target_id,
                                           .topology_head = facts.heads.topology_head});
    return;
  case CommandMapping::TransitionObservedSeam:
    sim::encode_action_payload(
        command,
        sim::SeamTransitionPayload{
            .seam_transition_receipt_id = binding.seam_receipt.receipt_id,
            .topology_head = facts.heads.topology_head});
    return;
  case CommandMapping::TargetedQStrike:
  case CommandMapping::CausalBandage:
    sim::encode_action_payload(
        command,
        sim::TargetActorPayload{.target_universe_generation =
                                    intent.target_generation,
                                .target_spawn_serial = intent.target_id});
    return;
  case CommandMapping::GuardObjective:
  case CommandMapping::TelegraphBossStrike:
  case CommandMapping::CommitBossStrike:
    sim::encode_action_payload(
        command, sim::ObjectivePayload{.objective_id = intent.target_id,
                                        .objective_head = facts.heads.objective_head});
    return;
  case CommandMapping::TraversePositiveAxis0:
  case CommandMapping::TraverseNegativeAxis0:
  case CommandMapping::StrikeCurrentCombatProbeTarget:
  case CommandMapping::Wait:
  case CommandMapping::RoutePulse:
    sim::clear_action_payload(command);
    return;
  }
}

void emit_command(Writer<kMaximumCanonicalAdmissionReceiptBytes> &writer,
                  const sim::Command &command) noexcept {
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
  for (const auto byte : command.payload) writer.u8(static_cast<std::uint8_t>(byte));
}

} // namespace

CommandAdmissionReceipt
admit_command(const CommandAdmissionRequest &request) noexcept {
  CommandAdmissionReceipt result{};
  result.canonical_hash = request.canonical.canonical_hash;
  result.maximum_operation_count = maximum_operations(request);

  if (!supported_contract_version(request.canonical.contract_version)) {
    result.status = CommandAdmissionStatus::UnsupportedContract;
    return result;
  }
  if (!valid_facts(request.canonical) || request.issuer_sequence == 0 ||
      request.cancellation_poll_work_units == 0 ||
      request.cancellation_poll_work_units > result.maximum_operation_count) {
    result.status = request.cancellation_poll_work_units == 0 ||
                            request.cancellation_poll_work_units > result.maximum_operation_count
                        ? CommandAdmissionStatus::InvalidCancellation
                        : CommandAdmissionStatus::InvalidCanonicalFacts;
    return result;
  }
  result.target_tick = request.canonical.current_tick + 1U;
  if (request.observation.heads != request.canonical.heads ||
      request.decision.heads != request.canonical.heads) {
    result.status = CommandAdmissionStatus::StaleCanonicalFacts;
    return result;
  }
  if (request.decision.status != policy::DecisionStatus::Ready ||
      !request.decision.scalar_cpu_reference ||
      !request.decision.legal_catalog_member) {
    result.status = CommandAdmissionStatus::ReceiptNotReady;
    result.policy_status = request.decision.status;
    return result;
  }

  const policy::PolicyRequest proof_request{
      .observation = request.observation,
      .expected_heads = request.canonical.heads,
      .legal_intents = request.legal_intents,
      .deadline_universe_tick = request.canonical.current_tick,
      .work_budget_units = result.maximum_operation_count,
      .cancel_after_work_units = request.cancel_after_work_units,
      .cancellation_poll_work_units = request.cancellation_poll_work_units,
      .logical_worker_count = request.decision.logical_worker_count};
  const policy::DecisionReceipt replayed = policy::decide_scalar(proof_request);
  result.policy_status = replayed.status;
  result.operations = replayed.operations;
  result.maximum_operation_count = replayed.maximum_operation_count;
  if (replayed.status != policy::DecisionStatus::Ready) {
    result.status = policy_failure(replayed.status);
    return result;
  }

  std::array<std::byte, policy::kMaximumCanonicalReceiptBytes> policy_bytes{};
  const auto encoded_policy =
      policy::encode_decision_receipt_le(replayed, policy_bytes);
  if (encoded_policy.status != policy::EncodingStatus::Ready) {
    result.status = CommandAdmissionStatus::ReceiptMismatch;
    return result;
  }
  result.policy_receipt_digest = encoded_policy.digest;
  if (!same_ready_receipt(request.decision, replayed)) {
    result.status = CommandAdmissionStatus::ReceiptMismatch;
    return result;
  }

  const auto *actor = find_actor(request.canonical.actors, replayed.observer);
  if (actor == nullptr) {
    result.status = CommandAdmissionStatus::UnknownActor;
    return result;
  }
  if (actor->issuer_id != actor->actor_id) {
    result.status = CommandAdmissionStatus::CrossActor;
    return result;
  }

  const auto *binding =
      find_binding(request.canonical.intent_bindings, replayed.intent);
  if (binding == nullptr) {
    result.status = CommandAdmissionStatus::UnrepresentableIntent;
    return result;
  }
  if (request.canonical.contract_version == 1 && !is_v1_mapping(binding->mapping)) {
    result.status = CommandAdmissionStatus::UnsupportedContract;
    return result;
  }
  if (!intent_is_representable(*binding, request)) {
    result.status = CommandAdmissionStatus::IllegalCanonicalBinding;
    return result;
  }

  result.command = {.envelope_version = sim::kCommandEnvelopeVersion,
                    .session_id = request.canonical.session_id,
                    .target_tick = result.target_tick,
                    .issuer_id = actor->issuer_id,
                    .issuer_sequence = request.issuer_sequence,
                    .kind = action_for(binding->mapping),
                    .actor_id = actor->actor_id,
                    .ruleset_generation = request.canonical.ruleset_generation,
                    .content_compatibility_generation =
                        request.canonical.content_compatibility_generation,
                    .tick_pipeline_version = request.canonical.tick_pipeline_version};
  encode_payload(result.command, *binding, request.canonical);
  if (!valid_command_payload(result.command)) {
    result = {};
    result.status = CommandAdmissionStatus::IllegalCanonicalBinding;
    return result;
  }
  result.command_ready = true;
  result.status = CommandAdmissionStatus::Ready;
  return result;
}

EncodingReceipt encode_receipt_le(const CommandAdmissionReceipt &receipt,
                                  std::span<std::byte> output) noexcept {
  if (static_cast<std::uint8_t>(receipt.status) >
          static_cast<std::uint8_t>(CommandAdmissionStatus::InvalidCancellation) ||
      static_cast<std::uint8_t>(receipt.policy_status) >
          static_cast<std::uint8_t>(policy::DecisionStatus::BudgetExceeded) ||
      (receipt.command_ready &&
       (receipt.status != CommandAdmissionStatus::Ready ||
        !valid_command_payload(receipt.command))) ||
      (!receipt.command_ready && !command_is_zero(receipt.command))) {
    return {};
  }
  std::array<std::byte, kMaximumCanonicalAdmissionReceiptBytes> scratch{};
  Writer<kMaximumCanonicalAdmissionReceiptBytes> writer(scratch);
  writer.u32(kReceiptMagic);
  writer.u32(kCommandAdmissionContractVersion);
  writer.u8(static_cast<std::uint8_t>(receipt.status));
  writer.u8(static_cast<std::uint8_t>(receipt.policy_status));
  writer.u8(receipt.command_ready ? 1U : 0U);
  writer.u64(receipt.canonical_hash);
  writer.u64(receipt.target_tick);
  writer.u64(receipt.policy_receipt_digest);
  writer.u64(receipt.maximum_operation_count);
  writer.u64(receipt.operations.edges_examined);
  writer.u64(receipt.operations.actors_examined);
  writer.u64(receipt.operations.weather_examined);
  writer.u64(receipt.operations.objectives_examined);
  writer.u64(receipt.operations.legal_intents_examined);
  writer.u64(receipt.operations.cancellation_polls);
  emit_command(writer, receipt.command);
  if (!writer.ok()) return {};
  if (output.size() < writer.size())
    return {.status = EncodingStatus::BufferTooSmall};
  for (std::size_t index = 0; index < writer.size(); ++index)
    output[index] = scratch[index];
  return {.status = EncodingStatus::Ready,
          .bytes_written = writer.size(),
          .digest = writer.digest()};
}

static_assert(std::is_trivially_copyable_v<CanonicalActorBinding>);
static_assert(std::is_trivially_copyable_v<CanonicalIntentBinding>);
static_assert(std::is_trivially_copyable_v<CommandAdmissionReceipt>);

} // namespace latticewake::ai::command_admission
