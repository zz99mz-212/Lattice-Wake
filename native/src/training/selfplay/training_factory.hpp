#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ai/policy/policy.hpp"
#include "hpc/lattice_scheduler.hpp"

namespace latticewake::training::selfplay {

constexpr std::uint32_t kTrajectorySchemaVersion = 1;
constexpr std::uint32_t kTrainingFactoryContractVersion = 1;
constexpr std::uint32_t kTrainingSpirvMetadataVersion = 1;
constexpr std::size_t kMaximumRecords = 4096;
constexpr std::size_t kMaximumChunkRecords = 64;
constexpr std::size_t kMaximumLegalIntentLabels =
    ai::policy::kMaximumLegalIntents;
constexpr std::size_t kDedupeSlotCount = 8192;
constexpr std::size_t kEpisodeSlotCount = 8192;
constexpr std::size_t kMaximumHoldoutPins = 64;

enum class ActorClass : std::uint8_t {
  AlliedChampion = 1,
  Ghost,
  EnemyChampion,
  Boss,
};

// A content-addressed identity is accepted by the promotion gate only when it
// is one of the exact, currently admitted D4 runtime/content pins returned by
// current_identity.  The pin is intentionally not an open-ended "non-zero
// means known" envelope: a future actor or policy needs an explicit contract
// revision and a new admission table entry before its records can be promoted.
// This keeps policy-enum aliases and stale catalog names from laundering a
// trajectory into an existing actor class.
struct IdentityPin final {
  std::uint64_t content_id_digest = 0;
  std::uint64_t content_generation = 0;
  std::uint64_t policy_contract_digest = 0;
  ActorClass actor_class = ActorClass::AlliedChampion;

