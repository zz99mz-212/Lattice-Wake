#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "sim/encounter/runtime/d4_mixed_encounter_admission_v1.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace embodiment = latticewake::sim::actors::embodiment;
namespace generator = latticewake::actors::generation::embodiment;
namespace population = latticewake::sim::actors::population;
namespace mixed = latticewake::sim::encounter::generation;
namespace runtime = latticewake::sim::encounter::runtime;
namespace actors = latticewake::sim::actors;

namespace {
[[noreturn]] void fail(const char *label,
                       runtime::D4MixedRuntimeAdmissionStatusV1 actual,
                       runtime::D4MixedRuntimeAdmissionStatusV1 expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, runtime::D4MixedRuntimeAdmissionStatusV1 actual,
            runtime::D4MixedRuntimeAdmissionStatusV1 expected =
                runtime::D4MixedRuntimeAdmissionStatusV1::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

void expect_mixed_regeneration(const mixed::D4MixedEncounterRequestV1 &request,
                               mixed::D4MixedEncounterPlanV1 &output);

[[nodiscard]] population::D4MixedEncounterHeadsV1 heads() {
  return {101U, 11U, 13U, 37U, 41U};
}

[[nodiscard]] mixed::D4MixedCandidateV1 candidate(std::uint8_t role,
                                                    std::uint64_t identity,
                                                    std::uint64_t seed) {
  generator::GenerationRequestV1 request{};
  request.stable_identity = identity;
  request.explicit_seed = seed;
  request.receipts = {11U, 13U, 17U, 19U};
  request.culture_receipt_id = 23U;
  request.faction_receipt_id = 37U;
  request.role_receipt_id = 29U;
  request.ethical_disposition_receipt_id = 31U;
  generator::GenerationResultV1 generated{};
  if (generator::generate_embodiment(request, generated) !=
      embodiment::EmbodimentStatus::Ready) {
    std::exit(2);
  }
  mixed::D4MixedCandidateV1 value{};
  value.embodiment = generated.manifest;
  value.embodiment.dimensional_access.supported_axis_mask = embodiment::kD4AxisMask;
  value.embodiment.dimensional_access.stable_plane_mask = embodiment::kD4AxisMask;
  value.embodiment.dimensional_access.hidden_axis_sense_mask = 0x0008U;
  embodiment::seal_embodiment(value.embodiment);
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

[[nodiscard]] embodiment::MultiBodyBossGraphV1 boss_graph(
    std::uint64_t encounter, std::uint64_t first, std::uint64_t second) {
  embodiment::MultiBodyBossGraphV1 graph{};
  graph.encounter_identity = encounter;
  graph.component_count = 2U;
  graph.link_count = 2U;
  graph.components[0] = {first, encounter, 1U, 0x0003U, 0U, {}};
  graph.components[1] = {second, encounter, 2U, 0x000CU, 0U, {}};
  graph.links[0] = {0U, 1U, embodiment::BossLinkKindV1::Energy, 0U, 4U, 0U};
  graph.links[1] = {1U, 0U, embodiment::BossLinkKindV1::Command, 0U, 4U, 0U};
  embodiment::seal_multi_body_boss(graph);
  return graph;
}

[[nodiscard]] mixed::D4MixedEncounterRequestV1 encounter_request() {
  mixed::D4MixedEncounterRequestV1 value{};
  value.heads = heads();
  value.encounter_identity = 9001U;
  value.explicit_seed = 9007U;
  for (std::uint8_t role = 0U; role < population::kD4MixedEncounterRoleCount;
       ++role) {
    value.candidate_counts[role] = 1U;
    value.candidates[role][0] = candidate(
        role, 1000U + role, 2000U + static_cast<std::uint64_t>(role) * 17U);
  }
  value.boss_graph = boss_graph(value.encounter_identity, 1005U, 1006U);
  return value;
}

[[nodiscard]] actors::ActorDefinition actor_definition(
    actors::StableActorIdentity identity, actors::Team team) {
  const actors::FixedResource pool{1000};
  return {.content_generation = heads().content_head,
          .identity = identity,
          .archetype = {.classification = actors::ArchetypeClass::Champion,
                        .stable_id = static_cast<std::uint32_t>(identity.spawn_serial),
                        .generation = 1U},
          .team = team,
          .resources = {{pool, pool}, {pool, pool}, {pool, pool}, {pool, pool}}};
}

struct Fixture final {
  mixed::D4MixedEncounterPlanV1 plan{};
  actors::ActorRoster roster{heads().content_head};
  std::array<actors::ActorId, runtime::kD4MixedRuntimeActiveResidentCount> ids{};

  Fixture() {
    expect_mixed();
    for (std::size_t index = 0; index < ids.size(); ++index) {
      const auto identity = actors::StableActorIdentity{
          .universe_generation = 77U,
          .spawn_serial = plan.population.entries[index].stable_identity};
      const auto admission = roster.try_create(
          actor_definition(identity, index < 2U ? actors::Team::Allied
                                                 : actors::Team::Hostile),
          ids[index]);
      if (admission != actors::ActorAdmission::None || ids[index].slot != index) {
        std::exit(3);
      }
    }
  }

  void expect_mixed() {
    const auto request = encounter_request();
    if (mixed::generate_d4_mixed_encounter(request, plan) !=
        mixed::D4MixedEncounterStatusV1::Ready) {
      std::exit(4);
    }
  }

  [[nodiscard]] runtime::D4MixedRuntimeAdmissionRequestV1 request() const {
    runtime::D4MixedRuntimeAdmissionRequestV1 value{};
    value.plan = &plan;
    value.actor_roster = &roster;
    for (std::size_t index = 0; index < ids.size(); ++index) {
      value.bindings[index] = {
          .actor_id = ids[index],
          .stable_actor_identity = {.universe_generation = 77U,
                                    .spawn_serial = plan.population.entries[index].stable_identity},
          .transit_state_head = 500U + index,
          .issuer_sequence_head = 900U + index,
          .roster_slot = static_cast<std::uint8_t>(index),
          .transit_lane = static_cast<std::uint8_t>(index),
          .issuer_lane = static_cast<std::uint8_t>(index),
      };
    }
    return value;
  }
};

void expect_unchanged(const char *label,
                      const runtime::D4MixedRuntimeAdmissionResultV1 &actual,
                      const runtime::D4MixedRuntimeAdmissionResultV1 &expected) {
  if (std::memcmp(&actual, &expected, sizeof(actual)) != 0) {
    std::cerr << label << ": output changed\n";
    std::exit(5);
  }
}

void positive_and_tamper() {
  Fixture fixture{};
  auto request = fixture.request();
  runtime::D4MixedRuntimeAdmissionResultV1 first{};
  expect("admit", runtime::admit_d4_mixed_runtime(request, first));
  expect("validate", runtime::validate_d4_mixed_runtime_admission(first));
  const runtime::D4MixedRuntimeBindingV1 empty_binding{};
  if (sizeof(first) > 8U * 1024U || first.receipt.active_binding_count != 7U ||
      first.receipt.unique_tell_count != 7U ||
      std::memcmp(&first.bindings[7], &empty_binding, sizeof(empty_binding)) != 0 ||
      first.bindings[5].role != population::D4MixedRoleV1::BossComponentA ||
      first.bindings[6].role != population::D4MixedRoleV1::BossComponentB) {
    std::exit(6);
  }
  for (std::size_t index = 0; index < runtime::kD4MixedRuntimeActiveResidentCount;
       ++index) {
    if (first.bindings[index].readable_tell_mask !=
            fixture.plan.population.entries[index].readable_tell_mask ||
        first.bindings[index].counter_class !=
            fixture.plan.population.entries[index].counter_class) {
      std::exit(9);
    }
  }
  runtime::D4MixedRuntimeAdmissionResultV1 second{};
  expect("deterministic", runtime::admit_d4_mixed_runtime(request, second));
  if (std::memcmp(&first, &second, sizeof(first)) != 0) std::exit(7);
  auto tampered = first;
  ++tampered.bindings[0].transit_state_head;
  expect("binding tamper", runtime::validate_d4_mixed_runtime_admission(tampered),
         runtime::D4MixedRuntimeAdmissionStatusV1::NonCanonicalDigest);
  tampered = first;
  ++tampered.receipt.source_plan_digest;
  expect("receipt tamper", runtime::validate_d4_mixed_runtime_admission(tampered),
         runtime::D4MixedRuntimeAdmissionStatusV1::NonCanonicalDigest);
}

void source_and_mapping_negatives() {
  Fixture fixture{};
  runtime::D4MixedRuntimeAdmissionResultV1 output{};
  expect("baseline", runtime::admit_d4_mixed_runtime(fixture.request(), output));
  const auto sentinel = output;

  auto request = fixture.request();
  request.bindings[2].issuer_lane = 1U;
  expect("rebound", runtime::admit_d4_mixed_runtime(request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::ReboundLane);
  expect_unchanged("rebound atomic", output, sentinel);

  request = fixture.request();
  request.bindings[2].actor_id = request.bindings[1].actor_id;
  expect("duplicate", runtime::admit_d4_mixed_runtime(request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::DuplicateBinding);
  expect_unchanged("duplicate atomic", output, sentinel);

  request = fixture.request();
  request.bindings[7].reserved[0] = 1U;
  expect("reserved lane seven", runtime::admit_d4_mixed_runtime(request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::InvalidSlot);
  expect_unchanged("reserved atomic", output, sentinel);

  request = fixture.request();
  request.cancellation_requested = 1U;
  expect("cancelled", runtime::admit_d4_mixed_runtime(request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::Cancelled);
  expect_unchanged("cancel atomic", output, sentinel);

  mixed::D4MixedEncounterRequestV1 regenerated = encounter_request();
  regenerated.candidates[2][0] = candidate(2U, 7777U, 7779U);
  expect_mixed_regeneration(regenerated, fixture.plan);
  request = fixture.request();
  expect("redigested rebound identity", runtime::admit_d4_mixed_runtime(request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::InvalidActor);
  expect_unchanged("redigest atomic", output, sentinel);
}

void expect_mixed_regeneration(const mixed::D4MixedEncounterRequestV1 &request,
                               mixed::D4MixedEncounterPlanV1 &output) {
  if (mixed::generate_d4_mixed_encounter(request, output) !=
      mixed::D4MixedEncounterStatusV1::Ready) {
    std::exit(8);
  }
}

void plan_boss_stale_and_axis_negatives() {
  Fixture fixture{};
  auto request = fixture.request();
  runtime::D4MixedRuntimeAdmissionResultV1 output{};
  expect("baseline", runtime::admit_d4_mixed_runtime(request, output));
  const auto sentinel = output;

  fixture.plan.boss_components[0].retired = 1U;
  expect("retired boss", runtime::admit_d4_mixed_runtime(request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::RetiredBossComponent);
  expect_unchanged("retired atomic", output, sentinel);

  Fixture stale{};
  actors::ActorRoster stale_roster{999U};
  auto stale_request = stale.request();
  stale_request.actor_roster = &stale_roster;
  expect("stale roster head", runtime::admit_d4_mixed_runtime(stale_request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::StaleSource);
  expect_unchanged("stale atomic", output, sentinel);

  Fixture axes{};
  axes.plan.population.entries[0].body.axis_mask = 0x001FU;
  expect("x5 source", runtime::admit_d4_mixed_runtime(axes.request(), output),
         runtime::D4MixedRuntimeAdmissionStatusV1::InvalidPlan);
  expect_unchanged("x5 atomic", output, sentinel);

  Fixture tell_capacity{};
  auto excessive_tells = encounter_request();
  for (auto &count : excessive_tells.candidate_counts) {
    if (count != 1U) std::exit(10);
  }
  for (std::size_t index = 0; index < population::kD4MixedEncounterRoleCount;
       ++index) {
    excessive_tells.candidates[index][0].readable_tell_mask = 0x01FFU;
  }
  mixed::D4MixedEncounterPlanV1 overfull_plan{};
  expect_mixed_regeneration(excessive_tells, overfull_plan);
  auto excessive_request = tell_capacity.request();
  excessive_request.plan = &overfull_plan;
  expect("tell capacity", runtime::admit_d4_mixed_runtime(excessive_request, output),
         runtime::D4MixedRuntimeAdmissionStatusV1::ResourceLimit);
  expect_unchanged("tell capacity atomic", output, sentinel);
}
} // namespace

int main() {
  positive_and_tamper();
  source_and_mapping_negatives();
  plan_boss_stale_and_axis_negatives();
  return 0;
}
