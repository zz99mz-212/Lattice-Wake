#pragma once

#include "content/catalog/catalog.hpp"

namespace latticewake::content::catalog {

// Test-only stand-in for the future content cooker.  It translates the stable
// identities and declarative relations in data/content/v1/slice_d4/catalog.json
// into CookedCatalog; it does not implement an ability, AI policy, weather, or
// simulation transition.
[[nodiscard]] CookedCatalog make_d4_fixture() noexcept;

}  // namespace latticewake::content::catalog
