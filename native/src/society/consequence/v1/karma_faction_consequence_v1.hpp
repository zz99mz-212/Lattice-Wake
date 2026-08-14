#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace latticewake::society::consequence::v1 {

// This is a proposal-only E1 contract.  It intentionally does not expose a
// scalar "good/evil" or cosmic-karma value.  Accountability is a witnessed,
// plural ledger: each observer (individual or faction) retains independent
// facets and each faction pair retains independent conflict axes.
constexpr std::uint32_t kKarmaFactionConsequenceVersion = 1U;
constexpr std::size_t kMaxFactionProfiles = 24U;
constexpr std::size_t kMaxActorProfiles = 96U;
// E1 is one bounded in-memory page, not a lifetime campaign cap.  A future
// canonical owner must page/compact verified history between instances.
constexpr std::size_t kMaxConsequenceEvents = 64U;
constexpr std::size_t kMaxWitnessesPerEvent = 8U;
constexpr std::size_t kMaxIndividualReputations = 96U;
constexpr std::size_t kMaxFactionRelations = 48U;
constexpr std::size_t kMaxCoalitionLinks = 24U;
constexpr std::size_t kMaxEpistemicViews = 256U;

using EntityId = std::uint64_t;
using FactionId = std::uint64_t;
using EventId = std::uint64_t;

// E1 deliberately has no validator issuer.  The nonconstructible type reserves
// the future validator-owned seam without exposing a mint function, callback,
// embedded secret, or token representation.  Production event admission is
// therefore fail closed until the canonical Simulation owner implements a
// later version with a trusted registry.
namespace authority {
class ValidatorAdmissionCapabilityV1 final {
public:
  ValidatorAdmissionCapabilityV1() = delete;
  ValidatorAdmissionCapabilityV1(const ValidatorAdmissionCapabilityV1 &) =
      delete;
};
} // namespace authority

enum class ObserverKind : std::uint8_t {
  Individual = 0,
  Faction = 1,
};

// These are generated-fiction axes, not real-world demographic categories.
// Their presence in a claim never supplies a moral value; a content author
// must explicitly author the conflict evidence and its consequences.
enum class GrievanceAxis : std::uint8_t {
  Culture = 0,
  Belief = 1,
  Politics = 2,
  Ancestry = 3,
  Species = 4,
  Territory = 5,
  Resource = 6,
};

enum class IntentClass : std::uint8_t {
  Unknown = 0,
  Care = 1,
  Reciprocity = 2,
  Survival = 3,
  Coercion = 4,
  Domination = 5,
  Repair = 6,
  Testimony = 7,
};

enum class OutcomeClass : std::uint8_t {
  Unknown = 0,
  Benefit = 1,
  Harm = 2,
  Mixed = 3,
  Unresolved = 4,
};

enum class AgencyClass : std::uint8_t {
  Unknown = 0,
  Chosen = 1,
  Unintended = 2,
  Compelled = 3,
  Distributed = 4,
};

enum class FactionConflictAction : std::uint8_t {
  None = 0,
  CulturalContest = 1,
  BeliefContest = 2,
  PoliticalContest = 3,
  AncestryContest = 4,
  SpeciesContest = 5,
  TerritoryContest = 6,
  ResourceContest = 7,
  Coalition = 8,
  Schism = 9,
  Diplomacy = 10,
  Propaganda = 11,
  Discrimination = 12,
  Persecution = 13,
  Skirmish = 14,
  WarDeclaration = 15,
  Ceasefire = 16,
  PeaceTreaty = 17,
};

enum class EventAction : std::uint8_t {
  WitnessedChoice = 0,
  Restitution = 1,
  Betrayal = 2,
  Mercy = 3,
  SurvivalTradeoff = 4,
  FactionClaim = 5,
  Cancellation = 6,
  Deception = 7,
  Temptation = 8,
  Revelation = 9,
  Denial = 10,
  Revenge = 11,
  InstitutionalPolicy = 12,
  Displacement = 13,
  Sanction = 14,
  WarAim = 15,
  Reconciliation = 16,
  PostConflictMemory = 17,
  Confrontation = 18,
};

enum class ConfrontationOutcome : std::uint8_t {
  None = 0,
  Pending = 1,
  Restituted = 2,
  Denied = 3,
  Revenge = 4,
  Reconciled = 5,
};

