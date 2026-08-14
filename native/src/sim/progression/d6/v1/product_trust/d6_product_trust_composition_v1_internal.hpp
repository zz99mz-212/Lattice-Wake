#pragma once

#include <cstdint>

#include "sim/progression/d4_to_d5_cutover.hpp"

namespace latticewake::sim::progression::d6::v1::product_trust::detail {

struct Sav004SourcePinsV1 final {
  std::uint64_t lore_pin = 0U;
  std::uint64_t climate_pin = 0U;
};

// Private testable derivation predicate, never an ABI or activation grant.
[[nodiscard]] bool derive_sav004_source_pins_v1(
    const CampaignStateImage& campaign, Sav004SourcePinsV1& output) noexcept;

}  // namespace latticewake::sim::progression::d6::v1::product_trust::detail
