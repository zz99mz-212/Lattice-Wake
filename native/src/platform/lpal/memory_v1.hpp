#pragma once

#include <cstddef>
#include <cstdint>

namespace latticewake::platform::lpal {

inline constexpr std::size_t kDeviceBudgetBytesV1 = 64U * 1024U * 1024U;
inline constexpr std::size_t kHostBudgetBytesV1 = 16U * 1024U * 1024U;

enum class MemoryDomainV1 : std::uint8_t {
  Device = 1,
  Host = 2,
};

enum class MemoryErrorV1 : std::uint8_t {
  None = 0,
  InvalidDomain,
  InvalidRequest,
  Overflow,
  BudgetExceeded,
  WarmupSealed,
  ReleaseUnderflow,
};

struct MemoryBudgetV1 final {
  std::size_t device_bytes{kDeviceBudgetBytesV1};
  std::size_t host_bytes{kHostBudgetBytesV1};
};

struct MemoryReceiptV1 final {
  std::size_t device_reserved{};
  std::size_t host_reserved{};
  std::size_t device_peak{};
  std::size_t host_peak{};
  std::size_t warmup_allocations{};
  std::size_t steady_state_allocation_attempts{};
  bool warmup_sealed{};
};

class MemoryLedgerV1 final {
 public:
  explicit MemoryLedgerV1(MemoryBudgetV1 budget = {}) noexcept;

  [[nodiscard]] MemoryErrorV1 reserve(MemoryDomainV1 domain,
                                      std::size_t bytes) noexcept;
  [[nodiscard]] MemoryErrorV1 release(MemoryDomainV1 domain,
                                      std::size_t bytes) noexcept;
  void seal_warmup() noexcept;
  [[nodiscard]] const MemoryReceiptV1& receipt() const noexcept;
  [[nodiscard]] const MemoryBudgetV1& budget() const noexcept;

 private:
  MemoryBudgetV1 budget_{};
  MemoryReceiptV1 receipt_{};
};

}  // namespace latticewake::platform::lpal
