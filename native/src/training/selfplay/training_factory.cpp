#include "training/selfplay/training_factory.hpp"

#include <algorithm>
#include <bit>
#include <limits>

namespace latticewake::training::selfplay {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint32_t kKnownAdversarialFlags =
    RareLegalIntent | ResourcePressure | OcclusionPressure |
    TeamDisagreement | RetreatTrap | ClimateExtreme;

class Digest final {
public:
  void u8(std::uint8_t value) noexcept {
    value_ ^= value;
    value_ *= kFnvPrime;
  }
  void boolean(bool value) noexcept { u8(value ? 1U : 0U); }
  void u16(std::uint16_t value) noexcept {
    for (unsigned shift = 0; shift < 16; shift += 8) {
      u8(static_cast<std::uint8_t>(value >> shift));
    }
  }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32; shift += 8) {
      u8(static_cast<std::uint8_t>(value >> shift));
    }
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64; shift += 8) {
      u8(static_cast<std::uint8_t>(value >> shift));
    }
  }
  void i64(std::int64_t value) noexcept {
    u64(std::bit_cast<std::uint64_t>(value));
  }
  [[nodiscard]] std::uint64_t value() const noexcept { return value_; }

private:
  std::uint64_t value_ = kFnvOffset;
};

[[nodiscard]] constexpr std::uint64_t mix64(std::uint64_t value) noexcept {
  value += UINT64_C(0x9e3779b97f4a7c15);
  value = (value ^ (value >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27U)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

[[nodiscard]] constexpr std::uint64_t text_digest(const char *text) noexcept {
  std::uint64_t digest = kFnvOffset;
  for (std::size_t index = 0; text[index] != '\0'; ++index) {
    digest ^= static_cast<std::uint8_t>(text[index]);
    digest *= kFnvPrime;
  }
  return digest;
}

constexpr std::uint64_t kPolicyContractDigest = text_digest("ai-policy-v1");
constexpr std::array<std::uint64_t, 4> kCurrentContentDigests = {
    text_digest("champion.pathfinder"), text_digest("ghost.counterfold"),
    text_digest("champion.enemy.prism-herald"),
    text_digest("boss.counterfold.judge")};

[[nodiscard]] constexpr bool valid_actor_class(ActorClass value) noexcept {
  const auto raw = static_cast<std::uint8_t>(value);
  return raw >= static_cast<std::uint8_t>(ActorClass::AlliedChampion) &&
         raw <= static_cast<std::uint8_t>(ActorClass::Boss);
}

[[nodiscard]] constexpr bool valid_boundary(BoundaryKind value) noexcept {
  const auto raw = static_cast<std::uint8_t>(value);
  return raw >= static_cast<std::uint8_t>(BoundaryKind::Closed) &&
         raw <= static_cast<std::uint8_t>(BoundaryKind::Mixed);
}

[[nodiscard]] constexpr bool valid_license(LicenseClass value) noexcept {
  const auto raw = static_cast<std::uint8_t>(value);
  return raw >= static_cast<std::uint8_t>(LicenseClass::ProjectGenerated) &&
         raw <= static_cast<std::uint8_t>(LicenseClass::ApprovedThirdParty);
}

[[nodiscard]] constexpr bool valid_executor(hpc::ExecutorRef value) noexcept {
  const auto raw = static_cast<std::uint8_t>(value.id);
  return raw >= static_cast<std::uint8_t>(hpc::ExecutorId::ScalarCpu) &&
         raw <= static_cast<std::uint8_t>(hpc::ExecutorId::LanTransport) &&
         value.generation != 0U;
}

[[nodiscard]] constexpr bool checked_add(std::uint64_t left,
                                         std::uint64_t right,
                                         std::uint64_t &result) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    return false;
  }
  result = left + right;
  return true;
}

[[nodiscard]] constexpr std::size_t split_index(DatasetSplit split) noexcept {
  return static_cast<std::size_t>(split) - 1U;
}

[[nodiscard]] bool contains(std::span<const std::uint64_t> pins,
                            std::uint64_t value) noexcept {
  return value != 0U && std::find(pins.begin(), pins.end(), value) != pins.end();
}

[[nodiscard]] std::uint64_t record_sort_key(const TrajectoryRecord &record,
                                            DatasetSplit split) noexcept {
  return mix64(record.episode_id ^ std::rotl(record.episode_seed, 13) ^
               (static_cast<std::uint64_t>(record.sequence_in_episode) << 17U) ^
               (static_cast<std::uint64_t>(split) << 61U) ^
               record.record_digest);
}

