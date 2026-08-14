#ifndef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
#define LATTICEWAKE_CONSEQUENCE_TEST_ONLY 1
#endif

#include "society/consequence/v1/karma_faction_consequence_v1.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

namespace {

namespace consequence = latticewake::society::consequence::v1;

int failures = 0;

consequence::ConsequenceState &heap_state() {
  static std::vector<std::unique_ptr<consequence::ConsequenceState>> states;
  states.push_back(std::make_unique<consequence::ConsequenceState>());
  return *states.back();
}

consequence::ConsequenceState &heap_state(
    const consequence::ConsequenceState &source) {
  auto &value = heap_state();
  value = source;
  return value;
}

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

consequence::FictionalIdentityKey identity(std::uint64_t seed) {
  return {.culture_id = seed + 1U,
          .belief_id = seed + 2U,
          .polity_id = seed + 3U,
          .ancestry_id = seed + 4U,
          .species_id = seed + 5U,
          .territory_id = seed + 6U,
          .resource_id = seed + 7U,
          .generated_fictional_namespace = true};
}

consequence::FictionalIdentityCatalog catalog() {
  consequence::FictionalIdentityCatalog value{};
  value.catalog_head = 0xC0DEC0DEU;
  value.faction_count = 3U;
  for (std::size_t i = 0; i < value.faction_count; ++i) {
    value.factions[i] = {.id = 100U + i * 100U,
                         .identity = identity(1000U + i * 10U),
                         .content_head = 0x1000U + i,
                         .variation_seed = 0x2000U + i,
                         .policy_head = 0x5000U + i,
                         .authorized_action_mask = 0x7FFFFU};
  }
  value.actor_count = 5U;
  value.actors[0] = {.id = 10U, .faction_id = 100U,
                     .agency_seed = 0x3000U, .variation_seed = 0x4000U,
                     .policy_capability_head = 0x5000U,
                     .authorized_action_mask = 0x7FFFFU};
  value.actors[1] = {.id = 11U, .faction_id = 100U,
                     .agency_seed = 0x3001U, .variation_seed = 0x4001U,
                     .policy_capability_head = 0x5000U,
                     .authorized_action_mask = 0x7FFFFU};
  value.actors[2] = {.id = 20U, .faction_id = 200U,
                     .agency_seed = 0x3002U, .variation_seed = 0x4002U,
                     .policy_capability_head = 0x5001U,
                     .authorized_action_mask = 0x7FFFFU};
  value.actors[3] = {.id = 21U, .faction_id = 200U,
                     .agency_seed = 0x3003U, .variation_seed = 0x4003U,
                     .policy_capability_head = 0x5001U,
                     .authorized_action_mask = 0x7FFFFU};
  value.actors[4] = {.id = 30U, .faction_id = 300U,
                     .agency_seed = 0x3004U, .variation_seed = 0x4004U,
                     .policy_capability_head = 0x5002U,
                     .authorized_action_mask = 0x7FFFFU};
  value.adversary_count = 1U;
  value.adversaries[0] = {.id = 9000U,
                          .identity = identity(90000U),
                          .content_head = 0x9000U,
                          .legal_intent_head = 0x9A11U,
                          .ambiguity_seed = 0x9B22U};
  return value;
}

consequence::Witness individual_witness(std::uint64_t id,
                                         std::uint64_t faction) {
  return {.kind = consequence::ObserverKind::Individual,
          .observer_id = id,
          .observer_faction_id = faction,
          .confidence_bps = 9000U,
          .perspective_uncertainty_bps = 500U,
          .visible_field_mask = consequence::kAllKnowledgeFields,
          .observation_budget = 7U,
          .observation_nonce = id + 0xAB00U};
}

consequence::Witness faction_witness(std::uint64_t id) {
  return {.kind = consequence::ObserverKind::Faction,
          .observer_id = id,
          .observer_faction_id = id,
          .confidence_bps = 7000U,
          .perspective_uncertainty_bps = 2000U,
          .visible_field_mask = consequence::kAllKnowledgeFields,
          .observation_budget = 7U,
          .observation_nonce = id + 0xCD00U};
}

void seal_event(consequence::ConsequenceEvent &event) {
  event.event_digest = consequence::compute_consequence_event_digest(event);
  constexpr std::uint64_t event_marker = UINT64_C(0xa19f6e42d03b7c55);
  constexpr std::uint64_t witness_marker = UINT64_C(0x6d73c4a8095ef211);
  event.test_only_receipt = event.event_digest ^ event_marker;
  for (std::size_t i = 0; i < event.witness_count; ++i) {
    auto &witness = event.witnesses[i];
    witness.test_only_receipt =
        event.event_digest ^ witness.observer_id ^
        witness.observer_faction_id ^
        static_cast<std::uint64_t>(witness.confidence_bps) ^
        static_cast<std::uint64_t>(witness.perspective_uncertainty_bps) ^
        static_cast<std::uint64_t>(witness.visible_field_mask) ^
        static_cast<std::uint64_t>(witness.observation_budget) ^
        witness.observation_nonce ^ witness_marker;
  }
}

consequence::ConsequenceEvent witnessed_choice(
    std::uint64_t id, std::uint64_t tick, std::uint64_t source_head) {
  consequence::ConsequenceEvent event{};
  event.event_id = id;
  event.tick = tick;
  event.effective_tick = tick;
  event.source_head = source_head;
  event.actor_id = 10U;
  event.target_actor_id = 20U;
  event.intent = consequence::IntentClass::Survival;
  event.outcome = consequence::OutcomeClass::Mixed;
  event.agency = consequence::AgencyClass::Chosen;
  event.evidence[0].value_words[0] = event.actor_id;
  event.evidence[0].value_words[1] = event.target_actor_id;
  event.action = consequence::EventAction::SurvivalTradeoff;
  event.accountability = {.care = 80,
                          .harm = 20,
                          .repair = 0,
                          .complicity = 10,
                          .betrayal = 0,
                          .mercy = 25,
                          .survival = 100};
  event.witnesses[0] = individual_witness(11U, 100U);
  event.witnesses[1] = faction_witness(200U);
  event.witness_count = 2U;
  event.evidence[0] = {.evidence_id = id * 100U + 1U,
                       .truth_event_id = id,
                       .disposition = consequence::EvidenceDisposition::Testimony,
                       .source_kind = consequence::EpistemicSourceKind::DirectWitness,
                       .source_actor_id = 11U,
                       .value_fields_mask = event.disclosed_field_mask,
                       .value_words = {event.actor_id, event.target_actor_id,
                                       id, tick},
                       .value_count = 4U,
                       .confidence_bps = 8500U,
                       .causal_chain_head = source_head,
                       .available_tick = tick};
  event.evidence_count = 1U;
  seal_event(event);
  return event;
}

consequence::ConsequenceEvent faction_claim(
    std::uint64_t id, std::uint64_t tick, std::uint64_t source_head,
    consequence::FactionConflictAction action) {
  consequence::ConsequenceEvent event = witnessed_choice(id, tick, source_head);
  event.action = consequence::EventAction::FactionClaim;
  event.intent = consequence::IntentClass::Coercion;
  event.outcome = consequence::OutcomeClass::Harm;
  event.agency = consequence::AgencyClass::Chosen;
  event.grievance = {.culture = 160,
                     .belief = 280,
                     .politics = 90,
                     .ancestry = 70,
                     .species = 110,
                     .territory = 330,
                     .resource = 210};
  event.faction_claim = {.present = true,
                         .source_faction_id = 100U,
                         .target_faction_id = 200U,
                         .primary_axis = consequence::GrievanceAxis::Belief,
                         .action = action,
                         .magnitude = 650,
                         .policy_head = 0x5000U,
                         .evidence_event_id = id};
  if (action == consequence::FactionConflictAction::Persecution ||
      action == consequence::FactionConflictAction::WarDeclaration ||
      action == consequence::FactionConflictAction::Discrimination ||
      action == consequence::FactionConflictAction::Skirmish) {
    event.safety = {.safety_flags = consequence::kSafetySensitiveConflict |
                                      consequence::kSafetyViolence |
                                      consequence::kSafetyDiscrimination |
                                      consequence::kSafetyPersecution,
                    .accessibility_flags =
                        consequence::kAccessibilityCaption |
                        consequence::kAccessibilityNonVisualCue |
                        consequence::kAccessibilityReducedIntensity |
                        consequence::kAccessibilitySkipOrSummarize,
                    .severity = 700U,
                    .warning_text_id = 44U};
  }
  seal_event(event);
  return event;
}

consequence::ConsequenceEvent deception_event(
    std::uint64_t id, std::uint64_t tick, std::uint64_t source_head,
    consequence::DeceptionMode mode, consequence::EventAction action,
    consequence::EventId truth_event_id, consequence::EventId evidence_id) {
  auto event = witnessed_choice(id, tick, source_head);
  event.actor_id = 9000U;
  event.target_actor_id = 10U;
  event.action = action;
  event.intent = consequence::IntentClass::Coercion;
  event.outcome = consequence::OutcomeClass::Mixed;
  event.agency = consequence::AgencyClass::Chosen;
  event.deception = {.present = true,
                     .mode = mode,
                     .truth_event_id = truth_event_id,
                     .evidence_event_id = evidence_id,
                     .deceiver_id = 9000U,
                     .framed_actor_id = 0U,
                     .disclosed_field_mask = consequence::kKnowledgeActor |
                                             consequence::kKnowledgeTarget |
                                             consequence::kKnowledgeIntent,
                     .concealed_field_mask =
                         consequence::kKnowledgeOutcome |
                         consequence::kKnowledgeDownstreamEffects |
                         consequence::kKnowledgeVictims,
                     .offer_cost = 0U,
                     .offer_benefit = 0U,
                     .legal_intent_head = 0x9A11U,
                     .source_chain_head = source_head,
                     .attempted_law_override = false};
  if (action == consequence::EventAction::Revelation) {
    event.deception.disclosed_field_mask = consequence::kAllKnowledgeFields;
    event.deception.concealed_field_mask = consequence::kKnowledgeNone;
    event.evidence_event_id = evidence_id;
    event.evidence_chain_head = source_head;
    event.evidence_kind = consequence::EpistemicSourceKind::LaterRevelation;
  }
  seal_event(event);
  return event;
}

std::size_t view_for(const consequence::ConsequenceState &state,
                     consequence::EventId truth_event_id,
                     std::uint64_t observer_id) {
  for (std::size_t i = 0; i < state.epistemic_view_count; ++i) {
    const auto &view = state.epistemic_views[i];
    if (view.truth_event_id == truth_event_id &&
        view.observer_id == observer_id)
      return i;
  }
  return state.epistemic_view_count;
}

void test_initialization_and_plural_observers() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "fictional catalog initializes an empty consequence ledger");
  expect(consequence::validate_consequence_state(state) ==
             consequence::ConsequenceStatus::Initialized,
         "empty state validates");
  auto &active = heap_state();
  expect(consequence::advance_consequence_time(state, 1U, active) ==
             consequence::ConsequenceStatus::Advanced,
         "fixture advances to the witnessed action tick");
  expect(active.work_receipt.preflight_work_units > 0U &&
             active.work_receipt.candidate_work_units > 0U &&
             active.work_receipt.linear_work_units ==
                 active.work_receipt.preflight_work_units +
                     active.work_receipt.candidate_work_units,
         "advance receipt includes both current-state preflight and candidate work");
  const auto event = witnessed_choice(1U, 1U, state.content_head);
  auto &next = heap_state();
  expect(consequence::append_consequence_event(active, event, next) ==
             consequence::ConsequenceStatus::Appended,
         "witnessed survival tradeoff appends");
  expect(next.work_receipt.preflight_work_units > 0U &&
             next.work_receipt.candidate_work_units > 0U &&
             next.work_receipt.reserved_work_schema_version == 1U &&
             next.work_receipt.operation_kind ==
                 consequence::ConsequenceWorkReceipt::OperationKind::Append &&
             next.work_receipt.predecessor_canonical_head ==
                 active.canonical_head &&
             next.work_receipt.predecessor_event_count == active.event_count &&
             next.work_receipt.operation_event_id == event.event_id &&
             next.work_receipt.linear_work_bound >=
                 next.work_receipt.linear_work_units &&
             next.work_receipt.linear_work_units ==
                 next.work_receipt.preflight_work_units +
                     next.work_receipt.candidate_work_units,
         "append receipt charges preflight/input validation and candidate pass");
  auto &undercharged = heap_state(next);
  --undercharged.work_receipt.preflight_work_units;
  expect(consequence::validate_consequence_state(undercharged) ==
             consequence::ConsequenceStatus::InvalidState,
         "serialized operation receipt rejects omitted preflight work");
  auto &coherent_undercharge = heap_state(next);
  --coherent_undercharge.work_receipt.preflight_work_units;
  --coherent_undercharge.work_receipt.linear_work_units;
  --coherent_undercharge.work_receipt.linear_work_bound;
  coherent_undercharge.work_receipt.work_digest =
      consequence::compute_consequence_work_digest(
          coherent_undercharge.work_receipt);
  expect(consequence::validate_consequence_state(coherent_undercharge) ==
             consequence::ConsequenceStatus::InvalidState,
         "recomputed public checksum cannot launder a coherent preflight undercharge");
  expect(next.reputation_count == 2U && next.faction_relation_count == 0U,
         "individual and faction observers receive separate reputation records");
  expect(next.reputations[0].accountability.survival != 0 &&
             next.reputations[0].accountability.harm != 0 &&
             next.reputations[0].standing.trust !=
                 next.reputations[0].standing.grievance,
         "accountability remains a plural facet vector, not a scalar karma score");
  expect(next.work_receipt.linear_bound_satisfied &&
             next.work_receipt.direct_index_probe_count != 0U &&
             next.work_receipt.emitted_effect_count >= next.reputation_count,
         "rebuild emits a bounded direct-index linear-work receipt");
}

