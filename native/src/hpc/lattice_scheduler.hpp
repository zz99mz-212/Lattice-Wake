#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "hpc/resource_vector.hpp"

namespace latticewake::hpc {

constexpr std::uint32_t kSchedulerContractVersion = 1;
constexpr std::size_t kMaximumJobs = 48;
constexpr std::size_t kMaximumReadyJobs = 48;
constexpr std::size_t kMaximumDependencies = 4;
constexpr std::size_t kMaximumDependents = 8;
constexpr std::size_t kMaximumExecutors = 8;
constexpr std::size_t kMaximumCandidates = 3;
constexpr std::size_t kMaximumReceipts = 32;
constexpr std::size_t kSchedulerSnapshotBytes = 64U * 1024U;
constexpr std::array<std::uint64_t, 8> kServiceStarvationDispatchBounds = {
    1, 2, 4, 8, 12, 16, 24, 32};

using JobId = std::uint64_t;

enum class WorkloadKind : std::uint8_t {
  SimulationPartition = 1,
  WorldGeneration,
  AiInference,
  PhysicsCandidate,
  Projection,
  RenderDerived,
  CodecDerived,
  TrainingOffline,
};

enum class ServiceClass : std::uint8_t {
  Recovery = 1,
  Simulation,
  Audio,
  RenderCritical,
  WorldStreaming,
  Lan,
  Background,
  Offline,
};

enum class OutputAdmission : std::uint8_t {
  DerivedConsumer = 1,
  ValidatedCanonicalCandidate,
};

enum class ExecutorId : std::uint8_t {
  ScalarCpu = 1,
  DeterministicParallelCpu,
  SimdCpu,
  FortranKernel,
  SpirvCompute,
  StorageIo,
  AudioDsp,
  LanTransport,
};

enum class Backend : std::uint8_t {
  ScalarCpu = 1,
  ParallelCpu,
  SimdCpu,
  Fortran,
  Spirv,
  Storage,
  Audio,
  Network,
};

struct ExecutorRef final {
  ExecutorId id = ExecutorId::ScalarCpu;
  std::uint32_t generation = 0;
};

[[nodiscard]] constexpr bool operator==(ExecutorRef left,
                                        ExecutorRef right) noexcept {
  return left.id == right.id && left.generation == right.generation;
}

// This is evidence metadata, not executable code. Executor IDs are closed and
// registered by the engine; no closure, path, shader, or plugin enters a job.
struct ExecutorDescriptor final {
  ExecutorRef ref{};
  Backend backend = Backend::ScalarCpu;
  std::uint64_t implementation_digest = 0;
  std::uint64_t module_or_binary_digest = 0;
  std::uint64_t measurement_digest = 0;
  std::uint64_t total_path_p95_ns = 0;
  std::uint32_t maximum_workers = 1;
  bool capability_present = false;
  bool certified = false;
  bool cpu_parity_passed = false;
  bool measured_benefit = false;
  bool quarantined = false;
};

struct JobDescriptor final {
  JobId id = 0;
  WorkloadKind workload = WorkloadKind::SimulationPartition;
  ServiceClass service_class = ServiceClass::Background;
  std::uint8_t fair_lane = 0;
  std::uint8_t fair_weight = 1;
  std::uint64_t submission_sequence = 0;
  std::uint64_t deadline_tick = 0;
  std::uint64_t expected_duration_ns = 0;
  std::uint64_t reproducibility_key = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_contract_digest = 0;
  std::uint32_t work_units = 0;
  std::uint32_t maximum_batch_units = 0;
  std::uint32_t cancellation_poll_units = 0;
  OutputAdmission output_admission = OutputAdmission::DerivedConsumer;
  ResourceVector resources{};
  JobId parent_lease = 0;
  std::array<JobId, kMaximumDependencies> dependencies{};
  std::uint8_t dependency_count = 0;
  std::array<ExecutorRef, kMaximumCandidates> candidates{};
  std::uint8_t candidate_count = 0;
  ExecutorRef scalar_fallback{};
};

enum class JobState : std::uint8_t {
  Empty = 0,
  Described,
  Admitted,
  Prepared,
  WaitingDependencies,
  Committed,
  Running,
  CancelRequested,
  CancelAcknowledged,
  Settled,
};

enum class Error : std::uint8_t {
  None = 0,
  InvalidDescriptor,
  DuplicateJob,
  UnknownJob,
  InvalidState,
  Capacity,
  Backpressure,
  ArithmeticOverflow,
  BudgetExceeded,
  UnknownExecutor,
  StaleExecutor,
  CapabilityOnly,
  MissingCpuFallback,
  MissingParity,
  MissingBenefitEvidence,
  DependencyRejected,
  DependencyFanout,
  ParentLeaseRejected,
  ParentStillHasChildren,
  DeadlineExpired,
  InvalidReceipt,
  StaleFence,
  SnapshotCorrupt,
};

enum class TerminalStatus : std::uint8_t {
  Succeeded = 1,
  Failed,
  Cancelled,
  DeadlineMissed,
  ValidationFailed,
  ExecutorLost,
};

struct StartToken final {
  JobId job = 0;
  ExecutorRef executor{};
  std::uint64_t fence_epoch = 0;
  std::uint64_t start_sequence = 0;
  std::uint32_t worker_count = 0;
};

struct StartResult final {
  Error error = Error::None;
  StartToken token{};
};

struct TerminalReport final {
  TerminalStatus status = TerminalStatus::Failed;
  std::uint64_t output_digest = 0;
  ResourceVector actual_peak{};
  bool output_validated = false;
  bool parity_verified = false;
};

struct TerminalReceipt final {
  JobId job = 0;
  TerminalStatus status = TerminalStatus::Failed;
  ExecutorRef executor{};
  std::uint64_t fence_epoch = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_contract_digest = 0;
  std::uint64_t output_digest = 0;
  ResourceVector reserved{};
  ResourceVector actual_peak{};
  bool output_validated = false;
  bool parity_verified = false;
};

struct SchedulerSnapshot final {
  std::uint32_t version = kSchedulerContractVersion;
  std::uint32_t payload_size = 0;
  std::uint64_t checksum = 0;
  std::array<std::byte, kSchedulerSnapshotBytes> payload{};
};

struct OperationCounts final {
  std::uint64_t heap_comparisons = 0;
  std::uint64_t heap_swaps = 0;
  std::uint64_t dependency_edges_visited = 0;
  std::uint64_t restore_jobs_visited = 0;
  std::uint64_t restore_id_comparisons = 0;
  std::uint64_t restore_dependency_edges = 0;
};

struct SchedulerSnapshotTestAccess;

class LatticeScheduler final {
 public:
  explicit LatticeScheduler(ResourceVector host_budget) noexcept;

