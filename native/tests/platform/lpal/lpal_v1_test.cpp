#include "platform/lpal/capability_v1.hpp"
#include "platform/lpal/device_v1.hpp"
#include "platform/lpal/memory_v1.hpp"
#include "platform/lpal/sync_v1.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>

using namespace latticewake::platform::lpal;

namespace {

void cpu_safe_never_attempts_loader_or_resources() {
  const RuntimeCountersV1 counters{};
  const CapabilityReceiptV1 receipt = cpu_safe_capability_receipt_v1(9);
  const CapabilityValidationV1 validation =
      validate_capability_receipt_v1(receipt);
  assert(validation.ok());
  assert(validation.receipt_hash != 0);
  assert(!receipt.loader_attempted);
  assert(counters.loader_attempts == 0);
  assert(counters.instances_created == 0);
  assert(counters.devices_created == 0);
  assert(counters.live_allocations == 0);

  CapabilityReceiptV1 invalid = receipt;
  invalid.loader_attempted = true;
  assert(validate_capability_receipt_v1(invalid).error ==
         CapabilityErrorV1::InvalidFeatureCombination);
  invalid = receipt;
  invalid.device_generation = 0;
  assert(validate_capability_receipt_v1(invalid).error ==
         CapabilityErrorV1::MissingGeneration);
}

void exact_vulkan_receipt_validation() {
  CapabilityReceiptV1 receipt{};
  receipt.backend = BackendV1::Vulkan;
  receipt.loader_attempted = true;
  receipt.dynamic_rendering = true;
  receipt.synchronization2 = true;
  receipt.timeline_semaphore = true;
  receipt.storage_image_rgba8 = true;
  receipt.storage_image_r32_uint = true;
  receipt.robust_buffer_access = true;
  receipt.loader_api_version = (1U << 22U) | (3U << 12U);
  receipt.device_api_version = receipt.loader_api_version;
  receipt.vendor_id = 0x1002;
  receipt.device_id = 0x73ff;
  receipt.driver_version = 7;
  receipt.queue_family = 2;
  receipt.device_local_budget_bytes = kDeviceBudgetBytesV1;
  receipt.host_visible_budget_bytes = kHostBudgetBytesV1;
  receipt.shader_module_hash = 99;
  receipt.device_uuid[0] = 1;
  receipt.device_name = "fixture-device";
  receipt.driver_name = "fixture-driver";
  receipt.driver_info = "fixture-info";
  assert(validate_capability_receipt_v1(receipt).ok());

  CapabilityReceiptV1 stale = receipt;
  stale.device_uuid = {};
  assert(validate_capability_receipt_v1(stale).error ==
         CapabilityErrorV1::MissingIdentity);
  CapabilityReceiptV1 underspecified = receipt;
  underspecified.storage_image_r32_uint = false;
  assert(validate_capability_receipt_v1(underspecified).error ==
         CapabilityErrorV1::InvalidFeatureCombination);
}

void generation_failure_is_fail_closed() {
  DeviceGenerationV1 device{5, DeviceStateV1::CpuSafe};
  assert(device.mark_ready(5) == DeviceTransitionErrorV1::None);
  assert(device.may_submit(5));
  assert(!device.may_publish(4));
  const FallbackReceiptV1 fallback = device.mark_lost(5);
  assert(fallback.failed_generation == 5);
  assert(fallback.next_cpu_generation == 6);
  assert(fallback.cpu_safe_next_frame);
  assert(fallback.canonical_state_unchanged);
  assert(!device.may_submit(5));
  assert(device.recover(5) == DeviceTransitionErrorV1::StaleGeneration);
  assert(device.recover(6) == DeviceTransitionErrorV1::None);
  assert(device.state() == DeviceStateV1::CpuSafe);
  assert(device.mark_ready(5) == DeviceTransitionErrorV1::StaleGeneration);

  DeviceGenerationV1 exhausted{std::numeric_limits<std::uint64_t>::max(),
                               DeviceStateV1::Ready};
  const FallbackReceiptV1 exhausted_receipt =
      exhausted.mark_lost(std::numeric_limits<std::uint64_t>::max());
  assert(exhausted.state() == DeviceStateV1::Lost);
  assert(exhausted_receipt.failed_generation ==
         std::numeric_limits<std::uint64_t>::max());
  assert(exhausted_receipt.next_cpu_generation ==
         std::numeric_limits<std::uint64_t>::max());
  assert(exhausted_receipt.next_cpu_generation != 0);
  assert(exhausted_receipt.cpu_safe_next_frame);
  assert(exhausted_receipt.generation_exhausted);
  assert(exhausted.recover(std::numeric_limits<std::uint64_t>::max()) ==
         DeviceTransitionErrorV1::StaleGeneration);
}

void bounded_memory_seals_after_warmup() {
  MemoryLedgerV1 memory{};
  assert(memory.reserve(MemoryDomainV1::Device, 48U * 1024U * 1024U) ==
         MemoryErrorV1::None);
  assert(memory.reserve(MemoryDomainV1::Host, 12U * 1024U * 1024U) ==
         MemoryErrorV1::None);
  assert(memory.reserve(MemoryDomainV1::Device, 17U * 1024U * 1024U) ==
         MemoryErrorV1::BudgetExceeded);
  memory.seal_warmup();
  assert(memory.reserve(MemoryDomainV1::Host, 1) ==
         MemoryErrorV1::WarmupSealed);
  assert(memory.receipt().steady_state_allocation_attempts == 1);
  assert(memory.receipt().device_peak == 48U * 1024U * 1024U);
  assert(memory.receipt().host_peak == 12U * 1024U * 1024U);

  MemoryLedgerV1 invalid_domain{};
  const auto raw_zero = static_cast<MemoryDomainV1>(0);
  const auto raw_255 = static_cast<MemoryDomainV1>(255);
  assert(invalid_domain.reserve(raw_zero, 1) == MemoryErrorV1::InvalidDomain);
  assert(invalid_domain.reserve(raw_255, 1) == MemoryErrorV1::InvalidDomain);
  assert(invalid_domain.release(raw_zero, 1) == MemoryErrorV1::InvalidDomain);
  assert(invalid_domain.release(raw_255, 1) == MemoryErrorV1::InvalidDomain);
  assert(invalid_domain.receipt().device_reserved == 0);
  assert(invalid_domain.receipt().host_reserved == 0);
  assert(invalid_domain.receipt().warmup_allocations == 0);
}

void triple_context_tokens_are_generation_fenced() {
  FrameContextRingV1 ring{};
  const auto first = ring.acquire(7, 11);
  assert(ring.acquire(7, 11).error == SyncErrorV1::StaleFrame);
  assert(ring.acquire(7, 10).error == SyncErrorV1::StaleFrame);
  const auto second = ring.acquire(7, 12);
  const auto third = ring.acquire(7, 13);
  assert(first.ok() && second.ok() && third.ok());
  assert(ring.occupied() == kPersistentFrameContextCountV1);
  assert(ring.acquire(7, 14).error == SyncErrorV1::Backpressure);
  assert(ring.acquire(8, 1).error == SyncErrorV1::Backpressure);
  assert(ring.complete(first.token) == SyncErrorV1::None);
  assert(!ring.may_publish(first.token, 7));
  assert(ring.publish(first.token, 7) == SyncErrorV1::None);
  assert(ring.may_publish(first.token, 7));
  assert(!ring.may_publish(first.token, 8));
  assert(ring.cancel(first.token) == SyncErrorV1::StaleToken);
  assert(ring.release(first.token) == SyncErrorV1::None);
  assert(ring.release(first.token) == SyncErrorV1::StaleToken);

  assert(ring.invalidate_device(7) == SyncErrorV1::None);
  assert(ring.invalidate_device(7) == SyncErrorV1::DeviceLost);
  assert(ring.invalidate_device(6) == SyncErrorV1::InvalidGeneration);
  assert(ring.invalidate_device(8) == SyncErrorV1::InvalidGeneration);
  assert(ring.acquire(8, 1).error == SyncErrorV1::Backpressure);
  assert(!ring.may_publish(second.token, 7));
  assert(ring.publish(second.token, 7) == SyncErrorV1::Cancelled);
  assert(ring.release(second.token) == SyncErrorV1::None);
  assert(ring.release(third.token) == SyncErrorV1::None);
  assert(ring.occupied() == 0);
  assert(ring.acquire(7, 14).error == SyncErrorV1::DeviceLost);
  const auto recovered = ring.acquire(8, 1);
  assert(recovered.ok());
  assert(ring.invalidate_device(7) == SyncErrorV1::InvalidGeneration);
  assert(ring.acquire(7, 99).error == SyncErrorV1::DeviceLost);
  assert(ring.complete(recovered.token) == SyncErrorV1::None);
  assert(ring.publish(recovered.token, 8) == SyncErrorV1::None);
  assert(ring.may_publish(recovered.token, 8));

  FrameContextRingV1 cancellation_wins{};
  const auto cancelled = cancellation_wins.acquire(3, 1);
  assert(cancelled.ok());
  assert(cancellation_wins.complete(cancelled.token) == SyncErrorV1::None);
  assert(cancellation_wins.cancel(cancelled.token) == SyncErrorV1::None);
  assert(cancellation_wins.publish(cancelled.token, 3) ==
         SyncErrorV1::Cancelled);
  assert(!cancellation_wins.may_publish(cancelled.token, 3));
  assert(cancellation_wins.release(cancelled.token) == SyncErrorV1::None);
}

}  // namespace

int main() {
  cpu_safe_never_attempts_loader_or_resources();
  exact_vulkan_receipt_validation();
  generation_failure_is_fail_closed();
  bounded_memory_seals_after_warmup();
  triple_context_tokens_are_generation_fenced();
  std::cout << "LPAL v1 host contracts passed\n";
  return 0;
}
