#include "content/catalog/catalog.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "gameplay/encounter/d4_counterfold_audit.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>

namespace {

using latticewake::content::catalog::Catalog;
using latticewake::content::catalog::CanonicalBytes;
using latticewake::content::catalog::EntryCategory;
using namespace latticewake::gameplay::encounter;
using latticewake::sim::ActionKind;
using latticewake::sim::Command;

void expect(bool value, const char *message) {
  if (!value) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

Catalog catalog() {
  Catalog result{};
  expect(latticewake::content::catalog::admit(
             latticewake::content::catalog::make_d4_fixture(), result) ==
             latticewake::content::catalog::AdmissionStatus::Valid,
         "D4 fixture admits before encounter binding");
  return result;
}

D4EncounterContentHead content_head(const Catalog &catalog) {
  CanonicalBytes bytes{};
  expect(latticewake::content::catalog::encode_canonical(catalog, bytes) ==
             latticewake::content::catalog::AdmissionStatus::Valid,
         "catalog encodes for encounter content head");
  return {.catalog_digest = latticewake::content::catalog::canonical_digest(bytes),
          .content_generation = catalog.header.content_generation};
}

D4CounterfoldAuditBinding binding_for(const Catalog &catalog) {
  D4CounterfoldAuditBinding binding{};
  expect(bind_d4_counterfold_audit(catalog, content_head(catalog), binding) ==
             BindingStatus::Ready,
         "Counterfold Audit binds exact expanded D4 identities");
  return binding;
}

D4CounterfoldAuditObservation observation_for(D4EncounterContentHead head) {
  return {.content_head = head,
          .session_id = 77,
          .current_simulation_tick = 40,
          .current_simulation_hash = 0x3456,
          .world_head = 10,
          .objective_head = 11,
          .climate_head = 12,
          .disclosed_weather_event_id = 13,
          .counterfold_hail_disclosed = true,
          .return_route_disclosed = true,
          .at_garden_gate_fountain = true,
          .fountain_supply_admitted = true,
          .player_target = {.target_universe_generation = 1, .target_spawn_serial = 1},
          .ghost_target = {.target_universe_generation = 1, .target_spawn_serial = 2}};
}

Command command_for(const D4CounterfoldAuditObservation &observation, ActionKind kind) {
  return {.envelope_version = latticewake::sim::kCommandEnvelopeVersion,
          .session_id = observation.session_id,
          .target_tick = observation.current_simulation_tick + 1U,
          .issuer_id = 0,
          .issuer_sequence = 1,
          .kind = kind,
          .actor_id = 0,
          .ruleset_generation = latticewake::sim::kRulesetGeneration,
          .content_compatibility_generation =
              latticewake::sim::kContentCompatibilityGeneration,
          .tick_pipeline_version = latticewake::sim::kInitialTickPipelineVersion};
}

void test_binding_has_full_encounter_roster_and_controls() {
  const auto admitted = catalog();
  const auto binding = binding_for(admitted);
  expect(binding.member_indexes.size() == kD4EncounterMemberCount &&
             binding.member_indexes[static_cast<std::size_t>(D4EncounterMember::PlayerChampion)] !=
                 binding.member_indexes[static_cast<std::size_t>(D4EncounterMember::EnemyChampion)] &&
             binding.controls[static_cast<std::size_t>(ControlSlot::Q)] ==
                 ControlDeclaration::ActiveSpectralStrike &&
             binding.controls[static_cast<std::size_t>(ControlSlot::W)] ==
                 ControlDeclaration::ActiveRoutePulse &&
             binding.controls[static_cast<std::size_t>(ControlSlot::D)] ==
                 ControlDeclaration::ActiveCausalBandage &&
             binding.controls[static_cast<std::size_t>(ControlSlot::E)] ==
                 ControlDeclaration::ReservedPendingCanonicalAction &&
             binding.controls[static_cast<std::size_t>(ControlSlot::F)] ==
                 ControlDeclaration::ReservedPendingCanonicalAction,
         "binding carries player, ally, ghost policy, enemy, boss, and explicit kit states");

  auto malformed = admitted;
  const auto *encounter = latticewake::content::catalog::find(
      malformed, EntryCategory::Encounter, "encounter.d4.counterfold-audit");
  expect(encounter != nullptr, "fixture contains Counterfold Audit encounter");
  const auto index = static_cast<std::size_t>(encounter - malformed.entries.data());
  malformed.entries[index].reference_count = 0;
  D4CounterfoldAuditBinding rejected{};
  expect(bind_d4_counterfold_audit(malformed, content_head(admitted), rejected) ==
             BindingStatus::MissingEncounterRelationship &&
             rejected.head.catalog_digest == 0U && rejected.head.content_generation == 0U,
         "unrelated or truncated encounter relation cannot bind a ghost/boss roster");
}

void test_w_route_pulse_is_counterplay_gated_and_confirmation_gated() {
  const auto admitted = catalog();
  const auto binding = binding_for(admitted);
  const auto observation = observation_for(binding.head);
  const auto command = command_for(observation, ActionKind::RoutePulse);
  const auto receipt = reduce_d4_counterfold_audit(
      {.binding = &binding, .previous = nullptr, .observation = observation, .command = command});
  expect(receipt.status == EncounterStatus::Ready && receipt.target_tick == 41 &&
             receipt.candidate.lifecycle == EncounterLifecycle::CounterplayPrepared &&
             receipt.candidate.boss_phase == BossPhase::CounterfoldTelegraphPending &&
             receipt.candidate.required_action == RequiredCanonicalAction::TelegraphBossStrike &&
             receipt.candidate.requires_confirmation && receipt.candidate.quest_objective_proposed &&
             receipt.operation_count <= kD4EncounterMemberCount + 1U,
         "W Route Pulse creates only a pinned counterplay candidate and never a boss commit");

  auto hidden_weather = observation;
  hidden_weather.counterfold_hail_disclosed = false;
  hidden_weather.disclosed_weather_event_id = 0;
  expect(reduce_d4_counterfold_audit(
             {.binding = &binding, .observation = hidden_weather, .command = command})
                 .status == EncounterStatus::WeatherCounterplayMissing,
         "undisclosed hail cannot be inferred as a counterplay opportunity");

  D4EncounterConfirmation stale{.content_head = binding.head,
                                .simulation_tick = observation.current_simulation_tick,
                                .simulation_hash = observation.current_simulation_hash + 1U};
  expect(reduce_d4_counterfold_audit(
             {.binding = &binding, .previous = &stale, .observation = observation, .command = command})
                 .status == EncounterStatus::StaleConfirmation,
         "candidate continuation cannot be rebound to a different simulation hash");
}

void test_d_fountain_recovery_and_unavailable_future_actions_fail_closed() {
  const auto admitted = catalog();
  const auto binding = binding_for(admitted);
  const auto observation = observation_for(binding.head);
  auto bandage = command_for(observation, ActionKind::CausalBandage);
  latticewake::sim::encode_action_payload(bandage, observation.player_target);
  const auto receipt = reduce_d4_counterfold_audit(
      {.binding = &binding, .observation = observation, .command = bandage});
  expect(receipt.status == EncounterStatus::Ready && receipt.candidate.fountain_recovery_proposed &&
             receipt.candidate.requires_confirmation && !receipt.candidate.quest_objective_proposed,
         "D Causal Bandage needs the admitted fountain observation and remains a proposal");

  auto no_supply = observation;
  no_supply.fountain_supply_admitted = false;
  expect(reduce_d4_counterfold_audit(
             {.binding = &binding, .observation = no_supply, .command = bandage})
                 .status == EncounterStatus::FountainUnavailable,
         "fountain recovery does not create supplies in a consumer reducer");

  auto boss = command_for(observation, ActionKind::TelegraphBossStrike);
  latticewake::sim::encode_action_payload(boss, observation.ghost_target);
  expect(reduce_d4_counterfold_audit(
             {.binding = &binding, .observation = observation, .command = boss})
                 .status == EncounterStatus::CanonicalActionUnavailable,
         "declared boss command stays unavailable until Simulation implements it");

  auto reserved = command_for(observation, ActionKind::TrackTrail);
  latticewake::sim::encode_action_payload(
      reserved, latticewake::sim::ObservedEdgePayload{.edge_id = 1, .topology_head = observation.world_head});
  expect(reduce_d4_counterfold_audit(
             {.binding = &binding, .observation = observation, .command = reserved})
                 .status == EncounterStatus::WrongControlIntent,
         "reserved E/R/F and undeclared trail semantics cannot masquerade as authored Q/W/D");
}

void test_receipts_are_canonical_le_and_failure_preserves_output() {
  const auto admitted = catalog();
  const auto binding = binding_for(admitted);
  const auto observation = observation_for(binding.head);
  const auto receipt = reduce_d4_counterfold_audit(
      {.binding = &binding,
       .observation = observation,
       .command = command_for(observation, ActionKind::RoutePulse)});
  std::array<std::byte, kMaximumD4EncounterReceiptBytes> first{};
  std::array<std::byte, kMaximumD4EncounterReceiptBytes> second{};
  const auto encoded_first = encode_d4_encounter_receipt_le(receipt, first);
  const auto encoded_second = encode_d4_encounter_receipt_le(receipt, second);
  expect(encoded_first.status == ReceiptEncodingStatus::Ready &&
             encoded_first.bytes_written == 64U &&
             encoded_first.digest == encoded_second.digest && first == second &&
             first[0] == std::byte{1} && first[1] == std::byte{0},
         "receipt uses repeatable versioned little-endian semantic bytes");

  std::array<std::byte, 63> too_small{};
  too_small.fill(std::byte{0x3c});
  expect(encode_d4_encounter_receipt_le(receipt, too_small).status ==
                 ReceiptEncodingStatus::BufferTooSmall &&
             too_small.front() == std::byte{0x3c} && too_small.back() == std::byte{0x3c},
         "undersized receipt destination remains untouched");
}

} // namespace

int main() {
  test_binding_has_full_encounter_roster_and_controls();
  test_w_route_pulse_is_counterplay_gated_and_confirmation_gated();
  test_d_fountain_recovery_and_unavailable_future_actions_fail_closed();
  test_receipts_are_canonical_le_and_failure_preserves_output();
  std::cout << "d4_counterfold_audit_test: PASS\n";
}
