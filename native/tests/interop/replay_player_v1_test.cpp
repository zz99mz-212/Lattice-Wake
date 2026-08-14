#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "arena/replay_player_v1.h"
#include "content/catalog/d4_fixture.hpp"
#include "persistence/artifact.hpp"
#include "sim/bootstrap/mixed_v2/mixed_seven_bootstrap_assembler_v1.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/climate/climate_manifest.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

namespace catalog = latticewake::content::catalog;
namespace persistence = latticewake::persistence;
namespace progression = latticewake::sim::progression;
namespace sim = latticewake::sim;
namespace worldgen = latticewake::universe::worldgen;
namespace climate = latticewake::universe::climate;
namespace universe_progression = latticewake::universe::progression;
namespace mixed_bootstrap = latticewake::sim::bootstrap::mixed_v2;
namespace mixed_binding = latticewake::content::mixed_v2::binding;
namespace body = latticewake::sim::actors::embodiment;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

sim::SimulationConfig config() {
  return {.session_id = 91U,
          .master_seed = UINT64_C(0x123456789abcdef0),
          .ruleset_generation = 1U,
          .content_compatibility_generation = 1U,
          .tick_pipeline_version = sim::kTickPipelineVersion};
}

body::SupportMediumV1 mixed_medium(body::MorphologySuperfamilyV1 morphology) {
  switch (morphology) {
    case body::MorphologySuperfamilyV1::Crustacean:
    case body::MorphologySuperfamilyV1::MolluscanCephalopod:
    case body::MorphologySuperfamilyV1::AquaticAmphibious:
      return body::SupportMediumV1::SaltWater;
    case body::MorphologySuperfamilyV1::AerialAvian:
      return body::SupportMediumV1::Atmosphere;
    case body::MorphologySuperfamilyV1::Burrowing:
      return body::SupportMediumV1::Soil;
    case body::MorphologySuperfamilyV1::FieldFluidHybrid:
      return body::SupportMediumV1::FieldLattice;
    default: return body::SupportMediumV1::Solid;
  }
}

// Test-local copy of the sealed seven-resident bootstrap. This models the
// producer that historically wrote its two pointer-free objects directly.
persistence::ReplayMixedSevenBootstrapV1 mixed_bootstrap_fixture() {
  mixed_binding::MixedSevenBindingProposalV1 binding{};
  binding.catalog_generation = mixed_binding::kMixedSevenCatalogGenerationV1;
  binding.embodiment_request_count = mixed_bootstrap::kMixedSevenBootstrapActorCountV1;
  for (std::size_t lane = 0U; lane < mixed_bootstrap::kMixedSevenBootstrapLaneCountV1; ++lane) {
    auto& entry = binding.lanes[lane];
    entry.lane = static_cast<std::uint8_t>(lane);
    entry.role = static_cast<mixed_binding::MixedSevenLaneRoleV1>(lane);
    entry.active = 1U; entry.tell_count = 1U;
    entry.content_identity = {static_cast<std::uint16_t>(10U + lane)};
    entry.faction_identity = {static_cast<std::uint16_t>(20U + lane)};
    entry.faction_doctrine_identity = {static_cast<std::uint16_t>(30U + lane)};
    entry.primary_action_identity = {static_cast<std::uint16_t>(40U + lane)};
    entry.tell_identities[0] = {static_cast<std::uint16_t>(50U + lane)};
    if (lane < mixed_bootstrap::kMixedSevenBootstrapActorCountV1) {
      auto& adapter = binding.embodiment_requests[lane];
      adapter.lane = static_cast<std::uint8_t>(lane);
      adapter.actor_identity = entry.content_identity;
      adapter.faction_identity = entry.faction_identity;
      adapter.faction_doctrine_identity = entry.faction_doctrine_identity;
    }
  }
  auto& reserved = binding.lanes.back(); reserved = {};
  reserved.lane = 7U; reserved.role = mixed_binding::MixedSevenLaneRoleV1::Reserved;
  mixed_binding::MixedSevenBindingReceiptV1 binding_receipt{};
  binding_receipt.active_lane_count = mixed_binding::kMixedSevenActiveLaneCountV1;
  binding_receipt.catalog_generation = mixed_binding::kMixedSevenCatalogGenerationV1;
  binding_receipt.work_units = 1U;
  binding_receipt.source_transport_sha256.bytes[0] = 1U;

  sim::integration::D4Environment environment(1U, {});
  mixed_bootstrap::MixedSevenBootstrapRequestV1 request{};
  request.binding = &binding; request.binding_receipt = &binding_receipt;
  request.expected_source_transport_sha256 = binding_receipt.source_transport_sha256;
  request.heads.resident = {701U, 401U, 702U, 703U, 704U, 705U};
  request.heads.d4_law_generation_head = environment.law_spec.law_head;
  request.heads.d4_habitat_head = 302U;
  request.resident_context = {request.heads.resident, environment.schema.universe_id,
      environment.schema.world_id, environment.schema.schema_digest};
  request.deterministic_generation_seed = 901U; request.boss_parent_identity = 951U;
  request.work_ceiling = mixed_bootstrap::kMixedSevenBootstrapMaximumWorkUnitsV1;
  for (std::size_t lane = 0U; lane < request.initial_lanes.size(); ++lane) {
    auto& initial = request.initial_lanes[lane];
    initial.issuer_sequence = 1000U + lane; initial.issuer_sequence_head = 1100U + lane;
    initial.coordinate.coordinate_head = 1200U + lane;
    initial.coordinate.reference_frame_id = 1300U;
    initial.coordinate.axes = {static_cast<std::int64_t>(lane), 2, 3, 4};
    if (lane == 0U) {
      const auto* player_node = environment.topology.find_node(
          sim::integration::kD4PlayerNode);
      if (player_node != nullptr)
        for (std::size_t axis = 0U; axis < initial.coordinate.axes.size(); ++axis)
          initial.coordinate.axes[axis] = player_node->coordinate.axes[axis];
    }
    initial.health_status = {.current_health = lane < 5U ? 100U : 200U,
                             .maximum_health = lane < 5U ? 100U : 200U,
                             .status_head = 705U};
    if (lane == 0U) {
      initial.health_status.current_health = 1000U;
      initial.health_status.maximum_health = 1000U;
    }
  }
  for (std::size_t lane = 0U; lane < request.actors.size(); ++lane) {
    auto& actor = request.actors[lane]; const auto& entry = binding.lanes[lane];
    actor.actor_identity = entry.content_identity; actor.faction_identity = entry.faction_identity;
    actor.faction_doctrine_identity = entry.faction_doctrine_identity;
    actor.faction_binding_identity = 1400U + lane;
    const auto morphology = static_cast<body::MorphologySuperfamilyV1>(lane);
    actor.generation.stable_identity = 1500U + lane;
    actor.generation.explicit_seed = request.deterministic_generation_seed + lane;
    actor.generation.d4_habitat_head = request.heads.d4_habitat_head;
    actor.generation.catalog_generation_head = request.heads.resident.content_catalog_head;
    actor.generation.habitat = {request.heads.d4_law_generation_head,
      request.heads.d4_habitat_head, 1600U + lane, 1700U + lane};
    actor.generation.morphology = morphology;
    actor.generation.support_medium = mixed_medium(morphology);
    actor.generation.culture_receipt_id = 1800U + lane;
    actor.generation.faction = {request.heads.resident.content_catalog_head,
      1900U + lane, 2000U + lane};
    actor.generation.role_receipt_id = 2100U + lane;
    actor.generation.ethical_disposition_receipt_id = 2200U + lane;
  }
  for (std::size_t component = 0U; component < request.boss_components.size(); ++component) {
    auto& boss = request.boss_components[component];
    const auto& entry = binding.lanes[5U + component];
    boss.component_identity = entry.content_identity; boss.faction_identity = entry.faction_identity;
    boss.faction_doctrine_identity = entry.faction_doctrine_identity;
    boss.stable_identity = 2300U + component; boss.faction_binding_identity = 2400U + component;
    boss.parent_identity = request.boss_parent_identity; boss.phase_head = 2500U;
    boss.phase_generation = 1U; boss.active = 1U;
  }
  persistence::ReplayMixedSevenBootstrapV1 result{};
  expect(mixed_bootstrap::assemble_mixed_seven_bootstrap_v1(
             request, result.proposal, result.receipt).status ==
             mixed_bootstrap::MixedSevenBootstrapStatusV1::Ready,
         "C ABI legacy fixture seals a valid MixedSeven bootstrap");
  return result;
}

