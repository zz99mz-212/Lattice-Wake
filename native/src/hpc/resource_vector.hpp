#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace latticewake::hpc {

// Units are deliberately explicit. A caller cannot smuggle an untyped scalar
// into admission and the scheduler never performs unit conversion.
enum class ResourceKind : std::uint8_t {
  CpuSlots = 0,
  NativeThreads,
  FileDescriptors,
  ControlBytes,
  InputBytes,
  OutputBytes,
  RetainedBytes,
  ScratchBytes,
  PinnedHostBytes,
  DeviceBytes,
  IoBytes,
  IoOperations,
  GpuQueues,
  CodecSurfaces,
  Count,
};

constexpr std::size_t kResourceKindCount =
    static_cast<std::size_t>(ResourceKind::Count);

struct ResourceVector final {
  std::array<std::uint64_t, kResourceKindCount> values{};

  [[nodiscard]] constexpr std::uint64_t get(ResourceKind kind) const noexcept {
    return values[static_cast<std::size_t>(kind)];
  }

  constexpr void set(ResourceKind kind, std::uint64_t value) noexcept {
    values[static_cast<std::size_t>(kind)] = value;
  }

  [[nodiscard]] constexpr bool empty() const noexcept {
    for (const auto value : values) {
      if (value != 0U) {
        return false;
      }
    }
    return true;
  }
};

[[nodiscard]] constexpr bool fits(const ResourceVector& used,
                                  const ResourceVector& requested,
                                  const ResourceVector& budget) noexcept {
  for (std::size_t index = 0; index < kResourceKindCount; ++index) {
    if (requested.values[index] > budget.values[index] ||
        used.values[index] > budget.values[index] - requested.values[index]) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] constexpr bool checked_add(const ResourceVector& left,
                                         const ResourceVector& right,
                                         ResourceVector& output) noexcept {
  ResourceVector candidate{};
  for (std::size_t index = 0; index < kResourceKindCount; ++index) {
    if (right.values[index] >
        std::numeric_limits<std::uint64_t>::max() - left.values[index]) {
      return false;
    }
    candidate.values[index] = left.values[index] + right.values[index];
  }
  output = candidate;
  return true;
}

[[nodiscard]] constexpr bool checked_subtract(const ResourceVector& left,
                                              const ResourceVector& right,
                                              ResourceVector& output) noexcept {
  ResourceVector candidate{};
  for (std::size_t index = 0; index < kResourceKindCount; ++index) {
    if (right.values[index] > left.values[index]) {
      return false;
    }
    candidate.values[index] = left.values[index] - right.values[index];
  }
  output = candidate;
  return true;
}

[[nodiscard]] constexpr bool operator==(const ResourceVector& left,
                                        const ResourceVector& right) noexcept {
  return left.values == right.values;
}

}  // namespace latticewake::hpc