// Deception is a mechanics-facing description of a fictional event, never a
// license to replace canonical truth.  Omission, altered testimony, framing,
// propaganda, and concealed downstream victims all retain a source event and
// can later be confronted by bounded evidence.
enum class DeceptionMode : std::uint8_t {
  None = 0,
  Omission = 1,
  AlteredTestimony = 2,
  FrameRival = 3,
  Propaganda = 4,
  ConcealDownstreamVictims = 5,
  TemptationOffer = 6,
  DelayedRevelation = 7,
};

enum KnowledgeField : std::uint32_t {
  kKnowledgeNone = 0U,
  kKnowledgeActor = 1U << 0U,
  kKnowledgeTarget = 1U << 1U,
  kKnowledgeIntent = 1U << 2U,
  kKnowledgeOutcome = 1U << 3U,
  kKnowledgeDownstreamEffects = 1U << 4U,
  kKnowledgeVictims = 1U << 5U,
  kKnowledgeProvenance = 1U << 6U,
};
constexpr std::uint32_t kAllKnowledgeFields =
    kKnowledgeActor | kKnowledgeTarget | kKnowledgeIntent | kKnowledgeOutcome |
    kKnowledgeDownstreamEffects | kKnowledgeVictims | kKnowledgeProvenance;

enum class EpistemicSourceKind : std::uint8_t {
  DirectWitness = 0,
  Claim = 1,
  Artifact = 2,
  CorroboratedWitness = 3,
  LaterRevelation = 4,
  CausalTrace = 5,
};

enum class EpistemicStatus : std::uint8_t {
  Believed = 0,
  Contested = 1,
  Revealed = 2,
  Refuted = 3,
};

enum class EvidenceDisposition : std::uint8_t {
  Claim = 0,
  Testimony = 1,
  Artifact = 2,
  Corroboration = 3,
  Refutation = 4,
  CausalTrace = 5,
};

constexpr std::size_t kMaxEvidencePerEvent = 4U;

// Evidence carries actual bounded claim values, not only a source label or a
// confidence scalar.  Values are opaque content words so the canonical
// simulation can bind element/material/artifact identifiers without granting
// this proposal hidden omniscience.
struct EvidenceRecord final {
  std::uint64_t evidence_id = 0;
  EventId truth_event_id = 0;
  EvidenceDisposition disposition = EvidenceDisposition::Claim;
  EpistemicSourceKind source_kind = EpistemicSourceKind::DirectWitness;
  EntityId source_actor_id = 0;
  std::uint32_t value_fields_mask = kKnowledgeNone;
  std::array<std::uint64_t, 4U> value_words{};
  std::uint8_t value_count = 0;
  std::uint16_t confidence_bps = 0;
  EventId parent_evidence_id = 0;
  EventId corroborates_event_id = 0;
  EventId refutes_event_id = 0;
  std::uint64_t causal_chain_head = 0;
  std::uint64_t available_tick = 0;

  friend constexpr bool operator==(const EvidenceRecord &,
                                   const EvidenceRecord &) = default;
};

enum class SocialRecordKind : std::uint8_t {
  Institution = 0,
  Displacement = 1,
  Sanction = 2,
  WarAim = 3,
  Reconciliation = 4,
  PostConflictMemory = 5,
};

enum class SocialRecordStatus : std::uint8_t {
  Active = 0,
  Resolved = 1,
  Remembered = 2,
};

constexpr std::size_t kMaxSocialRecords = 64U;
constexpr std::size_t kMaxConfrontationRecords = 64U;

struct ConfrontationRecord final {
  EventId event_id = 0;
  EntityId harmed_party_id = 0;
  EventId victim_link_event_id = 0;
  ConfrontationOutcome outcome = ConfrontationOutcome::None;
  EventId evidence_event_id = 0;

  friend constexpr bool operator==(const ConfrontationRecord &,
                                   const ConfrontationRecord &) = default;
};

struct SocialRecord final {
  bool present = false;
  std::uint64_t record_id = 0;
  SocialRecordKind kind = SocialRecordKind::Institution;
  SocialRecordStatus status = SocialRecordStatus::Active;
  FactionId primary_faction_id = 0;
  FactionId secondary_faction_id = 0;
  EntityId subject_id = 0;
  EventId source_event_id = 0;
  EventId related_event_id = 0;
  std::uint64_t policy_head = 0;
  std::int16_t value = 0;
  std::uint32_t amount = 0;
  std::uint64_t content_head = 0;

