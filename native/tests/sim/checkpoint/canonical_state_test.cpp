#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>

#include "sim/checkpoint/canonical_state.hpp"
#include "sim/tick/simulation.hpp"

namespace {

using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
using latticewake::sim::checkpoint::BaseStateImportStatus;
using latticewake::sim::checkpoint::CanonicalBaseState;

void expect_rejected_unchanged(const CanonicalBaseState &state,
                               BaseStateImportStatus expected,
                               std::string_view message);

constexpr std::uint64_t kPopulationFnvPrime = UINT64_C(1099511628211);

template <typename T> void population_mix(std::uint64_t &hash, T value) {
  const auto normalized = static_cast<std::uint64_t>(value);
  for (std::size_t index = 0; index < sizeof(normalized); ++index) {
    hash ^= static_cast<std::uint8_t>(normalized >> (index * 8U));
    hash *= kPopulationFnvPrime;
  }
}

std::uint64_t population_binding_digest(
    const latticewake::sim::actors::population::D4PopulationResidentBindingV1 &value) {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  population_mix(hash, value.contract_version); population_mix(hash, value.canonical_size);
  population_mix(hash, value.population_identity); population_mix(hash, value.population_state_digest);
  population_mix(hash, value.enemy_roster_identity); population_mix(hash, value.enemy_roster_digest);
  population_mix(hash, value.resident_identity); population_mix(hash, value.law_generation_head);
  population_mix(hash, value.habitat_receipt_id); population_mix(hash, value.faction_receipt_id);
  population_mix(hash, value.doctrine_receipt_id); population_mix(hash, value.event_head);
  population_mix(hash, value.lifecycle_proper_time); population_mix(hash, value.transit_state_head);
  population_mix(hash, value.issuer_sequence_head);
  population_mix(hash, value.stable_actor_identity.universe_generation);
  population_mix(hash, value.stable_actor_identity.spawn_serial);
  population_mix(hash, value.actor_id.slot); population_mix(hash, value.actor_id.generation);
  population_mix(hash, value.resident_index); population_mix(hash, value.roster_entry_index);
  population_mix(hash, value.transit_lane); population_mix(hash, value.issuer_lane);
  population_mix(hash, static_cast<std::uint8_t>(value.resident_role));
  population_mix(hash, static_cast<std::uint8_t>(value.roster_tier));
  population_mix(hash, static_cast<std::uint8_t>(value.lifecycle)); population_mix(hash, value.doctrine);
  for (const auto byte : value.reserved) population_mix(hash, byte);
  return hash;
}

std::uint64_t population_result_digest(
    const latticewake::sim::actors::population::D4PopulationAdmissionResultV1 &value) {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  for (const auto &binding : value.bindings) population_mix(hash, binding.canonical_digest);
  const auto &receipt = value.receipt;
  population_mix(hash, receipt.contract_version); population_mix(hash, receipt.canonical_size);
  population_mix(hash, receipt.population_identity); population_mix(hash, receipt.population_state_digest);
  population_mix(hash, receipt.enemy_roster_digest); population_mix(hash, receipt.event_head);
  population_mix(hash, receipt.pending_event_identity); population_mix(hash, receipt.pending_event_sequence);
  population_mix(hash, receipt.retained_bytes); population_mix(hash, receipt.scratch_bytes);
  population_mix(hash, receipt.candidate_work_units); population_mix(hash, receipt.binding_count);
  population_mix(hash, receipt.pending_event_count);
  for (const auto byte : receipt.reserved) population_mix(hash, byte);
  return hash;
}

latticewake::sim::actors::population::D4PopulationAdmissionResultV1
population_admission() {
  namespace p = latticewake::sim::actors::population;
  namespace l = latticewake::actors::population;
  namespace r = latticewake::sim::encounter::generation;
  p::D4PopulationAdmissionResultV1 result{};
  for (std::size_t lane = 0; lane < result.bindings.size(); ++lane) {
    auto &binding = result.bindings[lane];
    binding.canonical_size = static_cast<std::uint32_t>(sizeof(binding));
    binding.population_identity = 1U;
    binding.population_state_digest = 2U;
    binding.enemy_roster_identity = 3U;
    binding.enemy_roster_digest = 4U;
    binding.resident_identity = lane + 1U;
    binding.law_generation_head = 5U;
    binding.habitat_receipt_id = 6U;
    binding.faction_receipt_id = 7U;
    binding.doctrine_receipt_id = 8U;
    binding.event_head = 9U;
    binding.lifecycle_proper_time = 10U;
    binding.transit_state_head = 1U;
    binding.stable_actor_identity = {.universe_generation = 1U,
                                     .spawn_serial = lane + 1U};
    binding.actor_id = {.slot = static_cast<std::uint32_t>(lane), .generation = 1U};
    binding.resident_index = static_cast<std::uint8_t>(lane);
    binding.transit_lane = static_cast<std::uint8_t>(lane);
    binding.issuer_lane = static_cast<std::uint8_t>(lane);
    binding.lifecycle = l::ResidentLifecycleV1::Active;
    if (lane == 0U) {
      binding.roster_entry_index = 0xffU;
      binding.resident_role = l::ResidentRoleV1::WayfarerChampion;
      binding.roster_tier = r::EnemyTierV1::Ordinary;
    } else {
      binding.roster_entry_index = 0U;
      binding.resident_role = l::ResidentRoleV1::Echo;
      binding.roster_tier = r::EnemyTierV1::Echo;
      binding.doctrine = static_cast<std::uint8_t>(r::EnemyDoctrineV1::Pursuit);
    }
    binding.canonical_digest = population_binding_digest(binding);
  }
  result.receipt.canonical_size = static_cast<std::uint32_t>(sizeof(result.receipt));
  result.receipt.population_identity = 1U;
  result.receipt.population_state_digest = 2U;
  result.receipt.enemy_roster_digest = 4U;
  result.receipt.event_head = 9U;
  result.receipt.retained_bytes = static_cast<std::uint16_t>(sizeof(result));
  result.receipt.candidate_work_units = 8U;
  result.receipt.binding_count = 2U;
  result.receipt.canonical_digest = population_result_digest(result);
  return result;
}

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

SimulationConfig config() {
  return {.session_id = 77,
          .master_seed = UINT64_C(0x123456789abcdef0),
          .ruleset_generation = 1,
          .content_compatibility_generation = 1,
          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion};
}

Command command_for(std::uint64_t tick, std::uint64_t sequence,
                    ActionKind kind) {
  Command command;
  command.session_id = config().session_id;
  command.target_tick = tick;
  command.issuer_id = 0;
  command.issuer_sequence = sequence;
  command.kind = kind;
  command.actor_id = 0;
  command.ruleset_generation = config().ruleset_generation;
  command.content_compatibility_generation =
      config().content_compatibility_generation;
  command.tick_pipeline_version = config().tick_pipeline_version;
  return command;
}

Command transition_command(
    std::uint64_t tick, std::uint64_t sequence,
    const latticewake::sim::integration::D4TransitionPreview &preview) {
  auto command = command_for(tick, sequence, ActionKind::MovePositiveAxis0);
  expect(
      latticewake::sim::integration::write_transition_payload(preview, command),
      "test transition payload is well formed");
  return command;
}

bool same_snapshot(const latticewake::sim::ImmutableSnapshot &left,
                   const latticewake::sim::ImmutableSnapshot &right) {
  return left.tick == right.tick && left.actor0_axis0 == right.actor0_axis0 &&
         left.canonical_hash == right.canonical_hash &&
         left.dimension == right.dimension &&
         left.player_axes == right.player_axes &&
         left.ghost_axes == right.ghost_axes &&
         left.player_phase == right.player_phase &&
         left.ghost_vitality_milliunits == right.ghost_vitality_milliunits &&
         left.ghost_status_count == right.ghost_status_count &&
         left.combat_event_count == right.combat_event_count &&
         left.universe_ticks == right.universe_ticks &&
         left.proper_subticks == right.proper_subticks &&
         left.causal_event_count == right.causal_event_count &&
         left.last_causal_observation_tick ==
             right.last_causal_observation_tick;
}

void expect_round_trip_and_continuation(Simulation &source,
                                        std::string_view label) {
  CanonicalBaseState state;
  expect(source.export_base_state(state), label);
  Simulation restored(config());
  expect(restored.import_base_state(state) == BaseStateImportStatus::Imported &&
             same_snapshot(restored.snapshot(), source.snapshot()),
         "base-state import reproduces the complete observed head");
  CanonicalBaseState reexported;
  expect(restored.export_base_state(reexported) &&
             reexported.state_digest == state.state_digest &&
             reexported.canonical_hash == state.canonical_hash,
         "cold import re-exports the exact canonical state digest");
  for (std::size_t tick = 0; tick < 8; ++tick) {
    const auto left = source.advance_one_tick({});
    const auto right = restored.advance_one_tick({});
    expect(left.committed && right.committed &&
               left.canonical_hash == right.canonical_hash,
           "cold continuation preserves every subsequent hash");
  }
}

void test_seam_phase_round_trips() {
  Simulation at_source(config());
  const std::array move = {command_for(1, 1, ActionKind::MovePositiveAxis0)};
  expect(at_source.advance_one_tick(move).committed, "source reaches the seam");
  expect_round_trip_and_continuation(at_source, "AtNode base state exports");

  Simulation in_transit(config());
  expect(in_transit.advance_one_tick(move).committed,
         "transit fixture reaches the seam");
  const auto preview = in_transit.preview_d4_transition();
  const std::array transition = {transition_command(2, 2, preview)};
  expect(in_transit.advance_one_tick(transition).committed &&
             in_transit.snapshot().player_phase ==
                 latticewake::universe::ActorTransitState::Phase::InTransit,
         "fixture captures an in-flight seam state");
  expect_round_trip_and_continuation(in_transit,
                                     "InTransit base state exports");

  Simulation arrived(config());
  expect(arrived.advance_one_tick(move).committed,
         "arrival fixture reaches the seam");
  const std::array arrival_transition = {
      transition_command(2, 2, arrived.preview_d4_transition())};
  expect(arrived.advance_one_tick(arrival_transition).committed &&
             arrived.advance_one_tick({}).committed &&
             arrived.snapshot().player_phase ==
                 latticewake::universe::ActorTransitState::Phase::AtNode,
         "fixture captures the post-arrival state");
  expect_round_trip_and_continuation(arrived,
                                     "post-arrival base state exports");
}

void test_active_and_expired_bleeding_round_trip() {
  Simulation active(config());
  const std::array q = {command_for(1, 1, ActionKind::CombatProbe)};
  expect(active.advance_one_tick(q).committed &&
             active.snapshot().ghost_status_count == 1,
         "Q produces active proper-time bleeding");
  CanonicalBaseState active_state;
  expect(active.export_base_state(active_state),
         "active bleeding state exports");
  Simulation active_cold(config());
  expect(active_cold.import_base_state(active_state) ==
                 BaseStateImportStatus::Imported &&
             same_snapshot(active.snapshot(), active_cold.snapshot()),
         "active bleeding state imports exactly");
  for (std::size_t index = 0; index < 2; ++index) {
    const auto left = active.advance_one_tick({});
    const auto right = active_cold.advance_one_tick({});
    expect(left.committed && right.committed &&
               left.canonical_hash == right.canonical_hash,
           "restored bleeding advances through the same proper-time trail");
  }
  expect(active.snapshot().ghost_status_count == 0,
         "bleeding expires at the declared proper-time boundary");
  expect_round_trip_and_continuation(active,
                                     "expired bleeding base state exports");
}

void test_return_vow_base_image_round_trip_and_negatives() {
  Simulation source(config());
  const std::array move = {command_for(1U, 1U, ActionKind::MovePositiveAxis0)};
  expect(source.advance_one_tick(move).committed,
         "Return Vow persistence fixture reaches the forward seam");
  const std::array forward = {
      transition_command(2U, 2U, source.preview_d4_transition())};
  expect(source.advance_one_tick(forward).committed &&
             source.advance_one_tick({}).committed,
         "Return Vow persistence fixture settles the forward transit");
  const std::array returned = {
      transition_command(4U, 3U, source.preview_d4_transition())};
  expect(source.advance_one_tick(returned).committed &&
             source.advance_one_tick({}).committed,
         "Return Vow persistence fixture settles the exact inverse transit");

  CanonicalBaseState state{};
  expect(source.export_base_state(state) && state.version == 8U &&
             state.d4.return_vow.forward_settled &&
             state.d4.return_vow.return_settled &&
             state.d4.return_vow.forward_arrival_tick == 3U &&
             state.d4.return_vow.return_arrival_tick == 5U,
         "v8 base image preserves both Return Vow settlement ticks");
  expect_round_trip_and_continuation(
      source, "completed Return Vow base image cold-loads with its canonical hash");

  auto forged = state;
  forged.d4.return_vow.return_settled = false;
  forged.state_digest = latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(
      forged, BaseStateImportStatus::InvalidReturnVow,
      "return-settled false with a return tick rejects atomically");

  forged = state;
  forged.d4.return_vow.return_arrival_tick =
      forged.d4.return_vow.forward_arrival_tick;
  forged.state_digest = latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(
      forged, BaseStateImportStatus::InvalidReturnVow,
      "non-monotonic Return Vow arrival ticks reject atomically");

  forged = state;
  ++forged.d4.return_vow.folded_destination.axes[0];
  forged.state_digest = latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(
      forged, BaseStateImportStatus::InvalidReturnVow,
      "non-transform-derived Return Vow coordinate rejects atomically");
}

void test_age_independent_checkpoint_beyond_transcript_cap() {
  static_assert(sizeof(CanonicalBaseState) <= 256U * 1024U);
  Simulation source(config());
  for (std::uint64_t tick = 0; tick < 10000; ++tick) {
    expect(source.advance_one_tick({}).committed,
           "long-horizon empty tick commits");
  }
  expect(source.tick() == 10000, "long-horizon fixture reaches tick 10000");
  latticewake::sim::SimulationCheckpoint legacy;
  expect(!source.export_checkpoint(legacy),
         "legacy transcript checkpoint remains capped and separate");
  CanonicalBaseState state;
  expect(source.export_base_state(state) && state.canonical.tick == 10000,
         "base-state export is independent of campaign age");
  Simulation cold(config());
  expect(cold.import_base_state(state) == BaseStateImportStatus::Imported &&
             same_snapshot(source.snapshot(), cold.snapshot()),
         "tick-10000 state cold-loads exactly");
  for (std::size_t index = 0; index < 16; ++index) {
    const auto left = source.advance_one_tick({});
    const auto right = cold.advance_one_tick({});
    expect(left.committed && right.committed &&
               left.canonical_hash == right.canonical_hash,
           "long-horizon cold continuation remains deterministic");
  }
}

void expect_rejected_unchanged(const CanonicalBaseState &state,
                               BaseStateImportStatus expected,
                               std::string_view message) {
  Simulation target(config());
  const std::array sentinel = {
      command_for(1, 1, ActionKind::MoveNegativeAxis0)};
  expect(target.advance_one_tick(sentinel).committed,
         "negative-control target establishes a non-default head");
  CanonicalBaseState before;
  expect(target.export_base_state(before),
         "negative-control target exports before rejection");
  const auto status = target.import_base_state(state);
  CanonicalBaseState after;
  expect(status == expected && target.export_base_state(after) &&
             before.state_digest == after.state_digest &&
             before.canonical_hash == after.canonical_hash,
         message);
}

void test_corruption_cross_reference_and_hash_negatives() {
  Simulation source(config());
  const std::array q = {command_for(1, 1, ActionKind::CombatProbe)};
  expect(source.advance_one_tick(q).committed,
         "negative fixture admits combat and causality");
  CanonicalBaseState base;
  expect(source.export_base_state(base),
         "negative fixture exports canonical base state");

  auto forged = base;
  forged.state_digest ^= 1U;
  expect_rejected_unchanged(forged, BaseStateImportStatus::StateDigestMismatch,
                            "forged state digest rejects atomically");

  forged = base;
  forged.environment.schema_digest ^= 1U;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged,
                            BaseStateImportStatus::IncompatibleEnvironment,
                            "stale environment pin rejects atomically");

