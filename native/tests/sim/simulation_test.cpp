#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <string_view>
#include <vector>

#include "content/catalog/catalog.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace allocation_fault {
std::ptrdiff_t fail_after = -1;
}

void *operator new(std::size_t size) {
  if (allocation_fault::fail_after == 0) throw std::bad_alloc();
  if (allocation_fault::fail_after > 0) --allocation_fault::fail_after;
  if (void *pointer = std::malloc(size)) return pointer;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
  try {
    return ::operator new(size);
  } catch (const std::bad_alloc &) {
    return nullptr;
  }
}
void *operator new[](std::size_t size, const std::nothrow_t &) noexcept {
  return ::operator new(size, std::nothrow);
}
void operator delete(void *pointer) noexcept { std::free(pointer); }
void operator delete[](void *pointer) noexcept { std::free(pointer); }
void operator delete(void *pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void *pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete(void *pointer, const std::nothrow_t &) noexcept {
  std::free(pointer);
}
void operator delete[](void *pointer, const std::nothrow_t &) noexcept {
  std::free(pointer);
}

// The raw D6 callback/migration seam exists only to exercise hostile and
// rollback controls in this executable. Its definitions deliberately do not
// enter latticewake_sim or the shared/public product symbol graph.
namespace latticewake::sim::progression::d6::v1::test_access {
D5ToD6CutoverStatus SimulationD6RawAccessV1::cut_over(
    ::latticewake::sim::Simulation& simulation,
    const D5ToD6CutoverRequest& request) noexcept {
  return simulation.cut_over_to_d6(request);
}

D6CampaignImportStatus SimulationD6RawAccessV1::import_state(
    ::latticewake::sim::Simulation& simulation,
    const CampaignStateImage& predecessor,
    const D6CampaignPersistenceImage& image,
    const D6CampaignColdImportRequest& request) noexcept {
  return simulation.import_d6_campaign_state(predecessor, image, request);
}
}  // namespace latticewake::sim::progression::d6::v1::test_access

namespace {

using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::CommandRejection;
using latticewake::sim::CanonicalStateForHash;
using latticewake::sim::RandomDomain;
using latticewake::sim::RandomStreams;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
using latticewake::sim::TickPhase;
namespace catalog = latticewake::content::catalog;
namespace progression = latticewake::sim::progression;
namespace worldgen = latticewake::universe::worldgen;
namespace universe_progression = latticewake::universe::progression;
namespace high_migration = latticewake::persistence::migrations::high_dimensions;
namespace high_session = latticewake::sim::progression::high_dimensions;
namespace d6_trust = latticewake::sim::progression::d6::v1::product_trust;
namespace d6_raw_test =
    latticewake::sim::progression::d6::v1::test_access;

template <typename T>
concept ExposesRawD6Cutover = requires(
    T& simulation, const progression::d6::v1::D5ToD6CutoverRequest& request) {
  simulation.cut_over_to_d6(request);
};
template <typename T>
concept ExposesRawD6Import = requires(
    T& simulation, const progression::CampaignStateImage& predecessor,
    const progression::d6::v1::D6CampaignPersistenceImage& image,
    const progression::d6::v1::D6CampaignColdImportRequest& request) {
  simulation.import_d6_campaign_state(predecessor, image, request);
};
static_assert(!ExposesRawD6Cutover<Simulation>);
static_assert(!ExposesRawD6Import<Simulation>);

[[nodiscard]] progression::d6::v1::D5ToD6CutoverStatus raw_d6_cutover(
    Simulation& simulation,
    const progression::d6::v1::D5ToD6CutoverRequest& request) {
  return d6_raw_test::SimulationD6RawAccessV1::cut_over(simulation, request);
}

[[nodiscard]] progression::d6::v1::D6CampaignImportStatus raw_d6_import(
    Simulation& simulation, const progression::CampaignStateImage& predecessor,
    const progression::d6::v1::D6CampaignPersistenceImage& image,
    const progression::d6::v1::D6CampaignColdImportRequest& request) {
  return d6_raw_test::SimulationD6RawAccessV1::import_state(
      simulation, predecessor, image, request);
}

int failures = 0;

bool same_d5_intent(const progression::D5Intent& left,
                    const progression::D5Intent& right) {
  return left.kind == right.kind && left.route_id == right.route_id &&
         left.transition_id == right.transition_id &&
         left.authority_head == right.authority_head &&
         left.target_tick == right.target_tick;
}

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

bool choose_d5_aftermath_for_route(Simulation& simulation,
                                   std::size_t route_index) {
  auto campaign = simulation.campaign_snapshot();
  if (campaign.d5_revelation_phase ==
          progression::D5RevelationPhase::AwaitingConfrontation &&
      simulation.confront_d5_deception(campaign.campaign_hash,
                                       campaign.d5_evidence_chain_head) !=
          progression::D5DeceptionStatus::Confronted)
    return false;
  campaign = simulation.campaign_snapshot();
  return simulation.choose_d5_aftermath(
             route_index == 0U ? progression::D5AftermathChoice::BindWitness
                               : progression::D5AftermathChoice::SealWake,
             campaign.campaign_hash, campaign.d5_consequence_head) ==
         progression::D5ConsequenceStatus::Selected;
}

SimulationConfig config(std::uint64_t seed = 0x123456789abcdef0ULL) {
  return SimulationConfig{
      .session_id = 77,
      .master_seed = seed,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
  };
}

Command command_for(std::uint64_t tick, std::uint64_t sequence,
                    ActionKind kind = ActionKind::MovePositiveAxis0) {
  Command command;
  command.session_id = 77;
  command.target_tick = tick;
  command.issuer_id = 0;
  command.issuer_sequence = sequence;
  command.kind = kind;
  command.actor_id = 0;
  command.tick_pipeline_version = latticewake::sim::kTickPipelineVersion;
  return command;
}

latticewake::sim::D4ContentSetup campaign_content_setup(
    const catalog::Catalog &value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(value, bytes) == catalog::AdmissionStatus::Valid,
         "D5 replay fixture catalog canonicalizes");
  return {.contract_version = latticewake::sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = value.header.content_generation,
          .canonical_bytes = static_cast<std::uint32_t>(bytes.size),
          .active_controls = {{{.control = latticewake::sim::D4ContentControl::Q,
                                .action = ActionKind::TargetedQStrike,
                                .content_entry = 1U},
                               {.control = latticewake::sim::D4ContentControl::W,
                                .action = ActionKind::RoutePulse,
                                .content_entry = 1U},
                               {.control = latticewake::sim::D4ContentControl::D,
                                .action = ActionKind::CausalBandage,
                                .content_entry = 1U}}}};
}

struct CampaignWorldgenEvidence final {
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
};

CampaignWorldgenEvidence campaign_worldgen(const catalog::Catalog &content) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto contract = universe_progression::d5_live_product_contract();
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema,
      .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  CampaignWorldgenEvidence result{};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(worldgen::generate_world_candidate(request, content, proof, result.candidate) ==
                 worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(result.candidate, content, proof,
                                             result.admission) ==
                 worldgen::WorldgenStatus::Valid,
         "D5 replay fixture worldgen evidence admits");
  return result;
}

high_migration::MigrationResult migrate_completed_d5(
    const progression::D5SessionStateImage &image) {
  const auto d5_policy = universe_progression::make_d5_live_product_fixture();
  const auto d6_policy =
      universe_progression::production::v1::make_d6_production_policy_v1();
  high_migration::SessionDocument source{};
  source.contract = {
      .coordinate_schema = d5_policy.successor_schema,
      .heads = {.universe_head = d5_policy.heads.universe_head,
                .topology_head = d5_policy.heads.topology_head,
                .law_head = d5_policy.heads.law_head,
                .content_head = d5_policy.heads.content_head}};
  source.records.push_back({
      .kind = high_migration::SessionRecordKind::Actor,
      .identity = image.actor.actor_id,
      .axes = image.actor.position.axes,
      .edge_progress = image.actor.position.edge_progress,
      .state_identity = image.actor.node_id,
      .reference_identity = image.actor.actor_class,
      .causal_head = image.actor.state_head,
      .resource_quantity = image.actor.energy,
      .lore_pin = UINT64_C(0x44354c4f52453031),
      .climate_pin = UINT64_C(0x4435434c494d3031)});
  std::vector<std::byte> bytes{};
  expect(high_migration::encode_document(source, bytes) ==
             high_migration::MigrationError::None,
         "completed D5 campaign source encodes for same-handle D6 cutover");
  high_migration::MigrationResult result{};
  expect(high_migration::migrate_one_dimension(
             bytes, {.expected_source = source.contract,
                     .policy = &d6_policy.policy,
                     .admission = &d6_policy.admission}, result) ==
             high_migration::MigrationError::None,
         "completed D5 campaign migrates exactly one dimension for D6 cutover");
  return result;
}

