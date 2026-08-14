#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "content/binding/binding.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "sim/bootstrap/d4_bootstrap.hpp"

namespace {

namespace catalog = latticewake::content::catalog;
namespace binding = latticewake::content::binding;
namespace contract = latticewake::universe::climate;
namespace bootstrap = latticewake::sim::bootstrap;

void expect(bool condition, const char *message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(EXIT_FAILURE);
  }
}

constexpr std::uint64_t unit(contract::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

contract::ClimateManifest manifest() {
  contract::ClimateManifestSpec spec{
      .schema_version = contract::kClimateManifestSchemaVersionV2,
      .manifest_id = 701,
      .generation = 3,
      .universe_id = 101,
      .world_id = 202,
      .world_head = 1,
      .universe_law_head = 1,
      .celestial_solution_head = 1,
      .topology_head = 1,
      .material_head = 1,
      .field_head = 1,
      .weather_grammar_id = 1,
      .forecast_model_id = 1,
      .cpu_fallback_id = 1,
      .calendar = {.calendar_id = 1,
                   .mode = contract::SeasonalMode::Cyclic,
                   .epoch_universe_tick = 0,
                   .cycle_duration = {100, 1},
                   .season_count = 1},
      .forcing_count = 1,
      .zone_count = 1,
      .event_type_count = 1,
      .topology_binding_count = 3,
      .resident_budget = {.maximum_active_regions = 1,
                          .maximum_active_fronts = 1,
                          .maximum_active_boundaries = 1,
                          .maximum_active_sources = 1,
                          .maximum_observers = 1,
                          .maximum_active_events = 4,
                          .maximum_event_duration_ticks = 10,
                          .maximum_topology_zone_bindings = 3}};
  spec.calendar.seasons[0] = {.season_id = 1, .start_phase_numerator = 0};
  spec.forcings[0] = {.forcing_id = 2,
                      .kind = contract::ForcingKind::LocalWeatherSource,
                      .source_entity_id = 3,
                      .driver_head = 1,
                      .law_head = 1,
                      .response_field_id = 4,
                      .unit_id = 5,
                      .minimum_value = -10,
                      .maximum_value = 10,
                      .seasonal_driver = true};
  spec.zones[0] = {.zone_id = 20,
                   .topology_region_id = 30,
                   .topology_head = 1,
                   .active_axis_mask = UINT16_C(0x000f),
                   .environmental_media_mask = static_cast<std::uint32_t>(
                       contract::EnvironmentalMedium::Atmosphere),
                   .hazard_budget_units = 10};
  auto &type = spec.event_types[0];
  type = {.event_type_id = 3,
          .family = contract::WeatherFamily::Precipitation,
          .severity = contract::HazardSeverity::Harmful,
          .cause_forcing_id = 2,
          .minimum_warning_lead_ticks = 2,
          .shelter_rule_id = 4,
          .counterplay_rule_id = 5,
          .recovery_route_rule_id = 6,
          .effect_count = 1,
          .cue_count = 3,
          .zone_id = 20,
          .required_route_rule_id = 7,
          .required_route_target_kind = contract::TopologyTargetKind::Edge,
          .required_route_target_id = 10,
          .shelter_target_kind = contract::TopologyTargetKind::Node,
          .shelter_target_id = 1,
          .recovery_route_target_kind = contract::TopologyTargetKind::Edge,
          .recovery_route_target_id = 11};
  type.effects[0] = {.kind = contract::WeatherEffectKind::TopologyRouteCost,
                     .unit_id = unit(contract::EffectUnit::RouteCostUnits),
                     .minimum_value = 1,
                     .maximum_value = 1,
                     .disclosed_to_player = true,
                     .target_scope = contract::EffectTargetScope::TopologyEdge,
                     .combination_law = contract::EffectCombinationLaw::AddChecked,
                     .target_id = 10,
                     .aggregate_minimum_value = 0,
                     .aggregate_maximum_value = 10};
  type.cues[0] = {.kind = contract::AccessibilityCueKind::Pattern, .cue_id = 1};
  type.cues[1] = {.kind = contract::AccessibilityCueKind::Text, .cue_id = 2};
  type.cues[2] = {.kind = contract::AccessibilityCueKind::Audio, .cue_id = 3};
  spec.topology_bindings[0] = {.target_kind = contract::TopologyTargetKind::Node,
                               .target_id = 1,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 4,
                               .safety_roles = static_cast<std::uint8_t>(
                                   contract::TopologySafetyRole::Shelter),
                               .preserved_during_weather = true};
  spec.topology_bindings[1] = {.target_kind = contract::TopologyTargetKind::Edge,
                               .target_id = 10,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 7,
                               .safety_roles = static_cast<std::uint8_t>(
                                   contract::TopologySafetyRole::RequiredRoute),
                               .preserved_during_weather = true};
  spec.topology_bindings[2] = {.target_kind = contract::TopologyTargetKind::Edge,
                               .target_id = 11,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 6,
                               .safety_roles = static_cast<std::uint8_t>(
                                   contract::TopologySafetyRole::RecoveryRoute),
                               .preserved_during_weather = true};
  const auto built = contract::make_climate_manifest(spec);
  expect(built.status == contract::ManifestStatus::Valid && built.manifest.has_value(),
         "D4 v2 climate fixture admits");
  return *built.manifest;
}

catalog::Catalog admitted_catalog() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) ==
             catalog::AdmissionStatus::Valid,
         "D4 67-entry content fixture admits");
  return result;
}