void digest_identity(Digest &digest, const IdentityPin &identity) noexcept {
  digest.u64(identity.content_id_digest);
  digest.u64(identity.content_generation);
  digest.u64(identity.policy_contract_digest);
  digest.u8(static_cast<std::uint8_t>(identity.actor_class));
}

void digest_curriculum(Digest &digest, const CurriculumPin &curriculum) noexcept {
  digest.u8(curriculum.dimension_count);
  digest.u16(curriculum.active_axis_mask);
  digest.u8(static_cast<std::uint8_t>(curriculum.boundary));
  digest.u32(curriculum.team_size);
  digest.u32(curriculum.adversarial_flags);
  digest.u64(curriculum.world_identity_digest);
  digest.u64(curriculum.world_law_digest);
  digest.u64(curriculum.climate_manifest_digest);
  digest.u64(curriculum.ability_kit_digest);
  digest.u32(curriculum.difficulty.observation_horizon_units);
  digest.u32(curriculum.difficulty.decision_cadence_ticks);
  digest.u32(curriculum.difficulty.planning_depth);
  digest.u32(curriculum.difficulty.coordination_units);
  digest.u32(curriculum.difficulty.player_skill_cohort);
}

void digest_provenance(Digest &digest,
                       const ProvenancePin &provenance) noexcept {
  digest.u64(provenance.source_artifact_digest);
  digest.u64(provenance.source_license_digest);
  digest.u64(provenance.generator_build_digest);
  digest.u64(provenance.replay_verifier_digest);
  digest.u64(provenance.privacy_policy_digest);
  digest.u64(provenance.consent_receipt_digest);
  digest.u8(static_cast<std::uint8_t>(provenance.license_class));
  digest.boolean(provenance.rights_cleared);
  digest.boolean(provenance.private_player_data);
  digest.boolean(provenance.network_source);
  digest.boolean(provenance.poison_scan_passed);
}

void digest_authority(Digest &digest,
                      const AuthorityReceipt &authority) noexcept {
  digest.u32(authority.replay_schema_version);
  digest.u32(authority.observation_schema_version);
  digest.u32(authority.intent_schema_version);
  digest.u64(authority.replay_digest);
  digest.u64(authority.observation_digest);
  digest.u64(authority.canonical_checkpoint_digest);
  digest.u64(authority.legal_catalog_digest);
  digest.u32(authority.observation_bytes);
  digest.u32(authority.observed_record_count);
  digest.boolean(authority.replay_verified);
  digest.boolean(authority.checkpoint_verified);
  digest.boolean(authority.admitted_local_only);
  digest.boolean(authority.future_state_absent);
  digest.boolean(authority.hidden_state_absent);
  digest.boolean(authority.secret_rng_absent);
  digest.boolean(authority.presentation_data_absent);
}

[[nodiscard]] bool current_pin_matches(const IdentityPin &pin) noexcept {
  for (std::uint8_t raw = 1; raw <= 4; ++raw) {
    const auto policy = static_cast<ai::policy::PolicyIdentity>(raw);
    if (current_identity(policy) == pin) return true;
  }
  // Unknown/nonzero identities are not future-compatible by accident.  A
  // promotion record can only use an identity that has an exact local runtime
  // binding and an actor-class pin in this contract revision.
  return false;
}

} // namespace

IdentityPin current_identity(ai::policy::PolicyIdentity identity) noexcept {
  switch (identity) {
  case ai::policy::PolicyIdentity::PathfinderRouteWarden:
    return {kCurrentContentDigests[0], 1, kPolicyContractDigest,
            ActorClass::AlliedChampion};
  case ai::policy::PolicyIdentity::TrailseekerEchoHunter:
    return {kCurrentContentDigests[1], 1, kPolicyContractDigest,
            ActorClass::Ghost};
  case ai::policy::PolicyIdentity::VesperAnchorRival:
    return {kCurrentContentDigests[2], 1, kPolicyContractDigest,
            ActorClass::EnemyChampion};
  case ai::policy::PolicyIdentity::AnchorColossusGardenSentinel:
    return {kCurrentContentDigests[3], 1, kPolicyContractDigest,
            ActorClass::Boss};
  }
  return {};
}