bool accept_d6_attestation(
    const high_session::HighDimensionExternalAttestation &attestation,
    high_session::HighDimensionAttestationVerification &verification,
    void *context) noexcept {
  const auto *accept = static_cast<const bool *>(context);
  if (accept == nullptr || !*accept) return false;
  verification = {.accepted = true,
                  .authority_contract_id = UINT64_C(0x4436415554483031),
                  .authority_head = UINT64_C(0x4436415554483032),
                  .attestation_digest = attestation.attestation_digest};
  return attestation.attestation_digest != 0U;
}

namespace climate = latticewake::universe::climate;

constexpr std::uint64_t climate_unit(const climate::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

climate::ClimateManifest d6_durability_climate_manifest(
    const std::uint64_t generation = 1U) {
  climate::ClimateManifestSpec spec{
      .schema_version = climate::kClimateManifestSchemaVersionV2,
      .manifest_id = 1U,
      .generation = generation,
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
  spec.calendar.seasons[0U] = {.season_id = 1U, .start_phase_numerator = 0U};
  spec.forcings[0U] = {.forcing_id = 2U,
                        .kind = climate::ForcingKind::LocalWeatherSource,
                        .source_entity_id = 3U,
                        .driver_head = 1U,
                        .law_head = 1U,
                        .response_field_id = 4U,
                        .unit_id = 5U,
                        .minimum_value = -10,
                        .maximum_value = 10,
                        .seasonal_driver = true};
  spec.zones[0U] = {.zone_id = 20U,
                    .topology_region_id = 30U,
                    .topology_head = 1U,
                    .active_axis_mask = UINT16_C(0x000f),
                    .environmental_media_mask = static_cast<std::uint32_t>(
                        climate::EnvironmentalMedium::Atmosphere),
                    .hazard_budget_units = 10U};
  auto& type = spec.event_types[0U];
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
  type.effects[0U] = {.kind = climate::WeatherEffectKind::TopologyRouteCost,
                      .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                      .minimum_value = 1,
                      .maximum_value = 1,
                      .disclosed_to_player = true,
                      .target_scope = climate::EffectTargetScope::TopologyEdge,
                      .combination_law = climate::EffectCombinationLaw::AddChecked,
                      .target_id = 10U,
                      .aggregate_minimum_value = 0,
                      .aggregate_maximum_value = 10};
  type.cues[0U] = {.kind = climate::AccessibilityCueKind::Pattern, .cue_id = 1U};
  type.cues[1U] = {.kind = climate::AccessibilityCueKind::Text, .cue_id = 2U};
  type.cues[2U] = {.kind = climate::AccessibilityCueKind::Audio, .cue_id = 3U};
  spec.topology_bindings[0U] = {
      .target_kind = climate::TopologyTargetKind::Node,
      .target_id = 1U,
      .target_head = 1U,
      .zone_id = 20U,
      .safety_rule_id = 4U,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::Shelter),
      .preserved_during_weather = true};
  spec.topology_bindings[1U] = {
      .target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 10U,
      .target_head = 1U,
      .zone_id = 20U,
      .safety_rule_id = 7U,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::RequiredRoute),
      .preserved_during_weather = true};
  spec.topology_bindings[2U] = {
      .target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 11U,
      .target_head = 1U,
      .zone_id = 20U,
      .safety_rule_id = 6U,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::RecoveryRoute),
      .preserved_during_weather = true};
  const auto built = climate::make_climate_manifest(spec);
  expect(built.status == climate::ManifestStatus::Valid &&
             built.manifest.has_value(),
         "D6 durability climate manifest admits");
  return *built.manifest;
}