  forged = base;
  forged.random_domain_states[static_cast<std::size_t>(
      latticewake::sim::RandomDomain::Combat)] ^= 1U;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged,
                            BaseStateImportStatus::CanonicalHashMismatch,
                            "forged gameplay RNG rejects atomically");

  forged = base;
  ++forged.issuer_sequences[0];
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged, BaseStateImportStatus::InvalidIssuerState,
                            "forged issuer head rejects atomically");

  forged = base;
  forged.d4.transit[0].position.axes[4] = 1;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged, BaseStateImportStatus::InvalidTransit,
                            "dirty inactive axis rejects atomically");

  forged = base;
  ++forged.d4.player.generation;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged, BaseStateImportStatus::InvalidRoster,
                            "broken actor cross-reference rejects atomically");

  forged = base;
  ++forged.d4.combat.events[0].event_id;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged, BaseStateImportStatus::InvalidCombat,
                            "broken combat ID chain rejects atomically");

  forged = base;
  forged.d4.causal.events[1].observation_tick = base.canonical.tick + 1U;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged,
                            BaseStateImportStatus::InvalidTimeOrCausality,
                            "future causal observation rejects atomically");

  forged = base;
  ++forged.d4.roster.slots[base.d4.ghost.slot]
        .actor.statuses[0]
        .remaining_ticks;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged, BaseStateImportStatus::InvalidCombat,
                            "status/trail mismatch rejects atomically");

  forged = base;
  forged.d4.roster.identity_history[2] = {.universe_generation = 1,
                                          .spawn_serial = 99};
  forged.d4.roster.identity_history_count = 3;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(
      forged, BaseStateImportStatus::CanonicalHashMismatch,
      "valid retired identity history is covered by the runtime hash");

  forged = base;
  ++forged.d4.roster.slots[2].generation;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(
      forged, BaseStateImportStatus::CanonicalHashMismatch,
      "unused slot generation is covered by the runtime hash");

  forged = base;
  forged.canonical_hash ^= 1U;
  expect_rejected_unchanged(forged,
                            BaseStateImportStatus::CanonicalHashMismatch,
                            "forged canonical hash rejects atomically");

  forged = base;
  ++forged.version;
  forged.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(forged);
  expect_rejected_unchanged(forged, BaseStateImportStatus::UnsupportedVersion,
                            "unsupported state version rejects atomically");
}