std::uint64_t compute_record_digest(const TrajectoryRecord &record) noexcept {
  Digest digest;
  digest.u32(record.schema_version);
  digest.u64(record.episode_id);
  digest.u64(record.episode_seed);
  digest.u64(record.tick);
  digest.u32(record.sequence_in_episode);
  digest_identity(digest, record.identity);
  digest_curriculum(digest, record.curriculum);
  digest_provenance(digest, record.provenance);
  digest_authority(digest, record.authority);
  digest.u8(record.legal_intent_count);
  digest.u8(record.selected_legal_intent);
  for (std::size_t index = 0; index < record.legal_intent_count &&
                              index < record.legal_intents.size();
       ++index) {
    digest.u64(record.legal_intents[index].intent_id);
    digest.u64(record.legal_intents[index].intent_digest);
  }
  digest.u64(record.reward_contract_digest);
  digest.i64(record.reward_microunits);
  return digest.value();
}

TrainingFactory::TrainingFactory(FactoryConfig config) noexcept
    : config_(config), status_(valid_config() ? FactoryStatus::Ready
                                             : FactoryStatus::InvalidConfig) {}

bool TrainingFactory::valid_config() const noexcept {
  const std::uint32_t weight_sum =
      static_cast<std::uint32_t>(config_.split.training_weight) +
      static_cast<std::uint32_t>(config_.split.validation_weight) +
      static_cast<std::uint32_t>(config_.split.evaluation_weight) +
      static_cast<std::uint32_t>(config_.split.holdout_weight);
  if (config_.master_seed == 0U || config_.dataset_contract_digest == 0U ||
      weight_sum != 10000U || config_.split.training_weight == 0U ||
      config_.split.validation_weight == 0U ||
      config_.split.evaluation_weight == 0U ||
      config_.split.holdout_weight == 0U || config_.maximum_records == 0U ||
      config_.maximum_records > kMaximumRecords || config_.chunk_records == 0U ||
      config_.chunk_records > kMaximumChunkRecords ||
      config_.chunk_records > config_.maximum_records ||
      config_.maximum_work_units == 0U ||
      config_.cancellation_poll_work_units == 0U ||
      config_.holdout_world_count > config_.holdout_world_digests.size() ||
      config_.holdout_source_count > config_.holdout_source_digests.size()) {
    return false;
  }
  const auto retained = static_cast<std::uint64_t>(sizeof(records_)) +
                        sizeof(dedupe_) + sizeof(episodes_);
  if (retained > config_.maximum_retained_bytes) {
    return false;
  }
  for (std::size_t index = 0; index < config_.holdout_world_count; ++index) {
    if (config_.holdout_world_digests[index] == 0U ||
        (index != 0U && config_.holdout_world_digests[index] <=
                            config_.holdout_world_digests[index - 1U])) {
      return false;
    }
  }
  for (std::size_t index = 0; index < config_.holdout_source_count; ++index) {
    if (config_.holdout_source_digests[index] == 0U ||
        (index != 0U && config_.holdout_source_digests[index] <=
                            config_.holdout_source_digests[index - 1U])) {
      return false;
    }
  }
  return true;
}

DatasetSplit TrainingFactory::split_for(std::uint64_t episode_id,
                                        std::uint64_t episode_seed) const noexcept {
  const auto bucket = static_cast<std::uint16_t>(
      mix64(config_.master_seed ^ episode_id ^ std::rotl(episode_seed, 29)) %
      UINT64_C(10000));
  const auto validation_start = config_.split.training_weight;
  const auto evaluation_start = static_cast<std::uint16_t>(
      validation_start + config_.split.validation_weight);
  const auto holdout_start = static_cast<std::uint16_t>(
      evaluation_start + config_.split.evaluation_weight);
  if (bucket < validation_start) {
    return DatasetSplit::Training;
  }
  if (bucket < evaluation_start) {
    return DatasetSplit::Validation;
  }
  if (bucket < holdout_start) {
    return DatasetSplit::Evaluation;
  }
  return DatasetSplit::Holdout;
}

bool TrainingFactory::cancellation_checkpoint(std::uint64_t units) noexcept {
  if (units > std::numeric_limits<std::uint64_t>::max() - work_units_) {
    status_ = FactoryStatus::WorkBudgetExceeded;
    return true;
  }
  const std::uint64_t next = work_units_ + units;
  if (next > config_.maximum_work_units) {
    status_ = FactoryStatus::WorkBudgetExceeded;
    return true;
  }
  if (config_.cancel_after_work_units != UINT64_MAX) {
    const auto cadence = static_cast<std::uint64_t>(
        config_.cancellation_poll_work_units);
    const auto threshold = config_.cancel_after_work_units;
    const auto remainder = threshold % cadence;
    const auto checkpoint =
        remainder == 0U ? threshold : threshold + (cadence - remainder);
    if (checkpoint >= threshold && checkpoint <= next) {
      work_units_ = checkpoint;
      status_ = FactoryStatus::Cancelled;
      return true;
    }
  }
  return false;
}

