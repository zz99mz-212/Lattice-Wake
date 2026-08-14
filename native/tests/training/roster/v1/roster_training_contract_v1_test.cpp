#include "training/roster/v1/roster_training_contract_v1.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace roster = latticewake::training::roster::v1;

namespace {

void expect(const bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

roster::IdentityPinsV1 counterfold_identity() {
  return {.actor_identity = roster::kCounterfoldActorIdentityV1,
          .content_identity = 101U,
          .doctrine_identity = 102U,
          .faction_identity = 103U,
          .embodiment_identity = 104U,
          .content_generation = 2U,
          .role = roster::RosterRoleV1::Echo};
}

roster::AccessibilityTellV1 action_tell(const std::uint64_t tick) {
  return {.tell_identity = 201U,
          .counter_identity = 202U,
          .recovery_identity = 203U,
          .window_open_tick = tick,
          .window_close_tick = tick + 2U,
          .semantic = roster::TellSemanticV1::ActionCommitment,
          .modality_mask = static_cast<std::uint8_t>(
              roster::TellVisual | roster::TellAudio | roster::TellText)};
}

roster::RosterObservationV1 echo_observation() {
  roster::RosterObservationV1 value{};
  value.identity = counterfold_identity();
  value.tick = 50U;
  value.dimension = 4U;
  value.operational_axis_mask = roster::operational_axis_mask_v1(4U);
  value.observed_axis_mask = value.operational_axis_mask;
  value.legal_intent_mask = roster::intent_bit_v1(roster::IntentV1::Hold) |
                            roster::intent_bit_v1(roster::IntentV1::Move) |
                            roster::intent_bit_v1(roster::IntentV1::Q) |
                            roster::intent_bit_v1(roster::IntentV1::EchoMorph);
  value.available_ability_slots = roster::SlotQ;
  value.axis_values[0] = 4;
  value.axis_values[1] = -3;
  value.feature_count = 2U;
  value.features[0] = {.value = 80,
                       .semantic = roster::FeatureSemanticV1::ActorHealth};
  value.features[1] = {.value = 3,
                       .semantic = roster::FeatureSemanticV1::VisibleThreatDistance};
  value.tell_count = 1U;
  value.tells[0] = action_tell(value.tick);
  return value;
}

roster::AuthorityHashesV1 authority() {
  return {.replay_hash = 301U,
          .state_hash = 302U,
          .configuration_hash = 303U,
          .law_hash = 304U,
          .catalog_hash = 305U,
          .replay_tick = 50U,
          .state_tick = 50U};
}

roster::DeterministicFallbackV1 fallback(
    const roster::RosterObservationV1& observation) {
  roster::DeterministicFallbackV1 value{};
  value.identity = observation.identity;
  value.fallback_policy_identity = 401U;
  value.candidate.selected_intent = roster::IntentV1::Hold;
  return value;
}

roster::BoundedModelOutputV1 model_output(const roster::IntentV1 selected) {
  roster::BoundedModelOutputV1 value{};
  value.available = 1U;
  value.score_count = static_cast<std::uint8_t>(roster::kIntentCountV1);
  value.candidate.selected_intent = selected;
  value.scores.fill(-100.0);
  value.scores[static_cast<std::size_t>(selected)] = 10.0;
  value.execution = {.model_identity = 501U,
                     .provider_identity = 502U,
                     .hardware_identity = 503U,
                     .backend_identity = 504U,
                     .driver_identity = 505U};
  return value;
}

roster::InferenceRequestV1 inference_request(
    const roster::RosterObservationV1& observation) {
  roster::InferenceRequestV1 value{};
  value.observation = &observation;
  value.expected_identity = observation.identity;
  value.authority = authority();
  value.expected_authority = authority();
  value.fallback = fallback(observation);
  value.model_output = model_output(roster::IntentV1::Q);
  value.decision_tick = observation.tick;
  value.deadline_tick = observation.tick;
  value.work_ceiling = roster::kMaximumWorkUnitsV1;
  return value;
}

roster::DatasetProvenanceV1 provenance() {
  return {.dataset_identity = 601U,
          .source_artifact_hash = 602U,
          .source_license_hash = 603U,
          .generator_build_hash = 604U,
          .replay_verifier_hash = 605U,
          .privacy_policy_hash = 606U,
          .poison_scan_hash = 607U,
          .license_class = roster::LicenseClassV1::ProjectGenerated,
          .rights_cleared = 1U,
          .poison_scan_passed = 1U};
}

roster::TrainingRecordV1 training_record() {
  roster::TrainingRecordV1 value{};
  value.sequence_in_episode = 3U;
  value.episode_identity = 701U;
  value.deterministic_seed = 702U;
  value.observation = echo_observation();
  value.authority = authority();
  value.label.identity = value.observation.identity;
  value.label.selected_intent = roster::IntentV1::Q;
  value.label.canonical_label_digest = roster::canonical_label_digest_v1(
      value.label.identity, value.label.selected_intent);
  value.fallback = fallback(value.observation);
  value.provenance = provenance();
  value.reward_policy_hash = 703U;
  value.reward_microunits = 10;
  value.record_digest = roster::canonical_training_record_digest_v1(value);
  return value;
}

roster::TrainingValidationRequestV1 training_request(
    const roster::TrainingRecordV1& record) {
  roster::TrainingValidationRequestV1 value{};
  value.record = &record;
  value.expected_identity = record.observation.identity;
  value.expected_authority = authority();
  value.deadline_tick = record.observation.tick;
  value.work_ceiling = roster::kMaximumWorkUnitsV1;
  return value;
}

void reseal(roster::TrainingRecordV1& record) {
  record.record_digest = roster::canonical_training_record_digest_v1(record);
}

void test_model_fallback_noncanonical_metadata_and_atomicity() {
  const auto observation = echo_observation();
  auto request = inference_request(observation);
  roster::InferenceOutputV1 first{};
  expect(roster::propose_legal_intent_v1(request, first) ==
             roster::InferenceStatusV1::ReadyModel &&
             first.proposal.candidate.selected_intent == roster::IntentV1::Q &&
             first.proposal.source == roster::ProposalSourceV1::Model &&
             !first.receipt.runtime_authority && !first.receipt.used_fallback,
         "a bounded model emits only a non-authoritative legal proposal");

  auto changed_backend = request;
  changed_backend.model_output.execution.model_identity += 1000U;
  changed_backend.model_output.execution.provider_identity += 1000U;
  changed_backend.model_output.execution.hardware_identity += 1000U;
  changed_backend.model_output.execution.backend_identity += 1000U;
  changed_backend.model_output.execution.driver_identity += 1000U;
  roster::InferenceOutputV1 second{};
  expect(roster::propose_legal_intent_v1(changed_backend, second) ==
             roster::InferenceStatusV1::ReadyModel &&
             first.proposal.canonical_digest == second.proposal.canonical_digest &&
             first.receipt.noncanonical_execution_digest !=
                 second.receipt.noncanonical_execution_digest,
         "provider model hardware backend and driver receipts stay noncanonical");

  auto expired = request;
  expired.deadline_tick = expired.decision_tick - 1U;
  roster::InferenceOutputV1 late{};
  expect(roster::propose_legal_intent_v1(expired, late) ==
             roster::InferenceStatusV1::ReadyFallback &&
             late.proposal.candidate.selected_intent == roster::IntentV1::Hold &&
             late.proposal.source == roster::ProposalSourceV1::DeterministicFallback &&
             late.receipt.used_fallback,
         "a late model selects the pinned deterministic legal fallback");

  auto cancelled = request;
  cancelled.cancellation_requested = 1U;
  roster::InferenceOutputV1 unchanged{};
  unchanged.proposal.canonical_digest = 0xabcdefU;
  expect(roster::propose_legal_intent_v1(cancelled, unchanged) ==
             roster::InferenceStatusV1::Cancelled &&
             unchanged.proposal.canonical_digest == 0xabcdefU,
         "cancellation preserves atomic proposal publication");
  auto missing = request;
  missing.fallback.fallback_policy_identity = 0U;
  expect(roster::propose_legal_intent_v1(missing, unchanged) ==
             roster::InferenceStatusV1::MissingFallback &&
             unchanged.proposal.canonical_digest == 0xabcdefU,
         "a missing deterministic fallback rejects atomically");
  auto identity_alias = request;
  identity_alias.expected_identity.actor_identity =
      roster::kTrailseekerActorIdentityV1;
  expect(roster::propose_legal_intent_v1(identity_alias, unchanged) ==
             roster::InferenceStatusV1::CounterfoldTrailseekerMismatch &&
             unchanged.proposal.canonical_digest == 0xabcdefU,
         "inference rejects the current Counterfold Trailseeker identity alias");
  for (const auto legacy_alias : {roster::kLegacyGhostCounterfoldAliasV1,
                                  roster::kLegacyGhostTrailseekerAliasV1}) {
    auto legacy = request;
    legacy.expected_identity.actor_identity = legacy_alias;
    auto legacy_observation = observation;
    legacy_observation.identity.actor_identity = legacy_alias;
    legacy.observation = &legacy_observation;
    legacy.fallback.identity = legacy_observation.identity;
    expect(roster::propose_legal_intent_v1(legacy, unchanged) ==
               roster::InferenceStatusV1::IdentityAlias &&
               unchanged.proposal.canonical_digest == 0xabcdefU,
           "a source-known ghost alias cannot become an inference actor identity");
  }
  auto forged_catalog = request;
  forged_catalog.authority.catalog_hash += 1U;
  expect(roster::propose_legal_intent_v1(forged_catalog, unchanged) ==
             roster::InferenceStatusV1::StaleAuthority &&
             unchanged.proposal.canonical_digest == 0xabcdefU,
         "inference catalog authority must equal the consumer-owned expectation");
  auto under_budget = request;
  under_budget.work_ceiling = roster::kMinimumWorkUnitsV1;
  expect(roster::propose_legal_intent_v1(under_budget, unchanged) ==
             roster::InferenceStatusV1::WorkBudgetExceeded &&
             unchanged.proposal.canonical_digest == 0xabcdefU,
         "bounded work exhaustion leaves proposal output untouched");
}

void test_illegal_and_nonfinite_model_outputs_fall_back() {
  const auto observation = echo_observation();
  auto request = inference_request(observation);
  request.model_output = model_output(roster::IntentV1::F);
  roster::InferenceOutputV1 output{};
  expect(roster::propose_legal_intent_v1(request, output) ==
             roster::InferenceStatusV1::ReadyFallback &&
             output.proposal.candidate.selected_intent == roster::IntentV1::Hold,
         "an illegal model action cannot cross the proposal boundary");

  request = inference_request(observation);
  request.model_output.scores[static_cast<std::size_t>(roster::IntentV1::Q)] =
      std::numeric_limits<double>::quiet_NaN();
  expect(roster::propose_legal_intent_v1(request, output) ==
             roster::InferenceStatusV1::ReadyFallback,
         "NaN model output activates deterministic fallback");
  request = inference_request(observation);
  request.model_output.scores[static_cast<std::size_t>(roster::IntentV1::Q)] =
      std::numeric_limits<double>::infinity();
  expect(roster::propose_legal_intent_v1(request, output) ==
             roster::InferenceStatusV1::ReadyFallback,
         "infinite model output activates deterministic fallback");
  request = inference_request(observation);
  request.model_output.scores[static_cast<std::size_t>(roster::IntentV1::Q)] =
      roster::kMaximumModelScoreMagnitudeV1 * 2.0;
  expect(roster::propose_legal_intent_v1(request, output) ==
             roster::InferenceStatusV1::ReadyFallback,
         "overflow-scale model output activates deterministic fallback");
}

void test_dimensions_slots_and_boss_phase_are_operational() {
  for (std::uint8_t dimension = 4U; dimension <= 12U; ++dimension) {
    auto observation = echo_observation();
    observation.dimension = dimension;
    observation.operational_axis_mask = roster::operational_axis_mask_v1(dimension);
    observation.observed_axis_mask = observation.operational_axis_mask;
    auto request = inference_request(observation);
    request.authority.replay_tick = observation.tick;
    request.authority.state_tick = observation.tick;
    roster::InferenceOutputV1 output{};
    expect(roster::propose_legal_intent_v1(request, output) ==
               roster::InferenceStatusV1::ReadyModel,
           "each D4-D12 exact operational axis mask is admitted");
  }
  auto bad_axis = echo_observation();
  bad_axis.operational_axis_mask ^= UINT16_C(1) << 4U;
  auto bad_axis_request = inference_request(bad_axis);
  roster::InferenceOutputV1 output{};
  expect(roster::propose_legal_intent_v1(bad_axis_request, output) ==
             roster::InferenceStatusV1::InvalidObservation,
         "a decorative or incomplete dimension mask rejects");

  auto champion = echo_observation();
  champion.identity.role = roster::RosterRoleV1::AlliedChampion;
  champion.identity.actor_identity = 801U;
  champion.legal_intent_mask = roster::intent_bit_v1(roster::IntentV1::Hold) |
      roster::intent_bit_v1(roster::IntentV1::Q) |
      roster::intent_bit_v1(roster::IntentV1::W) |
      roster::intent_bit_v1(roster::IntentV1::E) |
      roster::intent_bit_v1(roster::IntentV1::R) |
      roster::intent_bit_v1(roster::IntentV1::D) |
      roster::intent_bit_v1(roster::IntentV1::F);
  champion.available_ability_slots = roster::kAllAbilitySlotBitsV1;
  auto champion_request = inference_request(champion);
  champion_request.expected_identity = champion.identity;
  champion_request.fallback = fallback(champion);
  champion_request.model_output = model_output(roster::IntentV1::F);
  expect(roster::propose_legal_intent_v1(champion_request, output) ==
             roster::InferenceStatusV1::ReadyModel,
         "Q W E R and D F are explicit bounded legal slots");

  auto boss = echo_observation();
  boss.identity.role = roster::RosterRoleV1::BossComponent;
  boss.identity.actor_identity = 901U;
  boss.legal_intent_mask = roster::intent_bit_v1(roster::IntentV1::Hold) |
                           roster::intent_bit_v1(roster::IntentV1::BossTelegraph);
  boss.available_ability_slots = 0U;
  boss.tells[0].semantic = roster::TellSemanticV1::BossPhase;
  boss.boss_phase = {.parent_identity = 902U,
                     .component_identity = 903U,
                     .phase_head = 904U,
                     .phase_generation = 1U,
                     .phase = roster::BossPhaseV1::Telegraph,
                     .component_ordinal = 1U,
                     .active = 1U};
  auto boss_request = inference_request(boss);
  boss_request.expected_identity = boss.identity;
  boss_request.fallback = fallback(boss);
  boss_request.model_output = model_output(roster::IntentV1::BossTelegraph);
  expect(roster::propose_legal_intent_v1(boss_request, output) ==
             roster::InferenceStatusV1::ReadyModel,
         "a boss component phase requires an exact parent phase and accessible tell");
  boss.boss_phase.phase = roster::BossPhaseV1::Commit;
  boss_request = inference_request(boss);
  boss_request.expected_identity = boss.identity;
  boss_request.fallback = fallback(boss);
  boss_request.model_output = model_output(roster::IntentV1::BossTelegraph);
  expect(roster::propose_legal_intent_v1(boss_request, output) ==
             roster::InferenceStatusV1::ReadyFallback,
         "a boss phase cannot launder a telegraph into a commit");
}

void test_training_identity_authority_labels_and_provenance() {
  auto record = training_record();
  auto request = training_request(record);
  roster::TrainingValidationReceiptV1 receipt{};
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::Ready &&
             !receipt.runtime_authority && receipt.policy_data_only &&
             receipt.record_digest == record.record_digest,
         "a governed record binds identity replay state config law catalog and provenance");

  auto mismatch = training_record();
  mismatch.label.identity.actor_identity = roster::kTrailseekerActorIdentityV1;
  mismatch.label.canonical_label_digest = roster::canonical_label_digest_v1(
      mismatch.label.identity, mismatch.label.selected_intent);
  reseal(mismatch);
  request = training_request(mismatch);
  receipt.record_digest = 0xf00dU;
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::CounterfoldTrailseekerMismatch &&
             receipt.record_digest == 0xf00dU,
         "the current Counterfold observation cannot be labeled as Trailseeker");

