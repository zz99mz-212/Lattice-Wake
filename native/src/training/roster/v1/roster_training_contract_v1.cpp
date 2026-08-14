#include "training/roster/v1/roster_training_contract_v1.hpp"

#include <bit>
#include <cmath>
#include <limits>

namespace latticewake::training::roster::v1 {
namespace {

struct Hash final {
  std::uint64_t value = UINT64_C(14695981039346656037);
  void byte(const std::uint8_t input) noexcept {
    value ^= input;
    value *= UINT64_C(1099511628211);
  }
  void u16(const std::uint16_t input) noexcept {
    for (std::uint32_t shift = 0U; shift < 16U; shift += 8U)
      byte(static_cast<std::uint8_t>(input >> shift));
  }
  void u32(const std::uint32_t input) noexcept {
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(input >> shift));
  }
  void u64(const std::uint64_t input) noexcept {
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(input >> shift));
  }
  void i64(const std::int64_t input) noexcept {
    u64(std::bit_cast<std::uint64_t>(input));
  }
};

struct Work final {
  std::uint16_t used = kMinimumWorkUnitsV1;
  std::uint16_t ceiling = kMinimumWorkUnitsV1;
  bool exceeded = false;
  void add(const std::uint16_t amount = 1U) noexcept {
    if (amount > static_cast<std::uint16_t>(ceiling - used)) {
      exceeded = true;
      return;
    }
    used = static_cast<std::uint16_t>(used + amount);
  }
};

template <std::size_t Count>
[[nodiscard]] bool zero(const std::array<std::uint8_t, Count>& value) noexcept {
  for (const auto byte : value)
    if (byte != 0U) return false;
  return true;
}

[[nodiscard]] bool valid_role(const RosterRoleV1 role) noexcept {
  return role >= RosterRoleV1::WayfarerChampion &&
         role <= RosterRoleV1::BossComponent;
}

void hash_identity(Hash& hash, const IdentityPinsV1& identity) noexcept {
  hash.u64(identity.actor_identity);
  hash.u64(identity.content_identity);
  hash.u64(identity.doctrine_identity);
  hash.u64(identity.faction_identity);
  hash.u64(identity.embodiment_identity);
  hash.u32(identity.content_generation);
  hash.byte(static_cast<std::uint8_t>(identity.role));
  for (const auto byte : identity.reserved) hash.byte(byte);
}

[[nodiscard]] bool valid_identity(const IdentityPinsV1& identity) noexcept {
  return identity.actor_identity != 0U && identity.content_identity != 0U &&
         identity.doctrine_identity != 0U && identity.faction_identity != 0U &&
         identity.embodiment_identity != 0U && identity.content_generation != 0U &&
         identity.actor_identity != kLegacyGhostCounterfoldAliasV1 &&
         identity.actor_identity != kLegacyGhostTrailseekerAliasV1 &&
         valid_role(identity.role) && zero(identity.reserved);
}

[[nodiscard]] bool known_legacy_alias(const IdentityPinsV1& identity) noexcept {
  return identity.actor_identity == kLegacyGhostCounterfoldAliasV1 ||
         identity.actor_identity == kLegacyGhostTrailseekerAliasV1;
}

void hash_authority(Hash& hash, const AuthorityHashesV1& authority) noexcept {
  hash.u64(authority.replay_hash);
  hash.u64(authority.state_hash);
  hash.u64(authority.configuration_hash);
  hash.u64(authority.law_hash);
  hash.u64(authority.catalog_hash);
  hash.u64(authority.replay_tick);
  hash.u64(authority.state_tick);
}

[[nodiscard]] bool valid_authority(const AuthorityHashesV1& authority,
                                   const std::uint64_t tick) noexcept {
  return authority.replay_hash != 0U && authority.state_hash != 0U &&
         authority.configuration_hash != 0U && authority.law_hash != 0U &&
         authority.catalog_hash != 0U && authority.replay_tick == tick &&
         authority.state_tick == tick;
}

[[nodiscard]] bool is_current_counterfold_trailseeker_mismatch(
    const IdentityPinsV1& left, const IdentityPinsV1& right) noexcept {
  return (left.actor_identity == kCounterfoldActorIdentityV1 &&
          right.actor_identity == kTrailseekerActorIdentityV1) ||
         (left.actor_identity == kTrailseekerActorIdentityV1 &&
          right.actor_identity == kCounterfoldActorIdentityV1);
}