void test_optional_population_admission_round_trip_and_negatives() {
  using PopulationStatus =
      latticewake::sim::integration::D4PopulationAdmissionImportStatus;
  Simulation source(config());
  CanonicalBaseState legacy{};
  expect(source.export_base_state(legacy) && !legacy.d4.population_admitted,
         "absent population admission exports the explicit legacy image");
  const auto before = source.snapshot();
  auto admission = population_admission();
  expect(source.import_d4_population_admission(admission) ==
             PopulationStatus::Imported,
         "sealed two-resident population admission joins the canonical D4 state");
  const auto after = source.snapshot();
  expect(after.tick == before.tick && after.player_axes == before.player_axes &&
             after.ghost_axes == before.ghost_axes &&
             after.ghost_vitality_milliunits == before.ghost_vitality_milliunits &&
             after.combat_event_count == before.combat_event_count &&
             after.canonical_hash != before.canonical_hash,
         "population provenance changes only the canonical witness, not combat or transit authority");

  CanonicalBaseState state{};
  expect(source.export_base_state(state) && state.version == 8U &&
             state.d4.population_admitted &&
             state.d4.population_admission.receipt.binding_count == 2U,
         "populated base image exports the compact receipt under v8");
  Simulation restored(config());
  expect(restored.import_base_state(state) == BaseStateImportStatus::Imported &&
             restored.canonical_hash() == source.canonical_hash(),
         "populated base image round-trips with the exact canonical hash");

  Simulation direct(config());
  const auto direct_hash = direct.canonical_hash();
  expect(direct.import_d4_population_admission(admission, true) ==
             PopulationStatus::Cancelled && direct.canonical_hash() == direct_hash,
         "cancelled population import leaves simulation authority unchanged");
  auto tampered = admission;
  tampered.bindings[1].resident_identity ^= 1U;
  expect(direct.import_d4_population_admission(tampered) ==
             PopulationStatus::InvalidAdmission && direct.canonical_hash() == direct_hash,
         "tampered sealed admission cannot mutate the restored authority");
  tampered.bindings[1].canonical_digest =
      population_binding_digest(tampered.bindings[1]);
  tampered.receipt.canonical_digest = population_result_digest(tampered);
  expect(direct.import_d4_population_admission(tampered) ==
             PopulationStatus::InvalidAdmission && direct.canonical_hash() == direct_hash,
         "redigested admission with a rebound resident identity still rejects");

  for (std::size_t tick = 0; tick < 4; ++tick) {
    const auto left = source.advance_one_tick({});
    const auto right = restored.advance_one_tick({});
    expect(left.committed && right.committed &&
               left.canonical_hash == right.canonical_hash,
           "population-admitted cold state continues deterministically");
  }

  auto rebound = state;
  rebound.d4.population_admission.bindings[1].actor_id =
      rebound.d4.population_admission.bindings[0].actor_id;
  rebound.d4.population_admission.bindings[1].canonical_digest =
      population_binding_digest(rebound.d4.population_admission.bindings[1]);
  rebound.d4.population_admission.receipt.canonical_digest =
      population_result_digest(rebound.d4.population_admission);
  rebound.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(rebound);
  expect_rejected_unchanged(rebound,
                            BaseStateImportStatus::InvalidPopulationAdmission,
                            "rebound actor/lane mapping rejects before publication");

  const std::array movement = {
      command_for(5U, 1U, ActionKind::MovePositiveAxis0)};
  expect(source.advance_one_tick(movement).committed,
         "population-bound source advances transit and issuer heads");
  CanonicalBaseState advanced{};
  expect(source.export_base_state(advanced) &&
             advanced.d4.transit[0].state_head > 1U &&
             advanced.issuer_sequences[0] == 1U,
         "advanced population image exposes live heads beyond sealed genesis");

  auto alternate_origin = advanced;
  alternate_origin.d4.population_admission.bindings[0].transit_state_head =
      advanced.d4.transit[0].state_head;
  alternate_origin.d4.population_admission.bindings[0].canonical_digest =
      population_binding_digest(
          alternate_origin.d4.population_admission.bindings[0]);
  alternate_origin.d4.population_admission.receipt.canonical_digest =
      population_result_digest(alternate_origin.d4.population_admission);
  alternate_origin.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(alternate_origin);
  expect_rejected_unchanged(
      alternate_origin, BaseStateImportStatus::InvalidPopulationAdmission,
      "redigested live transit head cannot replace the sealed admission genesis");

  alternate_origin = advanced;
  alternate_origin.d4.population_admission.bindings[0].issuer_sequence_head =
      advanced.issuer_sequences[0];
  alternate_origin.d4.population_admission.bindings[0].canonical_digest =
      population_binding_digest(
          alternate_origin.d4.population_admission.bindings[0]);
  alternate_origin.d4.population_admission.receipt.canonical_digest =
      population_result_digest(alternate_origin.d4.population_admission);
  alternate_origin.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(alternate_origin);
  expect_rejected_unchanged(
      alternate_origin, BaseStateImportStatus::InvalidPopulationAdmission,
      "redigested live issuer head cannot replace the sealed admission genesis");
}

