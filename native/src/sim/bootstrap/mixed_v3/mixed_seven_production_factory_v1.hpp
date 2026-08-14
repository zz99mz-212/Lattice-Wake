#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "arena/mixed_seven_bootstrap_v1.h"
#include "arena/simulation.h"

namespace latticewake::sim::bootstrap::mixed_v3 {

struct RequestV1 final {
  std::string_view content_root{};
  std::uint64_t session_id = 0U;
  std::uint64_t master_seed = 0U;
  bool cancelled = false;
};

struct ResultV1 final {
  arena_mixed_seven_bootstrap_status_v1 status =
      ARENA_MIXED_SEVEN_BOOTSTRAP_INVALID_REQUEST_V1;
  arena_mixed_seven_bootstrap_handoff_v1 handoff{};
};

// This is the sole MixedSeven construction handoff.  It validates and copies
// every proposal before publishing into the existing simulation registry;
// failure leaves `out_handle` untouched and no second simulation survives.
[[nodiscard]] ResultV1 create_and_publish_v1(const RequestV1& request,
                                               arena_simulation_handle* out_handle) noexcept;

}  // namespace latticewake::sim::bootstrap::mixed_v3