sim::Command command_for(std::uint64_t tick, std::uint64_t sequence,
                         sim::ActionKind kind) {
  sim::Command result{};
  result.session_id = 91U;
  result.target_tick = tick;
  result.issuer_sequence = sequence;
  result.kind = kind;
  result.tick_pipeline_version = sim::kTickPipelineVersion;
  return result;
}

persistence::Replay d4_replay(std::uint64_t& terminal_hash) {
  sim::Simulation simulation(config());
  const std::array first = {command_for(1U, 1U, sim::ActionKind::MovePositiveAxis0)};
  const std::array second = {command_for(2U, 2U, sim::ActionKind::CombatProbe)};
  const auto one = simulation.advance_one_tick(first);
  const auto two = simulation.advance_one_tick(second);
  terminal_hash = two.canonical_hash;
  return {.configuration = config(),
          .ticks = {{.tick = 1U, .commands = {first[0]}},
                    {.tick = 2U, .commands = {second[0]}}},
          .checkpoints = {{.tick = 1U, .canonical_hash = one.canonical_hash},
                          {.tick = 2U, .canonical_hash = two.canonical_hash}}};
}

catalog::Catalog campaign_catalog() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) ==
             catalog::AdmissionStatus::Valid,
         "campaign catalog admits");
  return result;
}

sim::D4ContentSetup campaign_setup(const catalog::Catalog& value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(value, bytes) == catalog::AdmissionStatus::Valid,
         "campaign catalog canonicalizes");
  return {.contract_version = sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = value.header.content_generation,
          .canonical_bytes = static_cast<std::uint32_t>(bytes.size),
          .active_controls = {{{.control = sim::D4ContentControl::Q,
                                .action = sim::ActionKind::TargetedQStrike,
                                .content_entry = 1U},
                               {.control = sim::D4ContentControl::W,
                                .action = sim::ActionKind::RoutePulse,
                                .content_entry = 1U},
                               {.control = sim::D4ContentControl::D,
                                .action = sim::ActionKind::CausalBandage,
                               .content_entry = 1U}}}};
}