  friend constexpr bool operator==(const SocialRecord &,
                                   const SocialRecord &) = default;
};

enum class ConflictDisposition : std::uint8_t {
  Dormant = 0,
  Tense = 1,
  Sanction = 2,
  Propaganda = 3,
  Discrimination = 4,
  Persecution = 5,
  Skirmish = 6,
  War = 7,
  Ceasefire = 8,
  Peace = 9,
};

enum class CoalitionStatus : std::uint8_t {
  None = 0,
  Formed = 1,
  Schism = 2,
  Dissolved = 3,
};

enum class ConsequenceStatus : std::uint8_t {
  Initialized = 0,
  Appended = 1,
  Advanced = 2,
  Cancelled = 3,
  InvalidState = 4,
  InvalidCatalog = 5,
  InvalidEvent = 6,
  InvalidProvenance = 7,
  ForgedWitness = 8,
  DuplicateEvent = 9,
  CapacityExceeded = 10,
  InvalidConflictClaim = 11,
  InvalidSafetyProfile = 12,
  InvalidTime = 13,
  MissingEvidence = 14,
  InvalidCancellation = 15,
  UnknownEnum = 16,
  Overflow = 17,
  StaleHead = 18,
  MissingValidatorReceipt = 19,
  RetroactiveEvent = 20,
  InvalidAuthorization = 21,
  InvalidEvidence = 22,
  UnknownFlags = 23,
  InvalidPage = 24,
};

// A fictional identity is a generated content key.  It contains no real
// world label and no moral property.  Protected/real-world identity data must
// never enter this contract as a model feature or a consequence shortcut.
struct FictionalIdentityKey final {
  EntityId culture_id = 0;
  EntityId belief_id = 0;
  EntityId polity_id = 0;
  EntityId ancestry_id = 0;
  EntityId species_id = 0;
  EntityId territory_id = 0;
  EntityId resource_id = 0;
  bool generated_fictional_namespace = false;

  friend constexpr bool operator==(const FictionalIdentityKey &,
                                   const FictionalIdentityKey &) = default;
};

enum SafetyFlag : std::uint32_t {
  kSafetyNone = 0U,
  kSafetySensitiveConflict = 1U << 0U,
  kSafetyViolence = 1U << 1U,
  kSafetyDiscrimination = 1U << 2U,
  kSafetyPersecution = 1U << 3U,
  kSafetyTrauma = 1U << 4U,
};

enum AccessibilityFlag : std::uint32_t {
  kAccessibilityNone = 0U,
  kAccessibilityCaption = 1U << 0U,
  kAccessibilityNonVisualCue = 1U << 1U,
  kAccessibilityReducedIntensity = 1U << 2U,
  kAccessibilityPlainLanguage = 1U << 3U,
  kAccessibilitySkipOrSummarize = 1U << 4U,
};

struct SafetyAccessibilityProfile final {
  std::uint32_t safety_flags = kSafetyNone;
  std::uint32_t accessibility_flags = kAccessibilityNone;
  std::uint16_t severity = 0;
  std::uint16_t warning_text_id = 0;

  friend constexpr bool operator==(const SafetyAccessibilityProfile &,
                                   const SafetyAccessibilityProfile &) =
      default;
};

struct FactionProfile final {
  FactionId id = 0;
  FictionalIdentityKey identity{};
  std::uint64_t content_head = 0;
  std::uint64_t variation_seed = 0;
  std::uint64_t policy_head = 0;
  std::uint32_t authorized_action_mask = 0;
  SafetyAccessibilityProfile safety{};

  friend constexpr bool operator==(const FactionProfile &,
                                   const FactionProfile &) = default;
};

struct ActorProfile final {
  EntityId id = 0;
  FactionId faction_id = 0;
  // Individual agency and temperament are explicit content inputs.  They are
  // never filled by copying a faction's identity or standing.
  std::uint64_t agency_seed = 0;
  std::uint64_t variation_seed = 0;
  std::uint64_t policy_capability_head = 0;
  std::uint32_t authorized_action_mask = 0;