void test_explicit_faction_conflict_and_safety() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "conflict fixture initializes");
  auto &active = heap_state();
  expect(consequence::advance_consequence_time(state, 1U, active) ==
             consequence::ConsequenceStatus::Advanced,
         "conflict fixture advances to claim tick");
  auto no_claim = witnessed_choice(2U, 1U, state.content_head);
  no_claim.grievance.belief = 1;
  seal_event(no_claim);
  auto &unchanged = heap_state(active);
  expect(consequence::append_consequence_event(active, no_claim, unchanged) ==
             consequence::ConsequenceStatus::InvalidConflictClaim &&
             unchanged == active,
         "group grievance cannot be inferred without an explicit fictional claim");

  auto unsafe = faction_claim(3U, 1U, state.content_head,
                             consequence::FactionConflictAction::Persecution);
  unsafe.safety = {};
  seal_event(unsafe);
  expect(consequence::append_consequence_event(active, unsafe, unchanged) ==
             consequence::ConsequenceStatus::InvalidSafetyProfile &&
             unchanged == active,
         "persecution requires explicit safety and accessibility metadata");

  const auto claim = faction_claim(4U, 1U, state.content_head,
                                   consequence::FactionConflictAction::Persecution);
  auto &conflicted = heap_state();
  expect(consequence::append_consequence_event(active, claim, conflicted) ==
             consequence::ConsequenceStatus::Appended,
         "explicit fictional belief/territory conflict appends");
  expect(conflicted.faction_relation_count == 1U &&
             conflicted.faction_relations[0].disposition ==
                 consequence::ConflictDisposition::Persecution &&
             (conflicted.faction_relations[0].active_axis_mask &
              (1U << static_cast<unsigned>(consequence::GrievanceAxis::Belief))) != 0U,
         "faction conflict records direction, axis, and escalation state");
  expect(conflicted.reputation_count == 2U,
         "explicit faction conflict does not launder collective guilt into a new scalar");
}