bootstrap::D4ContentHead content_head(const catalog::Catalog &admitted) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(admitted, bytes) == catalog::AdmissionStatus::Valid,
         "admitted content canonicalizes");
  return {.catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = admitted.header.content_generation,
          .canonical_bytes = static_cast<std::uint32_t>(bytes.size)};
}

bootstrap::D4BootstrapRequest request_for(const catalog::Catalog &admitted,
                                          const contract::ClimateManifest &climate) {
  const bootstrap::D4ClimateHead climate_head{
      .manifest_id = climate.manifest_id,
      .manifest_generation = climate.generation,
      .manifest_digest = climate.canonical_digest,
      .proposal_input_digest = 11,
      .proposal_output_digest = 12,
      .proposal_universe_tick = 1};
  return {.catalog = &admitted,
          .climate_manifest = &climate,
          .climate_proposal = {.manifest_digest = climate.canonical_digest,
                               .input_digest = climate_head.proposal_input_digest,
                               .output_digest = climate_head.proposal_output_digest,
                               .universe_tick = climate_head.proposal_universe_tick,
                               .deterministic_seed = 13,
                               .scalar_cpu_fallback_complete = true,
                               .emitted_events = {}},
          .expected_content = content_head(admitted),
          .expected_climate = climate_head,
          .base_config = {.session_id = 99,
                          .master_seed = 98,
                          .ruleset_generation = 1,
                          .content_compatibility_generation = 1,
                          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion}};
}