climate::WeatherEvent d6_durability_climate_event(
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

std::shared_ptr<const latticewake::persistence::ResumableClimateSetup>
resumable_climate_setup_from_image(
    const latticewake::sim::D4ResumableClimateSetupImage& source) {
  auto result = std::make_shared<latticewake::persistence::ResumableClimateSetup>();
  result->manifest = source.manifest;
  result->evolution_contract_version = source.evolution_contract_version;
  result->manifest_digest = source.manifest_digest;
  result->input_digest = source.input_digest;
  result->output_digest = source.output_digest;
  result->universe_tick = source.universe_tick;
  result->deterministic_seed = source.deterministic_seed;
  result->scalar_cpu_fallback_complete = source.scalar_cpu_fallback_complete;
  result->emitted_event_count = source.emitted_event_count;
  for (std::size_t index = 0U; index < result->emitted_event_count; ++index)
    result->emitted_events[index] = source.emitted_events[index];
  return result;
}

Command transition_command(
    std::uint64_t tick, std::uint64_t sequence,
    const latticewake::sim::integration::D4TransitionPreview &preview) {
  auto command = command_for(tick, sequence);
  expect(latticewake::sim::integration::write_transition_payload(preview, command),
         "D5 replay fixture writes a legal transition receipt");
  return command;
}

Command objective_command(
    std::uint64_t tick, std::uint32_t issuer, std::uint64_t sequence,
    ActionKind kind, const latticewake::sim::checkpoint::D4EncounterImage &encounter) {
  auto command = command_for(tick, sequence, kind);
  command.issuer_id = issuer;
  command.actor_id = issuer;
  latticewake::sim::encode_action_payload(
      command, latticewake::sim::ObjectivePayload{.objective_id = encounter.objective_id,
                                                   .objective_head = encounter.objective_head});
  return command;
}

void test_repeatable_hashes_and_exact_tick() {
  Simulation first(config());
  Simulation second(config());
  const std::array commands = {
      command_for(1, 1, ActionKind::MovePositiveAxis0),
  };
  const auto first_receipt = first.advance_one_tick(commands);
  const auto second_receipt = second.advance_one_tick(commands);
  expect(first_receipt.committed && second_receipt.committed, "valid tick commits");
  expect(first_receipt.committed_tick == 1 && first.tick() == 1, "one call advances exactly one tick");
  expect(first_receipt.canonical_hash == second_receipt.canonical_hash, "same seed and command hash identically");

  const auto before = first.canonical_hash();
  const auto empty = first.advance_one_tick({});
  expect(empty.committed && first.tick() == 2 && before != empty.canonical_hash,
         "empty fixed tick advances once and hashes after commit");
}

void test_total_order_and_phases() {
  Simulation left(config());
  Simulation right(config());
  auto positive = command_for(1, 2, ActionKind::MovePositiveAxis0);
  auto negative = command_for(1, 1, ActionKind::MoveNegativeAxis0);
  const std::array first_order = {positive, negative};
  const std::array second_order = {negative, positive};
  const auto left_receipt = left.advance_one_tick(first_order);
  const auto right_receipt = right.advance_one_tick(second_order);
  expect(left_receipt.canonical_hash == right_receipt.canonical_hash,
         "command order is stable independent of arrival order");
  expect(left.snapshot().actor0_axis0 == right.snapshot().actor0_axis0,
         "ordered commands produce one canonical movement result");
  expect(left_receipt.phase_count == latticewake::sim::kCanonicalPhaseOrder.size(),
         "all canonical phases execute");
  expect(left_receipt.phases == latticewake::sim::kCanonicalPhaseOrder,
         "receipt exposes frozen phase order");
  expect(left_receipt.phases[3] == TickPhase::MovementIntegration &&
             left_receipt.phases[11] == TickPhase::CanonicalHashAndCheckpoint,
         "movement precedes canonical hashing");
}

void test_pipeline_version_is_bound_to_identity() {
  RandomStreams streams(0x123456789abcdef0ULL);
  CanonicalStateForHash version_one;
  version_one.tick_pipeline_version = latticewake::sim::kTickPipelineVersion;
  CanonicalStateForHash version_two = version_one;
  version_two.tick_pipeline_version = latticewake::sim::kTickPipelineVersion + 1;
  expect(latticewake::sim::canonical_hash(version_one, streams) !=
             latticewake::sim::canonical_hash(version_two, streams),
         "pipeline version is encoded in the canonical hash identity");

  Simulation normal(config());
  const auto normal_before = normal.canonical_hash();
  auto mismatched_command = command_for(1, 1);
  mismatched_command.tick_pipeline_version = latticewake::sim::kTickPipelineVersion + 1;
  const auto mismatch = normal.advance_one_tick(std::span(&mismatched_command, 1));
  expect(!mismatch.committed && mismatch.rejection == CommandRejection::UnsupportedTickPipeline &&
             normal.canonical_hash() == normal_before,
         "command for a different phase pipeline rejects without mutation");

  auto unsupported_config = config();
  unsupported_config.tick_pipeline_version = latticewake::sim::kTickPipelineVersion + 1;
  Simulation unsupported(unsupported_config);
  const auto unsupported_before = unsupported.canonical_hash();
  const auto unsupported_receipt = unsupported.advance_one_tick({});
  expect(!unsupported_receipt.committed &&
             unsupported_receipt.rejection == CommandRejection::UnsupportedTickPipeline &&
             unsupported.canonical_hash() == unsupported_before,
         "binary rejects a configured pipeline it does not implement");
}

void test_rejections_are_atomic() {
  Simulation simulation(config());
  const auto initial_hash = simulation.canonical_hash();
  auto invalid_version = command_for(1, 1);
  invalid_version.envelope_version = 9;
  auto receipt = simulation.advance_one_tick(std::span(&invalid_version, 1));
  expect(!receipt.committed && receipt.rejection == CommandRejection::UnsupportedEnvelopeVersion,
         "invalid envelope rejects with stable reason");
  expect(simulation.tick() == 0 && simulation.canonical_hash() == initial_hash,
         "rejected version cannot mutate state");

  auto wrong_actor = command_for(1, 1);
  wrong_actor.actor_id = 1;
  receipt = simulation.advance_one_tick(std::span(&wrong_actor, 1));
  expect(receipt.rejection == CommandRejection::UnauthorizedIssuer && simulation.canonical_hash() == initial_hash,
         "invalid actor authorization rejects without mutation");

  auto unknown_actor = command_for(1, 1);
  unknown_actor.issuer_id = 1;
  unknown_actor.actor_id = 1;
  receipt = simulation.advance_one_tick(std::span(&unknown_actor, 1));
  expect(receipt.rejection == CommandRejection::UnknownAction && simulation.canonical_hash() == initial_hash,
         "known hostile actor rejects player-only actions without mutation");

  auto unknown_action = command_for(1, 1);
  unknown_action.kind = static_cast<ActionKind>(999);
  receipt = simulation.advance_one_tick(std::span(&unknown_action, 1));
  expect(receipt.rejection == CommandRejection::UnknownAction && simulation.canonical_hash() == initial_hash,
         "invalid action rejects without mutation");

  auto stale = command_for(0, 1);
  receipt = simulation.advance_one_tick(std::span(&stale, 1));
  expect(receipt.rejection == CommandRejection::StaleTick && simulation.canonical_hash() == initial_hash,
         "late command fails closed");

  auto future = command_for(2, 1);
  receipt = simulation.advance_one_tick(std::span(&future, 1));
  expect(receipt.rejection == CommandRejection::FutureTick && simulation.canonical_hash() == initial_hash,
         "future command fails closed");

  std::array<Command, latticewake::sim::kMaximumCommandsPerTick + 1> too_many{};
  for (std::size_t index = 0; index < too_many.size(); ++index) {
    too_many[index] = command_for(1, index + 1);
  }
  receipt = simulation.advance_one_tick(too_many);
  expect(receipt.rejection == CommandRejection::TooManyCommands && simulation.canonical_hash() == initial_hash,
         "over-budget command batch fails closed");

  const std::array duplicate = {command_for(1, 1), command_for(1, 1)};
  receipt = simulation.advance_one_tick(duplicate);
  expect(receipt.rejection == CommandRejection::DuplicateIssuerSequence && simulation.canonical_hash() == initial_hash,
         "duplicate command fails closed");

  auto malformed = command_for(1, 1);
  malformed.payload_size = 17;
  receipt = simulation.advance_one_tick(std::span(&malformed, 1));
  expect(receipt.rejection == CommandRejection::MalformedPayload && simulation.canonical_hash() == initial_hash,
         "out-of-envelope payload rejects without mutation");
}

void test_streams_and_noncanonical_activity() {
  Simulation gameplay_a(config());
  Simulation gameplay_b(config());
  const auto before_cosmetic_hash = gameplay_a.canonical_hash();
  RandomStreams first_streams(0x123456789abcdef0ULL);
  RandomStreams second_streams(0x123456789abcdef0ULL);
  const auto cosmetic_a = first_streams.state(RandomDomain::Cosmetics);
  const auto combat_a = first_streams.state(RandomDomain::Combat);
  expect(cosmetic_a != combat_a, "domain streams have different derived states");
  expect(first_streams.state(RandomDomain::World) == second_streams.state(RandomDomain::World),
         "same seed recreates each stream");

  RandomStreams cosmetic_consumer(0x123456789abcdef0ULL);
  RandomStreams gameplay_only(0x123456789abcdef0ULL);
  const auto cosmetic_draw = cosmetic_consumer.next(RandomDomain::Cosmetics);
  expect(cosmetic_draw != 0, "cosmetic domain produces a deterministic draw");
  expect(cosmetic_consumer.state(RandomDomain::Combat) == gameplay_only.state(RandomDomain::Combat) &&
             cosmetic_consumer.next(RandomDomain::Combat) == gameplay_only.next(RandomDomain::Combat),
         "cosmetic draws cannot perturb gameplay streams");
  const auto combat_before_invalid_domain = cosmetic_consumer.state(RandomDomain::Combat);
  const auto invalid_domain = static_cast<RandomDomain>(latticewake::sim::kRandomDomainCount);
  expect(cosmetic_consumer.next(invalid_domain) == 0 &&
             cosmetic_consumer.state(invalid_domain) == 0 &&
             cosmetic_consumer.state(RandomDomain::Combat) == combat_before_invalid_domain,
         "invalid random domain fails closed without indexing or mutating a stream");

  // No render, audio, wall-clock, or worker-count parameter exists on the
  // simulation command/tick API.  Its snapshot contains canonical values only.
  expect(gameplay_a.snapshot().canonical_hash == before_cosmetic_hash,
         "presentation activity has no route into canonical state");

  const std::array combat = {command_for(1, 1, ActionKind::CombatProbe)};
  const auto a = gameplay_a.advance_one_tick(combat);
  const auto b = gameplay_b.advance_one_tick(combat);
  expect(a.canonical_hash == b.canonical_hash, "combat stream is repeatable");

  Simulation different_seed(config(0xfeedfaceULL));
  const auto changed_seed = different_seed.advance_one_tick(combat);
  expect(changed_seed.canonical_hash != a.canonical_hash, "altered seed changes canonical hash");

  Simulation changed_command(config());
  const std::array moved = {command_for(1, 1, ActionKind::MoveNegativeAxis0)};
  const auto changed = changed_command.advance_one_tick(moved);
  expect(changed.canonical_hash != a.canonical_hash, "altered command changes canonical hash");
}

void test_arithmetic_limits_fail_closed() {
  std::uint64_t next_tick = 42;
  expect(!latticewake::sim::detail::try_next_tick(std::numeric_limits<std::uint64_t>::max(), next_tick) &&
             next_tick == 42,
         "maximum tick rejects without wrapping or mutating output");

  std::int64_t next_axis0 = 19;
  expect(!latticewake::sim::detail::try_add_axis0(std::numeric_limits<std::int64_t>::max(), 1, next_axis0) &&
             next_axis0 == 19,
         "positive movement overflow rejects without mutating output");
  expect(!latticewake::sim::detail::try_add_axis0(std::numeric_limits<std::int64_t>::min(), -1, next_axis0) &&
             next_axis0 == 19,
         "negative movement overflow rejects without mutating output");
}

void test_d5_cutover_failure_paths_are_atomic() {
  Simulation cancelled(config());
  Simulation parity(config());
  const auto d4_hash = cancelled.canonical_hash();
  const latticewake::sim::progression::D5CutoverRequest cancellation{
      .cancellation_requested = true};
  expect(cancelled.cut_over_to_d5(cancellation) ==
             latticewake::sim::progression::D4ToD5CutoverStatus::Cancelled &&
             cancelled.campaign_phase() ==
                 latticewake::sim::progression::CampaignPhase::D4 &&
             cancelled.canonical_hash() == d4_hash,
         "cancelled D4-to-D5 cutover preserves the canonical D4 authority");

  const auto command = command_for(1U, 1U);
  const auto cancelled_tick =
      cancelled.advance_one_tick(std::span(&command, 1U));
  const auto parity_tick = parity.advance_one_tick(std::span(&command, 1U));
  expect(cancelled_tick.committed && parity_tick.committed &&
             cancelled_tick.canonical_hash == parity_tick.canonical_hash,
         "the next D4 tick remains deterministic after cutover cancellation");

  auto unavailable = config();
  unavailable.content_setup.contract_version = 9U;
  Simulation zero_hash(unavailable);
  const auto before_failure = zero_hash.canonical_hash();
  expect(before_failure == 0U &&
             zero_hash.cut_over_to_d5({}) ==
                 latticewake::sim::progression::D4ToD5CutoverStatus::CanonicalExportUnavailable &&
             zero_hash.campaign_phase() ==
                 latticewake::sim::progression::CampaignPhase::D4 &&
             zero_hash.canonical_hash() == before_failure,
         "zero canonical hash rejects cutover without publishing D5 state");
}

void test_d5_replay_transcript_is_complete_and_rejection_atomic() {
  catalog::Catalog content{};
  expect(catalog::admit(catalog::make_d4_fixture(), content) ==
             catalog::AdmissionStatus::Valid,
         "D5 replay fixture catalog admits");
  const auto evidence = campaign_worldgen(content);
  auto campaign_config = config();
  campaign_config.content_setup = campaign_content_setup(content);
  Simulation simulation(campaign_config);

  const auto move = command_for(1U, 1U);
  const auto restore_origin =
      command_for(6U, 4U, ActionKind::MoveNegativeAxis0);
  const auto moved = simulation.advance_one_tick(std::span(&move, 1U));
  const auto forward = transition_command(2U, 2U, simulation.preview_d4_transition());
  const auto forwarded = simulation.advance_one_tick(std::span(&forward, 1U));
  const auto forward_settled = simulation.advance_one_tick({});
  const auto returned = transition_command(4U, 3U, simulation.preview_d4_transition());
  const auto return_committed = simulation.advance_one_tick(std::span(&returned, 1U));
  const auto return_settled = simulation.advance_one_tick({});
  const auto origin_restored =
      simulation.advance_one_tick(std::span(&restore_origin, 1U));
  expect(moved.committed && forwarded.committed && forward_settled.committed &&
             return_committed.committed && return_settled.committed &&
             origin_restored.committed,
         "D5 replay fixture fulfills the D4 Return Vow");

  latticewake::sim::checkpoint::CanonicalBaseState d4{};
  expect(simulation.export_base_state(d4),
         "D5 replay fixture exports the completed D4 encounter image");
  auto telegraph = objective_command(7U, 1U, 1U, ActionKind::TelegraphBossStrike,
                                     d4.d4.encounter);
  const auto telegraphed = simulation.advance_one_tick(std::span(&telegraph, 1U));
  expect(simulation.export_base_state(d4),
         "D5 replay fixture exports telegraphed D4 encounter state");
  auto guard = objective_command(8U, 0U, 5U, ActionKind::GuardObjective,
                                 d4.d4.encounter);
  const auto guarded = simulation.advance_one_tick(std::span(&guard, 1U));
  expect(simulation.export_base_state(d4),
         "D5 replay fixture exports guarded D4 encounter state");
  auto strike = objective_command(9U, 1U, 2U, ActionKind::CommitBossStrike,
                                  d4.d4.encounter);
  const auto struck = simulation.advance_one_tick(std::span(&strike, 1U));
  expect(telegraphed.committed, "D5 replay fixture telegraphs the D4 objective");
  expect(guarded.committed, "D5 replay fixture guards the D4 objective");
  expect(struck.committed, "D5 replay fixture completes the canonical D4 objective");

  const auto policy = universe_progression::make_d5_live_product_fixture();
  const progression::D5CutoverRequest cutover{
      .expected_d4_canonical_hash = simulation.canonical_hash(),
      .world_candidate = &evidence.candidate,
      .world_admission = &evidence.admission,
      .projection = {.schema_id = policy.projection.schema_id,
                     .hidden_axis_mask = policy.projection.hidden_axis_mask,
                     .route_preview_capacity = policy.projection.required_route_previews,
                     .disclosure_flags = policy.projection.disclosure_flags}};
  expect(simulation.cut_over_to_d5(cutover) ==
             progression::D4ToD5CutoverStatus::CutOver,
         "D5 replay fixture atomically publishes a cutover witness");
  expect(choose_d5_aftermath_for_route(simulation, 0U),
         "D5 replay fixture binds the explicit witness aftermath before routing");

  latticewake::sim::D5ReplayTranscript initial{};
  expect(simulation.export_d5_replay_transcript(initial) &&
             initial.intents.empty() &&
             initial.final_canonical_hash == simulation.canonical_hash(),
         "cutover begins with a complete empty D5 transcript");
  const auto before_rejection = simulation.canonical_hash();
  const auto rejected = simulation.submit_d5_intent(
      {.kind = progression::D5IntentKind::SelectRoute, .authority_head = 0U});
  latticewake::sim::D5ReplayTranscript after_rejection{};
  expect(rejected.status != progression::D5IntentStatus::Committed &&
             simulation.canonical_hash() == before_rejection &&
             simulation.export_d5_replay_transcript(after_rejection) &&
             after_rejection.intents.empty() &&
             after_rejection.final_canonical_hash == initial.final_canonical_hash,
         "rejected D5 intent leaves campaign and transcript unchanged");

  const auto route = simulation.d5_route_previews()[0];
  const progression::D5Intent select{.kind = progression::D5IntentKind::SelectRoute,
                                     .route_id = route.route_id,
                                     .authority_head = route.authority_head};
  const auto selected = simulation.submit_d5_intent(select);
  latticewake::sim::D5ReplayTranscript committed{};
  expect(route.ready && selected.status == progression::D5IntentStatus::Committed &&
             simulation.export_d5_replay_transcript(committed) &&
             committed.intents.size() == 1U &&
             committed.intents[0].intent.route_id == select.route_id &&
             committed.intents[0].intent.authority_head == select.authority_head &&
             committed.intents[0].canonical_hash == simulation.canonical_hash() &&
             committed.final_canonical_hash == simulation.canonical_hash(),
         "committed D5 intent appends one complete fixed-storage transcript entry");

  const auto before_export_allocation_failure = simulation.canonical_hash();
  latticewake::sim::D5ReplayTranscript retained = committed;
  allocation_fault::fail_after = 0;
  const bool exported_with_allocation_fault =
      simulation.export_d5_replay_transcript(retained);
  allocation_fault::fail_after = -1;
  expect(!exported_with_allocation_fault &&
             simulation.canonical_hash() == before_export_allocation_failure &&
             retained.intents.size() == committed.intents.size() &&
             retained.final_canonical_hash == committed.final_canonical_hash,
         "replay export allocation failure leaves canonical state and caller transcript unchanged");

  // Finish the admitted route and retain the exact final intent.  The campaign
  // must issue its D5 completion record only while this false->true intent is
  // atomically committed; no D6-facing caller has an issuance API.
  const auto after_select = simulation.campaign_snapshot().d5;
  progression::CampaignStateImage pre_final_campaign{};
  expect(simulation.export_campaign_state(pre_final_campaign) &&
             !pre_final_campaign.d5.objective_complete,
         "pre-completion D5 campaign exports as an immutable replay segment root");
  const auto &route_witness = policy.routes[0U];
  const auto ordinary = simulation.submit_d5_intent(
      {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
       .route_id = route.route_id,
       .transition_id = route_witness.steps[0U].transition_id,
       .authority_head = after_select.canonical_head});
  const auto at_seam = simulation.campaign_snapshot().d5;
  const auto seam = simulation.preview_d5_seam(route.route_id);
  const auto commit = simulation.submit_d5_intent(
      {.kind = progression::D5IntentKind::CommitSeam,
       .route_id = route.route_id,
       .transition_id = seam.plan.seam_id,
       .authority_head = at_seam.canonical_head,
       .target_tick = at_seam.tick});
  const auto pre_completion = simulation.campaign_snapshot().d5;
  const progression::D5Intent settle{
      .kind = progression::D5IntentKind::SettleTransit,
      .route_id = route.route_id,
      .authority_head = pre_completion.canonical_head,
      .target_tick = seam.plan.arrival_tick};
  const auto settled = simulation.submit_d5_intent(settle);
  progression::CampaignStateImage completed_campaign{};
  const auto final_hash = simulation.canonical_hash();
  expect(ordinary.status == progression::D5IntentStatus::Committed && seam.ready &&
             commit.status == progression::D5IntentStatus::Committed &&
             !pre_completion.objective_complete &&
             settled.status == progression::D5IntentStatus::Committed &&
             simulation.campaign_snapshot().d5.objective_complete &&
             simulation.tick() == settled.committed_tick &&
             simulation.export_campaign_state(completed_campaign) &&
             completed_campaign.version == progression::kCampaignStateImageVersion &&
             completed_campaign.completion_provenance.issued &&
             completed_campaign.completion_provenance.issuance_sequence == 1U &&
             completed_campaign.completion_provenance.pre_completion_state.tick ==
                 pre_completion.tick &&
             same_d5_intent(completed_campaign.completion_provenance.completion_intent,
                            settle) &&
             completed_campaign.completion_provenance.predecessor_campaign_hash != 0U &&
             completed_campaign.completion_provenance.provenance_digest != 0U &&
             completed_campaign.campaign_hash == final_hash,
         "final D5 intent atomically issues exactly one replayable native completion provenance record");

  Simulation cold(campaign_config);
  expect(cold.import_campaign_state(completed_campaign) ==
                 progression::CampaignStateImportStatus::Imported &&
             cold.canonical_hash() == final_hash && cold.tick() == settled.committed_tick &&
             cold.campaign_snapshot().d5.objective_complete,
         "cold campaign import privately replays the recorded false-to-true D5 completion edge");

  const auto cold_hash = cold.canonical_hash();
  auto missing_ledger = completed_campaign;
  missing_ledger.completion_provenance = {};
  auto forged_ledger = completed_campaign;
  ++forged_ledger.completion_provenance.d5_actor_identity;
  auto duplicate_ledger = completed_campaign;
  duplicate_ledger.completion_provenance.issuance_sequence = 2U;
  auto reordered_ledger = completed_campaign;
  reordered_ledger.completion_provenance.completion_intent.authority_head =
      completed_campaign.completion_provenance.pre_completion_state.canonical_head + 1U;
  expect(cold.import_campaign_state(missing_ledger) !=
                 progression::CampaignStateImportStatus::Imported &&
             cold.import_campaign_state(forged_ledger) !=
                 progression::CampaignStateImportStatus::Imported &&
             cold.import_campaign_state(duplicate_ledger) !=
                 progression::CampaignStateImportStatus::Imported &&
             cold.import_campaign_state(reordered_ledger) !=
                 progression::CampaignStateImportStatus::Imported &&
             cold.canonical_hash() == cold_hash,
         "missing, forged, duplicate, or reordered D5 completion ledgers fail closed without cold-authority mutation");

  latticewake::sim::D5ReplayTranscript final_transcript{};
  expect(simulation.export_d5_replay_transcript(final_transcript) &&
             final_transcript.intents.size() == 4U &&
             same_d5_intent(final_transcript.intents.back().intent, settle) &&
             final_transcript.final_canonical_hash == final_hash,
         "completed D5 transcript retains the final provenance-issuing intent in canonical order");
  Simulation replay(campaign_config);
  expect(replay.import_campaign_state(pre_final_campaign) ==
                 progression::CampaignStateImportStatus::Imported,
         "completion replay fixture imports the exact pre-completion campaign root");
  bool replayed = true;
  for (std::size_t index = 1U; index < final_transcript.intents.size(); ++index) {
    const auto &entry = final_transcript.intents[index];
    replayed = replayed &&
               replay.submit_d5_intent(entry.intent).status ==
                   progression::D5IntentStatus::Committed &&
               replay.canonical_hash() == entry.canonical_hash;
  }
  Simulation omitted(campaign_config);
  bool omitted_replayed = omitted.import_campaign_state(pre_final_campaign) ==
                         progression::CampaignStateImportStatus::Imported;
  for (std::size_t index = 1U; omitted_replayed &&
                              index + 1U < final_transcript.intents.size(); ++index) {
    omitted_replayed = omitted.submit_d5_intent(final_transcript.intents[index].intent).status ==
                      progression::D5IntentStatus::Committed;
  }
  Simulation reordered(campaign_config);
  const bool reordered_applied =
      reordered.import_campaign_state(pre_final_campaign) ==
      progression::CampaignStateImportStatus::Imported;
  const auto reordered_first = reordered_applied
      ? reordered.submit_d5_intent(final_transcript.intents.back().intent)
      : progression::D5IntentReceipt{};
  expect(replayed && replay.canonical_hash() == final_hash &&
             (!omitted_replayed || omitted.canonical_hash() != final_hash) &&
             reordered_applied &&
             reordered_first.status != progression::D5IntentStatus::Committed,
         "final-intent omission or reordering cannot reproduce a completed D5 campaign hash");
}

void test_same_handle_d5_to_d6_cutover_is_atomic_and_topology_only() {
  expect(progression::d6::v1::kMaximumD6TranscriptEntries ==
                 1U + 3U * universe_progression::high_dimensions::
                              kMaximumHighDimensionRouteSteps,
         "D6 transcript capacity includes bounded cooldown advances and is not a content ceiling");
  catalog::Catalog content{};
  expect(catalog::admit(catalog::make_d4_fixture(), content) ==
             catalog::AdmissionStatus::Valid,
         "D6 campaign fixture catalog admits");
  const auto evidence = campaign_worldgen(content);
  const auto durability_climate = d6_durability_climate_manifest();
  const std::array durability_events = {
      d6_durability_climate_event(durability_climate)};
  auto campaign_config = config();
  campaign_config.content_setup = campaign_content_setup(content);
  campaign_config.climate_setup = {
      .manifest = &durability_climate,
      .proposal = {.manifest_digest = durability_climate.canonical_digest,
                   .input_digest = 6U,
                   .output_digest = 7U,
                   .universe_tick = 1U,
                   .deterministic_seed = 8U,
                   .scalar_cpu_fallback_complete = true,
                   .emitted_events = durability_events}};
  auto simulation = std::make_unique<Simulation>(campaign_config);

  const auto move = command_for(1U, 1U);
  const auto restore_origin =
      command_for(6U, 4U, ActionKind::MoveNegativeAxis0);
  const auto moved = simulation->advance_one_tick(std::span(&move, 1U));
  const auto forward =
      transition_command(2U, 2U, simulation->preview_d4_transition());
  const auto forwarded = simulation->advance_one_tick(std::span(&forward, 1U));
  const auto forward_settled = simulation->advance_one_tick({});
  const auto returned =
      transition_command(4U, 3U, simulation->preview_d4_transition());
  const auto return_committed =
      simulation->advance_one_tick(std::span(&returned, 1U));
  const auto return_settled = simulation->advance_one_tick({});
  const auto origin_restored =
      simulation->advance_one_tick(std::span(&restore_origin, 1U));
  expect(moved.committed && forwarded.committed && forward_settled.committed &&
             return_committed.committed && return_settled.committed &&
             origin_restored.committed,
         "D6 fixture fulfills the D4 Return Vow");

  latticewake::sim::checkpoint::CanonicalBaseState d4{};
  expect(simulation->export_base_state(d4), "D6 fixture exports D4 objective state");
  const auto telegraph = objective_command(7U, 1U, 1U,
                                           ActionKind::TelegraphBossStrike,
                                           d4.d4.encounter);
  const auto telegraphed = simulation->advance_one_tick(std::span(&telegraph, 1U));
  expect(simulation->export_base_state(d4), "D6 fixture refreshes D4 encounter");
  const auto guard = objective_command(8U, 0U, 5U, ActionKind::GuardObjective,
                                       d4.d4.encounter);
  const auto guarded = simulation->advance_one_tick(std::span(&guard, 1U));
  expect(simulation->export_base_state(d4), "D6 fixture refreshes guarded encounter");
  const auto strike = objective_command(9U, 1U, 2U, ActionKind::CommitBossStrike,
                                        d4.d4.encounter);
  const auto struck = simulation->advance_one_tick(std::span(&strike, 1U));
  expect(telegraphed.committed && guarded.committed && struck.committed,
         "D6 fixture completes D4 before campaign cutovers");

  const auto d5_policy = universe_progression::make_d5_live_product_fixture();
  expect(simulation->cut_over_to_d5(
             {.expected_d4_canonical_hash = simulation->canonical_hash(),
              .world_candidate = &evidence.candidate,
              .world_admission = &evidence.admission,
              .projection = {.schema_id = d5_policy.projection.schema_id,
                             .hidden_axis_mask = d5_policy.projection.hidden_axis_mask,
                             .route_preview_capacity = d5_policy.projection.required_route_previews,
                             .disclosure_flags = d5_policy.projection.disclosure_flags}}) ==
             progression::D4ToD5CutoverStatus::CutOver,
         "D6 fixture publishes D5 on its original Simulation handle");
  expect(choose_d5_aftermath_for_route(*simulation, 1U),
         "D6 fixture seals the Wake and admits only its corresponding D5 route");
  const auto d5_route = simulation->d5_route_previews()[1U];
  expect(d5_route.ready &&
             simulation->submit_d5_intent(
                 {.kind = progression::D5IntentKind::SelectRoute,
                  .route_id = d5_route.route_id,
                  .authority_head = d5_route.authority_head}).status ==
                 progression::D5IntentStatus::Committed,
         "D6 fixture selects an admitted D5 route");
  auto d5_snapshot = simulation->campaign_snapshot().d5;
  expect(simulation->submit_d5_intent(
             {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
              .route_id = d5_snapshot.selected_route_id,
              .transition_id = d5_policy.routes[1U].steps[0U].transition_id,
              .authority_head = d5_snapshot.canonical_head}).status ==
             progression::D5IntentStatus::Committed,
         "D6 fixture traverses D5 ordinary topology");
  d5_snapshot = simulation->campaign_snapshot().d5;
  const auto seam = simulation->preview_d5_seam(d5_snapshot.selected_route_id);
  expect(seam.ready &&
             simulation->submit_d5_intent(
                 {.kind = progression::D5IntentKind::CommitSeam,
                  .route_id = d5_snapshot.selected_route_id,
                  .transition_id = seam.plan.seam_id,
                  .authority_head = d5_snapshot.canonical_head,
                  .target_tick = d5_snapshot.tick}).status ==
                 progression::D5IntentStatus::Committed,
         "D6 fixture commits the D5 seam");
  d5_snapshot = simulation->campaign_snapshot().d5;
  expect(simulation->submit_d5_intent(
             {.kind = progression::D5IntentKind::SettleTransit,
              .route_id = d5_snapshot.selected_route_id,
              .authority_head = d5_snapshot.canonical_head,
              .target_tick = seam.plan.arrival_tick}).status ==
             progression::D5IntentStatus::Committed &&
             simulation->campaign_snapshot().d5.objective_complete,
         "D6 fixture completes D5 through ordinary legal intents");

  progression::CampaignStateImage campaign{};
  expect(simulation->export_campaign_state(campaign),
         "completed D5 campaign exports only for migration construction");
  latticewake::persistence::ResumableSave d5_predecessor_save{};
  d5_predecessor_save.base_state = campaign.d4_anchor;
  d5_predecessor_save.phase = progression::CampaignPhase::D5;
  d5_predecessor_save.source_schema =
      latticewake::persistence::ResumableSaveSourceSchema::CampaignStateV11;
  d5_predecessor_save.campaign_state =
      std::make_shared<progression::CampaignStateImage>(campaign);
  latticewake::sim::D4ResumableClimateSetupImage d5_climate_setup{};
  expect(simulation->export_d4_resumable_climate_setup(d5_climate_setup),
         "completed climate-enabled D5 exports its immutable D4 startup evidence");
  d5_predecessor_save.climate_setup =
      resumable_climate_setup_from_image(d5_climate_setup);
  std::vector<std::byte> d5_predecessor_bytes{};
  expect(latticewake::persistence::encode_resumable_save(
             d5_predecessor_save, d5_predecessor_bytes) ==
             latticewake::persistence::ArtifactError::None,
         "D6 durable fixture carries its exact immutable D5 predecessor artifact");
  const auto migration = migrate_completed_d5(campaign.d5);
  const auto pre_d6_hash = simulation->canonical_hash();
  bool verifier_accepts = true;
  const progression::d6::v1::D5ToD6CutoverRequest cancelled{
      .migration = &migration,
      .verifier = accept_d6_attestation,
      .verifier_context = &verifier_accepts,
      .cancellation_requested = true};
  expect(raw_d6_cutover(*simulation, cancelled) ==
             progression::d6::v1::D5ToD6CutoverStatus::Cancelled &&
             simulation->campaign_phase() == progression::CampaignPhase::D5 &&
             simulation->canonical_hash() == pre_d6_hash,
         "cancelled D6 cutover leaves the completed D5 authority unchanged");

  verifier_accepts = false;
  const progression::d6::v1::D5ToD6CutoverRequest rejected{
      .migration = &migration,
      .verifier = accept_d6_attestation,
      .verifier_context = &verifier_accepts};
  expect(raw_d6_cutover(*simulation, rejected) ==
             progression::d6::v1::D5ToD6CutoverStatus::ActivationRejected &&
             simulation->campaign_phase() == progression::CampaignPhase::D5 &&
             simulation->canonical_hash() == pre_d6_hash,
         "rejected external D6 attestation leaves the completed D5 authority unchanged");

  auto oversized_retention_migration = migration;
  oversized_retention_migration.original_bytes.resize(
      latticewake::persistence::migrations::high_dimensions::
          kMaximumHighDimensionMigrationBytes +
      1U);
  expect(raw_d6_cutover(*simulation,
             {.migration = &oversized_retention_migration,
              .verifier = accept_d6_attestation,
              .verifier_context = &verifier_accepts}) ==
             progression::d6::v1::D5ToD6CutoverStatus::ProposalRejected &&
             simulation->campaign_phase() == progression::CampaignPhase::D5 &&
             simulation->canonical_hash() == pre_d6_hash,
         "oversized retained SAV-004 bytes fail before D6 publication or a resident copy");

  allocation_fault::fail_after = 0;
  const auto allocation_failed_cutover = raw_d6_cutover(*simulation,
      {.migration = &migration,
       .verifier = accept_d6_attestation,
       .verifier_context = &verifier_accepts});
  allocation_fault::fail_after = -1;
  expect(allocation_failed_cutover ==
                 progression::d6::v1::D5ToD6CutoverStatus::AllocationFailure &&
             simulation->campaign_phase() == progression::CampaignPhase::D5 &&
             simulation->canonical_hash() == pre_d6_hash,
         "D6 retention allocation failure leaves the live D5 authority unchanged");

  verifier_accepts = true;
  const progression::d6::v1::D5ToD6CutoverRequest request{
      .migration = &migration,
      .verifier = accept_d6_attestation,
      .verifier_context = &verifier_accepts};
  expect(raw_d6_cutover(*simulation, request) ==
             progression::d6::v1::D5ToD6CutoverStatus::CutOver,
         "completed D5 atomically publishes D6 on the same Simulation handle");
  const auto d6 = simulation->d6_campaign_snapshot();
  expect(simulation->campaign_phase() == progression::CampaignPhase::D6 &&
             d6.phase == progression::CampaignPhase::D6 &&
             d6.canonical_hash == simulation->canonical_hash() &&
             d6.predecessor_campaign_hash == pre_d6_hash &&
             d6.topology.active && d6.topology.dimension == 6U &&
             d6.topology.runtime_scope ==
                 high_session::HighDimensionRuntimeScope::TraversalConsequences &&
             !d6.topology.threat_resolution_operational &&
             simulation->snapshot().dimension == 6U,
         "D6 snapshot advertises the activated traversal-consequence authority");

  latticewake::sim::checkpoint::CanonicalBaseState stale_d4{};
  progression::CampaignStateImage stale_d5{};
  latticewake::sim::SimulationCheckpoint stale_checkpoint{};
  latticewake::sim::D5ReplayTranscript stale_d5_transcript{};
  expect(simulation->campaign_snapshot().phase == progression::CampaignPhase::D6 &&
             !simulation->d5_route_previews()[0U].ready &&
             !simulation->export_base_state(stale_d4) &&
             !simulation->export_campaign_state(stale_d5) &&
             !simulation->export_checkpoint(stale_checkpoint) &&
             !simulation->export_d5_replay_transcript(stale_d5_transcript),
         "D6 never exports a stale D4/D5 persistence or route authority");

  const auto d6_route = simulation->d6_route_previews()[0U];
  const auto d6_select = simulation->submit_d6_intent(
      {.kind = high_session::HighDimensionIntentKind::SelectRoute,
       .route_id = d6_route.route_id,
       .authority_head = d6_route.authority_head});
  progression::d6::v1::D6Transcript transcript{};
  expect(d6_route.ready &&
             d6_select.status == high_session::HighDimensionIntentStatus::Committed &&
             simulation->export_d6_transcript(transcript) &&
             transcript.entry_count == 1U &&
             transcript.entry_count <= progression::d6::v1::kMaximumD6TranscriptEntries &&
             transcript.entries[0U].canonical_hash == simulation->canonical_hash() &&
             transcript.final_canonical_hash == simulation->canonical_hash(),
         "D6 records a bounded fixed transcript behind its canonical hash");

  progression::d6::v1::D6CampaignPersistenceImage persisted_d6{};
  progression::CampaignStateImage persisted_d5{};
  expect(simulation->export_d6_campaign_state(persisted_d6) &&
             persisted_d6.version ==
                 progression::d6::v1::kD6CampaignPersistenceImageVersion &&
             persisted_d6.canonical_hash == simulation->canonical_hash() &&
             persisted_d6.transcript.entry_count == transcript.entry_count &&
             simulation->export_campaign_state(persisted_d5) == false,
         "D6 exports one pointer-free successor image while retaining no stale D5 export seam");

  latticewake::persistence::d6::v1::D6PersistencePackageV1 package{};
  std::vector<std::byte> package_bytes{};
  latticewake::persistence::d6::v1::D6PersistencePackageV1 decoded_package{};
  latticewake::persistence::d6::v1::D6PersistencePackageV1
      allocation_failed_export{};
  allocation_failed_export.predecessor_save = {std::byte{0x4dU}};
  allocation_fault::fail_after = 0;
  const auto climate_export_allocation =
      latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
          *simulation, allocation_failed_export);
  allocation_fault::fail_after = -1;
  expect(climate_export_allocation ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::AllocationFailure &&
             allocation_failed_export.predecessor_save ==
                 std::vector<std::byte>{std::byte{0x4dU}},
         "D6 climate package export allocation failure leaves caller output atomic");
  expect(latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
             *simulation, package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             package.predecessor_save == d5_predecessor_bytes &&
             package.state.canonical_hash == persisted_d6.canonical_hash &&
             package.migration.original_bytes == migration.original_bytes &&
             package.migration.successor_bytes == migration.successor_bytes &&
             package.migration.receipt == migration.receipt &&
             latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
                 package, package_bytes) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             package_bytes.size() <=
                 latticewake::persistence::d6::v1::kMaximumD6PersistenceWireBytes &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 package_bytes, decoded_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::Decoded &&
             decoded_package.state.canonical_hash == persisted_d6.canonical_hash &&
             decoded_package.migration.receipt == migration.receipt,
         "live D5-to-D6 cutover retains and exports its exact D5 root plus SAV-004 migration image");
  latticewake::persistence::ResumableSave climate_root{};
  expect(latticewake::persistence::decode_resumable_save(
             package.predecessor_save, climate_root) ==
                 latticewake::persistence::ArtifactError::None &&
             climate_root.climate_setup != nullptr &&
             climate_root.climate_setup->manifest_digest ==
                 d5_climate_setup.manifest_digest &&
             climate_root.climate_setup->input_digest ==
                 d5_climate_setup.input_digest &&
             climate_root.climate_setup->output_digest ==
                 d5_climate_setup.output_digest,
         "D6 package predecessor retains climate startup evidence byte-for-byte");
  auto missing_climate_root = climate_root;
  missing_climate_root.climate_setup.reset();
  std::vector<std::byte> rejected_climate_save = package.predecessor_save;
  auto mismatched_climate_root = climate_root;
  auto mismatched_climate = std::make_shared<
      latticewake::persistence::ResumableClimateSetup>(
      *climate_root.climate_setup);
  ++mismatched_climate->input_digest;
  mismatched_climate_root.climate_setup = std::move(mismatched_climate);
  expect(latticewake::persistence::encode_resumable_save(
             missing_climate_root, rejected_climate_save) !=
                 latticewake::persistence::ArtifactError::None &&
             rejected_climate_save == package.predecessor_save &&
             latticewake::persistence::encode_resumable_save(
                 mismatched_climate_root, rejected_climate_save) !=
                 latticewake::persistence::ArtifactError::None &&
             rejected_climate_save == package.predecessor_save,
         "missing or mismatched predecessor climate evidence cannot forge a D6 package root");
  auto climate_tampered_package = package;
  climate_tampered_package.predecessor_save.back() ^= std::byte{1U};
  auto climate_tampered_target = std::make_unique<Simulation>(campaign_config);
  const auto climate_tampered_hash = climate_tampered_target->canonical_hash();
  d6_trust::D6ProductTrustCutoverReceiptV1 climate_tampered_receipt{};
  expect(d6_trust::import_d6_product_trust_v1(
             *climate_tampered_target, climate_tampered_package, {},
             climate_tampered_receipt) !=
                 d6_trust::D6ProductTrustCutoverStatusV1::CutOver &&
             climate_tampered_target->canonical_hash() == climate_tampered_hash,
         "hostile climate-root bytes reject package cold import without target mutation");
  auto no_d6_export = std::make_unique<Simulation>(campaign_config);
  latticewake::persistence::d6::v1::D6PersistencePackageV1 refused_export{};
  refused_export.predecessor_save = {std::byte{0x4dU}};
  const auto refused_export_bytes = refused_export.predecessor_save;
  expect(latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
             *no_d6_export, refused_export) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::StateRejected &&
             refused_export.predecessor_save == refused_export_bytes &&
             refused_export.state.canonical_hash == 0U,
         "D6 package export is inactive-state fail-closed and leaves caller output atomic");
  const auto package_sentinel = decoded_package;
  auto truncated_package = package_bytes;
  truncated_package.pop_back();
  auto tampered_package = package_bytes;
  tampered_package.back() ^= std::byte{1};
  auto sha_header_tamper = package_bytes;
  sha_header_tamper[28U] ^= std::byte{1};
  auto fnv_header_tamper = package_bytes;
  fnv_header_tamper[20U] ^= std::byte{1};
  auto rehashed_fnv_tamper = package_bytes;
  rehashed_fnv_tamper.back() ^= std::byte{1};
  std::uint64_t recomputed_fnv = UINT64_C(14695981039346656037);
  for (std::size_t index = 60U; index < rehashed_fnv_tamper.size(); ++index) {
    recomputed_fnv ^= std::to_integer<std::uint8_t>(rehashed_fnv_tamper[index]);
    recomputed_fnv *= UINT64_C(1099511628211);
  }
  for (std::size_t byte = 0U; byte < 8U; ++byte)
    rehashed_fnv_tamper[20U + byte] =
        static_cast<std::byte>(recomputed_fnv >> (8U * byte));
  auto oversized_package = package_bytes;
  const auto oversized_payload =
      latticewake::persistence::d6::v1::kMaximumD6PersistenceWireBytes + 1U;
  for (std::size_t byte = 0U; byte < 8U; ++byte) {
    oversized_package[12U + byte] =
        static_cast<std::byte>(oversized_payload >> (8U * byte));
  }
  auto resigned_tail_tamper = package_bytes;
  // LWD6 v1 state is fixed-width before the two SAV-004 byte vectors.  The
  // last inactive transcript entry's canonical hash is at state offset 1108.
  // Re-sign both public transport digests so only semantic tail validation can
  // reject this otherwise coherent hostile payload.
  constexpr std::size_t kHeaderBytes = 60U;
  constexpr std::size_t kPredecessorLengthBytes = 4U;
  constexpr std::size_t kLastInactiveCanonicalHashStateOffset = 1108U;
  const std::size_t hostile_tail_offset =
      kHeaderBytes + kPredecessorLengthBytes + package.predecessor_save.size() +
      kLastInactiveCanonicalHashStateOffset;
  expect(hostile_tail_offset < resigned_tail_tamper.size(),
         "D6 hostile tail fixture resolves inside the encoded payload");
  resigned_tail_tamper[hostile_tail_offset] = std::byte{1};
  recomputed_fnv = UINT64_C(14695981039346656037);
  for (std::size_t index = kHeaderBytes; index < resigned_tail_tamper.size();
       ++index) {
    recomputed_fnv ^=
        std::to_integer<std::uint8_t>(resigned_tail_tamper[index]);
    recomputed_fnv *= UINT64_C(1099511628211);
  }
  for (std::size_t byte = 0U; byte < 8U; ++byte) {
    resigned_tail_tamper[20U + byte] =
        static_cast<std::byte>(recomputed_fnv >> (8U * byte));
  }
  const auto resigned_sha = latticewake::persistence::d6::v1::
      compute_d6_persistence_payload_sha256_v1(
          std::span<const std::byte>(resigned_tail_tamper).subspan(kHeaderBytes));
  std::copy(resigned_sha.begin(), resigned_sha.end(),
            resigned_tail_tamper.begin() + 28);
  auto noncanonical_tail_package = package;
  noncanonical_tail_package.state.transcript.entries.back().canonical_hash = 1U;
  auto rejected_encode_output = package_bytes;
  expect(latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
             truncated_package, decoded_package) !=
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::Decoded &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 tampered_package, decoded_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::ChecksumMismatch &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 sha_header_tamper, decoded_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::DigestMismatch &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 fnv_header_tamper, decoded_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::ChecksumMismatch &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 rehashed_fnv_tamper, decoded_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::DigestMismatch &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 oversized_package, decoded_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::InvalidPayload &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 resigned_tail_tamper, decoded_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::InvalidPayload &&
             latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
                 noncanonical_tail_package, rejected_encode_output) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::InvalidPayload &&
             rejected_encode_output == package_bytes &&
             decoded_package.state.canonical_hash == package_sentinel.state.canonical_hash,
         "D6 wire header offsets enforce independent FNV corruption and SHA-256 content identities atomically");

  auto cold = std::make_unique<Simulation>(campaign_config);
  auto missing_verifier = std::make_unique<Simulation>(campaign_config);
  const auto missing_hash = missing_verifier->canonical_hash();
  expect(raw_d6_import(*missing_verifier, campaign, persisted_d6,
             {.migration = &migration}) !=
             progression::d6::v1::D6CampaignImportStatus::Imported &&
             missing_verifier->canonical_hash() == missing_hash,
         "D6 cold import cannot treat its persisted attestation digest as a verifier");
  auto package_cold = std::make_unique<Simulation>(campaign_config);
  d6_trust::D6ProductTrustCutoverReceiptV1 package_receipt{};
  expect(d6_trust::import_d6_product_trust_v1(
             *package_cold, decoded_package, {}, package_receipt) !=
                 d6_trust::D6ProductTrustCutoverStatusV1::CutOver &&
             package_cold->canonical_hash() == missing_hash,
         "legacy verifier-authenticated D6 package cannot satisfy product cold trust");
  auto cancelled_package_cold = std::make_unique<Simulation>(campaign_config);
  const auto cancelled_package_hash = cancelled_package_cold->canonical_hash();
  d6_trust::D6ProductTrustCutoverReceiptV1 cancelled_package_receipt{};
  expect(d6_trust::import_d6_product_trust_v1(
             *cancelled_package_cold, decoded_package,
             {.cancellation_requested = true}, cancelled_package_receipt) ==
                 d6_trust::D6ProductTrustCutoverStatusV1::Cancelled &&
             cancelled_package_cold->canonical_hash() == cancelled_package_hash,
         "D6 package cold-import cancellation is admitted before any target mutation");
  auto no_climate_config = config();
  no_climate_config.content_setup = campaign_content_setup(content);
  auto no_climate_target = std::make_unique<Simulation>(no_climate_config);
  const auto no_climate_hash = no_climate_target->canonical_hash();
  const auto different_climate = d6_durability_climate_manifest(2U);
  const std::array different_climate_events = {
      d6_durability_climate_event(different_climate)};
  auto different_climate_config = config();
  different_climate_config.content_setup = campaign_content_setup(content);
  different_climate_config.climate_setup = {
      .manifest = &different_climate,
      .proposal = {.manifest_digest = different_climate.canonical_digest,
                   .input_digest = 6U,
                   .output_digest = 7U,
                   .universe_tick = 1U,
                   .deterministic_seed = 8U,
                   .scalar_cpu_fallback_complete = true,
                   .emitted_events = different_climate_events}};
  auto different_climate_target =
      std::make_unique<Simulation>(different_climate_config);
  const auto different_climate_hash = different_climate_target->canonical_hash();
  d6_trust::D6ProductTrustCutoverReceiptV1 no_climate_receipt{};
  d6_trust::D6ProductTrustCutoverReceiptV1 different_climate_receipt{};
  expect(d6_trust::import_d6_product_trust_v1(
             *no_climate_target, decoded_package, {}, no_climate_receipt) !=
                 d6_trust::D6ProductTrustCutoverStatusV1::CutOver &&
             no_climate_target->canonical_hash() == no_climate_hash &&
             d6_trust::import_d6_product_trust_v1(
                 *different_climate_target, decoded_package, {},
                 different_climate_receipt) !=
                 d6_trust::D6ProductTrustCutoverStatusV1::CutOver &&
             different_climate_target->canonical_hash() == different_climate_hash,
         "D6 climate package rejects absent or different valid target startup evidence atomically");
  const auto direct_climate_setup =
      std::make_shared<latticewake::sim::D4ResumableClimateSetupImage>(
          d5_climate_setup);
  auto hostile_direct_target = std::make_unique<Simulation>(campaign_config);
  const auto hostile_direct_hash = hostile_direct_target->canonical_hash();
  auto hostile_manifest_setup =
      std::make_shared<latticewake::sim::D4ResumableClimateSetupImage>(
          d5_climate_setup);
  ++hostile_manifest_setup->manifest.generation;
  const auto hostile_manifest = climate::make_climate_manifest(
      hostile_manifest_setup->manifest);
  expect(hostile_manifest.status == climate::ManifestStatus::Valid &&
             hostile_manifest.manifest.has_value(),
         "hostile direct climate manifest remains structurally valid");
  hostile_manifest_setup->manifest_digest =
      hostile_manifest.manifest->canonical_digest;
  hostile_manifest_setup->emitted_events[0U].manifest_generation =
      hostile_manifest_setup->manifest.generation;
  hostile_manifest_setup->emitted_events[0U].manifest_digest =
      hostile_manifest_setup->manifest_digest;
  auto hostile_proposal_setup =
      std::make_shared<latticewake::sim::D4ResumableClimateSetupImage>(
          d5_climate_setup);
  ++hostile_proposal_setup->input_digest;
  auto hostile_event_setup =
      std::make_shared<latticewake::sim::D4ResumableClimateSetupImage>(
          d5_climate_setup);
  hostile_event_setup->emitted_events[0U].forecast.confidence_basis_points =
      8999U;
  expect(raw_d6_import(*hostile_direct_target, campaign, persisted_d6,
             {.migration = &migration,
              .verifier = accept_d6_attestation,
              .verifier_context = &verifier_accepts,
              .predecessor_climate_setup = hostile_manifest_setup}) !=
                 progression::d6::v1::D6CampaignImportStatus::Imported &&
             hostile_direct_target->canonical_hash() == hostile_direct_hash &&
             raw_d6_import(*hostile_direct_target, campaign, persisted_d6,
                 {.migration = &migration,
                  .verifier = accept_d6_attestation,
                  .verifier_context = &verifier_accepts,
                  .predecessor_climate_setup = hostile_proposal_setup}) !=
                 progression::d6::v1::D6CampaignImportStatus::Imported &&
             hostile_direct_target->canonical_hash() == hostile_direct_hash &&
             raw_d6_import(*hostile_direct_target, campaign, persisted_d6,
                 {.migration = &migration,
                  .verifier = accept_d6_attestation,
                  .verifier_context = &verifier_accepts,
                  .predecessor_climate_setup = hostile_event_setup}) !=
                 progression::d6::v1::D6CampaignImportStatus::Imported &&
             hostile_direct_target->canonical_hash() == hostile_direct_hash,
         "direct climate manifest/proposal/event mutations remain atomic and fail closed");
  const auto cold_import = raw_d6_import(*cold, campaign, persisted_d6,
      {.migration = &migration,
       .verifier = accept_d6_attestation,
       .verifier_context = &verifier_accepts,
       .predecessor_climate_setup = direct_climate_setup});
  expect(cold_import == progression::d6::v1::D6CampaignImportStatus::Imported &&
             cold->campaign_phase() == progression::CampaignPhase::D6 &&
             cold->canonical_hash() == simulation->canonical_hash() &&
             cold->d6_campaign_snapshot().topology.canonical_head ==
                 simulation->d6_campaign_snapshot().topology.canonical_head,
         "D6 cold import reconstructs the exact D5 predecessor and replays every D6 checkpoint");

  expect(d6_trust::import_d6_product_trust_v1(
             *package_cold, decoded_package, {}, package_receipt) !=
                 d6_trust::D6ProductTrustCutoverStatusV1::CutOver &&
             package_cold->campaign_phase() == progression::CampaignPhase::D4,
         "legacy verifier-authenticated package stays rejected by production cold trust");

  latticewake::persistence::d6::v1::D6PersistencePackageV1 reexported_package{};
  std::vector<std::byte> reexported_package_bytes{};
  expect(latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
             *package_cold, reexported_package) ==
                 latticewake::persistence::d6::v1::D6PersistenceStatusV1::StateRejected &&
             reexported_package.predecessor_save.empty() &&
             reexported_package_bytes.empty(),
         "a rejected product package cannot manufacture a D6 continuation export");

  const auto cold_hash = cold->canonical_hash();
  auto tampered_d6 = persisted_d6;
  ++tampered_d6.transcript.entries[0U].canonical_hash;
  expect(raw_d6_import(*cold, campaign, tampered_d6,
             {.migration = &migration,
              .verifier = accept_d6_attestation,
              .verifier_context = &verifier_accepts}) !=
             progression::d6::v1::D6CampaignImportStatus::Imported &&
             cold->canonical_hash() == cold_hash &&
             raw_d6_import(*cold, campaign, persisted_d6,
                 {.migration = &migration,
                  .verifier = accept_d6_attestation,
                  .verifier_context = &verifier_accepts,
                  .cancellation_requested = true}) ==
                 progression::d6::v1::D6CampaignImportStatus::Cancelled &&
             cold->canonical_hash() == cold_hash,
         "D6 cold import is digest/checkpoint fail-closed and cancellation atomic");

  auto forged_receipt = migration;
  ++forged_receipt.receipt.destination_digest;
  auto forged_target = std::make_unique<Simulation>(campaign_config);
  const auto forged_hash = forged_target->canonical_hash();
  expect(raw_d6_import(*forged_target, campaign, persisted_d6,
             {.migration = &forged_receipt,
              .verifier = accept_d6_attestation,
              .verifier_context = &verifier_accepts}) !=
             progression::d6::v1::D6CampaignImportStatus::Imported &&
             forged_target->canonical_hash() == forged_hash,
         "D6 cold import rejects a forged migration receipt before activation");

  const auto d6_hash = simulation->canonical_hash();
  const auto rejected_d5 = simulation->submit_d5_intent(
      {.kind = progression::D5IntentKind::SelectRoute,
       .route_id = d5_route.route_id,
       .authority_head = d5_route.authority_head});
  const auto rejected_d4 = simulation->advance_one_tick({});
  expect(rejected_d5.status == progression::D5IntentStatus::NotInD5 &&
             !rejected_d4.committed && simulation->canonical_hash() == d6_hash,
         "D6 activation rejects every predecessor D4/D5 mutation path");
}

}  // namespace

int main() {
  test_repeatable_hashes_and_exact_tick();
  test_total_order_and_phases();
  test_pipeline_version_is_bound_to_identity();
  test_rejections_are_atomic();
  test_streams_and_noncanonical_activity();
  test_arithmetic_limits_fail_closed();
  test_d5_cutover_failure_paths_are_atomic();
  test_d5_replay_transcript_is_complete_and_rejection_atomic();
  test_same_handle_d5_to_d6_cutover_is_atomic_and_topology_only();
  if (failures == 0) {
    std::cout << "native deterministic simulation focused tests passed\n";
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