FactoryStatus TrainingFactory::validate(const TrajectoryRecord &record,
                                        DatasetSplit split,
                                        std::uint64_t &work_units) noexcept {
  work_units = UINT64_C(24) + record.legal_intent_count;
  if (cancellation_checkpoint(work_units)) {
    return status_;
  }
  if (record.schema_version != kTrajectorySchemaVersion || record.episode_id == 0U ||
      record.episode_seed == 0U || record.tick == 0U ||
      record.reward_contract_digest == 0U || record.record_digest == 0U ||
      compute_record_digest(record) != record.record_digest) {
    return FactoryStatus::InvalidRecord;
  }
  const auto &identity = record.identity;
  if (identity.content_id_digest == 0U || identity.content_generation == 0U ||
      identity.policy_contract_digest == 0U ||
      !valid_actor_class(identity.actor_class) || !current_pin_matches(identity)) {
    return FactoryStatus::UnknownIdentity;
  }
  const auto &curriculum = record.curriculum;
  if (curriculum.dimension_count < 4U || curriculum.dimension_count > 12U) {
    return FactoryStatus::InvalidRecord;
  }
  const std::uint16_t allowed_axes = static_cast<std::uint16_t>(
      (UINT32_C(1) << curriculum.dimension_count) - 1U);
  if (curriculum.active_axis_mask == 0U ||
      (curriculum.active_axis_mask & static_cast<std::uint16_t>(~allowed_axes)) != 0U ||
      !valid_boundary(curriculum.boundary) || curriculum.team_size == 0U ||
      curriculum.team_size > 16U ||
      (curriculum.adversarial_flags & ~kKnownAdversarialFlags) != 0U ||
      curriculum.world_identity_digest == 0U || curriculum.world_law_digest == 0U ||
      curriculum.climate_manifest_digest == 0U ||
      curriculum.ability_kit_digest == 0U ||
      curriculum.difficulty.observation_horizon_units == 0U ||
      curriculum.difficulty.decision_cadence_ticks == 0U ||
      curriculum.difficulty.planning_depth == 0U ||
      curriculum.difficulty.coordination_units > 1000U ||
      curriculum.difficulty.player_skill_cohort > 15U) {
    return FactoryStatus::InvalidRecord;
  }
  const auto &authority = record.authority;
  if (authority.replay_schema_version == 0U ||
      authority.observation_schema_version == 0U ||
      authority.intent_schema_version == 0U || authority.replay_digest == 0U ||
      authority.observation_digest == 0U ||
      authority.canonical_checkpoint_digest == 0U ||
      authority.legal_catalog_digest == 0U || !authority.replay_verified ||
      !authority.checkpoint_verified || authority.observation_bytes == 0U ||
      authority.observation_bytes > ai::policy::kMaximumCanonicalObservationBytes ||
      authority.observed_record_count >
          ai::policy::kMaximumObservedEdges +
              ai::policy::kMaximumObservedActors +
              ai::policy::kMaximumObservedWeather +
              ai::policy::kMaximumObservedObjectives) {
    return FactoryStatus::AuthorityRejected;
  }
  if (!authority.admitted_local_only || !authority.future_state_absent ||
      !authority.hidden_state_absent || !authority.secret_rng_absent ||
      !authority.presentation_data_absent) {
    return FactoryStatus::HiddenStateRejected;
  }
  const auto &provenance = record.provenance;
  if (provenance.source_artifact_digest == 0U ||
      provenance.source_license_digest == 0U ||
      provenance.generator_build_digest == 0U ||
      provenance.replay_verifier_digest == 0U ||
      !valid_license(provenance.license_class) || !provenance.rights_cleared ||
      provenance.network_source) {
    return FactoryStatus::ProvenanceRejected;
  }
  if (!provenance.poison_scan_passed) {
    return FactoryStatus::PoisonRejected;
  }
  if (provenance.private_player_data &&
      (provenance.privacy_policy_digest == 0U ||
       provenance.consent_receipt_digest == 0U)) {
    return FactoryStatus::PrivacyRejected;
  }
  if (record.legal_intent_count == 0U ||
      record.legal_intent_count > record.legal_intents.size() ||
      record.selected_legal_intent >= record.legal_intent_count) {
    return FactoryStatus::IllegalIntentLabel;
  }
  std::uint64_t previous_id = 0;
  for (std::size_t index = 0; index < record.legal_intent_count; ++index) {
    const auto &intent = record.legal_intents[index];
    if (intent.intent_id == 0U || intent.intent_digest == 0U ||
        intent.intent_id <= previous_id) {
      return FactoryStatus::IllegalIntentLabel;
    }
    previous_id = intent.intent_id;
  }
  for (std::size_t index = record.legal_intent_count;
       index < record.legal_intents.size(); ++index) {
    if (record.legal_intents[index].intent_id != 0U ||
        record.legal_intents[index].intent_digest != 0U) {
      return FactoryStatus::IllegalIntentLabel;
    }
  }
  const bool pinned_holdout =
      contains(std::span(config_.holdout_world_digests.data(),
                         config_.holdout_world_count),
               curriculum.world_identity_digest) ||
      contains(std::span(config_.holdout_source_digests.data(),
                         config_.holdout_source_count),
               provenance.source_artifact_digest);
  if (pinned_holdout && split != DatasetSplit::Holdout) {
    return FactoryStatus::SplitLeakage;
  }
  return FactoryStatus::Ready;
}