[[nodiscard]] IntentMaskV1 all_intent_bits() noexcept {
  return (UINT32_C(1) << static_cast<std::uint8_t>(IntentV1::Count)) - 1U;
}

[[nodiscard]] IntentMaskV1 role_intent_mask(const RosterRoleV1 role) noexcept {
  const auto common = intent_bit_v1(IntentV1::Hold) | intent_bit_v1(IntentV1::Move) |
                      intent_bit_v1(IntentV1::Q) | intent_bit_v1(IntentV1::W) |
                      intent_bit_v1(IntentV1::E) | intent_bit_v1(IntentV1::R) |
                      intent_bit_v1(IntentV1::Retreat);
  switch (role) {
    case RosterRoleV1::WayfarerChampion:
    case RosterRoleV1::AlliedChampion:
      return common | intent_bit_v1(IntentV1::D) | intent_bit_v1(IntentV1::F) |
             intent_bit_v1(IntentV1::Support);
    case RosterRoleV1::Echo:
      return common | intent_bit_v1(IntentV1::EchoMorph);
    case RosterRoleV1::OrdinaryEnemy:
      return common | intent_bit_v1(IntentV1::Pressure);
    case RosterRoleV1::EnemyChampion:
      return common | intent_bit_v1(IntentV1::D) | intent_bit_v1(IntentV1::F) |
             intent_bit_v1(IntentV1::Pressure) | intent_bit_v1(IntentV1::Counter);
    case RosterRoleV1::Boss:
    case RosterRoleV1::BossComponent:
      return common | intent_bit_v1(IntentV1::Pressure) |
             intent_bit_v1(IntentV1::BossTelegraph) |
             intent_bit_v1(IntentV1::BossCommit);
  }
  return 0U;
}

[[nodiscard]] std::uint8_t slot_for(const IntentV1 intent) noexcept {
  switch (intent) {
    case IntentV1::Q: return SlotQ;
    case IntentV1::W: return SlotW;
    case IntentV1::E: return SlotE;
    case IntentV1::R: return SlotR;
    case IntentV1::D: return SlotD;
    case IntentV1::F: return SlotF;
    default: return 0U;
  }
}

[[nodiscard]] bool empty_feature(const ObservationFeatureV1& feature) noexcept {
  return feature.value == 0 && feature.semantic == FeatureSemanticV1::Unused &&
         feature.index == 0U && zero(feature.reserved);
}

[[nodiscard]] bool empty_tell(const AccessibilityTellV1& tell) noexcept {
  return tell.tell_identity == 0U && tell.counter_identity == 0U &&
         tell.recovery_identity == 0U && tell.window_open_tick == 0U &&
         tell.window_close_tick == 0U && tell.modality_mask == 0U &&
         tell.semantic == TellSemanticV1::ActionCommitment && zero(tell.reserved);
}

[[nodiscard]] bool empty_boss_phase(const BossComponentPhaseV1& phase) noexcept {
  return phase.parent_identity == 0U && phase.component_identity == 0U &&
         phase.phase_head == 0U && phase.phase_generation == 0U &&
         phase.phase == BossPhaseV1::None && phase.component_ordinal == 0U &&
         phase.active == 0U && phase.retired == 0U;
}

[[nodiscard]] bool valid_tell(const AccessibilityTellV1& tell) noexcept {
  const auto secondary = static_cast<std::uint8_t>(TellAudio | TellText | TellHaptic | TellPattern);
  return tell.tell_identity != 0U && tell.counter_identity != 0U &&
         tell.recovery_identity != 0U && tell.window_open_tick <= tell.window_close_tick &&
         tell.semantic >= TellSemanticV1::ActionCommitment &&
         tell.semantic <= TellSemanticV1::BossPhase &&
         (tell.modality_mask & static_cast<std::uint8_t>(~kAllTellModalityBitsV1)) == 0U &&
         (tell.modality_mask & TellVisual) != 0U &&
         (tell.modality_mask & secondary) != 0U && zero(tell.reserved);
}

enum class ObservationValidity : std::uint8_t { Valid, Invalid, LabelLeakage };

