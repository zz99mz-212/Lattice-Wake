#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

// E1 proposal and validation boundary only.  These PODs carry copied facts and
// legal-intent candidates.  They have no Simulation handle, allocator, I/O,
// callback, state pointer, command-admission switch, or promotion authority.
namespace latticewake::training::roster::v1 {

constexpr std::uint32_t kContractVersionV1 = 1U;
constexpr std::size_t kMaximumAxesV1 = 12U;
constexpr std::size_t kMaximumFeaturesV1 = 24U;
constexpr std::size_t kMaximumTellsV1 = 4U;
constexpr std::uint16_t kMinimumWorkUnitsV1 = 64U;
constexpr std::uint16_t kMaximumWorkUnitsV1 = 512U;
constexpr double kMaximumModelScoreMagnitudeV1 = 1.0e6;

[[nodiscard]] consteval std::uint64_t semantic_identity_v1(
    const std::string_view value) noexcept {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  for (const char byte : value) {
    hash ^= static_cast<std::uint8_t>(byte);
    hash *= UINT64_C(1099511628211);
  }
  return hash;
}

constexpr std::uint64_t kCounterfoldActorIdentityV1 =
    semantic_identity_v1("actor.counterfold");
constexpr std::uint64_t kTrailseekerActorIdentityV1 =
    semantic_identity_v1("actor.trailseeker");
// These are source-known migration labels, never actor identities.  A future
// catalog consumer must supply the admitted canonical actor pin, not resolve or
// mint aliases inside training/inference.
constexpr std::uint64_t kLegacyGhostCounterfoldAliasV1 =
    semantic_identity_v1("ghost.counterfold");
constexpr std::uint64_t kLegacyGhostTrailseekerAliasV1 =
    semantic_identity_v1("ghost.trailseeker");

enum class RosterRoleV1 : std::uint8_t {
  WayfarerChampion = 1U,
  AlliedChampion,
  Echo,
  OrdinaryEnemy,
  EnemyChampion,
  Boss,
  BossComponent,
};

enum class IntentV1 : std::uint8_t {
  Hold = 0U,
  Move,
  Q,
  W,
  E,
  R,
  D,
  F,
  Support,
  Pressure,
  Counter,
  Retreat,
  EchoMorph,
  BossTelegraph,
  BossCommit,
  Count,
};

constexpr std::size_t kIntentCountV1 =
    static_cast<std::size_t>(IntentV1::Count);
using IntentMaskV1 = std::uint32_t;

[[nodiscard]] constexpr IntentMaskV1 intent_bit_v1(const IntentV1 intent) noexcept {
  const auto value = static_cast<std::uint8_t>(intent);
  return value < static_cast<std::uint8_t>(IntentV1::Count)
             ? (UINT32_C(1) << value)
             : 0U;
}

enum AbilitySlotBitsV1 : std::uint8_t {
  SlotQ = UINT8_C(1) << 0U,
  SlotW = UINT8_C(1) << 1U,
  SlotE = UINT8_C(1) << 2U,
  SlotR = UINT8_C(1) << 3U,
  SlotD = UINT8_C(1) << 4U,
  SlotF = UINT8_C(1) << 5U,
};
constexpr std::uint8_t kAllAbilitySlotBitsV1 =
    SlotQ | SlotW | SlotE | SlotR | SlotD | SlotF;

enum TellModalityBitsV1 : std::uint8_t {
  TellVisual = UINT8_C(1) << 0U,
  TellAudio = UINT8_C(1) << 1U,
  TellText = UINT8_C(1) << 2U,
  TellHaptic = UINT8_C(1) << 3U,
  TellPattern = UINT8_C(1) << 4U,
};
constexpr std::uint8_t kAllTellModalityBitsV1 =
    TellVisual | TellAudio | TellText | TellHaptic | TellPattern;

enum class TellSemanticV1 : std::uint8_t {
  ActionCommitment = 1U,
  CounterWindow,
  RecoveryRoute,
  BossPhase,
};

enum class FeatureSemanticV1 : std::uint8_t {
  Unused = 0U,
  ActorHealth,
  VisibleThreatDistance,
  ResourcePressure,
  Cooldown,
  VisibleTeamSignal,
  ObservedRouteCost,
  ObservedBoundaryState,
  // Explicit poison values exist only so a bounded producer cannot relabel
  // forbidden facts as ordinary numeric features.
  TrainingLabel,
  FutureIntent,
  HiddenCanonicalState,
  SecretRng,
  PresentationOnly,
};

enum class BossPhaseV1 : std::uint8_t {
  None = 0U,
  Telegraph,
  Commit,
  Retired,
};

enum class ProposalSourceV1 : std::uint8_t { Model = 1U, DeterministicFallback };

struct IdentityPinsV1 final {
  std::uint64_t actor_identity = 0U;
  std::uint64_t content_identity = 0U;
  std::uint64_t doctrine_identity = 0U;
  std::uint64_t faction_identity = 0U;
  std::uint64_t embodiment_identity = 0U;
  std::uint32_t content_generation = 0U;
  RosterRoleV1 role = RosterRoleV1::WayfarerChampion;
  std::array<std::uint8_t, 3U> reserved{};
  friend constexpr bool operator==(const IdentityPinsV1&,
                                   const IdentityPinsV1&) = default;
};

struct AuthorityHashesV1 final {
  std::uint64_t replay_hash = 0U;
  std::uint64_t state_hash = 0U;
  std::uint64_t configuration_hash = 0U;
  std::uint64_t law_hash = 0U;
  std::uint64_t catalog_hash = 0U;
  std::uint64_t replay_tick = 0U;
  std::uint64_t state_tick = 0U;
  friend constexpr bool operator==(const AuthorityHashesV1&,
                                   const AuthorityHashesV1&) = default;
};

struct ObservationFeatureV1 final {
  std::int64_t value = 0;
  FeatureSemanticV1 semantic = FeatureSemanticV1::Unused;
  std::uint8_t index = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

struct AccessibilityTellV1 final {
  std::uint64_t tell_identity = 0U;
  std::uint64_t counter_identity = 0U;
  std::uint64_t recovery_identity = 0U;
  std::uint64_t window_open_tick = 0U;
  std::uint64_t window_close_tick = 0U;
  TellSemanticV1 semantic = TellSemanticV1::ActionCommitment;
  std::uint8_t modality_mask = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

struct BossComponentPhaseV1 final {
  std::uint64_t parent_identity = 0U;
  std::uint64_t component_identity = 0U;
  std::uint64_t phase_head = 0U;
  std::uint32_t phase_generation = 0U;
  BossPhaseV1 phase = BossPhaseV1::None;
  std::uint8_t component_ordinal = 0U;
  std::uint8_t active = 0U;
  std::uint8_t retired = 0U;
};

struct RosterObservationV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  IdentityPinsV1 identity{};
  std::uint64_t tick = 0U;
  std::uint16_t operational_axis_mask = 0U;
  std::uint16_t observed_axis_mask = 0U;
  IntentMaskV1 legal_intent_mask = 0U;
  std::uint8_t dimension = 0U;
  std::uint8_t available_ability_slots = 0U;
  std::uint8_t feature_count = 0U;
  std::uint8_t tell_count = 0U;
  std::array<std::int64_t, kMaximumAxesV1> axis_values{};
  std::array<ObservationFeatureV1, kMaximumFeaturesV1> features{};
  std::array<AccessibilityTellV1, kMaximumTellsV1> tells{};
  BossComponentPhaseV1 boss_phase{};
};

struct IntentCandidateV1 final {
  IntentV1 selected_intent = IntentV1::Hold;
  std::array<std::int8_t, kMaximumAxesV1> axis_delta{};
};

struct DeterministicFallbackV1 final {
  IdentityPinsV1 identity{};
  std::uint64_t fallback_policy_identity = 0U;
  IntentCandidateV1 candidate{};
};

// Provider, model, backend, hardware and driver receipts are diagnostics only.
// They are deliberately excluded from canonical proposal and training hashes.
struct NonCanonicalExecutionV1 final {
  std::uint64_t model_identity = 0U;
  std::uint64_t provider_identity = 0U;
  std::uint64_t hardware_identity = 0U;
  std::uint64_t backend_identity = 0U;
  std::uint64_t driver_identity = 0U;
};

struct BoundedModelOutputV1 final {
  IntentCandidateV1 candidate{};
  std::array<double, kIntentCountV1> scores{};
  NonCanonicalExecutionV1 execution{};
  std::uint8_t score_count = 0U;
  std::uint8_t available = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

struct InferenceRequestV1 final {
  const RosterObservationV1* observation = nullptr;
  IdentityPinsV1 expected_identity{};
  AuthorityHashesV1 authority{};
  AuthorityHashesV1 expected_authority{};
  DeterministicFallbackV1 fallback{};
  BoundedModelOutputV1 model_output{};
  std::uint64_t decision_tick = 0U;
  std::uint64_t deadline_tick = 0U;
  std::uint16_t work_ceiling = kMinimumWorkUnitsV1;
  std::uint8_t cancellation_requested = 0U;
  std::array<std::uint8_t, 5U> reserved{};
};

struct IntentProposalV1 final {
  IdentityPinsV1 identity{};
  IntentCandidateV1 candidate{};
  std::uint64_t fallback_policy_identity = 0U;
  std::uint64_t canonical_digest = 0U;
  ProposalSourceV1 source = ProposalSourceV1::DeterministicFallback;
  std::array<std::uint8_t, 7U> reserved{};
};

struct InferenceReceiptV1 final {
  bool runtime_authority = false;
  bool used_fallback = false;
  std::array<std::uint8_t, 6U> reserved{};
  std::uint64_t observation_digest = 0U;
  std::uint64_t authority_digest = 0U;
  std::uint64_t canonical_proposal_digest = 0U;
  std::uint64_t noncanonical_execution_digest = 0U;
  std::uint64_t decision_tick = 0U;
  std::uint16_t work_units = 0U;
  std::array<std::uint8_t, 6U> reserved1{};
};

struct InferenceOutputV1 final {
  IntentProposalV1 proposal{};
  InferenceReceiptV1 receipt{};
};

enum class InferenceStatusV1 : std::uint8_t {
  ReadyModel = 0U,
  ReadyFallback,
  Cancelled,
  InvalidRequest,
  WorkBudgetExceeded,
  InvalidObservation,
  IdentityAlias,
  IdentityMismatch,
  CounterfoldTrailseekerMismatch,
  StaleAuthority,
  MissingFallback,
};

enum class LicenseClassV1 : std::uint8_t {
  ProjectGenerated = 1U,
  FirstParty,
  ApprovedThirdParty,
};

struct DatasetProvenanceV1 final {
  std::uint64_t dataset_identity = 0U;
  std::uint64_t source_artifact_hash = 0U;
  std::uint64_t source_license_hash = 0U;
  std::uint64_t generator_build_hash = 0U;
  std::uint64_t replay_verifier_hash = 0U;
  std::uint64_t privacy_policy_hash = 0U;
  std::uint64_t poison_scan_hash = 0U;
  LicenseClassV1 license_class = LicenseClassV1::ProjectGenerated;
  std::uint8_t rights_cleared = 0U;
  std::uint8_t poison_scan_passed = 0U;
  std::uint8_t private_player_data = 0U;
  std::uint8_t consent_present = 0U;
  std::uint8_t network_source = 0U;
  std::array<std::uint8_t, 2U> reserved{};
};

struct IntentLabelV1 final {
  IdentityPinsV1 identity{};
  IntentV1 selected_intent = IntentV1::Hold;
  std::array<std::uint8_t, 7U> reserved{};
  std::uint64_t canonical_label_digest = 0U;
};

struct TrainingRecordV1 final {
  std::uint32_t contract_version = kContractVersionV1;
  std::uint32_t sequence_in_episode = 0U;
  std::uint64_t episode_identity = 0U;
  std::uint64_t deterministic_seed = 0U;
  RosterObservationV1 observation{};
  AuthorityHashesV1 authority{};
  IntentLabelV1 label{};
  DeterministicFallbackV1 fallback{};
  DatasetProvenanceV1 provenance{};
  std::uint64_t reward_policy_hash = 0U;
  std::int64_t reward_microunits = 0;
  std::uint64_t record_digest = 0U;
};

struct TrainingValidationRequestV1 final {
  const TrainingRecordV1* record = nullptr;
  IdentityPinsV1 expected_identity{};
  AuthorityHashesV1 expected_authority{};
  std::uint64_t deadline_tick = 0U;
  std::uint16_t work_ceiling = kMinimumWorkUnitsV1;
  std::uint8_t cancellation_requested = 0U;
  std::array<std::uint8_t, 5U> reserved{};
};

enum class TrainingStatusV1 : std::uint8_t {
  Ready = 0U,
  Cancelled,
  InvalidRequest,
  WorkBudgetExceeded,
  StaleReplayOrState,
  IdentityAlias,
  IdentityMismatch,
  CounterfoldTrailseekerMismatch,
  LabelAliasOrLaundering,
  LabelLeakage,
  IllegalIntent,
  MissingFallback,
  ProvenanceRejected,
  CorruptRecord,
};

struct TrainingValidationReceiptV1 final {
  bool runtime_authority = false;
  bool policy_data_only = true;
  std::array<std::uint8_t, 6U> reserved{};
  std::uint64_t record_digest = 0U;
  std::uint64_t authority_digest = 0U;
  std::uint64_t provenance_digest = 0U;
  std::uint16_t work_units = 0U;
  std::array<std::uint8_t, 6U> reserved1{};
};

enum class DatasetPromotionLevelV1 : std::uint8_t {
  ProvenanceAdmitted = 1U,
  ReproducibleEvaluation,
  MatchedBaseline,
  IntegratedRuntimeJourney,
  ReleaseCandidate,
};

// Thresholds are declared policy data.  Passing this arithmetic gate is not
// evidence that an evaluation, baseline, journey, or release audit occurred.
struct EvaluationThresholdPolicyV1 final {
  std::uint32_t maximum_illegal_intents_ppm = 0U;
  std::uint32_t maximum_observation_leaks = 0U;
  std::uint32_t maximum_deadline_misses_ppm = 1000U;
  std::uint32_t minimum_fallback_success_ppm = 1000000U;
  std::uint32_t minimum_determinism_ppm = 1000000U;
  std::int32_t minimum_tactical_lift_millipercent = 0;
  std::uint64_t maximum_total_path_p95_ns = 0U;
  std::uint64_t maximum_peak_resident_bytes = 0U;
};

struct EvaluationMeasurementsV1 final {
  std::uint64_t measurement_receipt_hash = 0U;
  std::uint64_t evaluation_receipt_hash = 0U;
  std::uint64_t baseline_receipt_hash = 0U;
  std::uint64_t runtime_journey_receipt_hash = 0U;
  std::uint64_t release_audit_receipt_hash = 0U;
  std::uint64_t total_path_p95_ns = 0U;
  std::uint64_t peak_resident_bytes = 0U;
  std::uint32_t evaluated_decisions = 0U;
  std::uint32_t illegal_intents = 0U;
  std::uint32_t observation_leaks = 0U;
  std::uint32_t deadline_misses = 0U;
  std::uint32_t fallback_attempts = 0U;
  std::uint32_t fallback_successes = 0U;
  std::uint32_t deterministic_matches = 0U;
  std::int32_t tactical_lift_millipercent = 0;
};

struct PromotionRequestV1 final {
  DatasetProvenanceV1 provenance{};
  EvaluationThresholdPolicyV1 policy{};
  EvaluationMeasurementsV1 measurements{};
  DatasetPromotionLevelV1 requested_level =
      DatasetPromotionLevelV1::ProvenanceAdmitted;
  std::uint8_t cancellation_requested = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

enum class PromotionStatusV1 : std::uint8_t {
  PolicyEligible = 0U,
  Cancelled,
  InvalidRequest,
  ProvenanceRejected,
  ThresholdNotMet,
  MissingReceiptLevel,
};

struct PromotionReceiptV1 final {
  bool runtime_authority = false;
  bool policy_data_only = true;
  bool external_evidence_verified = false;
  std::array<std::uint8_t, 5U> reserved{};
  DatasetPromotionLevelV1 contract_eligible_level =
      DatasetPromotionLevelV1::ProvenanceAdmitted;
  std::array<std::uint8_t, 7U> reserved1{};
  std::uint64_t provenance_digest = 0U;
  std::uint64_t policy_digest = 0U;
  std::uint64_t submitted_measurement_digest = 0U;
};

[[nodiscard]] std::uint16_t operational_axis_mask_v1(std::uint8_t dimension) noexcept;
[[nodiscard]] std::uint64_t canonical_identity_digest_v1(
    const IdentityPinsV1& identity) noexcept;
[[nodiscard]] std::uint64_t canonical_authority_digest_v1(
    const AuthorityHashesV1& authority) noexcept;
[[nodiscard]] std::uint64_t canonical_observation_digest_v1(
    const RosterObservationV1& observation) noexcept;
[[nodiscard]] std::uint64_t canonical_label_digest_v1(
    const IdentityPinsV1& identity, IntentV1 intent) noexcept;
[[nodiscard]] std::uint64_t canonical_training_record_digest_v1(
    const TrainingRecordV1& record) noexcept;

// Success publishes one copied proposal. Failure leaves output byte-for-byte
// unchanged. A ReadyFallback result is still only a proposal for a future
// Simulation-owned command admission boundary.
[[nodiscard]] InferenceStatusV1 propose_legal_intent_v1(
    const InferenceRequestV1& request, InferenceOutputV1& output) noexcept;

[[nodiscard]] TrainingStatusV1 validate_training_record_v1(
    const TrainingValidationRequestV1& request,
    TrainingValidationReceiptV1& output) noexcept;

[[nodiscard]] PromotionStatusV1 evaluate_promotion_policy_v1(
    const PromotionRequestV1& request, PromotionReceiptV1& output) noexcept;

static_assert(std::is_standard_layout_v<RosterObservationV1>);
static_assert(std::is_trivially_copyable_v<RosterObservationV1>);
static_assert(std::is_trivially_copyable_v<TrainingRecordV1>);
static_assert(std::is_trivially_copyable_v<InferenceOutputV1>);
static_assert(sizeof(RosterObservationV1) <= 2048U);
static_assert(sizeof(TrainingRecordV1) <= 4096U);

}  // namespace latticewake::training::roster::v1