bool TrainingFactory::insert_digest(std::uint64_t digest) noexcept {
  std::size_t slot = static_cast<std::size_t>(mix64(digest) % dedupe_.size());
  for (std::size_t probe = 0; probe < dedupe_.size(); ++probe) {
    auto &entry = dedupe_[(slot + probe) % dedupe_.size()];
    if (entry == digest) {
      return false;
    }
    if (entry == 0U) {
      entry = digest;
      return true;
    }
  }
  return false;
}

bool TrainingFactory::has_digest(std::uint64_t digest) const noexcept {
  const std::size_t slot =
      static_cast<std::size_t>(mix64(digest) % dedupe_.size());
  for (std::size_t probe = 0; probe < dedupe_.size(); ++probe) {
    const auto entry = dedupe_[(slot + probe) % dedupe_.size()];
    if (entry == digest) {
      return true;
    }
    if (entry == 0U) {
      return false;
    }
  }
  return false;
}

FactoryStatus TrainingFactory::update_episode(const TrajectoryRecord &record,
                                              DatasetSplit split) noexcept {
  std::size_t slot =
      static_cast<std::size_t>(mix64(record.episode_id) % episodes_.size());
  for (std::size_t probe = 0; probe < episodes_.size(); ++probe) {
    auto &entry = episodes_[(slot + probe) % episodes_.size()];
    if (!entry.occupied) {
      entry = {record.episode_id,
               record.episode_seed,
               record.authority.replay_digest,
               record.curriculum.world_identity_digest,
               record.identity.content_id_digest,
               record.sequence_in_episode,
               split,
               true};
      return FactoryStatus::Ready;
    }
    if (entry.episode_id == record.episode_id) {
      if (entry.seed != record.episode_seed ||
          entry.replay_digest != record.authority.replay_digest ||
          entry.world_identity_digest != record.curriculum.world_identity_digest ||
          entry.content_id_digest != record.identity.content_id_digest ||
          entry.split != split ||
          record.sequence_in_episode != entry.last_sequence + 1U) {
        return entry.split != split ? FactoryStatus::SplitLeakage
                                    : FactoryStatus::EpisodeOrderRejected;
      }
      entry.last_sequence = record.sequence_in_episode;
      return FactoryStatus::Ready;
    }
  }
  return FactoryStatus::ResourceLimit;
}