[[nodiscard]] ObservationValidity validate_observation(
    const RosterObservationV1& observation, Work& work) noexcept {
  if (observation.contract_version != kContractVersionV1 ||
      !valid_identity(observation.identity) || observation.tick == 0U ||
      observation.dimension < 4U || observation.dimension > kMaximumAxesV1 ||
      observation.operational_axis_mask != operational_axis_mask_v1(observation.dimension) ||
      observation.observed_axis_mask == 0U ||
      (observation.observed_axis_mask &
       static_cast<std::uint16_t>(~observation.operational_axis_mask)) != 0U ||
      observation.legal_intent_mask == 0U ||
      (observation.legal_intent_mask & intent_bit_v1(IntentV1::Hold)) == 0U ||
      (observation.legal_intent_mask & ~all_intent_bits()) != 0U ||
      (observation.legal_intent_mask & ~role_intent_mask(observation.identity.role)) != 0U ||
      (observation.available_ability_slots &
       static_cast<std::uint8_t>(~kAllAbilitySlotBitsV1)) != 0U ||
      observation.feature_count > kMaximumFeaturesV1 ||
      observation.tell_count > kMaximumTellsV1) return ObservationValidity::Invalid;

  for (std::size_t axis = 0U; axis < kMaximumAxesV1; ++axis) {
    work.add();
    const auto bit = static_cast<std::uint16_t>(UINT16_C(1) << axis);
    if ((observation.observed_axis_mask & bit) == 0U &&
        observation.axis_values[axis] != 0) return ObservationValidity::Invalid;
  }
  for (const auto intent : {IntentV1::Q, IntentV1::W, IntentV1::E,
                            IntentV1::R, IntentV1::D, IntentV1::F}) {
    const auto slot = slot_for(intent);
    if ((observation.legal_intent_mask & intent_bit_v1(intent)) != 0U &&
        (observation.available_ability_slots & slot) == 0U)
      return ObservationValidity::Invalid;
  }
  for (std::size_t index = 0U; index < kMaximumFeaturesV1; ++index) {
    work.add();
    const auto& feature = observation.features[index];
    if (index >= observation.feature_count) {
      if (!empty_feature(feature)) return ObservationValidity::LabelLeakage;
      continue;
    }
    if (!zero(feature.reserved) || feature.semantic == FeatureSemanticV1::Unused)
      return ObservationValidity::Invalid;
    if (feature.semantic >= FeatureSemanticV1::TrainingLabel)
      return ObservationValidity::LabelLeakage;
    if (feature.semantic == FeatureSemanticV1::Cooldown && feature.index >= 6U)
      return ObservationValidity::Invalid;
  }
  bool has_boss_tell = false;
  for (std::size_t index = 0U; index < kMaximumTellsV1; ++index) {
    work.add();
    const auto& tell = observation.tells[index];
    if (index >= observation.tell_count) {
      if (!empty_tell(tell)) return ObservationValidity::Invalid;
      continue;
    }
    if (!valid_tell(tell)) return ObservationValidity::Invalid;
    has_boss_tell = has_boss_tell || tell.semantic == TellSemanticV1::BossPhase;
  }
  const bool boss = observation.identity.role == RosterRoleV1::Boss ||
                    observation.identity.role == RosterRoleV1::BossComponent;
  if (!boss) {
    if (!empty_boss_phase(observation.boss_phase)) return ObservationValidity::Invalid;
  } else {
    const auto& phase = observation.boss_phase;
    if (phase.parent_identity == 0U || phase.component_identity == 0U ||
        phase.phase_head == 0U || phase.phase_generation == 0U ||
        phase.phase == BossPhaseV1::None || phase.component_ordinal >= 8U ||
        phase.active > 1U || phase.retired > 1U ||
        (phase.phase == BossPhaseV1::Retired
             ? phase.active != 0U || phase.retired != 1U
             : phase.active != 1U || phase.retired != 0U) ||
        (phase.phase != BossPhaseV1::Retired && !has_boss_tell))
      return ObservationValidity::Invalid;
  }
  const auto committed_actions = observation.legal_intent_mask &
      ~(intent_bit_v1(IntentV1::Hold) | intent_bit_v1(IntentV1::Move) |
        intent_bit_v1(IntentV1::Retreat));
  if (committed_actions != 0U && observation.tell_count == 0U)
    return ObservationValidity::Invalid;
  return work.exceeded ? ObservationValidity::Invalid : ObservationValidity::Valid;
}

