#include "society/consequence/v1/karma_faction_consequence_v1.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <memory>
#include <new>
#include <tuple>

namespace latticewake::society::consequence::v1 {

namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kStateDomain = UINT64_C(0x4b41524d41563101); // KARMA-V1
constexpr std::uint64_t kEventDomain = UINT64_C(0x434f4e5345510101); // CONSEQ-V1
constexpr std::int32_t kFacetLimit = 1000;
constexpr std::uint32_t kKnownEventFlags =
    kEventUnintendedEffect | kEventDelayedEffect | kEventContested |
    kEventCriticalConsequence;
constexpr std::uint32_t kKnownSafetyFlags =
    kSafetySensitiveConflict | kSafetyViolence | kSafetyDiscrimination |
    kSafetyPersecution | kSafetyTrauma;
constexpr std::uint32_t kKnownAccessibilityFlags =
    kAccessibilityCaption | kAccessibilityNonVisualCue |
    kAccessibilityReducedIntensity | kAccessibilityPlainLanguage |
    kAccessibilitySkipOrSummarize;
constexpr std::uint32_t kKnownActionCapabilityMask = (UINT32_C(1) << 19U) - 1U;

class Writer final {
public:
  void u8(std::uint8_t value) noexcept {
    value_ ^= value;
    value_ *= kFnvPrime;
  }

  void boolean(bool value) noexcept { u8(value ? 1U : 0U); }

  void u16(std::uint16_t value) noexcept {
    u8(static_cast<std::uint8_t>(value));
    u8(static_cast<std::uint8_t>(value >> 8U));
  }