constexpr std::uint64_t climate_unit(climate::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

climate::ClimateManifest climate_manifest_for_segment() {
  climate::ClimateManifestSpec spec{
      .schema_version = climate::kClimateManifestSchemaVersionV2,
      .manifest_id = 1U,
      .generation = 1U,
      .universe_id = 101U,
      .world_id = 202U,
      .world_head = 1U,
      .universe_law_head = 1U,
      .celestial_solution_head = 1U,
      .topology_head = 1U,
      .material_head = 1U,
      .field_head = 1U,
      .weather_grammar_id = 1U,
      .forecast_model_id = 1U,
      .cpu_fallback_id = 1U,
      .calendar = {.calendar_id = 1U,
                   .mode = climate::SeasonalMode::Cyclic,
                   .epoch_universe_tick = 0U,
                   .cycle_duration = {100U, 1U},
                   .season_count = 1U},
      .forcing_count = 1U,
      .zone_count = 1U,
      .event_type_count = 1U,
      .topology_binding_count = 3U,
      .resident_budget = {.maximum_active_regions = 1U,
                          .maximum_active_fronts = 1U,
                          .maximum_active_boundaries = 1U,
                          .maximum_active_sources = 1U,
                          .maximum_observers = 1U,
                          .maximum_active_events = 1U,
                          .maximum_event_duration_ticks = 10U,
                          .maximum_topology_zone_bindings = 3U}};
  spec.calendar.seasons[0] = {.season_id = 1U, .start_phase_numerator = 0U};
  spec.forcings[0] = {.forcing_id = 2U,
                      .kind = climate::ForcingKind::LocalWeatherSource,
                      .source_entity_id = 3U,
                      .driver_head = 1U,
                      .law_head = 1U,
                      .response_field_id = 4U,
                      .unit_id = 5U,
                      .minimum_value = -10,
                      .maximum_value = 10,
                      .seasonal_driver = true};
  spec.zones[0] = {.zone_id = 20U,
                   .topology_region_id = 30U,
                   .topology_head = 1U,
                   .active_axis_mask = UINT16_C(0x000f),
                   .environmental_media_mask = static_cast<std::uint32_t>(
                       climate::EnvironmentalMedium::Atmosphere),
                   .hazard_budget_units = 10U};
  auto& type = spec.event_types[0];
  type = {.event_type_id = 3U,
          .family = climate::WeatherFamily::Precipitation,
          .severity = climate::HazardSeverity::Harmful,
          .cause_forcing_id = 2U,
          .minimum_warning_lead_ticks = 2U,
          .shelter_rule_id = 4U,
          .counterplay_rule_id = 5U,
          .recovery_route_rule_id = 6U,
          .effect_count = 1U,
          .cue_count = 3U,
          .zone_id = 20U,
          .required_route_rule_id = 7U,
          .required_route_target_kind = climate::TopologyTargetKind::Edge,
          .required_route_target_id = 10U,
          .shelter_target_kind = climate::TopologyTargetKind::Node,
          .shelter_target_id = 1U,
          .recovery_route_target_kind = climate::TopologyTargetKind::Edge,
          .recovery_route_target_id = 11U};
  type.effects[0] = {.kind = climate::WeatherEffectKind::TopologyRouteCost,
                     .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                     .minimum_value = 1,
                     .maximum_value = 1,
                     .disclosed_to_player = true,
                     .target_scope = climate::EffectTargetScope::TopologyEdge,
                     .combination_law = climate::EffectCombinationLaw::AddChecked,
                     .target_id = 10U,
                     .aggregate_minimum_value = 0,
                     .aggregate_maximum_value = 10};
  type.cues[0] = {.kind = climate::AccessibilityCueKind::Pattern, .cue_id = 1U};
  type.cues[1] = {.kind = climate::AccessibilityCueKind::Text, .cue_id = 2U};
  type.cues[2] = {.kind = climate::AccessibilityCueKind::Audio, .cue_id = 3U};
  spec.topology_bindings[0] = {
      .target_kind = climate::TopologyTargetKind::Node,
      .target_id = 1U,
      .target_head = 1U,
      .zone_id = 20U,
      .safety_rule_id = 4U,
      .safety_roles = static_cast<std::uint8_t>(
          climate::TopologySafetyRole::Shelter),
      .preserved_during_weather = true};
  spec.topology_bindings[1] = {
      .target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 10U,
      .target_head = 1U,
      .zone_id = 20U,
      .safety_rule_id = 7U,
      .safety_roles = static_cast<std::uint8_t>(
          climate::TopologySafetyRole::RequiredRoute),
      .preserved_during_weather = true};
  spec.topology_bindings[2] = {
      .target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 11U,
      .target_head = 1U,
      .zone_id = 20U,
      .safety_rule_id = 6U,
      .safety_roles = static_cast<std::uint8_t>(
          climate::TopologySafetyRole::RecoveryRoute),
      .preserved_during_weather = true};
  const auto built = climate::make_climate_manifest(spec);
  expect(built.status == climate::ManifestStatus::Valid && built.manifest.has_value(),
         "D5 C ABI climate segment manifest admits");
  return *built.manifest;
}

climate::WeatherEvent climate_event_for_segment(
    const climate::ClimateManifest& manifest) {
  return {.event_id = 1U,
          .manifest_id = manifest.manifest_id,
          .manifest_generation = manifest.generation,
          .manifest_digest = manifest.canonical_digest,
          .universe_id = manifest.universe_id,
          .world_id = manifest.world_id,
          .world_head = manifest.world_head,
          .law_head = manifest.universe_law_head,
          .topology_head = manifest.topology_head,
          .event_type_id = 3U,
          .cause_forcing_id = 2U,
          .season_id = 1U,
          .zone_id = 20U,
          .start_universe_tick = 3U,
          .end_universe_tick = 5U,
          .update_cadence_ticks = 1U,
          .forecast = {.model_id = manifest.forecast_model_id,
                       .issued_universe_tick = 1U,
                       .earliest_start_tick = 3U,
                       .latest_start_tick = 3U,
                       .confidence_basis_points = 9000U},
          .effect_count = 1U,
          .effects = {{{.kind = climate::WeatherEffectKind::TopologyRouteCost,
                        .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                        .value = 1}}},
          .manifest_schema_version = manifest.schema_version};
}

std::shared_ptr<const persistence::ResumableClimateSetup>
copy_climate_setup(const sim::D4ResumableClimateSetupImage& source) {
  auto result = std::make_shared<persistence::ResumableClimateSetup>();
  result->manifest = source.manifest;
  result->evolution_contract_version = source.evolution_contract_version;
  result->manifest_digest = source.manifest_digest;
  result->input_digest = source.input_digest;
  result->output_digest = source.output_digest;
  result->universe_tick = source.universe_tick;
  result->deterministic_seed = source.deterministic_seed;
  result->scalar_cpu_fallback_complete = source.scalar_cpu_fallback_complete;
  result->emitted_event_count = source.emitted_event_count;
  result->emitted_events = source.emitted_events;
  return result;
}

struct Evidence final { worldgen::WorldCandidate candidate{}; worldgen::WorldAdmission admission{}; };

Evidence evidence_for(const catalog::Catalog& content) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto contract = universe_progression::d5_live_product_contract();
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema, .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  Evidence result{};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(worldgen::generate_world_candidate(request, content, proof, result.candidate) ==
                 worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(result.candidate, content, proof,
                                             result.admission) == worldgen::WorldgenStatus::Valid,
         "campaign worldgen evidence admits");
  return result;
}

sim::Command transition(sim::Simulation& simulation, std::uint64_t tick,
                        std::uint64_t sequence) {
  auto result = command_for(tick, sequence, sim::ActionKind::MovePositiveAxis0);
  expect(sim::integration::write_transition_payload(simulation.preview_d4_transition(), result),
         "D4 transition command encodes");
  return result;
}

sim::Command objective(std::uint64_t tick, std::uint32_t issuer,
                       std::uint64_t sequence, sim::ActionKind kind,
                       const sim::checkpoint::CanonicalBaseState& state) {
  auto result = command_for(tick, sequence, kind);
  result.issuer_id = issuer;
  result.actor_id = issuer;
  sim::encode_action_payload(result, {.objective_id = state.d4.encounter.objective_id,
                                      .objective_head = state.d4.encounter.objective_head});
  return result;
}

bool record(persistence::Replay& replay, sim::Simulation& simulation,
            std::span<const sim::Command> commands) {
  const auto receipt = simulation.advance_one_tick(commands);
  if (!receipt.committed) return false;
  persistence::ReplayTick tick{};
  tick.tick = receipt.committed_tick;
  tick.commands.assign(commands.begin(), commands.end());
  replay.ticks.push_back(std::move(tick));
  replay.checkpoints.push_back({.tick = receipt.committed_tick,
                                .canonical_hash = receipt.canonical_hash});
  return true;
}

