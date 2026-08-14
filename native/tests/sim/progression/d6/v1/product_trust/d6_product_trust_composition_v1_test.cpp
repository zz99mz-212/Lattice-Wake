#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <string_view>
#include <vector>

#include "content/catalog/d4_fixture.hpp"
#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1.hpp"
#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1_internal.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/climate/climate_manifest.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

namespace catalog = latticewake::content::catalog;
namespace d6 = latticewake::sim::progression::d6::v1;
namespace trust = latticewake::sim::progression::d6::v1::product_trust;
namespace progression = latticewake::sim::progression;
namespace sim = latticewake::sim;
namespace universe_progression = latticewake::universe::progression;
namespace worldgen = latticewake::universe::worldgen;
namespace climate = latticewake::universe::climate;
namespace migration = latticewake::persistence::migrations::high_dimensions;
namespace production = latticewake::universe::progression::production::v1;

void expect(bool condition, std::string_view message);

constexpr std::uint64_t climate_unit(const climate::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

climate::ClimateManifest product_climate_manifest(
    const std::uint64_t generation = 1U) {
  climate::ClimateManifestSpec spec{
      .schema_version = climate::kClimateManifestSchemaVersionV2,
      .manifest_id = 1U, .generation = generation, .universe_id = 101U,
      .world_id = 202U, .world_head = 1U, .universe_law_head = 1U,
      .celestial_solution_head = 1U, .topology_head = 1U,
      .material_head = 1U, .field_head = 1U, .weather_grammar_id = 1U,
      .forecast_model_id = 1U, .cpu_fallback_id = 1U,
      .calendar = {.calendar_id = 1U, .mode = climate::SeasonalMode::Cyclic,
                   .epoch_universe_tick = 0U, .cycle_duration = {100U, 1U},
                   .season_count = 1U},
      .forcing_count = 1U, .zone_count = 1U, .event_type_count = 1U,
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
                        .source_entity_id = 3U, .driver_head = 1U,
                        .law_head = 1U, .response_field_id = 4U, .unit_id = 5U,
                        .minimum_value = -10, .maximum_value = 10U,
                        .seasonal_driver = true};
  spec.zones[0U] = {.zone_id = 20U, .topology_region_id = 30U,
                    .topology_head = 1U, .active_axis_mask = UINT16_C(0x000f),
                    .environmental_media_mask = static_cast<std::uint32_t>(
                        climate::EnvironmentalMedium::Atmosphere),
                    .hazard_budget_units = 10U};
  auto& type = spec.event_types[0U];
  type = {.event_type_id = 3U, .family = climate::WeatherFamily::Precipitation,
          .severity = climate::HazardSeverity::Harmful, .cause_forcing_id = 2U,
          .minimum_warning_lead_ticks = 2U, .shelter_rule_id = 4U,
          .counterplay_rule_id = 5U, .recovery_route_rule_id = 6U,
          .effect_count = 1U, .cue_count = 3U, .zone_id = 20U,
          .required_route_rule_id = 7U,
          .required_route_target_kind = climate::TopologyTargetKind::Edge,
          .required_route_target_id = 10U,
          .shelter_target_kind = climate::TopologyTargetKind::Node,
          .shelter_target_id = 1U,
          .recovery_route_target_kind = climate::TopologyTargetKind::Edge,
          .recovery_route_target_id = 11U};
  type.effects[0U] = {.kind = climate::WeatherEffectKind::TopologyRouteCost,
                      .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                      .minimum_value = 1, .maximum_value = 1,
                      .disclosed_to_player = true,
                      .target_scope = climate::EffectTargetScope::TopologyEdge,
                      .combination_law = climate::EffectCombinationLaw::AddChecked,
                      .target_id = 10U, .aggregate_minimum_value = 0,
                      .aggregate_maximum_value = 10};
  type.cues[0U] = {.kind = climate::AccessibilityCueKind::Pattern, .cue_id = 1U};
  type.cues[1U] = {.kind = climate::AccessibilityCueKind::Text, .cue_id = 2U};
  type.cues[2U] = {.kind = climate::AccessibilityCueKind::Audio, .cue_id = 3U};
  spec.topology_bindings[0U] = {.target_kind = climate::TopologyTargetKind::Node,
      .target_id = 1U, .target_head = 1U, .zone_id = 20U, .safety_rule_id = 4U,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::Shelter),
      .preserved_during_weather = true};
  spec.topology_bindings[1U] = {.target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 10U, .target_head = 1U, .zone_id = 20U, .safety_rule_id = 7U,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::RequiredRoute),
      .preserved_during_weather = true};
  spec.topology_bindings[2U] = {.target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 11U, .target_head = 1U, .zone_id = 20U, .safety_rule_id = 6U,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::RecoveryRoute),
      .preserved_during_weather = true};
  const auto built = climate::make_climate_manifest(spec);
  expect(built.status == climate::ManifestStatus::Valid && built.manifest.has_value(),
         "product climate fixture admits");
  return *built.manifest;
}

