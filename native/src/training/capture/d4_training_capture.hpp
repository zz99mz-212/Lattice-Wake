#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ai/command_admission/command_admission.hpp"
#include "ai/runtime/d4_runtime_bridge.hpp"
#include "content/catalog/catalog.hpp"
#include "persistence/artifact.hpp"
#include "sim/checkpoint/canonical_state.hpp"
#include "sim/tick/simulation.hpp"
#include "training/selfplay/training_factory.hpp"

namespace latticewake::training::capture {

constexpr std::uint32_t kD4TrainingCaptureContractVersion = 1;
constexpr std::size_t kMaximumCaptureRecords = 4096;
constexpr std::uint64_t kMaximumCaptureRetainedBytes =
    16U * 1024U * 1024U;

// These are receipt identities, not caller assertions. The adapter requires
// every digest and derives the TrainingFactory booleans from successful local
// replay/import/policy/admission verification.
struct CaptureProvenancePins final {
  std::uint64_t source_license_digest = 0;
  std::uint64_t generator_build_digest = 0;
  std::uint64_t replay_verifier_digest = 0;
  std::uint64_t privacy_policy_digest = 0;
  std::uint64_t consent_receipt_digest = 0;
  std::uint64_t poison_scan_receipt_digest = 0;
  selfplay::LicenseClass license_class =
      selfplay::LicenseClass::ProjectGenerated;
};

struct CaptureConfig final {
  std::uint32_t maximum_records = 1024;
  std::uint64_t maximum_retained_bytes = 4U * 1024U * 1024U;
  std::uint64_t maximum_work_units = 8192;
  std::uint64_t cancel_after_work_units = UINT64_MAX;
  std::uint32_t cancellation_poll_work_units = 1;
};

// All views are borrowed for one synchronous capture call. Nothing here is
// retained and no pointer grants canonical mutation authority.
struct D4CaptureStep final {
  const sim::checkpoint::CanonicalBaseState *source_state = nullptr;
  ai::policy::ObservationPage observation{};
  std::span<const ai::policy::LegalIntent> legal_intents{};
  ai::command_admission::CanonicalAdmissionFacts canonical_admission{};
  ai::runtime::RuntimeRequest runtime_request{};
  ai::runtime::RuntimeReceipt runtime_receipt{};
  std::uint64_t reward_contract_digest = 0;
  std::int64_t reward_microunits = 0;
};

struct D4CaptureRequest final {
  std::uint64_t episode_id = 0;
  std::uint64_t episode_seed = 0;
  std::uint32_t first_sequence_in_episode = 0;
  const persistence::Replay *replay = nullptr;
  const sim::SimulationCheckpoint *checkpoint = nullptr;
  const sim::checkpoint::CanonicalBaseState *terminal_base_state = nullptr;
  const content::catalog::Catalog *catalog = nullptr;
  CaptureProvenancePins provenance{};
  std::span<const D4CaptureStep> steps{};
};

enum class CaptureStatus : std::uint8_t {
  Ready = 0,
  InvalidConfig,
  InvalidRequest,
  OutputCapacityExceeded,
  RetainedByteLimit,
  WorkBudgetExceeded,
  Cancelled,
  ReplayRejected,
  CheckpointRejected,
  BaseStateRejected,
  AuthorityIdentityMismatch,
  ObservationRejected,
  HiddenOrFutureObservation,
  LegalCatalogRejected,
  DecisionReceiptMismatch,
  AdmissionReceiptMismatch,
  RuntimeReceiptMismatch,
  CommandNotCommitted,
  ProvenanceRejected,
};

struct CaptureReceipt final {
  CaptureStatus status = CaptureStatus::InvalidRequest;
  std::uint32_t contract_version = kD4TrainingCaptureContractVersion;
  std::uint32_t record_count = 0;
  std::uint64_t work_units = 0;
  std::uint64_t replay_digest = 0;
  std::uint64_t peak_retained_bytes = 0;
  bool scalar_cpu_reference = false;
  bool output_published = false;
};

// A failed call leaves every output record untouched. The fixed staging array
// makes output publication one final bounded copy after all receipts pass.
class D4TrainingCapture final {
public:
  explicit D4TrainingCapture(CaptureConfig config) noexcept;

  [[nodiscard]] CaptureReceipt
  capture(const D4CaptureRequest &request,
          std::span<selfplay::TrajectoryRecord> output);

private:
  [[nodiscard]] bool valid_config() const noexcept;
  [[nodiscard]] bool account_work(std::uint64_t units,
                                  CaptureStatus &status) noexcept;

  CaptureConfig config_{};
  std::array<selfplay::TrajectoryRecord, kMaximumCaptureRecords> staged_{};
  std::uint64_t work_units_ = 0;
};

static_assert(selfplay::kMaximumLegalIntentLabels ==
              ai::policy::kMaximumLegalIntents);

} // namespace latticewake::training::capture