RecordReceipt TrainingFactory::ingest(const TrajectoryRecord &record) noexcept {
  RecordReceipt receipt{};
  receipt.record_digest = record.record_digest;
  if (status_ != FactoryStatus::Ready) {
    receipt.status = status_;
    return receipt;
  }
  if (finalized_) {
    receipt.status = FactoryStatus::AlreadyFinalized;
    return receipt;
  }
  if (record_count_ >= config_.maximum_records) {
    ++rejected_records_;
    receipt.status = FactoryStatus::ResourceLimit;
    return receipt;
  }
  DatasetSplit split = split_for(record.episode_id, record.episode_seed);
  const bool pinned_holdout =
      contains(std::span(config_.holdout_world_digests.data(),
                         config_.holdout_world_count),
               record.curriculum.world_identity_digest) ||
      contains(std::span(config_.holdout_source_digests.data(),
                         config_.holdout_source_count),
               record.provenance.source_artifact_digest);
  if (pinned_holdout) {
    split = DatasetSplit::Holdout;
  }
  receipt.split = split;
  std::uint64_t units = 0;
  const auto validation = validate(record, split, units);
  receipt.work_units = units;
  if (validation != FactoryStatus::Cancelled &&
      validation != FactoryStatus::WorkBudgetExceeded) {
    work_units_ += units;
  }
  if (validation != FactoryStatus::Ready) {
    if (validation != FactoryStatus::Cancelled &&
        validation != FactoryStatus::WorkBudgetExceeded) {
      ++rejected_records_;
    }
    receipt.status = validation;
    return receipt;
  }
  if (has_digest(record.record_digest)) {
    ++duplicate_records_;
    ++rejected_records_;
    receipt.status = FactoryStatus::DuplicateRecord;
    return receipt;
  }
  const auto episode = update_episode(record, split);
  if (episode != FactoryStatus::Ready) {
    ++rejected_records_;
    receipt.status = episode;
    return receipt;
  }
  if (!insert_digest(record.record_digest)) {
    ++rejected_records_;
    receipt.status = FactoryStatus::ResourceLimit;
    return receipt;
  }
  records_[record_count_] = {record, split, record_sort_key(record, split)};
  ++record_count_;
  ++accepted_by_split_[split_index(split)];
  receipt.status = FactoryStatus::Ready;
  return receipt;
}

EvaluationReceipt TrainingFactory::make_receipt() const noexcept {
  EvaluationReceipt receipt{};
  receipt.status = status_;
  receipt.master_seed = config_.master_seed;
  receipt.dataset_contract_digest = config_.dataset_contract_digest;
  receipt.provenance_digest = provenance_digest_;
  receipt.accepted_by_split = accepted_by_split_;
  receipt.split_digests = split_digests_;
  receipt.rejected_records = rejected_records_;
  receipt.duplicate_records = duplicate_records_;
  receipt.work_units = work_units_;
  receipt.peak_retained_bytes = storage_bytes();
  receipt.scalar_cpu_reference = true;
  Digest holdout;
  holdout.u64(config_.master_seed);
  for (std::size_t index = 0; index < config_.holdout_world_count; ++index) {
    holdout.u64(config_.holdout_world_digests[index]);
  }
  for (std::size_t index = 0; index < config_.holdout_source_count; ++index) {
    holdout.u64(config_.holdout_source_digests[index]);
  }
  receipt.holdout_guard_digest = holdout.value();
  receipt.holdout_isolated = true;
  return receipt;
}

