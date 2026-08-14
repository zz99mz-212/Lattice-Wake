#include "hpc/lattice_scheduler.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <type_traits>

namespace latticewake::hpc {
namespace {

constexpr std::size_t kMissing = std::numeric_limits<std::size_t>::max();

[[nodiscard]] constexpr std::size_t class_index(ServiceClass value) noexcept {
  return static_cast<std::size_t>(value) - 1U;
}

[[nodiscard]] constexpr bool valid_workload(WorkloadKind value) noexcept {
  const auto raw = static_cast<std::uint8_t>(value);
  return raw >= static_cast<std::uint8_t>(WorkloadKind::SimulationPartition) &&
         raw <= static_cast<std::uint8_t>(WorkloadKind::TrainingOffline);
}

[[nodiscard]] constexpr bool valid_service(ServiceClass value) noexcept {
  const auto raw = static_cast<std::uint8_t>(value);
  return raw >= static_cast<std::uint8_t>(ServiceClass::Recovery) &&
         raw <= static_cast<std::uint8_t>(ServiceClass::Offline);
}

[[nodiscard]] constexpr bool valid_output_admission(OutputAdmission value) noexcept {
  return value == OutputAdmission::DerivedConsumer ||
         value == OutputAdmission::ValidatedCanonicalCandidate;
}

[[nodiscard]] constexpr bool valid_executor_id(ExecutorId value) noexcept {
  const auto raw = static_cast<std::uint8_t>(value);
  return raw >= static_cast<std::uint8_t>(ExecutorId::ScalarCpu) &&
         raw <= static_cast<std::uint8_t>(ExecutorId::LanTransport);
}

[[nodiscard]] constexpr bool backend_matches(ExecutorId id, Backend backend) noexcept {
  return static_cast<std::uint8_t>(id) == static_cast<std::uint8_t>(backend);
}

[[nodiscard]] constexpr bool accelerator_backend(Backend backend) noexcept {
  return backend == Backend::ParallelCpu || backend == Backend::SimdCpu ||
         backend == Backend::Fortran || backend == Backend::Spirv;
}

[[nodiscard]] constexpr bool valid_executor_descriptor_fields(
    const ExecutorDescriptor& descriptor) noexcept {
  if (!valid_executor_id(descriptor.ref.id) || descriptor.ref.generation == 0U ||
      !backend_matches(descriptor.ref.id, descriptor.backend) ||
      descriptor.implementation_digest == 0U || descriptor.maximum_workers == 0U) {
    return false;
  }
  return descriptor.backend != Backend::ScalarCpu || descriptor.maximum_workers == 1U;
}

[[nodiscard]] constexpr bool valid_job_state(JobState state) noexcept {
  return static_cast<std::uint8_t>(state) <=
         static_cast<std::uint8_t>(JobState::Settled);
}

[[nodiscard]] constexpr bool valid_terminal_status(TerminalStatus status) noexcept {
  const auto raw = static_cast<std::uint8_t>(status);
  return raw >= static_cast<std::uint8_t>(TerminalStatus::Succeeded) &&
         raw <= static_cast<std::uint8_t>(TerminalStatus::ExecutorLost);
}

[[nodiscard]] std::uint64_t fnv1a(std::span<const std::byte> bytes) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  for (const auto byte : bytes) {
    hash ^= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(byte));
    hash *= 1099511628211ULL;
  }
  return hash;
}

[[nodiscard]] bool state_holds_lease(JobState state) noexcept {
  return state == JobState::Prepared || state == JobState::WaitingDependencies ||
         state == JobState::Committed || state == JobState::Running ||
         state == JobState::CancelRequested || state == JobState::CancelAcknowledged ||
         state == JobState::Settled;
}

}  // namespace

static_assert(std::is_trivially_copyable_v<LatticeScheduler>);
static_assert(sizeof(LatticeScheduler) <= kSchedulerSnapshotBytes);

LatticeScheduler::LatticeScheduler(ResourceVector host_budget) noexcept {
  reset(host_budget);
}

void LatticeScheduler::reset(ResourceVector budget) noexcept {
  host_budget_ = budget;
  host_reserved_ = {};
  executors_ = {};
  executor_used_ = {};
  jobs_ = {};
  heap_ = {};
  receipts_ = {};
  class_virtual_time_ = {};
  lane_virtual_finish_ = {};
  lane_next_service_ticket_ = {};
  active_jobs_ = 0;
  heap_size_ = 0;
  receipt_head_ = 0;
  receipt_size_ = 0;
  fence_epoch_ = 1;
  next_start_sequence_ = 1;
  completed_dispatches_ = 0;
  counts_ = {};
}

std::size_t LatticeScheduler::find_job(JobId job) const noexcept {
  if (job == 0U) {
    return kMissing;
  }
  for (std::size_t index = 0; index < jobs_.size(); ++index) {
    if (jobs_[index].state != JobState::Empty && jobs_[index].descriptor.id == job) {
      return index;
    }
  }
  return kMissing;
}

std::size_t LatticeScheduler::find_empty_job() const noexcept {
  for (std::size_t index = 0; index < jobs_.size(); ++index) {
    if (jobs_[index].state == JobState::Empty) {
      return index;
    }
  }
  return kMissing;
}

std::size_t LatticeScheduler::find_executor(ExecutorRef executor) const noexcept {
  for (std::size_t index = 0; index < executors_.size(); ++index) {
    if (executor_used_[index] && executors_[index].ref == executor) {
      return index;
    }
  }
  return kMissing;
}

