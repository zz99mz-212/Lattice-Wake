#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "hpc/lattice_scheduler.hpp"

namespace latticewake::ai::policy {

constexpr std::uint32_t kPolicyContractVersion = 1;
constexpr std::uint32_t kPolicySpirvInterfaceVersion = 1;

// These are bounded observation-page limits for one actor decision, not
// universe, population, or campaign limits. A producer selects a local page
// under the actor's declared perception budget before invoking this policy.
constexpr std::size_t kMaximumObservedEdges = 32;
constexpr std::size_t kMaximumObservedActors = 4;
constexpr std::size_t kMaximumObservedWeather = 1;
constexpr std::size_t kMaximumObservedObjectives = 3;
constexpr std::size_t kMaximumLegalIntents = 16;
constexpr std::size_t kMaximumCanonicalObservationBytes = 4096;
constexpr std::size_t kMaximumCanonicalIntentBytes = 128;
constexpr std::size_t kMaximumCanonicalReceiptBytes = 256;
constexpr std::uint32_t kMaximumLogicalWorkers = 4;
constexpr std::uint64_t kScalarScratchBytes = 8192;

enum class PolicyIdentity : std::uint8_t {
  PathfinderRouteWarden = 1,
  TrailseekerEchoHunter,
  VesperAnchorRival,
  AnchorColossusGardenSentinel,
};

enum class ActorRole : std::uint8_t {
  AlliedChampion = 1,
  TrailseekerGhost,
  EnemyChampion,
  AnchorBoss,
};

enum class Relation : std::uint8_t {
  Self = 1,
  Allied,
  Hostile,
  Neutral,
};

enum class ObservationAccess : std::uint8_t {
  AdmittedLocal = 1,
  HiddenCanonical = 2,
  PresentationOnly = 3,
};

enum class OcclusionResult : std::uint8_t {
  Clear = 1,
  PartiallyOccluded,
};

enum class WeatherKind : std::uint8_t {
  GlassRain = 1,
  EchoDust,
};

enum class ObjectiveState : std::uint8_t {
  Pending = 1,
  Active,
  Secured,
  Failed,
};

enum class IntentKind : std::uint8_t {
  Wait = 1,
  TraverseObservedEdge,
  InvokeRoutePulse,
  ApplyCausalBandage,
  StrikeObservedActor,
  TrackObservedTrail,
  DenyObservedSeam,
  GuardObservedObjective,
  TelegraphAnchorStrike,
  RetreatObservedEdge,
};

enum class IntentTarget : std::uint8_t {
  None = 0,
  Edge,
  Actor,
  Objective,
};

enum EdgeFlags : std::uint16_t {
  EdgeTraversable = 1U << 0U,
  EdgeTrailEvidence = 1U << 1U,
  EdgeSeam = 1U << 2U,
  EdgeDefensible = 1U << 3U,
  EdgeObjectiveRoute = 1U << 4U,
  EdgeReturnRoute = 1U << 5U,
};

enum ActorFlags : std::uint16_t {
  ActorDefeated = 1U << 0U,
  ActorBleeding = 1U << 1U,
  ActorTelegraphVisible = 1U << 2U,
};

struct StableActorId final {
  std::uint64_t universe_generation = 0;
  std::uint64_t spawn_serial = 0;

  [[nodiscard]] constexpr bool
  operator==(const StableActorId &) const noexcept = default;
};

struct ObservationHeads final {
  std::uint64_t universe_tick = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t actor_head = 0;
  std::uint64_t weather_head = 0;
  std::uint64_t objective_head = 0;
  std::uint64_t ruleset_head = 0;

  [[nodiscard]] constexpr bool
  operator==(const ObservationHeads &) const noexcept = default;
};

// Every record carries causal measurement provenance. source_tick may precede
// delivery_tick, but neither may be in the observation head's future. Age is
// pinned explicitly so a policy cannot reinterpret stale evidence as current.
struct ObservationProof final {
  std::uint64_t instrument_id = 0;
  std::uint64_t source_tick = 0;
  std::uint64_t delivery_tick = 0;
  std::uint64_t frame_id = 0;
  std::uint64_t source_state_digest = 0;
  std::uint32_t horizon_units = 0;
  std::uint32_t precision_units = 0;
  std::uint32_t uncertainty_units = 0;
  std::uint32_t age_ticks = 0;
  ObservationAccess access = ObservationAccess::AdmittedLocal;
  OcclusionResult occlusion = OcclusionResult::Clear;

  [[nodiscard]] constexpr bool
  operator==(const ObservationProof &) const noexcept = default;
};

struct ObservedEdge final {
  std::uint64_t edge_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  std::uint32_t traversal_cost_units = 0;
  std::uint32_t hazard_units = 0;
  std::uint32_t evidence_age_ticks = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint16_t flags = 0;
  ObservationProof proof{};