void test_ready_result_copies_only_setup_and_reconciles_active_controls() {
  const auto admitted = admitted_catalog();
  const auto climate = manifest();
  const auto result = bootstrap::make_d4_bootstrap(request_for(admitted, climate));
  expect(result.receipt.status == bootstrap::BootstrapStatus::Ready &&
             result.receipt.examined_catalog_entries == 67U &&
             result.receipt.examined_relationships == 25U &&
             result.receipt.examined_weather_events == 0U,
         "complete 67-entry Pathfinder D4 content and empty v2 weather proposal admit");
  expect(result.simulation_config.climate_setup.manifest == &climate &&
             result.simulation_config.climate_setup.proposal.emitted_events.empty() &&
             latticewake::sim::valid_d4_content_setup(
                 result.simulation_config.content_setup) &&
             result.simulation_config.content_setup.catalog_digest ==
                 result.receipt.content.catalog_digest &&
             result.simulation_config.content_setup.content_generation ==
                 result.receipt.content.content_generation &&
             result.binding.runtime_admissible &&
             result.binding.catalog_digest == result.receipt.content.catalog_digest &&
             result.binding.content_generation == result.receipt.content.content_generation &&
             result.binding.sealed_mechanics_spec_digest ==
                 binding::kD4SealedMechanicsSpecDigest &&
             result.active_controls[0].action == latticewake::sim::ActionKind::TargetedQStrike &&
             result.active_controls[0].content_entry != bootstrap::kNoContentEntry &&
             result.active_controls[1].action == latticewake::sim::ActionKind::RoutePulse &&
             result.active_controls[1].content_entry != bootstrap::kNoContentEntry &&
             result.active_controls[2].action == latticewake::sim::ActionKind::CausalBandage &&
             result.active_controls[2].content_entry != bootstrap::kNoContentEntry,
         "Q Spectral Strike, W Route Pulse, and D Bandage all pin reconciled content");

  auto live = bootstrap::make_d4_bootstrap_simulation(result);
  latticewake::sim::checkpoint::CanonicalBaseState population_state{};
  expect(live.has_value() && live->advance_one_tick({}).committed &&
             live->export_base_state(population_state) &&
             population_state.d4.population_admitted &&
             population_state.d4.population_admission.receipt.binding_count == 2U &&
             population_state.d4.population_admission.bindings[0].resident_role ==
                 latticewake::actors::population::ResidentRoleV1::WayfarerChampion &&
             population_state.d4.population_admission.bindings[1].resident_role ==
                 latticewake::actors::population::ResidentRoleV1::Echo &&
             population_state.d4.population_admission.bindings[0].actor_id ==
                 population_state.d4.player &&
             population_state.d4.population_admission.bindings[1].actor_id ==
                 population_state.d4.ghost &&
             sizeof(population_state.d4.population_admission) <= 1024U &&
             population_state.d4.combat.event_count == 0U,
         "successful bootstrap retains an exact bounded Wayfarer and Echo population witness after first-tick climate publication");
  auto forged = result;
  ++forged.simulation_config.content_setup.catalog_digest;
  expect(!bootstrap::make_d4_bootstrap_simulation(forged).has_value(),
         "factory rejects a result whose copied setup no longer matches the receipt");
  forged = result;
  ++forged.simulation_config.content_setup.active_controls[0].content_entry;
  expect(!bootstrap::make_d4_bootstrap_simulation(forged).has_value(),
         "factory rejects a catalog entry remap even when the semantic action name matches");
  forged = result;
  forged.binding.sealed_mechanics_spec_digest[0] ^= UINT8_C(0x01);
  expect(!bootstrap::make_d4_bootstrap_simulation(forged).has_value(),
         "factory rejects a binding image whose sealed mechanics pin changes");

  std::array<std::byte, bootstrap::kD4BootstrapReceiptBytes> first{};
  std::array<std::byte, bootstrap::kD4BootstrapReceiptBytes> second{};
  const auto encoded_first = bootstrap::encode_d4_bootstrap_receipt_le(result.receipt, first);
  const auto encoded_second = bootstrap::encode_d4_bootstrap_receipt_le(result.receipt, second);
  expect(encoded_first.status == bootstrap::ReceiptEncodingStatus::Ready &&
             encoded_first.bytes_written == first.size() &&
             encoded_first.digest == encoded_second.digest && first == second &&
             first[0] == std::byte{1} && first[1] == std::byte{0},
         "bootstrap admission receipt is fixed versioned little-endian bytes");
}