Error LatticeScheduler::register_executor(const ExecutorDescriptor& descriptor) noexcept {
  if (!valid_executor_descriptor_fields(descriptor)) {
    return Error::InvalidDescriptor;
  }

  std::size_t empty = kMissing;
  for (std::size_t index = 0; index < executors_.size(); ++index) {
    if (!executor_used_[index] && empty == kMissing) {
      empty = index;
    }
    if (!executor_used_[index] || executors_[index].ref.id != descriptor.ref.id) {
      continue;
    }
    if (descriptor.ref.generation <= executors_[index].ref.generation) {
      return Error::StaleExecutor;
    }
    for (auto& job : jobs_) {
      if (job.state == JobState::Running && job.selected_executor.id == descriptor.ref.id) {
        job.state = JobState::CancelRequested;
      }
    }
    executors_[index] = descriptor;
    return Error::None;
  }
  if (empty == kMissing) {
    return Error::Capacity;
  }
  executors_[empty] = descriptor;
  executor_used_[empty] = true;
  return Error::None;
}

Error LatticeScheduler::quarantine_executor(ExecutorRef executor) noexcept {
  const auto index = find_executor(executor);
  if (index == kMissing) {
    return Error::UnknownExecutor;
  }
  executors_[index].quarantined = true;
  for (auto& job : jobs_) {
    if (job.state == JobState::Running && job.selected_executor == executor) {
      job.state = JobState::CancelRequested;
    }
  }
  return Error::None;
}

bool LatticeScheduler::valid_descriptor(const JobDescriptor& descriptor) const noexcept {
  if (descriptor.id == 0U || !valid_workload(descriptor.workload) ||
      !valid_service(descriptor.service_class) || descriptor.fair_lane >= 8U ||
      descriptor.fair_weight == 0U ||
      descriptor.fair_weight > 16U || descriptor.submission_sequence == 0U ||
      descriptor.expected_duration_ns == 0U || descriptor.reproducibility_key == 0U ||
      descriptor.input_digest == 0U ||
      descriptor.output_contract_digest == 0U || descriptor.resources.empty() ||
      descriptor.work_units == 0U || descriptor.maximum_batch_units == 0U ||
      descriptor.maximum_batch_units > descriptor.work_units ||
      descriptor.cancellation_poll_units == 0U ||
      descriptor.cancellation_poll_units > descriptor.maximum_batch_units ||
      !valid_output_admission(descriptor.output_admission) ||
      descriptor.dependency_count > kMaximumDependencies ||
      descriptor.candidate_count > kMaximumCandidates || descriptor.candidate_count == 0U ||
      descriptor.parent_lease == descriptor.id) {
    return false;
  }
  for (std::size_t index = 0; index < descriptor.dependency_count; ++index) {
    if (descriptor.dependencies[index] == 0U || descriptor.dependencies[index] == descriptor.id) {
      return false;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      if (descriptor.dependencies[prior] == descriptor.dependencies[index]) {
        return false;
      }
    }
  }
  return true;
}

Error LatticeScheduler::validate_executor(ExecutorRef executor, bool fallback) const noexcept {
  if (!valid_executor_id(executor.id) || executor.generation == 0U) {
    return fallback ? Error::MissingCpuFallback : Error::UnknownExecutor;
  }
  const auto index = find_executor(executor);
  if (index == kMissing) {
    for (std::size_t candidate = 0; candidate < executors_.size(); ++candidate) {
      if (executor_used_[candidate] && executors_[candidate].ref.id == executor.id) {
        return Error::StaleExecutor;
      }
    }
    return fallback ? Error::MissingCpuFallback : Error::UnknownExecutor;
  }
  const auto& descriptor = executors_[index];
  if (fallback && descriptor.backend != Backend::ScalarCpu) {
    return Error::MissingCpuFallback;
  }
  if (!descriptor.capability_present || descriptor.quarantined) {
    return Error::CapabilityOnly;
  }
  if (!descriptor.certified || descriptor.module_or_binary_digest == 0U) {
    return Error::CapabilityOnly;
  }
  if (accelerator_backend(descriptor.backend)) {
    if (!descriptor.cpu_parity_passed) {
      return Error::MissingParity;
    }
    if (!descriptor.measured_benefit || descriptor.measurement_digest == 0U ||
        descriptor.total_path_p95_ns == 0U) {
      return Error::MissingBenefitEvidence;
    }
  }
  return Error::None;
}

Error LatticeScheduler::describe(const JobDescriptor& descriptor) noexcept {
  if (!valid_descriptor(descriptor)) {
    return Error::InvalidDescriptor;
  }
  if (find_job(descriptor.id) != kMissing) {
    return Error::DuplicateJob;
  }
  const auto slot = find_empty_job();
  if (slot == kMissing) {
    return Error::Backpressure;
  }
  jobs_[slot] = {};
  jobs_[slot].descriptor = descriptor;
  jobs_[slot].state = JobState::Described;
  ++active_jobs_;
  return Error::None;
}

Error LatticeScheduler::admit(JobId job, std::uint64_t now_tick) noexcept {
  const auto slot = find_job(job);
  if (slot == kMissing) {
    return Error::UnknownJob;
  }
  auto& record = jobs_[slot];
  if (record.state != JobState::Described) {
    return Error::InvalidState;
  }
  if (record.descriptor.deadline_tick != 0U && now_tick > record.descriptor.deadline_tick) {
    return Error::DeadlineExpired;
  }
  const auto fallback_error = validate_executor(record.descriptor.scalar_fallback, true);
  if (fallback_error != Error::None) {
    return fallback_error;
  }
  for (std::size_t index = 0; index < record.descriptor.candidate_count; ++index) {
    const auto executor = record.descriptor.candidates[index];
    if (!valid_executor_id(executor.id) || executor.generation == 0U) {
      return Error::UnknownExecutor;
    }
    bool known_id = false;
    for (std::size_t executor_index = 0; executor_index < executors_.size(); ++executor_index) {
      known_id = known_id ||
                 (executor_used_[executor_index] && executors_[executor_index].ref.id == executor.id);
    }
    if (!known_id) {
      return Error::UnknownExecutor;
    }
  }

  std::array<std::size_t, kMaximumDependencies> dependency_slots{};
  for (std::size_t index = 0; index < record.descriptor.dependency_count; ++index) {
    const auto dependency_slot = find_job(record.descriptor.dependencies[index]);
    if (dependency_slot == kMissing || jobs_[dependency_slot].state == JobState::Described ||
        jobs_[dependency_slot].state == JobState::Admitted) {
      return Error::DependencyRejected;
    }
    if (jobs_[dependency_slot].dependent_count >= kMaximumDependents) {
      return Error::DependencyFanout;
    }
    dependency_slots[index] = dependency_slot;
  }
  for (std::size_t index = 0; index < record.descriptor.dependency_count; ++index) {
    auto& dependency = jobs_[dependency_slots[index]];
    dependency.dependents[dependency.dependent_count++] = static_cast<std::uint8_t>(slot);
  }
  record.remaining_dependencies = record.descriptor.dependency_count;
  record.state = JobState::Admitted;
  return Error::None;
}