void test_bounded_epistemic_deception_and_revelation() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "epistemic fixture initializes");
  auto truth = witnessed_choice(50U, 0U, state.content_head);
  auto &after_truth = heap_state();
  expect(consequence::append_consequence_event(state, truth, after_truth) ==
             consequence::ConsequenceStatus::Appended,
         "canonical truth event appends before any deceptive claim");

  auto &at_one = heap_state();
  expect(consequence::advance_consequence_time(after_truth, 1U, at_one) ==
             consequence::ConsequenceStatus::Advanced,
         "epistemic fixture reaches deception tick");
  const auto lie = deception_event(
      51U, 1U, at_one.content_head, consequence::DeceptionMode::Omission,
      consequence::EventAction::Deception, truth.event_id, truth.event_id);
  auto &after_lie = heap_state();
  expect(consequence::append_consequence_event(at_one, lie, after_lie) ==
             consequence::ConsequenceStatus::Appended,
         "omission appends as a claim over, rather than a replacement for, truth");
  const auto lie_view = view_for(after_lie, truth.event_id, 11U);
  expect(lie_view < after_lie.epistemic_view_count &&
             after_lie.epistemic_views[lie_view].status ==
                 consequence::EpistemicStatus::Contested &&
             after_lie.epistemic_views[lie_view].source_event_id == lie.event_id &&
             after_lie.epistemic_views[lie_view].concealed_fields_mask != 0U,
         "observer view records bounded omission, confidence, and source chain");
  expect(after_lie.ledger[0].event_id == truth.event_id &&
             after_lie.ledger[1].event_id == lie.event_id,
         "deception cannot overwrite canonical event order");

  auto &at_two = heap_state();
  expect(consequence::advance_consequence_time(after_lie, 2U, at_two) ==
             consequence::ConsequenceStatus::Advanced,
         "epistemic fixture reaches revelation tick");
  const auto revelation = deception_event(
      52U, 2U, at_two.content_head,
      consequence::DeceptionMode::DelayedRevelation,
      consequence::EventAction::Revelation, truth.event_id, lie.event_id);
  auto &after_revelation = heap_state();
  expect(consequence::append_consequence_event(at_two, revelation,
                                               after_revelation) ==
             consequence::ConsequenceStatus::Appended,
         "later revelation requires and records an evidence event");
  const auto revealed_view = view_for(after_revelation, truth.event_id, 11U);
  expect(revealed_view < after_revelation.epistemic_view_count &&
             after_revelation.epistemic_views[revealed_view].status ==
                 consequence::EpistemicStatus::Revealed &&
             after_revelation.epistemic_views[revealed_view].known_fields_mask ==
                 consequence::kAllKnowledgeFields &&
             after_revelation.epistemic_views[revealed_view].source_event_id ==
                 revelation.event_id,
         "revelation updates belief through bounded evidence rather than omniscience");

  auto temptation = deception_event(
      53U, 3U, after_revelation.content_head,
      consequence::DeceptionMode::TemptationOffer,
      consequence::EventAction::Temptation, 53U, 0U);
  temptation.deception.offer_cost = 300U;
  temptation.deception.offer_benefit = 700U;
  seal_event(temptation);
  auto &at_three = heap_state();
  auto &tempted = heap_state();
  expect(consequence::advance_consequence_time(after_revelation, 3U, at_three) ==
             consequence::ConsequenceStatus::Advanced &&
             consequence::append_consequence_event(at_three, temptation, tempted) ==
                 consequence::ConsequenceStatus::Appended,
         "law-bound adversary can make an explicit costed temptation offer");
  expect(tempted.ledger[tempted.event_count - 1U].deception.legal_intent_head ==
             0x9A11U,
         "temptation remains pinned to the adversary legal-intent head");
}