  for (const auto legacy_alias : {roster::kLegacyGhostCounterfoldAliasV1,
                                  roster::kLegacyGhostTrailseekerAliasV1}) {
    auto legacy = training_record();
    legacy.label.identity.actor_identity = legacy_alias;
    legacy.label.canonical_label_digest = roster::canonical_label_digest_v1(
        legacy.label.identity, legacy.label.selected_intent);
    reseal(legacy);
    request = training_request(legacy);
    expect(roster::validate_training_record_v1(request, receipt) ==
               roster::TrainingStatusV1::IdentityAlias,
           "a source-known ghost alias cannot become a training label");
  }

  auto alias = training_record();
  alias.label.identity.doctrine_identity += 1U;
  alias.label.canonical_label_digest = roster::canonical_label_digest_v1(
      alias.label.identity, alias.label.selected_intent);
  reseal(alias);
  request = training_request(alias);
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::LabelAliasOrLaundering,
         "a partial identity alias or laundered label rejects");

  auto illegal = training_record();
  illegal.label.selected_intent = roster::IntentV1::F;
  illegal.label.canonical_label_digest = roster::canonical_label_digest_v1(
      illegal.label.identity, illegal.label.selected_intent);
  reseal(illegal);
  request = training_request(illegal);
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::IllegalIntent,
         "a training action outside the disclosed legal mask rejects");

  auto stale = training_record();
  request = training_request(stale);
  request.expected_authority.replay_hash += 1U;
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::StaleReplayOrState,
         "a stale replay hash rejects even when the record is internally sealed");
  request = training_request(stale);
  request.expected_authority.configuration_hash += 1U;
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::StaleReplayOrState,
         "a forged configuration hash rejects");
  request = training_request(stale);
  request.expected_authority.law_hash += 1U;
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::StaleReplayOrState,
         "a forged law hash rejects");
  request = training_request(stale);
  request.expected_authority.catalog_hash += 1U;
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::StaleReplayOrState,
         "a forged catalog hash rejects");

  auto no_fallback = training_record();
  no_fallback.fallback.fallback_policy_identity = 0U;
  reseal(no_fallback);
  request = training_request(no_fallback);
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::MissingFallback,
         "training records without deterministic fallback reject");

  auto leaked = training_record();
  leaked.observation.features[0].semantic = roster::FeatureSemanticV1::TrainingLabel;
  reseal(leaked);
  request = training_request(leaked);
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::LabelLeakage,
         "label data cannot enter the bounded observation");

  auto role_faction = training_record();
  request = training_request(role_faction);
  request.expected_identity.faction_identity += 1U;
  request.expected_identity.role = roster::RosterRoleV1::OrdinaryEnemy;
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::IdentityMismatch,
         "role and faction mismatch cannot be laundered through a shared actor label");

  auto bad_provenance = training_record();
  bad_provenance.provenance.network_source = 1U;
  reseal(bad_provenance);
  request = training_request(bad_provenance);
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::ProvenanceRejected,
         "unadmitted network provenance rejects");

  record = training_record();
  request = training_request(record);
  request.cancellation_requested = 1U;
  receipt.record_digest = 0xcafeU;
  expect(roster::validate_training_record_v1(request, receipt) ==
             roster::TrainingStatusV1::Cancelled &&
             receipt.record_digest == 0xcafeU,
         "training cancellation preserves atomic receipt publication");
}

