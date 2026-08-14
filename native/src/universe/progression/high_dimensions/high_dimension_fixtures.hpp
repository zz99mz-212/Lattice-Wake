#pragma once

#include <array>
#include <cstdint>

#include "universe/progression/high_dimensions/high_dimension_policy.hpp"

namespace latticewake::universe::progression::high_dimensions {

// Deterministic source fixtures for D6 through D12. They are policy evidence,
// not campaign completion or live-simulation authority.
[[nodiscard]] HighDimensionPolicy
make_high_dimension_fixture(std::uint8_t dimension) noexcept;

[[nodiscard]] std::array<HighDimensionPolicy, kHighDimensionPolicyCount>
make_all_high_dimension_fixtures() noexcept;

} // namespace latticewake::universe::progression::high_dimensions
