#include "sim/progression/d5_deception_state.hpp"

namespace latticewake::sim::progression {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kStateDomain = UINT64_C(0x4435444543455031); // D5DECEP1
constexpr std::uint64_t kClaimDomain = UINT64_C(0x4435434c41494d31); // D5CLAIM1
constexpr std::uint64_t kTraceDomain = UINT64_C(0x4435545241434531); // D5TRACE1
constexpr std::uint64_t kConfrontDomain = UINT64_C(0x4435434f4e465231); // D5CONFR1

class Writer final {
public:
  void u8(std::uint8_t value) noexcept { value_ = (value_ ^ value) * kFnvPrime; }
  void u16(std::uint16_t value) noexcept {
    u8(static_cast<std::uint8_t>(value));
    u8(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  [[nodiscard]] std::uint64_t finish() const noexcept { return value_; }
private:
  std::uint64_t value_ = kFnvOffset;
};

[[nodiscard]] std::uint64_t derived_id(std::uint64_t domain,
                                       const D5ConsequenceState &source) noexcept {
  Writer writer;
  writer.u64(domain);
  writer.u64(source.continuity_digest);
  writer.u64(source.admitted_overlay_digest);
  writer.u64(source.canonical_head);
  writer.u64(source.scars[source.scar_count - 1U].predecessor.id);
  return writer.finish();
}

void record(Writer &writer, const D5EvidenceRecord &value) noexcept {
  writer.u64(value.evidence_id);
  writer.u64(value.truth_event_id);
  writer.u64(value.source_faction_content_id);
  writer.u8(static_cast<std::uint8_t>(value.kind));
  writer.u32(value.disclosed_fields);
  writer.u32(value.concealed_fields);
  writer.u16(value.confidence_basis_points);
  writer.u64(value.available_tick);
  writer.u64(value.causal_chain_head);
}

[[nodiscard]] bool valid_source(const D5ConsequenceState &source) noexcept {
  return source.version == kD5ConsequenceStateVersion &&
         source.dimension == kD5ConsequenceDimension &&
         source.choice == D5AftermathChoice::Unresolved &&
         source.route_condition == D5RouteCondition::LockedPendingAftermath &&
         !source.recovery_route_available && source.continuity_digest != 0U &&
         source.admitted_overlay_digest != 0U &&
         source.parent_d4_anchor_digest != 0U && source.canonical_head != 0U &&
         source.roster_count >= 2U && source.faction_count >= 2U &&
         source.scar_count != 0U &&
         source.state_digest == compute_d5_consequence_state_digest(source);
}

[[nodiscard]] bool populate(const D5ConsequenceState &source,
                            D5DeceptionState &output) noexcept {
  if (!valid_source(source)) return false;
  D5DeceptionState candidate{};
  candidate.continuity_digest = source.continuity_digest;
  candidate.admitted_overlay_digest = source.admitted_overlay_digest;
  candidate.parent_d4_anchor_digest = source.parent_d4_anchor_digest;
  candidate.consequence_head = source.canonical_head;
  candidate.deceiver_faction_content_id =
      source.factions[source.faction_count - 1U].content_id;
  candidate.harmed_faction_content_id = source.factions[0].content_id;
  candidate.harmed_actor = source.roster[0].identity;
  const auto &truth = source.scars[source.scar_count - 1U].predecessor;
  candidate.truth_event_id = truth.id;
  candidate.confrontation_event_id = derived_id(kConfrontDomain, source);
  candidate.player_belief_confidence_basis_points = 6500U;
  candidate.deceiver_belief_confidence_basis_points = 8500U;
  candidate.harmed_belief_confidence_basis_points = 9500U;
  candidate.evidence[0] = {
      .evidence_id = derived_id(kClaimDomain, source),
      .truth_event_id = truth.id,
      .source_faction_content_id = candidate.deceiver_faction_content_id,
      .kind = D5EvidenceKind::SanitizedFactionClaim,
      .disclosed_fields = kD5KnowledgeActor | kD5KnowledgeOutcome,
      .concealed_fields = kD5KnowledgeDownstreamEffects |
                          kD5KnowledgeVictims | kD5KnowledgeProvenance,
      .confidence_basis_points = 8500U,
      .available_tick = truth.observation_tick,
      .causal_chain_head = source.parent_d4_anchor_digest,
  };
  candidate.evidence[1] = {
      .evidence_id = derived_id(kTraceDomain, source),
      .truth_event_id = truth.id,
      .source_faction_content_id = candidate.harmed_faction_content_id,
      .kind = D5EvidenceKind::HarmedPartyCausalTrace,
      .disclosed_fields = kD5KnowledgeActor | kD5KnowledgeOutcome |
                          kD5KnowledgeDownstreamEffects |
                          kD5KnowledgeVictims | kD5KnowledgeProvenance,
      .concealed_fields = 0U,
      .confidence_basis_points = 9500U,
      .available_tick = truth.observation_tick,
      .causal_chain_head = source.parent_d4_anchor_digest,
  };
  candidate.available_evidence_count = 1U;
  candidate.evidence_chain_head = candidate.evidence[0].evidence_id;
  candidate.state_digest = compute_d5_deception_state_digest(candidate);
  output = candidate;
  return candidate.state_digest != 0U;
}

[[nodiscard]] bool exact_shape(const D5DeceptionState &state) noexcept {
  const bool phase_ready =
      (state.phase == D5RevelationPhase::AwaitingConfrontation &&
       state.available_evidence_count == 1U &&
       state.evidence_chain_head == state.evidence[0].evidence_id &&
       state.player_belief_confidence_basis_points == 6500U) ||
      (state.phase == D5RevelationPhase::Confronted &&
       state.available_evidence_count == 2U &&
       state.evidence_chain_head == state.evidence[1].evidence_id &&
       state.player_belief_confidence_basis_points == 9500U);
  return state.version == kD5DeceptionStateVersion &&
         state.dimension == kD5DeceptionDimension &&
         state.mode == D5DeceptionMode::ConcealDownstreamVictims && phase_ready &&
         state.continuity_digest != 0U && state.admitted_overlay_digest != 0U &&
         state.parent_d4_anchor_digest != 0U && state.consequence_head != 0U &&
         state.deceiver_faction_content_id != 0U &&
         state.harmed_faction_content_id != 0U &&
         state.deceiver_faction_content_id != state.harmed_faction_content_id &&
         state.harmed_actor.universe_generation != 0U &&
         state.harmed_actor.spawn_serial != 0U && state.truth_event_id != 0U &&
         state.confrontation_event_id != 0U &&
         state.deceiver_belief_confidence_basis_points == 8500U &&
         state.harmed_belief_confidence_basis_points == 9500U &&
         state.evidence[0].evidence_id != 0U && state.evidence[1].evidence_id != 0U &&
         state.evidence[0].evidence_id != state.evidence[1].evidence_id &&
         state.state_digest != 0U &&
         state.state_digest == compute_d5_deception_state_digest(state);
}

} // namespace

std::uint64_t compute_d5_deception_state_digest(
    const D5DeceptionState &state) noexcept {
  Writer writer;
  writer.u64(kStateDomain);
  writer.u32(state.version);
  writer.u8(state.dimension);
  writer.u8(static_cast<std::uint8_t>(state.phase));
  writer.u8(static_cast<std::uint8_t>(state.mode));
  writer.u64(state.continuity_digest);
  writer.u64(state.admitted_overlay_digest);
  writer.u64(state.parent_d4_anchor_digest);
  writer.u64(state.consequence_head);
  writer.u64(state.deceiver_faction_content_id);
  writer.u64(state.harmed_faction_content_id);
  writer.u64(state.harmed_actor.universe_generation);
  writer.u64(state.harmed_actor.spawn_serial);
  writer.u64(state.truth_event_id);
  writer.u64(state.confrontation_event_id);
  writer.u16(state.player_belief_confidence_basis_points);
  writer.u16(state.deceiver_belief_confidence_basis_points);
  writer.u16(state.harmed_belief_confidence_basis_points);
  for (const auto &entry : state.evidence) record(writer, entry);
  writer.u8(state.available_evidence_count);
  writer.u64(state.evidence_chain_head);
  return writer.finish();
}

D5DeceptionStatus derive_d5_deception_state(
    const D5ConsequenceState &consequence,
    D5DeceptionState &output) noexcept {
  D5DeceptionState candidate{};
  if (!populate(consequence, candidate) || !exact_shape(candidate))
    return D5DeceptionStatus::InvalidConsequence;
  output = candidate;
  return D5DeceptionStatus::Derived;
}

D5DeceptionStatus validate_d5_deception_state(
    const D5ConsequenceState &consequence,
    const D5DeceptionState &state) noexcept {
  if (!exact_shape(state)) return D5DeceptionStatus::InvalidState;
  D5DeceptionState derived{};
  if (!populate(consequence, derived)) return D5DeceptionStatus::InvalidConsequence;
  if (state.phase == D5RevelationPhase::Confronted) {
    derived.phase = D5RevelationPhase::Confronted;
    derived.available_evidence_count = 2U;
    derived.evidence_chain_head = derived.evidence[1].evidence_id;
    derived.player_belief_confidence_basis_points = 9500U;
    derived.state_digest = compute_d5_deception_state_digest(derived);
  }
  return state == derived ? D5DeceptionStatus::Derived
                          : D5DeceptionStatus::InvalidState;
}

D5DeceptionStatus confront_d5_deception(
    const D5ConsequenceState &consequence,
    const D5DeceptionState &current,
    const D5ConfrontationRequest &request,
    D5DeceptionState &output) noexcept {
  if (validate_d5_deception_state(consequence, current) !=
      D5DeceptionStatus::Derived)
    return D5DeceptionStatus::InvalidState;
  if (request.expected_evidence_chain_head != current.evidence_chain_head)
    return D5DeceptionStatus::StaleHead;
  if (current.phase == D5RevelationPhase::Confronted)
    return D5DeceptionStatus::DuplicateConfrontation;
  D5DeceptionState candidate = current;
  candidate.phase = D5RevelationPhase::Confronted;
  candidate.available_evidence_count = 2U;
  candidate.evidence_chain_head = candidate.evidence[1].evidence_id;
  candidate.player_belief_confidence_basis_points = 9500U;
  candidate.state_digest = compute_d5_deception_state_digest(candidate);
  if (!exact_shape(candidate)) return D5DeceptionStatus::InvalidState;
  output = candidate;
  return D5DeceptionStatus::Confronted;
}

} // namespace latticewake::sim::progression