climate::WeatherEvent product_climate_event(const climate::ClimateManifest& manifest) {
  return {.event_id = 1U, .manifest_id = manifest.manifest_id,
          .manifest_generation = manifest.generation,
          .manifest_digest = manifest.canonical_digest,
          .universe_id = manifest.universe_id, .world_id = manifest.world_id,
          .world_head = manifest.world_head, .law_head = manifest.universe_law_head,
          .topology_head = manifest.topology_head, .event_type_id = 3U,
          .cause_forcing_id = 2U, .season_id = 1U, .zone_id = 20U,
          .start_universe_tick = 3U, .end_universe_tick = 5U,
          .update_cadence_ticks = 1U,
          .forecast = {.model_id = manifest.forecast_model_id,
                       .issued_universe_tick = 1U, .earliest_start_tick = 3U,
                       .latest_start_tick = 3U, .confidence_basis_points = 9000U},
          .effect_count = 1U,
          .effects = {{{.kind = climate::WeatherEffectKind::TopologyRouteCost,
                        .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                        .value = 1}}},
          .manifest_schema_version = manifest.schema_version};
}

template <typename T>
concept HasCallerVerifier = requires(T value) { value.verifier; };
template <typename T>
concept HasCallerCallback = requires(T value) { value.callback; };
template <typename T>
concept HasCallerTick = requires(T value) { value.current_tick; };
template <typename T>
concept HasCallerToken = requires(T value) { value.token; };
template <typename T>
concept HasTrustBoolean = requires(T value) { value.trusted; };

static_assert(!HasCallerVerifier<trust::D6ProductTrustCutoverRequestV1>);
static_assert(!HasCallerCallback<trust::D6ProductTrustCutoverRequestV1>);
static_assert(!HasCallerTick<trust::D6ProductTrustCutoverRequestV1>);
static_assert(!HasCallerToken<trust::D6ProductTrustCutoverRequestV1>);
static_assert(!HasTrustBoolean<trust::D6ProductTrustCutoverRequestV1>);

int failures = 0;