void test_population_witness_is_deterministic_and_cold_loadable() {
  const auto admitted = admitted_catalog();
  const auto climate = manifest();
  const auto result = bootstrap::make_d4_bootstrap(request_for(admitted, climate));
  auto first = bootstrap::make_d4_bootstrap_simulation(result);
  auto second = bootstrap::make_d4_bootstrap_simulation(result);
  latticewake::sim::checkpoint::CanonicalBaseState saved{};
  latticewake::sim::checkpoint::CanonicalBaseState repeated{};
  expect(first.has_value() && second.has_value() && first->advance_one_tick({}).committed &&
             second->advance_one_tick({}).committed && first->export_base_state(saved) &&
             second->export_base_state(repeated) &&
             saved.state_digest == repeated.state_digest &&
             saved.d4.population_admitted &&
             saved.d4.population_admission.receipt.pending_event_count == 0U &&
             saved.d4.population_admission.bindings[0].transit_state_head ==
                 saved.d4.transit[0].state_head &&
             saved.d4.population_admission.bindings[1].transit_state_head ==
                 saved.d4.transit[1].state_head &&
             saved.d4.population_admission.bindings[0].issuer_sequence_head ==
                 saved.issuer_sequences[0] &&
             saved.d4.population_admission.bindings[1].issuer_sequence_head ==
                 saved.issuer_sequences[1],
         "same admitted catalog and explicit seed derive the same compact population witness");
  if (!first.has_value()) return;

  latticewake::sim::Simulation restored(result.simulation_config);
  expect(restored.import_base_state(saved) ==
             latticewake::sim::checkpoint::BaseStateImportStatus::Imported &&
             restored.canonical_hash() == first->canonical_hash(),
         "v7 cold import adopts the bootstrap population witness exactly");
  const auto left = first->advance_one_tick({});
  const auto right = restored.advance_one_tick({});
  expect(left.committed && right.committed &&
             left.canonical_hash == right.canonical_hash,
         "cold continuation preserves the population-bound canonical hash");

  latticewake::sim::Simulation unconsumed(result.simulation_config);
  const auto hash_before = unconsumed.canonical_hash();
  expect(unconsumed.import_d4_population_admission(saved.d4.population_admission,
                                                    true) ==
                 latticewake::sim::integration::D4PopulationAdmissionImportStatus::Cancelled &&
             unconsumed.canonical_hash() == hash_before,
         "population cancellation leaves the candidate simulation unconsumed");
  auto tampered = saved.d4.population_admission;
  ++tampered.bindings[1].canonical_digest;
  expect(unconsumed.import_d4_population_admission(tampered) ==
                 latticewake::sim::integration::D4PopulationAdmissionImportStatus::InvalidAdmission &&
             unconsumed.canonical_hash() == hash_before,
         "tampered population witness cannot publish a partial simulation state");
}

void test_content_setup_binds_hash_and_cold_import() {
  const auto admitted = admitted_catalog();
  const auto climate = manifest();
  const auto result = bootstrap::make_d4_bootstrap(request_for(admitted, climate));
  auto live = bootstrap::make_d4_bootstrap_simulation(result);
  expect(live.has_value(), "content setup factory is available for cold-import test");
  if (!live.has_value()) return;

  latticewake::sim::checkpoint::CanonicalBaseState state{};
  expect(live->advance_one_tick({}).committed && live->export_base_state(state) &&
             state.configuration.content_setup == result.simulation_config.content_setup &&
             state.environment.content_setup == result.simulation_config.content_setup,
         "content generation, digest, and active-control image export in config and environment pins");

  auto foreign_config = result.simulation_config;
  ++foreign_config.content_setup.catalog_digest;
  latticewake::sim::Simulation foreign(foreign_config);
  expect(foreign.import_base_state(state) ==
             latticewake::sim::checkpoint::BaseStateImportStatus::IncompatibleConfiguration,
         "cold import rejects a base state across an otherwise-shaped content catalog head");

  auto altered_binding = result.simulation_config;
  ++altered_binding.content_setup.active_controls[0].content_entry;
  latticewake::sim::Simulation remapped(altered_binding);
  expect(remapped.canonical_hash() != live->canonical_hash(),
         "catalog control binding is part of the canonical hash rather than UI-only metadata");

  auto invalid = result.simulation_config;
  invalid.content_setup.active_controls[0].action = latticewake::sim::ActionKind::Wait;
  latticewake::sim::Simulation rejected(invalid);
  expect(!rejected.advance_one_tick({}).committed,
         "partial or remapped content setup cannot activate canonical ticks");
}

