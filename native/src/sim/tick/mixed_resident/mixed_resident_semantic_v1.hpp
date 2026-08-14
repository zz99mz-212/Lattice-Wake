#pragma once

#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

#include <cstdint>

namespace latticewake::sim::tick::mixed_resident {

struct MixedResidentSemanticSourceV1 final {
  std::uint64_t canonical_hash = 0U;
  std::uint64_t bootstrap_proposal_digest = 0U;
  std::uint64_t bootstrap_receipt_digest = 0U;
  std::uint64_t law_identity = 0U;
  state::mixed_resident::MixedResidentStateV1 state{};
};

}  // namespace latticewake::sim::tick::mixed_resident
