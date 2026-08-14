#include "platform/lpal/memory_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::platform::lpal {

MemoryLedgerV1::MemoryLedgerV1(MemoryBudgetV1 budget) noexcept
    : budget_(budget) {}

MemoryErrorV1 MemoryLedgerV1::reserve(MemoryDomainV1 domain,
                                      std::size_t bytes) noexcept {
  if (domain != MemoryDomainV1::Device && domain != MemoryDomainV1::Host) {
    return MemoryErrorV1::InvalidDomain;
  }
  if (bytes == 0) return MemoryErrorV1::InvalidRequest;
  if (receipt_.warmup_sealed) {
    ++receipt_.steady_state_allocation_attempts;
    return MemoryErrorV1::WarmupSealed;
  }
  std::size_t* current = domain == MemoryDomainV1::Device
                             ? &receipt_.device_reserved
                             : &receipt_.host_reserved;
  std::size_t* peak = domain == MemoryDomainV1::Device
                          ? &receipt_.device_peak
                          : &receipt_.host_peak;
  const std::size_t limit = domain == MemoryDomainV1::Device
                                ? budget_.device_bytes
                                : budget_.host_bytes;
  if (bytes > std::numeric_limits<std::size_t>::max() - *current) {
    return MemoryErrorV1::Overflow;
  }
  if (*current + bytes > limit) return MemoryErrorV1::BudgetExceeded;
  *current += bytes;
  *peak = std::max(*peak, *current);
  ++receipt_.warmup_allocations;
  return MemoryErrorV1::None;
}

MemoryErrorV1 MemoryLedgerV1::release(MemoryDomainV1 domain,
                                      std::size_t bytes) noexcept {
  if (domain != MemoryDomainV1::Device && domain != MemoryDomainV1::Host) {
    return MemoryErrorV1::InvalidDomain;
  }
  if (bytes == 0) return MemoryErrorV1::InvalidRequest;
  std::size_t* current = domain == MemoryDomainV1::Device
                             ? &receipt_.device_reserved
                             : &receipt_.host_reserved;
  if (bytes > *current) return MemoryErrorV1::ReleaseUnderflow;
  *current -= bytes;
  return MemoryErrorV1::None;
}

void MemoryLedgerV1::seal_warmup() noexcept { receipt_.warmup_sealed = true; }

const MemoryReceiptV1& MemoryLedgerV1::receipt() const noexcept {
  return receipt_;
}

const MemoryBudgetV1& MemoryLedgerV1::budget() const noexcept { return budget_; }

}  // namespace latticewake::platform::lpal