  friend constexpr bool operator==(const ActorProfile &,
                                   const ActorProfile &) = default;
};

// A content seam for an original cosmic adversary archetype.  It is an
// ordinary fictional identity with an explicit law/ruleset pin: it may offer
// ambiguity or temptation, but it has no field or capability that can
// override canonical simulation law.  This is not a copy of a real-world or
// religious character.
struct FictionalAdversaryProfile final {
  EntityId id = 0;
  FictionalIdentityKey identity{};
  std::uint64_t content_head = 0;
  std::uint64_t legal_intent_head = 0;
  std::uint64_t ambiguity_seed = 0;
  SafetyAccessibilityProfile safety{};

  friend constexpr bool operator==(const FictionalAdversaryProfile &,
                                   const FictionalAdversaryProfile &) =
      default;
};

struct FictionalIdentityCatalog final {
  std::array<FactionProfile, kMaxFactionProfiles> factions{};
  std::size_t faction_count = 0;
  std::array<ActorProfile, kMaxActorProfiles> actors{};
  std::size_t actor_count = 0;
  std::array<FictionalAdversaryProfile, 4U> adversaries{};
  std::size_t adversary_count = 0;
  std::uint64_t catalog_head = 0;

  friend constexpr bool operator==(const FictionalIdentityCatalog &,
                                   const FictionalIdentityCatalog &) =
      default;
};

// These are the plural facets of the game's karma/accountability model.  The
// vector is deliberately not reducible to a single score by this contract.
struct AccountabilityVector final {
  std::int16_t care = 0;
  std::int16_t harm = 0;
  std::int16_t repair = 0;
  std::int16_t complicity = 0;
  std::int16_t betrayal = 0;
  std::int16_t mercy = 0;
  std::int16_t survival = 0;

  friend constexpr bool operator==(const AccountabilityVector &,
                                   const AccountabilityVector &) = default;
};

struct StandingVector final {
  std::int16_t trust = 0;
  std::int16_t respect = 0;
  std::int16_t fear = 0;
  std::int16_t reciprocity = 0;
  std::int16_t grievance = 0;
  std::int16_t legitimacy = 0;

  friend constexpr bool operator==(const StandingVector &,
                                   const StandingVector &) = default;
};

struct GrievanceVector final {
  std::int16_t culture = 0;
  std::int16_t belief = 0;
  std::int16_t politics = 0;
  std::int16_t ancestry = 0;
  std::int16_t species = 0;
  std::int16_t territory = 0;
  std::int16_t resource = 0;

  friend constexpr bool operator==(const GrievanceVector &,
                                   const GrievanceVector &) = default;
};

struct Witness final {
  ObserverKind kind = ObserverKind::Individual;
  EntityId observer_id = 0;
  FactionId observer_faction_id = 0;
  std::uint16_t confidence_bps = 0;
  std::uint16_t perspective_uncertainty_bps = 0;
  std::uint32_t visible_field_mask = kKnowledgeNone;
  std::uint16_t observation_budget = 0;
  std::uint64_t observation_nonce = 0;
#ifdef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
  // Absent from production layout.  Focused tests compile the implementation
  // separately and bind this marker in their own translation unit.
  std::uint64_t test_only_receipt = 0;
#endif

  friend constexpr bool operator==(const Witness &, const Witness &) =
      default;
};

struct ExplicitFactionClaim final {
  bool present = false;
  FactionId source_faction_id = 0;
  FactionId target_faction_id = 0;
  GrievanceAxis primary_axis = GrievanceAxis::Culture;
  FactionConflictAction action = FactionConflictAction::None;
  std::int16_t magnitude = 0;
  std::uint64_t policy_head = 0;
  EventId evidence_event_id = 0;

  friend constexpr bool operator==(const ExplicitFactionClaim &,
                                   const ExplicitFactionClaim &) = default;
};

struct DeceptionProfile final {
  bool present = false;
  DeceptionMode mode = DeceptionMode::None;
  EventId truth_event_id = 0;
  EventId evidence_event_id = 0;
  EntityId deceiver_id = 0;
  EntityId framed_actor_id = 0;
  std::uint32_t disclosed_field_mask = kKnowledgeNone;
  std::uint32_t concealed_field_mask = kKnowledgeNone;
  std::uint16_t offer_cost = 0;
  std::uint16_t offer_benefit = 0;
  std::uint64_t legal_intent_head = 0;
  std::uint64_t source_chain_head = 0;
  bool attempted_law_override = false;

