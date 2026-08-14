#pragma once

#include <array>

#include "arena/d6_v1.h"
#include "sim/progression/d6/v1/d6_campaign_state_v1.hpp"

namespace latticewake::interop::d6::v1 {

// Source values are immutable copies obtained under the Simulation's canonical
// lock by the future ABI composition owner.  This mapper neither owns a handle
// nor calls product-trust cutover/import; it cannot become an admission path.
struct SemanticSourceV1 final {
  const sim::progression::d6::v1::D6CampaignSnapshot* campaign = nullptr;
  const std::array<sim::progression::high_dimensions::HighDimensionRoutePreview,
                   sim::progression::high_dimensions::kHighDimensionSessionRoutePreviewCount>*
      routes = nullptr;
  const sim::progression::high_dimensions::HighDimensionTransitionPreview*
      transition_preview = nullptr;
  const universe::progression::high_dimensions::HighDimensionProjectionContract*
      projection = nullptr;
  const sim::progression::d6::v1::D6Transcript* transcript = nullptr;
};

[[nodiscard]] arena_result export_semantic(const SemanticSourceV1& source,
                                           arena_d6_semantic_v1& output) noexcept;

}  // namespace latticewake::interop::d6::v1