persistence::Replay d5_replay() {
  const auto catalog_value = campaign_catalog();
  const auto evidence = evidence_for(catalog_value);
  const sim::SimulationConfig campaign_config{
      .session_id = 91U, .master_seed = UINT64_C(0x123456789abcdef0),
      .ruleset_generation = 1U, .content_compatibility_generation = 1U,
      .tick_pipeline_version = sim::kTickPipelineVersion,
      .content_setup = campaign_setup(catalog_value)};
  sim::Simulation live(campaign_config);
  persistence::Replay replay{.configuration = campaign_config};
  sim::checkpoint::CanonicalBaseState state{};
  const auto move = command_for(1U, 1U, sim::ActionKind::MovePositiveAxis0);
  expect(record(replay, live, std::span(&move, 1U)), "D4 ingress records");
  const auto forward = transition(live, 2U, 2U);
  expect(record(replay, live, std::span(&forward, 1U)) && record(replay, live, {}),
         "D4 forward vow records");
  const auto returned = transition(live, 4U, 3U);
  expect(record(replay, live, std::span(&returned, 1U)) && record(replay, live, {}),
         "D4 return vow records");
  const auto restore = command_for(6U, 4U, sim::ActionKind::MoveNegativeAxis0);
  expect(record(replay, live, std::span(&restore, 1U)) && live.export_base_state(state),
         "D4 ingress restoration records");
  const auto telegraph = objective(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike, state);
  expect(record(replay, live, std::span(&telegraph, 1U)) && live.export_base_state(state),
         "D4 objective telegraph records");
  const auto guard = objective(8U, 0U, 5U, sim::ActionKind::GuardObjective, state);
  expect(record(replay, live, std::span(&guard, 1U)) && live.export_base_state(state),
         "D4 objective guard records");
  const auto strike = objective(9U, 1U, 2U, sim::ActionKind::CommitBossStrike, state);
  expect(record(replay, live, std::span(&strike, 1U)), "D4 completion records");
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const progression::D5CutoverRequest cutover{
      .expected_d4_canonical_hash = live.canonical_hash(),
      .world_candidate = &evidence.candidate, .world_admission = &evidence.admission,
      .projection = {.schema_id = policy.projection.schema_id,
                     .hidden_axis_mask = policy.projection.hidden_axis_mask,
                     .route_preview_capacity = policy.projection.required_route_previews,
                     .disclosure_flags = policy.projection.disclosure_flags}};
  sim::progression::D5ReplayCutoverImage image{};
  const bool cut_over =
      live.cut_over_to_d5(cutover) == progression::D4ToD5CutoverStatus::CutOver;
  auto consequence = live.campaign_snapshot();
  const bool confronted = cut_over &&
      live.confront_d5_deception(consequence.campaign_hash,
                                 consequence.d5_evidence_chain_head) ==
          progression::D5DeceptionStatus::Confronted;
  consequence = live.campaign_snapshot();
  const bool chose = confronted &&
      live.choose_d5_aftermath(progression::D5AftermathChoice::BindWitness,
                               consequence.campaign_hash,
                               consequence.d5_consequence_head) ==
          progression::D5ConsequenceStatus::Selected;
  expect(cut_over && chose &&
             live.export_d5_replay_cutover(image),
         "replay captures admitted D5 cutover");
  replay.d5_cutover = image;
  const auto route = live.d5_route_previews()[0];
  const progression::D5Intent intent{.kind = progression::D5IntentKind::SelectRoute,
                                      .route_id = route.route_id,
                                      .authority_head = route.authority_head};
  expect(route.ready && live.submit_d5_intent(intent).status ==
                            progression::D5IntentStatus::Committed,
         "replay captures legal D5 intent");
  replay.d5_intents.push_back({.sequence = 1U, .intent = intent,
                               .canonical_hash = live.canonical_hash()});
  replay.d5_final_checkpoint = {.intent_count = 1U, .canonical_hash = live.canonical_hash()};
  return replay;
}

