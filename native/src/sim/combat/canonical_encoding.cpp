#include "sim/combat/canonical_encoding.hpp"

namespace latticewake::sim::combat {
namespace {

class Writer final {
 public:
  [[nodiscard]] bool u8(std::uint8_t value) noexcept {
    if (size_ == bytes_.size()) return false;
    bytes_[size_++] = static_cast<std::byte>(value);
    return true;
  }
  [[nodiscard]] bool u32(std::uint32_t value) noexcept {
    return u8(static_cast<std::uint8_t>(value >> 24U)) && u8(static_cast<std::uint8_t>(value >> 16U)) &&
           u8(static_cast<std::uint8_t>(value >> 8U)) && u8(static_cast<std::uint8_t>(value));
  }
  [[nodiscard]] bool u64(std::uint64_t value) noexcept {
    return u32(static_cast<std::uint32_t>(value >> 32U)) && u32(static_cast<std::uint32_t>(value));
  }
  [[nodiscard]] bool resource(actors::FixedResource value) noexcept {
    return u32(static_cast<std::uint32_t>(value.milli_units));
  }
  void finish(CombatCanonicalBytes& output) noexcept { output.bytes = bytes_; output.size = size_; }

 private:
  std::array<std::byte, kMaximumCombatCanonicalBytes> bytes_{};
  std::size_t size_ = 0;
};

[[nodiscard]] bool valid_basis(CombatTimeBasis basis) noexcept {
  return basis == CombatTimeBasis::ProperTime || basis == CombatTimeBasis::UniverseTime;
}

}  // namespace

bool try_encode_combat_ledger(const CombatLedger& ledger, CombatCanonicalBytes& encoded) noexcept {
  Writer writer;
  bool complete = writer.u32(kCombatCanonicalEncodingVersion) && writer.u32(static_cast<std::uint32_t>(ledger.event_count())) &&
                  writer.u64(ledger.next_event_id());
  std::uint64_t expected_event_id = 1;
  for (std::size_t index = 0; complete && index < ledger.event_count(); ++index, ++expected_event_id) {
    CombatTrailEvent event;
    if (!ledger.try_event(index, event) || event.event_id != expected_event_id || !valid_basis(event.time_basis)) {
      return false;
    }
    complete = writer.u64(event.event_id) && writer.u64(event.causation_id) &&
               writer.u64(event.predecessor_event_id) && writer.u8(static_cast<std::uint8_t>(event.kind)) &&
               writer.u32(event.source.slot) && writer.u32(event.source.generation) && writer.u32(event.target.slot) &&
               writer.u32(event.target.generation) && writer.u8(static_cast<std::uint8_t>(event.damage_type)) &&
               writer.u8(static_cast<std::uint8_t>(event.time_basis)) && writer.resource(event.vitality_effect) &&
               writer.resource(event.stability_effect) && writer.resource(event.bleeding_intensity) &&
               writer.u32(event.remaining_ticks) && writer.u8(event.target_defeated ? 1U : 0U);
  }
  if (!complete) return false;
  writer.finish(encoded);
  return true;
}

}  // namespace latticewake::sim::combat