EvaluationReceipt TrainingFactory::finish(DatasetTransaction &sink) noexcept {
  if (finalized_) {
    status_ = FactoryStatus::AlreadyFinalized;
    auto receipt = make_receipt();
    receipt.status = status_;
    return receipt;
  }
  finalized_ = true;
  if (status_ != FactoryStatus::Ready) {
    auto receipt = make_receipt();
    receipt.status = status_;
    return receipt;
  }
  if (record_count_ == 0U) {
    status_ = FactoryStatus::InvalidRecord;
    auto receipt = make_receipt();
    receipt.status = status_;
    return receipt;
  }
  std::sort(records_.begin(), records_.begin() + record_count_,
            [](const StoredRecord &left, const StoredRecord &right) noexcept {
              if (left.split != right.split) {
                return static_cast<std::uint8_t>(left.split) <
                       static_cast<std::uint8_t>(right.split);
              }
              if (left.record.episode_id != right.record.episode_id) {
                return left.record.episode_id < right.record.episode_id;
              }
              if (left.record.sequence_in_episode !=
                  right.record.sequence_in_episode) {
                return left.record.sequence_in_episode <
                       right.record.sequence_in_episode;
              }
              return left.record.record_digest < right.record.record_digest;
            });

  Digest dataset;
  dataset.u32(kTrajectorySchemaVersion);
  dataset.u64(config_.dataset_contract_digest);
  split_digests_ = {};
  provenance_digest_ = 0;
  for (std::size_t index = 0; index < record_count_; ++index) {
    dataset.u8(static_cast<std::uint8_t>(records_[index].split));
    dataset.u64(records_[index].record.record_digest);
    Digest split_digest;
    const auto split = split_index(records_[index].split);
    split_digest.u64(split_digests_[split]);
    split_digest.u64(records_[index].record.record_digest);
    split_digests_[split] = split_digest.value();
    Digest provenance;
    provenance.u64(provenance_digest_);
    provenance.u64(records_[index].record.provenance.source_artifact_digest);
    provenance.u64(records_[index].record.provenance.source_license_digest);
    provenance_digest_ = provenance.value();
  }
  auto receipt = make_receipt();
  receipt.status = FactoryStatus::Ready;
  receipt.dataset_digest = dataset.value();
  const auto chunk_count = static_cast<std::uint32_t>(
      (record_count_ + config_.chunk_records - 1U) / config_.chunk_records);
  receipt.emitted_chunks = chunk_count;
  if (!sink.begin(receipt, chunk_count)) {
    sink.rollback();
    status_ = FactoryStatus::SinkRejected;
    receipt.status = status_;
    receipt.transaction_committed = false;
    return receipt;
  }
  for (std::uint32_t chunk = 0; chunk < chunk_count; ++chunk) {
    const auto begin = chunk * config_.chunk_records;
    const auto remaining = record_count_ - begin;
    const auto count = std::min(config_.chunk_records, remaining);
    std::array<TrajectoryRecord, kMaximumChunkRecords> output{};
    Digest chunk_digest;
    for (std::uint32_t offset = 0; offset < count; ++offset) {
      output[offset] = records_[begin + offset].record;
      chunk_digest.u64(output[offset].record_digest);
    }
    ChunkReceipt chunk_receipt{};
    chunk_receipt.chunk_index = chunk;
    chunk_receipt.record_count = count;
    chunk_receipt.first_sort_key = records_[begin].sort_key;
    chunk_receipt.last_sort_key = records_[begin + count - 1U].sort_key;
    chunk_receipt.chunk_digest = chunk_digest.value();
    if (!sink.write_chunk(std::span(output.data(), count), chunk_receipt)) {
      sink.rollback();
      status_ = FactoryStatus::SinkRejected;
      receipt.status = status_;
      receipt.transaction_committed = false;
      return receipt;
    }
  }
  if (!sink.commit()) {
    sink.rollback();
    status_ = FactoryStatus::SinkRejected;
    receipt.status = status_;
    receipt.transaction_committed = false;
    return receipt;
  }
  receipt.transaction_committed = true;
  return receipt;
}

TrainingJobPlan make_training_job_plan(
    const TrainingJobRequest &request) noexcept {
  TrainingJobPlan plan{};
  if (request.job_id == 0U || request.submission_sequence == 0U ||
      request.input_digest == 0U || request.output_contract_digest == 0U ||
      request.expected_duration_ns == 0U || request.record_count == 0U ||
      request.record_count > kMaximumRecords || request.chunk_records == 0U ||
      request.chunk_records > kMaximumChunkRecords ||
      request.chunk_records > request.record_count || request.retained_bytes == 0U ||
      request.input_bytes == 0U || request.output_bytes == 0U ||
      request.output_bytes >
          std::numeric_limits<std::uint64_t>::max() - request.input_bytes ||
      request.candidate_count == 0U ||
      request.candidate_count > request.candidates.size()) {
    plan.status = request.candidate_count > request.candidates.size()
                      ? TrainingJobStatus::CapacityExceeded
                      : TrainingJobStatus::InvalidRequest;
    return plan;
  }
  if (request.scalar_fallback.id != hpc::ExecutorId::ScalarCpu ||
      request.scalar_fallback.generation == 0U) {
    plan.status = TrainingJobStatus::MissingCpuFallback;
    return plan;
  }
  for (std::size_t index = 0; index < request.candidate_count; ++index) {
    if (!valid_executor(request.candidates[index])) {
      plan.status = TrainingJobStatus::InvalidRequest;
      return plan;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      if (request.candidates[index] == request.candidates[prior]) {
        plan.status = TrainingJobStatus::InvalidRequest;
        return plan;
      }
    }
  }
  hpc::ResourceVector resources{};
  resources.set(hpc::ResourceKind::CpuSlots, 1);
  resources.set(hpc::ResourceKind::NativeThreads, 1);
  resources.set(hpc::ResourceKind::FileDescriptors, 2);
  resources.set(hpc::ResourceKind::InputBytes, request.input_bytes);
  resources.set(hpc::ResourceKind::OutputBytes, request.output_bytes);
  resources.set(hpc::ResourceKind::RetainedBytes, request.retained_bytes);
  resources.set(hpc::ResourceKind::IoBytes,
                request.input_bytes + request.output_bytes);
  resources.set(hpc::ResourceKind::IoOperations,
                2U + (request.record_count + request.chunk_records - 1U) /
                          request.chunk_records);
  plan.descriptor = {
      .id = request.job_id,
      .workload = hpc::WorkloadKind::TrainingOffline,
      .service_class = hpc::ServiceClass::Offline,
      .fair_lane = 0,
      .fair_weight = 1,
      .submission_sequence = request.submission_sequence,
      .deadline_tick = request.deadline_tick,
      .expected_duration_ns = request.expected_duration_ns,
      .reproducibility_key = mix64(request.input_digest ^ request.job_id),
      .input_digest = request.input_digest,
      .output_contract_digest = request.output_contract_digest,
      .work_units = request.record_count,
      .maximum_batch_units = request.chunk_records,
      .cancellation_poll_units = request.chunk_records,
      .output_admission = hpc::OutputAdmission::DerivedConsumer,
      .resources = resources,
      .candidates = request.candidates,
      .candidate_count = request.candidate_count,
      .scalar_fallback = request.scalar_fallback,
  };
  plan.status = TrainingJobStatus::Ready;
  return plan;
}