Error LatticeScheduler::prepare(JobId job) noexcept {
  const auto slot = find_job(job);
  if (slot == kMissing) {
    return Error::UnknownJob;
  }
  auto& record = jobs_[slot];
  if (record.state != JobState::Admitted) {
    return Error::InvalidState;
  }
  if (record.descriptor.parent_lease != 0U) {
    const auto parent_slot = find_job(record.descriptor.parent_lease);
    if (parent_slot == kMissing || parent_slot == slot ||
        !state_holds_lease(jobs_[parent_slot].state) ||
        jobs_[parent_slot].state == JobState::CancelRequested ||
        jobs_[parent_slot].state == JobState::CancelAcknowledged ||
        jobs_[parent_slot].state == JobState::Settled) {
      return Error::ParentLeaseRejected;
    }
    auto& parent = jobs_[parent_slot];
    ResourceVector available{};
    if (!checked_subtract(parent.descriptor.resources, parent.child_allocated, available)) {
      return Error::ArithmeticOverflow;
    }
    ResourceVector zero{};
    if (!fits(zero, record.descriptor.resources, available)) {
      return Error::ParentLeaseRejected;
    }
    ResourceVector allocated{};
    if (!checked_add(parent.child_allocated, record.descriptor.resources, allocated)) {
      return Error::ArithmeticOverflow;
    }
    if (parent.child_count == std::numeric_limits<std::uint8_t>::max()) {
      return Error::ParentLeaseRejected;
    }
    parent.child_allocated = allocated;
    ++parent.child_count;
  } else {
    if (!fits(host_reserved_, record.descriptor.resources, host_budget_)) {
      return Error::BudgetExceeded;
    }
    ResourceVector reserved{};
    if (!checked_add(host_reserved_, record.descriptor.resources, reserved)) {
      return Error::ArithmeticOverflow;
    }
    host_reserved_ = reserved;
  }
  record.state = JobState::Prepared;
  return Error::None;
}

Error LatticeScheduler::commit(JobId job) noexcept {
  const auto slot = find_job(job);
  if (slot == kMissing) {
    return Error::UnknownJob;
  }
  auto& record = jobs_[slot];
  if (record.state != JobState::Prepared) {
    return Error::InvalidState;
  }
  const auto class_slot = class_index(record.descriptor.service_class);
  const auto lane_slot = static_cast<std::size_t>(record.descriptor.fair_lane);
  const auto weight = static_cast<std::uint64_t>(record.descriptor.fair_weight);
  const auto duration = record.descriptor.expected_duration_ns;
  const auto quantum = (duration / weight) + ((duration % weight) != 0U ? 1U : 0U);
  const auto virtual_start =
      std::max(class_virtual_time_[class_slot], lane_virtual_finish_[class_slot][lane_slot]);
  if (quantum > std::numeric_limits<std::uint64_t>::max() - virtual_start) {
    return Error::ArithmeticOverflow;
  }
  const auto virtual_finish = virtual_start + quantum;
  const auto starvation_bound = kServiceStarvationDispatchBounds[class_slot];
  if (starvation_bound >
      std::numeric_limits<std::uint64_t>::max() - completed_dispatches_) {
    return Error::ArithmeticOverflow;
  }
  const auto must_start_dispatch =
      std::max(completed_dispatches_ + starvation_bound,
               lane_next_service_ticket_[class_slot][lane_slot]);
  const auto service_quantum =
      (static_cast<std::uint64_t>(record.descriptor.work_units) / weight) +
      ((static_cast<std::uint64_t>(record.descriptor.work_units) % weight) != 0U ? 1U
                                                                                : 0U);
  if (service_quantum >
      std::numeric_limits<std::uint64_t>::max() - must_start_dispatch) {
    return Error::ArithmeticOverflow;
  }
  record.virtual_finish = virtual_finish;
  record.must_start_dispatch = must_start_dispatch;
  lane_virtual_finish_[class_slot][lane_slot] = virtual_finish;
  lane_next_service_ticket_[class_slot][lane_slot] =
      must_start_dispatch + service_quantum;
  if (record.remaining_dependencies != 0U) {
    record.state = JobState::WaitingDependencies;
    return Error::None;
  }
  const auto error = heap_push(static_cast<std::uint8_t>(slot));
  if (error != Error::None) {
    return error;
  }
  record.state = JobState::Committed;
  return Error::None;
}