[[nodiscard]] bool valid_candidate(const IntentCandidateV1& candidate,
                                   const RosterObservationV1& observation) noexcept {
  if (candidate.selected_intent >= IntentV1::Count ||
      (observation.legal_intent_mask & intent_bit_v1(candidate.selected_intent)) == 0U)
    return false;
  std::size_t movement_count = 0U;
  for (std::size_t axis = 0U; axis < kMaximumAxesV1; ++axis) {
    const auto delta = candidate.axis_delta[axis];
    if (candidate.selected_intent == IntentV1::Move) {
      if (delta < -1 || delta > 1) return false;
      if (delta != 0) {
        const auto bit = static_cast<std::uint16_t>(UINT16_C(1) << axis);
        if ((observation.observed_axis_mask & bit) == 0U) return false;
        ++movement_count;
      }
    } else if (delta != 0) {
      return false;
    }
  }
  if (candidate.selected_intent == IntentV1::Move && movement_count != 1U)
    return false;
  if (candidate.selected_intent == IntentV1::BossTelegraph &&
      observation.boss_phase.phase != BossPhaseV1::Telegraph) return false;
  if (candidate.selected_intent == IntentV1::BossCommit &&
      observation.boss_phase.phase != BossPhaseV1::Commit) return false;
  return true;
}

[[nodiscard]] bool valid_fallback(const DeterministicFallbackV1& fallback,
                                  const RosterObservationV1& observation) noexcept {
  return fallback.fallback_policy_identity != 0U &&
         fallback.identity == observation.identity &&
         valid_candidate(fallback.candidate, observation);
}

[[nodiscard]] bool valid_model_output(const BoundedModelOutputV1& output,
                                      const RosterObservationV1& observation,
                                      Work& work) noexcept {
  if (output.available != 1U || output.score_count != kIntentCountV1 ||
      !zero(output.reserved) || output.execution.model_identity == 0U ||
      output.execution.backend_identity == 0U ||
      !valid_candidate(output.candidate, observation)) return false;
  const auto selected = static_cast<std::size_t>(output.candidate.selected_intent);
  for (std::size_t index = 0U; index < output.scores.size(); ++index) {
    work.add();
    const auto score = output.scores[index];
    if (!std::isfinite(score) || std::abs(score) > kMaximumModelScoreMagnitudeV1)
      return false;
    if (index != selected && output.scores[selected] <= score) return false;
  }
  return !work.exceeded;
}

void hash_candidate(Hash& hash, const IntentCandidateV1& candidate) noexcept {
  hash.byte(static_cast<std::uint8_t>(candidate.selected_intent));
  for (const auto delta : candidate.axis_delta)
    hash.byte(std::bit_cast<std::uint8_t>(delta));
}

void hash_tell(Hash& hash, const AccessibilityTellV1& tell) noexcept {
  hash.u64(tell.tell_identity); hash.u64(tell.counter_identity);
  hash.u64(tell.recovery_identity); hash.u64(tell.window_open_tick);
  hash.u64(tell.window_close_tick); hash.byte(static_cast<std::uint8_t>(tell.semantic));
  hash.byte(tell.modality_mask);
  for (const auto byte : tell.reserved) hash.byte(byte);
}

void hash_boss_phase(Hash& hash, const BossComponentPhaseV1& phase) noexcept {
  hash.u64(phase.parent_identity); hash.u64(phase.component_identity);
  hash.u64(phase.phase_head); hash.u32(phase.phase_generation);
  hash.byte(static_cast<std::uint8_t>(phase.phase)); hash.byte(phase.component_ordinal);
  hash.byte(phase.active); hash.byte(phase.retired);
}

[[nodiscard]] std::uint64_t proposal_digest(const IdentityPinsV1& identity,
                                            const IntentCandidateV1& candidate,
                                            const std::uint64_t fallback_identity) noexcept {
  Hash hash{}; hash_identity(hash, identity); hash_candidate(hash, candidate);
  hash.u64(fallback_identity); return hash.value;
}

[[nodiscard]] std::uint64_t execution_digest(
    const NonCanonicalExecutionV1& execution) noexcept {
  Hash hash{}; hash.u64(execution.model_identity); hash.u64(execution.provider_identity);
  hash.u64(execution.hardware_identity); hash.u64(execution.backend_identity);
  hash.u64(execution.driver_identity); return hash.value;
}

