#include "society/consequence/v1/karma_faction_consequence_v1.hpp"

#include <memory>
#include <type_traits>

namespace consequence = latticewake::society::consequence::v1;

template <typename T>
concept HasTestOnlyReceipt = requires(T value) { value.test_only_receipt; };

static_assert(!HasTestOnlyReceipt<consequence::ConsequenceEvent>);
static_assert(!HasTestOnlyReceipt<consequence::Witness>);
static_assert(!std::is_constructible_v<
              consequence::authority::ValidatorAdmissionCapabilityV1>);

namespace {

consequence::FictionalIdentityKey identity() {
  return {.culture_id = 1U,
          .belief_id = 2U,
          .polity_id = 3U,
          .ancestry_id = 4U,
          .species_id = 5U,
          .territory_id = 6U,
          .resource_id = 7U,
          .generated_fictional_namespace = true};
}

consequence::FictionalIdentityCatalog catalog() {
  consequence::FictionalIdentityCatalog value{};
  value.catalog_head = 0xC001U;
  value.faction_count = 1U;
  value.factions[0] = {.id = 100U,
                       .identity = identity(),
                       .content_head = 0xC002U,
                       .variation_seed = 0xC003U,
                       .policy_head = 0xC004U,
                       .authorized_action_mask = 1U};
  value.actor_count = 1U;
  value.actors[0] = {.id = 10U,
                     .faction_id = 100U,
                     .agency_seed = 0xC005U,
                     .variation_seed = 0xC006U,
                     .policy_capability_head = 0xC004U,
                     .authorized_action_mask = 1U};
  return value;
}

} // namespace

int main() {
  auto state = std::make_unique<consequence::ConsequenceState>();
  auto output = std::make_unique<consequence::ConsequenceState>();
  if (consequence::initialize_consequence_state(0xA001U, 0xA002U, catalog(),
                                                *state) !=
      consequence::ConsequenceStatus::Initialized)
    return 1;
  *output = *state;

  consequence::ConsequenceEvent event{};
  event.event_id = 1U;
  event.source_head = state->content_head;
  event.actor_id = 10U;
  event.target_actor_id = 10U;
  event.intent = consequence::IntentClass::Survival;
  event.outcome = consequence::OutcomeClass::Mixed;
  event.agency = consequence::AgencyClass::Chosen;
  event.witnesses[0] = {.kind = consequence::ObserverKind::Individual,
                        .observer_id = 10U,
                        .observer_faction_id = 100U,
                        .confidence_bps = 9000U,
                        .perspective_uncertainty_bps = 100U,
                        .visible_field_mask = consequence::kAllKnowledgeFields,
                        .observation_budget = 7U,
                        .observation_nonce = 0xA003U};
  event.witness_count = 1U;
  event.event_digest = consequence::compute_consequence_event_digest(event);

  const auto status =
      consequence::append_consequence_event(*state, event, *output);
  return status == consequence::ConsequenceStatus::MissingValidatorReceipt &&
                 *output == *state
             ? 0
             : 2;
}
