#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sim/tick/simulation.hpp"

namespace latticewake::projection {

// D5-PROJ-001 is a semantic, copied presentation contract.  It is neither a
// renderer frame nor a second campaign authority: callers supply a current
// head, receive a bounded value image, and submit all gameplay changes back
// through Simulation's D5 intent boundary.
constexpr std::uint32_t kD5CampaignProjectionVersionV1 = 1U;
constexpr std::size_t kD5CampaignAxisCountV1 = 5U;
constexpr std::size_t kD5CampaignRouteCapacityV1 =
    sim::progression::kD5RoutePreviewCount;
constexpr std::uint16_t kD5CampaignHiddenAxisMaskV1 = UINT16_C(1) << 4U;

enum class D5CampaignProjectionDisclosureV1 : std::uint64_t {
  CoordinateLabels = UINT64_C(1) << 0U,
  FiveAxisValues = UINT64_C(1) << 1U,
  HiddenAxisMeaning = UINT64_C(1) << 2U,
  RouteCostsRiskAndTiming = UINT64_C(1) << 3U,
  SelectionAndTransit = UINT64_C(1) << 4U,
  SeamArrival = UINT64_C(1) << 5U,
  AuthorityHeads = UINT64_C(1) << 6U,
  AccessibleCueIdentities = UINT64_C(1) << 7U,
};

[[nodiscard]] constexpr std::uint64_t d5_campaign_disclosure_bit(
    D5CampaignProjectionDisclosureV1 value) noexcept {
  return static_cast<std::uint64_t>(value);
}

constexpr std::uint64_t kD5CampaignRequiredDisclosuresV1 =
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::CoordinateLabels) |
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::FiveAxisValues) |
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::HiddenAxisMeaning) |
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::RouteCostsRiskAndTiming) |
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::SelectionAndTransit) |
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::SeamArrival) |
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::AuthorityHeads) |
    d5_campaign_disclosure_bit(D5CampaignProjectionDisclosureV1::AccessibleCueIdentities);

enum class D5AxisRoleV1 : std::uint8_t {
  InheritedSpatial = 1U,
  CounterfoldPursuitPhase = 2U,
};

// These semantic identities are intentionally not asset handles.  A
// presenter maps them to localized text, shape, tone, and haptic output; a
// missing sensory channel must preserve the remaining three identities.
enum class D5AccessibleTextCueV1 : std::uint16_t {
  None = 0U,
  DimensionFive = 1U,
  CounterfoldPursuitPhase = 2U,
  RouteOne = 3U,
  RouteTwo = 4U,
  SelectedRoute = 5U,
  SeamArrival = 6U,
  TransitPending = 7U,
};

enum class D5AccessibleShapeCueV1 : std::uint16_t {
  None = 0U,
  FiveAxisLattice = 1U,
  CounterfoldRibbon = 2U,
  RouteRibbonOne = 3U,
  RouteRibbonTwo = 4U,
  SelectedRouteMarker = 5U,
  SeamGate = 6U,
  TransitPulse = 7U,
};

enum class D5AccessibleToneCueV1 : std::uint16_t {
  None = 0U,
  DimensionEntered = 1U,
  HiddenAxisStep = 2U,
  RouteOneAvailable = 3U,
  RouteTwoAvailable = 4U,
  RouteSelected = 5U,
  SeamArrivalReady = 6U,
  TransitInProgress = 7U,
};

enum class D5AccessibleHapticCueV1 : std::uint16_t {
  None = 0U,
  DimensionEntered = 1U,
  HiddenAxisStep = 2U,
  RouteOneAvailable = 3U,
  RouteTwoAvailable = 4U,
  RouteSelected = 5U,
  SeamArrivalReady = 6U,
  TransitInProgress = 7U,
};

struct D5AccessibleCueIdentityV1 final {
  D5AccessibleTextCueV1 text = D5AccessibleTextCueV1::None;
  D5AccessibleShapeCueV1 shape = D5AccessibleShapeCueV1::None;
  D5AccessibleToneCueV1 tone = D5AccessibleToneCueV1::None;
  D5AccessibleHapticCueV1 haptic = D5AccessibleHapticCueV1::None;

  friend constexpr bool operator==(const D5AccessibleCueIdentityV1&,
                                   const D5AccessibleCueIdentityV1&) = default;
};

struct D5AxisDisclosureV1 final {
  std::uint8_t axis_index = 0;
  D5AxisRoleV1 role = D5AxisRoleV1::InheritedSpatial;
  bool hidden_in_3d_projection = false;
  std::int64_t coordinate = 0;
  D5AccessibleCueIdentityV1 cue{};

  friend constexpr bool operator==(const D5AxisDisclosureV1&,
                                   const D5AxisDisclosureV1&) = default;
};