  [[nodiscard]] constexpr bool
  operator==(const IdentityPin &) const noexcept = default;
};

[[nodiscard]] IdentityPin
current_identity(ai::policy::PolicyIdentity identity) noexcept;

enum class DatasetSplit : std::uint8_t {
  Training = 1,
  Validation,
  Evaluation,
  Holdout,
};

enum class BoundaryKind : std::uint8_t {
  Closed = 1,
  Portal,
  Seam,
  Mixed,
};

enum AdversarialFlags : std::uint32_t {
  AdversarialNone = 0,
  RareLegalIntent = 1U << 0U,
  ResourcePressure = 1U << 1U,
  OcclusionPressure = 1U << 2U,
  TeamDisagreement = 1U << 3U,
  RetreatTrap = 1U << 4U,
  ClimateExtreme = 1U << 5U,
};

struct DifficultyPin final {
  std::uint32_t observation_horizon_units = 0;
  std::uint32_t decision_cadence_ticks = 0;
  std::uint32_t planning_depth = 0;
  std::uint32_t coordination_units = 0;
  std::uint32_t player_skill_cohort = 0;
};

struct CurriculumPin final {
  std::uint8_t dimension_count = 4;
  std::uint16_t active_axis_mask = 0;
  BoundaryKind boundary = BoundaryKind::Closed;
  std::uint32_t team_size = 1;
  std::uint32_t adversarial_flags = AdversarialNone;
  std::uint64_t world_identity_digest = 0;
  std::uint64_t world_law_digest = 0;
  std::uint64_t climate_manifest_digest = 0;
  std::uint64_t ability_kit_digest = 0;
  DifficultyPin difficulty{};
};

enum class LicenseClass : std::uint8_t {
  ProjectGenerated = 1,
  FirstParty,
  ApprovedThirdParty,
};

struct ProvenancePin final {
  std::uint64_t source_artifact_digest = 0;
  std::uint64_t source_license_digest = 0;
  std::uint64_t generator_build_digest = 0;
  std::uint64_t replay_verifier_digest = 0;
  std::uint64_t privacy_policy_digest = 0;
  std::uint64_t consent_receipt_digest = 0;
  LicenseClass license_class = LicenseClass::ProjectGenerated;
  bool rights_cleared = false;
  bool private_player_data = false;
  bool network_source = false;
  bool poison_scan_passed = false;
};

// These booleans are receipts from the immutable replay/observation producer.
// The factory never receives a Simulation pointer and cannot reconstruct or
// mutate canonical state. Zero digests or a failed receipt reject closed.
struct AuthorityReceipt final {
  std::uint32_t replay_schema_version = 0;
  std::uint32_t observation_schema_version = 0;
  std::uint32_t intent_schema_version = 0;
  std::uint64_t replay_digest = 0;
  std::uint64_t observation_digest = 0;
  std::uint64_t canonical_checkpoint_digest = 0;
  std::uint64_t legal_catalog_digest = 0;
  std::uint32_t observation_bytes = 0;
  std::uint32_t observed_record_count = 0;
  bool replay_verified = false;
  bool checkpoint_verified = false;
  bool admitted_local_only = false;
  bool future_state_absent = false;
  bool hidden_state_absent = false;
  bool secret_rng_absent = false;
  bool presentation_data_absent = false;
};

struct LegalIntentLabel final {
  std::uint64_t intent_id = 0;
  std::uint64_t intent_digest = 0;
};

struct TrajectoryRecord final {
  std::uint32_t schema_version = kTrajectorySchemaVersion;
  std::uint64_t episode_id = 0;
  std::uint64_t episode_seed = 0;
  std::uint64_t tick = 0;
  std::uint32_t sequence_in_episode = 0;
  IdentityPin identity{};
  CurriculumPin curriculum{};
  ProvenancePin provenance{};
  AuthorityReceipt authority{};
  std::array<LegalIntentLabel, kMaximumLegalIntentLabels> legal_intents{};
  std::uint8_t legal_intent_count = 0;
  std::uint8_t selected_legal_intent = 0;
  std::uint64_t reward_contract_digest = 0;
  std::int64_t reward_microunits = 0;
  std::uint64_t record_digest = 0;
};

// Semantic FNV-1a digest for corruption/dedupe only; not authentication.
[[nodiscard]] std::uint64_t
compute_record_digest(const TrajectoryRecord &record) noexcept;

struct SplitPolicy final {
  // Ten-thousandths; cumulative order is train, validation, evaluation,
  // holdout and must sum exactly to 10,000.
  std::uint16_t training_weight = 7000;
  std::uint16_t validation_weight = 1500;
  std::uint16_t evaluation_weight = 1000;
  std::uint16_t holdout_weight = 500;
};

struct FactoryConfig final {
  std::uint64_t master_seed = 0;
  std::uint64_t dataset_contract_digest = 0;
  SplitPolicy split{};
  std::uint32_t maximum_records = 1024;
  std::uint32_t chunk_records = 32;
  std::uint64_t maximum_retained_bytes = 8U * 1024U * 1024U;
  std::uint64_t maximum_work_units = 1024U * 1024U;
  std::uint64_t cancel_after_work_units = UINT64_MAX;
  std::uint32_t cancellation_poll_work_units = 1;
  std::array<std::uint64_t, kMaximumHoldoutPins> holdout_world_digests{};
  std::uint8_t holdout_world_count = 0;
  std::array<std::uint64_t, kMaximumHoldoutPins> holdout_source_digests{};
  std::uint8_t holdout_source_count = 0;
};

enum class FactoryStatus : std::uint8_t {
  Ready = 0,
  InvalidConfig,
  InvalidRecord,
  UnknownIdentity,
  AuthorityRejected,
  HiddenStateRejected,
  ProvenanceRejected,
  PoisonRejected,
  PrivacyRejected,
  IllegalIntentLabel,
  DuplicateRecord,
  EpisodeOrderRejected,
  SplitLeakage,
  ResourceLimit,
  WorkBudgetExceeded,
  Cancelled,
  AlreadyFinalized,
  SinkRejected,
};

struct RecordReceipt final {
  FactoryStatus status = FactoryStatus::InvalidRecord;
  DatasetSplit split = DatasetSplit::Training;
  std::uint64_t record_digest = 0;
  std::uint64_t work_units = 0;
};

struct ChunkReceipt final {
  std::uint32_t schema_version = kTrajectorySchemaVersion;
  std::uint32_t chunk_index = 0;
  std::uint32_t record_count = 0;
  std::uint64_t first_sort_key = 0;
  std::uint64_t last_sort_key = 0;
  std::uint64_t chunk_digest = 0;
};

struct EvaluationReceipt final {
  FactoryStatus status = FactoryStatus::InvalidConfig;
  std::uint32_t factory_contract_version = kTrainingFactoryContractVersion;
  std::uint32_t trajectory_schema_version = kTrajectorySchemaVersion;
  std::uint64_t master_seed = 0;
  std::uint64_t dataset_contract_digest = 0;
  std::uint64_t dataset_digest = 0;
  std::uint64_t provenance_digest = 0;
  std::uint64_t holdout_guard_digest = 0;
  std::array<std::uint32_t, 4> accepted_by_split{};
  std::array<std::uint64_t, 4> split_digests{};
  std::uint32_t rejected_records = 0;
  std::uint32_t duplicate_records = 0;
  std::uint64_t work_units = 0;
  std::uint64_t peak_retained_bytes = 0;
  std::uint32_t emitted_chunks = 0;
  bool scalar_cpu_reference = false;
  bool holdout_isolated = false;
  bool transaction_committed = false;
};

// A sink is transactional. begin/write failures are followed by rollback;
// chunks are not authoritative game state and partial output is never promoted.
class DatasetTransaction {
public:
  virtual ~DatasetTransaction() = default;
  [[nodiscard]] virtual bool begin(const EvaluationReceipt &receipt,
                                   std::uint32_t chunk_count) noexcept = 0;
  [[nodiscard]] virtual bool
  write_chunk(std::span<const TrajectoryRecord> records,
              const ChunkReceipt &receipt) noexcept = 0;
  [[nodiscard]] virtual bool commit() noexcept = 0;
  virtual void rollback() noexcept = 0;
};

class TrainingFactory final {
public:
  explicit TrainingFactory(FactoryConfig config) noexcept;

