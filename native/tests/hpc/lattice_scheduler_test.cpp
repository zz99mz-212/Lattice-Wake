#include <array>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

#include "hpc/lattice_scheduler.hpp"

namespace latticewake::hpc {

enum class SnapshotFault : std::uint8_t {
  DuplicateJobId,
  ParentAccounting,
  DependencyCycle,
  DependencyCount,
  ExecutorIdentity,
  HeapIndex,
};

struct SchedulerSnapshotTestAccess final {
  [[nodiscard]] static SchedulerSnapshot with_fault(const SchedulerSnapshot& source,
                                                    SnapshotFault fault) noexcept {
    LatticeScheduler image(ResourceVector{});
    std::memcpy(&image, source.payload.data(), sizeof(image));
    const auto slot_for = [&image](JobId id) noexcept {
      return image.find_job(id);
    };
    switch (fault) {
      case SnapshotFault::DuplicateJobId: {
        std::size_t first = std::numeric_limits<std::size_t>::max();
        std::size_t second = std::numeric_limits<std::size_t>::max();
        for (std::size_t slot = 0; slot < image.jobs_.size(); ++slot) {
          if (image.jobs_[slot].state == JobState::Empty) {
            continue;
          }
          if (first == std::numeric_limits<std::size_t>::max()) {
            first = slot;
          } else {
            second = slot;
            break;
          }
        }
        image.jobs_[second].descriptor.id = image.jobs_[first].descriptor.id;
        break;
      }
      case SnapshotFault::ParentAccounting: {
        const auto parent = slot_for(70);
        auto value = image.jobs_[parent].child_allocated.get(ResourceKind::ScratchBytes);
        image.jobs_[parent].child_allocated.set(ResourceKind::ScratchBytes, value + 1U);
        break;
      }
      case SnapshotFault::DependencyCycle: {
        const auto source_slot = slot_for(80);
        const auto dependent_slot = slot_for(81);
        auto& source_job = image.jobs_[source_slot];
        auto& dependent_job = image.jobs_[dependent_slot];
        image.heap_size_ = 0;
        source_job.in_heap = false;
        source_job.state = JobState::WaitingDependencies;
        source_job.descriptor.dependencies[0] = dependent_job.descriptor.id;
        source_job.descriptor.dependency_count = 1;
        source_job.remaining_dependencies = 1;
        dependent_job.dependents[dependent_job.dependent_count++] =
            static_cast<std::uint8_t>(source_slot);
        break;
      }
      case SnapshotFault::DependencyCount: {
        const auto dependent = slot_for(81);
        ++image.jobs_[dependent].remaining_dependencies;
        break;
      }
      case SnapshotFault::ExecutorIdentity:
        image.executors_[0].backend = Backend::Network;
        break;
      case SnapshotFault::HeapIndex: {
        const auto slot = static_cast<std::size_t>(image.heap_[0]);
        ++image.jobs_[slot].heap_index;
        break;
      }
    }
    return image.snapshot();
  }
};

}  // namespace latticewake::hpc