struct D5RouteDisclosureV1 final {
  bool ready = false;
  std::uint64_t route_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t start_node_id = 0;
  std::uint64_t objective_node_id = 0;
  universe::progression::RouteMetrics metrics{};
  std::uint8_t required_hidden_axis = 0;
  D5AccessibleCueIdentityV1 cue{};

  friend constexpr bool operator==(const D5RouteDisclosureV1&,
                                   const D5RouteDisclosureV1&) = default;
};

struct D5SeamArrivalDisclosureV1 final {
  // An arrival is disclosed only while the native authority can still issue
  // an uncommitted seam preview.  Once transit commits, D5 currently exposes
  // phase but no plan handle; this contract deliberately reports it absent
  // rather than reconstructing or guessing an arrival from policy internals.
  bool ready = false;
  std::uint64_t route_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t seam_id = 0;
  std::uint64_t departure_tick = 0;
  std::uint64_t arrival_tick = 0;
  std::uint64_t expires_at_tick = 0;
  std::uint64_t remaining_energy = 0;
  universe::Coordinate destination{};
  D5AccessibleCueIdentityV1 cue{};

  friend constexpr bool operator==(const D5SeamArrivalDisclosureV1&,
                                   const D5SeamArrivalDisclosureV1&) = default;
};

struct D5TransitDisclosureV1 final {
  universe::ActorTransitState::Phase phase =
      universe::ActorTransitState::Phase::AtNode;
  bool in_transit = false;
  std::uint64_t selected_route_id = 0;
  std::uint8_t next_route_step = 0;
  std::uint64_t node_id = 0;
  std::uint64_t energy = 0;
  D5AccessibleCueIdentityV1 cue{};

  friend constexpr bool operator==(const D5TransitDisclosureV1&,
                                   const D5TransitDisclosureV1&) = default;
};

struct D5CampaignProjectionRequestV1 final {
  std::uint64_t expected_campaign_hash = 0;
  std::uint64_t expected_d5_authority_head = 0;
  std::uint16_t hidden_axis_mask = kD5CampaignHiddenAxisMaskV1;
  std::uint8_t route_preview_capacity =
      static_cast<std::uint8_t>(kD5CampaignRouteCapacityV1);
  std::uint64_t disclosure_flags = kD5CampaignRequiredDisclosuresV1;
  bool cancellation_requested = false;
};

enum class D5CampaignProjectionStatusV1 : std::uint8_t {
  Published = 0U,
  Cancelled,
  NotInD5,
  StaleCampaignHead,
  StaleD5AuthorityHead,
  HiddenAxisAblated,
  RouteCapacityInsufficient,
  DisclosureInsufficient,
  SourceChanged,
};

// Plain-data presentation image.  No member refers to Simulation, a route
// policy, a seam registry, or a canonical actor.  The campaign/hash fields
// let consumers invalidate their copy before producing an intent.
struct D5CampaignProjectionSnapshotV1 final {
  std::uint32_t version = kD5CampaignProjectionVersionV1;
  std::uint32_t structure_size = 0;
  std::uint64_t source_generation = 0;
  std::uint64_t campaign_hash = 0;
  std::uint64_t d5_authority_head = 0;
  std::uint64_t tick = 0;
  std::uint64_t d4_anchor_digest = 0;
  std::uint64_t d4_completion_digest = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t worldgen_evidence_head = 0;
  std::uint16_t disclosed_axis_mask = 0;
  std::array<D5AxisDisclosureV1, kD5CampaignAxisCountV1> axes{};
  std::array<D5RouteDisclosureV1, kD5CampaignRouteCapacityV1> routes{};
  D5TransitDisclosureV1 transit{};
  D5SeamArrivalDisclosureV1 seam_arrival{};
  D5AccessibleCueIdentityV1 dimension_cue{};

  friend constexpr bool operator==(const D5CampaignProjectionSnapshotV1&,
                                   const D5CampaignProjectionSnapshotV1&) = default;
};

// Reads only copied campaign/session observations.  Output is assigned once
// on Published and remains unchanged on every rejection.  The simulation
// owner must serialize this read with campaign mutation, matching the native
// Simulation read-surface contract; the before/after head check rejects an
// observation that changed during construction.
[[nodiscard]] D5CampaignProjectionStatusV1 build_d5_campaign_projection_v1(
    const sim::Simulation& simulation, const D5CampaignProjectionRequestV1& request,
    D5CampaignProjectionSnapshotV1& output) noexcept;

static_assert(sizeof(D5CampaignProjectionSnapshotV1) <= 8U * 1024U,
              "D5 semantic projection must stay bounded and pointer-free");

} // namespace latticewake::projection