void test_deception_negatives_and_evidence_gates() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "deception negative fixture initializes");
  auto truth = witnessed_choice(60U, 0U, state.content_head);
  auto &with_truth = heap_state();
  expect(consequence::append_consequence_event(state, truth, with_truth) ==
             consequence::ConsequenceStatus::Appended,
         "negative fixture admits canonical source truth");

  auto perfect = deception_event(
      61U, 0U, with_truth.content_head, consequence::DeceptionMode::Propaganda,
      consequence::EventAction::Deception, truth.event_id, truth.event_id);
  for (std::size_t i = 0; i < perfect.witness_count; ++i)
    perfect.witnesses[i].confidence_bps = 10000U;
  seal_event(perfect);
  auto &sentinel = heap_state(with_truth);
  expect(consequence::append_consequence_event(with_truth, perfect, sentinel) ==
             consequence::ConsequenceStatus::InvalidEvent && sentinel == with_truth,
         "perfect lies are rejected; every belief retains uncertainty");

  auto unknowable = deception_event(
      62U, 0U, with_truth.content_head, consequence::DeceptionMode::Omission,
      consequence::EventAction::Deception, 0xFEEDU, 0xFEEDU);
  seal_event(unknowable);
  expect(consequence::append_consequence_event(with_truth, unknowable, sentinel) ==
             consequence::ConsequenceStatus::MissingEvidence && sentinel == with_truth,
         "an unknowable fact cannot be invented without a canonical source chain");

  auto illegal_override = deception_event(
      63U, 0U, with_truth.content_head, consequence::DeceptionMode::TemptationOffer,
      consequence::EventAction::Temptation, 63U, 0U);
  illegal_override.deception.offer_cost = 1U;
  illegal_override.deception.offer_benefit = 1U;
  illegal_override.deception.attempted_law_override = true;
  seal_event(illegal_override);
  expect(consequence::append_consequence_event(with_truth, illegal_override,
                                               sentinel) ==
                 consequence::ConsequenceStatus::InvalidProvenance &&
             sentinel == with_truth,
         "cosmic adversary intent cannot override canonical law");

  auto punishment_without_evidence = witnessed_choice(64U, 0U,
                                                       with_truth.content_head);
  punishment_without_evidence.action = consequence::EventAction::Revenge;
  punishment_without_evidence.intent = consequence::IntentClass::Domination;
  punishment_without_evidence.outcome = consequence::OutcomeClass::Harm;
  seal_event(punishment_without_evidence);
  expect(consequence::append_consequence_event(with_truth,
                                               punishment_without_evidence,
                                               sentinel) ==
                 consequence::ConsequenceStatus::MissingEvidence &&
             sentinel == with_truth,
         "revenge cannot become unavoidable punishment without an evidence trail");

  auto &overwritten = heap_state(with_truth);
  overwritten.ledger[0].outcome = consequence::OutcomeClass::Harm;
  overwritten.ledger[0].event_digest =
      consequence::compute_consequence_event_digest(overwritten.ledger[0]);
  expect(consequence::validate_consequence_state(overwritten) !=
             consequence::ConsequenceStatus::Initialized,
         "truth edits fail state validation even when a forged event digest is supplied");
}