bool LatticeScheduler::higher_priority(std::uint8_t left_slot,
                                       std::uint8_t right_slot) const noexcept {
  const auto& left = jobs_[left_slot];
  const auto& right = jobs_[right_slot];
  const bool left_deadline = left.descriptor.deadline_tick != 0U;
  const bool right_deadline = right.descriptor.deadline_tick != 0U;
  if (left_deadline != right_deadline) {
    return left_deadline;
  }
  if (left_deadline && left.descriptor.deadline_tick != right.descriptor.deadline_tick) {
    return left.descriptor.deadline_tick < right.descriptor.deadline_tick;
  }
  if (left.must_start_dispatch != right.must_start_dispatch) {
    return left.must_start_dispatch < right.must_start_dispatch;
  }
  if (left.descriptor.service_class != right.descriptor.service_class) {
    return static_cast<std::uint8_t>(left.descriptor.service_class) <
           static_cast<std::uint8_t>(right.descriptor.service_class);
  }
  if (left.virtual_finish != right.virtual_finish) {
    return left.virtual_finish < right.virtual_finish;
  }
  if (left.descriptor.submission_sequence != right.descriptor.submission_sequence) {
    return left.descriptor.submission_sequence < right.descriptor.submission_sequence;
  }
  return left.descriptor.id < right.descriptor.id;
}

void LatticeScheduler::heap_swap(std::size_t left, std::size_t right) noexcept {
  std::swap(heap_[left], heap_[right]);
  jobs_[heap_[left]].heap_index = static_cast<std::uint8_t>(left);
  jobs_[heap_[right]].heap_index = static_cast<std::uint8_t>(right);
  ++counts_.heap_swaps;
}

void LatticeScheduler::sift_up(std::size_t index) noexcept {
  while (index != 0U) {
    const auto parent = (index - 1U) / 2U;
    ++counts_.heap_comparisons;
    if (!higher_priority(heap_[index], heap_[parent])) {
      break;
    }
    heap_swap(index, parent);
    index = parent;
  }
}

void LatticeScheduler::sift_down(std::size_t index) noexcept {
  for (;;) {
    const auto left = (index * 2U) + 1U;
    if (left >= heap_size_) {
      return;
    }
    auto best = left;
    const auto right = left + 1U;
    if (right < heap_size_) {
      ++counts_.heap_comparisons;
      if (higher_priority(heap_[right], heap_[left])) {
        best = right;
      }
    }
    ++counts_.heap_comparisons;
    if (!higher_priority(heap_[best], heap_[index])) {
      return;
    }
    heap_swap(index, best);
    index = best;
  }
}

Error LatticeScheduler::heap_push(std::uint8_t slot) noexcept {
  if (heap_size_ >= heap_.size()) {
    return Error::Backpressure;
  }
  heap_[heap_size_] = slot;
  jobs_[slot].heap_index = static_cast<std::uint8_t>(heap_size_);
  jobs_[slot].in_heap = true;
  ++heap_size_;
  sift_up(heap_size_ - 1U);
  return Error::None;
}

std::uint8_t LatticeScheduler::heap_pop() noexcept {
  const auto result = heap_[0];
  jobs_[result].in_heap = false;
  --heap_size_;
  if (heap_size_ != 0U) {
    heap_[0] = heap_[heap_size_];
    jobs_[heap_[0]].heap_index = 0;
    sift_down(0);
  }
  return result;
}

void LatticeScheduler::heap_remove(std::uint8_t slot) noexcept {
  auto& record = jobs_[slot];
  if (!record.in_heap) {
    return;
  }
  const auto index = static_cast<std::size_t>(record.heap_index);
  record.in_heap = false;
  --heap_size_;
  if (index == heap_size_) {
    return;
  }
  heap_[index] = heap_[heap_size_];
  jobs_[heap_[index]].heap_index = static_cast<std::uint8_t>(index);
  if (index != 0U && higher_priority(heap_[index], heap_[(index - 1U) / 2U])) {
    sift_up(index);
  } else {
    sift_down(index);
  }
}

Error LatticeScheduler::choose_executor(const JobSlot& slot, ExecutorRef& executor,
                                        std::uint32_t& workers) const noexcept {
  const auto fallback_index = find_executor(slot.descriptor.scalar_fallback);
  const auto fallback_error = validate_executor(slot.descriptor.scalar_fallback, true);
  if (fallback_error != Error::None || fallback_index == kMissing) {
    return Error::MissingCpuFallback;
  }
  auto best_index = fallback_index;
  auto best_latency = executors_[fallback_index].total_path_p95_ns;
  if (best_latency == 0U) {
    best_latency = std::numeric_limits<std::uint64_t>::max();
  }
  for (std::size_t index = 0; index < slot.descriptor.candidate_count; ++index) {
    const auto candidate_ref = slot.descriptor.candidates[index];
    if (validate_executor(candidate_ref, false) != Error::None) {
      continue;
    }
    const auto candidate_index = find_executor(candidate_ref);
    if (candidate_index == kMissing) {
      continue;
    }
    const auto& candidate = executors_[candidate_index];
    if (candidate.total_path_p95_ns < best_latency) {
      best_index = candidate_index;
      best_latency = candidate.total_path_p95_ns;
    }
  }
  const auto& selected = executors_[best_index];
  executor = selected.ref;
  auto admitted_workers = slot.descriptor.resources.get(ResourceKind::CpuSlots);
  admitted_workers = std::min(
      admitted_workers, slot.descriptor.resources.get(ResourceKind::NativeThreads));
  admitted_workers = std::min(admitted_workers,
                              host_budget_.get(ResourceKind::CpuSlots));
  admitted_workers = std::min(admitted_workers,
                              host_budget_.get(ResourceKind::NativeThreads));
  admitted_workers = std::min(
      admitted_workers, static_cast<std::uint64_t>(selected.maximum_workers));
  if (admitted_workers == 0U ||
      admitted_workers > std::numeric_limits<std::uint32_t>::max()) {
    return Error::BudgetExceeded;
  }
  workers = static_cast<std::uint32_t>(admitted_workers);
  return Error::None;
}

