#pragma once

#include <cstdint>

namespace latticewake::sim {

class RandomStreams;

// FNV-1a-64 over an explicit big-endian field sequence.  It is a stable
// divergence diagnostic, not a cryptographic integrity mechanism.
constexpr std::uint32_t kCanonicalHashEncodingVersion = 1;

struct CanonicalStateForHash {
  std::uint64_t tick = 0;
  std::uint64_t session_id = 0;
  std::uint64_t ruleset_generation = 0;
  std::uint64_t content_compatibility_generation = 0;
  std::uint32_t tick_pipeline_version = 0;
  std::int64_t actor0_axis0 = 0;
  std::uint64_t combat_entropy = 0;
  std::uint64_t accepted_command_count = 0;
  std::uint64_t last_issuer_sequence = 0;
};

[[nodiscard]] std::uint64_t canonical_hash(const CanonicalStateForHash& state,
                                            const RandomStreams& random) noexcept;

}  // namespace latticewake::sim