void test_validator_receipts_visibility_authorization_and_tails() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "receipt fixture initializes");
  auto valid = witnessed_choice(70U, 0U, state.content_head);
  valid.test_only_receipt = 0U;
  for (std::size_t i = 0; i < valid.witness_count; ++i)
    valid.witnesses[i].test_only_receipt = 0U;
  auto &sentinel = heap_state(state);
  expect(consequence::append_consequence_event(state, valid, sentinel) ==
             consequence::ConsequenceStatus::MissingValidatorReceipt &&
             sentinel == state,
         "public event construction without validator receipt fails closed");

  auto visibility = valid;
  visibility.witnesses[0].visible_field_mask = consequence::kKnowledgeActor;
  seal_event(visibility);
  const auto visibility_status = consequence::append_consequence_event(state, visibility, sentinel);
  expect(visibility_status ==
             consequence::ConsequenceStatus::InvalidEvent && sentinel == state,
         "witness visibility proof bounds disclosed observation fields");

  auto unauthorized = faction_claim(
      71U, 0U, state.content_head, consequence::FactionConflictAction::WarDeclaration);
  unauthorized.actor_id = 20U;
  unauthorized.faction_claim.policy_head = 0x5001U;
  unauthorized.evidence[0].value_words[0] = unauthorized.actor_id;
  seal_event(unauthorized);
  const auto authorization_status = consequence::append_consequence_event(state, unauthorized, sentinel);
  expect(authorization_status ==
             consequence::ConsequenceStatus::InvalidAuthorization &&
             sentinel == state,
         "faction actor and policy capability must authorize a claim");

  auto unknown_flags = valid;
  unknown_flags.flags = UINT32_C(1) << 31U;
  seal_event(unknown_flags);
  const auto unknown_flag_status = consequence::append_consequence_event(state, unknown_flags, sentinel);
  expect(unknown_flag_status ==
             consequence::ConsequenceStatus::UnknownFlags && sentinel == state,
         "unknown event flags reject before receipt admission");

  auto unknown_tail = valid;
  unknown_tail.evidence[1].evidence_id = 0xABCDEFU;
  seal_event(unknown_tail);
  const auto tail_status = consequence::append_consequence_event(state, unknown_tail, sentinel);
  expect(tail_status ==
             consequence::ConsequenceStatus::InvalidEvidence && sentinel == state,
         "nonzero evidence tail beyond declared count is rejected");

  auto value_tail = valid;
  value_tail.evidence[0].value_count = 1U;
  value_tail.evidence[0].value_words[1] = 0xBADU;
  seal_event(value_tail);
  const auto value_tail_status = consequence::append_consequence_event(
      state, value_tail, sentinel);
  expect(value_tail_status == consequence::ConsequenceStatus::InvalidEvidence &&
             sentinel == state,
         "nonzero evidence-value tail beyond declared count is rejected");

  auto &ledger_tail = heap_state(state);
  ledger_tail.ledger[0].event_id = 0xBADU;
  expect(consequence::validate_consequence_state(ledger_tail) ==
             consequence::ConsequenceStatus::InvalidState,
         "nonzero ledger tail beyond the active count is rejected");
}

