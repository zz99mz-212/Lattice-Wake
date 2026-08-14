#ifndef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
#define LATTICEWAKE_CONSEQUENCE_TEST_ONLY 1
#endif

#include "society/consequence/v1/karma_faction_consequence_v1.hpp"

#include <array>
#include <cstdint>
#include <memory>

namespace consequence = latticewake::society::consequence::v1;

namespace {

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
  value.catalog_head = 71U;
  value.faction_count = 2U;
  value.factions[0] = {.id = 100U,
                       .identity = identity(1000U),
                       .content_head = 72U,
                       .variation_seed = 73U,
                       .policy_head = 74U,
                       .authorized_action_mask = 0x7FFFFU};
  value.factions[1] = {.id = 200U,
                       .identity = identity(2000U),
                       .content_head = 75U,
                       .variation_seed = 76U,
                       .policy_head = 77U,
                       .authorized_action_mask = 0x7FFFFU};
  value.actor_count = 2U;
  value.actors[0] = {.id = 10U,
                     .faction_id = 100U,
                     .agency_seed = 78U,
                     .variation_seed = 79U,
                     .policy_capability_head = 74U,
                     .authorized_action_mask = 0x7FFFFU};
  value.actors[1] = {.id = 20U,
                     .faction_id = 200U,
                     .agency_seed = 80U,
                     .variation_seed = 81U,
                     .policy_capability_head = 77U,
                     .authorized_action_mask = 0x7FFFFU};
  return value;
}

void seal(consequence::ConsequenceEvent &event) {
  event.event_digest = consequence::compute_consequence_event_digest(event);
  event.test_only_receipt =
      event.event_digest ^ UINT64_C(0xa19f6e42d03b7c55);
  auto &witness = event.witnesses[0];
  witness.test_only_receipt =
      event.event_digest ^ witness.observer_id ^ witness.observer_faction_id ^
      static_cast<std::uint64_t>(witness.confidence_bps) ^
      static_cast<std::uint64_t>(witness.perspective_uncertainty_bps) ^
      static_cast<std::uint64_t>(witness.visible_field_mask) ^
      static_cast<std::uint64_t>(witness.observation_budget) ^
      witness.observation_nonce ^ UINT64_C(0x6d73c4a8095ef211);
}

consequence::ConsequenceEvent event(
    std::uint64_t id, std::uint64_t tick, std::uint64_t content_head,
    const std::array<std::uint64_t, consequence::kMaxEvidencePerEvent>
        &evidence_ids) {
  consequence::ConsequenceEvent value{};
  value.event_id = id;
  value.tick = tick;
  value.effective_tick = tick;
  value.source_head = content_head;
  value.actor_id = 10U;
  value.target_actor_id = 20U;
  value.action = consequence::EventAction::SurvivalTradeoff;
  value.intent = consequence::IntentClass::Survival;
  value.outcome = consequence::OutcomeClass::Mixed;
  value.agency = consequence::AgencyClass::Chosen;
  value.accountability.survival = 1;
  value.witnesses[0] = {
      .kind = consequence::ObserverKind::Individual,
      .observer_id = 10U,
      .observer_faction_id = 100U,
      .confidence_bps = 9000U,
      .perspective_uncertainty_bps = 100U,
      .visible_field_mask = consequence::kAllKnowledgeFields,
      .observation_budget = 7U,
      .observation_nonce = id + 1U,
  };
  value.witness_count = 1U;
  for (std::size_t i = 0U; i < evidence_ids.size(); ++i) {
    value.evidence[i] = {
        .evidence_id = evidence_ids[i],
        .truth_event_id = id,
        .disposition = consequence::EvidenceDisposition::Testimony,
        .source_kind = consequence::EpistemicSourceKind::DirectWitness,
        .source_actor_id = 10U,
        .value_fields_mask = value.disclosed_field_mask,
        .value_words = {id},
        .value_count = 1U,
        .confidence_bps = 9000U,
        .causal_chain_head = content_head,
        .available_tick = tick,
    };
  }
  value.evidence_count = value.evidence.size();
  seal(value);
  return value;
}

} // namespace

int main() {
  constexpr std::uint64_t genesis_head = 91U;
  constexpr std::uint64_t content_head = 92U;
  auto current = std::make_unique<consequence::ConsequenceState>();
  auto next = std::make_unique<consequence::ConsequenceState>();
  if (consequence::initialize_consequence_state(
          genesis_head, content_head, catalog(), *current) !=
      consequence::ConsequenceStatus::Initialized)
    return 1;

  std::array<std::uint64_t, consequence::kMaxConsequenceEvents + 1U> ids{};
  std::size_t id_count = 0U;
  for (std::uint64_t id = 1U; id_count < ids.size(); ++id) {
    if (consequence::test_only_event_index_bucket_v1(id) == 0U)
      ids[id_count++] = id;
  }
  std::array<std::uint64_t,
             consequence::kMaxConsequenceEvents *
                 consequence::kMaxEvidencePerEvent>
      evidence_ids{};
  std::size_t evidence_id_count = 0U;
  for (std::uint64_t id = UINT64_C(0x100000);
       evidence_id_count < evidence_ids.size(); ++id) {
    if (consequence::test_only_evidence_index_bucket_v1(id) == 0U)
      evidence_ids[evidence_id_count++] = id;
  }
  for (std::size_t i = 0U; i < consequence::kMaxConsequenceEvents; ++i) {
    std::array<std::uint64_t, consequence::kMaxEvidencePerEvent> event_evidence{};
    for (std::size_t j = 0U; j < event_evidence.size(); ++j)
      event_evidence[j] =
          evidence_ids[i * consequence::kMaxEvidencePerEvent + j];
    const auto value = event(ids[i], static_cast<std::uint64_t>(i),
                             content_head, event_evidence);
    if (consequence::append_consequence_event(*current, value, *next) !=
        consequence::ConsequenceStatus::Appended)
      return 2;
    current.swap(next);
  }
  if (current->event_count != consequence::kMaxConsequenceEvents ||
      !current->work_receipt.linear_bound_satisfied ||
      current->work_receipt.validation_index_probe_count == 0U ||
      current->work_receipt.validation_item_count < current->event_count)
    return 3;
  *next = *current;
  std::array<std::uint64_t, consequence::kMaxEvidencePerEvent>
      overflow_evidence{};
  for (std::size_t i = 0U; i < overflow_evidence.size(); ++i)
    overflow_evidence[i] = UINT64_C(0xf0000000) + i;
  const auto overflow =
      event(ids.back(), consequence::kMaxConsequenceEvents, content_head,
            overflow_evidence);
  if (consequence::append_consequence_event(*current, overflow, *next) !=
          consequence::ConsequenceStatus::CapacityExceeded ||
      *next != *current)
    return 4;
  return consequence::validate_consequence_state(*current) ==
                 consequence::ConsequenceStatus::Initialized
             ? 0
             : 5;
}
