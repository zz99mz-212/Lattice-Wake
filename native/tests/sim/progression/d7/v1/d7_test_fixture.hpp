#pragma once

#include "sim/progression/d7/v1/d7_campaign_state_v1.hpp"

namespace latticewake::tests::d7::v1 {

namespace campaign = sim::progression::d7::v1;
namespace high = sim::progression::high_dimensions;

struct D7CampaignTestAccessV1 final {
  [[nodiscard]] static campaign::D7CutoverStatusV1 cut_over(
      campaign::D7CampaignStateV1& state,
      const campaign::D7ProgressionBundleV1& bundle,
      bool cancellation_requested = false) noexcept {
    return state.cut_over(bundle, cancellation_requested);
  }
  [[nodiscard]] static campaign::D7ImportStatusV1 import_state(
      campaign::D7CampaignStateV1& state,
      const campaign::D7ProgressionBundleV1& bundle,
      const campaign::D7CampaignPersistenceImageV1& image,
      bool cancellation_requested = false) noexcept {
    return state.import_persistence_image(bundle, image,
                                          cancellation_requested);
  }
};

[[nodiscard]] bool build_bundle(campaign::D7ProgressionBundleV1& out);
[[nodiscard]] campaign::D7IntentReceiptV1 select_route(
    campaign::D7CampaignStateV1& state, std::uint64_t route);
[[nodiscard]] campaign::D7IntentReceiptV1 commit(
    campaign::D7CampaignStateV1& state);
[[nodiscard]] campaign::D7IntentReceiptV1 settle(
    campaign::D7CampaignStateV1& state);

}  // namespace latticewake::tests::d7::v1