StartResult LatticeScheduler::start_next(std::uint64_t now_tick) noexcept {
  StartResult result{.error = Error::Backpressure};
  while (heap_size_ != 0U) {
    const auto slot = heap_pop();
    auto& record = jobs_[slot];
    if (record.descriptor.deadline_tick != 0U && now_tick > record.descriptor.deadline_tick) {
      record.state = JobState::CancelRequested;
      result.error = Error::DeadlineExpired;
      continue;
    }
    ExecutorRef executor{};
    std::uint32_t workers = 0;
    const auto placement = choose_executor(record, executor, workers);
    if (placement != Error::None) {
      record.state = JobState::CancelRequested;
      result.error = placement;
      continue;
    }
    if (completed_dispatches_ == std::numeric_limits<std::uint64_t>::max() ||
        next_start_sequence_ == std::numeric_limits<std::uint64_t>::max()) {
      record.state = JobState::CancelRequested;
      result.error = Error::ArithmeticOverflow;
      return result;
    }
    record.state = JobState::Running;
    ++completed_dispatches_;
    const auto selected_class = class_index(record.descriptor.service_class);
    class_virtual_time_[selected_class] =
        std::max(class_virtual_time_[selected_class], record.virtual_finish);
    record.selected_executor = executor;
    record.start_sequence = next_start_sequence_++;
    result.error = Error::None;
    result.token = StartToken{.job = record.descriptor.id,
                              .executor = executor,
                              .fence_epoch = fence_epoch_,
                              .start_sequence = record.start_sequence,
                              .worker_count = workers};
    return result;
  }
  return result;
}

Error LatticeScheduler::cancel(JobId job) noexcept {
  const auto slot = find_job(job);
  if (slot == kMissing) {
    return Error::UnknownJob;
  }
  auto& record = jobs_[slot];
  if (record.state != JobState::Prepared && record.state != JobState::WaitingDependencies &&
      record.state != JobState::Committed && record.state != JobState::Running) {
    return Error::InvalidState;
  }
  heap_remove(static_cast<std::uint8_t>(slot));
  record.state = JobState::CancelRequested;
  return Error::None;
}

Error LatticeScheduler::acknowledge_cancel(JobId job) noexcept {
  const auto slot = find_job(job);
  if (slot == kMissing) {
    return Error::UnknownJob;
  }
  if (jobs_[slot].state != JobState::CancelRequested) {
    return Error::InvalidState;
  }
  jobs_[slot].state = JobState::CancelAcknowledged;
  return Error::None;
}

void LatticeScheduler::notify_dependents(std::size_t slot, bool succeeded) noexcept {
  auto& source = jobs_[slot];
  for (std::size_t index = 0; index < source.dependent_count; ++index) {
    ++counts_.dependency_edges_visited;
    const auto dependent_slot = static_cast<std::size_t>(source.dependents[index]);
    if (dependent_slot >= jobs_.size()) {
      continue;
    }
    auto& dependent = jobs_[dependent_slot];
    if (dependent.state == JobState::Empty || dependent.remaining_dependencies == 0U) {
      continue;
    }
    --dependent.remaining_dependencies;
    dependent.dependency_failed = dependent.dependency_failed || !succeeded;
    for (std::size_t dependency = 0;
         dependency < dependent.descriptor.dependency_count; ++dependency) {
      if (dependent.descriptor.dependencies[dependency] == source.descriptor.id) {
        dependent.resolved_dependency_mask |=
            static_cast<std::uint8_t>(1U << dependency);
        break;
      }
    }
    if (dependent.remaining_dependencies != 0U || dependent.state != JobState::WaitingDependencies) {
      continue;
    }
    if (dependent.dependency_failed) {
      dependent.state = JobState::CancelRequested;
    } else if (heap_push(static_cast<std::uint8_t>(dependent_slot)) == Error::None) {
      dependent.state = JobState::Committed;
    } else {
      dependent.state = JobState::CancelRequested;
    }
  }
  source.dependent_count = 0;
}

Error LatticeScheduler::settle(JobId job, const StartToken* token,
                               const TerminalReport& report) noexcept {
  const auto slot = find_job(job);
  if (slot == kMissing) {
    return Error::UnknownJob;
  }
  auto& record = jobs_[slot];
  if (token != nullptr && token->fence_epoch != fence_epoch_) {
    return Error::StaleFence;
  }
  if (record.state == JobState::Running) {
    if (token == nullptr || token->job != job ||
        token->start_sequence != record.start_sequence ||
        !(token->executor == record.selected_executor)) {
      return Error::InvalidReceipt;
    }
  } else if (record.state == JobState::CancelAcknowledged) {
    if (report.status != TerminalStatus::Cancelled &&
        report.status != TerminalStatus::DeadlineMissed &&
        report.status != TerminalStatus::ExecutorLost) {
      return Error::InvalidReceipt;
    }
  } else {
    return Error::InvalidState;
  }
  ResourceVector zero{};
  if (!fits(zero, report.actual_peak, record.descriptor.resources)) {
    return Error::InvalidReceipt;
  }
  if (report.status == TerminalStatus::Succeeded &&
      (!report.output_validated || report.output_digest == 0U)) {
    return Error::InvalidReceipt;
  }
  const auto executor_index = find_executor(record.selected_executor);
  if (report.status == TerminalStatus::Succeeded && executor_index != kMissing &&
      accelerator_backend(executors_[executor_index].backend) && !report.parity_verified) {
    return Error::InvalidReceipt;
  }
  record.receipt = TerminalReceipt{.job = job,
                                   .status = report.status,
                                   .executor = record.selected_executor,
                                   .fence_epoch = fence_epoch_,
                                   .input_digest = record.descriptor.input_digest,
                                   .output_contract_digest =
                                       record.descriptor.output_contract_digest,
                                   .output_digest = report.output_digest,
                                   .reserved = record.descriptor.resources,
                                   .actual_peak = report.actual_peak,
                                   .output_validated = report.output_validated,
                                   .parity_verified = report.parity_verified};
  record.state = JobState::Settled;
  notify_dependents(slot, report.status == TerminalStatus::Succeeded);
  return Error::None;
}