void test_temporal_evidence_cancellation_and_paging() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "temporal fixture initializes");
  auto same_tick_future = witnessed_choice(89U, 0U, state.content_head);
  auto &with_same_tick_future = heap_state();
  expect(consequence::append_consequence_event(
             state, same_tick_future, with_same_tick_future) ==
             consequence::ConsequenceStatus::Appended,
         "same-tick future-evidence fixture appends");
  auto same_tick_consumer = witnessed_choice(88U, 0U, state.content_head);
  same_tick_consumer.evidence_event_id = same_tick_future.event_id;
  same_tick_consumer.evidence_chain_head = state.content_head;
  seal_event(same_tick_consumer);
  auto &same_tick_sentinel = heap_state(with_same_tick_future);
  expect(consequence::append_consequence_event(
             with_same_tick_future, same_tick_consumer,
             same_tick_sentinel) == consequence::ConsequenceStatus::MissingEvidence &&
             same_tick_sentinel == with_same_tick_future,
         "same-tick higher-key evidence cannot justify an earlier consumer");

  auto truth = witnessed_choice(80U, 0U, state.content_head);
  auto &with_truth = heap_state();
  expect(consequence::append_consequence_event(state, truth, with_truth) ==
             consequence::ConsequenceStatus::Appended,
         "temporal truth appends");

  auto corroboration = witnessed_choice(81U, 1U, state.content_head);
  corroboration.parent_event_id = truth.event_id;
  corroboration.evidence[0].evidence_id = 8101U;
  corroboration.evidence[0].truth_event_id = truth.event_id;
  corroboration.evidence[0].disposition =
      consequence::EvidenceDisposition::Corroboration;
  corroboration.evidence[0].corroborates_event_id = truth.event_id;
  corroboration.evidence[0].available_tick = 1U;
  seal_event(corroboration);
  auto &with_corroboration = heap_state();
  expect(consequence::append_consequence_event(with_truth, corroboration,
                                               with_corroboration) ==
             consequence::ConsequenceStatus::Appended,
         "corroboration binds an actual claim value to prior truth");

  auto causal = witnessed_choice(82U, 2U, state.content_head);
  causal.parent_event_id = truth.event_id;
  causal.evidence[0].evidence_id = 8201U;
  causal.evidence[0].truth_event_id = truth.event_id;
  causal.evidence[0].disposition = consequence::EvidenceDisposition::CausalTrace;
  causal.evidence[0].parent_evidence_id = truth.evidence[0].evidence_id;
  causal.evidence[0].available_tick = 2U;
  seal_event(causal);
  auto &with_causal = heap_state();
  expect(consequence::append_consequence_event(with_corroboration, causal,
                                               with_causal) ==
             consequence::ConsequenceStatus::Appended,
         "causal trace binds a prior evidence record in time");

  auto artifact = witnessed_choice(83U, 1U, state.content_head);
  artifact.parent_event_id = truth.event_id;
  artifact.evidence[0].evidence_id = 8301U;
  artifact.evidence[0].truth_event_id = truth.event_id;
  artifact.evidence[0].disposition = consequence::EvidenceDisposition::Artifact;
  artifact.evidence[0].source_kind = consequence::EpistemicSourceKind::Artifact;
  artifact.evidence[0].source_actor_id = 0U;
  artifact.evidence[0].value_fields_mask = consequence::kKnowledgeOutcome;
  artifact.evidence[0].value_count = 2U;
  artifact.evidence[0].value_words = {truth.event_id,
                                      static_cast<std::uint64_t>(truth.outcome),
                                      0U, 0U};
  artifact.evidence[0].available_tick = 1U;
  seal_event(artifact);
  auto &with_artifact = heap_state();
  expect(consequence::append_consequence_event(with_causal, artifact,
                                               with_artifact) ==
             consequence::ConsequenceStatus::Appended,
         "artifact evidence carries concrete bounded claim values");

  auto refutation = witnessed_choice(84U, 2U, state.content_head);
  refutation.parent_event_id = truth.event_id;
  refutation.evidence[0].evidence_id = 8401U;
  refutation.evidence[0].truth_event_id = truth.event_id;
  refutation.evidence[0].disposition = consequence::EvidenceDisposition::Refutation;
  refutation.evidence[0].refutes_event_id = truth.event_id;
  refutation.evidence[0].available_tick = 2U;
  seal_event(refutation);
  auto &with_refutation = heap_state();
  expect(consequence::append_consequence_event(with_artifact, refutation,
                                               with_refutation) ==
             consequence::ConsequenceStatus::Appended,
         "refutation remains linked to a canonical claim rather than erasing it");

  auto &advanced = heap_state();
  expect(consequence::advance_consequence_time(with_refutation, 3U, advanced) ==
             consequence::ConsequenceStatus::Advanced,
         "temporal state advances");
  auto retroactive = witnessed_choice(86U, 2U, state.content_head);
  seal_event(retroactive);
  auto &sentinel = heap_state(advanced);
  expect(consequence::append_consequence_event(advanced, retroactive, sentinel) ==
             consequence::ConsequenceStatus::RetroactiveEvent && sentinel == advanced,
         "retroactive append is forbidden after effects have advanced");

  auto &canceled = heap_state();
  expect(consequence::cancel_consequence_event(
             advanced, truth.event_id, 87U, 10U, advanced.content_head, 4U,
             std::array<consequence::Witness, consequence::kMaxWitnessesPerEvent>{
                 individual_witness(11U, 100U)},
             1U, canceled) == consequence::ConsequenceStatus::Cancelled,
         "cancellation creates one future-effective tombstone");
  expect(consequence::cancel_consequence_event(
             canceled, truth.event_id, 88U, 10U, canceled.content_head, 5U,
             std::array<consequence::Witness, consequence::kMaxWitnessesPerEvent>{
                 individual_witness(11U, 100U)},
             1U, sentinel) == consequence::ConsequenceStatus::InvalidCancellation &&
             sentinel == advanced,
         "duplicate cancellation tombstones are rejected atomically");
  auto &after_cancel = heap_state();
  expect(consequence::advance_consequence_time(canceled, 4U, after_cancel) ==
             consequence::ConsequenceStatus::Advanced &&
             after_cancel.reputation_count == 0U,
         "canceled causes suppress dependent consequences while retaining history");

  consequence::IndividualReputationPage first_page{};
  consequence::IndividualReputationPage second_page{};
  expect(consequence::page_individual_reputations(
             with_truth, 10U, {}, 1U, first_page) ==
             consequence::ConsequenceStatus::Initialized && first_page.count == 1U &&
             first_page.has_more,
         "individual relation page emits bounded first segment");
  expect(consequence::page_individual_reputations(
             with_truth, 10U, first_page.next, 1U, second_page) ==
             consequence::ConsequenceStatus::Initialized && second_page.count == 1U &&
             !second_page.has_more,
         "continuation cursor reads the next sparse relation without full-capacity scan");
  auto stale_cursor = first_page.next;
  ++stale_cursor.state_head;
  consequence::IndividualReputationPage stale_page{};
  expect(consequence::page_individual_reputations(
             with_truth, 10U, stale_cursor, 1U, stale_page) ==
             consequence::ConsequenceStatus::InvalidPage,
         "page cursor is bound to canonical head");
}

void test_institutions_displacement_sanctions_and_memory() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "social-record fixture initializes");
  auto institution = witnessed_choice(90U, 0U, state.content_head);
  institution.action = consequence::EventAction::InstitutionalPolicy;
  institution.social_record = {.present = true,
                               .record_id = 9001U,
                               .kind = consequence::SocialRecordKind::Institution,
                               .status = consequence::SocialRecordStatus::Active,
                               .primary_faction_id = 100U,
                               .policy_head = 0x5000U,
                               .content_head = 0xCAFEU};
  seal_event(institution);
  auto &with_institution = heap_state();
  expect(consequence::append_consequence_event(state, institution,
                                               with_institution) ==
             consequence::ConsequenceStatus::Appended &&
             with_institution.social_record_count == 1U,
         "institution policy becomes explicit bounded world state");

  auto displacement = witnessed_choice(91U, 0U, state.content_head);
  displacement.action = consequence::EventAction::Displacement;
  displacement.evidence_event_id = displacement.event_id;
  displacement.evidence_chain_head = state.content_head;
  displacement.social_record = {.present = true,
                                .record_id = 9002U,
                                .kind = consequence::SocialRecordKind::Displacement,
                                .status = consequence::SocialRecordStatus::Active,
                                .primary_faction_id = 100U,
                                .secondary_faction_id = 200U,
                                .subject_id = 700U,
                                .related_event_id = institution.event_id,
                                .policy_head = 0x5000U,
                                .amount = 3U};
  seal_event(displacement);
  auto &with_displacement = heap_state();
  expect(consequence::append_consequence_event(
             with_institution, displacement, with_displacement) ==
             consequence::ConsequenceStatus::Appended,
         "displacement retains victim-linked related event");

  auto memory = witnessed_choice(92U, 0U, state.content_head);
  memory.action = consequence::EventAction::PostConflictMemory;
  memory.evidence_event_id = memory.event_id;
  memory.evidence_chain_head = state.content_head;
  memory.social_record = {.present = true,
                          .record_id = 9003U,
                          .kind = consequence::SocialRecordKind::PostConflictMemory,
                          .status = consequence::SocialRecordStatus::Remembered,
                          .primary_faction_id = 100U,
                          .secondary_faction_id = 200U,
                          .related_event_id = displacement.event_id,
                          .policy_head = 0x5000U,
                          .content_head = 0xBEEFU};
  seal_event(memory);
  auto &with_memory = heap_state();
  expect(consequence::append_consequence_event(with_displacement, memory,
                                               with_memory) ==
             consequence::ConsequenceStatus::Appended &&
             with_memory.social_record_count == 3U,
         "post-conflict memory remains a bounded explicit record");
}