void expect(const bool condition, const std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

sim::D4ContentSetup content_setup(const catalog::Catalog& value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(value, bytes) == catalog::AdmissionStatus::Valid,
         "catalog canonicalizes");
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

struct World final {
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
};

std::unique_ptr<World> make_world(const catalog::Catalog& value) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto product = universe_progression::d5_live_product_contract();
  auto result = std::make_unique<World>();
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema,
      .world_seed = product.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(
                     worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(
                     worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(
                     worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(worldgen::generate_world_candidate(request, value, proof, result->candidate) ==
             worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(result->candidate, value, proof,
                                              result->admission) ==
                 worldgen::WorldgenStatus::Valid,
         "D5 world evidence admits");
  return result;
}

// Keep the large policy fixture out of the end-to-end test's frame.  The
// projection is the only portion this test needs to cross the D4->D5 bridge.
auto make_d5_projection() {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  return policy.projection;
}

bool admit_d4_content(catalog::Catalog& output) {
  return catalog::admit(catalog::make_d4_fixture(), output) ==
         catalog::AdmissionStatus::Valid;
}

// Builds a transport-coherent but gameplay-incoherent SAV-004 pair through
// the authoritative migration encoder/validator.  Product trust must reject
// it by independently deriving the only permissible D5->D6 document, rather
// than relying on stale package checksums or receipt equality alone.
bool forge_coherent_sav004_package(
    const latticewake::persistence::d6::v1::D6PersistencePackageV1& source,
    latticewake::persistence::d6::v1::D6PersistencePackageV1& output) {
  migration::SessionDocument source_document{};
  if (migration::decode_document(source.migration.original_bytes,
                                 source_document) != migration::MigrationError::None ||
      source_document.records.empty() ||
      source_document.records.front().resource_quantity ==
          std::numeric_limits<std::uint64_t>::max()) {
    return false;
  }
  ++source_document.records.front().resource_quantity;
  std::vector<std::byte> altered_source{};
  if (migration::encode_document(source_document, altered_source) !=
      migration::MigrationError::None) {
    return false;
  }
  production::D6ProductionPolicyV1 policy{};
  if (production::build_d6_production_policy_v1({}, policy) !=
          production::D6ProductionStatusV1::Valid ||
      production::admit_d6_production_policy_v1(policy) !=
          production::D6ProductionStatusV1::Valid) {
    return false;
  }
  migration::MigrationResult altered{};
  const migration::MigrationRequest request{
      .expected_source = source_document.contract,
      .policy = &policy.policy,
      .admission = &policy.admission};
  if (migration::migrate_one_dimension(altered_source, request, altered) !=
          migration::MigrationError::None ||
      altered.receipt.source_digest != migration::document_digest(altered.original_bytes) ||
      altered.receipt.destination_digest !=
          migration::document_digest(altered.successor_bytes)) {
    return false;
  }
  auto candidate = source;
  candidate.migration = std::move(altered);
  candidate.state.migration = candidate.migration.receipt;
  output = std::move(candidate);
  return true;
}

sim::Command command(const std::uint64_t tick, const std::uint64_t sequence,
                     const sim::ActionKind kind, const std::uint32_t actor = 0U) {
  return {.session_id = 9001U,
          .target_tick = tick,
          .issuer_id = actor,
          .issuer_sequence = sequence,
          .kind = kind,
          .actor_id = actor,
          .ruleset_generation = 1U,
          .content_compatibility_generation = 1U,
          .tick_pipeline_version = sim::kTickPipelineVersion};
}

void complete_d4(sim::Simulation& simulation) {
  auto state = std::make_unique<sim::checkpoint::CanonicalBaseState>();
  sim::D4ResumableClimateSetupImage climate_setup{};
  const bool climate_enabled = simulation.export_d4_resumable_climate_setup(climate_setup);
  if (!climate_enabled)
    expect(simulation.export_base_state(*state), "initial climate-free D4 state exports");
  const auto make_command = [&](const std::uint64_t tick,
                                const std::uint64_t sequence,
                                const sim::ActionKind kind,
                                const std::uint32_t actor = 0U) {
    auto value = command(tick, sequence, kind, actor);
    value.session_id = simulation.session_id();
    return value;
  };
  auto value = make_command(1U, 1U, sim::ActionKind::MovePositiveAxis0);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed,
         "D4 reaches transition seam");
  value = make_command(2U, 2U, sim::ActionKind::MovePositiveAxis0);
  expect(sim::integration::write_transition_payload(simulation.preview_d4_transition(),
                                                     value) &&
             simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 settles forward seam");
  value = make_command(4U, 3U, sim::ActionKind::MovePositiveAxis0);
  expect(sim::integration::write_transition_payload(simulation.preview_d4_transition(),
                                                     value) &&
             simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 settles inverse seam");
  value = make_command(6U, 4U, sim::ActionKind::MoveNegativeAxis0);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.export_base_state(*state),
         "D4 returns to ingress");
  const auto objective = [&](const std::uint64_t tick, const std::uint32_t actor,
                             const std::uint64_t sequence,
                             const sim::ActionKind action) {
    auto result = make_command(tick, sequence, action, actor);
    sim::encode_action_payload(
        result, sim::ObjectivePayload{.objective_id = state->d4.encounter.objective_id,
                                      .objective_head = state->d4.encounter.objective_head});
    return result;
  };
  value = objective(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.export_base_state(*state),
         "D4 telegraph commits");
  value = objective(8U, 0U, 5U, sim::ActionKind::GuardObjective);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.export_base_state(*state),
         "D4 guard commits");
  value = objective(9U, 1U, 2U, sim::ActionKind::CommitBossStrike);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed,
         "D4 completion commits");
}

bool complete_d5(sim::Simulation& simulation) {
  auto consequence = simulation.campaign_snapshot();
  if (simulation.confront_d5_deception(
          consequence.campaign_hash, consequence.d5_evidence_chain_head) !=
      progression::D5DeceptionStatus::Confronted)
    return false;
  consequence = simulation.campaign_snapshot();
  if (simulation.choose_d5_aftermath(
          progression::D5AftermathChoice::SealWake,
          consequence.campaign_hash, consequence.d5_consequence_head) !=
      progression::D5ConsequenceStatus::Selected)
    return false;
  const auto route = simulation.d5_route_previews()[1U];
  if (!route.ready || simulation.submit_d5_intent(
                         {.kind = progression::D5IntentKind::SelectRoute,
                          .route_id = route.route_id,
                          .authority_head = route.authority_head}).status !=
                         progression::D5IntentStatus::Committed)
    return false;
  const auto policy = universe_progression::make_d5_live_product_fixture();
  auto snapshot = simulation.campaign_snapshot().d5;
  if (simulation.submit_d5_intent(
          {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
           .route_id = route.route_id,
           .transition_id = policy.routes[1U].steps[0U].transition_id,
           .authority_head = snapshot.canonical_head}).status !=
      progression::D5IntentStatus::Committed)
    return false;
  const auto seam = simulation.preview_d5_seam(route.route_id);
  snapshot = simulation.campaign_snapshot().d5;
  if (!seam.ready || simulation.submit_d5_intent(
                         {.kind = progression::D5IntentKind::CommitSeam,
                          .route_id = route.route_id,
                          .transition_id = seam.plan.seam_id,
                          .authority_head = snapshot.canonical_head,
                          .target_tick = snapshot.tick}).status !=
                         progression::D5IntentStatus::Committed)
    return false;
  snapshot = simulation.campaign_snapshot().d5;
  return simulation.submit_d5_intent(
             {.kind = progression::D5IntentKind::SettleTransit,
              .route_id = route.route_id,
              .authority_head = snapshot.canonical_head,
              .target_tick = seam.plan.arrival_tick}).status ==
         progression::D5IntentStatus::Committed;
}

trust::D6ProductTrustCutoverReceiptV1 sentinel() {
  trust::D6ProductTrustCutoverReceiptV1 result{};
  result.session_id = UINT64_C(0x1122334455667788);
  result.proposal_digest = UINT64_C(0x8877665544332211);
  result.one_shot_token_consumed = true;
  return result;
}

bool same_sentinel(const trust::D6ProductTrustCutoverReceiptV1& value) {
  return value.session_id == UINT64_C(0x1122334455667788) &&
         value.proposal_digest == UINT64_C(0x8877665544332211) &&
         value.one_shot_token_consumed;
}

void test_fail_closed_and_atomic() {
  auto output = sentinel();
  auto simulation = std::make_unique<sim::Simulation>(
      sim::SimulationConfig{.session_id = 9001U,
                            .master_seed = 9002U,
                            .ruleset_generation = 1U,
                            .content_compatibility_generation = 1U});
  expect(trust::cut_over_to_d6_product_trust_v1(*simulation, {}, output) ==
             trust::D6ProductTrustCutoverStatusV1::D5NotActive &&
             same_sentinel(output),
         "D4 cannot self-promote to D6 and preserves output");
  expect(trust::cut_over_to_d6_product_trust_v1(
             *simulation, {.cancellation_requested = true}, output) ==
             trust::D6ProductTrustCutoverStatusV1::Cancelled &&
             same_sentinel(output),
         "cancellation precedes all authority work atomically");
}

void test_source_pin_predicates() {
  auto campaign = std::make_unique<progression::CampaignStateImage>();
  const auto product = universe_progression::d5_live_product_contract();
  campaign->d4_anchor.configuration.content_setup.catalog_digest = product.content_head;
  campaign->d4_anchor.environment.content_setup =
      campaign->d4_anchor.configuration.content_setup;
  campaign->worldgen_link.content_head = product.content_head;
  trust::detail::Sav004SourcePinsV1 pins{};
  expect(trust::detail::derive_sav004_source_pins_v1(*campaign, pins) &&
             pins.lore_pin == product.content_head && pins.climate_pin == 0U,
         "no-climate canonical anchor derives exact zero climate SAV-004 pin");

  campaign->d4_anchor.d4.climate.enabled = true;
  campaign->d4_anchor.environment.climate_gameplay_contract_version = 1U;
  campaign->d4_anchor.environment.climate_manifest_schema_version = 2U;
  campaign->d4_anchor.environment.climate_manifest_digest = UINT64_C(0xc1a0e00000000001);
  campaign->d4_anchor.environment.universe_id = 101U;
  campaign->d4_anchor.environment.world_id = 202U;
  campaign->d4_anchor.environment.seam_topology_head = 303U;
  campaign->d4_anchor.d4.climate = {.enabled = true,
                                    .state_id = 1U,
                                    .generation = 2U,
                                    .output_digest = 3U,
                                    .seed = 4U,
                                    .context = {.universe_id = 101U,
                                                .world_id = 202U,
                                                .topology_head = 303U}};
  expect(trust::detail::derive_sav004_source_pins_v1(*campaign, pins) &&
             pins.climate_pin ==
                 campaign->d4_anchor.environment.climate_manifest_digest,
         "climate-enabled anchor copies its exact canonical manifest digest");
  const auto exact_digest = pins.climate_pin;
  ++campaign->d4_anchor.environment.climate_manifest_digest;
  expect(trust::detail::derive_sav004_source_pins_v1(*campaign, pins) &&
             pins.climate_pin != exact_digest,
         "changed canonical manifest digest cannot silently retain an old pin");
  campaign->d4_anchor.environment.climate_manifest_digest = 0U;
  expect(!trust::detail::derive_sav004_source_pins_v1(*campaign, pins),
         "enabled climate rejects a zero manifest pin");
  campaign->d4_anchor.environment.climate_manifest_digest = exact_digest;
  campaign->d4_anchor.d4.climate.context.topology_head = 0U;
  expect(!trust::detail::derive_sav004_source_pins_v1(*campaign, pins),
         "missing climate topology context rejects provenance rather than deriving a pin");
}

void test_live_and_cold_completed_campaigns() {
  auto content = std::make_unique<catalog::Catalog>();
  expect(admit_d4_content(*content),
         "D4 content admits");
  const auto world = make_world(*content);
  auto configuration = std::make_unique<sim::SimulationConfig>(sim::SimulationConfig{
      .session_id = 9001U,
      .master_seed = 9002U,
      .ruleset_generation = 1U,
      .content_compatibility_generation = 1U,
      .content_setup = content_setup(*content)});
  auto simulation = std::make_unique<sim::Simulation>(*configuration);
  complete_d4(*simulation);
  const auto projection = make_d5_projection();
  expect(simulation->cut_over_to_d5(
             {.expected_d4_canonical_hash = simulation->canonical_hash(),
              .world_candidate = &world->candidate,
              .world_admission = &world->admission,
              .projection = {.schema_id = projection.schema_id,
                             .hidden_axis_mask = projection.hidden_axis_mask,
                             .route_preview_capacity =
                                 projection.required_route_previews,
                             .disclosure_flags = projection.disclosure_flags}}) ==
             progression::D4ToD5CutoverStatus::CutOver,
         "completed D4 enters same-handle D5");

  auto incomplete = sentinel();
  expect(trust::cut_over_to_d6_product_trust_v1(*simulation, {}, incomplete) ==
             trust::D6ProductTrustCutoverStatusV1::D5ObjectiveIncomplete &&
             same_sentinel(incomplete) &&
             simulation->campaign_phase() == progression::CampaignPhase::D5,
         "incomplete D5 fails closed without D6 publication");

  expect(complete_d5(*simulation), "D5 completion route commits through Simulation");
  auto cold_image = std::make_unique<progression::CampaignStateImage>();
  expect(simulation->export_campaign_state(*cold_image) &&
             cold_image->d5.objective_complete,
         "completed D5 campaign exports for cold parity");
  expect(simulation->tick() == cold_image->d5.tick,
         "phase-aware Simulation tick exposes the live D5 completion tick");

  auto tampered_ledger =
      std::make_unique<progression::CampaignStateImage>(*cold_image);
  ++tampered_ledger->completion_provenance.provenance_digest;
  auto hostile_ledger = std::make_unique<sim::Simulation>(*configuration);
  expect(hostile_ledger->import_campaign_state(*tampered_ledger) !=
             progression::CampaignStateImportStatus::Imported &&
             hostile_ledger->campaign_phase() == progression::CampaignPhase::D4,
         "tampered native-issued completion ledger cannot cold-admit D5");
  auto legacy_completed =
      std::make_unique<progression::CampaignStateImage>(*cold_image);
  legacy_completed->version = progression::kCampaignStateImageVersionV1;
  auto hostile_legacy = std::make_unique<sim::Simulation>(*configuration);
  expect(hostile_legacy->import_campaign_state(*legacy_completed) !=
             progression::CampaignStateImportStatus::Imported &&
             hostile_legacy->campaign_phase() == progression::CampaignPhase::D4,
         "legacy completed D5 image cannot bypass native-issued provenance");

  // Hostile cold input cannot substitute content or climate provenance before
  // the private composition has an opportunity to derive SAV-004 pins.  The
  // source campaign importer must retain its existing fail-closed ownership.
  auto altered_content =
      std::make_unique<progression::CampaignStateImage>(*cold_image);
  ++altered_content->d4_anchor.configuration.content_setup.catalog_digest;
  auto hostile_content = std::make_unique<sim::Simulation>(*configuration);
  expect(hostile_content->import_campaign_state(*altered_content) !=
             progression::CampaignStateImportStatus::Imported &&
             hostile_content->campaign_phase() == progression::CampaignPhase::D4,
         "altered canonical content pin cannot enter D5 provenance");
  auto altered_climate =
      std::make_unique<progression::CampaignStateImage>(*cold_image);
  altered_climate->d4_anchor.environment.climate_manifest_digest = 1U;
  auto hostile_climate = std::make_unique<sim::Simulation>(*configuration);
  expect(hostile_climate->import_campaign_state(*altered_climate) !=
             progression::CampaignStateImportStatus::Imported &&
             hostile_climate->campaign_phase() == progression::CampaignPhase::D4,
         "altered no-climate provenance cannot enter D5 campaign state");

  auto cancelled = std::make_unique<sim::Simulation>(*configuration);
  expect(cancelled->import_campaign_state(*cold_image) ==
             progression::CampaignStateImportStatus::Imported,
         "cold image imports for cancellation atomicity");
  auto cancelled_output = sentinel();
  expect(trust::cut_over_to_d6_product_trust_v1(
             *cancelled, {.cancel_after_work_units = 1U}, cancelled_output) ==
             trust::D6ProductTrustCutoverStatusV1::Cancelled &&
             same_sentinel(cancelled_output) &&
             cancelled->campaign_phase() == progression::CampaignPhase::D5,
         "generation cancellation does not publish D6 or alter output");

  auto live = sentinel();
  expect(trust::cut_over_to_d6_product_trust_v1(*simulation, {}, live) ==
             trust::D6ProductTrustCutoverStatusV1::CutOver &&
             !same_sentinel(live) && live.one_shot_token_consumed &&
             live.predecessor_campaign_hash == cold_image->campaign_hash &&
             live.predecessor_d5_image_digest == cold_image->d5.image_digest &&
             live.authority_head == cold_image->campaign_hash &&
             simulation->campaign_phase() == progression::CampaignPhase::D6,
         "same-handle D5 completion promotes only through issued/replayed provenance");
  auto duplicate = sentinel();
  expect(trust::cut_over_to_d6_product_trust_v1(*simulation, {}, duplicate) ==
             trust::D6ProductTrustCutoverStatusV1::AlreadyInD6 &&
             same_sentinel(duplicate),
         "a consumed one-shot token cannot be replayed through a second promotion");

  latticewake::persistence::d6::v1::D6PersistencePackageV1 package{};
  expect(latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
             *simulation, package) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded,
         "product live D6 exports its immutable predecessor package");
  std::vector<std::byte> package_bytes{};
  latticewake::persistence::d6::v1::D6PersistencePackageV1 decoded_package{};
  expect(latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
             package, package_bytes) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 package_bytes, decoded_package) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Decoded,
         "no-climate package crosses the bounded durable wire codec");
  auto package_cold = std::make_unique<sim::Simulation>(*configuration);
  const auto package_cold_hash = package_cold->canonical_hash();
  auto package_receipt = sentinel();
  expect(trust::import_d6_product_trust_v1(*package_cold, decoded_package, {},
                                           package_receipt) ==
             trust::D6ProductTrustCutoverStatusV1::CutOver &&
             package_receipt.one_shot_token_consumed &&
             package_cold->campaign_phase() == progression::CampaignPhase::D6 &&
             package_cold->canonical_hash() == simulation->canonical_hash(),
         "no-verifier cold package rebuilds D5, rederives SAV-004, and replays D6 exactly");
  latticewake::persistence::d6::v1::D6PersistencePackageV1 reexported_package{};
  std::vector<std::byte> reexported_bytes{};
  expect(latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
             *package_cold, reexported_package) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
                 reexported_package, reexported_bytes) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             reexported_bytes == package_bytes,
         "no-climate cold import re-exports byte-identical D6 persistence evidence");
  auto cancelled_package = std::make_unique<sim::Simulation>(*configuration);
  auto cancelled_package_receipt = sentinel();
  expect(trust::import_d6_product_trust_v1(
             *cancelled_package, package, {.cancellation_requested = true},
             cancelled_package_receipt) ==
             trust::D6ProductTrustCutoverStatusV1::Cancelled &&
             same_sentinel(cancelled_package_receipt) &&
             cancelled_package->canonical_hash() == package_cold_hash,
         "cold-package cancellation precedes staging allocation and preserves target/output");
  latticewake::persistence::d6::v1::D6PersistencePackageV1 hostile_package{};
  expect(forge_coherent_sav004_package(package, hostile_package),
         "hostile SAV-004 pair is structurally re-encoded and policy-admitted");
  std::vector<std::byte> hostile_bytes{};
  latticewake::persistence::d6::v1::D6PersistencePackageV1 hostile_decoded{};
  expect(latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
             hostile_package, hostile_bytes) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 hostile_bytes, hostile_decoded) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Decoded &&
             hostile_decoded.migration.receipt == hostile_decoded.state.migration,
         "hostile SAV-004 package remains coherent through encode/decode");
  auto hostile_package_target = std::make_unique<sim::Simulation>(*configuration);
  auto hostile_package_receipt = sentinel();
  expect(trust::import_d6_product_trust_v1(*hostile_package_target,
                                           hostile_decoded, {},
                                           hostile_package_receipt) ==
             trust::D6ProductTrustCutoverStatusV1::MigrationRejected &&
             same_sentinel(hostile_package_receipt) &&
             hostile_package_target->canonical_hash() == package_cold_hash,
         "coherent re-encoded SAV-004 forgery cannot replace independently derived migration");

  auto cold = std::make_unique<sim::Simulation>(*configuration);
  expect(cold->import_campaign_state(*cold_image) ==
             progression::CampaignStateImportStatus::Imported,
         "cold import rebuilds the same completed D5 authority");
  auto cold_receipt = sentinel();
  expect(trust::cut_over_to_d6_product_trust_v1(*cold, {}, cold_receipt) ==
             trust::D6ProductTrustCutoverStatusV1::CutOver &&
             !same_sentinel(cold_receipt) && cold_receipt.one_shot_token_consumed &&
             cold_receipt.predecessor_campaign_hash == cold_image->campaign_hash &&
             cold_receipt.predecessor_d5_image_digest == cold_image->d5.image_digest &&
             cold->campaign_phase() == progression::CampaignPhase::D6,
         "cold rebuilt D5 consumes the same immutable completion ledger");
}

