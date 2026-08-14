#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sim/commands/command.hpp"

namespace latticewake::sim {

// Fixed, plain-data D4 content admission image.  This belongs to simulation
// setup (not the catalog loader): it binds the exact canonical catalog and
// executable control map that the deterministic core was admitted against.
// It contains no catalog pointer, strings, filesystem path, or allocator
// ownership and is therefore safe to copy into cold-start/configuration images.
constexpr std::uint32_t kD4ContentSetupContractVersion = 1;
constexpr std::size_t kD4ContentControlBindingCount = 3;

enum class D4ContentControl : std::uint8_t { Q = 0, W, D };

struct D4ContentControlBinding final {
  D4ContentControl control = D4ContentControl::Q;
  ActionKind action = ActionKind::Wait;
  std::uint8_t content_entry = 0xffU;

  friend constexpr bool operator==(const D4ContentControlBinding &,
                                   const D4ContentControlBinding &) = default;
};

struct D4ContentSetup final {
  std::uint32_t contract_version = 0;
  std::uint64_t catalog_digest = 0;
  std::uint32_t content_generation = 0;
  std::uint32_t canonical_bytes = 0;
  std::array<D4ContentControlBinding, kD4ContentControlBindingCount>
      active_controls{};

  friend constexpr bool operator==(const D4ContentSetup &,
                                   const D4ContentSetup &) = default;
};

[[nodiscard]] constexpr bool
valid_d4_content_setup(const D4ContentSetup &setup) noexcept {
  if (setup.contract_version != kD4ContentSetupContractVersion ||
      setup.catalog_digest == 0U || setup.content_generation == 0U ||
      setup.canonical_bytes == 0U)
    return false;
  constexpr std::array<D4ContentControlBinding, kD4ContentControlBindingCount>
      kExpected{{{D4ContentControl::Q, ActionKind::TargetedQStrike, 0xffU},
                 {D4ContentControl::W, ActionKind::RoutePulse, 0xffU},
                 {D4ContentControl::D, ActionKind::CausalBandage, 0xffU}}};
  for (std::size_t index = 0; index < kExpected.size(); ++index) {
    const auto &actual = setup.active_controls[index];
    const auto &expected = kExpected[index];
    if (actual.control != expected.control || actual.action != expected.action ||
        actual.content_entry == 0xffU)
      return false;
  }
  return true;
}

} // namespace latticewake::sim