void test_resident_profile_v8_is_schema_bound_and_fail_closed() {
  Simulation legacy(config());
  CanonicalBaseState legacy_state{};
  expect(legacy.export_base_state(legacy_state) &&
             legacy_state.version == latticewake::sim::checkpoint::kCanonicalBaseStateLegacyPairVersion &&
             legacy_state.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair &&
             legacy_state.issuer_sequences[4] == 0U &&
             legacy_state.issuer_sequences[7] == 0U,
         "v8 LegacyPair exports the explicit profile and zero reserved issuer tail");

  auto mixed_config = config();
  mixed_config.resident_profile = latticewake::sim::D4ResidentProfile::MixedSeven;
  Simulation mixed(mixed_config);
  CanonicalBaseState mixed_state{};
  expect(mixed.canonical_hash() == 0U && !mixed.export_base_state(mixed_state) &&
             !mixed.advance_one_tick({}).committed,
         "MixedSeven remains fail-closed until its explicit seven-lane bootstrap is admitted");

  auto hidden_tail = legacy_state;
  hidden_tail.issuer_sequences[4] = 1U;
  hidden_tail.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(hidden_tail);
  expect_rejected_unchanged(hidden_tail, BaseStateImportStatus::InvalidIssuerState,
                            "redigested reserved issuer tail rejects before publication");

  for (const std::uint8_t raw : {std::uint8_t{0}, std::uint8_t{3},
                                 std::uint8_t{255}}) {
    auto invalid_config = config();
    invalid_config.resident_profile =
        static_cast<latticewake::sim::D4ResidentProfile>(raw);
    Simulation invalid(invalid_config);
    CanonicalBaseState base{};
    latticewake::sim::SimulationCheckpoint checkpoint{};
    expect(invalid.canonical_hash() == 0U && !invalid.export_base_state(base) &&
               !invalid.export_checkpoint(checkpoint) &&
               !invalid.advance_one_tick({}).committed,
           "invalid resident profile cannot launder a hash, base state, checkpoint, or tick");
  }
}

} // namespace

int main() {
  test_seam_phase_round_trips();
  test_active_and_expired_bleeding_round_trip();
  test_return_vow_base_image_round_trip_and_negatives();
  test_age_independent_checkpoint_beyond_transcript_cap();
  test_corruption_cross_reference_and_hash_negatives();
  test_optional_population_admission_round_trip_and_negatives();
  test_resident_profile_v8_is_schema_bound_and_fail_closed();
  if (failures == 0) {
    std::cout << "canonical base-state focused tests passed\n";
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
