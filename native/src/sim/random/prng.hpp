#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace latticewake::sim {

class Simulation;

// SplitMix64 is specified entirely with uint64_t operations.  It is named and
// pinned here rather than delegated to a platform RNG or a standard library
// distribution whose sequence is not a simulation contract.
class SplitMix64 final {
 public:
  explicit SplitMix64(std::uint64_t state = 0) noexcept : state_(state) {}

  [[nodiscard]] std::uint64_t next_u64() noexcept;
  [[nodiscard]] std::uint64_t state() const noexcept { return state_; }

 private:
  std::uint64_t state_;
};

enum class RandomDomain : std::size_t {
  World = 0,
  Spawn,
  Loot,
  Ai,
  Combat,
  Cosmetics,
  Count,
};

constexpr std::size_t kRandomDomainCount = static_cast<std::size_t>(RandomDomain::Count);

// Every domain starts from an independently derived stream.  Cosmetics are
// intentionally retained for presentation consumers but excluded from the
// canonical hash: consuming them cannot perturb gameplay authority.
class RandomStreams final {
 public:
  explicit RandomStreams(std::uint64_t master_seed) noexcept;

  [[nodiscard]] std::uint64_t master_seed() const noexcept { return master_seed_; }
  // An invalid enum value returns zero and does not index or mutate a stream.
  // Zero is a fail-closed sentinel for this source-local API, not random data.
  [[nodiscard]] std::uint64_t next(RandomDomain domain) noexcept;
  [[nodiscard]] std::uint64_t state(RandomDomain domain) const noexcept;

 private:
  friend class Simulation;
  std::uint64_t master_seed_;
  std::array<SplitMix64, kRandomDomainCount> streams_;
};

}  // namespace latticewake::sim