void test_harmed_party_confrontation_branches() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "confrontation fixture initializes");
  auto harm = witnessed_choice(300U, 0U, state.content_head);
  harm.actor_id = 10U;
  harm.target_actor_id = 20U;
  harm.accountability.harm = 700;
  seal_event(harm);
  auto &with_harm = heap_state();
  expect(consequence::append_consequence_event(state, harm, with_harm) ==
             consequence::ConsequenceStatus::Appended,
         "harm event establishes victim-linked cause");
  auto &harm_due = heap_state();
  expect(consequence::advance_consequence_time(with_harm, 1U, harm_due) ==
             consequence::ConsequenceStatus::Advanced,
         "victim-linked cause reaches the confrontation tick");
  with_harm = harm_due;

  auto confrontation = witnessed_choice(301U, 1U, state.content_head);
  confrontation.actor_id = 20U;
  confrontation.target_actor_id = 20U;
  confrontation.parent_event_id = harm.event_id;
  confrontation.harmed_party_id = 20U;
  confrontation.victim_link_event_id = harm.event_id;
  confrontation.evidence_event_id = confrontation.event_id;
  confrontation.evidence_chain_head = state.content_head;
  confrontation.action = consequence::EventAction::Confrontation;
  confrontation.confrontation_outcome = consequence::ConfrontationOutcome::Pending;
  seal_event(confrontation);
  auto &with_confrontation = heap_state();
  const auto confrontation_status = consequence::append_consequence_event(with_harm, confrontation,
                                               with_confrontation);
  expect(confrontation_status ==
             consequence::ConsequenceStatus::Appended,
         "harmed party can confront with a bounded evidence trail");

  auto restitution = witnessed_choice(302U, 2U, state.content_head);
  restitution.actor_id = 10U;
  restitution.target_actor_id = 20U;
  restitution.parent_event_id = harm.event_id;
  restitution.harmed_party_id = 20U;
  restitution.victim_link_event_id = harm.event_id;
  restitution.evidence_event_id = restitution.event_id;
  restitution.evidence_chain_head = state.content_head;
  restitution.action = consequence::EventAction::Restitution;
  restitution.confrontation_outcome = consequence::ConfrontationOutcome::Restituted;
  restitution.intent = consequence::IntentClass::Repair;
  restitution.accountability.repair = 800;
  seal_event(restitution);
  auto &with_restitution = heap_state();
  const auto restitution_status = consequence::append_consequence_event(
             with_confrontation, restitution, with_restitution);
  expect(restitution_status ==
             consequence::ConsequenceStatus::Appended,
         "restitution changes the victim-linked branch explicitly");

  auto denial = restitution;
  denial.event_id = 303U;
  denial.tick = 3U;
  denial.effective_tick = 3U;
  denial.action = consequence::EventAction::Denial;
  denial.confrontation_outcome = consequence::ConfrontationOutcome::Denied;
  denial.accountability.repair = 0;
  denial.evidence[0].evidence_id = denial.event_id * 100U + 1U;
  denial.evidence[0].truth_event_id = denial.event_id;
  denial.evidence[0].available_tick = denial.tick;
  denial.evidence_event_id = denial.event_id;
  seal_event(denial);
  auto &denial_tick = heap_state();
  expect(consequence::advance_consequence_time(with_restitution, 3U,
                                                denial_tick) ==
             consequence::ConsequenceStatus::Advanced,
         "denial waits for the next effective tick");
  auto &with_denial = heap_state();
  const auto denial_status = consequence::append_consequence_event(denial_tick, denial,
                                               with_denial);
  expect(denial_status ==
             consequence::ConsequenceStatus::Appended,
         "denial is a distinct evidence-bound branch");

  auto revenge = denial;
  revenge.event_id = 304U;
  revenge.tick = 4U;
  revenge.effective_tick = 4U;
  revenge.action = consequence::EventAction::Revenge;
  revenge.confrontation_outcome = consequence::ConfrontationOutcome::Revenge;
  revenge.evidence[0].evidence_id = revenge.event_id * 100U + 1U;
  revenge.evidence[0].truth_event_id = revenge.event_id;
  revenge.evidence[0].available_tick = revenge.tick;
  revenge.evidence_event_id = revenge.event_id;
  seal_event(revenge);
  auto &revenge_tick = heap_state();
  expect(consequence::advance_consequence_time(with_denial, 4U, revenge_tick) ==
             consequence::ConsequenceStatus::Advanced,
         "revenge waits for its own effective tick");
  auto &with_revenge = heap_state();
  const auto revenge_status = consequence::append_consequence_event(revenge_tick, revenge,
                                               with_revenge);
  expect(revenge_status ==
             consequence::ConsequenceStatus::Appended &&
             with_revenge.confrontation_count == 4U,
         "revenge remains explicit and replayable rather than unavoidable");
  expect(with_revenge.confrontations[0].victim_link_event_id == harm.event_id &&
             with_revenge.confrontations[1].harmed_party_id == 20U,
         "all confrontation branches retain the harmed party and source cause");
}