  [[nodiscard]] constexpr bool
  operator==(const ObservedEdge &) const noexcept = default;
};

struct ObservedActor final {
  StableActorId actor{};
  ActorRole role = ActorRole::AlliedChampion;
  Relation relation = Relation::Neutral;
  std::uint64_t node_id = 0;
  std::int32_t vitality_milliunits = 0;
  std::int32_t maximum_vitality_milliunits = 0;
  std::int32_t stability_milliunits = 0;
  std::uint32_t threat_units = 0;
  std::uint16_t flags = 0;
  ObservationProof proof{};

  [[nodiscard]] constexpr bool
  operator==(const ObservedActor &) const noexcept = default;
};

struct ObservedWeather final {
  std::uint64_t event_id = 0;
  WeatherKind kind = WeatherKind::GlassRain;
  std::uint64_t region_id = 0;
  std::uint32_t remaining_ticks = 0;
  std::uint32_t intensity_units = 0;
  ObservationProof proof{};

  [[nodiscard]] constexpr bool
  operator==(const ObservedWeather &) const noexcept = default;
};

struct ObservedObjective final {
  std::uint64_t objective_id = 0;
  ObjectiveState state = ObjectiveState::Pending;
  std::uint64_t node_id = 0;
  std::uint32_t priority_units = 0;
  ObservationProof proof{};

  [[nodiscard]] constexpr bool
  operator==(const ObservedObjective &) const noexcept = default;
};

// The catalog is closed: a policy may return only one exact entry supplied by
// command admission. It has neither a callback nor a mutable simulation handle.
struct LegalIntent final {
  std::uint64_t intent_id = 0;
  StableActorId issuer{};
  IntentKind kind = IntentKind::Wait;
  IntentTarget target_kind = IntentTarget::None;
  std::uint64_t target_id = 0;
  std::uint64_t target_generation = 0;
  std::uint32_t semantic_parameter = 0;

  [[nodiscard]] constexpr bool
  operator==(const LegalIntent &) const noexcept = default;
};

struct ObservationPage final {
  ObservationHeads heads{};
  StableActorId observer{};
  PolicyIdentity policy = PolicyIdentity::PathfinderRouteWarden;
  std::uint64_t canonical_seed = 0;
  std::span<const ObservedEdge> edges{};
  std::span<const ObservedActor> actors{};
  std::span<const ObservedWeather> weather{};
  std::span<const ObservedObjective> objectives{};
};

struct PolicyRequest final {
  ObservationPage observation{};
  ObservationHeads expected_heads{};
  std::span<const LegalIntent> legal_intents{};
  // Zero means no deadline. Otherwise a decision at a later observed tick is
  // rejected without consulting observation records.
  std::uint64_t deadline_universe_tick = 0;
  // Work units are records examined. Cancellation is latched only at this
  // deterministic cadence. UINT64_MAX means no cancellation request.
  std::uint64_t work_budget_units = 0;
  std::uint64_t cancel_after_work_units = UINT64_MAX;
  std::uint32_t cancellation_poll_work_units = 1;
  // 1/2/4 are logical scheduling receipts. The scalar reference publishes in
  // canonical order, so this value never changes the selected intent.
  std::uint32_t logical_worker_count = 1;
};

enum class DecisionStatus : std::uint8_t {
  Ready = 0,
  Cancelled,
  DeadlineExpired,
  InvalidRequest,
  MissingIdentity,
  UnknownPolicy,
  ObserverMissing,
  ObserverRoleMismatch,
  CapacityExceeded,
  NotStrictlyOrdered,
  HiddenObservation,
  FutureObservation,
  InvalidObservation,
  InvalidLegalIntent,
  IllegalTarget,
  StaleHead,
  InvalidWorkerCount,
  InvalidBudget,
  BudgetExceeded,
};

struct OperationCounts final {
  std::uint64_t edges_examined = 0;
  std::uint64_t actors_examined = 0;
  std::uint64_t weather_examined = 0;
  std::uint64_t objectives_examined = 0;
  std::uint64_t legal_intents_examined = 0;
  std::uint64_t cancellation_polls = 0;