  [[nodiscard]] Error register_executor(const ExecutorDescriptor& descriptor) noexcept;
  [[nodiscard]] Error quarantine_executor(ExecutorRef executor) noexcept;

  [[nodiscard]] Error describe(const JobDescriptor& descriptor) noexcept;
  [[nodiscard]] Error admit(JobId job, std::uint64_t now_tick) noexcept;
  [[nodiscard]] Error prepare(JobId job) noexcept;
  [[nodiscard]] Error commit(JobId job) noexcept;
  [[nodiscard]] StartResult start_next(std::uint64_t now_tick) noexcept;
  [[nodiscard]] Error cancel(JobId job) noexcept;
  [[nodiscard]] Error acknowledge_cancel(JobId job) noexcept;
  [[nodiscard]] Error settle(JobId job, const StartToken* token,
                             const TerminalReport& report) noexcept;
  [[nodiscard]] Error release(JobId job) noexcept;

  [[nodiscard]] Error contract_host_budget(const ResourceVector& budget) noexcept;
  [[nodiscard]] SchedulerSnapshot snapshot() const noexcept;
  [[nodiscard]] Error restore(const SchedulerSnapshot& snapshot) noexcept;
  void fence_recovery() noexcept;

  [[nodiscard]] bool pop_receipt(TerminalReceipt& receipt) noexcept;
  [[nodiscard]] JobState state(JobId job) const noexcept;
  [[nodiscard]] ResourceVector host_budget() const noexcept { return host_budget_; }
  [[nodiscard]] ResourceVector host_reserved() const noexcept { return host_reserved_; }
  [[nodiscard]] std::size_t active_jobs() const noexcept { return active_jobs_; }
  [[nodiscard]] std::size_t ready_jobs() const noexcept { return heap_size_; }
  [[nodiscard]] std::uint64_t fence_epoch() const noexcept { return fence_epoch_; }
  [[nodiscard]] OperationCounts operation_counts() const noexcept { return counts_; }