void test_arrival_order_delay_and_cancellation() {
  auto &initial = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), initial) ==
             consequence::ConsequenceStatus::Initialized,
         "order fixture initializes");
  auto first = witnessed_choice(10U, 1U, initial.content_head);
  auto delayed = faction_claim(20U, 4U, initial.content_head,
                               consequence::FactionConflictAction::Coalition);
  delayed.delay_ticks = 3U;
  delayed.effective_tick = 7U;
  delayed.flags |= consequence::kEventDelayedEffect;
  delayed.evidence[0].available_tick = delayed.effective_tick;
  seal_event(delayed);

  auto &forward = heap_state();
  auto &reverse = heap_state();
  expect(consequence::append_consequence_event(initial, first, forward) ==
             consequence::ConsequenceStatus::Appended &&
             consequence::append_consequence_event(forward, delayed, forward) ==
                 consequence::ConsequenceStatus::Appended,
         "chronological events append");
  expect(consequence::append_consequence_event(initial, delayed, reverse) ==
             consequence::ConsequenceStatus::Appended &&
             consequence::append_consequence_event(reverse, first, reverse) ==
                 consequence::ConsequenceStatus::Appended,
         "out-of-order events append into canonical order");
  expect(forward == reverse && reverse.faction_relation_count == 0U,
         "arrival order cannot change replay state and delayed evidence is inactive");
  auto &due = heap_state();
  expect(consequence::advance_consequence_time(reverse, 7U, due) ==
             consequence::ConsequenceStatus::Advanced &&
             due.faction_relation_count == 1U,
         "delayed consequence activates at its proper universe tick");

  auto &cancelled = heap_state();
  const auto cancel_witness = individual_witness(11U, 100U);
  std::array<consequence::Witness, consequence::kMaxWitnessesPerEvent> witnesses{};
  witnesses[0] = cancel_witness;
  expect(consequence::cancel_consequence_event(
             forward, first.event_id, 30U, 10U, forward.content_head, 2U,
             witnesses, 1U, cancelled) == consequence::ConsequenceStatus::Cancelled,
         "cancellation is an immutable witnessed tombstone");
  expect(cancelled.event_count == 3U && cancelled.reputation_count == 0U,
         "active cancellation removes prior effects while preserving event history");
  expect(consequence::validate_consequence_state(cancelled) ==
             consequence::ConsequenceStatus::Initialized,
         "cancelled state remains replay-valid");
}

void test_hostile_witness_provenance_and_capacity() {
  auto &state = heap_state();
  expect(consequence::initialize_consequence_state(
             0x1111U, 0x2222U, catalog(), state) ==
             consequence::ConsequenceStatus::Initialized,
         "hostile fixture initializes");
  auto forged = witnessed_choice(40U, 1U, state.content_head);
  forged.witnesses[0].confidence_bps = 1U;
  auto &sentinel = heap_state(state);
  expect(consequence::append_consequence_event(state, forged, sentinel) ==
             consequence::ConsequenceStatus::MissingValidatorReceipt &&
             sentinel == state,
         "forged witness confidence cannot cross the attestation boundary");

  auto stale = witnessed_choice(41U, 1U, state.content_head);
  stale.parent_head = 0xDEADU;
  seal_event(stale);
  expect(consequence::append_consequence_event(state, stale, sentinel) ==
             consequence::ConsequenceStatus::StaleHead && sentinel == state,
         "stale parent head rejects atomically");

  auto &full = heap_state(state);
  for (std::uint64_t i = 0; i < consequence::kMaxConsequenceEvents; ++i) {
    auto event = witnessed_choice(1000U + i, i, full.content_head);
    seal_event(event);
    auto &next = heap_state();
    const auto status = consequence::append_consequence_event(full, event, next);
    if (status != consequence::ConsequenceStatus::Appended) {
      expect(false, "bounded ledger accepts events up to its declared capacity");
      return;
    }
    full = next;
  }
  expect(full.event_count == consequence::kMaxConsequenceEvents,
         "ledger reaches exactly its declared event capacity");
  expect(full.reputations[0].accountability.survival <= 1000 &&
             full.reputations[0].accountability.survival >= -1000 &&
             full.reputations[0].standing.trust <= 1000 &&
             full.reputations[0].standing.trust >= -1000,
         "all derived accountability and standing facets remain bounded");
  const auto &before_overflow = heap_state(full);
  auto overflow = witnessed_choice(999999U, 999999U, full.content_head);
  seal_event(overflow);
  expect(consequence::append_consequence_event(full, overflow, sentinel) ==
             consequence::ConsequenceStatus::CapacityExceeded && sentinel == state,
         "overflow leaves caller output untouched");
  expect(consequence::validate_consequence_state(before_overflow) ==
             consequence::ConsequenceStatus::Initialized,
         "full bounded state remains valid");
}

} // namespace

int main() {
  test_initialization_and_plural_observers();
  test_explicit_faction_conflict_and_safety();
  test_bounded_epistemic_deception_and_revelation();
  test_deception_negatives_and_evidence_gates();
  test_validator_receipts_visibility_authorization_and_tails();
  test_temporal_evidence_cancellation_and_paging();
  test_institutions_displacement_sanctions_and_memory();
  test_harmed_party_confrontation_branches();
  test_arrival_order_delay_and_cancellation();
  test_hostile_witness_provenance_and_capacity();
  if (failures != 0) {
    std::cerr << failures << " karma/faction consequence test(s) failed\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