persistence::Replay d5_climate_segment_replay() {
  const auto catalog_value = campaign_catalog();
  const auto evidence = evidence_for(catalog_value);
  const auto manifest = climate_manifest_for_segment();
  const std::array events = {climate_event_for_segment(manifest)};
  const sim::SimulationConfig campaign_config{
      .session_id = 91U,
      .master_seed = UINT64_C(0x123456789abcdef0),
      .ruleset_generation = 1U,
      .content_compatibility_generation = 1U,
      .tick_pipeline_version = sim::kTickPipelineVersion,
      .content_setup = campaign_setup(catalog_value),
      .climate_setup = {
          .manifest = &manifest,
          .proposal = {.manifest_digest = manifest.canonical_digest,
                       .input_digest = 6U,
                       .output_digest = 7U,
                       .universe_tick = 1U,
                       .deterministic_seed = 8U,
                       .scalar_cpu_fallback_complete = true,
                       .emitted_events = events}}};
  auto live = std::make_unique<sim::Simulation>(campaign_config);
  sim::checkpoint::CanonicalBaseState state{};
  const auto move = command_for(1U, 1U, sim::ActionKind::MovePositiveAxis0);
  expect(live->advance_one_tick(std::span(&move, 1U)).committed &&
             live->export_base_state(state) && state.d4.climate.enabled &&
             state.d4.climate.event_count != 0U,
         "D5 C ABI fixture admits non-null climate D4 anchor");
  const auto forward = transition(*live, 2U, 2U);
  expect(live->advance_one_tick(std::span(&forward, 1U)).committed &&
             live->advance_one_tick({}).committed,
         "D5 C ABI climate fixture settles forward vow");
  const auto returned = transition(*live, 4U, 3U);
  expect(live->advance_one_tick(std::span(&returned, 1U)).committed &&
             live->advance_one_tick({}).committed,
         "D5 C ABI climate fixture settles inverse vow");
  const auto restore = command_for(6U, 4U, sim::ActionKind::MoveNegativeAxis0);
  expect(live->advance_one_tick(std::span(&restore, 1U)).committed &&
             live->export_base_state(state),
         "D5 C ABI climate fixture restores D4 ingress");
  const auto telegraph = objective(live->tick() + 1U, 1U, 1U,
                                   sim::ActionKind::TelegraphBossStrike, state);
  expect(live->advance_one_tick(std::span(&telegraph, 1U)).committed &&
             live->export_base_state(state),
         "D5 C ABI climate fixture telegraphs objective");
  const auto guard = objective(live->tick() + 1U, 0U, 5U,
                               sim::ActionKind::GuardObjective, state);
  expect(live->advance_one_tick(std::span(&guard, 1U)).committed &&
             live->export_base_state(state),
         "D5 C ABI climate fixture guards objective");
  const auto strike = objective(live->tick() + 1U, 1U, 2U,
                                sim::ActionKind::CommitBossStrike, state);
  expect(live->advance_one_tick(std::span(&strike, 1U)).committed,
         "D5 C ABI climate fixture completes D4 objective");

  const auto policy = universe_progression::make_d5_live_product_fixture();
  const progression::D5CutoverRequest cutover{
      .expected_d4_canonical_hash = live->canonical_hash(),
      .world_candidate = &evidence.candidate,
      .world_admission = &evidence.admission,
      .projection = {.schema_id = policy.projection.schema_id,
                     .hidden_axis_mask = policy.projection.hidden_axis_mask,
                     .route_preview_capacity = policy.projection.required_route_previews,
                     .disclosure_flags = policy.projection.disclosure_flags}};
  expect(live->cut_over_to_d5(cutover) == progression::D4ToD5CutoverStatus::CutOver,
         "D5 C ABI climate fixture enters D5");
  auto consequence = live->campaign_snapshot();
  expect(live->confront_d5_deception(consequence.campaign_hash,
                                     consequence.d5_evidence_chain_head) ==
             progression::D5DeceptionStatus::Confronted,
         "D5 C ABI climate fixture records the harmed faction confrontation");
  consequence = live->campaign_snapshot();
  expect(live->choose_d5_aftermath(
             progression::D5AftermathChoice::BindWitness,
             consequence.campaign_hash, consequence.d5_consequence_head) ==
             progression::D5ConsequenceStatus::Selected,
         "D5 C ABI climate fixture records the witness aftermath");
  const auto route = live->d5_route_previews()[0];
  const progression::D5Intent select{
      .kind = progression::D5IntentKind::SelectRoute,
      .route_id = route.route_id,
      .authority_head = route.authority_head};
  expect(route.ready &&
             live->submit_d5_intent(select).status == progression::D5IntentStatus::Committed,
         "D5 C ABI climate fixture selects route");

  sim::progression::CampaignStateImage campaign{};
  expect(live->export_campaign_state(campaign),
         "D5 C ABI climate fixture exports imported-segment campaign root");
  auto segment_cold = std::make_unique<sim::Simulation>(campaign_config);
  expect(segment_cold->import_campaign_state(campaign) ==
             progression::CampaignStateImportStatus::Imported,
         "D5 C ABI climate fixture cold-imports campaign root");
  const auto segment_snapshot = segment_cold->campaign_snapshot().d5;
  const auto segment_transition = policy.routes[0].steps[0].transition_id;
  const progression::D5Intent traverse{
      .kind = progression::D5IntentKind::TraverseOrdinaryEdge,
      .route_id = segment_snapshot.selected_route_id,
      .transition_id = segment_transition,
      .authority_head = segment_snapshot.canonical_head};
  const auto segment_receipt = segment_cold->submit_d5_intent(traverse);
  sim::D5ReplayTranscript transcript{};
  expect(segment_receipt.status == progression::D5IntentStatus::Committed &&
             segment_cold->export_d5_replay_transcript(transcript) &&
             transcript.segment_anchor.has_value() &&
             transcript.segment_climate_setup.has_value() &&
             transcript.segment_anchor->d4_anchor.d4.climate.enabled &&
             transcript.intents.size() == 1U &&
             transcript.final_canonical_hash == segment_cold->canonical_hash(),
         "D5 C ABI fixture exports non-null-climate imported segment");
  persistence::Replay replay{.configuration = campaign_config};
  // Replay metadata is pointer-free; the imported segment carries its own
  // immutable climate startup material.
  replay.configuration.climate_setup = {};
  if (!transcript.segment_anchor.has_value() ||
      !transcript.segment_climate_setup.has_value() ||
      transcript.intents.size() != 1U) {
    return replay;
  }
  replay.d5_segment_anchor = {
      .campaign = *transcript.segment_anchor,
      .climate_setup = copy_climate_setup(*transcript.segment_climate_setup),
      .root_campaign_hash = transcript.segment_anchor->campaign_hash};
  replay.d5_intents = {{.sequence = 1U,
                        .intent = transcript.intents[0].intent,
                        .canonical_hash = transcript.intents[0].canonical_hash}};
  replay.d5_final_checkpoint = {.intent_count = 1U,
                                .canonical_hash = transcript.final_canonical_hash};
  return replay;
}

arena_replay_player_create_request_v1 request_for(const std::vector<std::byte>& bytes,
                                                   std::uint32_t cancelled = 0U) {
  return {.struct_size = sizeof(arena_replay_player_create_request_v1),
          .abi_version = ARENA_REPLAY_PLAYER_ABI_VERSION_V1,
          .replay_bytes = reinterpret_cast<const std::uint8_t*>(bytes.data()),
          .replay_byte_count = static_cast<std::uint32_t>(bytes.size()),
          .cancellation_requested = cancelled,
          .reserved_must_be_zero = 0U};
}

arena_replay_player_operation_request_v1 operation(std::uint32_t cancelled = 0U) {
  return {.struct_size = sizeof(arena_replay_player_operation_request_v1),
          .abi_version = ARENA_REPLAY_PLAYER_ABI_VERSION_V1,
          .cancellation_requested = cancelled,
          .reserved_must_be_zero = 0U};
}

void write_u32(std::vector<std::byte>& bytes, std::uint32_t value) {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    bytes.push_back(static_cast<std::byte>(value >> shift));
}

void write_u64(std::vector<std::byte>& bytes, std::uint64_t value) {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    bytes.push_back(static_cast<std::byte>(value >> shift));
}

void replace_u32(std::vector<std::byte>& bytes, std::size_t offset,
                 std::uint32_t value) {
  for (std::size_t index = 0U; index < 4U; ++index)
    bytes[offset + index] = static_cast<std::byte>(value >> (index * 8U));
}

