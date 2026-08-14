#include "interop/d6_v1.hpp"

#include <cstddef>
#include <limits>

namespace latticewake::interop::d6::v1 {
namespace {

namespace campaign = sim::progression::d6::v1;
namespace high = sim::progression::high_dimensions;

constexpr std::uint16_t kD6AxisMask = UINT16_C(0x003f);

[[nodiscard]] constexpr bool axis_mask_is_d6(std::uint16_t value) noexcept {
  return value != 0U && (value & static_cast<std::uint16_t>(~kD6AxisMask)) == 0U;
}

[[nodiscard]] constexpr bool axis_mask_is_d6_or_empty(
    std::uint16_t value) noexcept {
  return (value & static_cast<std::uint16_t>(~kD6AxisMask)) == 0U;
}

[[nodiscard]] constexpr arena_d6_accessible_identity_v1 axis_identity() noexcept {
  return {.text = ARENA_D6_TEXT_LITERAL_AXIS_V1,
          .shape = ARENA_D6_SHAPE_AXIS_MARKER_V1,
          .pattern = ARENA_D6_PATTERN_AXIS_COORDINATE_V1,
          .audio = ARENA_D6_AUDIO_AXIS_DISCLOSED_V1,
          .haptic = ARENA_D6_HAPTIC_AXIS_DISCLOSED_V1};
}

[[nodiscard]] constexpr arena_d6_accessible_identity_v1 route_identity(
    bool selected) noexcept {
  return {.text = static_cast<std::uint16_t>(
              selected ? ARENA_D6_TEXT_SELECTED_ROUTE_V1 : ARENA_D6_TEXT_ROUTE_V1),
          .shape = static_cast<std::uint16_t>(
              selected ? ARENA_D6_SHAPE_SELECTED_ROUTE_V1
                       : ARENA_D6_SHAPE_PLANE_RIBBON_V1),
          .pattern = static_cast<std::uint16_t>(
              selected ? ARENA_D6_PATTERN_SELECTED_ROUTE_V1
                       : ARENA_D6_PATTERN_PLANE_PAIR_V1),
          .audio = static_cast<std::uint16_t>(
              selected ? ARENA_D6_AUDIO_ROUTE_SELECTED_V1
                       : ARENA_D6_AUDIO_ROUTE_AVAILABLE_V1),
          .haptic = static_cast<std::uint16_t>(
              selected ? ARENA_D6_HAPTIC_ROUTE_SELECTED_V1
                       : ARENA_D6_HAPTIC_ROUTE_AVAILABLE_V1)};
}

[[nodiscard]] constexpr arena_d6_accessible_identity_v1 arrival_identity() noexcept {
  return {.text = ARENA_D6_TEXT_TRANSITION_ARRIVAL_V1,
          .shape = ARENA_D6_SHAPE_PLANE_GATE_V1,
          .pattern = ARENA_D6_PATTERN_ARRIVAL_WINDOW_V1,
          .audio = ARENA_D6_AUDIO_ARRIVAL_READY_V1,
          .haptic = ARENA_D6_HAPTIC_ARRIVAL_READY_V1};
}

[[nodiscard]] constexpr bool empty_route(
    const high::HighDimensionRoutePreview& route) noexcept {
  return !route.ready && route.route_id == 0U && route.authority_head == 0U &&
         route.policy_digest == 0U && route.projection_schema_id == 0U &&
         route.metrics == universe::progression::high_dimensions::HighDimensionRouteMetrics{} &&
         route.required_axis_mask == 0U && route.expires_at_tick == 0U;
}

[[nodiscard]] constexpr bool valid_route(
    const high::HighDimensionRoutePreview& route) noexcept {
  if (!route.ready) return empty_route(route);
  return route.route_id != 0U && route.authority_head != 0U &&
         route.policy_digest != 0U && route.projection_schema_id != 0U &&
         route.metrics.energy_cost != 0U && route.metrics.transit_ticks != 0U &&
         route.metrics.cooldown_ticks != 0U && route.metrics.fold_count != 0U &&
         route.metrics.added_axis_steps != 0U &&
         axis_mask_is_d6(route.required_axis_mask) &&
         axis_mask_is_d6(route.metrics.touched_axis_mask) &&
         route.metrics.maximum_risk_basis_points <= 10000U &&
         route.expires_at_tick != 0U;
}

[[nodiscard]] constexpr bool contains_ready_route(
    const std::array<high::HighDimensionRoutePreview,
                     high::kHighDimensionSessionRoutePreviewCount>& routes,
    std::uint64_t route_id) noexcept {
  for (const auto& route : routes) {
    if (route.ready && route.route_id == route_id) return true;
  }
  return false;
}

[[nodiscard]] constexpr bool empty_arrival(
    const high::HighDimensionTransitionPreview& arrival) noexcept {
  return !arrival.ready && arrival.route_id == 0U && arrival.transition_id == 0U &&
         arrival.authority_head == 0U && arrival.from_node_id == 0U &&
         arrival.to_node_id == 0U && arrival.affected_axis_mask == 0U &&
         arrival.energy_cost == 0U && arrival.arrival_tick == 0U &&
         arrival.cooldown_ticks == 0U && arrival.risk_basis_points == 0U;
}

[[nodiscard]] constexpr bool valid_arrival(
    const high::HighDimensionTransitionPreview& arrival,
    const std::array<high::HighDimensionRoutePreview,
                     high::kHighDimensionSessionRoutePreviewCount>& routes) noexcept {
  if (!arrival.ready) return empty_arrival(arrival);
  return arrival.route_id != 0U && arrival.transition_id != 0U &&
         arrival.authority_head != 0U && arrival.from_node_id != 0U &&
         arrival.to_node_id != 0U && arrival.from_node_id != arrival.to_node_id &&
         axis_mask_is_d6(arrival.affected_axis_mask) && arrival.energy_cost != 0U &&
         arrival.arrival_tick != 0U && arrival.cooldown_ticks != 0U &&
         arrival.risk_basis_points <= 10000U &&
         contains_ready_route(routes, arrival.route_id);
}

[[nodiscard]] constexpr bool valid_projection(
    const universe::progression::high_dimensions::HighDimensionProjectionContract&
        projection) noexcept {
  using universe::progression::high_dimensions::HighProjectionCoordinateLabels;
  using universe::progression::high_dimensions::HighProjectionCounterplayWindow;
  using universe::progression::high_dimensions::HighProjectionCostTimeThreat;
  using universe::progression::high_dimensions::HighProjectionHiddenAxisContours;
  using universe::progression::high_dimensions::HighProjectionLowFidelityTable;
  using universe::progression::high_dimensions::HighProjectionPlaneSequence;
  using universe::progression::high_dimensions::HighProjectionRouteRibbons;
  constexpr std::uint64_t required_flags =
      HighProjectionCoordinateLabels | HighProjectionHiddenAxisContours |
      HighProjectionRouteRibbons | HighProjectionPlaneSequence |
      HighProjectionCostTimeThreat | HighProjectionCounterplayWindow |
      HighProjectionLowFidelityTable;
  return projection.version == 1U && projection.schema_id != 0U &&
         projection.view_axes == std::array<std::uint8_t, 3>{0U, 1U, 2U} &&
         projection.view_signs == std::array<std::int8_t, 3>{1, 1, 1} &&
         projection.hidden_axis_mask == UINT16_C(0x0038) &&
         projection.required_route_previews == ARENA_D6_ROUTE_COUNT_V1 &&
         projection.maximum_simultaneous_choices == ARENA_D6_ROUTE_COUNT_V1 &&
         projection.counterplay ==
             universe::progression::high_dimensions::ProjectionCounterplay::InspectThenCommit &&
         projection.counterplay_window_ticks != 0U &&
         (projection.disclosure_flags & required_flags) == required_flags;
}

[[nodiscard]] constexpr bool valid_transcript(
    const campaign::D6Transcript& transcript, std::uint64_t canonical_hash) noexcept {
  if (transcript.version != campaign::kD6CampaignStateVersion ||
      transcript.entry_count > transcript.entries.size() ||
      transcript.final_canonical_hash != canonical_hash) {
    return false;
  }
  for (std::size_t index = 0U; index < transcript.entry_count; ++index) {
    const auto& entry = transcript.entries[index];
    if (entry.canonical_hash == 0U || entry.intent.authority_head == 0U ||
        (entry.intent.kind != high::HighDimensionIntentKind::SelectRoute &&
         entry.intent.kind != high::HighDimensionIntentKind::CommitTransition &&
         entry.intent.kind != high::HighDimensionIntentKind::SettleTransition &&
         entry.intent.kind != high::HighDimensionIntentKind::AdvanceToCooldown)) {
      return false;
    }
  }
  for (std::size_t index = transcript.entry_count; index < transcript.entries.size();
       ++index) {
    const auto& entry = transcript.entries[index];
    if (entry.canonical_hash != 0U ||
        entry.intent.kind != high::HighDimensionIntentKind::SelectRoute ||
        entry.intent.route_id != 0U || entry.intent.transition_id != 0U ||
        entry.intent.authority_head != 0U || entry.intent.target_tick != 0U) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] constexpr bool valid_source(const SemanticSourceV1& source) noexcept {
  if (source.campaign == nullptr || source.routes == nullptr ||
      source.transition_preview == nullptr || source.projection == nullptr ||
      source.transcript == nullptr) {
    return false;
  }
  const auto& snapshot = *source.campaign;
  const auto& topology = snapshot.topology;
  if (snapshot.phase != sim::progression::CampaignPhase::D6 ||
      snapshot.canonical_hash == 0U || snapshot.predecessor_campaign_hash == 0U ||
      snapshot.predecessor_d5_image_digest == 0U || snapshot.proposal_digest == 0U ||
      !topology.active || topology.dimension != ARENA_D6_DIMENSION_V1 ||
      topology.canonical_head == 0U || topology.actor_identity == 0U ||
      topology.predecessor_campaign_hash != snapshot.predecessor_campaign_hash ||
      topology.node_id == 0U || !axis_mask_is_d6_or_empty(topology.used_axis_mask) ||
      topology.tick == std::numeric_limits<std::uint64_t>::max() ||
      topology.runtime_scope !=
          high::HighDimensionRuntimeScope::TraversalConsequences ||
      topology.threat_resolution_operational) {
    return false;
  }
  if (!valid_projection(*source.projection) ||
      !(topology.transit_pending
           ? topology.pending_transition_id != 0U &&
                 topology.pending_arrival_tick > topology.tick
           : topology.pending_transition_id == 0U &&
                 topology.pending_arrival_tick == 0U)) {
    return false;
  }
  for (std::size_t axis = ARENA_D6_AXIS_COUNT_V1; axis < topology.axes.size(); ++axis) {
    if (topology.axes[axis] != 0) return false;
  }
  if (source.routes->size() != ARENA_D6_ROUTE_COUNT_V1 ||
      ((*source.routes)[0].ready && (*source.routes)[1].ready &&
       (*source.routes)[0].route_id == (*source.routes)[1].route_id)) {
    return false;
  }
  bool selected_route_found = topology.selected_route_id == 0U ||
                              topology.transit_pending || topology.objective_complete;
  for (const auto& route : *source.routes) {
    if (!valid_route(route) ||
        (route.ready && route.authority_head != topology.canonical_head) ||
        (route.ready && route.projection_schema_id != source.projection->schema_id) ||
        (route.ready && route.expires_at_tick < topology.tick)) {
      return false;
    }
    selected_route_found = selected_route_found ||
                           (route.ready && route.route_id == topology.selected_route_id);
  }
  if (!selected_route_found) {
    return false;
  }
  if ((topology.transit_pending || topology.objective_complete) &&
      (!empty_route((*source.routes)[0]) || !empty_route((*source.routes)[1]) ||
       !empty_arrival(*source.transition_preview))) {
    return false;
  }
  if (source.transition_preview->ready &&
      (source.transition_preview->route_id != topology.selected_route_id ||
       source.transition_preview->authority_head != topology.canonical_head ||
       source.transition_preview->arrival_tick < topology.tick)) {
    return false;
  }
  return valid_arrival(*source.transition_preview, *source.routes) &&
         valid_transcript(*source.transcript, snapshot.canonical_hash);
}

}  // namespace

arena_result export_semantic(const SemanticSourceV1& source,
                             arena_d6_semantic_v1& output) noexcept {
  if (!valid_source(source)) return ARENA_RESULT_INTERNAL_FAILURE;

  const auto& snapshot = *source.campaign;
  const auto& topology = snapshot.topology;
  arena_d6_semantic_v1 candidate{};
  candidate.struct_size = sizeof(candidate);
  candidate.abi_version = ARENA_D6_ABI_VERSION_V1;
  candidate.source_generation = topology.tick + 1U;
  candidate.capability_flags =
      ARENA_D6_CAPABILITY_TRAVERSAL_CONSEQUENCES_V1;
  candidate.canonical_hash = snapshot.canonical_hash;
  candidate.canonical_head = topology.canonical_head;
  candidate.predecessor_campaign_hash = snapshot.predecessor_campaign_hash;
  candidate.predecessor_d5_image_digest = snapshot.predecessor_d5_image_digest;
  candidate.proposal_digest = snapshot.proposal_digest;
  candidate.tick = topology.tick;
  candidate.actor_identity = topology.actor_identity;
  candidate.node_id = topology.node_id;
  candidate.selected_route_id = topology.selected_route_id;
  candidate.inherited_energy = topology.inherited_energy;
  candidate.inherited_cooldown_until_tick = topology.inherited_cooldown_until_tick;
  candidate.transcript_final_canonical_hash = source.transcript->final_canonical_hash;
  candidate.transcript_entry_count = static_cast<std::uint32_t>(source.transcript->entry_count);
  candidate.dimension = ARENA_D6_DIMENSION_V1;
  candidate.used_axis_mask = topology.used_axis_mask;
  candidate.topology_active = UINT8_C(1);
  candidate.topology_objective_complete = topology.objective_complete ? UINT8_C(1) : UINT8_C(0);
  candidate.transit_pending = topology.transit_pending ? UINT8_C(1) : UINT8_C(0);
  candidate.threat_resolution_operational = UINT8_C(0);
  candidate.next_route_step = topology.next_route_step;
  candidate.pending_transition_id = topology.pending_transition_id;
  candidate.pending_arrival_tick = topology.pending_arrival_tick;
  candidate.consequence_flags =
      ARENA_D6_CONSEQUENCE_ENERGY_SPEND_ENFORCED_V1 |
      ARENA_D6_CONSEQUENCE_COOLDOWN_ENFORCED_V1 |
      (topology.transit_pending
           ? ARENA_D6_CONSEQUENCE_TRANSIT_ARRIVAL_ENFORCED_V1
           : UINT64_C(0));
  candidate.projection = {
      .source_version = source.projection->version,
      .reserved_must_be_zero = 0U,
      .schema_id = source.projection->schema_id,
      .view_axes = {source.projection->view_axes[0], source.projection->view_axes[1],
                    source.projection->view_axes[2]},
      .view_signs = {source.projection->view_signs[0], source.projection->view_signs[1],
                     source.projection->view_signs[2]},
      .hidden_axis_mask = source.projection->hidden_axis_mask,
      .required_route_previews = source.projection->required_route_previews,
      .maximum_simultaneous_choices = source.projection->maximum_simultaneous_choices,
      .counterplay = static_cast<std::uint8_t>(source.projection->counterplay),
      .reserved_must_be_zero2 = 0U,
      .counterplay_window_ticks = source.projection->counterplay_window_ticks,
      .disclosure_flags = source.projection->disclosure_flags};
  candidate.dimension_identity = {
      .text = ARENA_D6_TEXT_DIMENSION_SIX_V1,
      .shape = ARENA_D6_SHAPE_SIX_AXIS_LATTICE_V1,
      .pattern = ARENA_D6_PATTERN_AXIS_COORDINATE_V1,
      .audio = ARENA_D6_AUDIO_NONE_V1,
      .haptic = ARENA_D6_HAPTIC_NONE_V1};
  for (std::size_t axis = 0U; axis < ARENA_D6_AXIS_COUNT_V1; ++axis) {
    candidate.axes[axis] = {.axis_index = static_cast<std::uint8_t>(axis),
                             .role = ARENA_D6_AXIS_ROLE_LITERAL_SPATIAL_V1,
                             .reserved_must_be_zero = 0U,
                             .coordinate = topology.axes[axis],
                             .identity = axis_identity()};
  }
  for (std::size_t index = 0U; index < source.routes->size(); ++index) {
    const auto& route = (*source.routes)[index];
    candidate.routes[index] = {
        .ready = route.ready ? UINT32_C(1) : UINT32_C(0),
        .required_axis_mask = route.required_axis_mask,
        .touched_axis_mask = route.metrics.touched_axis_mask,
        .fold_count = route.metrics.fold_count,
        .added_axis_steps = route.metrics.added_axis_steps,
        .distinct_cutset_count = route.metrics.distinct_cutset_count,
        .reserved_must_be_zero0 = 0U,
        .route_id = route.route_id,
        .authority_head = route.authority_head,
        .policy_digest = route.policy_digest,
        .projection_schema_id = route.projection_schema_id,
        .policy_expected_energy_cost = route.metrics.energy_cost,
        .policy_expected_transit_ticks = route.metrics.transit_ticks,
        .policy_expected_cooldown_ticks = route.metrics.cooldown_ticks,
        .expires_at_tick = route.expires_at_tick,
        .policy_maximum_risk_basis_points = route.metrics.maximum_risk_basis_points,
        .reserved_must_be_zero1 = 0U,
        .identity = route.ready ? route_identity(route.route_id == topology.selected_route_id)
                                : arena_d6_accessible_identity_v1{}};
  }
  const auto& transition = *source.transition_preview;
  candidate.transition_preview = {
      .ready = transition.ready ? UINT32_C(1) : UINT32_C(0),
      .affected_axis_mask = transition.affected_axis_mask,
      .reserved_must_be_zero0 = 0U,
      .route_id = transition.route_id,
      .transition_id = transition.transition_id,
      .authority_head = transition.authority_head,
      .from_node_id = transition.from_node_id,
      .to_node_id = transition.to_node_id,
      .policy_expected_energy_cost = transition.energy_cost,
      .policy_expected_arrival_tick = transition.arrival_tick,
      .policy_expected_cooldown_ticks = transition.cooldown_ticks,
      .policy_expected_risk_basis_points = transition.risk_basis_points,
      .reserved_must_be_zero1 = 0U,
      .identity = transition.ready ? arrival_identity()
                                  : arena_d6_accessible_identity_v1{}};

  output = candidate;
  return ARENA_RESULT_OK;
}

}  // namespace latticewake::interop::d6::v1