void hash_provenance(Hash& hash, const DatasetProvenanceV1& value) noexcept {
  hash.u64(value.dataset_identity); hash.u64(value.source_artifact_hash);
  hash.u64(value.source_license_hash); hash.u64(value.generator_build_hash);
  hash.u64(value.replay_verifier_hash); hash.u64(value.privacy_policy_hash);
  hash.u64(value.poison_scan_hash); hash.byte(static_cast<std::uint8_t>(value.license_class));
  hash.byte(value.rights_cleared); hash.byte(value.poison_scan_passed);
  hash.byte(value.private_player_data); hash.byte(value.consent_present);
  hash.byte(value.network_source); for (const auto byte : value.reserved) hash.byte(byte);
}

[[nodiscard]] std::uint64_t provenance_digest(const DatasetProvenanceV1& value) noexcept {
  Hash hash{}; hash_provenance(hash, value); return hash.value;
}

[[nodiscard]] bool valid_provenance(const DatasetProvenanceV1& value) noexcept {
  return value.dataset_identity != 0U && value.source_artifact_hash != 0U &&
         value.source_license_hash != 0U && value.generator_build_hash != 0U &&
         value.replay_verifier_hash != 0U && value.privacy_policy_hash != 0U &&
         value.poison_scan_hash != 0U &&
         value.license_class >= LicenseClassV1::ProjectGenerated &&
         value.license_class <= LicenseClassV1::ApprovedThirdParty &&
         value.rights_cleared == 1U && value.poison_scan_passed == 1U &&
         value.private_player_data <= 1U && value.consent_present <= 1U &&
         value.network_source == 0U &&
         (value.private_player_data == 0U || value.consent_present == 1U) &&
         zero(value.reserved);
}

[[nodiscard]] bool valid_promotion_level(const DatasetPromotionLevelV1 level) noexcept {
  return level >= DatasetPromotionLevelV1::ProvenanceAdmitted &&
         level <= DatasetPromotionLevelV1::ReleaseCandidate;
}

[[nodiscard]] std::uint64_t policy_digest(
    const EvaluationThresholdPolicyV1& value) noexcept {
  Hash hash{}; hash.u32(value.maximum_illegal_intents_ppm);
  hash.u32(value.maximum_observation_leaks); hash.u32(value.maximum_deadline_misses_ppm);
  hash.u32(value.minimum_fallback_success_ppm); hash.u32(value.minimum_determinism_ppm);
  hash.u32(std::bit_cast<std::uint32_t>(value.minimum_tactical_lift_millipercent));
  hash.u64(value.maximum_total_path_p95_ns); hash.u64(value.maximum_peak_resident_bytes);
  return hash.value;
}

[[nodiscard]] std::uint64_t measurement_digest(
    const EvaluationMeasurementsV1& value) noexcept {
  Hash hash{}; hash.u64(value.measurement_receipt_hash); hash.u64(value.evaluation_receipt_hash);
  hash.u64(value.baseline_receipt_hash); hash.u64(value.runtime_journey_receipt_hash);
  hash.u64(value.release_audit_receipt_hash); hash.u64(value.total_path_p95_ns);
  hash.u64(value.peak_resident_bytes); hash.u32(value.evaluated_decisions);
  hash.u32(value.illegal_intents); hash.u32(value.observation_leaks);
  hash.u32(value.deadline_misses); hash.u32(value.fallback_attempts);
  hash.u32(value.fallback_successes); hash.u32(value.deterministic_matches);
  hash.u32(std::bit_cast<std::uint32_t>(value.tactical_lift_millipercent));
  return hash.value;
}

}  // namespace