void test_promotion_receipts_are_policy_only() {
  roster::PromotionRequestV1 request{};
  request.provenance = provenance();
  request.policy = {.maximum_illegal_intents_ppm = 0U,
                    .maximum_observation_leaks = 0U,
                    .maximum_deadline_misses_ppm = 1000U,
                    .minimum_fallback_success_ppm = 1000000U,
                    .minimum_determinism_ppm = 1000000U,
                    .minimum_tactical_lift_millipercent = 10,
                    .maximum_total_path_p95_ns = 2000000U,
                    .maximum_peak_resident_bytes = 8U * 1024U * 1024U};
  request.measurements = {.measurement_receipt_hash = 1001U,
                          .evaluation_receipt_hash = 1002U,
                          .baseline_receipt_hash = 1003U,
                          .runtime_journey_receipt_hash = 1004U,
                          .release_audit_receipt_hash = 1005U,
                          .total_path_p95_ns = 1000000U,
                          .peak_resident_bytes = 1024U,
                          .evaluated_decisions = 1000U,
                          .illegal_intents = 0U,
                          .observation_leaks = 0U,
                          .deadline_misses = 1U,
                          .fallback_attempts = 20U,
                          .fallback_successes = 20U,
                          .deterministic_matches = 1000U,
                          .tactical_lift_millipercent = 11};
  request.requested_level = roster::DatasetPromotionLevelV1::ReleaseCandidate;
  roster::PromotionReceiptV1 receipt{};
  expect(roster::evaluate_promotion_policy_v1(request, receipt) ==
             roster::PromotionStatusV1::PolicyEligible &&
             receipt.policy_data_only && !receipt.external_evidence_verified &&
             !receipt.runtime_authority &&
             receipt.contract_eligible_level ==
                 roster::DatasetPromotionLevelV1::ReleaseCandidate,
         "promotion levels and thresholds issue policy receipts, not evidence claims");
  request.measurements.illegal_intents = 1U;
  receipt.policy_digest = 0xbeefU;
  expect(roster::evaluate_promotion_policy_v1(request, receipt) ==
             roster::PromotionStatusV1::ThresholdNotMet &&
             receipt.policy_digest == 0xbeefU,
         "failed evaluation thresholds reject without partial receipt publication");
  request.measurements.illegal_intents = 0U;
  request.measurements.runtime_journey_receipt_hash = 0U;
  expect(roster::evaluate_promotion_policy_v1(request, receipt) ==
             roster::PromotionStatusV1::MissingReceiptLevel,
         "promotion cannot skip a required receipt level");
}

}  // namespace

int main() {
  test_model_fallback_noncanonical_metadata_and_atomicity();
  test_illegal_and_nonfinite_model_outputs_fall_back();
  test_dimensions_slots_and_boss_phase_are_operational();
  test_training_identity_authority_labels_and_provenance();
  test_promotion_receipts_are_policy_only();
  return 0;
}