  [[nodiscard]] FactoryStatus status() const noexcept { return status_; }
  [[nodiscard]] RecordReceipt ingest(const TrajectoryRecord &record) noexcept;
  [[nodiscard]] EvaluationReceipt finish(DatasetTransaction &sink) noexcept;
  [[nodiscard]] std::uint32_t accepted_record_count() const noexcept {
    return record_count_;
  }
  [[nodiscard]] std::uint64_t storage_bytes() const noexcept {
    return sizeof(records_) + sizeof(dedupe_) + sizeof(episodes_);
  }

private:
  struct StoredRecord final {
    TrajectoryRecord record{};
    DatasetSplit split = DatasetSplit::Training;
    std::uint64_t sort_key = 0;
  };
  struct EpisodeSlot final {
    std::uint64_t episode_id = 0;
    std::uint64_t seed = 0;
    std::uint64_t replay_digest = 0;
    std::uint64_t world_identity_digest = 0;
    std::uint64_t content_id_digest = 0;
    std::uint32_t last_sequence = 0;
    DatasetSplit split = DatasetSplit::Training;
    bool occupied = false;
  };

  [[nodiscard]] bool valid_config() const noexcept;
  [[nodiscard]] DatasetSplit split_for(std::uint64_t episode_id,
                                       std::uint64_t episode_seed) const noexcept;
  [[nodiscard]] FactoryStatus validate(const TrajectoryRecord &record,
                                       DatasetSplit split,
                                       std::uint64_t &work_units) noexcept;
  [[nodiscard]] bool has_digest(std::uint64_t digest) const noexcept;
  [[nodiscard]] bool insert_digest(std::uint64_t digest) noexcept;
  [[nodiscard]] FactoryStatus update_episode(const TrajectoryRecord &record,
                                             DatasetSplit split) noexcept;
  [[nodiscard]] bool cancellation_checkpoint(std::uint64_t units) noexcept;
  [[nodiscard]] EvaluationReceipt make_receipt() const noexcept;