void replace_u16(std::vector<std::byte>& bytes, std::size_t offset,
                 std::uint16_t value) {
  bytes[offset] = static_cast<std::byte>(value);
  bytes[offset + 1U] = static_cast<std::byte>(value >> 8U);
}

void replace_u64(std::vector<std::byte>& bytes, std::size_t offset,
                 std::uint64_t value) {
  for (std::size_t index = 0U; index < 8U; ++index)
    bytes[offset + index] = static_cast<std::byte>(value >> (index * 8U));
}

std::uint64_t payload_checksum(std::span<const std::byte> bytes) {
  std::uint64_t value = UINT64_C(14695981039346656037);
  for (const auto byte : bytes) {
    value ^= std::to_integer<std::uint8_t>(byte);
    value *= UINT64_C(1099511628211);
  }
  return value;
}

std::uint32_t read_u32(std::span<const std::byte> bytes, std::size_t offset) {
  std::uint32_t value = 0U;
  for (std::size_t index = 0U; index < 4U; ++index)
    value |= std::to_integer<std::uint32_t>(bytes[offset + index]) <<
             static_cast<unsigned>(index * 8U);
  return value;
}

void zero_historical_legacy_bootstrap_spacers(std::span<std::byte> bytes) {
  expect(bytes.size() == persistence::kReplayMixedSevenBootstrapLegacyBytesV1,
         "C ABI legacy fixture receives the frozen v1 extent");
  std::size_t offset = 4U;
  const auto zero = [&](std::size_t count) {
    std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(offset), count,
                std::byte{0});
    offset += count;
  };
  zero(4U); offset += 64U + 8U;
  for (std::size_t lane = 0U; lane < 7U; ++lane) {
    offset += 22U; zero(2U); offset += 24U;
  }
  for (std::size_t actor = 0U; actor < 5U; ++actor) {
    offset += 84U; zero(4U); offset += 32U + 10U; zero(2U);
    offset += 384U + 8U + 16U + 16U; zero(4U);
    offset += 32U + 56U + 86U; zero(2U);
  }
  offset += 104U;
  for (std::size_t lane = 0U; lane < 8U; ++lane) {
    offset += 180U; zero(4U);
  }
  offset += 48U + 4U; zero(4U); offset += 64U;
  expect(offset == bytes.size(),
         "C ABI legacy fixture canonicalizes every historical spacer");
}

std::vector<std::byte> authentic_legacy_mixed_replay(std::uint64_t& terminal_hash) {
  auto mixed_config = config();
  mixed_config.resident_profile = sim::D4ResidentProfile::MixedSeven;
  const auto bootstrap = mixed_bootstrap_fixture();
  sim::Simulation live(mixed_config);
  const auto admitted = live.import_mixed_seven_bootstrap(bootstrap.proposal,
                                                           bootstrap.receipt);
  if (admitted != sim::MixedSevenBootstrapImportStatusV1::Imported) return {};
  const auto first = live.advance_one_tick({});
  terminal_hash = first.canonical_hash;
  persistence::Replay replay{};
  replay.configuration = mixed_config;
  replay.mixed_seven_bootstrap = bootstrap;
  replay.ticks.push_back({.tick = 1U, .commands = {}});
  replay.checkpoints.push_back({.tick = 1U, .canonical_hash = first.canonical_hash});
  std::vector<std::byte> v2;
  expect(admitted == sim::MixedSevenBootstrapImportStatusV1::Imported && first.committed &&
             persistence::encode_replay(replay, v2) == persistence::ArtifactError::None,
         "C ABI legacy fixture produces a valid v2 replay root");
  if (v2.size() < persistence::kArtifactHeaderBytes + 24U) return {};
  constexpr std::size_t kHeader = persistence::kArtifactHeaderBytes;
  const std::size_t metadata_extent = 12U + read_u32(v2, kHeader + 8U);
  const std::size_t bootstrap_chunk = kHeader + metadata_extent;
  const std::size_t bootstrap_payload = bootstrap_chunk + 12U;
  const std::size_t bootstrap_size = read_u32(v2, bootstrap_chunk + 8U);
  if (bootstrap_payload + bootstrap_size > v2.size()) return {};
  std::vector<std::byte> raw(
      persistence::kReplayMixedSevenBootstrapLegacyBytesV1);
  std::memcpy(raw.data(), &bootstrap.proposal, sizeof(bootstrap.proposal));
  std::memcpy(raw.data() + sizeof(bootstrap.proposal), &bootstrap.receipt,
              sizeof(bootstrap.receipt));
  zero_historical_legacy_bootstrap_spacers(raw);
  expect(raw.size() == persistence::kReplayMixedSevenBootstrapLegacyBytesV1 &&
             raw.size() == bootstrap_size + 114U,
         "C ABI fixture uses the frozen authentic v1 bootstrap extent");
  std::vector<std::byte> legacy;
  legacy.insert(legacy.end(), v2.begin(),
                v2.begin() + static_cast<std::ptrdiff_t>(bootstrap_payload));
  replace_u16(legacy, bootstrap_chunk + 6U,
              persistence::kReplayMixedSevenBootstrapWireVersionV1);
  replace_u32(legacy, bootstrap_chunk + 8U,
              static_cast<std::uint32_t>(raw.size()));
  legacy.insert(legacy.end(), raw.begin(), raw.end());
  legacy.insert(legacy.end(),
                v2.begin() + static_cast<std::ptrdiff_t>(bootstrap_payload + bootstrap_size),
                v2.end());
  replace_u32(legacy, 24U, static_cast<std::uint32_t>(legacy.size() - kHeader));
  replace_u64(legacy, 28U, payload_checksum(std::span(legacy).subspan(kHeader)));
  return legacy;
}