  [[nodiscard]] constexpr std::uint64_t records_examined() const noexcept {
    return edges_examined + actors_examined + weather_examined +
           objectives_examined + legal_intents_examined;
  }
};

struct DecisionReceipt final {
  DecisionStatus status = DecisionStatus::InvalidRequest;
  PolicyIdentity policy = PolicyIdentity::PathfinderRouteWarden;
  StableActorId observer{};
  ObservationHeads heads{};
  std::uint64_t observation_digest = 0;
  std::uint64_t legal_catalog_digest = 0;
  std::uint64_t intent_digest = 0;
  std::uint64_t decision_seed = 0;
  std::uint64_t winning_tie_break = 0;
  std::uint64_t maximum_operation_count = 0;
  std::uint32_t logical_worker_count = 0;
  LegalIntent intent{};
  bool scalar_cpu_reference = false;
  bool legal_catalog_member = false;
  OperationCounts operations{};
};

struct PolicyDescriptor final {
  PolicyIdentity identity = PolicyIdentity::PathfinderRouteWarden;
  ActorRole required_role = ActorRole::AlliedChampion;
  std::string_view content_id{};
  std::string_view tactical_identity{};
};

[[nodiscard]] PolicyDescriptor
describe_policy(PolicyIdentity identity) noexcept;

// Exact integer CPU reference. Input spans are read-only and the only output
// is an intent candidate plus receipt. Canonical state can change only when a
// separate simulation command boundary validates and applies that candidate.
[[nodiscard]] DecisionReceipt
decide_scalar(const PolicyRequest &request) noexcept;

enum class EncodingStatus : std::uint8_t {
  Ready = 0,
  InvalidValue,
  CapacityExceeded,
  BufferTooSmall,
};

struct EncodingReceipt final {
  EncodingStatus status = EncodingStatus::InvalidValue;
  std::size_t bytes_written = 0;
  std::uint64_t digest = 0;
};

// The encoders write packed little-endian semantic fields (never C++ object
// bytes). Invalid/capacity failures leave the caller's buffer unchanged.
[[nodiscard]] EncodingReceipt
encode_observation_le(const ObservationPage &observation,
                      std::span<std::byte> output) noexcept;
[[nodiscard]] EncodingReceipt
encode_intent_le(const LegalIntent &intent,
                 std::span<std::byte> output) noexcept;
[[nodiscard]] EncodingReceipt
encode_decision_receipt_le(const DecisionReceipt &receipt,
                           std::span<std::byte> output) noexcept;

struct PolicyJobRequest final {
  hpc::JobId job_id = 0;
  std::uint64_t submission_sequence = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t deadline_universe_tick = 0;
  std::array<hpc::ExecutorRef, hpc::kMaximumCandidates> candidates{};
  std::uint8_t candidate_count = 0;
  hpc::ExecutorRef scalar_fallback{};
};

enum class PolicyJobStatus : std::uint8_t {
  Ready = 0,
  InvalidRequest,
  CapacityExceeded,
  MissingCpuFallback,
};

struct PolicyJobPlan final {
  PolicyJobStatus status = PolicyJobStatus::InvalidRequest;
  hpc::JobDescriptor descriptor{};
  std::uint64_t maximum_operation_count = 0;
};

[[nodiscard]] PolicyJobPlan
make_policy_job_plan(const PolicyRequest &policy_request,
                     const PolicyJobRequest &job_request) noexcept;

// Metadata-only future accelerator gate. Passing it does not load or dispatch
// a shader and is not evidence that this repository has a SPIR-V AI path.
struct SpirvPolicyModuleMetadata final {
  std::uint32_t interface_version = kPolicySpirvInterfaceVersion;
  std::uint32_t policy_contract_version = kPolicyContractVersion;
  std::uint32_t scheduler_contract_version = hpc::kSchedulerContractVersion;
  std::uint64_t module_digest = 0;
  std::uint64_t interface_digest = 0;
  std::uint64_t device_capability_digest = 0;
  std::uint64_t driver_version_digest = 0;
  std::uint64_t scalar_reference_digest = 0;
  std::uint64_t parity_evidence_digest = 0;
  std::uint64_t measurement_digest = 0;
  std::uint64_t compile_warmup_ns = 0;
  std::uint64_t upload_ns = 0;
  std::uint64_t dispatch_ns = 0;
  std::uint64_t synchronization_ns = 0;
  std::uint64_t readback_ns = 0;
  std::uint64_t total_path_p95_ns = 0;
  std::uint64_t scalar_path_p95_ns = 0;
  std::uint64_t peak_device_bytes = 0;
  std::uint32_t spirv_version = 0;
  std::uint32_t local_size_x = 0;
  std::uint32_t maximum_edges = 0;
  std::uint32_t maximum_actors = 0;
  std::uint32_t maximum_legal_intents = 0;
  bool module_present = false;
  bool portable_integer_kernel = false;
  bool bounds_checked = false;
  bool admitted_observations_only = false;
  bool legal_intent_output_only = false;
  bool deterministic_tie_break = false;
  bool worker_count_parity_tested = false;
  bool device_loss_cpu_fallback_tested = false;
};

enum class SpirvPolicyStatus : std::uint8_t {
  MetadataAdmissible = 0,
  UnsupportedContract,
  MissingModule,
  CapabilityOnly,
  CapacityExceeded,
  MissingParity,
  MissingMeasurement,
  MissingCpuFallback,
  NoMeasuredBenefit,
};

[[nodiscard]] SpirvPolicyStatus validate_spirv_policy_candidate(
    const SpirvPolicyModuleMetadata &metadata,
    std::uint64_t expected_scalar_reference_digest,
    std::size_t observed_edge_count, std::size_t observed_actor_count,
    std::size_t legal_intent_count, hpc::ExecutorRef scalar_fallback) noexcept;

} // namespace latticewake::ai::policy