  friend constexpr bool operator==(const DeceptionProfile &,
                                   const DeceptionProfile &) = default;
};

enum EventFlag : std::uint32_t {
  kEventNone = 0U,
  kEventUnintendedEffect = 1U << 0U,
  kEventDelayedEffect = 1U << 1U,
  kEventContested = 1U << 2U,
  kEventCriticalConsequence = 1U << 3U,
};

struct ConsequenceEvent final {
  std::uint32_t version = kKarmaFactionConsequenceVersion;
  EventId event_id = 0;
  std::uint64_t tick = 0;
  std::uint64_t effective_tick = 0;
  std::uint64_t source_head = 0;
  std::uint64_t parent_head = 0;
  EventId parent_event_id = 0;
  EntityId actor_id = 0;
  EntityId target_actor_id = 0;
  EventAction action = EventAction::WitnessedChoice;
  IntentClass intent = IntentClass::Unknown;
  OutcomeClass outcome = OutcomeClass::Unknown;
  AgencyClass agency = AgencyClass::Unknown;
  std::uint16_t delay_ticks = 0;
  std::uint16_t uncertainty_bps = 0;
  std::uint32_t flags = kEventNone;
  std::uint32_t disclosed_field_mask =
      kKnowledgeActor | kKnowledgeTarget | kKnowledgeIntent | kKnowledgeOutcome;
  std::uint64_t evidence_chain_head = 0;
  EventId evidence_event_id = 0;
  EpistemicSourceKind evidence_kind = EpistemicSourceKind::DirectWitness;
  AccountabilityVector accountability{};
  GrievanceVector grievance{};
  ExplicitFactionClaim faction_claim{};
  DeceptionProfile deception{};
  std::uint64_t cancelled_event_id = 0;
  SafetyAccessibilityProfile safety{};
  std::array<Witness, kMaxWitnessesPerEvent> witnesses{};
  std::size_t witness_count = 0;
  std::array<EvidenceRecord, kMaxEvidencePerEvent> evidence{};
  std::size_t evidence_count = 0;
  SocialRecord social_record{};
  EntityId harmed_party_id = 0;
  EventId victim_link_event_id = 0;
  ConfrontationOutcome confrontation_outcome = ConfrontationOutcome::None;
  std::uint64_t event_digest = 0;
#ifdef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
  std::uint64_t test_only_receipt = 0;
#endif

  friend constexpr bool operator==(const ConsequenceEvent &,
                                   const ConsequenceEvent &) = default;
};

struct EpistemicView final {
  EventId truth_event_id = 0;
  ObserverKind observer_kind = ObserverKind::Individual;
  EntityId observer_id = 0;
  FactionId observer_faction_id = 0;
  std::uint32_t known_fields_mask = kKnowledgeNone;
  std::uint32_t concealed_fields_mask = kKnowledgeNone;
  std::uint16_t belief_confidence_bps = 0;
  EpistemicSourceKind source_kind = EpistemicSourceKind::DirectWitness;
  EventId source_event_id = 0;
  std::uint64_t source_chain_head = 0;
  EpistemicStatus status = EpistemicStatus::Believed;
  std::uint32_t revision_count = 0;

  friend constexpr bool operator==(const EpistemicView &,
                                   const EpistemicView &) = default;
};

struct IndividualReputation final {
  EntityId subject_id = 0;
  ObserverKind observer_kind = ObserverKind::Individual;
  EntityId observer_id = 0;
  FactionId observer_faction_id = 0;
  AccountabilityVector accountability{};
  StandingVector standing{};
  std::uint32_t evidence_count = 0;
  EventId first_event_id = 0;
  EventId last_event_id = 0;

  friend constexpr bool operator==(const IndividualReputation &,
                                   const IndividualReputation &) = default;
};

struct FactionRelation final {
  FactionId source_faction_id = 0;
  FactionId target_faction_id = 0;
  StandingVector standing{};
  GrievanceVector grievances{};
  std::uint8_t active_axis_mask = 0;
  ConflictDisposition disposition = ConflictDisposition::Dormant;
  std::uint32_t explicit_evidence_count = 0;
  EventId last_event_id = 0;