namespace {

using namespace latticewake::hpc;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

ResourceVector resources(std::uint64_t cpu = 1, std::uint64_t scratch = 64) {
  ResourceVector value{};
  value.set(ResourceKind::CpuSlots, cpu);
  value.set(ResourceKind::NativeThreads, cpu);
  value.set(ResourceKind::ScratchBytes, scratch);
  return value;
}

ResourceVector generous_budget() {
  auto value = resources(64, 1U << 20U);
  value.set(ResourceKind::DeviceBytes, 1U << 20U);
  value.set(ResourceKind::GpuQueues, 2);
  return value;
}

ExecutorDescriptor scalar(std::uint32_t generation = 1, std::uint64_t p95 = 100) {
  return ExecutorDescriptor{.ref = {ExecutorId::ScalarCpu, generation},
                            .backend = Backend::ScalarCpu,
                            .implementation_digest = 0x101,
                            .module_or_binary_digest = 0x102,
                            .measurement_digest = 0x103,
                            .total_path_p95_ns = p95,
                            .maximum_workers = 1,
                            .capability_present = true,
                            .certified = true,
                            .cpu_parity_passed = true,
                            .measured_benefit = true};
}

ExecutorDescriptor parallel(std::uint32_t generation = 1, std::uint64_t p95 = 50,
                            std::uint32_t workers = 4) {
  return ExecutorDescriptor{.ref = {ExecutorId::DeterministicParallelCpu, generation},
                            .backend = Backend::ParallelCpu,
                            .implementation_digest = 0x201,
                            .module_or_binary_digest = 0x202,
                            .measurement_digest = 0x203,
                            .total_path_p95_ns = p95,
                            .maximum_workers = workers,
                            .capability_present = true,
                            .certified = true,
                            .cpu_parity_passed = true,
                            .measured_benefit = true};
}

ExecutorDescriptor spirv(std::uint32_t generation = 1, std::uint64_t p95 = 40) {
  return ExecutorDescriptor{.ref = {ExecutorId::SpirvCompute, generation},
                            .backend = Backend::Spirv,
                            .implementation_digest = 0x501,
                            .module_or_binary_digest = 0x502,
                            .measurement_digest = 0x503,
                            .total_path_p95_ns = p95,
                            .maximum_workers = 1,
                            .capability_present = true,
                            .certified = true,
                            .cpu_parity_passed = true,
                            .measured_benefit = true};
}

JobDescriptor job(JobId id, std::uint64_t sequence, ResourceVector requested = resources()) {
  JobDescriptor value{};
  value.id = id;
  value.workload = WorkloadKind::PhysicsCandidate;
  value.service_class = ServiceClass::Background;
  value.fair_lane = 0;
  value.fair_weight = 1;
  value.submission_sequence = sequence;
  value.expected_duration_ns = 100;
  value.reproducibility_key = 0x8000 + id;
  value.input_digest = 0x9000 + id;
  value.output_contract_digest = 0xa000 + id;
  value.work_units = 64;
  value.maximum_batch_units = 16;
  value.cancellation_poll_units = 4;
  value.output_admission = OutputAdmission::DerivedConsumer;
  value.resources = requested;
  value.candidates[0] = {ExecutorId::ScalarCpu, 1};
  value.candidate_count = 1;
  value.scalar_fallback = {ExecutorId::ScalarCpu, 1};
  return value;
}

void register_scalar(LatticeScheduler& scheduler) {
  expect(scheduler.register_executor(scalar()) == Error::None, "scalar executor registers");
}

void queue(LatticeScheduler& scheduler, const JobDescriptor& descriptor,
           std::uint64_t now = 0) {
  expect(scheduler.describe(descriptor) == Error::None, "job describes");
  expect(scheduler.admit(descriptor.id, now) == Error::None, "job admits");
  expect(scheduler.prepare(descriptor.id) == Error::None, "job prepares");
  expect(scheduler.commit(descriptor.id) == Error::None, "job commits");
}

TerminalReport success(ResourceVector actual = resources()) {
  return TerminalReport{.status = TerminalStatus::Succeeded,
                        .output_digest = 0xb001,
                        .actual_peak = actual,
                        .output_validated = true,
                        .parity_verified = true};
}

TerminalReport cancelled(TerminalStatus status = TerminalStatus::Cancelled) {
  return TerminalReport{.status = status,
                        .output_digest = 0,
                        .actual_peak = {},
                        .output_validated = false,
                        .parity_verified = false};
}

void finish_started(LatticeScheduler& scheduler, const StartResult& started) {
  expect(started.error == Error::None, "queued job starts");
  if (started.error != Error::None) {
    return;
  }
  expect(scheduler.settle(started.token.job, &started.token, success()) == Error::None,
         "started job settles with validated receipt");
  expect(scheduler.release(started.token.job) == Error::None, "settled job releases");
}

void cancel_and_release(LatticeScheduler& scheduler, JobId id,
                        TerminalStatus terminal = TerminalStatus::Cancelled) {
  if (scheduler.state(id) != JobState::CancelRequested) {
    expect(scheduler.cancel(id) == Error::None, "job accepts cancellation");
  }
  expect(scheduler.acknowledge_cancel(id) == Error::None, "cancellation acknowledges");
  const auto report = cancelled(terminal);
  expect(scheduler.settle(id, nullptr, report) == Error::None, "cancelled job settles");
  expect(scheduler.release(id) == Error::None, "cancelled job releases");
}

void test_checked_resource_arithmetic() {
  ResourceVector left{};
  ResourceVector right{};
  ResourceVector output{};
  left.set(ResourceKind::ScratchBytes, std::numeric_limits<std::uint64_t>::max());
  right.set(ResourceKind::ScratchBytes, 1);
  output.set(ResourceKind::CpuSlots, 19);
  expect(!checked_add(left, right, output) && output.get(ResourceKind::CpuSlots) == 19,
         "overflow rejects atomically");
  expect(!checked_subtract(ResourceVector{}, right, output) &&
             output.get(ResourceKind::CpuSlots) == 19,
         "underflow rejects atomically");
}

void test_bounded_queue_and_descriptor_gate() {
  LatticeScheduler scheduler(generous_budget());
  register_scalar(scheduler);
  auto invalid = job(1, 1);
  invalid.resources = {};
  expect(scheduler.describe(invalid) == Error::InvalidDescriptor,
         "resource-free work is rejected");
  invalid = job(1, 1);
  invalid.cancellation_poll_units = invalid.maximum_batch_units + 1U;
  expect(scheduler.describe(invalid) == Error::InvalidDescriptor,
         "work without a bounded cooperative cancellation cadence is rejected");
  for (std::size_t index = 0; index < kMaximumJobs; ++index) {
    const auto id = static_cast<JobId>(index + 1U);
    queue(scheduler, job(id, id));
  }
  expect(scheduler.ready_jobs() == kMaximumReadyJobs,
         "ready heap reaches its declared fixed capacity without hidden allocation");
  expect(scheduler.describe(job(999, 999)) == Error::Backpressure,
         "full fixed ready/job table returns backpressure");
}

void test_stable_order_weighted_fairness_and_log_heap() {
  LatticeScheduler scheduler(generous_budget());
  register_scalar(scheduler);
  auto slow_lane = job(10, 10);
  slow_lane.fair_lane = 0;
  slow_lane.fair_weight = 1;
  auto favored_lane = job(11, 11);
  favored_lane.fair_lane = 1;
  favored_lane.fair_weight = 4;
  auto earlier_sequence = job(12, 1);
  earlier_sequence.fair_lane = 2;
  earlier_sequence.fair_weight = 1;
  earlier_sequence.expected_duration_ns = 100;
  queue(scheduler, slow_lane);
  queue(scheduler, favored_lane);
  queue(scheduler, earlier_sequence);

  const auto first = scheduler.start_next(0);
  expect(first.error == Error::None && first.token.job == 11,
         "weighted lane receives the lower deterministic virtual finish");
  finish_started(scheduler, first);
  const auto second = scheduler.start_next(0);
  expect(second.error == Error::None && second.token.job == 12,
         "submission sequence breaks equal virtual-finish ties");
  finish_started(scheduler, second);
  finish_started(scheduler, scheduler.start_next(0));
  const auto counts = scheduler.operation_counts();
  expect(counts.heap_comparisons <= 16,
         "three-job heap work remains logarithmic, with observable comparison count");
}

void test_parent_lease_cancel_and_budget_contraction() {
  LatticeScheduler scheduler(generous_budget());
  register_scalar(scheduler);
  auto parent = job(20, 1, resources(4, 100));
  queue(scheduler, parent);
  const auto reserved_parent = scheduler.host_reserved();

  auto child = job(21, 2, resources(2, 40));
  child.parent_lease = 20;
  expect(scheduler.describe(child) == Error::None && scheduler.admit(21, 0) == Error::None &&
             scheduler.prepare(21) == Error::None,
         "child prepares from parent lease");
  expect(scheduler.host_reserved() == reserved_parent,
         "child reservation is not double-counted against host");

  auto excessive_child = job(22, 3, resources(3, 70));
  excessive_child.parent_lease = 20;
  expect(scheduler.describe(excessive_child) == Error::None &&
             scheduler.admit(22, 0) == Error::None &&
             scheduler.prepare(22) == Error::ParentLeaseRejected,
         "children cannot exceed the remaining parent lease");

  expect(scheduler.cancel(21) == Error::None,
         "prepared child can be cancelled before commitment");
  expect(scheduler.host_reserved() == reserved_parent,
         "cancellation retains the lease until terminal settlement and release");
  expect(scheduler.acknowledge_cancel(21) == Error::None &&
             scheduler.settle(21, nullptr, cancelled()) == Error::None,
         "cancelled child reaches terminal settlement");
  expect(scheduler.host_reserved() == reserved_parent,
         "settlement alone does not publish resource release");
  expect(scheduler.cancel(20) == Error::None &&
             scheduler.acknowledge_cancel(20) == Error::None &&
             scheduler.settle(20, nullptr, cancelled()) == Error::None &&
             scheduler.release(20) == Error::ParentStillHasChildren,
         "parent lease cannot release while a child still owns a sublease");
  expect(scheduler.release(21) == Error::None, "child release returns its parent sublease");

  auto contracted = generous_budget();
  contracted.set(ResourceKind::CpuSlots, 3);
  contracted.set(ResourceKind::NativeThreads, 3);
  expect(scheduler.contract_host_budget(contracted) == Error::BudgetExceeded,
         "host budget cannot contract below a live root lease");
  expect(scheduler.release(20) == Error::None,
         "parent releases after children have released");
  expect(scheduler.contract_host_budget(contracted) == Error::None,
         "host budget contracts after live reservations drain");
}

void test_deadline_dependency_and_terminal_validation() {
  LatticeScheduler scheduler(generous_budget());
  register_scalar(scheduler);
  auto expired = job(30, 1);
  expired.deadline_tick = 5;
  queue(scheduler, expired, 5);
  expect(scheduler.start_next(6).error == Error::DeadlineExpired &&
             scheduler.state(30) == JobState::CancelRequested,
         "missed start deadline cancels rather than silently running late");
  cancel_and_release(scheduler, 30, TerminalStatus::DeadlineMissed);

  auto source = job(31, 2);
  queue(scheduler, source);
  auto dependent = job(32, 3);
  dependent.dependencies[0] = 31;
  dependent.dependency_count = 1;
  queue(scheduler, dependent);
  expect(scheduler.state(32) == JobState::WaitingDependencies,
         "dependency holds committed work outside the ready heap");
  const auto source_start = scheduler.start_next(0);
  expect(source_start.token.job == 31, "ready dependency starts first");
  auto oversized = success(resources(2, 64));
  expect(scheduler.settle(31, &source_start.token, oversized) == Error::InvalidReceipt,
         "actual resource use above the lease rejects");
  expect(scheduler.settle(31, &source_start.token, success()) == Error::None,
         "valid terminal report settles dependency");
  expect(scheduler.state(32) == JobState::Committed,
         "successful dependency activates its exact bounded dependents");
  expect(scheduler.release(31) == Error::None, "dependency releases after settlement");
  finish_started(scheduler, scheduler.start_next(0));
  expect(scheduler.operation_counts().dependency_edges_visited == 1,
         "dependency completion touches only registered fan-out edges");
}

StartResult run_placement(ExecutorDescriptor candidate, ExecutorRef candidate_ref,
                          std::uint64_t id = 40) {
  LatticeScheduler scheduler(generous_budget());
  register_scalar(scheduler);
  expect(scheduler.register_executor(candidate) == Error::None, "candidate registers as metadata");
  auto descriptor = job(id, id, resources(6, 64));
  descriptor.candidates[0] = candidate_ref;
  descriptor.candidates[1] = {ExecutorId::ScalarCpu, 1};
  descriptor.candidate_count = 2;
  queue(scheduler, descriptor);
  return scheduler.start_next(0);
}

void test_cpu_fallback_and_deterministic_placement() {
  auto capability_only = spirv();
  capability_only.certified = false;
  auto started = run_placement(capability_only, capability_only.ref, 40);
  expect(started.error == Error::None && started.token.executor.id == ExecutorId::ScalarCpu,
         "SPIR-V capability without certification falls back to scalar CPU");

  auto no_parity = spirv();
  no_parity.cpu_parity_passed = false;
  started = run_placement(no_parity, no_parity.ref, 41);
  expect(started.token.executor.id == ExecutorId::ScalarCpu,
         "SPIR-V candidate without CPU parity is never selected");

  auto no_benefit = spirv();
  no_benefit.measured_benefit = false;
  started = run_placement(no_benefit, no_benefit.ref, 42);
  expect(started.token.executor.id == ExecutorId::ScalarCpu,
         "SPIR-V candidate without total-path benefit evidence is never selected");

  auto tied = spirv(1, 100);
  started = run_placement(tied, tied.ref, 43);
  expect(started.token.executor.id == ExecutorId::ScalarCpu,
         "CPU wins an equal-latency tie deterministically");

  auto measured = spirv();
  started = run_placement(measured, measured.ref, 44);
  expect(started.token.executor.id == ExecutorId::SpirvCompute,
         "fully evidenced lower-latency SPIR-V metadata becomes a placement candidate");

  auto cpu_parallel = parallel(1, 50, 4);
  started = run_placement(cpu_parallel, cpu_parallel.ref, 45);
  expect(started.token.executor.id == ExecutorId::DeterministicParallelCpu &&
             started.token.worker_count == 4,
         "parallel worker count is a deterministic minimum of request, executor, and host caps");

  auto constrained_host = generous_budget();
  constrained_host.set(ResourceKind::CpuSlots, 8);
  constrained_host.set(ResourceKind::NativeThreads, 3);
  LatticeScheduler worker_scheduler(constrained_host);
  register_scalar(worker_scheduler);
  expect(worker_scheduler.register_executor(parallel(1, 30, 4)) == Error::None,
         "parallel worker fixture registers");
  auto constrained = job(46, 46, resources(6, 64));
  constrained.resources.set(ResourceKind::NativeThreads, 2);
  constrained.candidates[0] = {ExecutorId::DeterministicParallelCpu, 1};
  constrained.candidates[1] = {ExecutorId::ScalarCpu, 1};
  constrained.candidate_count = 2;
  queue(worker_scheduler, constrained);
  expect(worker_scheduler.start_next(0).token.worker_count == 2,
         "worker count also honors the admitted native-thread lease");

  LatticeScheduler zero_worker_scheduler(constrained_host);
  register_scalar(zero_worker_scheduler);
  auto zero_threads = job(47, 47);
  zero_threads.resources.set(ResourceKind::NativeThreads, 0);
  queue(zero_worker_scheduler, zero_threads);
  expect(zero_worker_scheduler.start_next(0).error == Error::BudgetExceeded &&
             zero_worker_scheduler.state(47) == JobState::CancelRequested,
         "zero admitted worker capacity fails closed instead of coercing to one");
}

void test_bounded_aging_and_protected_deadline() {
  LatticeScheduler scheduler(generous_budget());
  register_scalar(scheduler);
  auto offline = job(60, 1);
  offline.service_class = ServiceClass::Offline;
  offline.work_units = 1;
  offline.maximum_batch_units = 1;
  offline.cancellation_poll_units = 1;
  queue(scheduler, offline);

  std::size_t higher_class_dispatches = 0;
  bool offline_started = false;
  for (std::size_t turn = 0; turn <= kServiceStarvationDispatchBounds[7]; ++turn) {
    auto simulation = job(static_cast<JobId>(100U + turn),
                          static_cast<std::uint64_t>(100U + turn));
    simulation.service_class = ServiceClass::Simulation;
    simulation.work_units = 1;
    simulation.maximum_batch_units = 1;
    simulation.cancellation_poll_units = 1;
    queue(scheduler, simulation);
    const auto started = scheduler.start_next(0);
    expect(started.error == Error::None, "continuous high-class fixture starts one job");
    if (started.token.job == 60) {
      offline_started = true;
      finish_started(scheduler, started);
      break;
    }
    ++higher_class_dispatches;
    finish_started(scheduler, started);
    TerminalReceipt discarded{};
    expect(scheduler.pop_receipt(discarded), "aging fixture drains bounded receipt queue");
  }
  expect(offline_started &&
             higher_class_dispatches <= kServiceStarvationDispatchBounds[7],
         "continuous non-deadline simulation work cannot starve an admitted offline job");

  LatticeScheduler deadline_scheduler(generous_budget());
  register_scalar(deadline_scheduler);
  auto old_background = job(200, 1);
  old_background.service_class = ServiceClass::Offline;
  queue(deadline_scheduler, old_background);
  auto protected_simulation = job(201, 2);
  protected_simulation.service_class = ServiceClass::Simulation;
  protected_simulation.deadline_tick = 10;
  queue(deadline_scheduler, protected_simulation);
  expect(deadline_scheduler.start_next(0).token.job == 201,
         "explicit simulation deadline remains protected ahead of aging debt");
}

void test_restore_structure_and_complexity() {
  LatticeScheduler many(generous_budget());
  register_scalar(many);
  for (std::size_t index = 0; index < kMaximumJobs; ++index) {
    const auto id = static_cast<JobId>(1000U + (kMaximumJobs - index));
    expect(many.describe(job(id, id)) == Error::None,
           "restore-complexity fixture fills a descriptor slot");
  }
  const auto many_snapshot = many.snapshot();
  LatticeScheduler restored_many(generous_budget());
  expect(restored_many.restore(many_snapshot) == Error::None,
         "maximum active-job snapshot restores");
  const auto counts = restored_many.operation_counts();
  expect(counts.restore_jobs_visited == kMaximumJobs &&
             counts.restore_id_comparisons <= kMaximumJobs * 16U,
         "restore duplicate detection is bounded O(N log N), not all-pairs");
  const auto duplicate = SchedulerSnapshotTestAccess::with_fault(
      many_snapshot, SnapshotFault::DuplicateJobId);
  expect(restored_many.restore(duplicate) == Error::SnapshotCorrupt,
         "checksum-correct duplicate job identity fails structural restore");

  LatticeScheduler parent_fixture(generous_budget());
  register_scalar(parent_fixture);
  queue(parent_fixture, job(70, 1, resources(4, 100)));
  auto child = job(71, 2, resources(2, 40));
  child.parent_lease = 70;
  expect(parent_fixture.describe(child) == Error::None &&
             parent_fixture.admit(71, 0) == Error::None &&
             parent_fixture.prepare(71) == Error::None,
         "parent snapshot fixture prepares a child lease");
  const auto bad_parent = SchedulerSnapshotTestAccess::with_fault(
      parent_fixture.snapshot(), SnapshotFault::ParentAccounting);
  expect(parent_fixture.restore(bad_parent) == Error::SnapshotCorrupt,
         "checksum-correct parent child-allocation mismatch fails restore");

  LatticeScheduler dependency_fixture(generous_budget());
  register_scalar(dependency_fixture);
  queue(dependency_fixture, job(80, 1));
  auto dependent = job(81, 2);
  dependent.dependencies[0] = 80;
  dependent.dependency_count = 1;
  queue(dependency_fixture, dependent);
  const auto dependency_snapshot = dependency_fixture.snapshot();
  const auto bad_count = SchedulerSnapshotTestAccess::with_fault(
      dependency_snapshot, SnapshotFault::DependencyCount);
  expect(dependency_fixture.restore(bad_count) == Error::SnapshotCorrupt,
         "checksum-correct dependency count mismatch fails restore");
  const auto dependency_cycle = SchedulerSnapshotTestAccess::with_fault(
      dependency_snapshot, SnapshotFault::DependencyCycle);
  expect(dependency_fixture.restore(dependency_cycle) == Error::SnapshotCorrupt,
         "checksum-correct dependency cycle fails restore");

  LatticeScheduler identity_fixture(generous_budget());
  register_scalar(identity_fixture);
  queue(identity_fixture, job(90, 1));
  const auto identity_snapshot = identity_fixture.snapshot();
  const auto bad_executor = SchedulerSnapshotTestAccess::with_fault(
      identity_snapshot, SnapshotFault::ExecutorIdentity);
  expect(identity_fixture.restore(bad_executor) == Error::SnapshotCorrupt,
         "checksum-correct executor ID/backend mismatch fails restore");
  const auto bad_heap = SchedulerSnapshotTestAccess::with_fault(
      identity_snapshot, SnapshotFault::HeapIndex);
  expect(identity_fixture.restore(bad_heap) == Error::SnapshotCorrupt,
         "checksum-correct heap/index mismatch fails restore");
}

void test_quarantine_stale_generation_snapshot_and_receipts() {
  LatticeScheduler scheduler(generous_budget());
  register_scalar(scheduler);
  expect(scheduler.register_executor(spirv()) == Error::None, "SPIR-V metadata registers");
  auto descriptor = job(50, 1);
  descriptor.candidates[0] = {ExecutorId::SpirvCompute, 1};
  descriptor.candidates[1] = {ExecutorId::ScalarCpu, 1};
  descriptor.candidate_count = 2;
  queue(scheduler, descriptor);
  const auto started = scheduler.start_next(0);
  expect(started.token.executor.id == ExecutorId::SpirvCompute,
         "measured SPIR-V candidate is selected before quarantine");

  const auto saved = scheduler.snapshot();
  const auto old_epoch = scheduler.fence_epoch();
  expect(scheduler.restore(saved) == Error::None && scheduler.fence_epoch() == old_epoch + 1U &&
             scheduler.state(50) == JobState::CancelRequested,
         "restore fences the previous executor and cancels unreconciled running work");
  expect(scheduler.settle(50, &started.token, cancelled(TerminalStatus::ExecutorLost)) ==
             Error::StaleFence,
         "pre-recovery start token cannot settle across a fence");
  cancel_and_release(scheduler, 50, TerminalStatus::ExecutorLost);
  TerminalReceipt receipt{};
  expect(scheduler.pop_receipt(receipt) && receipt.job == 50 &&
             receipt.status == TerminalStatus::ExecutorLost,
         "release publishes one bounded terminal receipt");

  auto corrupt = saved;
  corrupt.payload[0] ^= std::byte{0x01};
  expect(scheduler.restore(corrupt) == Error::SnapshotCorrupt && scheduler.active_jobs() == 0 &&
             scheduler.host_reserved().empty(),
         "corrupted snapshot fails closed to a fresh bounded scheduler");

  LatticeScheduler generation_scheduler(generous_budget());
  register_scalar(generation_scheduler);
  expect(generation_scheduler.register_executor(spirv(1)) == Error::None,
         "first executor generation registers");
  auto stale_job = job(51, 1);
  stale_job.candidates[0] = {ExecutorId::SpirvCompute, 1};
  stale_job.candidates[1] = {ExecutorId::ScalarCpu, 1};
  stale_job.candidate_count = 2;
  expect(generation_scheduler.describe(stale_job) == Error::None,
         "job can describe against current generation");
  expect(generation_scheduler.register_executor(spirv(2)) == Error::None,
         "new immutable executor generation fences old identity");
  expect(generation_scheduler.admit(51, 0) == Error::None,
         "stale optional candidate does not remove the mandatory CPU fallback");
  expect(generation_scheduler.prepare(51) == Error::None &&
             generation_scheduler.commit(51) == Error::None,
         "fallback job still commits");
  const auto fallback = generation_scheduler.start_next(0);
  expect(fallback.token.executor.id == ExecutorId::ScalarCpu,
         "stale accelerator generation cannot be selected");

  LatticeScheduler quarantine_scheduler(generous_budget());
  register_scalar(quarantine_scheduler);
  expect(quarantine_scheduler.register_executor(spirv()) == Error::None,
         "quarantine fixture registers accelerator");
  expect(quarantine_scheduler.quarantine_executor({ExecutorId::SpirvCompute, 1}) == Error::None,
         "registered executor can be quarantined");
  auto quarantined_job = job(52, 1);
  quarantined_job.candidates[0] = {ExecutorId::SpirvCompute, 1};
  quarantined_job.candidates[1] = {ExecutorId::ScalarCpu, 1};
  quarantined_job.candidate_count = 2;
  queue(quarantine_scheduler, quarantined_job);
  expect(quarantine_scheduler.start_next(0).token.executor.id == ExecutorId::ScalarCpu,
         "quarantined accelerator forces CPU fallback");
}

}  // namespace

int main() {
  test_checked_resource_arithmetic();
  test_bounded_queue_and_descriptor_gate();
  test_stable_order_weighted_fairness_and_log_heap();
  test_parent_lease_cancel_and_budget_contraction();
  test_deadline_dependency_and_terminal_validation();
  test_cpu_fallback_and_deterministic_placement();
  test_bounded_aging_and_protected_deadline();
  test_restore_structure_and_complexity();
  test_quarantine_stale_generation_snapshot_and_receipts();
  if (failures == 0) {
    std::cout << "lattice HPC scheduler focused tests passed\n";
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
