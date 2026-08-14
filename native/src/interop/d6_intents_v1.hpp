#pragma once

#include "arena/d6_intents_v1.h"
#include "sim/progression/high_dimensions/high_dimension_session_authority.hpp"

namespace latticewake::interop::d6::intents::v1 {

/* Both operations build a complete local candidate and publish it only on
 * success.  They allocate no memory, retain no caller memory, and do not call
 * Simulation: handle ownership, locking, and command admission stay with the
 * eventual C ABI composition. */
[[nodiscard]] arena_result import_intent(
    const arena_d6_intent_v1& source,
    sim::progression::high_dimensions::HighDimensionIntent& destination) noexcept;

[[nodiscard]] arena_result export_receipt(
    const sim::progression::high_dimensions::HighDimensionIntentReceipt& source,
    arena_d6_intent_receipt_v1& destination) noexcept;

}  // namespace latticewake::interop::d6::intents::v1