  friend constexpr bool operator==(const FactionRelation &,
                                   const FactionRelation &) = default;
};

struct CoalitionLink final {
  FactionId first_faction_id = 0;
  FactionId second_faction_id = 0;
  CoalitionStatus status = CoalitionStatus::None;
  EventId last_event_id = 0;

  friend constexpr bool operator==(const CoalitionLink &,
                                   const CoalitionLink &) = default;
};

struct ConsequenceWorkReceipt final {
  // Deterministic algorithm-shape evidence only.  It records bounded direct
  // index probes and stable radix work; it is not wall-clock performance or
  // production admission evidence.
  std::uint64_t input_head = 0;
  std::uint64_t output_head = 0;
  std::uint32_t reserved_work_schema_version = 1U;
  enum class OperationKind : std::uint8_t {
    Initialize = 0,
    Append = 1,
    Advance = 2,
    Cancel = 3,
  } operation_kind = OperationKind::Initialize;
  std::uint64_t predecessor_canonical_head = 0;
  std::uint64_t predecessor_tick = 0;
  std::uint32_t predecessor_event_count = 0;
  EventId operation_event_id = 0;
  std::uint32_t processed_event_count = 0;
  std::uint32_t active_event_count = 0;
  std::uint32_t touched_reputation_count = 0;
  std::uint32_t touched_relation_count = 0;
  std::uint32_t touched_epistemic_view_count = 0;
  std::uint32_t touched_social_record_count = 0;
  std::uint32_t touched_confrontation_count = 0;
  std::uint32_t direct_index_probe_count = 0;
  std::uint32_t validation_index_probe_count = 0;
  std::uint32_t validation_item_count = 0;
  std::uint32_t dependency_edge_count = 0;
  std::uint32_t emitted_effect_count = 0;
  std::uint64_t radix_sort_work_units = 0;
  std::uint64_t preflight_work_units = 0;
  std::uint64_t candidate_work_units = 0;
  std::uint64_t linear_work_units = 0;
  std::uint64_t linear_work_bound = 0;
  bool linear_bound_satisfied = false;
  std::uint64_t work_digest = 0;

  friend constexpr bool operator==(const ConsequenceWorkReceipt &,
                                   const ConsequenceWorkReceipt &) = default;
};

constexpr std::size_t kRelationPageSize = 16U;

struct RelationPageCursor final {
  std::uint64_t state_head = 0;
  std::uint32_t offset = 0;

  friend constexpr bool operator==(const RelationPageCursor &,
                                   const RelationPageCursor &) = default;
};

struct IndividualReputationPage final {
  std::array<IndividualReputation, kRelationPageSize> values{};
  std::size_t count = 0;
  bool has_more = false;
  RelationPageCursor next{};
};

struct FactionRelationPage final {
  std::array<FactionRelation, kRelationPageSize> values{};
  std::size_t count = 0;
  bool has_more = false;
  RelationPageCursor next{};
};

struct ConsequenceState final {
  std::uint32_t version = kKarmaFactionConsequenceVersion;
  std::uint64_t genesis_head = 0;
  std::uint64_t content_head = 0;
  std::uint64_t current_tick = 0;
  FictionalIdentityCatalog catalog{};
  std::array<ConsequenceEvent, kMaxConsequenceEvents> ledger{};
  std::size_t event_count = 0;
  std::array<IndividualReputation, kMaxIndividualReputations> reputations{};
  std::size_t reputation_count = 0;
  std::array<FactionRelation, kMaxFactionRelations> faction_relations{};
  std::size_t faction_relation_count = 0;
  std::array<CoalitionLink, kMaxCoalitionLinks> coalitions{};
  std::size_t coalition_count = 0;
  std::array<EpistemicView, kMaxEpistemicViews> epistemic_views{};
  std::size_t epistemic_view_count = 0;
  std::array<SocialRecord, kMaxSocialRecords> social_records{};
  std::size_t social_record_count = 0;
  std::array<ConfrontationRecord, kMaxConfrontationRecords> confrontations{};
  std::size_t confrontation_count = 0;
  ConsequenceWorkReceipt work_receipt{};
  std::uint64_t canonical_head = 0;
  std::uint64_t state_digest = 0;

