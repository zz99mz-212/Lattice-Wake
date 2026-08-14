#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string_view>

#include "interop/d6_v1.hpp"

namespace {

namespace d6 = latticewake::interop::d6::v1;
namespace campaign = latticewake::sim::progression::d6::v1;
namespace high = latticewake::sim::progression::high_dimensions;
namespace progression = latticewake::sim::progression;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

struct Fixture final {
  campaign::D6CampaignSnapshot campaign{};
  std::array<high::HighDimensionRoutePreview,
             high::kHighDimensionSessionRoutePreviewCount>
      routes{};
  high::HighDimensionTransitionPreview transition_preview{};
  latticewake::universe::progression::high_dimensions::HighDimensionProjectionContract
      projection{};
  campaign::D6Transcript transcript{};

  [[nodiscard]] d6::SemanticSourceV1 source() const noexcept {
    return {.campaign = &campaign,
            .routes = &routes,
            .transition_preview = &transition_preview,
            .projection = &projection,
            .transcript = &transcript};
  }
};

Fixture make_fixture() {
  Fixture result{};
  result.campaign = {
      .phase = progression::CampaignPhase::D6,
      .canonical_hash = UINT64_C(0xd6000001),
      .predecessor_campaign_hash = UINT64_C(0xd6000002),
      .predecessor_d5_image_digest = UINT64_C(0xd6000003),
      .proposal_digest = UINT64_C(0xd6000004),
      .topology = {.active = true,
                   .objective_complete = false,
                   .dimension = 6U,
                   .tick = 77U,
                   .canonical_head = UINT64_C(0xd6000005),
                   .actor_identity = UINT64_C(0xd6000006),
                   .predecessor_campaign_hash = UINT64_C(0xd6000002),
                   .node_id = UINT64_C(0xd6000007),
                   .axes = {-3, -2, -1, 0, 1, 2},
                   .used_axis_mask = UINT16_C(0x001f),
                   .selected_route_id = UINT64_C(0xd6000010),
                   .next_route_step = 1U,
                   .transit_pending = false,
                   .pending_transition_id = 0U,
                   .pending_arrival_tick = 0U,
                   .runtime_scope = high::HighDimensionRuntimeScope::TraversalConsequences,
                   .inherited_energy = 91U,
                   .inherited_cooldown_until_tick = 99U,
                   .threat_resolution_operational = false}};
  for (std::size_t index = 0U; index < result.routes.size(); ++index) {
    result.routes[index] = {
        .ready = true,
        .route_id = UINT64_C(0xd6000010) + index,
        .authority_head = UINT64_C(0xd6000005),
        .policy_digest = UINT64_C(0xd6000030),
        .projection_schema_id = UINT64_C(0xd6000070),
        .metrics = {.energy_cost = 10U + index,
                    .transit_ticks = 20U + index,
                    .cooldown_ticks = 30U + index,
                    .maximum_risk_basis_points = static_cast<std::uint32_t>(40U + index),
                    .fold_count = 2U,
                    .added_axis_steps = 1U,
                    .touched_axis_mask = UINT16_C(0x003f),
                    .distinct_cutset_count = 1U},
        .required_axis_mask = UINT16_C(0x0030),
        .expires_at_tick = 200U + index};
  }
  result.transition_preview = {.ready = true,
                    .route_id = result.routes[0].route_id,
                    .transition_id = UINT64_C(0xd6000050),
                    .authority_head = result.routes[0].authority_head,
                    .from_node_id = UINT64_C(0xd6000060),
                    .to_node_id = UINT64_C(0xd6000061),
                    .affected_axis_mask = UINT16_C(0x0030),
                    .energy_cost = 11U,
                    .arrival_tick = 111U,
                    .cooldown_ticks = 12U,
                    .risk_basis_points = 13U};
  result.projection = {
      .version = 1U,
      .schema_id = UINT64_C(0xd6000070),
      .view_axes = {0U, 1U, 2U},
      .view_signs = {1, 1, 1},
      .hidden_axis_mask = UINT16_C(0x0038),
      .required_route_previews = 2U,
      .maximum_simultaneous_choices = 2U,
      .counterplay = latticewake::universe::progression::high_dimensions::ProjectionCounterplay::InspectThenCommit,
      .counterplay_window_ticks = 12U,
      .disclosure_flags = UINT64_C(0x007f)};
  result.transcript.entry_count = 1U;
  result.transcript.entries[0] = {
      .intent = {.kind = high::HighDimensionIntentKind::SelectRoute,
                 .route_id = result.routes[0].route_id,
                 .authority_head = result.routes[0].authority_head,
                 .target_tick = 77U},
      .canonical_hash = result.campaign.canonical_hash};
  result.transcript.final_canonical_hash = result.campaign.canonical_hash;
  return result;
}

void exports_complete_topology_only_packet() {
  const auto fixture = make_fixture();
  arena_d6_semantic_v1 output{};
  expect(d6::export_semantic(fixture.source(), output) == ARENA_RESULT_OK,
         "valid private D6 copies export");
  expect(output.struct_size == sizeof(output) &&
             output.abi_version == ARENA_D6_ABI_VERSION_V1 &&
             output.capability_flags ==
                 ARENA_D6_CAPABILITY_TRAVERSAL_CONSEQUENCES_V1 &&
             output.source_generation == fixture.campaign.topology.tick + 1U &&
             output.dimension == ARENA_D6_DIMENSION_V1 &&
             output.canonical_hash == fixture.campaign.canonical_hash &&
             output.transcript_final_canonical_hash == fixture.transcript.final_canonical_hash &&
             output.transcript_entry_count == 1U,
         "packet carries versioned canonical and transcript stamps only");
  expect(output.axes[0].axis_index == 0U &&
             output.axes[5].axis_index == 5U &&
             output.axes[5].role == ARENA_D6_AXIS_ROLE_LITERAL_SPATIAL_V1 &&
             output.axes[5].coordinate == 2 &&
             output.axes[5].identity.text == ARENA_D6_TEXT_LITERAL_AXIS_V1 &&
             output.axes[5].identity.shape == ARENA_D6_SHAPE_AXIS_MARKER_V1 &&
             output.axes[5].identity.pattern == ARENA_D6_PATTERN_AXIS_COORDINATE_V1 &&
             output.axes[5].identity.audio == ARENA_D6_AUDIO_AXIS_DISCLOSED_V1 &&
             output.axes[5].identity.haptic == ARENA_D6_HAPTIC_AXIS_DISCLOSED_V1,
         "all six literal spatial axes copy with identities");
  expect(output.routes[0].required_axis_mask == UINT16_C(0x0030) &&
             output.routes[0].policy_expected_energy_cost == 10U &&
             output.routes[0].policy_maximum_risk_basis_points == 40U &&
             output.routes[0].policy_expected_cooldown_ticks == 30U &&
             output.routes[0].identity.text == ARENA_D6_TEXT_SELECTED_ROUTE_V1 &&
             output.routes[0].identity.shape == ARENA_D6_SHAPE_SELECTED_ROUTE_V1 &&
             output.routes[0].identity.pattern == ARENA_D6_PATTERN_SELECTED_ROUTE_V1 &&
             output.routes[0].identity.audio == ARENA_D6_AUDIO_ROUTE_SELECTED_V1 &&
             output.routes[0].identity.haptic == ARENA_D6_HAPTIC_ROUTE_SELECTED_V1 &&
             output.routes[1].identity.shape == ARENA_D6_SHAPE_PLANE_RIBBON_V1,
         "route plane, energy, risk, cooldown, and selection copy faithfully");
  expect(output.transition_preview.ready == 1U &&
             output.transition_preview.affected_axis_mask == UINT16_C(0x0030) &&
             output.transition_preview.policy_expected_arrival_tick == 111U &&
             output.transition_preview.identity.text == ARENA_D6_TEXT_TRANSITION_ARRIVAL_V1 &&
             output.transition_preview.identity.shape == ARENA_D6_SHAPE_PLANE_GATE_V1 &&
             output.transition_preview.identity.pattern == ARENA_D6_PATTERN_ARRIVAL_WINDOW_V1 &&
             output.transition_preview.identity.audio == ARENA_D6_AUDIO_ARRIVAL_READY_V1 &&
             output.transition_preview.identity.haptic == ARENA_D6_HAPTIC_ARRIVAL_READY_V1 &&
             output.next_route_step == fixture.campaign.topology.next_route_step &&
             output.pending_transition_id == 0U && output.pending_arrival_tick == 0U &&
             output.consequence_flags ==
                 (ARENA_D6_CONSEQUENCE_ENERGY_SPEND_ENFORCED_V1 |
                  ARENA_D6_CONSEQUENCE_COOLDOWN_ENFORCED_V1) &&
             output.projection.schema_id == fixture.projection.schema_id &&
             output.projection.hidden_axis_mask == fixture.projection.hidden_axis_mask &&
             output.threat_resolution_operational == 0U,
         "arrival and accessible identities do not imply threat or presentation capability");
}

void exports_pending_transit_phase() {
  auto fixture = make_fixture();
  fixture.campaign.topology.transit_pending = true;
  fixture.routes = {};
  fixture.transition_preview = {};
  fixture.campaign.topology.pending_transition_id = UINT64_C(0xd6000090);
  fixture.campaign.topology.pending_arrival_tick = fixture.campaign.topology.tick + 1U;
  arena_d6_semantic_v1 output{};
  expect(d6::export_semantic(fixture.source(), output) == ARENA_RESULT_OK &&
             output.transit_pending == 1U &&
             output.pending_transition_id == fixture.campaign.topology.pending_transition_id &&
             output.pending_arrival_tick == fixture.campaign.topology.pending_arrival_tick &&
             output.consequence_flags ==
                 (ARENA_D6_CONSEQUENCE_TRANSIT_ARRIVAL_ENFORCED_V1 |
                  ARENA_D6_CONSEQUENCE_ENERGY_SPEND_ENFORCED_V1 |
                  ARENA_D6_CONSEQUENCE_COOLDOWN_ENFORCED_V1) &&
             output.transition_preview.ready == 0U,
         "the only explicit D6 consequence is an authority-sourced pending arrival");
}

void accepts_exact_risk_boundary() {
  auto fixture = make_fixture();
  fixture.routes[0].metrics.maximum_risk_basis_points = 10000U;
  fixture.transition_preview.risk_basis_points = 10000U;
  arena_d6_semantic_v1 output{};
  expect(d6::export_semantic(fixture.source(), output) == ARENA_RESULT_OK &&
             output.routes[0].policy_maximum_risk_basis_points == 10000U &&
             output.transition_preview.policy_expected_risk_basis_points == 10000U,
         "route and transition risk accept the exact basis-point ceiling");
}

void rejects_hostile_sources_atomically() {
  const auto valid = make_fixture();
  arena_d6_semantic_v1 preserved{};
  std::memset(&preserved, 0x7b, sizeof(preserved));
  const auto before = preserved;

  const std::array<void (*)(Fixture&), 17U> mutations = {{
      [](Fixture& value) { value.campaign.phase = progression::CampaignPhase::D5; },
      [](Fixture& value) { value.campaign.topology.dimension = 5U; },
      [](Fixture& value) { value.campaign.topology.used_axis_mask = UINT16_C(0x0040); },
      [](Fixture& value) { value.campaign.topology.axes[6] = 1; },
      [](Fixture& value) { value.campaign.topology.threat_resolution_operational = true; },
      [](Fixture& value) { value.campaign.topology.tick = UINT64_MAX; },
      [](Fixture& value) { value.routes[0].metrics.energy_cost = 0U; },
      [](Fixture& value) { value.routes[0].metrics.maximum_risk_basis_points = 10001U; },
      [](Fixture& value) { value.routes[0].required_axis_mask = UINT16_C(0x0040); },
      [](Fixture& value) { value.routes[1].route_id = value.routes[0].route_id; },
      [](Fixture& value) { value.campaign.topology.selected_route_id = 999U; },
      [](Fixture& value) { value.transition_preview.to_node_id = value.transition_preview.from_node_id; },
      [](Fixture& value) { value.transition_preview.risk_basis_points = 10001U; },
      [](Fixture& value) { value.transcript.final_canonical_hash = 0U; },
      [](Fixture& value) { value.transcript.entries[1].canonical_hash = 1U; },
      [](Fixture& value) { value.projection.hidden_axis_mask = UINT16_C(0x0018); },
      [](Fixture& value) { value.campaign.topology.pending_transition_id = 1U; },
  }};
  for (const auto mutate : mutations) {
    auto hostile = valid;
    mutate(hostile);
    preserved = before;
    expect(d6::export_semantic(hostile.source(), preserved) == ARENA_RESULT_INTERNAL_FAILURE &&
               std::memcmp(&preserved, &before, sizeof(preserved)) == 0,
           "hostile source rejects without partial publication");
  }

  auto missing = valid.source();
  missing.projection = nullptr;
  preserved = before;
  expect(d6::export_semantic(missing, preserved) == ARENA_RESULT_INTERNAL_FAILURE &&
             std::memcmp(&preserved, &before, sizeof(preserved)) == 0,
         "missing private input rejects without publishing");
}

}  // namespace

int main() {
  exports_complete_topology_only_packet();
  exports_pending_transit_phase();
  accepts_exact_risk_boundary();
  rejects_hostile_sources_atomically();
  if (failures != 0) {
    std::cerr << failures << " D6 ABI test(s) failed\n";
    return 1;
  }
  std::cout << "D6 ABI tests passed\n";
  return 0;
}
