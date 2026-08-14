#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

#include "training/selfplay/training_factory.hpp"

namespace {

using namespace latticewake::training::selfplay;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

FactoryConfig config(std::uint32_t maximum_records = 32) {
  FactoryConfig value{};
  value.master_seed = 991;
  value.dataset_contract_digest = 992;
  value.maximum_records = maximum_records;
  value.chunk_records = maximum_records < 4U ? maximum_records : 4U;
  value.maximum_retained_bytes = 16U * 1024U * 1024U;
  value.maximum_work_units = 100000;
  return value;
}

TrajectoryRecord record(std::uint64_t episode, std::uint64_t seed,
                        std::uint32_t sequence = 0) {
  TrajectoryRecord value{};
  value.episode_id = episode;
  value.episode_seed = seed;
  value.tick = 100U + sequence;
  value.sequence_in_episode = sequence;
  value.identity =
      current_identity(latticewake::ai::policy::PolicyIdentity::PathfinderRouteWarden);
  value.curriculum = {
      .dimension_count = 4,
      .active_axis_mask = 0xFU,
      .boundary = BoundaryKind::Mixed,
      .team_size = 2,
      .adversarial_flags = RareLegalIntent | ClimateExtreme,
      .world_identity_digest = 1000U + episode,
      .world_law_digest = 2001,
      .climate_manifest_digest = 2002,
      .ability_kit_digest = 2003,
      .difficulty = {.observation_horizon_units = 20,
                     .decision_cadence_ticks = 2,
                     .planning_depth = 3,
                     .coordination_units = 500,
                     .player_skill_cohort = 4},
  };
  value.provenance = {
      .source_artifact_digest = 3000U + episode,
      .source_license_digest = 3001,
      .generator_build_digest = 3002,
      .replay_verifier_digest = 3003,
      .privacy_policy_digest = 0,
      .consent_receipt_digest = 0,
      .license_class = LicenseClass::ProjectGenerated,
      .rights_cleared = true,
      .private_player_data = false,
      .network_source = false,
      .poison_scan_passed = true,
  };
  value.authority = {
      .replay_schema_version = 1,
      .observation_schema_version = 1,
      .intent_schema_version = 1,
      .replay_digest = 4000U + episode,
      .observation_digest = 4100U + sequence,
      .canonical_checkpoint_digest = 4200U + sequence,
      .legal_catalog_digest = 4300U + sequence,
      .observation_bytes = 512,
      .observed_record_count = 8,
      .replay_verified = true,
      .checkpoint_verified = true,
      .admitted_local_only = true,
      .future_state_absent = true,
      .hidden_state_absent = true,
      .secret_rng_absent = true,
      .presentation_data_absent = true,
  };
  value.legal_intents[0] = {10, 5001};
  value.legal_intents[1] = {20, 5002};
  value.legal_intent_count = 2;
  value.selected_legal_intent = 1;
  value.reward_contract_digest = 6001;
  value.reward_microunits = -50;
  value.record_digest = compute_record_digest(value);
  return value;
}

struct Sink final : DatasetTransaction {
  bool reject_begin = false;
  bool reject_write = false;
  bool reject_commit = false;
  bool began = false;
  bool committed = false;
  bool rolled_back = false;
  std::uint32_t expected_chunks = 0;
  std::vector<std::uint64_t> records{};

