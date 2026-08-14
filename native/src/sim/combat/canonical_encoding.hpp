#pragma once

#include <array>
#include <cstddef>

#include "sim/combat/combat.hpp"

namespace latticewake::sim::combat {

constexpr std::uint32_t kCombatCanonicalEncodingVersion = 1;
constexpr std::size_t kMaximumCombatCanonicalBytes = 4096;

struct CombatCanonicalBytes {
  std::array<std::byte, kMaximumCombatCanonicalBytes> bytes{};
  std::size_t size = 0;
};

[[nodiscard]] bool try_encode_combat_ledger(const CombatLedger& ledger,
                                            CombatCanonicalBytes& encoded) noexcept;

}  // namespace latticewake::sim::combat
