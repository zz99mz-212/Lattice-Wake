#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "sim/encounter/generation/d4_mixed_encounter_v1.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace e = latticewake::sim::actors::embodiment;
namespace g = latticewake::actors::generation::embodiment;
namespace p = latticewake::sim::actors::population;
namespace m = latticewake::sim::encounter::generation;

namespace {
[[noreturn]] void fail(const char *label, m::D4MixedEncounterStatusV1 actual,
                       m::D4MixedEncounterStatusV1 expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}
void expect(const char *label, m::D4MixedEncounterStatusV1 actual,
            m::D4MixedEncounterStatusV1 expected = m::D4MixedEncounterStatusV1::Ready) {
  if (actual != expected) fail(label, actual, expected);
}
void expect_population(const char *label, p::D4PopulationAdmissionStatusV2 actual,
                       p::D4PopulationAdmissionStatusV2 expected) {
  if (actual != expected) {
    std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
              << " expected=" << static_cast<unsigned>(expected) << '\n';
    std::exit(6);
  }
}
p::D4MixedEncounterHeadsV1 heads() { return {101U, 11U, 13U, 37U, 41U}; }

m::D4MixedCandidateV1 candidate(std::uint8_t role, std::uint64_t identity,
                                 std::uint64_t seed) {
  g::GenerationRequestV1 request{};
  request.stable_identity = identity;
  request.explicit_seed = seed;
  request.receipts = {11U, 13U, 17U, 19U};
  request.culture_receipt_id = 23U;
  request.faction_receipt_id = 37U;
  request.role_receipt_id = 29U;
  request.ethical_disposition_receipt_id = 31U;
  g::GenerationResultV1 generated{};
  if (g::generate_embodiment(request, generated) != e::EmbodimentStatus::Ready) std::exit(2);
  auto value = m::D4MixedCandidateV1{};
  value.embodiment = generated.manifest;
  value.embodiment.dimensional_access.supported_axis_mask = e::kD4AxisMask;
  value.embodiment.dimensional_access.stable_plane_mask = e::kD4AxisMask;
  value.embodiment.dimensional_access.hidden_axis_sense_mask = 0x0008U;
  e::seal_embodiment(value.embodiment);
  value.heads = heads();
  value.stable_identity = identity;
  value.permitted_support_media_mask = 0x00FFU;
  value.readable_tell_mask = static_cast<std::uint16_t>(1U << role);
  value.doctrine_role = static_cast<std::uint8_t>(role + 1U);
  value.sensory_profile = static_cast<std::uint8_t>((role % 3U) + 1U);
  value.counter_class = static_cast<std::uint8_t>((role % 4U) + 1U);
  value.mobility_domain = static_cast<std::uint8_t>(role + 1U);
  value.field_domain = static_cast<std::uint8_t>(role + 2U);
  value.tactical_domain = static_cast<std::uint8_t>(role + 3U);
  return value;
}

e::MultiBodyBossGraphV1 boss_graph(std::uint64_t encounter, std::uint64_t first,
                                   std::uint64_t second) {
  e::MultiBodyBossGraphV1 graph{};
  graph.encounter_identity = encounter;
  graph.component_count = 2U;
  graph.link_count = 2U;
  graph.components[0] = {first, encounter, 1U, 0x0003U, 0U, {}};
  graph.components[1] = {second, encounter, 2U, 0x000CU, 0U, {}};
  graph.links[0] = {0U, 1U, e::BossLinkKindV1::Energy, 0U, 4U, 0U};
  graph.links[1] = {1U, 0U, e::BossLinkKindV1::Command, 0U, 4U, 0U};
  e::seal_multi_body_boss(graph);
  return graph;
}

m::D4MixedEncounterRequestV1 request() {
  m::D4MixedEncounterRequestV1 value{};
  value.heads = heads();
  value.encounter_identity = 9001U;
  value.explicit_seed = 9007U;
  for (std::uint8_t role = 0U; role < p::kD4MixedEncounterRoleCount; ++role) {
    value.candidate_counts[role] = 1U;
    value.candidates[role][0] = candidate(role, 1000U + role, 2000U + role * 17U);
  }
  value.boss_graph = boss_graph(value.encounter_identity, 1005U, 1006U);
  return value;
}

void expect_unchanged(const char *label, const m::D4MixedEncounterPlanV1 &actual,
                      const m::D4MixedEncounterPlanV1 &expected) {
  if (std::memcmp(&actual, &expected, sizeof(actual)) != 0) {
    std::cerr << label << ": output changed\n";
    std::exit(3);
  }
}

void positive_and_determinism() {
  const auto input = request();
  m::D4MixedEncounterPlanV1 first{};
  expect("generate", m::generate_d4_mixed_encounter(input, first));
  expect("validate", m::validate_d4_mixed_encounter_plan(first));
  if (first.population.entry_count != 7U || first.population.mechanical_signature_count < 3U ||
      first.population.doctrine_role_count < 3U || first.population.sensory_profile_count < 2U ||
      first.population.counter_class_count < 3U || sizeof(first) > 2048U) std::exit(4);
  m::D4MixedEncounterPlanV1 second{};
  expect("deterministic", m::generate_d4_mixed_encounter(input, second));
  if (std::memcmp(&first, &second, sizeof(first)) != 0) std::exit(5);
}

void body_and_candidate_negatives() {
  auto input = request();
  m::D4MixedEncounterPlanV1 output{};
  expect("baseline", m::generate_d4_mixed_encounter(input, output));
  const auto sentinel = output;
  input.candidates[0][0].embodiment.dimensional_access.supported_axis_mask = 0x001FU;
  e::seal_embodiment(input.candidates[0][0].embodiment);
  expect("x5 rejected", m::generate_d4_mixed_encounter(input, output), m::D4MixedEncounterStatusV1::CandidateSearchExhausted);
  expect_unchanged("x5 atomic", output, sentinel);
  input = request();
  auto &aerial = input.candidates[0][0].embodiment;
  aerial.superfamily = e::MorphologySuperfamilyV1::AerialAvian;
  aerial.support_medium = e::SupportMediumV1::Atmosphere;
  aerial.respiration = e::RespirationModeV1::OxygenExchange;
  aerial.locomotion_count = 2U;
  aerial.locomotion[0] = e::LocomotionModeV1::Fly;
  aerial.locomotion[1] = e::LocomotionModeV1::Glide;
  e::seal_embodiment(aerial);
  input.candidates[0][0].permitted_support_media_mask = 1U << static_cast<unsigned>(e::SupportMediumV1::Solid);
  expect("aerial habitat", m::generate_d4_mixed_encounter(input, output), m::D4MixedEncounterStatusV1::CandidateSearchExhausted);
  expect_unchanged("habitat atomic", output, sentinel);
  input = request();
  input.candidates[4][0].readable_tell_mask = 0U;
  expect("missing tell", m::generate_d4_mixed_encounter(input, output), m::D4MixedEncounterStatusV1::CandidateSearchExhausted);
  expect_unchanged("tell atomic", output, sentinel);
}

void diversity_boss_and_atomic_negatives() {
  auto input = request();
  m::D4MixedEncounterPlanV1 output{};
  input.candidates[3][0] = input.candidates[1][0];
  input.candidates[3][0].stable_identity = 7333U;
  input.candidates[3][0].embodiment.stable_identity = 7333U;
  e::seal_embodiment(input.candidates[3][0].embodiment);
  expect("near clone", m::generate_d4_mixed_encounter(input, output), m::D4MixedEncounterStatusV1::NearCloneRejected);
  input = request();
  input.boss_graph.components[1].parent_encounter_identity = 1U;
  e::seal_multi_body_boss(input.boss_graph);
  expect("malformed boss", m::generate_d4_mixed_encounter(input, output), m::D4MixedEncounterStatusV1::InvalidBossGraph);
  m::D4BossComponentWitnessV1 retired{1U, 2U, 1U, 1U, {}};
  expect("retired action", m::admit_d4_mixed_boss_component_action(retired, 1U), m::D4MixedEncounterStatusV1::InvalidBossAction);
  expect("baseline", m::generate_d4_mixed_encounter(request(), output));
  const auto sentinel = output;
  input = request(); input.cancellation_requested = 1U;
  expect("cancelled", m::generate_d4_mixed_encounter(input, output), m::D4MixedEncounterStatusV1::Cancelled);
  expect_unchanged("cancel atomic", output, sentinel);
  input = request(); input.candidate_counts[0] = 65U;
  expect("overflow", m::generate_d4_mixed_encounter(input, output), m::D4MixedEncounterStatusV1::InvalidRequest);
  expect_unchanged("overflow atomic", output, sentinel);
}

void duplicate_and_lane_negatives() {
  m::D4MixedEncounterPlanV1 plan{};
  expect("population baseline", m::generate_d4_mixed_encounter(request(), plan));
  p::D4PopulationAdmissionRequestV2 admission{};
  admission.heads = plan.population.heads;
  admission.encounter_identity = plan.population.encounter_identity;
  admission.entries = plan.population.entries;
  admission.entry_count = plan.population.entry_count;
  p::D4PopulationStartupPlanV2 ignored{};
  admission.entries[2] = admission.entries[1];
  expect_population("duplicate identity", p::admit_d4_population_v2(admission, ignored),
                    p::D4PopulationAdmissionStatusV2::DuplicateIdentity);
  admission.entries = plan.population.entries;
  admission.entries[2].issuer_lane = admission.entries[1].issuer_lane;
  expect_population("rebound lane", p::admit_d4_population_v2(admission, ignored),
                    p::D4PopulationAdmissionStatusV2::ReboundLane);
}
} // namespace

int main() {
  positive_and_determinism();
  body_and_candidate_negatives();
  diversity_boss_and_atomic_negatives();
  duplicate_and_lane_negatives();
  return 0;
}