  // Operational work provenance can legitimately differ across arrival order;
  // it is validated separately and is not canonical universe identity.
  friend constexpr bool operator==(const ConsequenceState &left,
                                   const ConsequenceState &right) {
    return left.version == right.version &&
           left.genesis_head == right.genesis_head &&
           left.content_head == right.content_head &&
           left.current_tick == right.current_tick &&
           left.catalog == right.catalog && left.ledger == right.ledger &&
           left.event_count == right.event_count &&
           left.reputations == right.reputations &&
           left.reputation_count == right.reputation_count &&
           left.faction_relations == right.faction_relations &&
           left.faction_relation_count == right.faction_relation_count &&
           left.coalitions == right.coalitions &&
           left.coalition_count == right.coalition_count &&
           left.epistemic_views == right.epistemic_views &&
           left.epistemic_view_count == right.epistemic_view_count &&
           left.social_records == right.social_records &&
           left.social_record_count == right.social_record_count &&
           left.confrontations == right.confrontations &&
           left.confrontation_count == right.confrontation_count &&
           left.canonical_head == right.canonical_head &&
           left.state_digest == right.state_digest;
  }
};

static_assert(sizeof(ConsequenceState) <= 192U * 1024U,
              "E1 consequence state must remain bounded");

// Hashes are deterministic divergence witnesses, not authentication
// signatures.  A production persistence layer must add an authenticated
// envelope around this proposal.
[[nodiscard]] std::uint64_t compute_consequence_event_digest(
    const ConsequenceEvent &event) noexcept;
// Public deterministic consistency checksum only. It is not an admission
// signature, MAC, authority receipt, or proof that reported work occurred.
[[nodiscard]] std::uint64_t compute_consequence_work_digest(
    const ConsequenceWorkReceipt &receipt) noexcept;

#ifdef LATTICEWAKE_CONSEQUENCE_TEST_ONLY
// Collision-control introspection only; it cannot admit or seal an event.
[[nodiscard]] std::size_t test_only_event_index_bucket_v1(EventId id) noexcept;
[[nodiscard]] std::size_t test_only_evidence_index_bucket_v1(EventId id) noexcept;
#endif

[[nodiscard]] std::uint64_t compute_consequence_state_digest(
    const ConsequenceState &state) noexcept;

[[nodiscard]] ConsequenceStatus initialize_consequence_state(
    std::uint64_t genesis_head, std::uint64_t content_head,
    const FictionalIdentityCatalog &catalog, ConsequenceState &output) noexcept;

[[nodiscard]] ConsequenceStatus validate_consequence_state(
    const ConsequenceState &state) noexcept;

// All mutators use local candidate state and copy-commit only after every
// witness, provenance, capacity, safety, and derived-relation check passes.
[[nodiscard]] ConsequenceStatus append_consequence_event(
    const ConsequenceState &current, const ConsequenceEvent &event,
    ConsequenceState &output) noexcept;

[[nodiscard]] ConsequenceStatus advance_consequence_time(
    const ConsequenceState &current, std::uint64_t new_tick,
    ConsequenceState &output) noexcept;

// Cancellation is an immutable, witnessed tombstone event.  It preserves the
// original evidence for replay while making the target's effects inactive.
[[nodiscard]] ConsequenceStatus cancel_consequence_event(
    const ConsequenceState &current, EventId target_event_id,
    EventId cancellation_event_id, EntityId actor_id,
    std::uint64_t source_head, std::uint64_t tick,
    const std::array<Witness, kMaxWitnessesPerEvent> &witnesses,
    std::size_t witness_count, ConsequenceState &output) noexcept;

// Read-only bounded pages use the sorted sparse relation arrays and a
// continuation cursor bound to canonical_head.  They do not scan or expose
// unused capacity slots.
[[nodiscard]] ConsequenceStatus page_individual_reputations(
    const ConsequenceState &state, EntityId subject_id,
    RelationPageCursor cursor, std::size_t limit,
    IndividualReputationPage &output) noexcept;

[[nodiscard]] ConsequenceStatus page_faction_relations(
    const ConsequenceState &state, FactionId source_faction_id,
    RelationPageCursor cursor, std::size_t limit,
    FactionRelationPage &output) noexcept;

} // namespace latticewake::society::consequence::v1