void test_foreign_heads_kit_and_relationships_fail_closed() {
  const auto admitted = admitted_catalog();
  const auto climate = manifest();
  auto request = request_for(admitted, climate);
  ++request.expected_content.catalog_digest;
  expect(bootstrap::make_d4_bootstrap(request).receipt.status ==
             bootstrap::BootstrapStatus::ForeignContentHead,
         "cross-catalog digest cannot choose a coincidentally shaped D4 catalog");

  request = request_for(admitted, climate);
  request.requested_control_mask |= UINT8_C(0x08);
  expect(bootstrap::make_d4_bootstrap(request).receipt.status ==
             bootstrap::BootstrapStatus::UnsupportedRequestedKit,
         "reserved E/R/F-like requests do not become active through bootstrap");

  request = request_for(admitted, climate);
  ++request.expected_climate.manifest_digest;
  expect(bootstrap::make_d4_bootstrap(request).receipt.status ==
             bootstrap::BootstrapStatus::ForeignClimateHead,
         "a proposal cannot be rebound across climate manifest heads");

  auto broken = admitted;
  const auto *pathfinder = catalog::find(broken, catalog::EntryCategory::Champion,
                                         "champion.pathfinder");
  expect(pathfinder != nullptr, "Pathfinder entry exists before relationship negative control");
  const auto index = static_cast<std::size_t>(pathfinder - broken.entries.data());
  broken.entries[index].reference_count = 0;
  request = request_for(broken, climate);
  const auto relationship = bootstrap::make_d4_bootstrap(request);
  expect(relationship.receipt.status ==
             bootstrap::BootstrapStatus::BindingImageRejected &&
             relationship.receipt.binding_status ==
                 binding::BindStatus::MissingTypedReference,
         "missing Pathfinder kit relationship cannot be inferred by name");
}

void test_binding_admission_and_publication_fail_closed() {
  const auto admitted = admitted_catalog();
  const auto climate = manifest();
  auto request = request_for(admitted, climate);
  ++request.expected_content.content_generation;
  const auto stale = bootstrap::make_d4_bootstrap(request);
  expect(stale.receipt.status == bootstrap::BootstrapStatus::ForeignContentHead &&
             stale.simulation_config.session_id == 0U &&
             !stale.binding.runtime_admissible,
         "stale content head fails atomically before simulation publication");

  request = request_for(admitted, climate);
  ++request.expected_content.catalog_digest;
  const auto foreign = bootstrap::make_d4_bootstrap(request);
  expect(foreign.receipt.status == bootstrap::BootstrapStatus::ForeignContentHead &&
             foreign.simulation_config.session_id == 0U &&
             foreign.active_controls[0].content_entry == bootstrap::kNoContentEntry,
         "foreign content head cannot select a shaped catalog");

  auto missing_identity = admitted;
  const auto *spectral_strike = catalog::find(
      missing_identity, catalog::EntryCategory::Ability,
      "ability.pathfinder.spectral-strike");
  expect(spectral_strike != nullptr,
         "Spectral Strike exists before identity negative control");
  if (spectral_strike != nullptr) {
    const auto index =
        static_cast<std::size_t>(spectral_strike - missing_identity.entries.data());
    expect(catalog::set_text(missing_identity.entries[index].id,
                             "ability.pathfinder.spectral-strike-missing"),
           "required identity can be removed from a corrupt in-memory image");
  }
  request = request_for(missing_identity, climate);
  const auto identity = bootstrap::make_d4_bootstrap(request);
  expect(identity.receipt.status == bootstrap::BootstrapStatus::BindingImageRejected &&
             identity.receipt.binding_status == binding::BindStatus::MissingEntry &&
             !bootstrap::make_d4_bootstrap_simulation(identity).has_value(),
         "missing required identity never publishes a simulation");

  auto missing_tell = admitted;
  const auto *route_pulse = catalog::find(
      missing_tell, catalog::EntryCategory::Ability, "ability.pathfinder.route-pulse");
  const auto *route_pulse_tell = catalog::find(
      missing_tell, catalog::EntryCategory::Tell, "tell.route-pulse");
  expect(route_pulse != nullptr, "Route Pulse exists before tell negative control");
  expect(route_pulse_tell != nullptr,
         "Route Pulse tell exists before tell negative control");
  if (route_pulse != nullptr && route_pulse_tell != nullptr) {
    const auto route_index =
        static_cast<std::size_t>(route_pulse - missing_tell.entries.data());
    const auto tell_index =
        static_cast<std::uint8_t>(route_pulse_tell - missing_tell.entries.data());
    auto &route = missing_tell.entries[route_index];
    std::uint8_t retained = 0U;
    for (std::size_t reference = 0U; reference < route.reference_count; ++reference) {
      if (route.references[reference] != tell_index)
        route.references[retained++] = route.references[reference];
    }
    route.reference_count = retained;
    for (std::size_t reference = retained; reference < route.references.size(); ++reference)
      route.references[reference] = 0U;
  }
  request = request_for(missing_tell, climate);
  const auto missing = bootstrap::make_d4_bootstrap(request);
  expect(missing.receipt.status == bootstrap::BootstrapStatus::BindingImageRejected &&
             missing.receipt.binding_status == binding::BindStatus::MissingTypedReference &&
             !bootstrap::make_d4_bootstrap_simulation(missing).has_value(),
         "missing required tell reference never publishes a simulation");
}