void LatticeScheduler::detach_dependency_edges(std::size_t slot) noexcept {
  const auto job = jobs_[slot].descriptor.id;
  for (std::size_t dependency = 0; dependency < jobs_[slot].descriptor.dependency_count;
       ++dependency) {
    const auto dependency_id = jobs_[slot].descriptor.dependencies[dependency];
    if (dependency_id == 0U) {
      continue;
    }
    const auto dependency_slot = find_job(dependency_id);
    if (dependency_slot == kMissing) {
      continue;
    }
    auto& source = jobs_[dependency_slot];
    for (std::size_t index = 0; index < source.dependent_count; ++index) {
      if (source.dependents[index] == static_cast<std::uint8_t>(slot)) {
        source.dependents[index] = source.dependents[source.dependent_count - 1U];
        --source.dependent_count;
        break;
      }
    }
  }
  (void)job;
}

Error LatticeScheduler::release(JobId job) noexcept {
  const auto slot = find_job(job);
  if (slot == kMissing) {
    return Error::UnknownJob;
  }
  auto& record = jobs_[slot];
  if (record.state != JobState::Settled) {
    return Error::InvalidState;
  }
  if (record.child_count != 0U) {
    return Error::ParentStillHasChildren;
  }
  if (receipt_size_ >= receipts_.size()) {
    return Error::Backpressure;
  }

  if (record.descriptor.parent_lease != 0U) {
    const auto parent_slot = find_job(record.descriptor.parent_lease);
    if (parent_slot == kMissing) {
      return Error::ParentLeaseRejected;
    }
    auto& parent = jobs_[parent_slot];
    ResourceVector allocated{};
    if (!checked_subtract(parent.child_allocated, record.descriptor.resources, allocated) ||
        parent.child_count == 0U) {
      return Error::ArithmeticOverflow;
    }
    parent.child_allocated = allocated;
    --parent.child_count;
  } else {
    ResourceVector reserved{};
    if (!checked_subtract(host_reserved_, record.descriptor.resources, reserved)) {
      return Error::ArithmeticOverflow;
    }
    host_reserved_ = reserved;
  }

  detach_dependency_edges(slot);
  const auto receipt_index = (receipt_head_ + receipt_size_) % receipts_.size();
  receipts_[receipt_index] = record.receipt;
  ++receipt_size_;
  record = {};
  --active_jobs_;
  return Error::None;
}

bool LatticeScheduler::pop_receipt(TerminalReceipt& receipt) noexcept {
  if (receipt_size_ == 0U) {
    return false;
  }
  receipt = receipts_[receipt_head_];
  receipts_[receipt_head_] = {};
  receipt_head_ = (receipt_head_ + 1U) % receipts_.size();
  --receipt_size_;
  return true;
}

Error LatticeScheduler::contract_host_budget(const ResourceVector& budget) noexcept {
  ResourceVector zero{};
  if (!fits(zero, host_reserved_, budget)) {
    return Error::BudgetExceeded;
  }
  host_budget_ = budget;
  return Error::None;
}

SchedulerSnapshot LatticeScheduler::snapshot() const noexcept {
  SchedulerSnapshot result{};
  result.payload_size = static_cast<std::uint32_t>(sizeof(*this));
  std::memcpy(result.payload.data(), this, sizeof(*this));
  result.checksum = fnv1a(std::span(result.payload.data(), result.payload_size));
  return result;
}