  bool begin(const EvaluationReceipt &, std::uint32_t chunks) noexcept override {
    began = true;
    expected_chunks = chunks;
    return !reject_begin;
  }
  bool write_chunk(std::span<const TrajectoryRecord> values,
                   const ChunkReceipt &receipt) noexcept override {
    if (reject_write || receipt.record_count != values.size()) {
      return false;
    }
    for (const auto &value : values) {
      records.push_back(value.record_digest);
    }
    return true;
  }
  bool commit() noexcept override {
    committed = !reject_commit;
    return committed;
  }
  void rollback() noexcept override {
    rolled_back = true;
    records.clear();
  }
};

void test_identity_pins_and_future_content_is_fail_closed() {
  const std::array policies = {
      latticewake::ai::policy::PolicyIdentity::PathfinderRouteWarden,
      latticewake::ai::policy::PolicyIdentity::TrailseekerEchoHunter,
      latticewake::ai::policy::PolicyIdentity::VesperAnchorRival,
      latticewake::ai::policy::PolicyIdentity::AnchorColossusGardenSentinel,
  };
  for (std::size_t index = 0; index < policies.size(); ++index) {
    auto factory = std::make_unique<TrainingFactory>(config());
    auto value = record(10U + index, 50U + index);
    value.identity = current_identity(policies[index]);
    value.record_digest = compute_record_digest(value);
    expect(factory->ingest(value).status == FactoryStatus::Ready,
           "each current actor identity is accepted by its exact pin");
  }

  auto factory = std::make_unique<TrainingFactory>(config());
  auto future = record(90, 91);
  future.identity = {90001, 3, 90002, ActorClass::Ghost};
  future.record_digest = compute_record_digest(future);
  expect(factory->ingest(future).status == FactoryStatus::UnknownIdentity,
         "arbitrary future content identity cannot enter a promotion dataset");

  const std::array stale_aliases = {
      IdentityPin{[] {
        constexpr std::string_view id = "ghost.trailseeker";
        std::uint64_t digest = UINT64_C(14695981039346656037);
        for (const char value : id) {
          digest ^= static_cast<std::uint8_t>(value);
          digest *= UINT64_C(1099511628211);
        }
        return digest;
      }(), 1, current_identity(
                    latticewake::ai::policy::PolicyIdentity::TrailseekerEchoHunter)
                    .policy_contract_digest,
              ActorClass::Ghost},
      IdentityPin{[] {
        constexpr std::string_view id = "champion.rival.vesper";
        std::uint64_t digest = UINT64_C(14695981039346656037);
        for (const char value : id) {
          digest ^= static_cast<std::uint8_t>(value);
          digest *= UINT64_C(1099511628211);
        }
        return digest;
      }(), 1, current_identity(
                    latticewake::ai::policy::PolicyIdentity::VesperAnchorRival)
                    .policy_contract_digest,
              ActorClass::EnemyChampion},
      IdentityPin{[] {
        constexpr std::string_view id = "boss.anchor-colossus";
        std::uint64_t digest = UINT64_C(14695981039346656037);
        for (const char value : id) {
          digest ^= static_cast<std::uint8_t>(value);
          digest *= UINT64_C(1099511628211);
        }
        return digest;
      }(), 1, current_identity(
                    latticewake::ai::policy::PolicyIdentity::AnchorColossusGardenSentinel)
                    .policy_contract_digest,
              ActorClass::Boss}};
  for (std::size_t index = 0; index < stale_aliases.size(); ++index) {
    auto stale = record(100U + index, 110U + index);
    stale.identity = stale_aliases[index];
    stale.record_digest = compute_record_digest(stale);
    auto stale_factory = std::make_unique<TrainingFactory>(config());
    expect(stale_factory->ingest(stale).status == FactoryStatus::UnknownIdentity,
           "stale Counterfold/Prism/Judge alias cannot launder a current policy");
  }

  auto mismatched = record(92, 93);
  mismatched.identity.content_generation = 2;
  mismatched.record_digest = compute_record_digest(mismatched);
  expect(factory->ingest(mismatched).status == FactoryStatus::UnknownIdentity,
         "known content digest rejects a mismatched generation pin");
}

void test_reproducible_split_dedupe_and_canonical_output() {
  auto first = std::make_unique<TrainingFactory>(config());
  auto second = std::make_unique<TrainingFactory>(config());
  auto a = record(101, 201);
  auto b = record(102, 202);
  auto c = record(103, 203);
  expect(first->ingest(a).status == FactoryStatus::Ready, "first order a");
  expect(first->ingest(b).status == FactoryStatus::Ready, "first order b");
  expect(first->ingest(c).status == FactoryStatus::Ready, "first order c");
  expect(second->ingest(c).status == FactoryStatus::Ready, "second order c");
  expect(second->ingest(a).status == FactoryStatus::Ready, "second order a");
  expect(second->ingest(b).status == FactoryStatus::Ready, "second order b");
  expect(first->ingest(a).status == FactoryStatus::DuplicateRecord,
         "record digest dedupe rejects exact duplicate");
  Sink left;
  Sink right;
  const auto left_receipt = first->finish(left);
  const auto right_receipt = second->finish(right);
  expect(left_receipt.dataset_digest == right_receipt.dataset_digest,
         "dataset digest is independent of episode arrival order");
  expect(left_receipt.split_digests == right_receipt.split_digests,
         "split digests are independent of arrival order");
  expect(left_receipt.provenance_digest == right_receipt.provenance_digest,
         "provenance receipt is independent of arrival order");
  expect(left.records == right.records, "transaction emits canonical record order");
  expect(left_receipt.duplicate_records == 1U,
         "evaluation receipt accounts for rejected duplicate");
  expect(left_receipt.scalar_cpu_reference && left_receipt.holdout_isolated &&
             left_receipt.transaction_committed,
         "receipt identifies CPU baseline and committed holdout isolation");
}

void test_hidden_poison_privacy_and_intent_rejection() {
  auto factory = std::make_unique<TrainingFactory>(config());
  auto hidden = record(201, 301);
  hidden.authority.hidden_state_absent = false;
  hidden.record_digest = compute_record_digest(hidden);
  expect(factory->ingest(hidden).status == FactoryStatus::HiddenStateRejected,
         "hidden canonical state receipt rejects");

  auto poison = record(202, 302);
  poison.provenance.poison_scan_passed = false;
  poison.record_digest = compute_record_digest(poison);
  expect(factory->ingest(poison).status == FactoryStatus::PoisonRejected,
         "failed poison scan rejects");

  auto private_data = record(203, 303);
  private_data.provenance.private_player_data = true;
  private_data.record_digest = compute_record_digest(private_data);
  expect(factory->ingest(private_data).status == FactoryStatus::PrivacyRejected,
         "private player data without consent rejects");
  private_data.provenance.privacy_policy_digest = 7001;
  private_data.provenance.consent_receipt_digest = 7002;
  private_data.record_digest = compute_record_digest(private_data);
  expect(factory->ingest(private_data).status == FactoryStatus::Ready,
         "private data requires pinned policy and consent receipts");

  auto illegal = record(204, 304);
  illegal.legal_intents[1].intent_id = illegal.legal_intents[0].intent_id;
  illegal.record_digest = compute_record_digest(illegal);
  expect(factory->ingest(illegal).status == FactoryStatus::IllegalIntentLabel,
         "non-canonical legal catalog rejects");

  auto smuggled = record(206, 306);
  smuggled.legal_intents[3] = {99, 99};
  smuggled.record_digest = compute_record_digest(smuggled);
  expect(factory->ingest(smuggled).status == FactoryStatus::IllegalIntentLabel,
         "unused legal-label capacity must be canonical zero");

  auto unknown_adversary = record(205, 305);
  unknown_adversary.curriculum.adversarial_flags = UINT32_C(1) << 31U;
  unknown_adversary.record_digest = compute_record_digest(unknown_adversary);
  expect(factory->ingest(unknown_adversary).status == FactoryStatus::InvalidRecord,
         "unknown adversarial curriculum bit rejects");
}

void test_holdout_episode_leakage_and_order() {
  auto cfg = config();
  auto pinned = record(301, 401);
  cfg.holdout_world_digests[0] = pinned.curriculum.world_identity_digest;
  cfg.holdout_world_count = 1;
  auto factory = std::make_unique<TrainingFactory>(cfg);
  const auto held = factory->ingest(pinned);
  expect(held.status == FactoryStatus::Ready && held.split == DatasetSplit::Holdout,
         "pinned world is forced into holdout");

  auto changed_world = record(301, 401, 1);
  changed_world.curriculum.world_identity_digest += 1U;
  changed_world.record_digest = compute_record_digest(changed_world);
  expect(factory->ingest(changed_world).status == FactoryStatus::SplitLeakage,
         "one episode cannot cross from holdout to a hash-derived split");

  auto order_factory = std::make_unique<TrainingFactory>(config());
  auto later = record(302, 402, 4);
  auto gap = record(302, 402, 6);
  expect(order_factory->ingest(later).status == FactoryStatus::Ready,
         "stream may begin at a retained episode offset");
  expect(order_factory->ingest(gap).status == FactoryStatus::EpisodeOrderRejected,
         "episode sequence gaps reject");
  auto corrected = record(302, 402, 5);
  expect(order_factory->ingest(corrected).status == FactoryStatus::Ready,
         "rejected gap does not poison episode or dedupe state");
}

void test_cancellation_resources_and_transaction_rollback() {
  auto empty = std::make_unique<TrainingFactory>(config());
  Sink empty_sink;
  expect(empty->finish(empty_sink).status == FactoryStatus::InvalidRecord &&
             !empty_sink.began,
         "empty dataset cannot be committed");

  auto undersized_config = config();
  undersized_config.maximum_retained_bytes = 1;
  auto undersized = std::make_unique<TrainingFactory>(undersized_config);
  expect(undersized->status() == FactoryStatus::InvalidConfig,
         "configured retained-byte budget must cover fixed factory storage");

  auto cancelled_config = config();
  cancelled_config.cancel_after_work_units = 1;
  cancelled_config.cancellation_poll_work_units = 1;
  auto cancelled = std::make_unique<TrainingFactory>(cancelled_config);
  expect(cancelled->ingest(record(401, 501)).status == FactoryStatus::Cancelled,
         "deterministic work-unit cancellation latches before retention");
  Sink untouched;
  const auto cancelled_receipt = cancelled->finish(untouched);
  expect(cancelled_receipt.status == FactoryStatus::Cancelled && !untouched.began,
         "cancelled factory emits no partial transaction");

  auto capped = std::make_unique<TrainingFactory>(config(1));
  expect(capped->ingest(record(402, 502)).status == FactoryStatus::Ready,
         "first bounded record accepted");
  expect(capped->ingest(record(403, 503)).status == FactoryStatus::ResourceLimit,
         "configured retained-record cap applies backpressure");

  auto rollback_factory = std::make_unique<TrainingFactory>(config());
  expect(rollback_factory->ingest(record(404, 504)).status == FactoryStatus::Ready,
         "rollback fixture accepted");
  Sink rejecting;
  rejecting.reject_write = true;
  const auto rollback_receipt = rollback_factory->finish(rejecting);
  expect(rollback_receipt.status == FactoryStatus::SinkRejected &&
             rejecting.rolled_back && rejecting.records.empty(),
         "sink rejection rolls back all derived chunks");
  expect(rollback_receipt.peak_retained_bytes == rollback_factory->storage_bytes(),
         "resource receipt reports fixed retained storage exactly");
}

void test_scheduler_and_spirv_metadata_gates() {
  TrainingJobRequest request{};
  request.job_id = 81;
  request.submission_sequence = 1;
  request.input_digest = 82;
  request.output_contract_digest = 83;
  request.deadline_tick = 900;
  request.expected_duration_ns = 1000;
  request.record_count = 32;
  request.chunk_records = 8;
  request.retained_bytes = 4096;
  request.input_bytes = 8192;
  request.output_bytes = 4096;
  request.candidates[0] = {latticewake::hpc::ExecutorId::ScalarCpu, 2};
  request.candidate_count = 1;
  request.scalar_fallback = request.candidates[0];
  const auto plan = make_training_job_plan(request);
  expect(plan.status == TrainingJobStatus::Ready &&
             plan.descriptor.workload == latticewake::hpc::WorkloadKind::TrainingOffline &&
             plan.descriptor.output_admission ==
                 latticewake::hpc::OutputAdmission::DerivedConsumer &&
             plan.descriptor.scalar_fallback.id ==
                 latticewake::hpc::ExecutorId::ScalarCpu,
         "offline training job is bounded derived work with scalar fallback");
  request.scalar_fallback = {latticewake::hpc::ExecutorId::SpirvCompute, 1};
  expect(make_training_job_plan(request).status ==
             TrainingJobStatus::MissingCpuFallback,
         "scheduler plan rejects non-CPU fallback");
  request.scalar_fallback = {latticewake::hpc::ExecutorId::ScalarCpu, 2};
  request.candidates[0] = {static_cast<latticewake::hpc::ExecutorId>(0), 1};
  expect(make_training_job_plan(request).status == TrainingJobStatus::InvalidRequest,
         "scheduler plan rejects an unknown executor candidate");

  SpirvTrainingMetadata metadata{};
  metadata.module_present = true;
  metadata.module_digest = 1;
  metadata.interface_digest = 2;
  metadata.spirv_version = 0x00010600U;
  metadata.device_capability_digest = 3;
  metadata.driver_version_digest = 4;
  metadata.integer_deterministic = true;
  metadata.bounds_checked = true;
  metadata.output_order_canonical = true;
  metadata.maximum_records = 64;
  metadata.scalar_reference_digest = 5;
  metadata.parity_receipt_digest = 6;
  metadata.cancellation_receipt_digest = 7;
  metadata.worker_count_parity_tested = true;
  metadata.device_loss_cpu_fallback_tested = true;
  metadata.measurement_receipt_digest = 8;
  metadata.compile_warmup_ns = 10;
  metadata.upload_ns = 10;
  metadata.dispatch_ns = 10;
  metadata.synchronization_ns = 10;
  metadata.readback_ns = 10;
  metadata.total_path_p95_ns = 50;
  metadata.scalar_path_p95_ns = 100;
  metadata.peak_device_bytes = 1024;
  const latticewake::hpc::ExecutorRef scalar{
      latticewake::hpc::ExecutorId::ScalarCpu, 1};
  expect(validate_spirv_training_candidate(metadata, 5, 32, scalar) ==
             SpirvTrainingStatus::MetadataAdmissible,
         "complete SPIR-V receipt is metadata-admissible only");
  metadata.output_order_canonical = false;
  expect(validate_spirv_training_candidate(metadata, 5, 32, scalar) ==
             SpirvTrainingStatus::CapabilityOnly,
         "asynchronous non-canonical output ordering rejects");
  metadata.output_order_canonical = true;
  metadata.total_path_p95_ns = 49;
  expect(validate_spirv_training_candidate(metadata, 5, 32, scalar) ==
             SpirvTrainingStatus::MissingMeasurement,
         "SPIR-V p95 receipt cannot be shorter than measured path components");
}

} // namespace

int main() {
  test_identity_pins_and_future_content_is_fail_closed();
  test_reproducible_split_dedupe_and_canonical_output();
  test_hidden_poison_privacy_and_intent_rejection();
  test_holdout_episode_leakage_and_order();
  test_cancellation_resources_and_transaction_rollback();
  test_scheduler_and_spirv_metadata_gates();
  if (failures == 0) {
    std::cout << "training self-play factory tests passed\n";
  }
  return failures == 0 ? 0 : 1;
}