  void i16(std::int16_t value) noexcept {
    u16(static_cast<std::uint16_t>(value));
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

void write_accountability(Writer &writer,
                          const AccountabilityVector &value) noexcept {
  writer.i16(value.care);
  writer.i16(value.harm);
  writer.i16(value.repair);
  writer.i16(value.complicity);
  writer.i16(value.betrayal);
  writer.i16(value.mercy);
  writer.i16(value.survival);
}

void write_standing(Writer &writer, const StandingVector &value) noexcept {
  writer.i16(value.trust);
  writer.i16(value.respect);
  writer.i16(value.fear);
  writer.i16(value.reciprocity);
  writer.i16(value.grievance);
  writer.i16(value.legitimacy);
}

void write_grievance(Writer &writer, const GrievanceVector &value) noexcept {
  writer.i16(value.culture);
  writer.i16(value.belief);
  writer.i16(value.politics);
  writer.i16(value.ancestry);
  writer.i16(value.species);
  writer.i16(value.territory);
  writer.i16(value.resource);
}

void write_safety(Writer &writer,
                  const SafetyAccessibilityProfile &value) noexcept {
  writer.u32(value.safety_flags);
  writer.u32(value.accessibility_flags);
  writer.u16(value.severity);
  writer.u16(value.warning_text_id);
}

void write_identity(Writer &writer, const FictionalIdentityKey &value) noexcept {
  writer.u64(value.culture_id);
  writer.u64(value.belief_id);
  writer.u64(value.polity_id);
  writer.u64(value.ancestry_id);
  writer.u64(value.species_id);
  writer.u64(value.territory_id);
  writer.u64(value.resource_id);
  writer.boolean(value.generated_fictional_namespace);
}

void write_catalog(Writer &writer,
                   const FictionalIdentityCatalog &catalog) noexcept {
  writer.u64(catalog.catalog_head);
  writer.u64(catalog.faction_count);
  for (std::size_t i = 0; i < catalog.faction_count; ++i) {
    const auto &faction = catalog.factions[i];
    writer.u64(faction.id);
    write_identity(writer, faction.identity);
    writer.u64(faction.content_head);
    writer.u64(faction.variation_seed);
    writer.u64(faction.policy_head);
    writer.u32(faction.authorized_action_mask);
    write_safety(writer, faction.safety);
  }
  writer.u64(catalog.actor_count);
  for (std::size_t i = 0; i < catalog.actor_count; ++i) {
    const auto &actor = catalog.actors[i];
    writer.u64(actor.id);
    writer.u64(actor.faction_id);
    writer.u64(actor.agency_seed);
    writer.u64(actor.variation_seed);
    writer.u64(actor.policy_capability_head);
    writer.u32(actor.authorized_action_mask);
  }
  writer.u64(catalog.adversary_count);
  for (std::size_t i = 0; i < catalog.adversary_count; ++i) {
    const auto &adversary = catalog.adversaries[i];
    writer.u64(adversary.id);
    write_identity(writer, adversary.identity);
    writer.u64(adversary.content_head);
    writer.u64(adversary.legal_intent_head);
    writer.u64(adversary.ambiguity_seed);
    write_safety(writer, adversary.safety);
  }
}

void write_witness_fields(Writer &writer, const Witness &value,
                          bool /*include_receipt*/) noexcept {
  writer.u8(static_cast<std::uint8_t>(value.kind));
  writer.u64(value.observer_id);
  writer.u64(value.observer_faction_id);
  writer.u16(value.confidence_bps);
  writer.u16(value.perspective_uncertainty_bps);
  writer.u32(value.visible_field_mask);
  writer.u16(value.observation_budget);
  writer.u64(value.observation_nonce);
}

void write_claim(Writer &writer, const ExplicitFactionClaim &value) noexcept {
  writer.boolean(value.present);
  writer.u64(value.source_faction_id);
  writer.u64(value.target_faction_id);
  writer.u8(static_cast<std::uint8_t>(value.primary_axis));
  writer.u8(static_cast<std::uint8_t>(value.action));
  writer.i16(value.magnitude);
  writer.u64(value.policy_head);
  writer.u64(value.evidence_event_id);
}

void write_deception(Writer &writer, const DeceptionProfile &value) noexcept {
  writer.boolean(value.present);
  writer.u8(static_cast<std::uint8_t>(value.mode));
  writer.u64(value.truth_event_id);
  writer.u64(value.evidence_event_id);
  writer.u64(value.deceiver_id);
  writer.u64(value.framed_actor_id);
  writer.u32(value.disclosed_field_mask);
  writer.u32(value.concealed_field_mask);
  writer.u16(value.offer_cost);
  writer.u16(value.offer_benefit);
  writer.u64(value.legal_intent_head);
  writer.u64(value.source_chain_head);
  writer.boolean(value.attempted_law_override);
}

void write_evidence(Writer &writer, const EvidenceRecord &value) noexcept {
  writer.u64(value.evidence_id);
  writer.u64(value.truth_event_id);
  writer.u8(static_cast<std::uint8_t>(value.disposition));
  writer.u8(static_cast<std::uint8_t>(value.source_kind));
  writer.u64(value.source_actor_id);
  writer.u32(value.value_fields_mask);
  writer.u8(value.value_count);
  for (std::size_t i = 0; i < value.value_count && i < value.value_words.size(); ++i)
    writer.u64(value.value_words[i]);
  writer.u16(value.confidence_bps);
  writer.u64(value.parent_evidence_id);
  writer.u64(value.corroborates_event_id);
  writer.u64(value.refutes_event_id);
  writer.u64(value.causal_chain_head);
  writer.u64(value.available_tick);
}

void write_social_record(Writer &writer, const SocialRecord &value) noexcept {
  writer.boolean(value.present);
  writer.u64(value.record_id);
  writer.u8(static_cast<std::uint8_t>(value.kind));
  writer.u8(static_cast<std::uint8_t>(value.status));
  writer.u64(value.primary_faction_id);
  writer.u64(value.secondary_faction_id);
  writer.u64(value.subject_id);
  writer.u64(value.source_event_id);
  writer.u64(value.related_event_id);
  writer.u64(value.policy_head);
  writer.i16(value.value);
  writer.u32(value.amount);
  writer.u64(value.content_head);
}

void write_confrontation(Writer &writer,
                         const ConfrontationRecord &value) noexcept {
  writer.u64(value.event_id);
  writer.u64(value.harmed_party_id);
  writer.u64(value.victim_link_event_id);
  writer.u8(static_cast<std::uint8_t>(value.outcome));
  writer.u64(value.evidence_event_id);
}

void write_event_fields(Writer &writer, const ConsequenceEvent &event,
                        bool include_witness_attestations) noexcept {
  writer.u32(event.version);
  writer.u64(event.event_id);
  writer.u64(event.tick);
  writer.u64(event.effective_tick);
  writer.u64(event.source_head);
  writer.u64(event.parent_head);
  writer.u64(event.parent_event_id);
  writer.u64(event.actor_id);
  writer.u64(event.target_actor_id);
  writer.u8(static_cast<std::uint8_t>(event.action));
  writer.u8(static_cast<std::uint8_t>(event.intent));
  writer.u8(static_cast<std::uint8_t>(event.outcome));
  writer.u8(static_cast<std::uint8_t>(event.agency));
  writer.u16(event.delay_ticks);
  writer.u16(event.uncertainty_bps);
  writer.u32(event.flags);
  writer.u32(event.disclosed_field_mask);
  writer.u64(event.evidence_chain_head);
  writer.u64(event.evidence_event_id);
  writer.u8(static_cast<std::uint8_t>(event.evidence_kind));
  write_accountability(writer, event.accountability);
  write_grievance(writer, event.grievance);
  write_claim(writer, event.faction_claim);
  write_deception(writer, event.deception);
  writer.u64(event.cancelled_event_id);
  write_safety(writer, event.safety);
  writer.u64(event.witness_count);
  for (std::size_t i = 0; i < event.witness_count; ++i)
    write_witness_fields(writer, event.witnesses[i], include_witness_attestations);
  writer.u64(event.evidence_count);
  for (std::size_t i = 0; i < event.evidence_count; ++i)
    write_evidence(writer, event.evidence[i]);
  write_social_record(writer, event.social_record);
  writer.u64(event.harmed_party_id);
  writer.u64(event.victim_link_event_id);
  writer.u8(static_cast<std::uint8_t>(event.confrontation_outcome));
}

#ifdef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
constexpr std::uint64_t kTestEventReceiptMarker =
    UINT64_C(0xa19f6e42d03b7c55);
constexpr std::uint64_t kTestWitnessReceiptMarker =
    UINT64_C(0x6d73c4a8095ef211);

[[nodiscard]] bool validator_event_admitted_v1(
    const ConsequenceEvent &event) noexcept {
  return event.test_only_receipt ==
         (event.event_digest ^ kTestEventReceiptMarker);
}

[[nodiscard]] bool validator_witness_admitted_v1(
    const ConsequenceEvent &event, const Witness &witness) noexcept {
  return witness.test_only_receipt ==
         (event.event_digest ^ witness.observer_id ^
          witness.observer_faction_id ^
          static_cast<std::uint64_t>(witness.confidence_bps) ^
          static_cast<std::uint64_t>(witness.perspective_uncertainty_bps) ^
          static_cast<std::uint64_t>(witness.visible_field_mask) ^
          static_cast<std::uint64_t>(witness.observation_budget) ^
          witness.observation_nonce ^ kTestWitnessReceiptMarker);
}
#else
[[nodiscard]] bool validator_event_admitted_v1(
    const ConsequenceEvent &) noexcept {
  return false;
}

[[nodiscard]] bool validator_witness_admitted_v1(
    const ConsequenceEvent &, const Witness &) noexcept {
  return false;
}
#endif

void write_reputation(Writer &writer,
                      const IndividualReputation &value) noexcept {
  writer.u64(value.subject_id);
  writer.u8(static_cast<std::uint8_t>(value.observer_kind));
  writer.u64(value.observer_id);
  writer.u64(value.observer_faction_id);
  write_accountability(writer, value.accountability);
  write_standing(writer, value.standing);
  writer.u32(value.evidence_count);
  writer.u64(value.first_event_id);
  writer.u64(value.last_event_id);
}

void write_relation(Writer &writer, const FactionRelation &value) noexcept {
  writer.u64(value.source_faction_id);
  writer.u64(value.target_faction_id);
  write_standing(writer, value.standing);
  write_grievance(writer, value.grievances);
  writer.u8(value.active_axis_mask);
  writer.u8(static_cast<std::uint8_t>(value.disposition));
  writer.u32(value.explicit_evidence_count);
  writer.u64(value.last_event_id);
}

void write_coalition(Writer &writer, const CoalitionLink &value) noexcept {
  writer.u64(value.first_faction_id);
  writer.u64(value.second_faction_id);
  writer.u8(static_cast<std::uint8_t>(value.status));
  writer.u64(value.last_event_id);
}

void write_epistemic_view(Writer &writer, const EpistemicView &value) noexcept {
  writer.u64(value.truth_event_id);
  writer.u8(static_cast<std::uint8_t>(value.observer_kind));
  writer.u64(value.observer_id);
  writer.u64(value.observer_faction_id);
  writer.u32(value.known_fields_mask);
  writer.u32(value.concealed_fields_mask);
  writer.u16(value.belief_confidence_bps);
  writer.u8(static_cast<std::uint8_t>(value.source_kind));
  writer.u64(value.source_event_id);
  writer.u64(value.source_chain_head);
  writer.u8(static_cast<std::uint8_t>(value.status));
  writer.u32(value.revision_count);
}

[[nodiscard]] bool valid_observer_kind(ObserverKind value) noexcept {
  return value == ObserverKind::Individual || value == ObserverKind::Faction;
}

[[nodiscard]] bool valid_axis(GrievanceAxis value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(GrievanceAxis::Resource);
}

[[nodiscard]] bool valid_intent(IntentClass value) noexcept {
  return value != IntentClass::Unknown &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(IntentClass::Testimony);
}

[[nodiscard]] bool valid_outcome(OutcomeClass value) noexcept {
  return value != OutcomeClass::Unknown &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(OutcomeClass::Unresolved);
}

[[nodiscard]] bool valid_agency(AgencyClass value) noexcept {
  return value != AgencyClass::Unknown &&
         static_cast<std::uint8_t>(value) <=
             static_cast<std::uint8_t>(AgencyClass::Distributed);
}

[[nodiscard]] bool valid_event_action(EventAction value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(EventAction::Confrontation);
}

[[nodiscard]] bool valid_conflict_action(FactionConflictAction value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(FactionConflictAction::PeaceTreaty);
}

[[nodiscard]] std::uint32_t conflict_action_bit(
    FactionConflictAction value) noexcept {
  const auto ordinal = static_cast<std::uint8_t>(value);
  return ordinal < 32U ? (UINT32_C(1) << ordinal) : 0U;
}

[[nodiscard]] bool valid_disposition(ConflictDisposition value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(ConflictDisposition::Peace);
}

[[nodiscard]] bool valid_coalition_status(CoalitionStatus value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(CoalitionStatus::Dissolved);
}

[[nodiscard]] bool valid_deception_mode(DeceptionMode value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(DeceptionMode::DelayedRevelation);
}

[[nodiscard]] bool valid_source_kind(EpistemicSourceKind value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(EpistemicSourceKind::CausalTrace);
}

[[nodiscard]] bool valid_epistemic_status(EpistemicStatus value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(EpistemicStatus::Refuted);
}

[[nodiscard]] bool valid_evidence_disposition(
    EvidenceDisposition value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(EvidenceDisposition::CausalTrace);
}

[[nodiscard]] bool valid_social_kind(SocialRecordKind value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(SocialRecordKind::PostConflictMemory);
}

[[nodiscard]] bool valid_social_status(SocialRecordStatus value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(SocialRecordStatus::Remembered);
}

[[nodiscard]] bool valid_confrontation_outcome(
    ConfrontationOutcome value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(ConfrontationOutcome::Reconciled);
}

[[nodiscard]] bool valid_id(EntityId value) noexcept { return value != 0U; }

[[nodiscard]] bool valid_identity(const FictionalIdentityKey &identity) noexcept {
  return identity.generated_fictional_namespace &&
         valid_id(identity.culture_id) && valid_id(identity.belief_id) &&
         valid_id(identity.polity_id) && valid_id(identity.ancestry_id) &&
         valid_id(identity.species_id) && valid_id(identity.territory_id) &&
         valid_id(identity.resource_id);
}

[[nodiscard]] bool valid_facet(std::int16_t value) noexcept {
  return value >= -kFacetLimit && value <= kFacetLimit;
}

[[nodiscard]] bool valid_accountability(
    const AccountabilityVector &value) noexcept {
  return valid_facet(value.care) && valid_facet(value.harm) &&
         valid_facet(value.repair) && valid_facet(value.complicity) &&
         valid_facet(value.betrayal) && valid_facet(value.mercy) &&
         valid_facet(value.survival);
}

[[nodiscard]] bool valid_grievance(const GrievanceVector &value) noexcept {
  return valid_facet(value.culture) && valid_facet(value.belief) &&
         valid_facet(value.politics) && valid_facet(value.ancestry) &&
         valid_facet(value.species) && valid_facet(value.territory) &&
         valid_facet(value.resource);
}

[[nodiscard]] bool valid_standing(const StandingVector &value) noexcept {
  return valid_facet(value.trust) && valid_facet(value.respect) &&
         valid_facet(value.fear) && valid_facet(value.reciprocity) &&
         valid_facet(value.grievance) && valid_facet(value.legitimacy);
}

[[nodiscard]] bool valid_safety(const SafetyAccessibilityProfile &value) noexcept {
  return value.severity <= 1000U;
}

[[nodiscard]] const FactionProfile *find_faction(
    const FictionalIdentityCatalog &catalog, FactionId id) noexcept {
  for (std::size_t i = 0; i < catalog.faction_count; ++i)
    if (catalog.factions[i].id == id)
      return &catalog.factions[i];
  return nullptr;
}

[[nodiscard]] const ActorProfile *find_actor(
    const FictionalIdentityCatalog &catalog, EntityId id) noexcept {
  for (std::size_t i = 0; i < catalog.actor_count; ++i)
    if (catalog.actors[i].id == id)
      return &catalog.actors[i];
  return nullptr;
}

[[nodiscard]] const FictionalAdversaryProfile *find_adversary(
    const FictionalIdentityCatalog &catalog, EntityId id) noexcept {
  for (std::size_t i = 0; i < catalog.adversary_count; ++i)
    if (catalog.adversaries[i].id == id)
      return &catalog.adversaries[i];
  return nullptr;
}

[[nodiscard]] bool known_agent(const FictionalIdentityCatalog &catalog,
                               EntityId id) noexcept {
  return find_actor(catalog, id) != nullptr ||
         find_adversary(catalog, id) != nullptr;
}

template <std::size_t SlotCount> class CatalogIdSet final {
public:
  [[nodiscard]] bool insert(std::uint64_t id) noexcept {
    if (id == 0U)
      return false;
    const auto base = static_cast<std::size_t>(
                          (id ^ (id >> 33U)) * UINT64_C(0xff51afd7ed558ccd)) &
                      (slots_.size() - 1U);
    for (std::size_t probe = 0U; probe < slots_.size(); ++probe) {
      auto &slot = slots_[(base + probe) & (slots_.size() - 1U)];
      if (slot == 0U) {
        slot = id;
        return true;
      }
      if (slot == id)
        return false;
    }
    return false;
  }

  [[nodiscard]] bool contains(std::uint64_t id) const noexcept {
    if (id == 0U)
      return false;
    const auto base = static_cast<std::size_t>(
                          (id ^ (id >> 33U)) * UINT64_C(0xff51afd7ed558ccd)) &
                      (slots_.size() - 1U);
    for (std::size_t probe = 0U; probe < slots_.size(); ++probe) {
      const auto slot = slots_[(base + probe) & (slots_.size() - 1U)];
      if (slot == 0U)
        return false;
      if (slot == id)
        return true;
    }
    return false;
  }

private:
  static_assert((SlotCount & (SlotCount - 1U)) == 0U);
  std::array<std::uint64_t, SlotCount> slots_{};
};

[[nodiscard]] bool valid_catalog(const FictionalIdentityCatalog &catalog) noexcept {
  if (catalog.catalog_head == 0U || catalog.faction_count == 0U ||
      catalog.faction_count > catalog.factions.size() ||
      catalog.actor_count == 0U || catalog.actor_count > catalog.actors.size() ||
      catalog.adversary_count > catalog.adversaries.size())
    return false;
  CatalogIdSet<64U> faction_ids;
  CatalogIdSet<256U> agent_ids;
  for (std::size_t i = 0; i < catalog.faction_count; ++i) {
    const auto &faction = catalog.factions[i];
    if (!valid_id(faction.id) || !valid_identity(faction.identity) ||
        faction.content_head == 0U || faction.variation_seed == 0U ||
        faction.policy_head == 0U || faction.authorized_action_mask == 0U ||
        (faction.authorized_action_mask & ~kKnownActionCapabilityMask) != 0U ||
        (faction.safety.safety_flags & ~kKnownSafetyFlags) != 0U ||
        (faction.safety.accessibility_flags & ~kKnownAccessibilityFlags) != 0U ||
        !valid_safety(faction.safety) || !faction_ids.insert(faction.id))
      return false;
  }
  for (std::size_t i = 0; i < catalog.actor_count; ++i) {
    const auto &actor = catalog.actors[i];
    if (!valid_id(actor.id) || !faction_ids.contains(actor.faction_id) ||
        actor.agency_seed == 0U || actor.variation_seed == 0U ||
        actor.policy_capability_head == 0U || actor.authorized_action_mask == 0U ||
        (actor.authorized_action_mask & ~kKnownActionCapabilityMask) != 0U ||
        !agent_ids.insert(actor.id))
      return false;
  }
  for (std::size_t i = 0; i < catalog.adversary_count; ++i) {
    const auto &adversary = catalog.adversaries[i];
    if (!valid_id(adversary.id) || !valid_identity(adversary.identity) ||
        adversary.content_head == 0U || adversary.legal_intent_head == 0U ||
        adversary.ambiguity_seed == 0U || !valid_safety(adversary.safety) ||
        !agent_ids.insert(adversary.id))
      return false;
    if ((adversary.safety.safety_flags & ~kKnownSafetyFlags) != 0U ||
        (adversary.safety.accessibility_flags & ~kKnownAccessibilityFlags) != 0U)
      return false;
  }
  for (std::size_t i = catalog.faction_count; i < catalog.factions.size(); ++i)
    if (!(catalog.factions[i] == FactionProfile{}))
      return false;
  for (std::size_t i = catalog.actor_count; i < catalog.actors.size(); ++i)
    if (!(catalog.actors[i] == ActorProfile{}))
      return false;
  for (std::size_t i = catalog.adversary_count;
       i < catalog.adversaries.size(); ++i)
    if (!(catalog.adversaries[i] == FictionalAdversaryProfile{}))
      return false;
  return true;
}

[[nodiscard]] bool is_sensitive(FactionConflictAction action) noexcept {
  return action == FactionConflictAction::Discrimination ||
         action == FactionConflictAction::Persecution ||
         action == FactionConflictAction::Skirmish ||
         action == FactionConflictAction::WarDeclaration;
}

[[nodiscard]] bool has_sensitive_safety(
    const SafetyAccessibilityProfile &profile) noexcept {
  constexpr auto safety = kSafetySensitiveConflict | kSafetyViolence;
  constexpr auto access = kAccessibilityCaption | kAccessibilityNonVisualCue |
                          kAccessibilityReducedIntensity |
                          kAccessibilitySkipOrSummarize;
  return (profile.safety_flags & kSafetySensitiveConflict) != 0U &&
         (profile.safety_flags & safety) == safety && profile.severity != 0U &&
         profile.warning_text_id != 0U &&
         (profile.accessibility_flags & kAccessibilityCaption) != 0U &&
         (profile.accessibility_flags & kAccessibilityNonVisualCue) != 0U &&
         (profile.accessibility_flags & access) != 0U;
}

[[nodiscard]] bool has_action_safety(FactionConflictAction action,
                                     const SafetyAccessibilityProfile &profile) noexcept {
  if (!has_sensitive_safety(profile))
    return false;
  if (action == FactionConflictAction::Discrimination &&
      (profile.safety_flags & kSafetyDiscrimination) == 0U)
    return false;
  if (action == FactionConflictAction::Persecution &&
      (profile.safety_flags & kSafetyPersecution) == 0U)
    return false;
  return true;
}

[[nodiscard]] bool all_zero(const AccountabilityVector &value) noexcept {
  return value == AccountabilityVector{};
}

[[nodiscard]] bool all_zero(const GrievanceVector &value) noexcept {
  return value == GrievanceVector{};
}

[[nodiscard]] std::uint8_t axis_bit(GrievanceAxis axis) noexcept {
  return static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(axis));
}

[[nodiscard]] std::int16_t clamp_i16(std::int32_t value) noexcept {
  return static_cast<std::int16_t>(std::clamp<std::int32_t>(
      value, -kFacetLimit, kFacetLimit));
}

void add_facet(std::int16_t &destination, std::int32_t delta) noexcept {
  destination = clamp_i16(static_cast<std::int32_t>(destination) + delta);
}

[[nodiscard]] std::int32_t weighted(std::int16_t value,
                                    std::uint64_t weight) noexcept {
  return static_cast<std::int32_t>(
      (static_cast<std::int64_t>(value) * static_cast<std::int64_t>(weight)) /
      10000LL);
}

[[nodiscard]] std::uint64_t witness_weight(const ConsequenceEvent &event,
                                           const Witness &witness) noexcept {
  const auto confidence = static_cast<std::uint64_t>(witness.confidence_bps);
  const auto perspective =
      static_cast<std::uint64_t>(10000U - witness.perspective_uncertainty_bps);
  const auto event_certainty =
      static_cast<std::uint64_t>(10000U - event.uncertainty_bps);
  return (confidence * perspective / 10000U) * event_certainty / 10000U;
}

[[nodiscard]] std::uint64_t average_claim_weight(
    const ConsequenceEvent &event) noexcept {
  if (event.witness_count == 0U)
    return 0U;
  std::uint64_t total = 0U;
  for (std::size_t i = 0; i < event.witness_count; ++i)
    total += witness_weight(event, event.witnesses[i]);
  return total / event.witness_count;
}

[[nodiscard]] bool event_key_less(const ConsequenceEvent &left,
                                  const ConsequenceEvent &right) noexcept {
  return left.effective_tick < right.effective_tick ||
         (left.effective_tick == right.effective_tick &&
          (left.tick < right.tick ||
           (left.tick == right.tick && left.event_id < right.event_id)));
}

constexpr std::size_t kEventDirectIndexSlots = 512U;
// Full-table probing prevents legal collision-heavy pages from failing before
// their declared capacity. Slot count is a fixed E1 page constant, so the
// charged worst-case remains linear in emitted/validated page items.
constexpr std::size_t kMaximumDirectIndexProbe = kEventDirectIndexSlots;

struct EventDirectIndexSlot final {
  EventId event_id = 0U;
  std::uint16_t ledger_index_plus_one = 0U;
};

[[nodiscard]] std::uint64_t mix_direct_key(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

[[nodiscard]] std::uint64_t combine_direct_key(std::uint64_t seed,
                                               std::uint64_t value) noexcept {
  return mix_direct_key(seed ^
                        (mix_direct_key(value) + UINT64_C(0x9e3779b97f4a7c15)));
}

class EventDirectIndex final {
public:
  [[nodiscard]] bool insert(EventId event_id,
                            std::size_t ledger_index) noexcept {
    if (event_id == 0U || ledger_index >= kMaxConsequenceEvents)
      return false;
    const auto base = static_cast<std::size_t>(mix_direct_key(event_id)) &
                      (slots_.size() - 1U);
    for (std::size_t probe = 0U; probe < slots_.size(); ++probe) {
      ++probe_count_;
      auto &slot = slots_[(base + probe) & (slots_.size() - 1U)];
      if (slot.event_id == 0U) {
        slot.event_id = event_id;
        slot.ledger_index_plus_one =
            static_cast<std::uint16_t>(ledger_index + 1U);
        return true;
      }
      if (slot.event_id == event_id)
        return false;
    }
    return false;
  }

  [[nodiscard]] bool find(EventId event_id,
                          std::size_t &ledger_index) noexcept {
    if (event_id == 0U)
      return false;
    const auto base = static_cast<std::size_t>(mix_direct_key(event_id)) &
                      (slots_.size() - 1U);
    for (std::size_t probe = 0U; probe < slots_.size(); ++probe) {
      ++probe_count_;
      const auto &slot = slots_[(base + probe) & (slots_.size() - 1U)];
      if (slot.event_id == 0U)
        return false;
      if (slot.event_id == event_id) {
        ledger_index =
            static_cast<std::size_t>(slot.ledger_index_plus_one - 1U);
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] std::uint32_t probe_count() const noexcept {
    return probe_count_;
  }

private:
  static_assert((kEventDirectIndexSlots & (kEventDirectIndexSlots - 1U)) == 0U);
  std::array<EventDirectIndexSlot, kEventDirectIndexSlots> slots_{};
  std::uint32_t probe_count_ = 0U;
};

struct DerivedDirectIndexSlot final {
  std::uint64_t key_hash = 0U;
  std::uint16_t value_index_plus_one = 0U;
};

template <std::size_t SlotCount>
class DerivedDirectIndex final {
public:
  template <typename Equal>
  [[nodiscard]] bool find(std::uint64_t key_hash, Equal equal,
                          std::size_t &value_index) noexcept {
    const auto base = static_cast<std::size_t>(mix_direct_key(key_hash)) &
                      (slots_.size() - 1U);
    for (std::size_t probe = 0U; probe < slots_.size(); ++probe) {
      ++probe_count_;
      const auto &slot = slots_[(base + probe) & (slots_.size() - 1U)];
      if (slot.value_index_plus_one == 0U)
        return false;
      const auto candidate =
          static_cast<std::size_t>(slot.value_index_plus_one - 1U);
      if (slot.key_hash == key_hash && equal(candidate)) {
        value_index = candidate;
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] bool insert(std::uint64_t key_hash,
                            std::size_t value_index) noexcept {
    if (value_index >= std::numeric_limits<std::uint16_t>::max())
      return false;
    const auto base = static_cast<std::size_t>(mix_direct_key(key_hash)) &
                      (slots_.size() - 1U);
    for (std::size_t probe = 0U; probe < slots_.size(); ++probe) {
      ++probe_count_;
      auto &slot = slots_[(base + probe) & (slots_.size() - 1U)];
      if (slot.value_index_plus_one == 0U) {
        slot.key_hash = key_hash;
        slot.value_index_plus_one =
            static_cast<std::uint16_t>(value_index + 1U);
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] std::uint32_t probe_count() const noexcept {
    return probe_count_;
  }

private:
  static_assert((SlotCount & (SlotCount - 1U)) == 0U);
  std::array<DerivedDirectIndexSlot, SlotCount> slots_{};
  std::uint32_t probe_count_ = 0U;
};

using ReputationDirectIndex = DerivedDirectIndex<256U>;
using RelationDirectIndex = DerivedDirectIndex<128U>;
using CoalitionDirectIndex = DerivedDirectIndex<64U>;
using EpistemicDirectIndex = DerivedDirectIndex<512U>;
using SocialDirectIndex = DerivedDirectIndex<128U>;

template <typename Value, std::size_t Capacity, typename KeyComponent>
[[nodiscard]] std::uint64_t radix_sort_active(
    std::array<Value, Capacity> &values, std::size_t count,
    std::size_t component_count, KeyComponent key_component) noexcept {
  if (count < 2U)
    return 0U;
  std::array<Value, Capacity> scratch{};
  bool source_is_values = true;
  std::uint64_t work_units = 0U;
  for (std::size_t component = component_count; component > 0U; --component) {
    for (unsigned byte = 0U; byte < 8U; ++byte) {
      std::array<std::size_t, 256U> counts{};
      for (std::size_t i = 0U; i < count; ++i) {
        const auto &value = source_is_values ? values[i] : scratch[i];
        const auto digit = static_cast<std::uint8_t>(
            key_component(value, component - 1U) >> (byte * 8U));
        ++counts[digit];
      }
      std::array<std::size_t, 256U> offsets{};
      std::size_t running = 0U;
      for (std::size_t digit = 0U; digit < counts.size(); ++digit) {
        offsets[digit] = running;
        running += counts[digit];
      }
      for (std::size_t i = 0U; i < count; ++i) {
        const auto &value = source_is_values ? values[i] : scratch[i];
        const auto digit = static_cast<std::uint8_t>(
            key_component(value, component - 1U) >> (byte * 8U));
        if (source_is_values)
          scratch[offsets[digit]++] = value;
        else
          values[offsets[digit]++] = value;
      }
      source_is_values = !source_is_values;
      work_units += static_cast<std::uint64_t>(count) * 2U + counts.size();
    }
  }
  // Eight byte passes per component guarantee the final source is `values`.
  return source_is_values ? work_units : 0U;
}

using EvidenceDirectIndex = DerivedDirectIndex<512U>;

struct ValidationIndexes final {
  EventDirectIndex events{};
  EventDirectIndex cancellations{};
  EvidenceDirectIndex evidence{};
  std::uint32_t item_count = 0U;
};

[[nodiscard]] const ConsequenceEvent *indexed_event(
    const ConsequenceState &state, ValidationIndexes &indexes,
    EventId id) noexcept {
  std::size_t ledger_index = 0U;
  return indexes.events.find(id, ledger_index) &&
                 ledger_index < state.event_count
             ? &state.ledger[ledger_index]
             : nullptr;
}

[[nodiscard]] const EvidenceRecord *indexed_evidence(
    const ConsequenceState &state, ValidationIndexes &indexes, EventId id,
    const ConsequenceEvent **owner = nullptr) noexcept {
  std::size_t flat_index = 0U;
  const auto key_hash = combine_direct_key(UINT64_C(0x45564944454e4345), id);
  if (!indexes.evidence.find(
          key_hash,
          [&](std::size_t candidate) noexcept {
            const auto event_index = candidate / kMaxEvidencePerEvent;
            const auto evidence_index = candidate % kMaxEvidencePerEvent;
            return event_index < state.event_count &&
                   evidence_index < state.ledger[event_index].evidence_count &&
                   state.ledger[event_index].evidence[evidence_index].evidence_id == id;
          },
          flat_index))
    return nullptr;
  const auto event_index = flat_index / kMaxEvidencePerEvent;
  const auto evidence_index = flat_index % kMaxEvidencePerEvent;
  if (owner != nullptr)
    *owner = &state.ledger[event_index];
  return &state.ledger[event_index].evidence[evidence_index];
}

[[nodiscard]] bool build_validation_indexes(
    const ConsequenceState &state, ValidationIndexes &indexes) noexcept {
  for (std::size_t i = 0U; i < state.event_count; ++i) {
    const auto &event = state.ledger[i];
    ++indexes.item_count;
    if (!indexes.events.insert(event.event_id, i))
      return false;
    if (event.action == EventAction::Cancellation &&
        !indexes.cancellations.insert(event.cancelled_event_id, i))
      return false;
    for (std::size_t j = 0U; j < event.evidence_count; ++j) {
      ++indexes.item_count;
      const auto id = event.evidence[j].evidence_id;
      const auto key_hash =
          combine_direct_key(UINT64_C(0x45564944454e4345), id);
      std::size_t duplicate = 0U;
      if (indexes.evidence.find(
              key_hash,
              [&](std::size_t candidate) noexcept {
                const auto event_index = candidate / kMaxEvidencePerEvent;
                const auto evidence_index = candidate % kMaxEvidencePerEvent;
                return event_index < state.event_count &&
                       evidence_index <
                           state.ledger[event_index].evidence_count &&
                       state.ledger[event_index]
                               .evidence[evidence_index]
                               .evidence_id == id;
              },
              duplicate) ||
          !indexes.evidence.insert(key_hash, i * kMaxEvidencePerEvent + j))
        return false;
    }
  }
  return true;
}

[[nodiscard]] std::uint32_t validation_probe_count(
    const ValidationIndexes &indexes) noexcept {
  return indexes.events.probe_count() + indexes.cancellations.probe_count() +
         indexes.evidence.probe_count();
}

[[nodiscard]] bool event_has_evidence(const ConsequenceState &state,
                                      ValidationIndexes &indexes,
                                      EventId event_id) noexcept {
  const auto *event = indexed_event(state, indexes, event_id);
  return event != nullptr && event->evidence_count != 0U;
}

[[nodiscard]] bool event_has_available_evidence(
    const ConsequenceState &state, ValidationIndexes &indexes,
    EventId event_id, std::uint64_t tick,
    const ConsequenceEvent *current_event = nullptr) noexcept {
  const auto *event = indexed_event(state, indexes, event_id);
  if (event == nullptr && current_event != nullptr &&
      current_event->event_id == event_id)
    event = current_event;
  if (event == nullptr)
    return false;
  for (std::size_t i = 0; i < event->evidence_count; ++i)
    if (event->evidence[i].available_tick <= tick)
      return true;
  return false;
}

[[nodiscard]] bool has_indexed_cancellation(
    ValidationIndexes &indexes, EventId id) noexcept {
  std::size_t unused = 0U;
  return indexes.cancellations.find(id, unused);
}

[[nodiscard]] bool same_observer(const IndividualReputation &value,
                                 const Witness &witness) noexcept {
  return value.observer_kind == witness.kind &&
         value.observer_id == witness.observer_id &&
         value.observer_faction_id == witness.observer_faction_id;
}

[[nodiscard]] std::uint64_t reputation_key_hash(
    EntityId subject, const Witness &witness) noexcept {
  auto hash = combine_direct_key(UINT64_C(0x5245505554415449), subject);
  hash = combine_direct_key(hash,
                            static_cast<std::uint8_t>(witness.kind));
  hash = combine_direct_key(hash, witness.observer_id);
  return combine_direct_key(hash, witness.observer_faction_id);
}

[[nodiscard]] std::uint64_t relation_key_hash(FactionId source,
                                              FactionId target) noexcept {
  return combine_direct_key(combine_direct_key(
                                UINT64_C(0x52454c4154494f4e), source),
                            target);
}

[[nodiscard]] std::uint64_t coalition_key_hash(FactionId first,
                                               FactionId second) noexcept {
  return combine_direct_key(combine_direct_key(
                                UINT64_C(0x434f414c4954494f), first),
                            second);
}

[[nodiscard]] std::uint64_t epistemic_key_hash(
    EventId truth_event_id, const Witness &witness) noexcept {
  auto hash = combine_direct_key(UINT64_C(0x4550495354454d49),
                                 truth_event_id);
  hash = combine_direct_key(hash,
                            static_cast<std::uint8_t>(witness.kind));
  hash = combine_direct_key(hash, witness.observer_id);
  return combine_direct_key(hash, witness.observer_faction_id);
}

void apply_accountability(AccountabilityVector &destination,
                          const AccountabilityVector &source,
                          std::uint64_t weight) noexcept {
  add_facet(destination.care, weighted(source.care, weight));
  add_facet(destination.harm, weighted(source.harm, weight));
  add_facet(destination.repair, weighted(source.repair, weight));
  add_facet(destination.complicity, weighted(source.complicity, weight));
  add_facet(destination.betrayal, weighted(source.betrayal, weight));
  add_facet(destination.mercy, weighted(source.mercy, weight));
  add_facet(destination.survival, weighted(source.survival, weight));
}

void apply_standing_from_accountability(
    StandingVector &destination, const AccountabilityVector &source,
    std::uint64_t weight) noexcept {
  const auto care = weighted(source.care, weight);
  const auto harm = weighted(source.harm, weight);
  const auto repair = weighted(source.repair, weight);
  const auto complicity = weighted(source.complicity, weight);
  const auto betrayal = weighted(source.betrayal, weight);
  const auto mercy = weighted(source.mercy, weight);
  const auto survival = weighted(source.survival, weight);
  add_facet(destination.trust, care + repair - harm - betrayal);
  add_facet(destination.respect, care + repair + mercy - betrayal);
  add_facet(destination.fear, harm + complicity - mercy);
  add_facet(destination.reciprocity, care + repair + survival - complicity);
  add_facet(destination.grievance, harm + betrayal + complicity - repair);
  add_facet(destination.legitimacy, care + repair + mercy - harm - complicity);
}

[[nodiscard]] bool apply_individual_event(
    ConsequenceState &state, const ConsequenceEvent &event,
    ReputationDirectIndex &index_map) noexcept {
  for (std::size_t i = 0; i < event.witness_count; ++i) {
    const auto &witness = event.witnesses[i];
    const auto key_hash = reputation_key_hash(event.actor_id, witness);
    std::size_t index = 0U;
    const auto found = index_map.find(
        key_hash,
        [&](std::size_t candidate) noexcept {
          return candidate < state.reputation_count &&
                 state.reputations[candidate].subject_id == event.actor_id &&
                 same_observer(state.reputations[candidate], witness);
        },
        index);
    if (!found) {
      if (state.reputation_count >= state.reputations.size())
        return false;
      index = state.reputation_count;
      ++state.reputation_count;
      state.reputations[index].subject_id = event.actor_id;
      state.reputations[index].observer_kind = witness.kind;
      state.reputations[index].observer_id = witness.observer_id;
      state.reputations[index].observer_faction_id =
          witness.observer_faction_id;
      state.reputations[index].first_event_id = event.event_id;
      if (!index_map.insert(key_hash, index))
        return false;
    }
    auto &reputation = state.reputations[index];
    apply_accountability(reputation.accountability, event.accountability,
                         witness_weight(event, witness));
    apply_standing_from_accountability(reputation.standing,
                                       event.accountability,
                                       witness_weight(event, witness));
    ++reputation.evidence_count;
    reputation.last_event_id = event.event_id;
  }
  return true;
}

void apply_grievance(GrievanceVector &destination,
                     const GrievanceVector &source,
                     std::uint64_t weight) noexcept {
  add_facet(destination.culture, weighted(source.culture, weight));
  add_facet(destination.belief, weighted(source.belief, weight));
  add_facet(destination.politics, weighted(source.politics, weight));
  add_facet(destination.ancestry, weighted(source.ancestry, weight));
  add_facet(destination.species, weighted(source.species, weight));
  add_facet(destination.territory, weighted(source.territory, weight));
  add_facet(destination.resource, weighted(source.resource, weight));
}

[[nodiscard]] std::int32_t claim_magnitude(const ConsequenceEvent &event,
                                           std::uint64_t weight) noexcept {
  const auto magnitude =
      static_cast<std::int32_t>(event.faction_claim.magnitude);
  const auto absolute = magnitude < 0 ? -magnitude : magnitude;
  return weighted(static_cast<std::int16_t>(absolute), weight);
}

void apply_conflict_standing(StandingVector &standing,
                             FactionConflictAction action,
                             std::int32_t magnitude) noexcept {
  switch (action) {
  case FactionConflictAction::Coalition:
    add_facet(standing.trust, magnitude);
    add_facet(standing.respect, magnitude);
    add_facet(standing.reciprocity, magnitude);
    break;
  case FactionConflictAction::Diplomacy:
  case FactionConflictAction::PeaceTreaty:
    add_facet(standing.trust, magnitude);
    add_facet(standing.respect, magnitude);
    add_facet(standing.fear, -magnitude);
    add_facet(standing.legitimacy, magnitude);
    break;
  case FactionConflictAction::Ceasefire:
    add_facet(standing.fear, -magnitude);
    add_facet(standing.reciprocity, magnitude);
    break;
  case FactionConflictAction::Propaganda:
    add_facet(standing.trust, -magnitude);
    add_facet(standing.respect, -magnitude);
    add_facet(standing.grievance, magnitude);
    break;
  case FactionConflictAction::Discrimination:
  case FactionConflictAction::Persecution:
    add_facet(standing.trust, -magnitude);
    add_facet(standing.respect, -magnitude);
    add_facet(standing.fear, magnitude);
    add_facet(standing.grievance, magnitude);
    add_facet(standing.legitimacy, -magnitude);
    break;
  case FactionConflictAction::Skirmish:
  case FactionConflictAction::WarDeclaration:
    add_facet(standing.trust, -magnitude);
    add_facet(standing.fear, magnitude);
    add_facet(standing.grievance, magnitude);
    add_facet(standing.legitimacy, -magnitude);
    break;
  case FactionConflictAction::Schism:
  case FactionConflictAction::CulturalContest:
  case FactionConflictAction::BeliefContest:
  case FactionConflictAction::PoliticalContest:
  case FactionConflictAction::AncestryContest:
  case FactionConflictAction::SpeciesContest:
  case FactionConflictAction::TerritoryContest:
  case FactionConflictAction::ResourceContest:
    add_facet(standing.respect, -magnitude);
    add_facet(standing.grievance, magnitude);
    break;
  case FactionConflictAction::None:
    break;
  }
}

[[nodiscard]] ConflictDisposition disposition_for(
    FactionConflictAction action) noexcept {
  switch (action) {
  case FactionConflictAction::Propaganda:
    return ConflictDisposition::Propaganda;
  case FactionConflictAction::Discrimination:
    return ConflictDisposition::Discrimination;
  case FactionConflictAction::Persecution:
    return ConflictDisposition::Persecution;
  case FactionConflictAction::Skirmish:
    return ConflictDisposition::Skirmish;
  case FactionConflictAction::WarDeclaration:
    return ConflictDisposition::War;
  case FactionConflictAction::Ceasefire:
    return ConflictDisposition::Ceasefire;
  case FactionConflictAction::PeaceTreaty:
    return ConflictDisposition::Peace;
  case FactionConflictAction::Coalition:
  case FactionConflictAction::Schism:
  case FactionConflictAction::Diplomacy:
  case FactionConflictAction::CulturalContest:
  case FactionConflictAction::BeliefContest:
  case FactionConflictAction::PoliticalContest:
  case FactionConflictAction::AncestryContest:
  case FactionConflictAction::SpeciesContest:
  case FactionConflictAction::TerritoryContest:
  case FactionConflictAction::ResourceContest:
    return ConflictDisposition::Tense;
  case FactionConflictAction::None:
    return ConflictDisposition::Dormant;
  }
  return ConflictDisposition::Dormant;
}

[[nodiscard]] bool apply_faction_claim(
    ConsequenceState &state, const ConsequenceEvent &event,
    RelationDirectIndex &relation_index,
    CoalitionDirectIndex &coalition_index) noexcept {
  const auto &claim = event.faction_claim;
  const auto relation_hash = relation_key_hash(claim.source_faction_id,
                                               claim.target_faction_id);
  std::size_t index = 0U;
  const auto relation_found = relation_index.find(
      relation_hash,
      [&](std::size_t candidate) noexcept {
        return candidate < state.faction_relation_count &&
               state.faction_relations[candidate].source_faction_id ==
                   claim.source_faction_id &&
               state.faction_relations[candidate].target_faction_id ==
                   claim.target_faction_id;
      },
      index);
  if (!relation_found) {
    if (state.faction_relation_count >= state.faction_relations.size())
      return false;
    index = state.faction_relation_count;
    ++state.faction_relation_count;
    state.faction_relations[index].source_faction_id = claim.source_faction_id;
    state.faction_relations[index].target_faction_id = claim.target_faction_id;
    if (!relation_index.insert(relation_hash, index))
      return false;
  }
  auto &relation = state.faction_relations[index];
  const auto weight = average_claim_weight(event);
  apply_grievance(relation.grievances, event.grievance, weight);
  relation.active_axis_mask = 0U;
  if (relation.grievances.culture != 0) relation.active_axis_mask |= axis_bit(GrievanceAxis::Culture);
  if (relation.grievances.belief != 0) relation.active_axis_mask |= axis_bit(GrievanceAxis::Belief);
  if (relation.grievances.politics != 0) relation.active_axis_mask |= axis_bit(GrievanceAxis::Politics);
  if (relation.grievances.ancestry != 0) relation.active_axis_mask |= axis_bit(GrievanceAxis::Ancestry);
  if (relation.grievances.species != 0) relation.active_axis_mask |= axis_bit(GrievanceAxis::Species);
  if (relation.grievances.territory != 0) relation.active_axis_mask |= axis_bit(GrievanceAxis::Territory);
  if (relation.grievances.resource != 0) relation.active_axis_mask |= axis_bit(GrievanceAxis::Resource);
  apply_conflict_standing(relation.standing, claim.action,
                          claim_magnitude(event, weight));
  relation.disposition = disposition_for(claim.action);
  ++relation.explicit_evidence_count;
  relation.last_event_id = event.event_id;

  if (claim.action != FactionConflictAction::Coalition &&
      claim.action != FactionConflictAction::Schism)
    return true;
  const auto first_faction =
      std::min(claim.source_faction_id, claim.target_faction_id);
  const auto second_faction =
      std::max(claim.source_faction_id, claim.target_faction_id);
  const auto coalition_hash =
      coalition_key_hash(first_faction, second_faction);
  std::size_t coalition = 0U;
  const auto coalition_found = coalition_index.find(
      coalition_hash,
      [&](std::size_t candidate) noexcept {
        return candidate < state.coalition_count &&
               state.coalitions[candidate].first_faction_id == first_faction &&
               state.coalitions[candidate].second_faction_id == second_faction;
      },
      coalition);
  if (!coalition_found) {
    if (state.coalition_count >= state.coalitions.size())
      return false;
    coalition = state.coalition_count;
    ++state.coalition_count;
    auto &link = state.coalitions[coalition];
    link.first_faction_id = first_faction;
    link.second_faction_id = second_faction;
    if (!coalition_index.insert(coalition_hash, coalition))
      return false;
  }
  state.coalitions[coalition].status =
      claim.action == FactionConflictAction::Coalition
          ? CoalitionStatus::Formed
          : CoalitionStatus::Schism;
  state.coalitions[coalition].last_event_id = event.event_id;
  return true;
}

[[nodiscard]] bool upsert_epistemic_view(
    ConsequenceState &state, EventId truth_event_id, const Witness &witness,
    std::uint32_t known_fields_mask, std::uint32_t concealed_fields_mask,
    std::uint16_t confidence_bps, EpistemicSourceKind source_kind,
    EventId source_event_id, std::uint64_t source_chain_head,
    EpistemicStatus status, EpistemicDirectIndex &index_map) noexcept {
  const auto key_hash = epistemic_key_hash(truth_event_id, witness);
  std::size_t index = 0U;
  const auto found = index_map.find(
      key_hash,
      [&](std::size_t candidate) noexcept {
        return candidate < state.epistemic_view_count &&
               state.epistemic_views[candidate].truth_event_id ==
                   truth_event_id &&
               state.epistemic_views[candidate].observer_kind == witness.kind &&
               state.epistemic_views[candidate].observer_id ==
                   witness.observer_id &&
               state.epistemic_views[candidate].observer_faction_id ==
                   witness.observer_faction_id;
      },
      index);
  if (!found) {
    if (state.epistemic_view_count >= state.epistemic_views.size())
      return false;
    index = state.epistemic_view_count;
    ++state.epistemic_view_count;
    auto &view = state.epistemic_views[index];
    view.truth_event_id = truth_event_id;
    view.observer_kind = witness.kind;
    view.observer_id = witness.observer_id;
    view.observer_faction_id = witness.observer_faction_id;
    view.revision_count = 0U;
    if (!index_map.insert(key_hash, index))
      return false;
  }
  auto &view = state.epistemic_views[index];
  view.known_fields_mask |= known_fields_mask;
  view.concealed_fields_mask =
      (view.concealed_fields_mask | concealed_fields_mask) &
      ~view.known_fields_mask;
  view.belief_confidence_bps = std::max(view.belief_confidence_bps,
                                       confidence_bps);
  view.source_kind = source_kind;
  view.source_event_id = source_event_id;
  view.source_chain_head = source_chain_head;
  if (status == EpistemicStatus::Revealed ||
      status == EpistemicStatus::Refuted ||
      (view.status != EpistemicStatus::Revealed &&
       view.status != EpistemicStatus::Refuted))
    view.status = status;
  ++view.revision_count;
  return true;
}

[[nodiscard]] bool apply_epistemic_event(
    ConsequenceState &state, const ConsequenceEvent &event,
    EpistemicDirectIndex &index_map) noexcept {
  const auto concealed = kAllKnowledgeFields & ~event.disclosed_field_mask;
  for (std::size_t i = 0; i < event.witness_count; ++i) {
    const auto &witness = event.witnesses[i];
    if (!upsert_epistemic_view(
            state, event.event_id, witness, event.disclosed_field_mask, concealed,
            witness.confidence_bps, EpistemicSourceKind::DirectWitness,
            event.event_id, event.source_head, EpistemicStatus::Believed,
            index_map))
      return false;
  }
  if (!event.deception.present)
    return true;

  const auto &deception = event.deception;
  const auto is_revelation = event.action == EventAction::Revelation ||
                             deception.mode == DeceptionMode::DelayedRevelation;
  const auto source_kind = is_revelation
                               ? EpistemicSourceKind::LaterRevelation
                               : EpistemicSourceKind::Claim;
  const auto status = is_revelation ? EpistemicStatus::Revealed
                                    : EpistemicStatus::Contested;
  for (std::size_t i = 0; i < event.witness_count; ++i) {
    if (!upsert_epistemic_view(
            state, deception.truth_event_id, event.witnesses[i],
            deception.disclosed_field_mask, deception.concealed_field_mask,
            event.witnesses[i].confidence_bps, source_kind, event.event_id,
            deception.source_chain_head, status, index_map))
      return false;
  }
  return true;
}

void clear_derived(ConsequenceState &state) noexcept {
  for (std::size_t i = 0U;
       i < state.reputation_count && i < state.reputations.size(); ++i)
    state.reputations[i] = {};
  for (std::size_t i = 0U;
       i < state.faction_relation_count && i < state.faction_relations.size();
       ++i)
    state.faction_relations[i] = {};
  for (std::size_t i = 0U;
       i < state.coalition_count && i < state.coalitions.size(); ++i)
    state.coalitions[i] = {};
  for (std::size_t i = 0U;
       i < state.epistemic_view_count && i < state.epistemic_views.size();
       ++i)
    state.epistemic_views[i] = {};
  for (std::size_t i = 0U;
       i < state.social_record_count && i < state.social_records.size(); ++i)
    state.social_records[i] = {};
  for (std::size_t i = 0U;
       i < state.confrontation_count && i < state.confrontations.size(); ++i)
    state.confrontations[i] = {};
  state.reputation_count = 0U;
  state.faction_relation_count = 0U;
  state.coalition_count = 0U;
  state.epistemic_view_count = 0U;
  state.social_record_count = 0U;
  state.confrontation_count = 0U;
}

void set_heads_and_digest(ConsequenceState &state,
                          std::uint32_t active_event_count,
                          std::uint32_t direct_index_probe_count,
                          std::uint32_t validation_index_probe_count,
                          std::uint32_t validation_item_count,
                          std::uint32_t dependency_edge_count,
                          std::uint64_t radix_sort_work_units) noexcept;

[[nodiscard]] bool social_action(EventAction action) noexcept;
[[nodiscard]] bool confrontation_action(EventAction action) noexcept;
[[nodiscard]] std::uint32_t conservative_validation_work(
    const ConsequenceState &state) noexcept;

[[nodiscard]] bool rebuild_derived(
    ConsequenceState &state,
    ValidationIndexes *validation_indexes = nullptr) noexcept {
  clear_derived(state);
  EventDirectIndex local_event_index;
  auto &event_index = validation_indexes != nullptr
                          ? validation_indexes->events
                          : local_event_index;
  const auto event_probe_baseline = event_index.probe_count();
  EventDirectIndex tombstone_index;
  ReputationDirectIndex reputation_index;
  RelationDirectIndex relation_index;
  CoalitionDirectIndex coalition_index;
  EpistemicDirectIndex epistemic_index;
  SocialDirectIndex social_index;
  if (validation_indexes == nullptr)
    for (std::size_t i = 0U; i < state.event_count; ++i)
      if (!event_index.insert(state.ledger[i].event_id, i))
        return false;
  for (std::size_t i = 0U; i < state.event_count; ++i) {
    const auto &event = state.ledger[i];
    if (event.action == EventAction::Cancellation &&
        event.effective_tick <= state.current_tick &&
        !tombstone_index.insert(event.cancelled_event_id, i))
      return false;
  }
  std::array<bool, kMaxConsequenceEvents> suppressed{};
  std::uint32_t active_event_count = 0U;
  std::uint32_t dependency_edge_count = 0U;
  for (std::size_t i = 0; i < state.event_count; ++i) {
    const auto &event = state.ledger[i];
    if (event.action == EventAction::Cancellation)
      continue;
    std::size_t unused_tombstone_index = 0U;
    suppressed[i] = tombstone_index.find(event.event_id,
                                         unused_tombstone_index);
    if (event.parent_event_id != 0U) {
      ++dependency_edge_count;
      std::size_t parent_index = 0U;
      if (!event_index.find(event.parent_event_id, parent_index) ||
          parent_index >= i)
        return false;
      suppressed[i] = suppressed[i] || suppressed[parent_index];
    }
    if (suppressed[i] || event.effective_tick > state.current_tick)
      continue;
    ++active_event_count;
    if (!apply_individual_event(state, event, reputation_index) ||
        (event.faction_claim.present &&
         !apply_faction_claim(state, event, relation_index,
                              coalition_index)) ||
        !apply_epistemic_event(state, event, epistemic_index))
      return false;
    if (social_action(event.action)) {
      if (state.social_record_count >= state.social_records.size())
        return false;
      std::size_t duplicate_index = 0U;
      const auto record_hash =
          combine_direct_key(UINT64_C(0x534f4349414c5245),
                             event.social_record.record_id);
      if (social_index.find(
              record_hash,
              [&](std::size_t candidate) noexcept {
                return candidate < state.social_record_count &&
                       state.social_records[candidate].record_id ==
                           event.social_record.record_id;
              },
              duplicate_index))
        return false;
      auto record = event.social_record;
      record.source_event_id = event.event_id;
      const auto record_index = state.social_record_count++;
      state.social_records[record_index] = record;
      if (!social_index.insert(record_hash, record_index))
        return false;
    }
    if (confrontation_action(event.action)) {
      if (state.confrontation_count >= state.confrontations.size())
        return false;
      state.confrontations[state.confrontation_count++] = {
          .event_id = event.event_id,
          .harmed_party_id = event.harmed_party_id,
          .victim_link_event_id = event.victim_link_event_id,
          .outcome = event.confrontation_outcome,
          .evidence_event_id = event.evidence_event_id,
      };
    }
  }
  if (state.reputation_count > state.reputations.size() ||
      state.faction_relation_count > state.faction_relations.size() ||
      state.coalition_count > state.coalitions.size() ||
      state.epistemic_view_count > state.epistemic_views.size() ||
      state.social_record_count > state.social_records.size() ||
      state.confrontation_count > state.confrontations.size())
    return false;
  std::uint64_t radix_work_units = 0U;
  radix_work_units += radix_sort_active(
      state.reputations, state.reputation_count, 4U,
      [](const IndividualReputation &value, std::size_t component) noexcept {
        switch (component) {
        case 0U: return value.subject_id;
        case 1U: return static_cast<std::uint64_t>(value.observer_kind);
        case 2U: return value.observer_id;
        default: return value.observer_faction_id;
        }
      });
  radix_work_units += radix_sort_active(
      state.faction_relations, state.faction_relation_count, 2U,
      [](const FactionRelation &value, std::size_t component) noexcept {
        return component == 0U ? value.source_faction_id
                               : value.target_faction_id;
      });
  radix_work_units += radix_sort_active(
      state.coalitions, state.coalition_count, 2U,
      [](const CoalitionLink &value, std::size_t component) noexcept {
        return component == 0U ? value.first_faction_id
                               : value.second_faction_id;
      });
  radix_work_units += radix_sort_active(
      state.epistemic_views, state.epistemic_view_count, 4U,
      [](const EpistemicView &value, std::size_t component) noexcept {
        switch (component) {
        case 0U: return value.truth_event_id;
        case 1U: return static_cast<std::uint64_t>(value.observer_kind);
        case 2U: return value.observer_id;
        default: return value.observer_faction_id;
        }
      });
  radix_work_units += radix_sort_active(
      state.social_records, state.social_record_count, 1U,
      [](const SocialRecord &value, std::size_t) noexcept {
        return value.record_id;
      });
  radix_work_units += radix_sort_active(
      state.confrontations, state.confrontation_count, 1U,
      [](const ConfrontationRecord &value, std::size_t) noexcept {
        return value.event_id;
      });
  const auto direct_index_probe_count =
      (event_index.probe_count() - event_probe_baseline) +
      tombstone_index.probe_count() +
      reputation_index.probe_count() + relation_index.probe_count() +
      coalition_index.probe_count() + epistemic_index.probe_count() +
      social_index.probe_count();
  set_heads_and_digest(state, active_event_count, direct_index_probe_count,
                       0U, 0U,
                       dependency_edge_count, radix_work_units);
  return true;
}

void write_canonical_inputs(Writer &writer,
                            const ConsequenceState &state) noexcept {
  writer.u64(state.genesis_head);
  writer.u64(state.content_head);
  writer.u64(state.current_tick);
  writer.u64(state.event_count);
  for (std::size_t i = 0; i < state.event_count; ++i)
    writer.u64(state.ledger[i].event_digest);
}

void set_heads_and_digest(ConsequenceState &state,
                          std::uint32_t active_events,
                          std::uint32_t direct_index_probe_count,
                          std::uint32_t validation_index_probe_count,
                          std::uint32_t validation_item_count,
                          std::uint32_t dependency_edge_count,
                          std::uint64_t radix_sort_work_units) noexcept {
  Writer canonical;
  canonical.u64(kStateDomain);
  write_canonical_inputs(canonical, state);
  state.canonical_head = canonical.finish();

  state.work_receipt.input_head = state.genesis_head ^ state.content_head;
  state.work_receipt.output_head = state.canonical_head;
  state.work_receipt.reserved_work_schema_version = 1U;
  state.work_receipt.operation_kind =
      ConsequenceWorkReceipt::OperationKind::Initialize;
  state.work_receipt.predecessor_canonical_head = 0U;
  state.work_receipt.predecessor_tick = 0U;
  state.work_receipt.predecessor_event_count = 0U;
  state.work_receipt.operation_event_id = 0U;
  state.work_receipt.processed_event_count =
      static_cast<std::uint32_t>(state.event_count);
  state.work_receipt.active_event_count = active_events;
  state.work_receipt.touched_reputation_count =
      static_cast<std::uint32_t>(state.reputation_count);
  state.work_receipt.touched_relation_count =
      static_cast<std::uint32_t>(state.faction_relation_count);
  state.work_receipt.touched_epistemic_view_count =
      static_cast<std::uint32_t>(state.epistemic_view_count);
  state.work_receipt.touched_social_record_count =
      static_cast<std::uint32_t>(state.social_record_count);
  state.work_receipt.touched_confrontation_count =
      static_cast<std::uint32_t>(state.confrontation_count);
  state.work_receipt.direct_index_probe_count = direct_index_probe_count;
  state.work_receipt.validation_index_probe_count =
      validation_index_probe_count;
  state.work_receipt.validation_item_count = validation_item_count;
  state.work_receipt.dependency_edge_count = dependency_edge_count;
  state.work_receipt.emitted_effect_count =
      state.work_receipt.touched_reputation_count +
      state.work_receipt.touched_relation_count +
      static_cast<std::uint32_t>(state.coalition_count) +
      state.work_receipt.touched_epistemic_view_count +
      state.work_receipt.touched_social_record_count +
      state.work_receipt.touched_confrontation_count;
  state.work_receipt.radix_sort_work_units = radix_sort_work_units;
  state.work_receipt.linear_work_units =
      static_cast<std::uint64_t>(state.work_receipt.processed_event_count) +
      state.work_receipt.active_event_count + direct_index_probe_count +
      validation_index_probe_count + validation_item_count +
      dependency_edge_count + state.work_receipt.emitted_effect_count +
      radix_sort_work_units;
  state.work_receipt.preflight_work_units = 0U;
  state.work_receipt.candidate_work_units =
      state.work_receipt.linear_work_units;
  state.work_receipt.linear_work_bound =
      static_cast<std::uint64_t>(state.work_receipt.processed_event_count) *
          (40U * kMaximumDirectIndexProbe + 2U) +
      static_cast<std::uint64_t>(validation_item_count) *
          (kMaximumDirectIndexProbe + 1U) +
      static_cast<std::uint64_t>(state.work_receipt.emitted_effect_count) *
          kMaximumDirectIndexProbe +
      dependency_edge_count + radix_sort_work_units + 1U;
  state.work_receipt.linear_bound_satisfied =
      state.work_receipt.linear_work_units <=
      state.work_receipt.linear_work_bound;
  Writer work;
  work.u64(state.work_receipt.input_head);
  work.u64(state.work_receipt.output_head);
  work.u32(state.work_receipt.reserved_work_schema_version);
  work.u8(static_cast<std::uint8_t>(state.work_receipt.operation_kind));
  work.u64(state.work_receipt.predecessor_canonical_head);
  work.u64(state.work_receipt.predecessor_tick);
  work.u32(state.work_receipt.predecessor_event_count);
  work.u64(state.work_receipt.operation_event_id);
  work.u32(state.work_receipt.processed_event_count);
  work.u32(state.work_receipt.active_event_count);
  work.u32(state.work_receipt.touched_reputation_count);
  work.u32(state.work_receipt.touched_relation_count);
  work.u32(state.work_receipt.touched_epistemic_view_count);
  work.u32(state.work_receipt.touched_social_record_count);
  work.u32(state.work_receipt.touched_confrontation_count);
  work.u32(state.work_receipt.direct_index_probe_count);
  work.u32(state.work_receipt.validation_index_probe_count);
  work.u32(state.work_receipt.validation_item_count);
  work.u32(state.work_receipt.dependency_edge_count);
  work.u32(state.work_receipt.emitted_effect_count);
  work.u64(state.work_receipt.radix_sort_work_units);
  work.u64(state.work_receipt.preflight_work_units);
  work.u64(state.work_receipt.candidate_work_units);
  work.u64(state.work_receipt.linear_work_units);
  work.u64(state.work_receipt.linear_work_bound);
  work.boolean(state.work_receipt.linear_bound_satisfied);
  state.work_receipt.work_digest = work.finish();

  Writer digest;
  digest.u64(kStateDomain);
  digest.u32(state.version);
  digest.u64(state.genesis_head);
  digest.u64(state.content_head);
  digest.u64(state.current_tick);
  write_catalog(digest, state.catalog);
  digest.u64(state.event_count);
  for (std::size_t i = 0; i < state.event_count; ++i) {
    write_event_fields(digest, state.ledger[i], true);
    digest.u64(state.ledger[i].event_digest);
  }
  digest.u64(state.reputation_count);
  for (std::size_t i = 0; i < state.reputation_count; ++i)
    write_reputation(digest, state.reputations[i]);
  digest.u64(state.faction_relation_count);
  for (std::size_t i = 0; i < state.faction_relation_count; ++i)
    write_relation(digest, state.faction_relations[i]);
  digest.u64(state.coalition_count);
  for (std::size_t i = 0; i < state.coalition_count; ++i)
    write_coalition(digest, state.coalitions[i]);
  digest.u64(state.epistemic_view_count);
  for (std::size_t i = 0; i < state.epistemic_view_count; ++i)
    write_epistemic_view(digest, state.epistemic_views[i]);
  digest.u64(state.social_record_count);
  for (std::size_t i = 0; i < state.social_record_count; ++i)
    write_social_record(digest, state.social_records[i]);
  digest.u64(state.confrontation_count);
  for (std::size_t i = 0; i < state.confrontation_count; ++i)
    write_confrontation(digest, state.confrontations[i]);
  // Operational work evidence is authenticated by work_digest but is not part
  // of canonical universe identity: equivalent replay order must keep the same
  // state digest even when a mutator's preflight cost differs.
  digest.u64(state.canonical_head);
  state.state_digest = digest.finish();
}

void refresh_work_digest(ConsequenceWorkReceipt &receipt) noexcept {
  Writer work;
  work.u64(receipt.input_head);
  work.u64(receipt.output_head);
  work.u32(receipt.reserved_work_schema_version);
  work.u8(static_cast<std::uint8_t>(receipt.operation_kind));
  work.u64(receipt.predecessor_canonical_head);
  work.u64(receipt.predecessor_tick);
  work.u32(receipt.predecessor_event_count);
  work.u64(receipt.operation_event_id);
  work.u32(receipt.processed_event_count);
  work.u32(receipt.active_event_count);
  work.u32(receipt.touched_reputation_count);
  work.u32(receipt.touched_relation_count);
  work.u32(receipt.touched_epistemic_view_count);
  work.u32(receipt.touched_social_record_count);
  work.u32(receipt.touched_confrontation_count);
  work.u32(receipt.direct_index_probe_count);
  work.u32(receipt.validation_index_probe_count);
  work.u32(receipt.validation_item_count);
  work.u32(receipt.dependency_edge_count);
  work.u32(receipt.emitted_effect_count);
  work.u64(receipt.radix_sort_work_units);
  work.u64(receipt.preflight_work_units);
  work.u64(receipt.candidate_work_units);
  work.u64(receipt.linear_work_units);
  work.u64(receipt.linear_work_bound);
  work.boolean(receipt.linear_bound_satisfied);
  receipt.work_digest = work.finish();
}

[[nodiscard]] std::uint64_t full_preflight_reserve(
    const ConsequenceState &state) noexcept {
  const auto validation =
      static_cast<std::uint64_t>(conservative_validation_work(state));
  const auto indexed_pass =
      (validation + state.event_count + 1U) *
      (kMaximumDirectIndexProbe + 1U);
  const auto rebuild_pass = state.work_receipt.radix_sort_work_units +
                            state.work_receipt.direct_index_probe_count +
                            state.work_receipt.emitted_effect_count +
                            state.work_receipt.dependency_edge_count +
                            state.event_count + 1U;
  // First term covers current-state validation/canonicalization. The second
  // covers the separately built current indexes and bounded input validation.
  return indexed_pass + rebuild_pass + indexed_pass;
}

void charge_preflight(
    ConsequenceState &state, const ConsequenceState &predecessor,
    ConsequenceWorkReceipt::OperationKind operation_kind,
    EventId operation_event_id, std::uint64_t work_units) noexcept {
  auto &receipt = state.work_receipt;
  const auto candidate_bound =
      receipt.linear_work_bound - receipt.preflight_work_units;
  receipt.preflight_work_units = work_units;
  receipt.operation_kind = operation_kind;
  receipt.predecessor_canonical_head = predecessor.canonical_head;
  receipt.predecessor_tick = predecessor.current_tick;
  receipt.predecessor_event_count =
      static_cast<std::uint32_t>(predecessor.event_count);
  receipt.operation_event_id = operation_event_id;
  receipt.linear_work_units = receipt.candidate_work_units + work_units;
  receipt.linear_work_bound = candidate_bound + work_units;
  receipt.linear_bound_satisfied =
      receipt.linear_work_units <= receipt.linear_work_bound;
  refresh_work_digest(receipt);
}

[[nodiscard]] ConsequenceStatus validate_witness(
    const ConsequenceState &state, const ConsequenceEvent &event,
    const Witness &witness) noexcept {
  if (!valid_observer_kind(witness.kind) || witness.observer_id == 0U ||
      witness.observer_faction_id == 0U || witness.confidence_bps == 0U ||
      witness.confidence_bps > 10000U ||
      witness.perspective_uncertainty_bps > 10000U ||
      witness.observation_nonce == 0U)
    return ConsequenceStatus::InvalidEvent;
  if (find_faction(state.catalog, witness.observer_faction_id) == nullptr)
    return ConsequenceStatus::InvalidEvent;
  if ((witness.visible_field_mask & ~kAllKnowledgeFields) != 0U ||
      witness.visible_field_mask == 0U || witness.observation_budget == 0U ||
      witness.observation_budget > 7U ||
      static_cast<std::uint16_t>(std::popcount(witness.visible_field_mask)) >
          witness.observation_budget)
    return ConsequenceStatus::InvalidEvent;
  if (witness.kind == ObserverKind::Individual) {
    const auto *actor = find_actor(state.catalog, witness.observer_id);
    if (actor == nullptr || actor->faction_id != witness.observer_faction_id)
      return ConsequenceStatus::InvalidEvent;
  } else if (witness.observer_id != witness.observer_faction_id) {
    // Faction observer identities are explicit and use their faction id as
    // their observer id; no individual member stands in for a whole faction.
    return ConsequenceStatus::InvalidEvent;
  }
  return validator_witness_admitted_v1(event, witness)
             ? ConsequenceStatus::Initialized
             : ConsequenceStatus::MissingValidatorReceipt;
}

[[nodiscard]] ConsequenceStatus validate_evidence_records(
    const ConsequenceState &state, ValidationIndexes &indexes,
    const ConsequenceEvent &event) noexcept {
  if (event.evidence_count > event.evidence.size())
    return ConsequenceStatus::InvalidEvidence;
  for (std::size_t i = 0; i < event.evidence_count; ++i) {
    const auto &record = event.evidence[i];
    if (record.evidence_id == 0U || !valid_evidence_disposition(record.disposition) ||
        !valid_source_kind(record.source_kind) ||
        (record.value_fields_mask & ~kAllKnowledgeFields) != 0U ||
        record.value_fields_mask == 0U || record.value_count == 0U ||
        record.value_count > record.value_words.size() ||
        record.confidence_bps == 0U || record.confidence_bps > 10000U ||
        record.causal_chain_head == 0U ||
        record.available_tick < event.effective_tick)
      return ConsequenceStatus::InvalidEvidence;
    for (std::size_t j = record.value_count;
         j < record.value_words.size(); ++j)
      if (record.value_words[j] != 0U)
        return ConsequenceStatus::InvalidEvidence;
    const bool truth_is_current = record.truth_event_id == event.event_id;
    const auto *truth = truth_is_current
                            ? nullptr
                            : indexed_event(state, indexes, record.truth_event_id);
    if (record.truth_event_id == 0U || (!truth_is_current && truth == nullptr) ||
        (truth != nullptr && !event_key_less(*truth, event)))
      return ConsequenceStatus::MissingEvidence;
    if (record.source_actor_id != 0U &&
        !known_agent(state.catalog, record.source_actor_id))
      return ConsequenceStatus::InvalidEvidence;
    if (record.source_actor_id == 0U &&
        record.disposition != EvidenceDisposition::Artifact)
      return ConsequenceStatus::InvalidEvidence;
    if (record.parent_evidence_id != 0U) {
      const ConsequenceEvent *parent_owner = nullptr;
      const auto *parent = indexed_evidence(
          state, indexes, record.parent_evidence_id, &parent_owner);
      if (parent == nullptr || parent_owner == nullptr ||
          !event_key_less(*parent_owner, event) ||
          parent->available_tick > record.available_tick)
        return ConsequenceStatus::MissingEvidence;
    }
    if (record.corroborates_event_id != 0U && record.refutes_event_id != 0U)
      return ConsequenceStatus::InvalidEvidence;
    if (record.disposition == EvidenceDisposition::Corroboration &&
        record.corroborates_event_id == 0U)
      return ConsequenceStatus::InvalidEvidence;
    if (record.disposition == EvidenceDisposition::Refutation &&
        record.refutes_event_id == 0U)
      return ConsequenceStatus::InvalidEvidence;
    if (record.corroborates_event_id != 0U) {
      const auto *corroborated =
          indexed_event(state, indexes, record.corroborates_event_id);
      if (corroborated == nullptr || !event_key_less(*corroborated, event) ||
          record.disposition != EvidenceDisposition::Corroboration)
        return ConsequenceStatus::InvalidEvidence;
    }
    if (record.refutes_event_id != 0U) {
      const auto *refuted =
          indexed_event(state, indexes, record.refutes_event_id);
      if (refuted == nullptr || !event_key_less(*refuted, event) ||
          record.disposition != EvidenceDisposition::Refutation)
        return ConsequenceStatus::InvalidEvidence;
    }
    if (record.disposition == EvidenceDisposition::CausalTrace &&
        record.parent_evidence_id == 0U)
      return ConsequenceStatus::InvalidEvidence;
    for (std::size_t j = 0; j < i; ++j)
      if (event.evidence[j].evidence_id == record.evidence_id)
        return ConsequenceStatus::InvalidEvidence;
    const ConsequenceEvent *existing_owner = nullptr;
    if (indexed_evidence(state, indexes, record.evidence_id,
                         &existing_owner) != nullptr &&
        existing_owner != &event)
      return ConsequenceStatus::InvalidEvidence;
  }
  for (std::size_t i = event.evidence_count; i < event.evidence.size(); ++i)
    if (!(event.evidence[i] == EvidenceRecord{}))
      return ConsequenceStatus::InvalidEvidence;
  return ConsequenceStatus::Initialized;
}

[[nodiscard]] bool social_action(EventAction action) noexcept {
  return action == EventAction::InstitutionalPolicy ||
         action == EventAction::Displacement || action == EventAction::Sanction ||
         action == EventAction::WarAim || action == EventAction::Reconciliation ||
         action == EventAction::PostConflictMemory;
}

[[nodiscard]] SocialRecordKind social_kind_for(EventAction action) noexcept {
  switch (action) {
  case EventAction::InstitutionalPolicy: return SocialRecordKind::Institution;
  case EventAction::Displacement: return SocialRecordKind::Displacement;
  case EventAction::Sanction: return SocialRecordKind::Sanction;
  case EventAction::WarAim: return SocialRecordKind::WarAim;
  case EventAction::Reconciliation: return SocialRecordKind::Reconciliation;
  case EventAction::PostConflictMemory: return SocialRecordKind::PostConflictMemory;
  default: return SocialRecordKind::Institution;
  }
}

[[nodiscard]] ConsequenceStatus validate_social_record(
    const ConsequenceState &state, ValidationIndexes &indexes,
    const ConsequenceEvent &event) noexcept {
  const auto &record = event.social_record;
  if (!social_action(event.action))
    return record == SocialRecord{} ? ConsequenceStatus::Initialized
                                    : ConsequenceStatus::InvalidEvent;
  if (!record.present || !valid_social_kind(record.kind) ||
      !valid_social_status(record.status) || record.record_id == 0U ||
      record.kind != social_kind_for(event.action) || event.faction_claim.present ||
      event.deception.present || !valid_facet(record.value) ||
      record.policy_head == 0U || record.primary_faction_id == 0U ||
      find_faction(state.catalog, record.primary_faction_id) == nullptr)
    return ConsequenceStatus::InvalidEvent;
  const auto *actor = find_actor(state.catalog, event.actor_id);
  const auto *faction = find_faction(state.catalog, record.primary_faction_id);
  const auto event_bit = static_cast<std::uint8_t>(event.action) < 32U
                             ? (UINT32_C(1) << static_cast<std::uint8_t>(event.action))
                             : 0U;
  if (actor == nullptr || faction == nullptr ||
      actor->faction_id != record.primary_faction_id ||
      actor->policy_capability_head != record.policy_head ||
      faction->policy_head != record.policy_head || event_bit == 0U ||
      (actor->authorized_action_mask & event_bit) == 0U ||
      (faction->authorized_action_mask & event_bit) == 0U)
    return ConsequenceStatus::InvalidAuthorization;
  switch (record.kind) {
  case SocialRecordKind::Institution:
    if (record.content_head == 0U)
      return ConsequenceStatus::InvalidEvent;
    break;
  case SocialRecordKind::Displacement:
    if (record.secondary_faction_id == 0U || record.subject_id == 0U ||
        record.amount == 0U || record.related_event_id == 0U)
      return ConsequenceStatus::InvalidEvent;
    break;
  case SocialRecordKind::Sanction:
  case SocialRecordKind::WarAim:
    if (record.secondary_faction_id == 0U || record.value == 0 ||
        record.related_event_id == 0U)
      return ConsequenceStatus::InvalidEvent;
    break;
  case SocialRecordKind::Reconciliation:
    if (record.secondary_faction_id == 0U || record.related_event_id == 0U ||
        record.status == SocialRecordStatus::Active)
      return ConsequenceStatus::InvalidEvent;
    break;
  case SocialRecordKind::PostConflictMemory:
    if (record.related_event_id == 0U || record.content_head == 0U ||
        record.status != SocialRecordStatus::Remembered)
      return ConsequenceStatus::InvalidEvent;
    break;
  }
  if (record.secondary_faction_id != 0U &&
      (record.secondary_faction_id == record.primary_faction_id ||
       find_faction(state.catalog, record.secondary_faction_id) == nullptr))
    return ConsequenceStatus::InvalidEvent;
  if (record.related_event_id != 0U) {
    const auto *related = indexed_event(state, indexes, record.related_event_id);
    if (related == nullptr || !event_key_less(*related, event))
      return ConsequenceStatus::MissingEvidence;
  }
  if (record.related_event_id != 0U && event.evidence_event_id == 0U)
    return ConsequenceStatus::MissingEvidence;
  return ConsequenceStatus::Initialized;
}

[[nodiscard]] bool confrontation_action(EventAction action) noexcept {
  return action == EventAction::Confrontation ||
         action == EventAction::Restitution || action == EventAction::Denial ||
         action == EventAction::Revenge;
}

[[nodiscard]] ConsequenceStatus validate_confrontation(
    const ConsequenceState &state, ValidationIndexes &indexes,
    const ConsequenceEvent &event) noexcept {
  if (!confrontation_action(event.action)) {
    if (event.harmed_party_id != 0U || event.victim_link_event_id != 0U ||
        event.confrontation_outcome != ConfrontationOutcome::None)
      return ConsequenceStatus::InvalidEvent;
    return ConsequenceStatus::Initialized;
  }
  if (event.harmed_party_id == 0U || event.victim_link_event_id == 0U ||
      event.target_actor_id != event.harmed_party_id ||
      !valid_confrontation_outcome(event.confrontation_outcome) ||
      event.confrontation_outcome == ConfrontationOutcome::None ||
      event.evidence_event_id == 0U ||
      (event.evidence_event_id != event.event_id &&
       !event_has_evidence(state, indexes, event.evidence_event_id)) ||
      (event.evidence_event_id == event.event_id &&
       !event_has_available_evidence(state, indexes, event.evidence_event_id,
                                     event.effective_tick, &event)) ||
      (event.evidence_event_id != event.event_id &&
       !event_has_available_evidence(state, indexes, event.evidence_event_id,
                                     event.effective_tick)))
    return ConsequenceStatus::MissingEvidence;
  const auto *victim_link =
      indexed_event(state, indexes, event.victim_link_event_id);
  if (victim_link == nullptr ||
      !event_key_less(*victim_link, event) ||
      event.parent_event_id != event.victim_link_event_id ||
      !known_agent(state.catalog, event.harmed_party_id) ||
      victim_link->target_actor_id != event.harmed_party_id)
    return ConsequenceStatus::InvalidProvenance;
  if (event.action == EventAction::Confrontation &&
      event.confrontation_outcome != ConfrontationOutcome::Pending)
    return ConsequenceStatus::InvalidEvent;
  if (event.action == EventAction::Restitution &&
      (event.confrontation_outcome != ConfrontationOutcome::Restituted ||
       event.accountability.repair <= 0))
    return ConsequenceStatus::InvalidEvent;
  if (event.action == EventAction::Denial &&
      event.confrontation_outcome != ConfrontationOutcome::Denied)
    return ConsequenceStatus::InvalidEvent;
  if (event.action == EventAction::Revenge &&
      event.confrontation_outcome != ConfrontationOutcome::Revenge)
    return ConsequenceStatus::InvalidEvent;
  return ConsequenceStatus::Initialized;
}

[[nodiscard]] ConsequenceStatus validate_deception(
    const ConsequenceState &state, ValidationIndexes &indexes,
    const ConsequenceEvent &event) noexcept {
  const auto &deception = event.deception;
  if (!deception.present) {
    if (deception.mode != DeceptionMode::None || deception.truth_event_id != 0U ||
        deception.evidence_event_id != 0U || deception.deceiver_id != 0U ||
        deception.framed_actor_id != 0U || deception.disclosed_field_mask != 0U ||
        deception.concealed_field_mask != 0U || deception.offer_cost != 0U ||
        deception.offer_benefit != 0U || deception.legal_intent_head != 0U ||
        deception.source_chain_head != 0U || deception.attempted_law_override)
      return ConsequenceStatus::InvalidEvent;
    return ConsequenceStatus::Initialized;
  }
  const bool is_revelation = event.action == EventAction::Revelation ||
                             deception.mode == DeceptionMode::DelayedRevelation;
  if (!valid_deception_mode(deception.mode) || deception.mode == DeceptionMode::None ||
      deception.deceiver_id != event.actor_id ||
      deception.source_chain_head == 0U ||
      (deception.disclosed_field_mask & ~kAllKnowledgeFields) != 0U ||
      (deception.concealed_field_mask & ~kAllKnowledgeFields) != 0U ||
      (deception.disclosed_field_mask & deception.concealed_field_mask) != 0U ||
      deception.disclosed_field_mask == 0U ||
      (!is_revelation && (deception.concealed_field_mask == 0U ||
                          deception.disclosed_field_mask == kAllKnowledgeFields)) ||
      deception.legal_intent_head == 0U || deception.attempted_law_override)
    return deception.attempted_law_override ? ConsequenceStatus::InvalidProvenance
                                            : ConsequenceStatus::InvalidEvent;
  bool uncertain_witness = false;
  for (std::size_t i = 0; i < event.witness_count; ++i)
    if (event.witnesses[i].confidence_bps < 10000U)
      uncertain_witness = true;
  if (!uncertain_witness)
    return ConsequenceStatus::InvalidEvent; // no perfect lies

  const auto *adversary = find_adversary(state.catalog, event.actor_id);
  if (adversary != nullptr) {
    if (deception.legal_intent_head != adversary->legal_intent_head)
      return ConsequenceStatus::InvalidProvenance;
  } else if (deception.legal_intent_head != event.source_head) {
    return ConsequenceStatus::InvalidProvenance;
  }

  const bool truth_is_current = deception.truth_event_id == event.event_id;
  const auto *truth = truth_is_current
                          ? nullptr
                          : indexed_event(state, indexes,
                                          deception.truth_event_id);
  if (deception.truth_event_id == 0U || (!truth_is_current && truth == nullptr) ||
      (truth != nullptr && !event_key_less(*truth, event)))
    return ConsequenceStatus::MissingEvidence;
  if (deception.mode == DeceptionMode::TemptationOffer) {
    if (event.action != EventAction::Temptation || !truth_is_current ||
        deception.offer_cost == 0U || deception.offer_benefit == 0U)
      return ConsequenceStatus::InvalidEvent;
  } else if (event.action == EventAction::Revelation) {
    const auto *evidence_owner =
        indexed_event(state, indexes, deception.evidence_event_id);
    if (deception.mode != DeceptionMode::DelayedRevelation || truth_is_current ||
        deception.evidence_event_id == 0U ||
        !event_has_available_evidence(state, indexes,
                                      deception.evidence_event_id,
                                      event.effective_tick) ||
        evidence_owner == nullptr ||
        !event_key_less(*evidence_owner, event) ||
        event.evidence_event_id != deception.evidence_event_id ||
        event.evidence_chain_head == 0U)
      return ConsequenceStatus::MissingEvidence;
  } else {
    const auto *evidence_owner =
        indexed_event(state, indexes, deception.evidence_event_id);
    if (event.action != EventAction::Deception ||
        deception.evidence_event_id == 0U ||
        (!truth_is_current &&
         (!event_has_available_evidence(state, indexes,
                                        deception.evidence_event_id,
                                        event.effective_tick) ||
          evidence_owner == nullptr ||
          !event_key_less(*evidence_owner, event))))
      return ConsequenceStatus::MissingEvidence;
  }
  switch (deception.mode) {
  case DeceptionMode::Omission:
  case DeceptionMode::AlteredTestimony:
  case DeceptionMode::FrameRival:
  case DeceptionMode::Propaganda:
  case DeceptionMode::ConcealDownstreamVictims:
    if (event.action != EventAction::Deception)
      return ConsequenceStatus::InvalidEvent;
    break;
  case DeceptionMode::TemptationOffer:
    if (event.action != EventAction::Temptation)
      return ConsequenceStatus::InvalidEvent;
    break;
  case DeceptionMode::DelayedRevelation:
    if (event.action != EventAction::Revelation)
      return ConsequenceStatus::InvalidEvent;
    break;
  case DeceptionMode::None:
    return ConsequenceStatus::InvalidEvent;
  }
  if (deception.mode == DeceptionMode::FrameRival) {
    if (deception.framed_actor_id == 0U ||
        !known_agent(state.catalog, deception.framed_actor_id) ||
        deception.framed_actor_id == event.actor_id)
      return ConsequenceStatus::InvalidEvent;
  } else if (deception.framed_actor_id != 0U) {
    return ConsequenceStatus::InvalidEvent;
  }
  if (deception.mode == DeceptionMode::ConcealDownstreamVictims &&
      (deception.concealed_field_mask &
       (kKnowledgeDownstreamEffects | kKnowledgeVictims)) == 0U)
    return ConsequenceStatus::InvalidEvent;
  return ConsequenceStatus::Initialized;
}

[[nodiscard]] ConsequenceStatus validate_event(
    const ConsequenceState &state, ValidationIndexes &indexes,
    const ConsequenceEvent &event,
    bool require_current_parent) noexcept {
  if (event.version != kKarmaFactionConsequenceVersion ||
      event.event_id == 0U || event.source_head == 0U ||
      event.source_head != state.content_head ||
      event.actor_id == 0U || !known_agent(state.catalog, event.actor_id))
    return ConsequenceStatus::InvalidEvent;
  if ((event.flags & ~kKnownEventFlags) != 0U ||
      (event.safety.safety_flags & ~kKnownSafetyFlags) != 0U ||
      (event.safety.accessibility_flags & ~kKnownAccessibilityFlags) != 0U)
    return ConsequenceStatus::UnknownFlags;
  if (!validator_event_admitted_v1(event))
    return ConsequenceStatus::MissingValidatorReceipt;
  if (event.tick > std::numeric_limits<std::uint64_t>::max() -
                       event.delay_ticks ||
      event.effective_tick != event.tick + event.delay_ticks ||
      event.uncertainty_bps > 10000U || !valid_event_action(event.action) ||
      !valid_intent(event.intent) || !valid_outcome(event.outcome) ||
      !valid_agency(event.agency) || !valid_accountability(event.accountability) ||
      !valid_grievance(event.grievance) || !valid_safety(event.safety) ||
      !valid_source_kind(event.evidence_kind) ||
      (event.disclosed_field_mask & ~kAllKnowledgeFields) != 0U ||
      event.disclosed_field_mask == 0U)
    return ConsequenceStatus::InvalidEvent;
  if ((event.delay_ticks != 0U) !=
      ((event.flags & kEventDelayedEffect) != 0U))
    return ConsequenceStatus::InvalidEvent;
  if (event.parent_head != 0U && require_current_parent &&
      event.parent_head != state.canonical_head)
    return ConsequenceStatus::StaleHead;
  if (event.parent_event_id != 0U &&
      indexed_event(state, indexes, event.parent_event_id) == nullptr)
    return ConsequenceStatus::InvalidProvenance;
  if (event.parent_event_id != 0U) {
    const auto *parent = indexed_event(state, indexes, event.parent_event_id);
    if (parent == nullptr || !event_key_less(*parent, event))
      return ConsequenceStatus::InvalidProvenance;
  }
  if (event.evidence_event_id != 0U) {
    if (event.evidence_chain_head == 0U ||
        (event.evidence_event_id == event.event_id
             ? !event_has_available_evidence(state, indexes,
                                             event.evidence_event_id,
                                             event.effective_tick, &event)
             : !event_has_available_evidence(state, indexes,
                                             event.evidence_event_id,
                                             event.effective_tick)))
      return ConsequenceStatus::MissingEvidence;
    if (event.evidence_event_id != event.event_id) {
      const auto *evidence_owner =
          indexed_event(state, indexes, event.evidence_event_id);
      if (evidence_owner == nullptr || !event_key_less(*evidence_owner, event))
        return ConsequenceStatus::MissingEvidence;
    }
  }
  if (event.witness_count == 0U || event.witness_count > event.witnesses.size())
    return ConsequenceStatus::InvalidEvent;
  for (std::size_t i = event.witness_count; i < event.witnesses.size(); ++i)
    if (!(event.witnesses[i] == Witness{}))
      return ConsequenceStatus::InvalidEvent;
  for (std::size_t i = 0; i < event.witness_count; ++i) {
    const auto status = validate_witness(state, event, event.witnesses[i]);
    if (status != ConsequenceStatus::Initialized)
      return status;
    for (std::size_t j = 0; j < i; ++j) {
      const auto &left = event.witnesses[j];
      const auto &right = event.witnesses[i];
      if (left.kind == right.kind && left.observer_id == right.observer_id &&
          left.observer_faction_id == right.observer_faction_id)
        return ConsequenceStatus::InvalidEvent;
    }
    if ((event.disclosed_field_mask & ~event.witnesses[i].visible_field_mask) != 0U)
      return ConsequenceStatus::InvalidEvent;
    if (event.deception.present &&
        ((event.deception.disclosed_field_mask &
          ~event.witnesses[i].visible_field_mask) != 0U))
      return ConsequenceStatus::InvalidEvent;
  }
  if (event.event_digest != compute_consequence_event_digest(event))
    return ConsequenceStatus::InvalidEvent;

  const auto evidence_status = validate_evidence_records(state, indexes, event);
  if (evidence_status != ConsequenceStatus::Initialized)
    return evidence_status;
  const auto social_status = validate_social_record(state, indexes, event);
  if (social_status != ConsequenceStatus::Initialized)
    return social_status;
  const auto confrontation_status =
      validate_confrontation(state, indexes, event);
  if (confrontation_status != ConsequenceStatus::Initialized)
    return confrontation_status;

  const auto deception_status = validate_deception(state, indexes, event);
  if (deception_status != ConsequenceStatus::Initialized)
    return deception_status;

  if (event.action == EventAction::Cancellation) {
    if (event.cancelled_event_id == 0U || event.faction_claim.present ||
        !all_zero(event.accountability) || !all_zero(event.grievance) ||
        indexed_event(state, indexes, event.cancelled_event_id) == nullptr ||
        indexed_event(state, indexes, event.cancelled_event_id)->action ==
            EventAction::Cancellation)
      return ConsequenceStatus::InvalidCancellation;
    return ConsequenceStatus::Initialized;
  }
  if (event.cancelled_event_id != 0U)
    return ConsequenceStatus::InvalidCancellation;
  if ((event.action == EventAction::Deception && !event.deception.present) ||
      (event.action == EventAction::Temptation &&
       (!event.deception.present ||
        event.deception.mode != DeceptionMode::TemptationOffer)) ||
      (event.action == EventAction::Revelation &&
       (!event.deception.present ||
        event.deception.mode != DeceptionMode::DelayedRevelation)))
    return ConsequenceStatus::MissingEvidence;
  if ((event.action == EventAction::Restitution ||
       event.action == EventAction::Denial ||
       event.action == EventAction::Revenge) &&
      (event.parent_event_id == 0U || event.evidence_event_id == 0U ||
       event.evidence_chain_head == 0U))
    return ConsequenceStatus::MissingEvidence;
  if (event.action == EventAction::Restitution && event.accountability.repair <= 0)
    return ConsequenceStatus::InvalidEvent;
  if (event.faction_claim.present) {
    const auto &claim = event.faction_claim;
    if (event.action != EventAction::FactionClaim ||
        !valid_axis(claim.primary_axis) || !valid_conflict_action(claim.action) ||
        claim.action == FactionConflictAction::None || claim.source_faction_id == 0U ||
        claim.target_faction_id == 0U || claim.source_faction_id == claim.target_faction_id ||
        find_faction(state.catalog, claim.source_faction_id) == nullptr ||
        find_faction(state.catalog, claim.target_faction_id) == nullptr ||
        claim.magnitude == 0 || claim.magnitude < -kFacetLimit ||
        claim.magnitude > kFacetLimit || claim.policy_head == 0U ||
        claim.evidence_event_id == 0U ||
        (claim.evidence_event_id != event.event_id &&
         indexed_event(state, indexes, claim.evidence_event_id) == nullptr) ||
        all_zero(event.grievance))
      return ConsequenceStatus::InvalidConflictClaim;
    const auto *actor = find_actor(state.catalog, event.actor_id);
    const auto *source_faction =
        find_faction(state.catalog, claim.source_faction_id);
    const auto action_bit = conflict_action_bit(claim.action);
    if (actor == nullptr || source_faction == nullptr ||
        actor->faction_id != claim.source_faction_id ||
        actor->policy_capability_head != claim.policy_head ||
        source_faction->policy_head != claim.policy_head || action_bit == 0U ||
        (actor->authorized_action_mask & action_bit) == 0U ||
        (source_faction->authorized_action_mask & action_bit) == 0U)
      return ConsequenceStatus::InvalidAuthorization;
    if (claim.evidence_event_id != event.event_id) {
      const auto *claim_evidence =
          indexed_event(state, indexes, claim.evidence_event_id);
      if (claim_evidence == nullptr ||
          !event_key_less(*claim_evidence, event))
        return ConsequenceStatus::InvalidConflictClaim;
    }
    if (claim.evidence_event_id == event.event_id && event.parent_event_id == 0U &&
        event.action != EventAction::FactionClaim)
      return ConsequenceStatus::MissingEvidence;
    bool primary_nonzero = false;
    switch (claim.primary_axis) {
    case GrievanceAxis::Culture: primary_nonzero = event.grievance.culture != 0; break;
    case GrievanceAxis::Belief: primary_nonzero = event.grievance.belief != 0; break;
    case GrievanceAxis::Politics: primary_nonzero = event.grievance.politics != 0; break;
    case GrievanceAxis::Ancestry: primary_nonzero = event.grievance.ancestry != 0; break;
    case GrievanceAxis::Species: primary_nonzero = event.grievance.species != 0; break;
    case GrievanceAxis::Territory: primary_nonzero = event.grievance.territory != 0; break;
    case GrievanceAxis::Resource: primary_nonzero = event.grievance.resource != 0; break;
    }
    if (!primary_nonzero)
      return ConsequenceStatus::InvalidConflictClaim;
    if (is_sensitive(claim.action) &&
        !has_action_safety(claim.action, event.safety))
      return ConsequenceStatus::InvalidSafetyProfile;
  } else if (event.action == EventAction::FactionClaim ||
             !all_zero(event.grievance)) {
    return ConsequenceStatus::InvalidConflictClaim;
  }
  if ((event.flags & kEventUnintendedEffect) != 0U &&
      event.agency != AgencyClass::Unintended &&
      event.agency != AgencyClass::Distributed)
    return ConsequenceStatus::InvalidEvent;
  return ConsequenceStatus::Initialized;
}

[[nodiscard]] bool valid_derived_shape(const ConsequenceState &state,
                                       ValidationIndexes &indexes) noexcept {
  if (!state.work_receipt.linear_bound_satisfied ||
      state.reputation_count > state.reputations.size() ||
      state.faction_relation_count > state.faction_relations.size() ||
      state.coalition_count > state.coalitions.size() ||
      state.epistemic_view_count > state.epistemic_views.size() ||
      state.social_record_count > state.social_records.size() ||
      state.confrontation_count > state.confrontations.size())
    return false;
  for (std::size_t i = state.reputation_count; i < state.reputations.size(); ++i)
    if (!(state.reputations[i] == IndividualReputation{}))
      return false;
  for (std::size_t i = state.faction_relation_count;
       i < state.faction_relations.size(); ++i)
    if (!(state.faction_relations[i] == FactionRelation{}))
      return false;
  for (std::size_t i = state.coalition_count; i < state.coalitions.size(); ++i)
    if (!(state.coalitions[i] == CoalitionLink{}))
      return false;
  for (std::size_t i = state.epistemic_view_count;
       i < state.epistemic_views.size(); ++i)
    if (!(state.epistemic_views[i] == EpistemicView{}))
      return false;
  for (std::size_t i = state.social_record_count;
       i < state.social_records.size(); ++i)
    if (!(state.social_records[i] == SocialRecord{}))
      return false;
  for (std::size_t i = state.confrontation_count;
       i < state.confrontations.size(); ++i)
    if (!(state.confrontations[i] == ConfrontationRecord{}))
      return false;
  for (std::size_t i = 0; i < state.reputation_count; ++i) {
    const auto &value = state.reputations[i];
    if (value.subject_id == 0U || value.observer_id == 0U ||
        value.observer_faction_id == 0U || !valid_observer_kind(value.observer_kind) ||
        value.evidence_count == 0U || value.first_event_id == 0U ||
        value.last_event_id == 0U || !valid_accountability(value.accountability) ||
        !valid_standing(value.standing))
      return false;
    if (i > 0U) {
      const auto &previous = state.reputations[i - 1U];
      if (previous.subject_id == value.subject_id &&
          previous.observer_kind == value.observer_kind &&
          previous.observer_id == value.observer_id &&
          previous.observer_faction_id == value.observer_faction_id)
        return false;
    }
  }
  for (std::size_t i = 0; i < state.faction_relation_count; ++i) {
    const auto &value = state.faction_relations[i];
    if (value.source_faction_id == 0U || value.target_faction_id == 0U ||
        value.source_faction_id == value.target_faction_id ||
        !valid_disposition(value.disposition) || value.explicit_evidence_count == 0U ||
        value.last_event_id == 0U || !valid_grievance(value.grievances) ||
        !valid_standing(value.standing))
      return false;
    if (i > 0U &&
        state.faction_relations[i - 1U].source_faction_id ==
            value.source_faction_id &&
        state.faction_relations[i - 1U].target_faction_id ==
            value.target_faction_id)
      return false;
  }
  for (std::size_t i = 0; i < state.coalition_count; ++i) {
    const auto &value = state.coalitions[i];
    if (value.first_faction_id == 0U || value.second_faction_id == 0U ||
        value.first_faction_id >= value.second_faction_id ||
        !valid_coalition_status(value.status) || value.status == CoalitionStatus::None ||
        value.last_event_id == 0U)
      return false;
    if (i > 0U && state.coalitions[i - 1U].first_faction_id ==
                      value.first_faction_id &&
        state.coalitions[i - 1U].second_faction_id == value.second_faction_id)
      return false;
  }
  if (state.epistemic_view_count > state.epistemic_views.size())
    return false;
  for (std::size_t i = 0; i < state.epistemic_view_count; ++i) {
    const auto &value = state.epistemic_views[i];
    if (value.truth_event_id == 0U || !valid_observer_kind(value.observer_kind) ||
        value.observer_id == 0U || value.observer_faction_id == 0U ||
        (value.known_fields_mask & ~kAllKnowledgeFields) != 0U ||
        (value.concealed_fields_mask & ~kAllKnowledgeFields) != 0U ||
        (value.known_fields_mask & value.concealed_fields_mask) != 0U ||
        value.known_fields_mask == 0U || value.belief_confidence_bps == 0U ||
        value.belief_confidence_bps > 10000U || !valid_source_kind(value.source_kind) ||
        value.source_event_id == 0U || value.source_chain_head == 0U ||
        !valid_epistemic_status(value.status) || value.revision_count == 0U)
      return false;
    if (indexed_event(state, indexes, value.truth_event_id) == nullptr ||
        indexed_event(state, indexes, value.source_event_id) == nullptr)
      return false;
    if (i > 0U) {
      const auto &previous = state.epistemic_views[i - 1U];
      if (previous.truth_event_id == value.truth_event_id &&
          previous.observer_kind == value.observer_kind &&
          previous.observer_id == value.observer_id &&
          previous.observer_faction_id == value.observer_faction_id)
        return false;
    }
  }
  if (state.social_record_count > state.social_records.size())
    return false;
  for (std::size_t i = 0; i < state.social_record_count; ++i) {
    const auto &record = state.social_records[i];
    if (!record.present || record.record_id == 0U ||
        !valid_social_kind(record.kind) || !valid_social_status(record.status) ||
        record.source_event_id == 0U ||
        indexed_event(state, indexes, record.source_event_id) == nullptr ||
        !valid_facet(record.value))
      return false;
    if (i > 0U &&
        state.social_records[i - 1U].record_id == record.record_id)
      return false;
  }
  for (std::size_t i = 0; i < state.confrontation_count; ++i) {
    const auto &record = state.confrontations[i];
    if (record.event_id == 0U || record.harmed_party_id == 0U ||
        record.victim_link_event_id == 0U ||
        !valid_confrontation_outcome(record.outcome) ||
        record.outcome == ConfrontationOutcome::None ||
        record.evidence_event_id == 0U ||
        indexed_event(state, indexes, record.event_id) == nullptr ||
        indexed_event(state, indexes, record.victim_link_event_id) == nullptr ||
        !event_has_evidence(state, indexes, record.evidence_event_id))
      return false;
    if (i > 0U &&
        state.confrontations[i - 1U].event_id == record.event_id)
      return false;
  }
  return true;
}

[[nodiscard]] std::uint32_t conservative_validation_work(
    const ConsequenceState &state) noexcept {
  // Charge every bounded tail/shape traversal plus conservative constant work
  // for every active event member. Catalog duplicate checks are bounded by the
  // fixed catalog page and are charged at their full pairwise maxima; no term
  // grows quadratically with the event or active-relation counts.
  constexpr std::size_t catalog_pair_work =
      kMaxFactionProfiles * kMaxFactionProfiles +
      kMaxActorProfiles * kMaxActorProfiles +
      kMaxActorProfiles * 8U;
  const auto active_event_work =
      state.event_count *
      (48U + kMaxWitnessesPerEvent * 8U + kMaxEvidencePerEvent * 12U);
  const auto bounded_shape_work =
      state.ledger.size() + state.reputations.size() +
      state.faction_relations.size() + state.coalitions.size() +
      state.epistemic_views.size() + state.social_records.size() +
      state.confrontations.size();
  return static_cast<std::uint32_t>(catalog_pair_work + active_event_work +
                                    bounded_shape_work);
}

[[nodiscard]] ConsequenceStatus canonicalize_candidate(
    ConsequenceState &state) noexcept {
  ValidationIndexes indexes;
  if (!build_validation_indexes(state, indexes))
    return ConsequenceStatus::InvalidState;
  for (std::size_t i = 0U; i < state.event_count; ++i) {
    if (i > 0U && !event_key_less(state.ledger[i - 1U], state.ledger[i]))
      return ConsequenceStatus::InvalidProvenance;
    const auto status = validate_event(state, indexes, state.ledger[i], false);
    if (status != ConsequenceStatus::Initialized)
      return status;
  }
  if (!rebuild_derived(state, &indexes))
    return ConsequenceStatus::Overflow;
  if (!valid_derived_shape(state, indexes))
    return ConsequenceStatus::InvalidState;
  set_heads_and_digest(
      state, state.work_receipt.active_event_count,
      state.work_receipt.direct_index_probe_count,
      validation_probe_count(indexes), conservative_validation_work(state),
      state.work_receipt.dependency_edge_count,
      state.work_receipt.radix_sort_work_units);
  return state.work_receipt.linear_bound_satisfied
             ? ConsequenceStatus::Initialized
             : ConsequenceStatus::InvalidState;
}

} // namespace

std::uint64_t compute_consequence_event_digest(
    const ConsequenceEvent &event) noexcept {
  Writer writer;
  writer.u64(kEventDomain);
  write_event_fields(writer, event, true);
  return writer.finish();
}

std::uint64_t compute_consequence_work_digest(
    const ConsequenceWorkReceipt &receipt) noexcept {
  auto candidate = receipt;
  refresh_work_digest(candidate);
  return candidate.work_digest;
}

#ifdef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
std::size_t test_only_event_index_bucket_v1(EventId id) noexcept {
  return static_cast<std::size_t>(mix_direct_key(id)) &
         (kEventDirectIndexSlots - 1U);
}

std::size_t test_only_evidence_index_bucket_v1(EventId id) noexcept {
  const auto key_hash =
      combine_direct_key(UINT64_C(0x45564944454e4345), id);
  return static_cast<std::size_t>(mix_direct_key(key_hash)) & 511U;
}
#endif

std::uint64_t compute_consequence_state_digest(
    const ConsequenceState &state) noexcept {
  auto candidate = std::unique_ptr<ConsequenceState>(
      new (std::nothrow) ConsequenceState(state));
  return candidate != nullptr &&
                 canonicalize_candidate(*candidate) ==
                     ConsequenceStatus::Initialized
             ? candidate->state_digest
             : 0U;
}

ConsequenceStatus initialize_consequence_state(
    std::uint64_t genesis_head, std::uint64_t content_head,
    const FictionalIdentityCatalog &catalog, ConsequenceState &output) noexcept {
  if (genesis_head == 0U || content_head == 0U || !valid_catalog(catalog))
    return ConsequenceStatus::InvalidCatalog;
  auto candidate = std::unique_ptr<ConsequenceState>(
      new (std::nothrow) ConsequenceState{});
  if (candidate == nullptr)
    return ConsequenceStatus::Overflow;
  candidate->genesis_head = genesis_head;
  candidate->content_head = content_head;
  candidate->catalog = catalog;
  const auto status = canonicalize_candidate(*candidate);
  if (status != ConsequenceStatus::Initialized)
    return status;
  output = *candidate;
  return ConsequenceStatus::Initialized;
}

ConsequenceStatus validate_consequence_state(
    const ConsequenceState &state) noexcept {
  if (state.version != kKarmaFactionConsequenceVersion ||
      state.genesis_head == 0U || state.content_head == 0U ||
      !valid_catalog(state.catalog) || state.event_count > state.ledger.size())
    return ConsequenceStatus::InvalidState;
  for (std::size_t i = state.event_count; i < state.ledger.size(); ++i)
    if (!(state.ledger[i] == ConsequenceEvent{}))
      return ConsequenceStatus::InvalidState;
  auto candidate = std::unique_ptr<ConsequenceState>(
      new (std::nothrow) ConsequenceState(state));
  if (candidate == nullptr)
    return ConsequenceStatus::Overflow;
  const auto status = canonicalize_candidate(*candidate);
  if (status != ConsequenceStatus::Initialized)
    return status;
  const auto &canonical = candidate->work_receipt;
  const auto &supplied = state.work_receipt;
  std::uint64_t expected_preflight_work = 0U;
  if (supplied.reserved_work_schema_version != 1U)
    return ConsequenceStatus::InvalidState;
  if (supplied.operation_kind ==
      ConsequenceWorkReceipt::OperationKind::Initialize) {
    if (state.event_count != 0U || supplied.predecessor_canonical_head != 0U ||
        supplied.predecessor_tick != 0U ||
        supplied.predecessor_event_count != 0U ||
        supplied.operation_event_id != 0U)
      return ConsequenceStatus::InvalidState;
  } else {
    auto predecessor = std::unique_ptr<ConsequenceState>(
        new (std::nothrow) ConsequenceState(state));
    if (predecessor == nullptr)
      return ConsequenceStatus::Overflow;
    if (supplied.operation_kind ==
        ConsequenceWorkReceipt::OperationKind::Advance) {
      if (supplied.operation_event_id != 0U ||
          supplied.predecessor_event_count != state.event_count ||
          supplied.predecessor_tick > state.current_tick)
        return ConsequenceStatus::InvalidState;
      predecessor->current_tick = supplied.predecessor_tick;
    } else if (supplied.operation_kind ==
                   ConsequenceWorkReceipt::OperationKind::Append ||
               supplied.operation_kind ==
                   ConsequenceWorkReceipt::OperationKind::Cancel) {
      if (supplied.operation_event_id == 0U || state.event_count == 0U ||
          supplied.predecessor_event_count + 1U != state.event_count ||
          supplied.predecessor_tick != state.current_tick)
        return ConsequenceStatus::InvalidState;
      std::size_t operation_index = state.event_count;
      for (std::size_t i = 0U; i < state.event_count; ++i)
        if (state.ledger[i].event_id == supplied.operation_event_id) {
          operation_index = i;
          break;
        }
      if (operation_index == state.event_count ||
          (supplied.operation_kind ==
               ConsequenceWorkReceipt::OperationKind::Cancel &&
           state.ledger[operation_index].action != EventAction::Cancellation))
        return ConsequenceStatus::InvalidState;
      for (std::size_t i = operation_index + 1U; i < state.event_count; ++i)
        predecessor->ledger[i - 1U] = predecessor->ledger[i];
      --predecessor->event_count;
      predecessor->ledger[predecessor->event_count] = {};
      predecessor->current_tick = supplied.predecessor_tick;
    } else {
      return ConsequenceStatus::InvalidState;
    }
    const auto predecessor_status = canonicalize_candidate(*predecessor);
    if (predecessor_status != ConsequenceStatus::Initialized ||
        predecessor->canonical_head != supplied.predecessor_canonical_head ||
        predecessor->event_count != supplied.predecessor_event_count)
      return ConsequenceStatus::InvalidState;
    expected_preflight_work = full_preflight_reserve(*predecessor);
    if (supplied.operation_kind ==
        ConsequenceWorkReceipt::OperationKind::Cancel)
      expected_preflight_work += full_preflight_reserve(*predecessor);
  }
  if (supplied.preflight_work_units != expected_preflight_work ||
      supplied.input_head != canonical.input_head ||
      supplied.output_head != canonical.output_head ||
      supplied.processed_event_count != canonical.processed_event_count ||
      supplied.active_event_count != canonical.active_event_count ||
      supplied.touched_reputation_count !=
          canonical.touched_reputation_count ||
      supplied.touched_relation_count != canonical.touched_relation_count ||
      supplied.touched_epistemic_view_count !=
          canonical.touched_epistemic_view_count ||
      supplied.touched_social_record_count !=
          canonical.touched_social_record_count ||
      supplied.touched_confrontation_count !=
          canonical.touched_confrontation_count ||
      supplied.direct_index_probe_count !=
          canonical.direct_index_probe_count ||
      supplied.validation_index_probe_count !=
          canonical.validation_index_probe_count ||
      supplied.validation_item_count != canonical.validation_item_count ||
      supplied.dependency_edge_count != canonical.dependency_edge_count ||
      supplied.emitted_effect_count != canonical.emitted_effect_count ||
      supplied.radix_sort_work_units != canonical.radix_sort_work_units ||
      supplied.candidate_work_units != canonical.linear_work_units ||
      supplied.linear_work_units !=
          supplied.candidate_work_units + supplied.preflight_work_units ||
      supplied.linear_work_bound !=
          canonical.linear_work_bound + supplied.preflight_work_units ||
      !supplied.linear_bound_satisfied ||
      supplied.linear_work_units > supplied.linear_work_bound)
    return ConsequenceStatus::InvalidState;
  auto receipt_check = supplied;
  const auto supplied_work_digest = receipt_check.work_digest;
  refresh_work_digest(receipt_check);
  if (receipt_check.work_digest != supplied_work_digest)
    return ConsequenceStatus::InvalidState;
  candidate->work_receipt = supplied;
  return *candidate == state ? ConsequenceStatus::Initialized
                             : ConsequenceStatus::InvalidState;
}

ConsequenceStatus append_consequence_event(
    const ConsequenceState &current, const ConsequenceEvent &event,
    ConsequenceState &output) noexcept {
  if (validate_consequence_state(current) != ConsequenceStatus::Initialized)
    return ConsequenceStatus::InvalidState;
  if (event.effective_tick < current.current_tick)
    return ConsequenceStatus::RetroactiveEvent;
  ValidationIndexes current_indexes;
  if (!build_validation_indexes(current, current_indexes))
    return ConsequenceStatus::InvalidState;
  if (event.event_id == 0U ||
      indexed_event(current, current_indexes, event.event_id) != nullptr)
    return ConsequenceStatus::DuplicateEvent;
  const auto event_status = validate_event(current, current_indexes, event, true);
  if (event_status != ConsequenceStatus::Initialized)
    return event_status;
  if (current.event_count >= current.ledger.size())
    return ConsequenceStatus::CapacityExceeded;
  auto candidate = std::unique_ptr<ConsequenceState>(
      new (std::nothrow) ConsequenceState(current));
  if (candidate == nullptr)
    return ConsequenceStatus::Overflow;
  std::size_t insertion = candidate->event_count;
  while (insertion > 0U &&
         event_key_less(event, candidate->ledger[insertion - 1U])) {
    candidate->ledger[insertion] = candidate->ledger[insertion - 1U];
    --insertion;
  }
  candidate->ledger[insertion] = event;
  ++candidate->event_count;
  const auto candidate_status = canonicalize_candidate(*candidate);
  if (candidate_status != ConsequenceStatus::Initialized)
    return candidate_status == ConsequenceStatus::Overflow
               ? ConsequenceStatus::CapacityExceeded
               : candidate_status;
  charge_preflight(*candidate, current,
                   ConsequenceWorkReceipt::OperationKind::Append,
                   event.event_id, full_preflight_reserve(current));
  output = *candidate;
  return event.action == EventAction::Cancellation
             ? ConsequenceStatus::Cancelled
             : ConsequenceStatus::Appended;
}

ConsequenceStatus advance_consequence_time(
    const ConsequenceState &current, std::uint64_t new_tick,
    ConsequenceState &output) noexcept {
  if (validate_consequence_state(current) != ConsequenceStatus::Initialized)
    return ConsequenceStatus::InvalidState;
  if (new_tick < current.current_tick)
    return ConsequenceStatus::InvalidTime;
  auto candidate = std::unique_ptr<ConsequenceState>(
      new (std::nothrow) ConsequenceState(current));
  if (candidate == nullptr)
    return ConsequenceStatus::Overflow;
  candidate->current_tick = new_tick;
  const auto candidate_status = canonicalize_candidate(*candidate);
  if (candidate_status != ConsequenceStatus::Initialized)
    return candidate_status;
  charge_preflight(*candidate, current,
                   ConsequenceWorkReceipt::OperationKind::Advance, 0U,
                   full_preflight_reserve(current));
  output = *candidate;
  return ConsequenceStatus::Advanced;
}

ConsequenceStatus cancel_consequence_event(
    const ConsequenceState &current, EventId target_event_id,
    EventId cancellation_event_id, EntityId actor_id,
    std::uint64_t source_head, std::uint64_t tick,
    const std::array<Witness, kMaxWitnessesPerEvent> &witnesses,
    std::size_t witness_count, ConsequenceState &output) noexcept {
  if (validate_consequence_state(current) != ConsequenceStatus::Initialized)
    return ConsequenceStatus::InvalidState;
  ValidationIndexes current_indexes;
  if (!build_validation_indexes(current, current_indexes))
    return ConsequenceStatus::InvalidState;
  const auto *target = indexed_event(current, current_indexes, target_event_id);
  if (target_event_id == 0U || cancellation_event_id == 0U ||
      target_event_id == cancellation_event_id ||
      target == nullptr ||
      has_indexed_cancellation(current_indexes, target_event_id))
    return ConsequenceStatus::InvalidCancellation;
  if (source_head != current.content_head)
    return ConsequenceStatus::InvalidProvenance;
  if (target == nullptr || target->action == EventAction::Cancellation ||
      tick < current.current_tick ||
      tick < target->effective_tick)
    return ConsequenceStatus::InvalidTime;
  ConsequenceEvent event{};
  event.event_id = cancellation_event_id;
  event.tick = tick;
  event.effective_tick = tick;
  event.source_head = source_head;
  event.parent_head = current.canonical_head;
  event.parent_event_id = target_event_id;
  event.actor_id = actor_id;
  event.action = EventAction::Cancellation;
  event.intent = IntentClass::Testimony;
  event.outcome = OutcomeClass::Unresolved;
  event.agency = AgencyClass::Chosen;
  event.cancelled_event_id = target_event_id;
  event.witnesses = witnesses;
  event.witness_count = witness_count;
  event.event_digest = compute_consequence_event_digest(event);
#ifdef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
  event.test_only_receipt = event.event_digest ^ kTestEventReceiptMarker;
  for (std::size_t i = 0; i < witness_count && i < event.witnesses.size(); ++i) {
    auto &witness = event.witnesses[i];
    witness.test_only_receipt =
        event.event_digest ^ witness.observer_id ^
        witness.observer_faction_id ^
        static_cast<std::uint64_t>(witness.confidence_bps) ^
        static_cast<std::uint64_t>(witness.perspective_uncertainty_bps) ^
        static_cast<std::uint64_t>(witness.visible_field_mask) ^
        static_cast<std::uint64_t>(witness.observation_budget) ^
        witness.observation_nonce ^ kTestWitnessReceiptMarker;
  }
#endif
  const auto status = append_consequence_event(current, event, output);
  if (status == ConsequenceStatus::Cancelled)
    charge_preflight(
        output, current, ConsequenceWorkReceipt::OperationKind::Cancel,
        cancellation_event_id,
        output.work_receipt.preflight_work_units +
            full_preflight_reserve(current));
  return status;
}

ConsequenceStatus page_individual_reputations(
    const ConsequenceState &state, EntityId subject_id,
    RelationPageCursor cursor, std::size_t limit,
    IndividualReputationPage &output) noexcept {
  if (state.version != kKarmaFactionConsequenceVersion ||
      state.canonical_head == 0U || subject_id == 0U || limit == 0U ||
      limit > kRelationPageSize ||
      (cursor.state_head != 0U && cursor.state_head != state.canonical_head))
    return ConsequenceStatus::InvalidPage;
  std::size_t first = 0U;
  std::size_t last = state.reputation_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (state.reputations[middle].subject_id < subject_id)
      first = middle + 1U;
    else
      last = middle;
  }
  const auto range_begin = first;
  while (first < state.reputation_count &&
         state.reputations[first].subject_id == subject_id)
    ++first;
  const auto range_end = first;
  const auto offset = static_cast<std::size_t>(cursor.offset);
  if (offset > range_end - range_begin)
    return ConsequenceStatus::InvalidPage;
  IndividualReputationPage candidate{};
  const auto begin = range_begin + offset;
  const auto count = std::min(limit, range_end - begin);
  for (std::size_t i = 0; i < count; ++i)
    candidate.values[i] = state.reputations[begin + i];
  candidate.count = count;
  candidate.has_more = begin + count < range_end;
  candidate.next = {.state_head = state.canonical_head,
                    .offset = static_cast<std::uint32_t>(offset + count)};
  output = candidate;
  return ConsequenceStatus::Initialized;
}

ConsequenceStatus page_faction_relations(
    const ConsequenceState &state, FactionId source_faction_id,
    RelationPageCursor cursor, std::size_t limit,
    FactionRelationPage &output) noexcept {
  if (state.version != kKarmaFactionConsequenceVersion ||
      state.canonical_head == 0U || source_faction_id == 0U || limit == 0U ||
      limit > kRelationPageSize ||
      (cursor.state_head != 0U && cursor.state_head != state.canonical_head))
    return ConsequenceStatus::InvalidPage;
  std::size_t first = 0U;
  std::size_t last = state.faction_relation_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (state.faction_relations[middle].source_faction_id < source_faction_id)
      first = middle + 1U;
    else
      last = middle;
  }
  const auto range_begin = first;
  while (first < state.faction_relation_count &&
         state.faction_relations[first].source_faction_id == source_faction_id)
    ++first;
  const auto range_end = first;
  const auto offset = static_cast<std::size_t>(cursor.offset);
  if (offset > range_end - range_begin)
    return ConsequenceStatus::InvalidPage;
  FactionRelationPage candidate{};
  const auto begin = range_begin + offset;
  const auto count = std::min(limit, range_end - begin);
  for (std::size_t i = 0; i < count; ++i)
    candidate.values[i] = state.faction_relations[begin + i];
  candidate.count = count;
  candidate.has_more = begin + count < range_end;
  candidate.next = {.state_head = state.canonical_head,
                    .offset = static_cast<std::uint32_t>(offset + count)};
  output = candidate;
  return ConsequenceStatus::Initialized;
}

} // namespace latticewake::society::consequence::v1