Error LatticeScheduler::restore(const SchedulerSnapshot& source) noexcept {
  const auto current_budget = host_budget_;
  const auto corrupt = [this, &current_budget]() noexcept {
    reset(current_budget);
    return Error::SnapshotCorrupt;
  };
  if (source.version != kSchedulerContractVersion || source.payload_size != sizeof(*this) ||
      source.checksum != fnv1a(std::span(source.payload.data(), source.payload_size))) {
    return corrupt();
  }
  LatticeScheduler candidate(current_budget);
  std::memcpy(&candidate, source.payload.data(), sizeof(candidate));
  if (candidate.active_jobs_ > candidate.jobs_.size() ||
      candidate.heap_size_ > candidate.heap_.size() ||
      candidate.receipt_size_ > candidate.receipts_.size() ||
      candidate.receipt_head_ >= candidate.receipts_.size() || candidate.fence_epoch_ == 0U ||
      candidate.next_start_sequence_ == 0U) {
    return corrupt();
  }

  std::array<bool, kMaximumExecutors> executor_ids{};
  for (std::size_t index = 0; index < candidate.executors_.size(); ++index) {
    if (!candidate.executor_used_[index]) {
      continue;
    }
    const auto& executor = candidate.executors_[index];
    if (!valid_executor_descriptor_fields(executor)) {
      return corrupt();
    }
    const auto executor_slot = static_cast<std::size_t>(executor.ref.id) - 1U;
    if (executor_ids[executor_slot]) {
      return corrupt();
    }
    executor_ids[executor_slot] = true;
  }

  struct IndexedJob final {
    JobId id = 0;
    std::uint8_t slot = 0;
  };
  std::array<IndexedJob, kMaximumJobs> id_index{};
  std::size_t indexed_jobs = 0;
  ResourceVector recomputed{};
  std::size_t active = 0;
  std::size_t heap_records = 0;
  for (std::size_t index = 0; index < candidate.jobs_.size(); ++index) {
    const auto& job = candidate.jobs_[index];
    ++candidate.counts_.restore_jobs_visited;
    if (!valid_job_state(job.state)) {
      return corrupt();
    }
    if (job.state == JobState::Empty) {
      continue;
    }
    ++active;
    if (!candidate.valid_descriptor(job.descriptor) ||
        job.dependent_count > kMaximumDependents || job.child_count > kMaximumJobs ||
        job.remaining_dependencies > job.descriptor.dependency_count) {
      return corrupt();
    }
    id_index[indexed_jobs++] =
        IndexedJob{.id = job.descriptor.id, .slot = static_cast<std::uint8_t>(index)};

    const bool should_be_in_heap = job.state == JobState::Committed;
    if (job.in_heap != should_be_in_heap) {
      return corrupt();
    }
    if (job.state == JobState::WaitingDependencies && job.remaining_dependencies == 0U) {
      return corrupt();
    }
    if ((job.state == JobState::Committed || job.state == JobState::Running) &&
        (job.remaining_dependencies != 0U || job.must_start_dispatch == 0U)) {
      return corrupt();
    }
    if (job.state == JobState::Running &&
        (job.start_sequence == 0U ||
         candidate.find_executor(job.selected_executor) == kMissing)) {
      return corrupt();
    }
    if (job.state == JobState::Settled &&
        (job.receipt.job != job.descriptor.id ||
         !valid_terminal_status(job.receipt.status))) {
      return corrupt();
    }
    bool known_scalar_fallback = false;
    for (std::size_t executor = 0; executor < candidate.executors_.size(); ++executor) {
      known_scalar_fallback = known_scalar_fallback ||
          (candidate.executor_used_[executor] &&
           candidate.executors_[executor].ref.id == job.descriptor.scalar_fallback.id &&
           candidate.executors_[executor].backend == Backend::ScalarCpu);
    }
    if (!known_scalar_fallback) {
      return corrupt();
    }
    for (std::size_t placement = 0; placement < job.descriptor.candidate_count;
         ++placement) {
      const auto candidate_ref = job.descriptor.candidates[placement];
      bool known_id = false;
      for (std::size_t executor = 0; executor < candidate.executors_.size(); ++executor) {
        known_id = known_id ||
                   (candidate.executor_used_[executor] &&
                    candidate.executors_[executor].ref.id == candidate_ref.id);
      }
      if (!known_id) {
        return corrupt();
      }
    }
    if (job.in_heap) {
      ++heap_records;
      if (job.state != JobState::Committed || job.heap_index >= candidate.heap_size_) {
        return corrupt();
      }
    }
    if (state_holds_lease(job.state) && job.descriptor.parent_lease == 0U) {
      ResourceVector next{};
      if (!checked_add(recomputed, job.descriptor.resources, next)) {
        return corrupt();
      }
      recomputed = next;
    }
  }

  std::sort(id_index.begin(), id_index.begin() + indexed_jobs,
            [&candidate](const IndexedJob& left, const IndexedJob& right) noexcept {
              ++candidate.counts_.restore_id_comparisons;
              return left.id < right.id;
            });
  for (std::size_t index = 1; index < indexed_jobs; ++index) {
    if (id_index[index - 1U].id == id_index[index].id) {
      return corrupt();
    }
  }
  const auto lookup_job = [&candidate, &id_index, indexed_jobs](JobId id) noexcept {
    std::size_t first = 0;
    std::size_t count = indexed_jobs;
    while (count != 0U) {
      const auto step = count / 2U;
      const auto middle = first + step;
      ++candidate.counts_.restore_id_comparisons;
      if (id_index[middle].id < id) {
        first = middle + 1U;
        count -= step + 1U;
      } else {
        count = step;
      }
    }
    return first < indexed_jobs && id_index[first].id == id
               ? static_cast<std::size_t>(id_index[first].slot)
               : kMissing;
  };

  std::array<ResourceVector, kMaximumJobs> expected_child_allocated{};
  std::array<std::uint8_t, kMaximumJobs> expected_child_counts{};
  std::array<std::uint8_t, kMaximumJobs> parent_color{};
  for (const auto& indexed : std::span(id_index.data(), indexed_jobs)) {
    const auto slot = static_cast<std::size_t>(indexed.slot);
    const auto& job = candidate.jobs_[slot];
    if (!state_holds_lease(job.state) || job.descriptor.parent_lease == 0U) {
      continue;
    }
    const auto parent_slot = lookup_job(job.descriptor.parent_lease);
    if (parent_slot == kMissing || !state_holds_lease(candidate.jobs_[parent_slot].state) ||
        expected_child_counts[parent_slot] == std::numeric_limits<std::uint8_t>::max()) {
      return corrupt();
    }
    ResourceVector next{};
    if (!checked_add(expected_child_allocated[parent_slot], job.descriptor.resources, next) ||
        !fits(ResourceVector{}, next, candidate.jobs_[parent_slot].descriptor.resources)) {
      return corrupt();
    }
    expected_child_allocated[parent_slot] = next;
    ++expected_child_counts[parent_slot];
  }
  for (const auto& indexed : std::span(id_index.data(), indexed_jobs)) {
    const auto slot = static_cast<std::size_t>(indexed.slot);
    const auto& job = candidate.jobs_[slot];
    if (!(job.child_allocated == expected_child_allocated[slot]) ||
        job.child_count != expected_child_counts[slot]) {
      return corrupt();
    }
  }
  for (const auto& indexed : std::span(id_index.data(), indexed_jobs)) {
    auto slot = static_cast<std::size_t>(indexed.slot);
    if (parent_color[slot] != 0U) {
      continue;
    }
    std::array<std::uint8_t, kMaximumJobs> path{};
    std::size_t path_size = 0;
    while (slot != kMissing && parent_color[slot] == 0U) {
      parent_color[slot] = 1U;
      path[path_size++] = static_cast<std::uint8_t>(slot);
      const auto& job = candidate.jobs_[slot];
      slot = state_holds_lease(job.state) && job.descriptor.parent_lease != 0U
                 ? lookup_job(job.descriptor.parent_lease)
                 : kMissing;
    }
    if (slot != kMissing && parent_color[slot] == 1U) {
      return corrupt();
    }
    while (path_size != 0U) {
      parent_color[path[--path_size]] = 2U;
    }
  }

  std::array<std::array<std::uint8_t, kMaximumDependents>, kMaximumJobs>
      expected_dependents{};
  std::array<std::uint8_t, kMaximumJobs> expected_dependent_counts{};
  std::array<std::uint8_t, kMaximumJobs> dependency_indegree{};
  for (const auto& indexed : std::span(id_index.data(), indexed_jobs)) {
    const auto dependent_slot = static_cast<std::size_t>(indexed.slot);
    const auto& dependent = candidate.jobs_[dependent_slot];
    std::uint8_t unresolved = 0;
    for (std::size_t edge = 0; edge < dependent.descriptor.dependency_count; ++edge) {
      ++candidate.counts_.restore_dependency_edges;
      const auto edge_mask = static_cast<std::uint8_t>(1U << edge);
      const auto source_slot = lookup_job(dependent.descriptor.dependencies[edge]);
      if ((dependent.resolved_dependency_mask & edge_mask) != 0U) {
        if (source_slot != kMissing && candidate.jobs_[source_slot].state != JobState::Settled) {
          return corrupt();
        }
        continue;
      }
      if (source_slot == kMissing || candidate.jobs_[source_slot].state == JobState::Settled) {
        return corrupt();
      }
      if (expected_dependent_counts[source_slot] >= kMaximumDependents) {
        return corrupt();
      }
      expected_dependents[source_slot][expected_dependent_counts[source_slot]++] =
          static_cast<std::uint8_t>(dependent_slot);
      ++unresolved;
    }
    dependency_indegree[dependent_slot] = unresolved;
    const auto valid_mask = dependent.descriptor.dependency_count == 0U
                                ? 0U
                                : (1U << dependent.descriptor.dependency_count) - 1U;
    if ((static_cast<unsigned>(dependent.resolved_dependency_mask) & ~valid_mask) != 0U ||
        unresolved != dependent.remaining_dependencies) {
      return corrupt();
    }
  }
  for (const auto& indexed : std::span(id_index.data(), indexed_jobs)) {
    const auto slot = static_cast<std::size_t>(indexed.slot);
    const auto& job = candidate.jobs_[slot];
    if (job.dependent_count != expected_dependent_counts[slot]) {
      return corrupt();
    }
    auto expected = expected_dependents[slot];
    auto actual = job.dependents;
    std::sort(expected.begin(), expected.begin() + expected_dependent_counts[slot]);
    std::sort(actual.begin(), actual.begin() + job.dependent_count);
    for (std::size_t edge = 0; edge < job.dependent_count; ++edge) {
      if (expected[edge] != actual[edge]) {
        return corrupt();
      }
    }
  }
  std::array<std::uint8_t, kMaximumJobs> dependency_queue{};
  std::size_t dependency_head = 0;
  std::size_t dependency_tail = 0;
  for (const auto& indexed : std::span(id_index.data(), indexed_jobs)) {
    const auto slot = static_cast<std::size_t>(indexed.slot);
    if (dependency_indegree[slot] == 0U) {
      dependency_queue[dependency_tail++] = static_cast<std::uint8_t>(slot);
    }
  }
  std::size_t dependency_visited = 0;
  while (dependency_head < dependency_tail) {
    const auto slot = static_cast<std::size_t>(dependency_queue[dependency_head++]);
    ++dependency_visited;
    for (std::size_t edge = 0; edge < expected_dependent_counts[slot]; ++edge) {
      const auto dependent =
          static_cast<std::size_t>(expected_dependents[slot][edge]);
      if (dependency_indegree[dependent] == 0U) {
        return corrupt();
      }
      --dependency_indegree[dependent];
      if (dependency_indegree[dependent] == 0U) {
        dependency_queue[dependency_tail++] = static_cast<std::uint8_t>(dependent);
      }
    }
  }
  if (dependency_visited != active) {
    return corrupt();
  }

  std::array<bool, kMaximumJobs> heap_seen{};
  for (std::size_t index = 0; index < candidate.heap_size_; ++index) {
    const auto slot = static_cast<std::size_t>(candidate.heap_[index]);
    if (slot >= candidate.jobs_.size() || heap_seen[slot] ||
        !candidate.jobs_[slot].in_heap || candidate.jobs_[slot].heap_index != index) {
      return corrupt();
    }
    heap_seen[slot] = true;
    if (index != 0U && candidate.higher_priority(candidate.heap_[index],
                                                 candidate.heap_[(index - 1U) / 2U])) {
      return corrupt();
    }
  }
  for (std::size_t offset = 0; offset < candidate.receipt_size_; ++offset) {
    const auto receipt_index = (candidate.receipt_head_ + offset) % candidate.receipts_.size();
    const auto& receipt = candidate.receipts_[receipt_index];
    ResourceVector zero{};
    if (receipt.job == 0U || !valid_terminal_status(receipt.status) ||
        !fits(zero, receipt.actual_peak, receipt.reserved) ||
        (receipt.status == TerminalStatus::Succeeded &&
         (!receipt.output_validated || receipt.output_digest == 0U))) {
      return corrupt();
    }
  }
  ResourceVector zero{};
  if (active != candidate.active_jobs_ || heap_records != candidate.heap_size_ ||
      !(recomputed == candidate.host_reserved_) ||
      !fits(zero, candidate.host_reserved_, current_budget)) {
    return corrupt();
  }
  candidate.host_budget_ = current_budget;
  *this = candidate;
  fence_recovery();
  return Error::None;
}

void LatticeScheduler::fence_recovery() noexcept {
  ++fence_epoch_;
  if (fence_epoch_ == 0U) {
    fence_epoch_ = 1;
  }
  for (auto& job : jobs_) {
    if (job.state == JobState::Running) {
      job.state = JobState::CancelRequested;
    }
  }
}

JobState LatticeScheduler::state(JobId job) const noexcept {
  const auto slot = find_job(job);
  return slot == kMissing ? JobState::Empty : jobs_[slot].state;
}

}  // namespace latticewake::hpc
