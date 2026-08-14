#include "sim/random/prng.hpp"

namespace latticewake::sim {
namespace {

constexpr std::uint64_t kSplitMixIncrement = 0x9e3779b97f4a7c15ULL;

[[nodiscard]] std::uint64_t mix(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= 0xbf58476d1ce4e5b9ULL;
  value ^= value >> 27U;
  value *= 0x94d049bb133111ebULL;
  return value ^ (value >> 31U);
}

[[nodiscard]] std::uint64_t domain_seed(std::uint64_t master_seed,
                                        std::size_t domain) noexcept {
  // The domain label is a stable numeric protocol value, not an enum address.
  return mix(master_seed ^ (kSplitMixIncrement * (domain + 1U)));
}

[[nodiscard]] bool valid_domain(RandomDomain domain) noexcept {
  return static_cast<std::size_t>(domain) < kRandomDomainCount;
}

}  // namespace

std::uint64_t SplitMix64::next_u64() noexcept {
  state_ += kSplitMixIncrement;
  return mix(state_);
}

RandomStreams::RandomStreams(std::uint64_t master_seed) noexcept
    : master_seed_(master_seed) {
  for (std::size_t domain = 0; domain < streams_.size(); ++domain) {
    streams_[domain] = SplitMix64(domain_seed(master_seed, domain));
  }
}

std::uint64_t RandomStreams::next(RandomDomain domain) noexcept {
  if (!valid_domain(domain)) return 0;
  return streams_[static_cast<std::size_t>(domain)].next_u64();
}

std::uint64_t RandomStreams::state(RandomDomain domain) const noexcept {
  if (!valid_domain(domain)) return 0;
  return streams_[static_cast<std::size_t>(domain)].state();
}

}  // namespace latticewake::sim