 private:
  friend struct SchedulerSnapshotTestAccess;

  struct JobSlot final {
    JobDescriptor descriptor{};
    JobState state = JobState::Empty;
    ResourceVector child_allocated{};
    std::array<std::uint8_t, kMaximumDependents> dependents{};
    std::uint8_t dependent_count = 0;
    std::uint8_t child_count = 0;
    std::uint8_t remaining_dependencies = 0;
    std::uint8_t resolved_dependency_mask = 0;
    std::uint8_t heap_index = 0;
    bool in_heap = false;
    bool dependency_failed = false;
    ExecutorRef selected_executor{};
    std::uint64_t virtual_finish = 0;
    std::uint64_t must_start_dispatch = 0;
    std::uint64_t start_sequence = 0;
    TerminalReceipt receipt{};
  };

  [[nodiscard]] std::size_t find_job(JobId job) const noexcept;
  [[nodiscard]] std::size_t find_empty_job() const noexcept;
  [[nodiscard]] std::size_t find_executor(ExecutorRef executor) const noexcept;
  [[nodiscard]] bool valid_descriptor(const JobDescriptor& descriptor) const noexcept;
  [[nodiscard]] Error validate_executor(ExecutorRef executor, bool fallback) const noexcept;
  [[nodiscard]] Error choose_executor(const JobSlot& slot, ExecutorRef& executor,
                                      std::uint32_t& workers) const noexcept;
  [[nodiscard]] bool higher_priority(std::uint8_t left_slot,
                                     std::uint8_t right_slot) const noexcept;
  [[nodiscard]] Error heap_push(std::uint8_t slot) noexcept;
  [[nodiscard]] std::uint8_t heap_pop() noexcept;
  void heap_remove(std::uint8_t slot) noexcept;
  void heap_swap(std::size_t left, std::size_t right) noexcept;
  void sift_up(std::size_t index) noexcept;
  void sift_down(std::size_t index) noexcept;
  void reset(ResourceVector budget) noexcept;
  void detach_dependency_edges(std::size_t slot) noexcept;
  void notify_dependents(std::size_t slot, bool succeeded) noexcept;

  ResourceVector host_budget_{};
  ResourceVector host_reserved_{};
  std::array<ExecutorDescriptor, kMaximumExecutors> executors_{};
  std::array<bool, kMaximumExecutors> executor_used_{};
  std::array<JobSlot, kMaximumJobs> jobs_{};
  std::array<std::uint8_t, kMaximumReadyJobs> heap_{};
  std::array<TerminalReceipt, kMaximumReceipts> receipts_{};
  std::array<std::uint64_t, 8> class_virtual_time_{};
  std::array<std::array<std::uint64_t, 8>, 8> lane_virtual_finish_{};
  std::array<std::array<std::uint64_t, 8>, 8> lane_next_service_ticket_{};
  std::size_t active_jobs_ = 0;
  std::size_t heap_size_ = 0;
  std::size_t receipt_head_ = 0;
  std::size_t receipt_size_ = 0;
  std::uint64_t fence_epoch_ = 1;
  std::uint64_t next_start_sequence_ = 1;
  std::uint64_t completed_dispatches_ = 0;
  OperationCounts counts_{};
};

}  // namespace latticewake::hpc
