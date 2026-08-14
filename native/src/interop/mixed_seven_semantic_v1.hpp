#pragma once

#include "arena/mixed_seven_semantic_v1.h"
#include "sim/tick/mixed_resident/mixed_resident_semantic_v1.hpp"

namespace latticewake::interop::mixed_seven::v1 {

[[nodiscard]] arena_result export_semantic(
    const sim::tick::mixed_resident::MixedResidentSemanticSourceV1& source,
    arena_mixed_seven_semantic_v1& output) noexcept;

}  // namespace latticewake::interop::mixed_seven::v1
