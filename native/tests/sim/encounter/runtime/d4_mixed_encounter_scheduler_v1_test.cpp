#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "sim/encounter/runtime/d4_mixed_encounter_scheduler_v1.hpp"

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
                       runtime::D4MixedEncounterSchedulerStatusV1 actual,
                       runtime::D4MixedEncounterSchedulerStatusV1 expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, runtime::D4MixedEncounterSchedulerStatusV1 actual,
            runtime::D4MixedEncounterSchedulerStatusV1 expected =
                runtime::D4MixedEncounterSchedulerStatusV1::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

[[nodiscard]] population::D4MixedEncounterHeadsV1 heads() {
  return {101U, 11U, 13U, 37U, 41U};
}

[[nodiscard]] mixed::D4MixedCandidateV1 candidate(std::uint8_t role,
                                                    std::uint64_t identity) {
  generator::GenerationRequestV1 request{};
  request.stable_identity = identity;
  // Match the mixed-encounter fixture's established candidate lane seeds so
  // the generator satisfies its champion-diversity admission invariant.
  request.explicit_seed = 2000U + static_cast<std::uint64_t>(role) * 17U;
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

[[nodiscard]] mixed::D4MixedEncounterRequestV1 encounter_request() {
  mixed::D4MixedEncounterRequestV1 request{};
  request.heads = heads();
  request.encounter_identity = 9001U;
  request.explicit_seed = 9007U;
  request.boss_graph.encounter_identity = request.encounter_identity;
  request.boss_graph.component_count = 2U;
  request.boss_graph.link_count = 2U;
  request.boss_graph.components[0] = {1005U, request.encounter_identity, 1U, 0x0003U, 0U, {}};
  request.boss_graph.components[1] = {1006U, request.encounter_identity, 2U, 0x000CU, 0U, {}};
  request.boss_graph.links[0] = {0U, 1U, embodiment::BossLinkKindV1::Energy, 0U, 4U, 0U};
  request.boss_graph.links[1] = {1U, 0U, embodiment::BossLinkKindV1::Command, 0U, 4U, 0U};
  embodiment::seal_multi_body_boss(request.boss_graph);
  for (std::uint8_t role = 0U; role < population::kD4MixedEncounterRoleCount;
       ++role) {
    request.candidate_counts[role] = 1U;
    request.candidates[role][0] = candidate(role, 1000U + role);
  }
  return request;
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
  runtime::D4MixedRuntimeAdmissionResultV1 admission{};

  Fixture() {
    const auto generated = encounter_request();
    if (mixed::generate_d4_mixed_encounter(generated, plan) !=
        mixed::D4MixedEncounterStatusV1::Ready) std::exit(3);
    for (std::size_t lane = 0; lane < ids.size(); ++lane) {
      const auto identity = actors::StableActorIdentity{
          .universe_generation = 77U,
          .spawn_serial = plan.population.entries[lane].stable_identity};
      if (roster.try_create(actor_definition(identity, lane < 2U ? actors::Team::Allied
                                                               : actors::Team::Hostile),
                            ids[lane]) != actors::ActorAdmission::None ||
          ids[lane].slot != lane) std::exit(4);
    }
    runtime::D4MixedRuntimeAdmissionRequestV1 request{};
    request.plan = &plan;
    request.actor_roster = &roster;
    for (std::size_t lane = 0; lane < ids.size(); ++lane) {
      request.bindings[lane] = {
          .actor_id = ids[lane],
          .stable_actor_identity = {.universe_generation = 77U,
                                    .spawn_serial = plan.population.entries[lane].stable_identity},
          .transit_state_head = 500U + lane,
          .issuer_sequence_head = 900U + lane,
          .roster_slot = static_cast<std::uint8_t>(lane),
          .transit_lane = static_cast<std::uint8_t>(lane),
          .issuer_lane = static_cast<std::uint8_t>(lane),
      };
    }
    if (runtime::admit_d4_mixed_runtime(request, admission) !=
        runtime::D4MixedRuntimeAdmissionStatusV1::Ready) std::exit(5);
  }

  [[nodiscard]] runtime::D4MixedEncounterScheduleRequestV1 request() const {
    runtime::D4MixedEncounterScheduleRequestV1 request{};
    request.admission = &admission;
    request.scheduling_tick = 1234U;
    for (std::size_t lane = 0; lane < ids.size(); ++lane) {
      request.sources[lane] = {
          .actor_id = admission.bindings[lane].actor_id,
          .stable_actor_identity = admission.bindings[lane].stable_actor_identity,
          .observed_transit_state_head = admission.bindings[lane].transit_state_head,
          .observed_issuer_sequence_head = admission.bindings[lane].issuer_sequence_head,
          .observation_digest = 10'000U + lane,
          .eligible_scalar_intent_mask =
              static_cast<std::uint16_t>(runtime::d4_mixed_scalar_intent_bit(
                  runtime::D4MixedScalarIntentV1::ScalarHold) |
                  runtime::d4_mixed_scalar_intent_bit(
                      runtime::D4MixedScalarIntentV1::ScalarProbe)),
          .observation_work_units = 8U,
          .doctrine_id = static_cast<std::uint8_t>(lane + 1U),
      };
    }
    return request;
  }
};

void expect_unchanged(const char *label,
                      const runtime::D4MixedEncounterScheduleResultV1 &actual,
                      const runtime::D4MixedEncounterScheduleResultV1 &expected) {
  if (std::memcmp(&actual, &expected, sizeof(actual)) != 0) {
    std::cerr << label << ": output changed\n";
    std::exit(6);
  }
}

void positive_deterministic_and_tamper() {
  Fixture fixture{};
  auto request = fixture.request();
  runtime::D4MixedEncounterScheduleResultV1 first{};
  expect("propose", runtime::propose_d4_mixed_encounter_schedule(request, first));
  expect("validate", runtime::validate_d4_mixed_encounter_schedule(first));
  if (sizeof(first) > 4U * 1024U || first.receipt.scheduled_role_count != 7U ||
      first.receipt.distinct_doctrine_count != 7U ||
      first.receipt.observation_work_units != 56U ||
      first.schedule[7].stable_identity != 0U) std::exit(7);
  std::array<bool, 7> seen{};
  for (std::size_t index = 0; index < 7U; ++index) {
    const auto &entry = first.schedule[index];
    if (entry.deterministic_fallback != runtime::D4MixedScalarIntentV1::ScalarHold ||
        entry.witness_lane >= 7U || seen[entry.witness_lane]) std::exit(8);
    seen[entry.witness_lane] = true;
  }
  runtime::D4MixedEncounterScheduleResultV1 second{};
  expect("deterministic", runtime::propose_d4_mixed_encounter_schedule(request, second));
  if (std::memcmp(&first, &second, sizeof(first)) != 0) std::exit(9);
  auto tampered = first;
  ++tampered.schedule[0].observed_transit_state_head;
  expect("tamper", runtime::validate_d4_mixed_encounter_schedule(tampered),
         runtime::D4MixedEncounterSchedulerStatusV1::NonCanonicalDigest);
}

void rejection_and_atomicity() {
  Fixture fixture{};
  runtime::D4MixedEncounterScheduleResultV1 output{};
  expect("baseline", runtime::propose_d4_mixed_encounter_schedule(fixture.request(), output));
  const auto sentinel = output;

  auto request = fixture.request();
  request.cancellation_requested = 1U;
  expect("cancel", runtime::propose_d4_mixed_encounter_schedule(request, output),
         runtime::D4MixedEncounterSchedulerStatusV1::Cancelled);
  expect_unchanged("cancel atomic", output, sentinel);

  request = fixture.request();
  ++request.sources[0].observed_issuer_sequence_head;
  expect("stale", runtime::propose_d4_mixed_encounter_schedule(request, output),
         runtime::D4MixedEncounterSchedulerStatusV1::StaleHead);
  expect_unchanged("stale atomic", output, sentinel);

  request = fixture.request();
  request.sources[7].doctrine_id = 1U;
  expect("reserved", runtime::propose_d4_mixed_encounter_schedule(request, output),
         runtime::D4MixedEncounterSchedulerStatusV1::ReservedLaneUsed);
  expect_unchanged("reserved atomic", output, sentinel);

  request = fixture.request();
  request.sources[5].boss_component_retired = 1U;
  expect("retired", runtime::propose_d4_mixed_encounter_schedule(request, output),
         runtime::D4MixedEncounterSchedulerStatusV1::RetiredBossComponent);
  expect_unchanged("retired atomic", output, sentinel);

  request = fixture.request();
  for (std::size_t lane = 0; lane < 7U; ++lane) {
    request.sources[lane].doctrine_id = 1U;
  }
  expect("doctrine", runtime::propose_d4_mixed_encounter_schedule(request, output),
         runtime::D4MixedEncounterSchedulerStatusV1::InsufficientDoctrineDiversity);
  expect_unchanged("doctrine atomic", output, sentinel);

  request = fixture.request();
  request.sources[1].observation_work_units = 17U;
  expect("work", runtime::propose_d4_mixed_encounter_schedule(request, output),
         runtime::D4MixedEncounterSchedulerStatusV1::WorkBudgetExceeded);
  expect_unchanged("work atomic", output, sentinel);

  request = fixture.request();
  request.sources[1].eligible_scalar_intent_mask =
      runtime::d4_mixed_scalar_intent_bit(runtime::D4MixedScalarIntentV1::ScalarAdvance);
  expect("eligibility", runtime::propose_d4_mixed_encounter_schedule(request, output),
         runtime::D4MixedEncounterSchedulerStatusV1::InvalidEligibility);
  expect_unchanged("eligibility atomic", output, sentinel);
}
} // namespace

int main() {
  positive_deterministic_and_tamper();
  rejection_and_atomicity();
  return 0;
}