void test_d4_lifecycle_and_negative_controls() {
  arena_replay_player_capabilities_v1 caps{};
  std::uint32_t required = 0U;
  expect(arena_replay_player_get_capabilities_v1(nullptr, 0U, &required) ==
             ARENA_REPLAY_PLAYER_RESULT_BUFFER_TOO_SMALL_V1 && required == sizeof(caps),
         "capabilities negotiate exact size");
  expect(arena_replay_player_get_capabilities_v1(&caps, sizeof(caps),
             reinterpret_cast<std::uint32_t*>(&caps)) ==
             ARENA_REPLAY_PLAYER_RESULT_OUTPUT_OVERLAP_V1,
         "capabilities reject overlapping output ranges");

  std::uint64_t terminal_hash = 0U;
  std::vector<std::byte> bytes;
  expect(persistence::encode_replay(d4_replay(terminal_hash), bytes) == persistence::ArtifactError::None,
         "D4 replay encodes");
  arena_replay_player_handle_v1 handle = UINT64_C(0xfeed);
  arena_replay_player_load_receipt_v1 load{};
  required = 0U;
  expect(arena_replay_player_create_v1(nullptr, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1 && handle == UINT64_C(0xfeed),
         "null create fails without output mutation");
  auto oversized = request_for(bytes);
  oversized.replay_byte_count = ARENA_REPLAY_PLAYER_MAX_ARTIFACT_BYTES_V1 + 1U;
  expect(arena_replay_player_create_v1(&oversized, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1 && handle == UINT64_C(0xfeed),
         "oversized caller artifact rejects before parsing or allocation");
  auto cancelled = request_for(bytes, 1U);
  std::memset(&load, 0xa5, sizeof(load)); required = UINT32_C(0xa5a5a5a5);
  expect(arena_replay_player_create_v1(&cancelled, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_CANCELLED_V1 &&
             reinterpret_cast<const std::uint8_t*>(&load)[0] == UINT8_C(0xa5) &&
             required == UINT32_C(0xa5a5a5a5),
         "cancelled create preserves every caller output");
  auto create = request_for(bytes);
  required = 0U;
  expect(arena_replay_player_create_v1(&create, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && load.d4_tick_count == 2U &&
             required == sizeof(load),
         "create returns bounded copied load receipt");
  arena_replay_player_step_receipt_v1 step{};
  auto cancel_op = operation(1U);
  std::memset(&step, 0x5a, sizeof(step)); required = UINT32_C(0x5a5a5a5a);
  expect(arena_replay_player_advance_v1(handle, &cancel_op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_CANCELLED_V1 &&
             reinterpret_cast<const std::uint8_t*>(&step)[0] == UINT8_C(0x5a) &&
             required == UINT32_C(0x5a5a5a5a),
         "cancelled advance cannot mutate replay or caller output");
  const auto op = operation();
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             step.operation == ARENA_REPLAY_PLAYER_OPERATION_D4_TICK_V1 && step.terminal == 0U,
         "first D4 operation copies its replay receipt");
  arena_replay_player_snapshot_v1 snapshot{};
  expect(arena_replay_player_copy_snapshot_v1(handle, &snapshot, sizeof(snapshot), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && snapshot.dimension == 4U,
         "snapshot is copied from private replay authority");
  arena_replay_player_d4_projection_v1 projection{};
  expect(arena_replay_player_copy_d4_projection_v1(handle, &projection, sizeof(projection), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && projection.dimension == 4U,
         "D4 projection is copied for future managed presentation");
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && step.terminal == 1U &&
             step.canonical_hash == terminal_hash,
         "D4 terminal hash is exact");
  expect(arena_replay_player_restart_v1(handle, &op, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             load.accepted_input_bytes == bytes.size() &&
             arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
                 ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "restart deterministically recreates private replay state");
  expect(arena_replay_player_destroy_v1(handle) == ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
                 ARENA_REPLAY_PLAYER_RESULT_INVALID_HANDLE_V1,
         "destroy invalidates generation-safe handle");
}

void test_authentic_legacy_mixed_bootstrap_c_abi() {
  std::uint64_t terminal_hash = 0U;
  const auto bytes = authentic_legacy_mixed_replay(terminal_hash);
  auto create = request_for(bytes);
  arena_replay_player_handle_v1 handle = 0U;
  arena_replay_player_load_receipt_v1 load{};
  std::uint32_t required = 0U;
  expect(!bytes.empty() &&
             arena_replay_player_create_v1(&create, &handle, &load, sizeof(load), &required) ==
                 ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             load.d4_tick_count == 1U && load.d5_intent_count == 0U,
         "C ABI directly loads the authentic legacy MixedSeven bootstrap replay");
  const auto op = operation();
  arena_replay_player_step_receipt_v1 step{};
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
                 ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             step.terminal == 1U && step.canonical_hash == terminal_hash,
         "C ABI advances authentic legacy bootstrap replay to its exact terminal hash");
  expect(arena_replay_player_destroy_v1(handle) == ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "C ABI destroys the authentic legacy bootstrap replay session");
}

void test_d5_order_and_divergence() {
  const auto source = d5_replay();
  std::vector<std::byte> bytes;
  expect(persistence::encode_replay(source, bytes) == persistence::ArtifactError::None,
         "D5 replay encodes");
  auto create = request_for(bytes);
  arena_replay_player_handle_v1 handle = 0U;
  arena_replay_player_load_receipt_v1 load{};
  std::uint32_t required = 0U;
  expect(arena_replay_player_create_v1(&create, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && load.d4_tick_count == 9U &&
             load.d5_intent_count == 1U,
         "D5 ABI replay loads as native private session");
  const auto op = operation();
  arena_replay_player_step_receipt_v1 step{};
  for (std::size_t index = 0; index < source.ticks.size(); ++index) {
    expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
               ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
               step.operation == ARENA_REPLAY_PLAYER_OPERATION_D4_TICK_V1 &&
               step.canonical_hash == source.checkpoints[index].canonical_hash,
           "D5 ABI preserves exact D4 replay order");
  }
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             step.operation == ARENA_REPLAY_PLAYER_OPERATION_D5_CUTOVER_V1,
         "D5 ABI applies cutover only after D4 prefix");
  arena_replay_player_d4_projection_v1 projection{};
  std::memset(&projection, 0x7c, sizeof(projection)); required = UINT32_C(0x7c7c7c7c);
  expect(arena_replay_player_copy_d4_projection_v1(handle, &projection, sizeof(projection), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_D4_PROJECTION_UNAVAILABLE_V1 &&
             reinterpret_cast<const std::uint8_t*>(&projection)[0] == UINT8_C(0x7c) &&
             required == UINT32_C(0x7c7c7c7c),
         "D5 rejects stale D4 projection without output mutation");
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && step.terminal == 1U &&
             step.operation == ARENA_REPLAY_PLAYER_OPERATION_D5_INTENT_V1 &&
             step.canonical_hash == source.d5_final_checkpoint->canonical_hash,
         "D5 intent reaches exact terminal campaign hash");
  expect(arena_replay_player_destroy_v1(handle) == ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "D5 session destroys");

  auto tampered = source;
  tampered.d5_intents[0].canonical_hash ^= UINT64_C(1);
  expect(persistence::encode_replay(tampered, bytes) == persistence::ArtifactError::None,
         "D5 divergent checkpoint encodes as evidence");
  create = request_for(bytes);
  expect(arena_replay_player_create_v1(&create, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "D5 divergent evidence loads before execution");
  for (std::size_t index = 0; index < source.ticks.size() + 1U; ++index) {
    expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
               ARENA_REPLAY_PLAYER_RESULT_OK_V1,
           "D5 divergence leaves valid prefix executable");
  }
  std::memset(&step, 0x33, sizeof(step)); required = UINT32_C(0x33333333);
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_REPLAY_DIVERGED_V1 &&
             reinterpret_cast<const std::uint8_t*>(&step)[0] == UINT8_C(0x33) &&
             required == UINT32_C(0x33333333),
         "D5 divergence invalidates replay without caller-output mutation");
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_REPLAY_REJECTED_V1,
         "divergent replay session cannot advance again");
  expect(arena_replay_player_destroy_v1(handle) == ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "divergent session remains safely destroyable");
}

void test_d5_climate_segment_c_abi() {
  const auto source = d5_climate_segment_replay();
  if (!source.d5_segment_anchor.has_value() ||
      !source.d5_final_checkpoint.has_value()) {
    expect(false, "D5 C ABI climate segment fixture has complete replay roots");
    return;
  }
  std::vector<std::byte> bytes;
  expect(persistence::encode_replay(source, bytes) == persistence::ArtifactError::None,
         "D5 C ABI climate segment encodes");
  auto create = request_for(bytes);
  arena_replay_player_handle_v1 handle = 0U;
  arena_replay_player_load_receipt_v1 load{};
  std::uint32_t required = 0U;
  expect(arena_replay_player_create_v1(&create, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             load.d4_tick_count == 0U && load.d5_intent_count == 1U,
         "C ABI creates a climate-enabled imported D5 segment");
  const auto op = operation();
  arena_replay_player_step_receipt_v1 step{};
  const auto root_hash = source.d5_segment_anchor->root_campaign_hash;
  const auto terminal_hash = source.d5_final_checkpoint->canonical_hash;
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 &&
             step.operation == ARENA_REPLAY_PLAYER_OPERATION_D5_CUTOVER_V1 &&
             step.canonical_hash == root_hash && step.terminal == 0U,
         "C ABI advances imported climate segment root");
  arena_replay_player_snapshot_v1 snapshot{};
  expect(arena_replay_player_copy_snapshot_v1(handle, &snapshot, sizeof(snapshot),
                                               &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && snapshot.dimension == 5U &&
             snapshot.canonical_hash == root_hash,
         "imported segment root exposes dimension five and exact root hash");
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && step.terminal == 1U &&
             step.operation == ARENA_REPLAY_PLAYER_OPERATION_D5_INTENT_V1 &&
             step.canonical_hash == terminal_hash,
         "C ABI reaches exact climate segment terminal hash");
  expect(arena_replay_player_restart_v1(handle, &op, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "C ABI restarts climate segment without reparsing caller bytes");
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && step.canonical_hash == root_hash &&
             arena_replay_player_copy_snapshot_v1(handle, &snapshot, sizeof(snapshot),
                                                  &required) ==
                 ARENA_REPLAY_PLAYER_RESULT_OK_V1 && snapshot.dimension == 5U &&
             snapshot.canonical_hash == root_hash,
         "restarted climate segment reproduces dimension five root parity");
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1 && step.terminal == 1U &&
             step.canonical_hash == terminal_hash,
         "restarted climate segment reproduces terminal hash parity");
  expect(arena_replay_player_destroy_v1(handle) == ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "climate segment session destroys");

  std::vector<std::byte> climate_identity;
  const auto& setup = *source.d5_segment_anchor->climate_setup;
  write_u32(climate_identity, setup.evolution_contract_version);
  write_u64(climate_identity, setup.manifest_digest);
  write_u64(climate_identity, setup.input_digest);
  write_u64(climate_identity, setup.output_digest);
  write_u64(climate_identity, setup.universe_tick);
  write_u64(climate_identity, setup.deterministic_seed);
  climate_identity.push_back(setup.scalar_cpu_fallback_complete ? std::byte{1}
                                                                   : std::byte{0});
  write_u32(climate_identity, static_cast<std::uint32_t>(setup.emitted_event_count));
  auto tampered = bytes;
  const auto identity = std::search(tampered.begin(), tampered.end(),
                                    climate_identity.begin(), climate_identity.end());
  expect(identity != tampered.end(),
         "climate segment wire exposes evolution-contract identity");
  if (identity == tampered.end()) return;
  const auto offset = static_cast<std::size_t>(identity - tampered.begin());
  replace_u32(tampered, offset, setup.evolution_contract_version + 1U);
  replace_u64(tampered, 28U,
              payload_checksum(std::span(tampered).subspan(
                  persistence::kArtifactHeaderBytes)));
  create = request_for(tampered);
  expect(arena_replay_player_create_v1(&create, &handle, &load, sizeof(load), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "re-checksummed climate version tamper loads before execution");
  std::memset(&step, 0x33, sizeof(step));
  required = UINT32_C(0x33333333);
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_REPLAY_REJECTED_V1 &&
             reinterpret_cast<const std::uint8_t*>(&step)[0] == UINT8_C(0x33) &&
             required == UINT32_C(0x33333333),
         "climate version tamper rejects on advance without caller-output mutation");
  std::memset(&step, 0x44, sizeof(step));
  required = UINT32_C(0x44444444);
  expect(arena_replay_player_advance_v1(handle, &op, &step, sizeof(step), &required) ==
             ARENA_REPLAY_PLAYER_RESULT_REPLAY_REJECTED_V1 &&
             reinterpret_cast<const std::uint8_t*>(&step)[0] == UINT8_C(0x44) &&
             required == UINT32_C(0x44444444),
         "climate version tamper permanently invalidates C ABI session");
  expect(arena_replay_player_destroy_v1(handle) == ARENA_REPLAY_PLAYER_RESULT_OK_V1,
         "tampered climate segment remains safely destroyable");
}

}  // namespace

int main() {
  test_d4_lifecycle_and_negative_controls();
  test_authentic_legacy_mixed_bootstrap_c_abi();
  test_d5_order_and_divergence();
  test_d5_climate_segment_c_abi();
  return failures == 0 ? 0 : 1;
}