void test_weather_capacity_and_receipt_output_are_atomic() {
  const auto admitted = admitted_catalog();
  const auto climate = manifest();
  auto request = request_for(admitted, climate);
  std::array<contract::WeatherEvent, 5> events{};
  request.climate_proposal.emitted_events = events;
  expect(bootstrap::make_d4_bootstrap(request).receipt.status ==
             bootstrap::BootstrapStatus::ProposalTooLarge,
         "five weather events exceed the D4 save-compatible bootstrap capacity");

  std::array<std::byte, bootstrap::kD4BootstrapReceiptBytes - 1U> output{};
  output.fill(std::byte{0x7a});
  const auto result = bootstrap::make_d4_bootstrap(request_for(admitted, climate));
  expect(bootstrap::encode_d4_bootstrap_receipt_le(result.receipt, output).status ==
             bootstrap::ReceiptEncodingStatus::BufferTooSmall &&
             output.front() == std::byte{0x7a} && output.back() == std::byte{0x7a},
         "receipt destination remains unchanged on insufficient output capacity");
}

void test_resident_profile_is_validated_and_frozen_to_legacy_pair() {
  const auto admitted = admitted_catalog();
  const auto climate = manifest();
  for (const auto profile : {static_cast<latticewake::sim::D4ResidentProfile>(0U),
                             latticewake::sim::D4ResidentProfile::MixedSeven,
                             static_cast<latticewake::sim::D4ResidentProfile>(3U),
                             static_cast<latticewake::sim::D4ResidentProfile>(255U)}) {
    auto request = request_for(admitted, climate);
    request.base_config.resident_profile = profile;
    const auto result = bootstrap::make_d4_bootstrap(request);
    expect(result.receipt.status == bootstrap::BootstrapStatus::InvalidConfiguration &&
               result.simulation_config.session_id == 0U &&
               result.binding.runtime_admissible == false &&
               result.active_controls[0].content_entry == bootstrap::kNoContentEntry,
           "non-legacy or invalid resident profile rejects without publishing bootstrap outputs");
  }

  const auto ready = bootstrap::make_d4_bootstrap(request_for(admitted, climate));
  expect(ready.receipt.status == bootstrap::BootstrapStatus::Ready &&
             ready.simulation_config.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair,
         "omitted bootstrap profile remains the rollback-safe LegacyPair route");
}

} // namespace

int main() {
  test_ready_result_copies_only_setup_and_reconciles_active_controls();
  test_foreign_heads_kit_and_relationships_fail_closed();
  test_binding_admission_and_publication_fail_closed();
  test_weather_capacity_and_receipt_output_are_atomic();
  test_resident_profile_is_validated_and_frozen_to_legacy_pair();
  test_content_setup_binds_hash_and_cold_import();
  test_population_witness_is_deterministic_and_cold_loadable();
  std::cout << "d4_bootstrap_test: PASS\n";
}
