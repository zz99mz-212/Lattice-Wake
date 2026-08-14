#pragma once

#include "arena/d5_projection_v1.h"
#include "projection/d5_campaign_projection.hpp"

namespace latticewake::interop::d5_projection::v1 {

// Converts the immutable semantic snapshot made under the simulation handle
// lock to a caller-owned C ABI image.  This helper has no registry access and
// never retains either input or output pointer.
[[nodiscard]] arena_result export_projection(
    const projection::D5CampaignProjectionSnapshotV1& source,
    arena_d5_projection_v1& output) noexcept;

}  // namespace latticewake::interop::d5_projection::v1
