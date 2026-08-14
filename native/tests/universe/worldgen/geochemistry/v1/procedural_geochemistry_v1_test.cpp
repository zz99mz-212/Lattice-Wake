#include <array>
#include <atomic>
#include <cstdint>
#include <iostream>
#include <string_view>

#include "universe/worldgen/geochemistry/v1/procedural_geochemistry_v1.hpp"

namespace {

namespace g = latticewake::universe::worldgen::geochemistry::v1;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

g::RegistryV1 make_registry() {
  g::RegistryV1 registry{};
  registry.registry_identity = UINT64_C(0x5245474953545259);
  registry.admission_generation = 7U;
  registry.registry_admission_receipt = UINT64_C(0x1111222233334444);
  registry.element_count = 3U;
  registry.elements[0] = {
      .identity = 1U,
      .admission_receipt = 101U,
      .atomic_number = 26U,
      .admitted = 1U,
      .oxidation_state_count = 3U,
      .oxidation_states_milli_electrons = {-2000, 0, 2000},
      .mass_nano_u = UINT64_C(55000000000),
      .abundance_permille = 700U,
      .solidus_temperature_mk = 350000U,
      .liquidus_temperature_mk = 1200000U,
      .vaporization_temperature_mk = 3000000U,
      .plasma_temperature_mk = 10000000U,
      .critical_pressure_milli_atm = 4000U,
      .allowed_phase_mask =
          g::phase_bit_v1(g::PhaseV1::Solid) |
          g::phase_bit_v1(g::PhaseV1::Liquid) |
          g::phase_bit_v1(g::PhaseV1::Gas) |
          g::phase_bit_v1(g::PhaseV1::Supercritical),
      .solvent_affinity_mask =
          static_cast<std::uint16_t>(g::solvent_bit_v1(g::SolventClassV1::Aqueous) |
                                     g::solvent_bit_v1(g::SolventClassV1::Ionic)),
      .preferred_redox_millivolts = 0,
      .charge_capacity_milli_electrons = 4000U,
      .flags = g::ElementResourceBearingV1 | g::ElementConductiveV1};
  registry.elements[1] = {
      .identity = 2U,
      .admission_receipt = 102U,
      .atomic_number = 14U,
      .admitted = 1U,
      .oxidation_state_count = 3U,
      .oxidation_states_milli_electrons = {-4000, 0, 4000},
      .mass_nano_u = UINT64_C(28000000000),
      .abundance_permille = 500U,
      .solidus_temperature_mk = 450000U,
      .liquidus_temperature_mk = 1500000U,
      .vaporization_temperature_mk = 3200000U,
      .plasma_temperature_mk = 11000000U,
      .critical_pressure_milli_atm = 5000U,
      .allowed_phase_mask =
          g::phase_bit_v1(g::PhaseV1::Solid) |
          g::phase_bit_v1(g::PhaseV1::Liquid) |
          g::phase_bit_v1(g::PhaseV1::Gas) |
          g::phase_bit_v1(g::PhaseV1::Plasma),
      .solvent_affinity_mask =
          static_cast<std::uint16_t>(g::solvent_bit_v1(g::SolventClassV1::Aqueous) |
                                     g::solvent_bit_v1(g::SolventClassV1::Ionic)),
      .preferred_redox_millivolts = 200,
      .charge_capacity_milli_electrons = 5000U,
      .flags = g::ElementResourceBearingV1 | g::ElementCatalyticV1 |
               g::ElementOpticalV1};
  registry.elements[2] = {
      .identity = 3U,
      .admission_receipt = 103U,
      .atomic_number = 54U,
      .admitted = 1U,
      .oxidation_state_count = 1U,
      .oxidation_states_milli_electrons = {0},
      .mass_nano_u = UINT64_C(131000000000),
      .abundance_permille = 250U,
      .solidus_temperature_mk = 200000U,
      .liquidus_temperature_mk = 700000U,
      .vaporization_temperature_mk = 1800000U,
      .plasma_temperature_mk = 8000000U,
      .critical_pressure_milli_atm = 2000U,
      .allowed_phase_mask =
          g::phase_bit_v1(g::PhaseV1::Gas) |
          g::phase_bit_v1(g::PhaseV1::Plasma) |
          g::phase_bit_v1(g::PhaseV1::Exotic),
      .solvent_affinity_mask =
          static_cast<std::uint16_t>(g::solvent_bit_v1(g::SolventClassV1::Vacuum) |
                                     g::solvent_bit_v1(g::SolventClassV1::Aqueous)),
      .preferred_redox_millivolts = -100,
      .charge_capacity_milli_electrons = 1000U,
      .flags = g::ElementResourceBearingV1 | g::ElementAcousticV1 |
               g::ElementVolatileV1};

  registry.material_count = 2U;
  registry.materials[0] = {
      .identity = 100U,
      .admission_receipt = 201U,
      .admitted = 1U,
      .term_count = 1U,
      .allowed_phase_mask =
          g::phase_bit_v1(g::PhaseV1::Solid) |
          g::phase_bit_v1(g::PhaseV1::Liquid),
      .solvent_affinity_mask =
          static_cast<std::uint16_t>(g::solvent_bit_v1(g::SolventClassV1::Aqueous) |
                                     g::solvent_bit_v1(g::SolventClassV1::Ionic)),
      .terms = {g::CompositionTermV1{.element_identity = 1U,
                                     .atom_count = 1U,
                                     .formal_charge_milli_electrons = 0}},
      .minimum_temperature_mk = 0U,
      .maximum_temperature_mk = 2000000U,
      .minimum_pressure_milli_atm = 0U,
      .maximum_pressure_milli_atm = 10000U,
      .flags = g::MaterialResourceBearingV1 | g::MaterialConductiveV1,
      .resource_mask = g::ResourceEnergyStorageV1 | g::ResourceStructuralV1,
      .industry_mask = g::IndustryFabricationV1 | g::IndustryEnergyV1,
      .hazard_mask = g::HazardNoneV1,
      .minimum_accessibility_permille = 250U};
  registry.materials[1] = {
      .identity = 101U,
      .admission_receipt = 202U,
      .admitted = 1U,
      .term_count = 2U,
      .allowed_phase_mask =
          g::phase_bit_v1(g::PhaseV1::Solid) |
          g::phase_bit_v1(g::PhaseV1::Liquid) |
          g::phase_bit_v1(g::PhaseV1::Gas),
      .solvent_affinity_mask =
          static_cast<std::uint16_t>(g::solvent_bit_v1(g::SolventClassV1::Aqueous) |
                                     g::solvent_bit_v1(g::SolventClassV1::Ionic)),
      .terms = {g::CompositionTermV1{.element_identity = 1U,
                                     .atom_count = 1U,
                                     .formal_charge_milli_electrons = 0},
                g::CompositionTermV1{.element_identity = 2U,
                                     .atom_count = 1U,
                                     .formal_charge_milli_electrons = 0}},
      .minimum_temperature_mk = 0U,
      .maximum_temperature_mk = 3000000U,
      .minimum_pressure_milli_atm = 0U,
      .maximum_pressure_milli_atm = 10000U,
      .flags = g::MaterialResourceBearingV1 | g::MaterialCatalyticV1 |
               g::MaterialOpticalV1,
      .resource_mask = g::ResourceCatalystV1 | g::ResourceOpticalV1,
      .industry_mask = g::IndustryCatalysisV1 | g::IndustrySpectralV1,
      .hazard_mask = g::HazardNoneV1,
      .minimum_accessibility_permille = 300U};

  registry.reaction_count = 1U;
  registry.reactions[0] = {
      .identity = 1000U,
      .admission_receipt = 301U,
      .admitted = 1U,
      .minimum_dimension = 4U,
      .solvent_mask = static_cast<std::uint16_t>(
          g::solvent_bit_v1(g::SolventClassV1::Aqueous) |
          g::solvent_bit_v1(g::SolventClassV1::Ionic)),
      .reactant_material_identity = 100U,
      .product_material_identity = 101U,
      .catalyst_element_identity = 2U,
      .minimum_temperature_mk = 0,
      .maximum_temperature_mk = 3000000,
      .minimum_redox_millivolts = -5000,
      .maximum_redox_millivolts = 5000,
      .minimum_energy_milli = 100U,
      .maximum_radiation_milli = 5000U,
      .output_hazard_mask = g::HazardNoneV1,
      .output_industry_mask = g::IndustrySpectralV1,
      .activation_bias_permille = 150U};
  g::seal_registry_v1(registry);
  return registry;
}

g::CelestialHistoryV1 make_history() {
  g::CelestialHistoryV1 history{};
  history.history_head = UINT64_C(0x5555666677778888);
  history.record_count = 2U;
  history.records[0] = {
      .identity = 11U,
      .provenance_receipt = 401U,
      .sequence = 1U,
      .source_body_identity = 9001U,
      .kind = g::CelestialEventKindV1::Formation,
      .temperature_delta_mk = 10000,
      .pressure_delta_milli_atm = 5,
      .redox_delta_millivolts = 50,
      .radiation_delta_milli = 10,
      .solvent_delta_permille = 20,
      .energy_delta_milli = 50};
  history.records[1] = {
      .identity = 12U,
      .provenance_receipt = 402U,
      .sequence = 2U,
      .source_body_identity = 9002U,
      .kind = g::CelestialEventKindV1::TidalPass,
      .temperature_delta_mk = -5000,
      .pressure_delta_milli_atm = 10,
      .redox_delta_millivolts = -20,
      .radiation_delta_milli = 5,
      .solvent_delta_permille = -10,
      .energy_delta_milli = 20};
  g::seal_history_v1(history);
  return history;
}

g::GeochemistryLawV1 make_law() {
  g::GeochemistryLawV1 law{};
  law.law_identity = UINT64_C(0x4c41572d47434831);
  law.generation_head = 3U;
  law.material_law_head = 4U;
  law.allowed_phase_mask =
      g::phase_bit_v1(g::PhaseV1::Solid) |
      g::phase_bit_v1(g::PhaseV1::Liquid) |
      g::phase_bit_v1(g::PhaseV1::Gas) |
      g::phase_bit_v1(g::PhaseV1::Plasma) |
      g::phase_bit_v1(g::PhaseV1::Supercritical) |
      g::phase_bit_v1(g::PhaseV1::Exotic);
  law.phase_mask_by_dimension[0] =
      g::phase_bit_v1(g::PhaseV1::Solid) |
      g::phase_bit_v1(g::PhaseV1::Liquid) |
      g::phase_bit_v1(g::PhaseV1::Gas);
  for (std::size_t index = 1; index < law.phase_mask_by_dimension.size(); ++index)
    law.phase_mask_by_dimension[index] = law.allowed_phase_mask;
  law.maximum_mass_nano_u = UINT64_C(1000000000000);
  law.maximum_absolute_charge_milli_electrons = UINT64_C(1000000000);
  law.maximum_stoichiometric_atoms = 10000U;
  law.maximum_candidates = 16U;
  law.minimum_accessibility_permille = 250U;
  law.maximum_work_units = 512U;
  law.maximum_total_resource_yield_permille = 10000U;
  law.require_resource_path = 1U;
  law.require_accessibility_cues = 1U;
  return law;
}

g::EnvironmentV1 make_environment() {
  return {.environment_identity = 501U,
          .solvent_identity = 601U,
          .solvent_class = g::SolventClassV1::Aqueous,
          .temperature_mk = 500000U,
          .pressure_milli_atm = 1000U,
          .redox_millivolts = 0,
          .radiation_milli = 100U,
          .energy_milli = 1000U,
          .distance_milli_cells = 20U,
          .gravity_milli_g = 1000U};
}

g::GeochemistryGenerationRequestV1 make_request(
    const g::RegistryV1 &registry, const g::CelestialHistoryV1 &history,
    const g::GeochemistryLawV1 &law, const g::EnvironmentV1 &environment,
    std::uint64_t seed = UINT64_C(0x123456789abcdef0)) {
  g::GeochemistryGenerationRequestV1 request{};
  request.key = {.world_seed = seed,
                 .domain_key = UINT64_C(0x574f524c4447454f),
                 .world_identity = UINT64_C(0x574f524c44000001),
                 .chunk_identity = UINT64_C(0x4348554e4b000001),
                 .dimension = 4U,
                 .active_axis_mask = UINT16_C(0x000f),
                 .registry_digest = registry.registry_digest,
                 .history_digest = history.history_digest,
                 .law_identity = law.law_identity,
                 .law_generation = law.generation_head};
  request.registry = &registry;
  request.history = &history;
  request.environment = &environment;
  request.law = &law;
  return request;
}

void test_registry_and_history_admission() {
  auto registry = make_registry();
  auto history = make_history();
  expect(g::validate_registry_v1(registry) == g::GeochemistryStatusV1::Ready,
         "admitted sparse element/material/reaction registry validates");
  expect(g::validate_history_v1(history) == g::GeochemistryStatusV1::Ready,
         "ordered celestial history validates");
  auto tampered_registry = registry;
  tampered_registry.elements[0].mass_nano_u += 1U;
  expect(g::validate_registry_v1(tampered_registry) ==
             g::GeochemistryStatusV1::NonCanonicalDigest,
         "registry provenance digest rejects record tampering");
  auto tampered_history = history;
  tampered_history.records[1].radiation_delta_milli += 1;
  expect(g::validate_history_v1(tampered_history) ==
             g::GeochemistryStatusV1::NonCanonicalDigest,
         "celestial history digest rejects field tampering");
}

void test_sparse_deterministic_generation_and_provenance() {
  const auto registry = make_registry();
  const auto history = make_history();
  const auto law = make_law();
  const auto environment = make_environment();
  const auto request = make_request(registry, history, law, environment);
  g::GeochemistryCandidatePacketV1 first{};
  g::GeochemistryCandidatePacketV1 second{};
  expect(g::generate_candidates_v1(request, first) ==
             g::GeochemistryStatusV1::Ready,
         "procedural geochemistry candidate generation succeeds");
  expect(g::generate_candidates_v1(request, second) ==
             g::GeochemistryStatusV1::Ready && first == second,
         "same world/domain/history/law produces byte-identical candidates");
  expect(g::validate_packet_v1(first, law) == g::GeochemistryStatusV1::Ready,
         "generated packet has canonical digest and bounded invariants");
  expect(first.candidate_count > 0U && first.resource_candidate_count > 0U &&
             first.accessible_candidate_count > 0U &&
             first.solvable_candidate_count > 0U,
         "packet contains a usable resource path and accessibility cues");
  expect(first.sparse_element_visits == registry.element_count &&
             first.sparse_material_visits == registry.material_count &&
             first.sparse_reaction_visits == registry.reaction_count &&
             first.dense_reaction_pair_evaluations == 0U &&
             first.work_units == static_cast<std::uint32_t>(
                                     registry.element_count + registry.material_count +
                                     registry.reaction_count),
         "generation work is sparse and never enumerates dense reaction pairs");
  bool has_reaction_product = false;
  bool has_industry = false;
  for (std::size_t index = 0; index < first.candidate_count; ++index) {
    has_reaction_product =
        has_reaction_product ||
        first.candidates[index].source_kind == g::CandidateSourceKindV1::ReactionProduct;
    has_industry = has_industry || first.candidates[index].industry_mask != 0U;
    expect(first.candidates[index].term_count > 0U &&
               first.candidates[index].mass_nano_u > 0U &&
               first.candidates[index].accessibility_cue_mask != 0U,
           "candidate carries composition, mass, phase, and non-color cues");
  }
  expect(has_reaction_product && has_industry,
         "active reaction contributes a material/industry candidate");
  const auto alternate_request =
      make_request(registry, history, law, environment,
                   UINT64_C(0xfedcba9876543210));
  g::GeochemistryCandidatePacketV1 alternate{};
  expect(g::generate_candidates_v1(alternate_request, alternate) ==
             g::GeochemistryStatusV1::Ready && alternate.packet_digest != first.packet_digest &&
             alternate.provenance.seed_diversity_digest !=
                 first.provenance.seed_diversity_digest,
         "world seed changes the procedural candidate field materially");
}

void test_dimension_law_and_budget_boundaries() {
  const auto registry = make_registry();
  const auto history = make_history();
  auto law = make_law();
  const auto environment = make_environment();
  auto d12 = make_request(registry, history, law, environment);
  d12.key.dimension = 12U;
  d12.key.active_axis_mask = UINT16_C(0x0fff);
  g::GeochemistryCandidatePacketV1 packet{};
  expect(g::generate_candidates_v1(d12, packet) == g::GeochemistryStatusV1::Ready &&
             packet.dimension == 12U,
         "the same material law is explicitly bounded by the D12 dimension");
  auto invalid_key = d12;
  invalid_key.key.active_axis_mask = UINT16_C(0x000f);
  const auto before = packet;
  expect(g::generate_candidates_v1(invalid_key, packet) ==
             g::GeochemistryStatusV1::InvalidRequest && packet == before,
         "dimension axis mismatch rejects without publishing partial output");
  auto low_budget = make_request(registry, history, law, environment);
  low_budget.control.maximum_work_units = 1U;
  const auto sentinel = packet;
  expect(g::generate_candidates_v1(low_budget, packet) ==
             g::GeochemistryStatusV1::WorkBudgetExceeded && packet == sentinel,
         "work budget cancellation is atomic");
  auto cancellation = make_request(registry, history, law, environment);
  std::atomic_bool cancel{true};
  cancellation.control.cancel_requested = &cancel;
  expect(g::generate_candidates_v1(cancellation, packet) ==
             g::GeochemistryStatusV1::Cancelled && packet == sentinel,
         "cancellation is sampled before any output publication");
}

void test_packet_tamper_and_law_limits() {
  const auto registry = make_registry();
  const auto history = make_history();
  auto law = make_law();
  const auto environment = make_environment();
  auto request = make_request(registry, history, law, environment);
  g::GeochemistryCandidatePacketV1 packet{};
  expect(g::generate_candidates_v1(request, packet) ==
             g::GeochemistryStatusV1::Ready,
         "baseline packet for negative controls generates");
  auto tampered = packet;
  tampered.candidates[0].mass_nano_u += 1U;
  expect(g::validate_packet_v1(tampered, law) ==
             g::GeochemistryStatusV1::NonCanonicalDigest,
         "packet digest detects candidate mass tampering");
  auto narrow_law = law;
  narrow_law.maximum_candidates = 1U;
  expect(g::validate_law_v1(narrow_law, 4U) == g::GeochemistryStatusV1::Ready,
         "one-candidate resident law is valid and not a world-size cap");
  g::GeochemistryCandidatePacketV1 narrow_packet{};
  auto narrow_request = make_request(registry, history, narrow_law, environment);
  expect(g::generate_candidates_v1(narrow_request, narrow_packet) ==
             g::GeochemistryStatusV1::Ready && narrow_packet.candidate_count == 1U,
         "candidate packet obeys an explicit per-resident law budget");
}

} // namespace

int main() {
  test_registry_and_history_admission();
  test_sparse_deterministic_generation_and_provenance();
  test_dimension_law_and_budget_boundaries();
  test_packet_tamper_and_law_limits();
  if (failures != 0) {
    std::cerr << failures << " geochemistry test(s) failed\n";
    return 1;
  }
  std::cout << "procedural geochemistry v1 tests passed\n";
  return 0;
}