SpirvTrainingStatus validate_spirv_training_candidate(
    const SpirvTrainingMetadata &metadata,
    std::uint64_t expected_scalar_reference_digest,
    std::uint32_t requested_records,
    hpc::ExecutorRef scalar_fallback) noexcept {
  if (metadata.metadata_version != kTrainingSpirvMetadataVersion ||
      metadata.factory_contract_version != kTrainingFactoryContractVersion ||
      metadata.scheduler_contract_version != hpc::kSchedulerContractVersion) {
    return SpirvTrainingStatus::UnsupportedContract;
  }
  if (scalar_fallback.id != hpc::ExecutorId::ScalarCpu ||
      scalar_fallback.generation == 0U) {
    return SpirvTrainingStatus::MissingCpuFallback;
  }
  if (!metadata.module_present || metadata.module_digest == 0U ||
      metadata.interface_digest == 0U || metadata.spirv_version == 0U) {
    return SpirvTrainingStatus::MissingModule;
  }
  if (metadata.device_capability_digest == 0U ||
      metadata.driver_version_digest == 0U || !metadata.integer_deterministic ||
      !metadata.bounds_checked || !metadata.output_order_canonical) {
    return SpirvTrainingStatus::CapabilityOnly;
  }
  if (requested_records == 0U || requested_records > kMaximumRecords ||
      requested_records > metadata.maximum_records) {
    return SpirvTrainingStatus::CapacityExceeded;
  }
  if (expected_scalar_reference_digest == 0U ||
      metadata.scalar_reference_digest != expected_scalar_reference_digest ||
      metadata.parity_receipt_digest == 0U ||
      metadata.cancellation_receipt_digest == 0U ||
      !metadata.worker_count_parity_tested ||
      !metadata.device_loss_cpu_fallback_tested) {
    return SpirvTrainingStatus::MissingParity;
  }
  std::uint64_t component_total = metadata.compile_warmup_ns;
  if (metadata.measurement_receipt_digest == 0U ||
      metadata.compile_warmup_ns == 0U || metadata.upload_ns == 0U ||
      metadata.dispatch_ns == 0U || metadata.synchronization_ns == 0U ||
      metadata.readback_ns == 0U || metadata.total_path_p95_ns == 0U ||
      metadata.scalar_path_p95_ns == 0U || metadata.peak_device_bytes == 0U ||
      !checked_add(component_total, metadata.upload_ns, component_total) ||
      !checked_add(component_total, metadata.dispatch_ns, component_total) ||
      !checked_add(component_total, metadata.synchronization_ns,
                   component_total) ||
      !checked_add(component_total, metadata.readback_ns, component_total) ||
      metadata.total_path_p95_ns < component_total) {
    return SpirvTrainingStatus::MissingMeasurement;
  }
  if (metadata.total_path_p95_ns >= metadata.scalar_path_p95_ns) {
    return SpirvTrainingStatus::NoMeasuredBenefit;
  }
  return SpirvTrainingStatus::MetadataAdmissible;
}

} // namespace latticewake::training::selfplay