void test_climate_enabled_live_package_and_cold_parity() {
  auto content = std::make_unique<catalog::Catalog>();
  expect(admit_d4_content(*content), "climate product content admits");
  const auto world = make_world(*content);
  const auto manifest = product_climate_manifest();
  const std::array events = {product_climate_event(manifest)};
  auto configuration = std::make_unique<sim::SimulationConfig>(sim::SimulationConfig{
      .session_id = 77U, .master_seed = UINT64_C(0x123456789abcdef0), .ruleset_generation = 1U,
      .content_compatibility_generation = 1U, .content_setup = content_setup(*content),
      .climate_setup = {.manifest = &manifest,
                        .proposal = {.manifest_digest = manifest.canonical_digest,
                                     .input_digest = 6U, .output_digest = 7U,
                                     .universe_tick = 1U, .deterministic_seed = 8U,
                                     .scalar_cpu_fallback_complete = true,
                                     .emitted_events = events}}});
  auto live = std::make_unique<sim::Simulation>(*configuration);
  complete_d4(*live);
  const auto projection = make_d5_projection();
  expect(live->cut_over_to_d5(
             {.expected_d4_canonical_hash = live->canonical_hash(),
              .world_candidate = &world->candidate, .world_admission = &world->admission,
              .projection = {.schema_id = projection.schema_id,
                             .hidden_axis_mask = projection.hidden_axis_mask,
                             .route_preview_capacity = projection.required_route_previews,
                             .disclosure_flags = projection.disclosure_flags}}) ==
             progression::D4ToD5CutoverStatus::CutOver && complete_d5(*live),
         "climate-enabled authority reaches native-issued D5 completion");
  auto live_receipt = sentinel();
  const auto climate_live_status =
      trust::cut_over_to_d6_product_trust_v1(*live, {}, live_receipt);
  expect(climate_live_status ==
             trust::D6ProductTrustCutoverStatusV1::CutOver,
         "climate-enabled product live cutover derives SAV-004 climate pin");
  latticewake::persistence::d6::v1::D6PersistencePackageV1 package{};
  expect(latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
             *live, package) == latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded,
         "climate-enabled live D6 exports a package with immutable startup evidence");
  std::vector<std::byte> package_bytes{};
  latticewake::persistence::d6::v1::D6PersistencePackageV1 decoded_package{};
  expect(latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
             package, package_bytes) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
                 package_bytes, decoded_package) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Decoded,
         "climate-enabled package crosses the bounded durable wire codec");
  auto cold = std::make_unique<sim::Simulation>(*configuration);
  auto cold_receipt = sentinel();
  expect(trust::import_d6_product_trust_v1(*cold, decoded_package, {}, cold_receipt) ==
             trust::D6ProductTrustCutoverStatusV1::CutOver &&
             cold->canonical_hash() == live->canonical_hash(),
         "climate-enabled product cold import replays the exact D5/D6 package");
  latticewake::persistence::d6::v1::D6PersistencePackageV1 reexported{};
  std::vector<std::byte> reexported_bytes{};
  expect(latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
             *cold, reexported) == latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
                 reexported, reexported_bytes) ==
             latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded &&
             reexported_bytes == package_bytes,
         "cold climate continuation re-exports byte-identical persistence evidence");
  auto no_climate_config = *configuration;
  no_climate_config.climate_setup = {};
  auto missing = std::make_unique<sim::Simulation>(no_climate_config);
  const auto missing_hash = missing->canonical_hash();
  auto missing_receipt = sentinel();
  const auto different_manifest = product_climate_manifest(2U);
  const std::array different_events = {product_climate_event(different_manifest)};
  auto different_config = *configuration;
  different_config.climate_setup = {.manifest = &different_manifest,
      .proposal = {.manifest_digest = different_manifest.canonical_digest,
                   .input_digest = 6U, .output_digest = 7U, .universe_tick = 1U,
                   .deterministic_seed = 8U, .scalar_cpu_fallback_complete = true,
                   .emitted_events = different_events}};
  auto different = std::make_unique<sim::Simulation>(different_config);
  const auto different_hash = different->canonical_hash();
  auto different_receipt = sentinel();
  expect(trust::import_d6_product_trust_v1(*missing, package, {}, missing_receipt) !=
             trust::D6ProductTrustCutoverStatusV1::CutOver &&
             missing->canonical_hash() == missing_hash &&
             trust::import_d6_product_trust_v1(*different, package, {}, different_receipt) !=
             trust::D6ProductTrustCutoverStatusV1::CutOver &&
             different->canonical_hash() == different_hash,
         "missing or different climate startup evidence rejects cold product import atomically");
}

}  // namespace

int main() {
  test_fail_closed_and_atomic();
  test_source_pin_predicates();
  test_live_and_cold_completed_campaigns();
  test_climate_enabled_live_package_and_cold_parity();
  if (failures != 0) {
    std::cerr << failures << " D6 product trust composition checks failed\n";
    return 1;
  }
  std::cout << "D6 product trust composition checks passed\n";
  return 0;
}