std::uint16_t operational_axis_mask_v1(const std::uint8_t dimension) noexcept {
  if (dimension < 4U || dimension > kMaximumAxesV1) return 0U;
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

std::uint64_t canonical_identity_digest_v1(const IdentityPinsV1& identity) noexcept {
  Hash hash{}; hash_identity(hash, identity); return hash.value;
}

std::uint64_t canonical_authority_digest_v1(const AuthorityHashesV1& authority) noexcept {
  Hash hash{}; hash_authority(hash, authority); return hash.value;
}

std::uint64_t canonical_observation_digest_v1(
    const RosterObservationV1& observation) noexcept {
  Hash hash{}; hash.u32(observation.contract_version); hash_identity(hash, observation.identity);
  hash.u64(observation.tick); hash.u16(observation.operational_axis_mask);
  hash.u16(observation.observed_axis_mask); hash.u32(observation.legal_intent_mask);
  hash.byte(observation.dimension); hash.byte(observation.available_ability_slots);
  hash.byte(observation.feature_count); hash.byte(observation.tell_count);
  for (const auto axis : observation.axis_values) hash.i64(axis);
  for (const auto& feature : observation.features) {
    hash.i64(feature.value); hash.byte(static_cast<std::uint8_t>(feature.semantic));
    hash.byte(feature.index); for (const auto byte : feature.reserved) hash.byte(byte);
  }
  for (const auto& tell : observation.tells) hash_tell(hash, tell);
  hash_boss_phase(hash, observation.boss_phase);
  return hash.value;
}

std::uint64_t canonical_label_digest_v1(const IdentityPinsV1& identity,
                                        const IntentV1 intent) noexcept {
  Hash hash{}; hash_identity(hash, identity); hash.byte(static_cast<std::uint8_t>(intent));
  return hash.value;
}

std::uint64_t canonical_training_record_digest_v1(
    const TrainingRecordV1& record) noexcept {
  Hash hash{}; hash.u32(record.contract_version); hash.u32(record.sequence_in_episode);
  hash.u64(record.episode_identity); hash.u64(record.deterministic_seed);
  hash.u64(canonical_observation_digest_v1(record.observation));
  hash_authority(hash, record.authority); hash_identity(hash, record.label.identity);
  hash.byte(static_cast<std::uint8_t>(record.label.selected_intent));
  for (const auto byte : record.label.reserved) hash.byte(byte);
  hash.u64(record.label.canonical_label_digest); hash_identity(hash, record.fallback.identity);
  hash.u64(record.fallback.fallback_policy_identity); hash_candidate(hash, record.fallback.candidate);
  hash_provenance(hash, record.provenance); hash.u64(record.reward_policy_hash);
  hash.i64(record.reward_microunits); return hash.value;
}

InferenceStatusV1 propose_legal_intent_v1(const InferenceRequestV1& request,
                                          InferenceOutputV1& output) noexcept {
  if (request.cancellation_requested > 1U || !zero(request.reserved) ||
      request.work_ceiling < kMinimumWorkUnitsV1 ||
      request.work_ceiling > kMaximumWorkUnitsV1 || request.observation == nullptr)
    return InferenceStatusV1::InvalidRequest;
  if (request.cancellation_requested == 1U) return InferenceStatusV1::Cancelled;
  if (known_legacy_alias(request.expected_identity) ||
      known_legacy_alias(request.observation->identity) ||
      known_legacy_alias(request.fallback.identity))
    return InferenceStatusV1::IdentityAlias;
  Work work{.used = kMinimumWorkUnitsV1, .ceiling = request.work_ceiling};
  const auto observation_status = validate_observation(*request.observation, work);
  if (work.exceeded) return InferenceStatusV1::WorkBudgetExceeded;
  if (observation_status != ObservationValidity::Valid)
    return InferenceStatusV1::InvalidObservation;
  if (is_current_counterfold_trailseeker_mismatch(request.expected_identity,
                                                  request.observation->identity))
    return InferenceStatusV1::CounterfoldTrailseekerMismatch;
  if (!valid_identity(request.expected_identity) ||
      request.expected_identity != request.observation->identity)
    return InferenceStatusV1::IdentityMismatch;
  if (!valid_authority(request.authority, request.observation->tick) ||
      !valid_authority(request.expected_authority, request.observation->tick) ||
      request.authority != request.expected_authority ||
      request.decision_tick != request.observation->tick)
    return InferenceStatusV1::StaleAuthority;
  if (!valid_fallback(request.fallback, *request.observation))
    return InferenceStatusV1::MissingFallback;

  const bool before_deadline = request.decision_tick <= request.deadline_tick;
  const bool model_ready = before_deadline &&
      valid_model_output(request.model_output, *request.observation, work);
  if (work.exceeded) return InferenceStatusV1::WorkBudgetExceeded;
  const auto& chosen = model_ready ? request.model_output.candidate
                                   : request.fallback.candidate;
  InferenceOutputV1 candidate{};
  candidate.proposal.identity = request.observation->identity;
  candidate.proposal.candidate = chosen;
  candidate.proposal.fallback_policy_identity =
      request.fallback.fallback_policy_identity;
  candidate.proposal.source = model_ready ? ProposalSourceV1::Model
                                          : ProposalSourceV1::DeterministicFallback;
  candidate.proposal.canonical_digest = proposal_digest(
      candidate.proposal.identity, chosen, candidate.proposal.fallback_policy_identity);
  candidate.receipt.used_fallback = !model_ready;
  candidate.receipt.observation_digest =
      canonical_observation_digest_v1(*request.observation);
  candidate.receipt.authority_digest = canonical_authority_digest_v1(request.authority);
  candidate.receipt.canonical_proposal_digest = candidate.proposal.canonical_digest;
  candidate.receipt.noncanonical_execution_digest =
      model_ready ? execution_digest(request.model_output.execution) : 0U;
  candidate.receipt.decision_tick = request.decision_tick;
  candidate.receipt.work_units = work.used;
  output = candidate;
  return model_ready ? InferenceStatusV1::ReadyModel
                     : InferenceStatusV1::ReadyFallback;
}

TrainingStatusV1 validate_training_record_v1(
    const TrainingValidationRequestV1& request,
    TrainingValidationReceiptV1& output) noexcept {
  if (request.cancellation_requested > 1U || !zero(request.reserved) ||
      request.record == nullptr || request.work_ceiling < kMinimumWorkUnitsV1 ||
      request.work_ceiling > kMaximumWorkUnitsV1)
    return TrainingStatusV1::InvalidRequest;
  if (request.cancellation_requested == 1U) return TrainingStatusV1::Cancelled;
  Work work{.used = kMinimumWorkUnitsV1, .ceiling = request.work_ceiling};
  const auto& record = *request.record;
  if (record.contract_version != kContractVersionV1 || record.episode_identity == 0U ||
      record.deterministic_seed == 0U || record.reward_policy_hash == 0U)
    return TrainingStatusV1::InvalidRequest;
  if (known_legacy_alias(request.expected_identity) ||
      known_legacy_alias(record.observation.identity) ||
      known_legacy_alias(record.label.identity) ||
      known_legacy_alias(record.fallback.identity))
    return TrainingStatusV1::IdentityAlias;
  const auto observation_status = validate_observation(record.observation, work);
  if (work.exceeded) return TrainingStatusV1::WorkBudgetExceeded;
  if (observation_status == ObservationValidity::LabelLeakage)
    return TrainingStatusV1::LabelLeakage;
  if (observation_status != ObservationValidity::Valid)
    return TrainingStatusV1::InvalidRequest;
  if (is_current_counterfold_trailseeker_mismatch(request.expected_identity,
                                                  record.observation.identity) ||
      is_current_counterfold_trailseeker_mismatch(record.observation.identity,
                                                  record.label.identity))
    return TrainingStatusV1::CounterfoldTrailseekerMismatch;
  if (!valid_identity(request.expected_identity) ||
      request.expected_identity != record.observation.identity)
    return TrainingStatusV1::IdentityMismatch;
  if (!valid_authority(record.authority, record.observation.tick) ||
      record.authority != request.expected_authority ||
      record.observation.tick > request.deadline_tick)
    return TrainingStatusV1::StaleReplayOrState;
  if (!valid_identity(record.label.identity) || !zero(record.label.reserved) ||
      record.label.identity != record.observation.identity ||
      record.label.canonical_label_digest !=
          canonical_label_digest_v1(record.label.identity, record.label.selected_intent))
    return TrainingStatusV1::LabelAliasOrLaundering;
  if (record.label.selected_intent >= IntentV1::Count ||
      (record.observation.legal_intent_mask &
       intent_bit_v1(record.label.selected_intent)) == 0U)
    return TrainingStatusV1::IllegalIntent;
  IntentCandidateV1 selected{}; selected.selected_intent = record.label.selected_intent;
  if (!valid_candidate(selected, record.observation)) return TrainingStatusV1::IllegalIntent;
  if (!valid_fallback(record.fallback, record.observation))
    return TrainingStatusV1::MissingFallback;
  if (!valid_provenance(record.provenance)) return TrainingStatusV1::ProvenanceRejected;
  if (record.record_digest == 0U ||
      record.record_digest != canonical_training_record_digest_v1(record))
    return TrainingStatusV1::CorruptRecord;
  TrainingValidationReceiptV1 candidate{};
  candidate.record_digest = record.record_digest;
  candidate.authority_digest = canonical_authority_digest_v1(record.authority);
  candidate.provenance_digest = provenance_digest(record.provenance);
  candidate.work_units = work.used;
  output = candidate;
  return TrainingStatusV1::Ready;
}

PromotionStatusV1 evaluate_promotion_policy_v1(
    const PromotionRequestV1& request, PromotionReceiptV1& output) noexcept {
  if (request.cancellation_requested > 1U || !zero(request.reserved) ||
      !valid_promotion_level(request.requested_level))
    return PromotionStatusV1::InvalidRequest;
  if (request.cancellation_requested == 1U) return PromotionStatusV1::Cancelled;
  if (!valid_provenance(request.provenance)) return PromotionStatusV1::ProvenanceRejected;
  const auto& policy = request.policy;
  if (policy.maximum_illegal_intents_ppm > 1000000U ||
      policy.maximum_deadline_misses_ppm > 1000000U ||
      policy.minimum_fallback_success_ppm > 1000000U ||
      policy.minimum_determinism_ppm > 1000000U ||
      policy.maximum_total_path_p95_ns == 0U ||
      policy.maximum_peak_resident_bytes == 0U)
    return PromotionStatusV1::InvalidRequest;
  const auto& measured = request.measurements;
  if (request.requested_level >= DatasetPromotionLevelV1::ReproducibleEvaluation) {
    if (measured.measurement_receipt_hash == 0U || measured.evaluation_receipt_hash == 0U)
      return PromotionStatusV1::MissingReceiptLevel;
    if (measured.evaluated_decisions == 0U ||
        measured.illegal_intents > measured.evaluated_decisions ||
        measured.deadline_misses > measured.evaluated_decisions ||
        measured.deterministic_matches > measured.evaluated_decisions ||
        measured.fallback_successes > measured.fallback_attempts)
      return PromotionStatusV1::InvalidRequest;
    constexpr std::uint64_t kPartsPerMillion = UINT64_C(1000000);
    const auto decisions = static_cast<std::uint64_t>(measured.evaluated_decisions);
    const bool thresholds_met =
        static_cast<std::uint64_t>(measured.illegal_intents) * kPartsPerMillion <=
            static_cast<std::uint64_t>(policy.maximum_illegal_intents_ppm) * decisions &&
        measured.observation_leaks <= policy.maximum_observation_leaks &&
        static_cast<std::uint64_t>(measured.deadline_misses) * kPartsPerMillion <=
            static_cast<std::uint64_t>(policy.maximum_deadline_misses_ppm) * decisions &&
        measured.fallback_attempts != 0U &&
        static_cast<std::uint64_t>(measured.fallback_successes) * kPartsPerMillion >=
            static_cast<std::uint64_t>(policy.minimum_fallback_success_ppm) *
                static_cast<std::uint64_t>(measured.fallback_attempts) &&
        static_cast<std::uint64_t>(measured.deterministic_matches) * kPartsPerMillion >=
            static_cast<std::uint64_t>(policy.minimum_determinism_ppm) * decisions &&
        measured.total_path_p95_ns <= policy.maximum_total_path_p95_ns &&
        measured.peak_resident_bytes <= policy.maximum_peak_resident_bytes;
    if (!thresholds_met) return PromotionStatusV1::ThresholdNotMet;
  }
  if (request.requested_level >= DatasetPromotionLevelV1::MatchedBaseline &&
      (measured.baseline_receipt_hash == 0U ||
       measured.tactical_lift_millipercent < policy.minimum_tactical_lift_millipercent))
    return measured.baseline_receipt_hash == 0U ? PromotionStatusV1::MissingReceiptLevel
                                                : PromotionStatusV1::ThresholdNotMet;
  if (request.requested_level >= DatasetPromotionLevelV1::IntegratedRuntimeJourney &&
      measured.runtime_journey_receipt_hash == 0U)
    return PromotionStatusV1::MissingReceiptLevel;
  if (request.requested_level >= DatasetPromotionLevelV1::ReleaseCandidate &&
      measured.release_audit_receipt_hash == 0U)
    return PromotionStatusV1::MissingReceiptLevel;
  PromotionReceiptV1 candidate{};
  candidate.contract_eligible_level = request.requested_level;
  candidate.provenance_digest = provenance_digest(request.provenance);
  candidate.policy_digest = policy_digest(request.policy);
  candidate.submitted_measurement_digest = measurement_digest(request.measurements);
  output = candidate;
  return PromotionStatusV1::PolicyEligible;
}

}  // namespace latticewake::training::roster::v1