  FactoryConfig config_{};
  FactoryStatus status_ = FactoryStatus::InvalidConfig;
  std::array<StoredRecord, kMaximumRecords> records_{};
  std::array<std::uint64_t, kDedupeSlotCount> dedupe_{};
  std::array<EpisodeSlot, kEpisodeSlotCount> episodes_{};
  std::array<std::uint32_t, 4> accepted_by_split_{};
  std::array<std::uint64_t, 4> split_digests_{};
  std::uint32_t record_count_ = 0;
  std::uint32_t rejected_records_ = 0;
  std::uint32_t duplicate_records_ = 0;
  std::uint64_t work_units_ = 0;
  std::uint64_t provenance_digest_ = 0;
  bool finalized_ = false;
};

struct TrainingJobRequest final {
  hpc::JobId job_id = 0;
  std::uint64_t submission_sequence = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_contract_digest = 0;
  std::uint64_t deadline_tick = 0;
  std::uint64_t expected_duration_ns = 0;
  std::uint32_t record_count = 0;
  std::uint32_t chunk_records = 0;
  std::uint64_t retained_bytes = 0;
  std::uint64_t input_bytes = 0;
  std::uint64_t output_bytes = 0;
  std::array<hpc::ExecutorRef, hpc::kMaximumCandidates> candidates{};
  std::uint8_t candidate_count = 0;
  hpc::ExecutorRef scalar_fallback{};
};

enum class TrainingJobStatus : std::uint8_t {
  Ready = 0,
  InvalidRequest,
  MissingCpuFallback,
  CapacityExceeded,
};

struct TrainingJobPlan final {
  TrainingJobStatus status = TrainingJobStatus::InvalidRequest;
  hpc::JobDescriptor descriptor{};
};

[[nodiscard]] TrainingJobPlan
make_training_job_plan(const TrainingJobRequest &request) noexcept;

// Metadata gate only. No shader, dispatch, training implementation, or
// performance claim is supplied by this contract.
struct SpirvTrainingMetadata final {
  std::uint32_t metadata_version = kTrainingSpirvMetadataVersion;
  std::uint32_t factory_contract_version = kTrainingFactoryContractVersion;
  std::uint32_t scheduler_contract_version = hpc::kSchedulerContractVersion;
  std::uint32_t spirv_version = 0;
  std::uint64_t module_digest = 0;
  std::uint64_t interface_digest = 0;
  std::uint64_t device_capability_digest = 0;
  std::uint64_t driver_version_digest = 0;
  std::uint64_t scalar_reference_digest = 0;
  std::uint64_t parity_receipt_digest = 0;
  std::uint64_t cancellation_receipt_digest = 0;
  std::uint64_t measurement_receipt_digest = 0;
  std::uint64_t compile_warmup_ns = 0;
  std::uint64_t upload_ns = 0;
  std::uint64_t dispatch_ns = 0;
  std::uint64_t synchronization_ns = 0;
  std::uint64_t readback_ns = 0;
  std::uint64_t total_path_p95_ns = 0;
  std::uint64_t scalar_path_p95_ns = 0;
  std::uint64_t peak_device_bytes = 0;
  std::uint32_t maximum_records = 0;
  bool module_present = false;
  bool integer_deterministic = false;
  bool bounds_checked = false;
  bool output_order_canonical = false;
  bool worker_count_parity_tested = false;
  bool device_loss_cpu_fallback_tested = false;
};

enum class SpirvTrainingStatus : std::uint8_t {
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

[[nodiscard]] SpirvTrainingStatus validate_spirv_training_candidate(
    const SpirvTrainingMetadata &metadata,
    std::uint64_t expected_scalar_reference_digest,
    std::uint32_t requested_records,
    hpc::ExecutorRef scalar_fallback) noexcept;

} // namespace latticewake::training::selfplay
