#include "sim/hash/canonical_hash.hpp"

#include "sim/random/prng.hpp"

namespace latticewake::sim {
namespace {

constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

class HashWriter final {
 public:
  void u8(std::uint8_t value) noexcept {
    value_ ^= value;
    value_ *= kFnvPrime;
  }

  void u32(std::uint32_t value) noexcept {
    for (int shift = 24; shift >= 0; shift -= 8) u8(static_cast<std::uint8_t>(value >> shift));
  }

  void u64(std::uint64_t value) noexcept {
    for (int shift = 56; shift >= 0; shift -= 8) u8(static_cast<std::uint8_t>(value >> shift));
  }

  [[nodiscard]] std::uint64_t finish() const noexcept { return value_; }

 private:
  std::uint64_t value_ = kFnvOffsetBasis;
};

}  // namespace

std::uint64_t canonical_hash(const CanonicalStateForHash& state,
                             const RandomStreams& random) noexcept {
  HashWriter writer;
  writer.u32(kCanonicalHashEncodingVersion);
  writer.u64(state.tick);
  writer.u64(state.session_id);
  writer.u64(state.ruleset_generation);
  writer.u64(state.content_compatibility_generation);
  writer.u32(state.tick_pipeline_version);
  writer.u64(static_cast<std::uint64_t>(state.actor0_axis0));
  writer.u64(state.combat_entropy);
  writer.u64(state.accepted_command_count);
  writer.u64(state.last_issuer_sequence);
  writer.u64(random.master_seed());

  // Gameplay streams have a fixed documented order.  Cosmetic stream state is
  // deliberately absent; no rendering or codec activity can change this hash.
  writer.u64(random.state(RandomDomain::World));
  writer.u64(random.state(RandomDomain::Spawn));
  writer.u64(random.state(RandomDomain::Loot));
  writer.u64(random.state(RandomDomain::Ai));
  writer.u64(random.state(RandomDomain::Combat));
  return writer.finish();
}

}  // namespace latticewake::sim
