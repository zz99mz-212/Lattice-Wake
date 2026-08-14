#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <span>
#include <string_view>
#include <vector>

#include "persistence/artifact.hpp"
#include "persistence/replay_player/replay_player_v1.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/climate/climate_manifest.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace allocation_fault {
std::ptrdiff_t fail_after = -1;
}

[[gnu::noinline]] void* operator new(std::size_t size) {
  if (allocation_fault::fail_after == 0) throw std::bad_alloc();
  if (allocation_fault::fail_after > 0) --allocation_fault::fail_after;
  if (void* pointer = std::malloc(size)) return pointer;
  throw std::bad_alloc();
}

[[gnu::noinline]] void* operator new[](std::size_t size) {
  return ::operator new(size);
}

[[gnu::noinline]] void* operator new(std::size_t size,
                                     const std::nothrow_t&) noexcept {
  if (allocation_fault::fail_after == 0) return nullptr;
  if (allocation_fault::fail_after > 0) --allocation_fault::fail_after;
  return std::malloc(size);
}

[[gnu::noinline]] void* operator new[](std::size_t size,
                                       const std::nothrow_t& tag) noexcept {
  return ::operator new(size, tag);
}

[[gnu::noinline]] void operator delete(void* pointer) noexcept {
  std::free(pointer);
}

[[gnu::noinline]] void operator delete[](void* pointer) noexcept {
  std::free(pointer);
}

[[gnu::noinline]] void operator delete(void* pointer, std::size_t) noexcept {
  std::free(pointer);
}

[[gnu::noinline]] void operator delete[](void* pointer,
                                         std::size_t) noexcept {
  std::free(pointer);
}

namespace {

using latticewake::persistence::ArtifactError;
using latticewake::persistence::ArtifactStreamParser;
using latticewake::persistence::CrashJournal;
using latticewake::persistence::DiagnosticRecord;
using latticewake::persistence::HashCheckpoint;
using latticewake::persistence::Replay;
using latticewake::persistence::ReplayTick;
using latticewake::persistence::ObservedSnapshot;
using latticewake::persistence::ResumableSave;
using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
namespace climate = latticewake::universe::climate;
namespace catalog = latticewake::content::catalog;
namespace progression = latticewake::sim::progression;
namespace worldgen = latticewake::universe::worldgen;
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

template <typename Encoder>
void expect_encoder_allocation_atomic(Encoder encoder, std::string_view name) {
  bool eventually_succeeds = false;
  for (std::ptrdiff_t failure_index = 0; failure_index < 128; ++failure_index) {
    const std::vector<std::byte> sentinel = {std::byte{0xa5}, std::byte{0x5a}};
    std::vector<std::byte> output = sentinel;
    allocation_fault::fail_after = failure_index;
    ArtifactError result = ArtifactError::None;
    try {
      result = encoder(output);
    } catch (const std::bad_alloc&) {
      allocation_fault::fail_after = -1;
      expect(false, name);
      return;
    }
    allocation_fault::fail_after = -1;
    if (result == ArtifactError::None) {
      expect(output != sentinel, name);
      eventually_succeeds = true;
      break;
    }
    expect(result == ArtifactError::AllocationFailure && output == sentinel, name);
  }
  expect(eventually_succeeds, name);
}

SimulationConfig config() {
  return SimulationConfig{
      .session_id = 91,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = latticewake::sim::kTickPipelineVersion,
  };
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

// A sealed, source-independent v9 fixture. The assembler treats the binding
// as an already admitted typed authoring result; no historical content bytes
// or reader scratch leak into persistence/replay tests.
latticewake::persistence::ReplayMixedSevenBootstrapV1 mixed_bootstrap_fixture() {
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

  latticewake::sim::integration::D4Environment environment(1U, {});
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
          latticewake::sim::integration::kD4PlayerNode);
      if (player_node != nullptr) {
        for (std::size_t axis = 0U; axis < initial.coordinate.axes.size(); ++axis)
          initial.coordinate.axes[axis] = player_node->coordinate.axes[axis];
      }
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
    actor.generation.morphology = morphology; actor.generation.support_medium = mixed_medium(morphology);
    actor.generation.culture_receipt_id = 1800U + lane;
    actor.generation.faction = {request.heads.resident.content_catalog_head, 1900U + lane, 2000U + lane};
    actor.generation.role_receipt_id = 2100U + lane;
    actor.generation.ethical_disposition_receipt_id = 2200U + lane;
  }
  for (std::size_t component = 0U; component < request.boss_components.size(); ++component) {
    auto& boss = request.boss_components[component]; const auto& entry = binding.lanes[5U + component];
    boss.component_identity = entry.content_identity; boss.faction_identity = entry.faction_identity;
    boss.faction_doctrine_identity = entry.faction_doctrine_identity;
    boss.stable_identity = 2300U + component; boss.faction_binding_identity = 2400U + component;
    boss.parent_identity = request.boss_parent_identity; boss.phase_head = 2500U;
    boss.phase_generation = 1U; boss.active = 1U;
  }
  latticewake::persistence::ReplayMixedSevenBootstrapV1 result{};
  expect(mixed_bootstrap::assemble_mixed_seven_bootstrap_v1(
             request, result.proposal, result.receipt).status ==
             mixed_bootstrap::MixedSevenBootstrapStatusV1::Ready,
         "fixture seals a valid MixedSeven bootstrap");
  return result;
}

void population_mix(std::uint64_t& hash, std::uint64_t value) {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    hash ^= static_cast<std::uint8_t>(value >> shift);
    hash *= UINT64_C(1099511628211);
  }
}

void binding_mix_u8(std::uint64_t& hash, std::uint8_t value) {
  hash = (hash ^ value) * UINT64_C(1099511628211);
}

void binding_mix_u16(std::uint64_t& hash, std::uint16_t value) {
  binding_mix_u8(hash, static_cast<std::uint8_t>(value));
  binding_mix_u8(hash, static_cast<std::uint8_t>(value >> 8U));
}

void binding_mix_u32(std::uint64_t& hash, std::uint32_t value) {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    binding_mix_u8(hash, static_cast<std::uint8_t>(value >> shift));
}

void binding_mix_u64(std::uint64_t& hash, std::uint64_t value) {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    binding_mix_u8(hash, static_cast<std::uint8_t>(value >> shift));
}

std::uint64_t v10_image_roster_digest(
    const latticewake::sim::checkpoint::D4ResidentBindingImageV10& binding,
    const latticewake::sim::checkpoint::ActorRosterImage& roster) {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  binding_mix_u64(hash, roster.content_generation);
  binding_mix_u64(hash, static_cast<std::uint64_t>(roster.active_count));
  for (std::size_t lane = 0U; lane < binding.active_lane_count; ++lane) {
    const auto& actor = roster.slots[binding.lanes[lane].actor.slot].actor;
    binding_mix_u32(hash, actor.id.slot);
    binding_mix_u32(hash, actor.id.generation);
    binding_mix_u64(hash, actor.identity.universe_generation);
    binding_mix_u64(hash, actor.identity.spawn_serial);
    binding_mix_u64(hash, actor.content_generation);
    binding_mix_u8(hash,
                   static_cast<std::uint8_t>(actor.archetype.classification));
    binding_mix_u32(hash, actor.archetype.stable_id);
    binding_mix_u64(hash, actor.archetype.generation);
    binding_mix_u8(hash, static_cast<std::uint8_t>(actor.team));
  }
  return hash;
}

void reseal_v10_binding_receipt(
    latticewake::sim::state::mixed_resident::D4ResidentBindingReceiptV2&
        receipt) {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  binding_mix_u32(hash, receipt.version);
  binding_mix_u32(hash, 0U);
  binding_mix_u8(hash, static_cast<std::uint8_t>(receipt.status));
  for (const auto value : receipt.reserved) binding_mix_u8(hash, value);
  binding_mix_u64(hash, receipt.binding_digest);
  binding_mix_u64(hash, receipt.roster_digest);
  binding_mix_u16(hash, receipt.work_units);
  for (const auto value : receipt.reserved1) binding_mix_u8(hash, value);
  receipt.canonical_size = 40U;
  receipt.canonical_digest = hash;
}

std::uint64_t population_binding_digest(
    const latticewake::sim::actors::population::D4PopulationResidentBindingV1& value) {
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
    const latticewake::sim::actors::population::D4PopulationAdmissionResultV1& value) {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  for (const auto& binding : value.bindings) population_mix(hash, binding.canonical_digest);
  const auto& receipt = value.receipt;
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
population_admission_fixture() {
  namespace p = latticewake::sim::actors::population;
  namespace l = latticewake::actors::population;
  namespace r = latticewake::sim::encounter::generation;
  p::D4PopulationAdmissionResultV1 result{};
  for (std::size_t lane = 0; lane < result.bindings.size(); ++lane) {
    auto& binding = result.bindings[lane];
    binding.canonical_size = static_cast<std::uint32_t>(sizeof(binding));
    binding.population_identity = 1U; binding.population_state_digest = 2U;
    binding.enemy_roster_identity = 3U; binding.enemy_roster_digest = 4U;
    binding.resident_identity = lane + 1U; binding.law_generation_head = 5U;
    binding.habitat_receipt_id = 6U; binding.faction_receipt_id = 7U;
    binding.doctrine_receipt_id = 8U; binding.event_head = 9U;
    binding.lifecycle_proper_time = 10U; binding.transit_state_head = 1U;
    binding.stable_actor_identity = {.universe_generation = 1U, .spawn_serial = lane + 1U};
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
  result.receipt.population_identity = 1U; result.receipt.population_state_digest = 2U;
  result.receipt.enemy_roster_digest = 4U; result.receipt.event_head = 9U;
  result.receipt.retained_bytes = static_cast<std::uint16_t>(sizeof(result));
  result.receipt.candidate_work_units = 8U; result.receipt.binding_count = 2U;
  result.receipt.canonical_digest = population_result_digest(result);
  return result;
}

catalog::Catalog campaign_catalog() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) ==
             catalog::AdmissionStatus::Valid,
         "campaign persistence catalog admits");
  return result;
}

latticewake::sim::D4ContentSetup campaign_content_setup(
    const catalog::Catalog& value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(value, bytes) == catalog::AdmissionStatus::Valid,
         "campaign persistence catalog canonicalizes");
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

CampaignWorldgenEvidence campaign_worldgen(const catalog::Catalog& content) {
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
         "campaign persistence worldgen evidence admits");
  return result;
}

// Persistence must not depend on a catalog loader pointer.  This mirrors the
// admitted plain D4 setup image that bootstrap supplies, while keeping the
// fixture's durable catalog identity intentionally local to this test.
SimulationConfig content_config() {
  SimulationConfig value = config();
  value.content_setup = {
      .contract_version = latticewake::sim::kD4ContentSetupContractVersion,
      .catalog_digest = UINT64_C(0x64f2bb8081069a25),
      .content_generation = 1U,
      .canonical_bytes = 10109U,
      .active_controls = {{
          {.control = latticewake::sim::D4ContentControl::Q,
           .action = ActionKind::TargetedQStrike,
           .content_entry = 17U},
          {.control = latticewake::sim::D4ContentControl::W,
           .action = ActionKind::RoutePulse,
           .content_entry = 18U},
          {.control = latticewake::sim::D4ContentControl::D,
           .action = ActionKind::CausalBandage,
           .content_entry = 19U},
      }}};
  return value;
}

constexpr std::uint64_t climate_unit(climate::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

climate::ClimateManifest persistence_climate_manifest(
    std::uint32_t maximum_events = 1U) {
  climate::ClimateManifestSpec spec{
      .schema_version = climate::kClimateManifestSchemaVersionV2,
      .manifest_id = 1,
      .generation = 1,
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
                   .mode = climate::SeasonalMode::Cyclic,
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
                          .maximum_active_events = maximum_events,
                          .maximum_event_duration_ticks = 10,
                          .maximum_topology_zone_bindings = 3}};
  spec.calendar.seasons[0] = {.season_id = 1, .start_phase_numerator = 0};
  spec.forcings[0] = {.forcing_id = 2,
                      .kind = climate::ForcingKind::LocalWeatherSource,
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
                       climate::EnvironmentalMedium::Atmosphere),
                   .hazard_budget_units = 10};
  auto& type = spec.event_types[0];
  type = {.event_type_id = 3,
          .family = climate::WeatherFamily::Precipitation,
          .severity = climate::HazardSeverity::Harmful,
          .cause_forcing_id = 2,
          .minimum_warning_lead_ticks = 2,
          .shelter_rule_id = 4,
          .counterplay_rule_id = 5,
          .recovery_route_rule_id = 6,
          .effect_count = 1,
          .cue_count = 3,
          .zone_id = 20,
          .required_route_rule_id = 7,
          .required_route_target_kind = climate::TopologyTargetKind::Edge,
          .required_route_target_id = 10,
          .shelter_target_kind = climate::TopologyTargetKind::Node,
          .shelter_target_id = 1,
          .recovery_route_target_kind = climate::TopologyTargetKind::Edge,
          .recovery_route_target_id = 11};
  type.effects[0] = {.kind = climate::WeatherEffectKind::TopologyRouteCost,
                     .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                     .minimum_value = 1,
                     .maximum_value = 1,
                     .disclosed_to_player = true,
                     .target_scope = climate::EffectTargetScope::TopologyEdge,
                     .combination_law = climate::EffectCombinationLaw::AddChecked,
                     .target_id = 10,
                     .aggregate_minimum_value = 0,
                     .aggregate_maximum_value = 10};
  type.cues[0] = {.kind = climate::AccessibilityCueKind::Pattern, .cue_id = 1};
  type.cues[1] = {.kind = climate::AccessibilityCueKind::Text, .cue_id = 2};
  type.cues[2] = {.kind = climate::AccessibilityCueKind::Audio, .cue_id = 3};
  spec.topology_bindings[0] = {.target_kind = climate::TopologyTargetKind::Node,
                               .target_id = 1,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 4,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::Shelter),
                               .preserved_during_weather = true};
  spec.topology_bindings[1] = {.target_kind = climate::TopologyTargetKind::Edge,
                               .target_id = 10,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 7,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::RequiredRoute),
                               .preserved_during_weather = true};
  spec.topology_bindings[2] = {.target_kind = climate::TopologyTargetKind::Edge,
                               .target_id = 11,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 6,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::RecoveryRoute),
                               .preserved_during_weather = true};
  const auto built = climate::make_climate_manifest(spec);
  expect(built.status == climate::ManifestStatus::Valid && built.manifest.has_value(),
         "persistence climate fixture manifest admits");
  return *built.manifest;
}

climate::WeatherEvent persistence_climate_event(
    const climate::ClimateManifest& manifest) {
  return {.event_id = 1,
          .manifest_id = manifest.manifest_id,
          .manifest_generation = manifest.generation,
          .manifest_digest = manifest.canonical_digest,
          .universe_id = manifest.universe_id,
          .world_id = manifest.world_id,
          .world_head = manifest.world_head,
          .law_head = manifest.universe_law_head,
          .topology_head = manifest.topology_head,
          .event_type_id = 3,
          .cause_forcing_id = 2,
          .season_id = 1,
          .zone_id = 20,
          .start_universe_tick = 3,
          .end_universe_tick = 5,
          .update_cadence_ticks = 1,
          .forecast = {.model_id = manifest.forecast_model_id,
                       .issued_universe_tick = 1,
                       .earliest_start_tick = 3,
                       .latest_start_tick = 3,
                       .confidence_basis_points = 9000},
          .effect_count = 1,
          .effects = {{{.kind = climate::WeatherEffectKind::TopologyRouteCost,
                        .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                        .value = 1}}},
          .manifest_schema_version = manifest.schema_version};
}

SimulationConfig climate_config(const climate::ClimateManifest& manifest,
                                std::span<const climate::WeatherEvent> events) {
  SimulationConfig value = config();
  value.climate_setup = {.manifest = &manifest,
                         .proposal = {.manifest_digest = manifest.canonical_digest,
                                      .input_digest = 6,
                                      .output_digest = 7,
                                      .universe_tick = 1,
                                      .deterministic_seed = 8,
                                      .scalar_cpu_fallback_complete = true,
                                      .emitted_events = events}};
  return value;
}

std::shared_ptr<const latticewake::persistence::ResumableClimateSetup> climate_setup_image(
    const climate::ClimateManifest& manifest,
    std::span<const climate::WeatherEvent> events) {
  auto image = std::make_shared<latticewake::persistence::ResumableClimateSetup>();
  image->manifest = {.schema_version = manifest.schema_version,
                    .manifest_id = manifest.manifest_id,
                    .generation = manifest.generation,
                    .universe_id = manifest.universe_id,
                    .world_id = manifest.world_id,
                    .world_head = manifest.world_head,
                    .universe_law_head = manifest.universe_law_head,
                    .celestial_solution_head = manifest.celestial_solution_head,
                    .topology_head = manifest.topology_head,
                    .material_head = manifest.material_head,
                    .field_head = manifest.field_head,
                    .weather_grammar_id = manifest.weather_grammar_id,
                    .forecast_model_id = manifest.forecast_model_id,
                    .cpu_fallback_id = manifest.cpu_fallback_id,
                    .calendar = manifest.calendar,
                    .forcing_count = manifest.forcing_count,
                    .forcings = manifest.forcings,
                    .zone_count = manifest.zone_count,
                    .zones = manifest.zones,
                    .event_type_count = manifest.event_type_count,
                    .event_types = manifest.event_types,
                    .topology_binding_count = manifest.topology_binding_count,
                    .topology_bindings = manifest.topology_bindings,
                    .resident_budget = manifest.resident_budget};
  image->manifest_digest = manifest.canonical_digest;
  image->input_digest = 6;
  image->output_digest = 7;
  image->universe_tick = 1;
  image->deterministic_seed = 8;
  image->scalar_cpu_fallback_complete = true;
  image->emitted_event_count = events.size();
  for (std::size_t index = 0; index < events.size(); ++index)
    image->emitted_events[index] = events[index];
  return image;
}

std::shared_ptr<const latticewake::persistence::ResumableClimateSetup>
resumable_climate_setup_image(
    const latticewake::sim::D4ResumableClimateSetupImage& source) {
  auto image = std::make_shared<latticewake::persistence::ResumableClimateSetup>();
  image->manifest = source.manifest;
  image->evolution_contract_version = source.evolution_contract_version;
  image->manifest_digest = source.manifest_digest;
  image->input_digest = source.input_digest;
  image->output_digest = source.output_digest;
  image->universe_tick = source.universe_tick;
  image->deterministic_seed = source.deterministic_seed;
  image->scalar_cpu_fallback_complete = source.scalar_cpu_fallback_complete;
  image->emitted_event_count = source.emitted_event_count;
  image->emitted_events = source.emitted_events;
  return image;
}

Command command_for(std::uint64_t tick, std::uint64_t sequence, ActionKind kind) {
  Command command;
  command.session_id = 91;
  command.target_tick = tick;
  command.issuer_id = 0;
  command.issuer_sequence = sequence;
  command.kind = kind;
  command.actor_id = 0;
  command.tick_pipeline_version = latticewake::sim::kTickPipelineVersion;
  return command;
}

Command transition_command(std::uint64_t tick, std::uint64_t sequence,
                           const latticewake::sim::integration::D4TransitionPreview& preview) {
  Command command = command_for(tick, sequence, ActionKind::MovePositiveAxis0);
  expect(latticewake::sim::integration::write_transition_payload(preview, command),
         "checkpoint test writes a legal seam receipt");
  return command;
}

Command objective_command(
    std::uint64_t tick, std::uint32_t issuer, std::uint64_t sequence,
    ActionKind kind,
    const latticewake::sim::checkpoint::D4EncounterImage& encounter) {
  Command command = command_for(tick, sequence, kind);
  command.issuer_id = issuer;
  command.actor_id = issuer;
  latticewake::sim::encode_action_payload(
      command, latticewake::sim::ObjectivePayload{
                   .objective_id = encounter.objective_id,
                   .objective_head = encounter.objective_head});
  return command;
}

void write_u16(std::vector<std::byte>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::byte>(value));
  bytes.push_back(static_cast<std::byte>(value >> 8U));
}

void write_u32(std::vector<std::byte>& bytes, std::uint32_t value) {
  for (unsigned shift = 0; shift < 32U; shift += 8U) {
    bytes.push_back(static_cast<std::byte>(value >> shift));
  }
}

void write_u64(std::vector<std::byte>& bytes, std::uint64_t value) {
  for (unsigned shift = 0; shift < 64U; shift += 8U)
    bytes.push_back(static_cast<std::byte>(value >> shift));
}

void replace_u32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    const unsigned shift = static_cast<unsigned>(index * 8U);
    bytes[offset + index] = static_cast<std::byte>(value >> shift);
  }
}

void replace_u16(std::vector<std::byte>& bytes, std::size_t offset, std::uint16_t value) {
  bytes[offset] = static_cast<std::byte>(value);
  bytes[offset + 1U] = static_cast<std::byte>(value >> 8U);
}

void replace_u64(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value) {
  for (std::size_t index = 0; index < 8; ++index) {
    const unsigned shift = static_cast<unsigned>(index * 8U);
    bytes[offset + index] = static_cast<std::byte>(value >> shift);
  }
}

std::uint64_t payload_checksum(std::span<const std::byte> bytes) {
  std::uint64_t value = 14695981039346656037ULL;
  for (const std::byte byte : bytes) {
    value ^= std::to_integer<std::uint8_t>(byte);
    value *= 1099511628211ULL;
  }
  return value;
}

std::uint32_t read_u32(std::span<const std::byte> bytes, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) {
    value |= std::to_integer<std::uint32_t>(bytes[offset + index]) <<
             static_cast<unsigned>(index * 8U);
  }
  return value;
}

// The v1 bootstrap was a frozen x86_64 little-endian object image.  This test
// fixture reconstructs that historical byte map solely from the v2 declared
// fields; it never copies a native object representation.  The inserted zero
// spans are the former ABI spacers and are intentionally rejected if changed.
std::vector<std::byte> bootstrap_v1_from_v2_payload(
    std::span<const std::byte> v2_payload) {
  expect(v2_payload.size() ==
             latticewake::persistence::kReplayMixedSevenBootstrapBytesV2,
         "v2 bootstrap fixture starts at the declared field size");
  struct Spacer { std::size_t offset; std::size_t bytes; };
  std::array<Spacer, 37U> spacers{};
  std::size_t count = 0U;
  const auto add = [&](std::size_t offset, std::size_t bytes) {
    spacers[count++] = {offset, bytes};
  };
  std::size_t cursor = 0U;
  cursor += 4U; add(cursor, 4U);              // proposal alignment
  cursor += 64U + 8U;                         // heads + seed
  for (std::size_t lane = 0U; lane < 7U; ++lane) {
    cursor += 22U; add(cursor, 2U);            // StringIdentity tail
    cursor += 24U;
  }
  for (std::size_t actor = 0U; actor < 5U; ++actor) {
    cursor += 84U; add(cursor, 4U);            // manifest u64 alignment
    cursor += 32U + 10U; add(cursor, 2U);      // dimensional access tail
    cursor += 384U + 8U + 16U + 16U; add(cursor, 4U); // reserved1 alignment
    cursor += 32U + 56U + 86U; add(cursor, 2U); // generation receipt tail
  }
  cursor += 104U;
  for (std::size_t lane = 0U; lane < 8U; ++lane) {
    cursor += 180U; add(cursor, 4U);           // resident lane tail
  }
  cursor += 48U + 4U; add(cursor, 4U);         // proposal tail
  cursor += 64U;                               // bootstrap receipt
  expect(cursor == v2_payload.size() && count == spacers.size(),
         "v1 fixture spacer map consumes every v2 bootstrap field");

  std::vector<std::byte> output;
  output.reserve(latticewake::persistence::kReplayMixedSevenBootstrapLegacyBytesV1);
  std::size_t input_offset = 0U;
  for (const auto spacer : spacers) {
    output.insert(output.end(), v2_payload.begin() + static_cast<std::ptrdiff_t>(input_offset),
                  v2_payload.begin() + static_cast<std::ptrdiff_t>(spacer.offset));
    output.insert(output.end(), spacer.bytes, std::byte{0});
    input_offset = spacer.offset;
  }
  output.insert(output.end(), v2_payload.begin() + static_cast<std::ptrdiff_t>(input_offset),
                v2_payload.end());
  expect(output.size() ==
             latticewake::persistence::kReplayMixedSevenBootstrapLegacyBytesV1,
         "v1 fixture has the frozen historical byte size");
  return output;
}

// This is deliberately test-only evidence for the producer that existed
// before the v2 codec. Production never serializes native object bytes.
void zero_historical_legacy_bootstrap_spacers(std::span<std::byte> bytes) {
  expect(bytes.size() == latticewake::persistence::kReplayMixedSevenBootstrapLegacyBytesV1,
         "legacy spacer canonicalizer receives the complete v1 image");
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
         "legacy spacer canonicalizer covers exactly the frozen v1 layout");
}

std::vector<std::byte> authentic_legacy_bootstrap_v1_payload(
    const latticewake::persistence::ReplayMixedSevenBootstrapV1& bootstrap) {
  expect(sizeof(bootstrap.proposal) + sizeof(bootstrap.receipt) ==
             latticewake::persistence::kReplayMixedSevenBootstrapLegacyBytesV1,
         "historical bootstrap producer has the frozen v1 object extent");
  std::vector<std::byte> output(
      latticewake::persistence::kReplayMixedSevenBootstrapLegacyBytesV1);
  std::memcpy(output.data(), &bootstrap.proposal, sizeof(bootstrap.proposal));
  std::memcpy(output.data() + sizeof(bootstrap.proposal), &bootstrap.receipt,
              sizeof(bootstrap.receipt));
  // The historical encoder copied these unowned ABI spacer bytes too. Their
  // values were never a contract. Canonicalize them to the only v1 values
  // accepted by the replacement decoder before freezing this valid fixture.
  zero_historical_legacy_bootstrap_spacers(output);
  return output;
}

std::size_t population_admission_flag_offset(std::span<const std::byte> artifact) {
  const std::size_t state = latticewake::persistence::kArtifactHeaderBytes + 12U;
  std::size_t offset = state + 4U + 37U + 32U + 149U + 68U;
  const auto take_u32 = [&]() {
    const std::uint32_t value = read_u32(artifact, offset);
    offset += 4U;
    return value;
  };
  offset += static_cast<std::size_t>(take_u32()) * 8U;
  offset += static_cast<std::size_t>(take_u32()) * 8U;
  offset += 8U;
  const std::uint32_t slots = take_u32();
  const std::uint32_t history = take_u32();
  static_cast<void>(take_u32());
  for (std::uint32_t index = 0; index < slots; ++index) {
    offset += 4U;
    const std::uint8_t occupied = std::to_integer<std::uint8_t>(artifact[offset++]);
    if (occupied == 0U) continue;
    offset += 78U;
    const std::uint32_t inventory = take_u32();
    offset += static_cast<std::size_t>(inventory) * 12U;
    const std::uint32_t statuses = take_u32();
    offset += static_cast<std::size_t>(statuses) * 10U + 1U;
  }
  offset += static_cast<std::size_t>(history) * 16U;
  return offset + 16U;
}

void append_chunk(std::vector<std::byte>& artifact, std::uint32_t type, std::uint16_t flags,
                  std::span<const std::byte> payload,
                  std::uint16_t version = 1U) {
  write_u32(artifact, type);
  write_u16(artifact, flags);
  write_u16(artifact, version);
  write_u32(artifact, static_cast<std::uint32_t>(payload.size()));
  artifact.insert(artifact.end(), payload.begin(), payload.end());
  const std::size_t payload_size = artifact.size() - latticewake::persistence::kArtifactHeaderBytes;
  replace_u32(artifact, 24, static_cast<std::uint32_t>(payload_size));
  replace_u64(artifact, 28, payload_checksum(std::span(artifact).subspan(latticewake::persistence::kArtifactHeaderBytes)));
}

std::vector<std::byte> legacy_v1_artifact(
    const latticewake::sim::SimulationCheckpoint& checkpoint) {
  std::vector<std::byte> artifact;
  artifact.insert(artifact.end(), {std::byte{'L'}, std::byte{'W'},
                                   std::byte{'R'}, std::byte{'S'}});
  write_u16(artifact, latticewake::persistence::kArtifactFormatVersion);
  write_u16(artifact, static_cast<std::uint16_t>(
                          latticewake::persistence::ArtifactKind::ResumableSave));
  write_u32(artifact, latticewake::persistence::kLittleEndianMarker);
  write_u16(artifact, static_cast<std::uint16_t>(
                          latticewake::persistence::kArtifactHeaderBytes));
  write_u16(artifact, 0U);
  write_u32(artifact, latticewake::sim::kCanonicalHashEncodingVersion);
  write_u32(artifact, latticewake::sim::kTickRateHz);
  write_u32(artifact, 0U);
  write_u64(artifact, 0U);
  const std::array identity = {
      UINT64_C(1), UINT64_C(1), UINT64_C(1), UINT64_C(1),
      checkpoint.configuration.ruleset_generation,
      checkpoint.configuration.content_compatibility_generation,
      UINT64_C(1), checkpoint.configuration.master_seed,
      UINT64_C(1), UINT64_C(1), UINT64_C(1), UINT64_C(1), UINT64_C(1),
      UINT64_C(1), UINT64_C(1), UINT64_C(1), UINT64_C(1), UINT64_C(1),
  };
  for (const auto value : identity) write_u64(artifact, value);

  std::vector<std::byte> metadata;
  write_u64(metadata, checkpoint.configuration.session_id);
  write_u64(metadata, checkpoint.configuration.master_seed);
  write_u64(metadata, checkpoint.configuration.ruleset_generation);
  write_u64(metadata,
            checkpoint.configuration.content_compatibility_generation);
  write_u32(metadata, checkpoint.configuration.tick_pipeline_version);
  write_u32(metadata, checkpoint.version);
  write_u64(metadata, checkpoint.canonical.tick);
  write_u64(metadata, checkpoint.canonical.session_id);
  write_u64(metadata, checkpoint.canonical.ruleset_generation);
  write_u64(metadata, checkpoint.canonical.content_compatibility_generation);
  write_u32(metadata, checkpoint.canonical.tick_pipeline_version);
  write_u64(metadata,
            static_cast<std::uint64_t>(checkpoint.canonical.actor0_axis0));
  write_u64(metadata, checkpoint.canonical.combat_entropy);
  write_u64(metadata, checkpoint.canonical.accepted_command_count);
  write_u64(metadata, checkpoint.canonical.last_issuer_sequence);
  for (const auto value : checkpoint.random_domain_states)
    write_u64(metadata, value);
  for (std::size_t lane = 0; lane < 4U; ++lane)
    write_u64(metadata, checkpoint.issuer_sequences[lane]);
  write_u64(metadata, checkpoint.canonical_hash);
  write_u32(metadata,
            static_cast<std::uint32_t>(checkpoint.admitted_ticks.size()));
  append_chunk(artifact, static_cast<std::uint32_t>(
                             latticewake::persistence::ChunkType::SaveMetadata),
               latticewake::persistence::kChunkFlagCritical, metadata);
  for (const auto& tick : checkpoint.admitted_ticks) {
    // This retained compatibility fixture intentionally uses empty ticks, so
    // the read-only v1 path is exercised without recreating a v1 writer API.
    std::vector<std::byte> transcript;
    write_u64(transcript, tick.tick);
    write_u32(transcript, static_cast<std::uint32_t>(tick.command_count));
    expect(tick.command_count == 0U,
           "legacy fixture contains only empty transcript ticks");
    append_chunk(artifact, static_cast<std::uint32_t>(
                               latticewake::persistence::ChunkType::SaveTranscriptTick),
                 latticewake::persistence::kChunkFlagCritical, transcript);
  }
  return artifact;
}

Replay valid_replay(latticewake::sim::ImmutableSnapshot& expected,
                    SimulationConfig configuration = config()) {
  Simulation simulation(configuration);
  const std::array first = {command_for(1, 1, ActionKind::MovePositiveAxis0)};
  const auto receipt1 = simulation.advance_one_tick(first);
  const std::array second = {command_for(2, 2, ActionKind::CombatProbe)};
  const auto receipt2 = simulation.advance_one_tick(second);
  const auto receipt3 = simulation.advance_one_tick({});
  expected = simulation.snapshot();
  return Replay{
      .configuration = configuration,
      .ticks = {
          ReplayTick{.tick = 1, .commands = {first[0]}},
          ReplayTick{.tick = 2, .commands = {second[0]}},
          ReplayTick{.tick = 3, .commands = {}},
      },
      .checkpoints = {
          HashCheckpoint{.tick = receipt1.committed_tick, .canonical_hash = receipt1.canonical_hash},
          HashCheckpoint{.tick = receipt2.committed_tick, .canonical_hash = receipt2.canonical_hash},
          HashCheckpoint{.tick = receipt3.committed_tick, .canonical_hash = receipt3.canonical_hash},
      },
  };
}

void test_artifact_classification_and_streaming() {
  std::vector<std::byte> encoded;
  const DiagnosticRecord original{.session_id = 8, .tick = 13, .text = "deterministic diagnostic"};
  expect(latticewake::persistence::encode_diagnostic(original, encoded) == ArtifactError::None,
         "diagnostic artifact encodes");

  ArtifactStreamParser parser;
  for (const std::byte byte : encoded) {
    expect(parser.consume(std::span(&byte, 1)) == ArtifactError::None,
           "one-byte streaming input remains valid");
  }
  expect(parser.finish() == ArtifactError::None && parser.has_header() &&
             parser.retained_byte_count() == latticewake::persistence::kArtifactHeaderBytes,
         "framing parser exposes no unverified payload and retains header only");
  expect(encoded[8] == std::byte{4} && encoded[9] == std::byte{3} &&
             encoded[10] == std::byte{2} && encoded[11] == std::byte{1},
         "durable header explicitly marks little-endian encoding");

  DiagnosticRecord decoded;
  expect(latticewake::persistence::decode_diagnostic(encoded, decoded) == ArtifactError::None &&
             decoded.session_id == original.session_id && decoded.tick == original.tick && decoded.text == original.text,
         "diagnostic roundtrip is byte-defined");

  std::vector<std::byte> wrong_magic = encoded;
  wrong_magic[0] = std::byte{'X'};
  expect(latticewake::persistence::decode_diagnostic(wrong_magic, decoded) == ArtifactError::WrongMagic,
         "wrong distinct artifact magic fails closed");
  std::vector<std::byte> wrong_version = encoded;
  wrong_version[4] = std::byte{2};
  expect(latticewake::persistence::decode_diagnostic(wrong_version, decoded) == ArtifactError::UnsupportedVersion,
         "unsupported artifact version fails closed");
  std::vector<std::byte> invalid_kind = encoded;
  invalid_kind[6] = std::byte{0};
  invalid_kind[7] = std::byte{0};
  expect(latticewake::persistence::decode_diagnostic(invalid_kind, decoded) == ArtifactError::InvalidKind,
         "invalid artifact kind fails before payload use");
}

void test_observed_state_and_cold_replay() {
  latticewake::sim::ImmutableSnapshot expected;
  const Replay source = valid_replay(expected);
  std::vector<std::byte> replay_bytes;
  expect(latticewake::persistence::encode_replay(source, replay_bytes) == ArtifactError::None,
         "replay command stream with checkpoints encodes");
  Replay decoded;
  expect(latticewake::persistence::decode_replay(replay_bytes, decoded) == ArtifactError::None,
         "replay command stream decodes");
  latticewake::sim::ImmutableSnapshot replayed;
  expect(latticewake::persistence::replay_cold(decoded, replayed) == ArtifactError::None &&
             replayed.tick == expected.tick && replayed.actor0_axis0 == expected.actor0_axis0 &&
             replayed.canonical_hash == expected.canonical_hash,
         "cold replay reaches exact canonical hash checkpoints");

  const ObservedSnapshot source_observed{.configuration = source.configuration, .observed_state = expected};
  std::vector<std::byte> observed_bytes;
  expect(latticewake::persistence::encode_observed_snapshot(source_observed, observed_bytes) == ArtifactError::None,
         "separate observed-snapshot header encodes diagnostic core state");
  ObservedSnapshot decoded_observed;
  expect(latticewake::persistence::decode_observed_snapshot(observed_bytes, decoded_observed) == ArtifactError::None &&
             decoded_observed.observed_state.canonical_hash == expected.canonical_hash &&
             decoded_observed.observed_state.actor0_axis0 == expected.actor0_axis0,
         "cold observed-state data roundtrips exactly without regeneration");

  Replay divergent = decoded;
  divergent.checkpoints[1].canonical_hash ^= 1U;
  expect(latticewake::persistence::replay_cold(divergent, replayed) == ArtifactError::ReplayDiverged,
         "mismatched canonical checkpoint detects replay divergence");

  Replay implicit_tick = source;
  implicit_tick.ticks[1].tick = 4;
  expect(latticewake::persistence::encode_replay(implicit_tick, replay_bytes) == ArtifactError::SemanticOrder,
         "encoder rejects implicit skipped-tick regeneration");

  Replay missing_checkpoint = decoded;
  missing_checkpoint.checkpoints.pop_back();
  expect(latticewake::persistence::replay_cold(missing_checkpoint, replayed) == ArtifactError::InvalidPayload,
         "cold replay independently rejects a missing checkpoint");
  Replay empty_checkpoints = decoded;
  empty_checkpoints.checkpoints.clear();
  expect(latticewake::persistence::replay_cold(empty_checkpoints, replayed) == ArtifactError::InvalidPayload,
         "cold replay independently rejects an empty checkpoint set for recorded ticks");
  Replay duplicate_checkpoint = decoded;
  duplicate_checkpoint.checkpoints[2].tick = 2;
  expect(latticewake::persistence::replay_cold(duplicate_checkpoint, replayed) == ArtifactError::SemanticOrder,
         "cold replay independently rejects a duplicate checkpoint tick");
  Replay out_of_order_checkpoint = decoded;
  out_of_order_checkpoint.checkpoints[0].tick = 2;
  expect(latticewake::persistence::replay_cold(out_of_order_checkpoint, replayed) == ArtifactError::SemanticOrder,
         "cold replay independently rejects an out-of-order checkpoint");
}

void test_negative_envelope_controls() {
  latticewake::sim::ImmutableSnapshot unused;
  const Replay replay = valid_replay(unused);
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_replay(replay, bytes) == ArtifactError::None,
         "negative-control replay encodes");

  Replay decoded;
  std::vector<std::byte> truncated = bytes;
  truncated.pop_back();
  expect(latticewake::persistence::decode_replay(truncated, decoded) == ArtifactError::Truncated,
         "truncated replay fails closed");
  std::vector<std::byte> checksum_bad = bytes;
  checksum_bad.back() ^= std::byte{1};
  expect(latticewake::persistence::decode_replay(checksum_bad, decoded) == ArtifactError::ChecksumMismatch,
         "checksum corruption fails closed");
  std::vector<std::byte> oversized = bytes;
  replace_u32(oversized, 24, static_cast<std::uint32_t>(latticewake::persistence::kMaximumArtifactPayloadBytes + 1U));
  expect(latticewake::persistence::decode_replay(oversized, decoded) == ArtifactError::Oversize,
         "oversized declared artifact fails before allocation");

  const std::array optional_payload = {std::byte{9}, std::byte{8}};
  std::vector<std::byte> optional_unknown = bytes;
  append_chunk(optional_unknown, 0x9fffU, 0U, optional_payload);
  expect(latticewake::persistence::decode_replay(optional_unknown, decoded) == ArtifactError::None,
         "unknown optional chunk is skipped without changing replay authority");
  std::vector<std::byte> critical_unknown = bytes;
  append_chunk(critical_unknown, 0x9fffU, latticewake::persistence::kChunkFlagCritical, optional_payload);
  expect(latticewake::persistence::decode_replay(critical_unknown, decoded) == ArtifactError::UnknownCriticalChunk,
         "unknown critical chunk fails closed");
  std::vector<std::byte> visual_capture = bytes;
  append_chunk(visual_capture, 7U, latticewake::persistence::kChunkFlagCritical, optional_payload);
  expect(latticewake::persistence::decode_replay(visual_capture, decoded) == ArtifactError::ChunkNotAllowed,
         "visual capture cannot be admitted as replay state");

  DiagnosticRecord diagnostic;
  expect(latticewake::persistence::decode_diagnostic(bytes, diagnostic) == ArtifactError::InvalidKind,
         "replay cannot be lossily consumed as diagnostic state");
}

void test_chunk_count_bomb_has_a_non_rss_cap() {
  std::vector<std::byte> base;
  expect(latticewake::persistence::encode_diagnostic(DiagnosticRecord{.session_id = 1, .tick = 1, .text = "x"}, base) ==
             ArtifactError::None,
         "count-bomb seed diagnostic encodes");
  std::vector<std::byte> bomb(base.begin(), base.begin() + latticewake::persistence::kArtifactHeaderBytes);
  constexpr std::size_t kBombChunks = 699000U;
  bomb.reserve(latticewake::persistence::kArtifactHeaderBytes + kBombChunks * 12U);
  for (std::size_t index = 0; index < kBombChunks; ++index) {
    write_u32(bomb, 0x9fffU);
    write_u16(bomb, 0U);
    write_u16(bomb, 1U);
    write_u32(bomb, 0U);
  }
  replace_u32(bomb, 24, static_cast<std::uint32_t>(bomb.size() - latticewake::persistence::kArtifactHeaderBytes));
  replace_u64(bomb, 28, payload_checksum(std::span(bomb).subspan(latticewake::persistence::kArtifactHeaderBytes)));
  ArtifactStreamParser parser;
  expect(parser.consume(bomb) == ArtifactError::LimitExceeded &&
             parser.retained_byte_count() <= latticewake::persistence::kMaximumArtifactHeaderBytes,
         "699k zero-chunk bomb hits count cap without retaining payload or consulting RSS");
}

void test_crash_journal_roundtrip() {
  latticewake::sim::ImmutableSnapshot expected;
  const Replay replay = valid_replay(expected);
  const CrashJournal journal{
      .configuration = replay.configuration,
      .last_committed_tick = 3,
      .last_canonical_hash = expected.canonical_hash,
      .unflushed_ticks = {replay.ticks[2]},
  };
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_crash_journal(journal, bytes) == ArtifactError::None,
         "separate crash-journal envelope encodes");
  CrashJournal decoded;
  expect(latticewake::persistence::decode_crash_journal(bytes, decoded) == ArtifactError::None &&
             decoded.last_committed_tick == journal.last_committed_tick &&
             decoded.last_canonical_hash == journal.last_canonical_hash &&
             decoded.unflushed_ticks.size() == 1,
         "crash journal roundtrips bounded command records");
}

void test_every_encoder_preserves_output_on_allocation_failure() {
  latticewake::sim::ImmutableSnapshot expected;
  const Replay replay = valid_replay(expected);
  const ObservedSnapshot observed{.configuration = replay.configuration, .observed_state = expected};
  const CrashJournal journal{
      .configuration = replay.configuration,
      .last_committed_tick = expected.tick,
      .last_canonical_hash = expected.canonical_hash,
      .unflushed_ticks = {replay.ticks[2]},
  };
  const DiagnosticRecord diagnostic{.session_id = 91, .tick = expected.tick, .text = "allocation fault"};

  expect_encoder_allocation_atomic(
      [&observed](std::vector<std::byte>& output) {
        return latticewake::persistence::encode_observed_snapshot(observed, output);
      },
      "observed snapshot encoder reports allocation failure without mutating output");
  expect_encoder_allocation_atomic(
      [&replay](std::vector<std::byte>& output) {
        return latticewake::persistence::encode_replay(replay, output);
      },
      "replay encoder reports allocation failure without mutating output");
  expect_encoder_allocation_atomic(
      [&journal](std::vector<std::byte>& output) {
        return latticewake::persistence::encode_crash_journal(journal, output);
      },
      "crash journal encoder reports allocation failure without mutating output");
  expect_encoder_allocation_atomic(
      [&diagnostic](std::vector<std::byte>& output) {
        return latticewake::persistence::encode_diagnostic(diagnostic, output);
      },
      "diagnostic encoder reports allocation failure without mutating output");
}

void test_resumable_d4_checkpoint_continues_exactly() {
  auto source_simulation = std::make_unique<Simulation>(config());
  const std::array move = {command_for(1, 1, ActionKind::MovePositiveAxis0)};
  expect(source_simulation->advance_one_tick(move).committed,
         "resumable source reaches the D4 seam");
  const auto preview = source_simulation->preview_d4_transition();
  const std::array transition = {transition_command(2, 2, preview)};
  expect(source_simulation->advance_one_tick(transition).committed &&
             source_simulation->advance_one_tick({}).committed,
         "resumable source saves during and after seam transit");
  const std::array q = {command_for(4, 3, ActionKind::CombatProbe)};
  expect(source_simulation->advance_one_tick(q).committed,
         "resumable source saves after authoritative Q resolution");

  ResumableSave source;
  expect(source_simulation->export_base_state(source.base_state),
         "simulation exports bounded canonical base-state data");
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_resumable_save(source, bytes) == ArtifactError::None &&
             bytes.size() <= latticewake::persistence::kMaximumArtifactHeaderBytes +
                                 latticewake::persistence::kMaximumArtifactPayloadBytes,
         "schema-v8 resumable save uses the bounded little-endian envelope");
  expect(read_u32(bytes, latticewake::persistence::kArtifactHeaderBytes) ==
                 static_cast<std::uint32_t>(
                     latticewake::persistence::ChunkType::SaveBaseState) &&
             bytes[latticewake::persistence::kArtifactHeaderBytes + 6U] ==
                std::byte{8},
         "new saves contain one critical schema-v8 base-state chunk");
  ResumableSave decoded;
  expect(latticewake::persistence::decode_resumable_save(bytes, decoded) == ArtifactError::None,
         "resumable checkpoint verifies checksum before semantic decode");

  // A content-disabled v3 base state predates the two explicit setup images.
  // A v3 artifact has no Return Vow evidence. It must reject rather than
  // infer that an older save completed no forward/return journey.
  std::vector<std::byte> historical_v3 = bytes;
  constexpr std::size_t kContentSetupBytes = 32U;
  constexpr std::size_t kConfigurationCoreBytes = 41U;
  constexpr std::size_t kEnvironmentCoreBytes = 117U;
  const std::size_t historical_state =
      latticewake::persistence::kArtifactHeaderBytes + 12U;
  const std::size_t historical_configuration_setup =
      historical_state + kConfigurationCoreBytes;
  const std::size_t historical_environment_setup = historical_configuration_setup +
      kContentSetupBytes + kEnvironmentCoreBytes;
  const std::uint32_t historical_state_length = read_u32(
      historical_v3, latticewake::persistence::kArtifactHeaderBytes + 8U);
  // Strip v6-only fields solely to make an old-shaped hostile input.
  constexpr std::size_t kCompletionWireBytes = 57U;
  constexpr std::size_t kDisabledClimateWireBytes = 101U;
  constexpr std::size_t kDigestWireBytes = 16U;
  const std::size_t historical_completion = historical_state +
      historical_state_length - kDigestWireBytes - kDisabledClimateWireBytes -
      kCompletionWireBytes;
  historical_v3.erase(historical_v3.begin() +
                          static_cast<std::ptrdiff_t>(historical_completion),
                      historical_v3.begin() + static_cast<std::ptrdiff_t>(
                          historical_completion + kCompletionWireBytes));
  historical_v3.erase(historical_v3.begin() +
                          static_cast<std::ptrdiff_t>(historical_environment_setup),
                      historical_v3.begin() + static_cast<std::ptrdiff_t>(
                          historical_environment_setup + kContentSetupBytes));
  historical_v3.erase(historical_v3.begin() +
                          static_cast<std::ptrdiff_t>(historical_configuration_setup),
                      historical_v3.begin() + static_cast<std::ptrdiff_t>(
                          historical_configuration_setup + kContentSetupBytes));
  historical_v3[latticewake::persistence::kArtifactHeaderBytes + 6U] =
      std::byte{3};
  replace_u32(historical_v3,
              latticewake::persistence::kArtifactHeaderBytes + 8U,
              static_cast<std::uint32_t>(historical_state_length -
                                         2U * kContentSetupBytes -
                                         kCompletionWireBytes));
  replace_u32(historical_v3, 24U,
              static_cast<std::uint32_t>(historical_v3.size() -
                                         latticewake::persistence::kArtifactHeaderBytes));
  replace_u64(historical_v3, 28U,
              payload_checksum(std::span(historical_v3).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  ResumableSave historical_decoded;
  expect(latticewake::persistence::decode_resumable_save(historical_v3,
                                                         historical_decoded) !=
                 ArtifactError::None,
         "historical schema-v3 without Return Vow evidence rejects fail-closed");

  auto cold = std::make_unique<Simulation>(config());
  expect(latticewake::persistence::import_resumable_save(decoded, *cold) == ArtifactError::None &&
             cold->snapshot().canonical_hash == source_simulation->snapshot().canonical_hash &&
             cold->snapshot().tick == source_simulation->snapshot().tick,
         "cold import reconstructs exact D4 seam/combat authority atomically");
  const auto source_next = source_simulation->advance_one_tick({});
  const auto cold_next = cold->advance_one_tick({});
  expect(source_next.committed && cold_next.committed &&
             source_next.canonical_hash == cold_next.canonical_hash &&
             source_simulation->snapshot().canonical_hash == cold->snapshot().canonical_hash,
         "post-import fixed-step continuation matches every canonical hash");

  const auto before_reject = cold->snapshot();
  ResumableSave forged_hash = decoded;
  forged_hash.base_state.canonical_hash ^= 1U;
  expect(latticewake::persistence::import_resumable_save(forged_hash, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "forged final hash cannot partially publish state");
  ResumableSave forged_rng = decoded;
  forged_rng.base_state.random_domain_states[4] ^= 1U;
  expect(latticewake::persistence::import_resumable_save(forged_rng, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "forged gameplay RNG state cannot partially publish state");
  ResumableSave forged_issuer = decoded;
  forged_issuer.base_state.issuer_sequences[0] ^= 1U;
  expect(latticewake::persistence::import_resumable_save(forged_issuer, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "forged issuer sequence cannot partially publish state");
  ResumableSave forged_transit = decoded;
  forged_transit.base_state.d4.transit[0].active_seam_id ^= 1U;
  expect(latticewake::persistence::import_resumable_save(forged_transit, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "forged seam state rejects before publication");
  ResumableSave duplicate_actor = decoded;
  ++duplicate_actor.base_state.d4.player.generation;
  expect(latticewake::persistence::import_resumable_save(duplicate_actor, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "forged actor cross-reference rejects through Simulation authority");
  auto wrong_session = std::make_unique<Simulation>(SimulationConfig{.session_id = 92,
                                            .master_seed = config().master_seed,
                                            .ruleset_generation = 1,
                                            .content_compatibility_generation = 1,
                                            .tick_pipeline_version = latticewake::sim::kTickPipelineVersion});
  const auto wrong_before = wrong_session->snapshot();
  expect(latticewake::persistence::import_resumable_save(decoded, *wrong_session) ==
                 ArtifactError::CheckpointRejected &&
             wrong_session->snapshot().canonical_hash == wrong_before.canonical_hash,
         "import into a different session policy rejects without mutation");
  ResumableSave stale_rules = decoded;
  stale_rules.identity.law_generation = 2;
  expect(latticewake::persistence::import_resumable_save(stale_rules, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "stale rules/law identity rejects without mutation");
  ResumableSave stale_topology = decoded;
  stale_topology.identity.topology_generation = 2;
  expect(latticewake::persistence::import_resumable_save(stale_topology, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "stale topology identity rejects without mutation");
  ResumableSave stale_pipeline = decoded;
  stale_pipeline.base_state.configuration.tick_pipeline_version += 1U;
  expect(latticewake::persistence::import_resumable_save(stale_pipeline, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->snapshot().canonical_hash == before_reject.canonical_hash,
         "stale tick pipeline rejects without mutation");

  std::vector<std::byte> corrupt = bytes;
  corrupt.back() ^= std::byte{1};
  expect(latticewake::persistence::decode_resumable_save(corrupt, decoded) ==
             ArtifactError::ChecksumMismatch,
         "corrupt resumable bytes fail before candidate construction");
  std::vector<std::byte> checksum_first = bytes;
  replace_u32(checksum_first,
              latticewake::persistence::kArtifactHeaderBytes, 0xffffU);
  expect(latticewake::persistence::decode_resumable_save(checksum_first,
                                                         decoded) ==
             ArtifactError::ChecksumMismatch,
         "aggregate checksum rejection precedes unknown-critical semantics");
  std::vector<std::byte> digest_corrupt = bytes;
  digest_corrupt.back() ^= std::byte{1};
  replace_u64(digest_corrupt, 28U,
              payload_checksum(std::span(digest_corrupt).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(digest_corrupt,
                                                         decoded) ==
             ArtifactError::InvalidPayload,
         "one-field corruption with a recomputed envelope checksum fails the state digest");
  std::vector<std::byte> wrong_endian = bytes;
  wrong_endian[8] = std::byte{1};
  expect(latticewake::persistence::decode_resumable_save(wrong_endian, decoded) ==
             ArtifactError::IncompatibleEndian,
         "resumable checkpoint rejects non-little-endian marker");
  std::vector<std::byte> truncated = bytes;
  truncated.pop_back();
  expect(latticewake::persistence::decode_resumable_save(truncated, decoded) ==
             ArtifactError::Truncated,
         "truncated resumable checkpoint fails closed");
  std::vector<std::byte> unused_bytes = bytes;
  std::size_t final_chunk = latticewake::persistence::kArtifactHeaderBytes;
  std::size_t cursor = final_chunk;
  while (cursor < unused_bytes.size()) {
    final_chunk = cursor;
    cursor += 12U + read_u32(unused_bytes, cursor + 8U);
  }
  const std::uint32_t final_payload = read_u32(unused_bytes, final_chunk + 8U);
  unused_bytes.push_back(std::byte{0});
  replace_u32(unused_bytes, final_chunk + 8U, final_payload + 1U);
  replace_u32(unused_bytes, 24U,
              static_cast<std::uint32_t>(unused_bytes.size() -
                                         latticewake::persistence::kArtifactHeaderBytes));
  replace_u64(unused_bytes, 28U,
              payload_checksum(std::span(unused_bytes).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(unused_bytes, decoded) ==
             ArtifactError::InvalidPayload,
         "unused bytes in a base-state chunk reject after checksum verification");

  ResumableSave preserved = decoded;
  std::vector<std::byte> count_bomb = bytes;
  // Fixed v8 prefix: state version/config/profile (41) plus setup (32), environment
  // pins (117) plus setup (32), and canonical hash inputs (68). The next u32
  // is the RNG array count.
  constexpr std::size_t kRngCountOffset =
      latticewake::persistence::kArtifactHeaderBytes + 12U + 290U;
  replace_u32(count_bomb, kRngCountOffset, UINT32_MAX);
  replace_u64(count_bomb, 28U,
              payload_checksum(std::span(count_bomb).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(count_bomb, decoded) ==
                 ArtifactError::LimitExceeded &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "forged v6 count rejects before allocating or publishing output");

  std::vector<std::byte> unknown_critical = bytes;
  const std::array<std::byte, 1> opaque = {std::byte{0}};
  append_chunk(unknown_critical, 0xffffU,
               latticewake::persistence::kChunkFlagCritical, opaque);
  expect(latticewake::persistence::decode_resumable_save(unknown_critical,
                                                         decoded) ==
                 ArtifactError::UnknownCriticalChunk &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "unknown critical save chunk rejects without publishing output");

  std::vector<std::byte> duplicate = bytes;
  const std::size_t state_offset =
      latticewake::persistence::kArtifactHeaderBytes + 12U;
  const std::size_t state_length = read_u32(
      bytes, latticewake::persistence::kArtifactHeaderBytes + 8U);
  append_chunk(duplicate,
               static_cast<std::uint32_t>(
                   latticewake::persistence::ChunkType::SaveBaseState),
               latticewake::persistence::kChunkFlagCritical,
               std::span(bytes).subspan(state_offset, state_length), 4U);
  expect(latticewake::persistence::decode_resumable_save(duplicate, decoded) ==
                 ArtifactError::SemanticOrder &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "duplicate schema-v6 base-state chunk rejects without publishing output");

  expect_encoder_allocation_atomic(
      [&source](std::vector<std::byte>& output) {
        return latticewake::persistence::encode_resumable_save(source, output);
      },
      "resumable encoder reports allocation failure without mutating output");

  auto long_campaign = std::make_unique<Simulation>(config());
  for (std::uint64_t tick = 0; tick < 10000U; ++tick)
    expect(long_campaign->advance_one_tick({}).committed,
           "long campaign tick commits");
  ResumableSave long_source;
  expect(long_campaign->export_base_state(long_source.base_state),
         "tick-10000 base state exports without transcript history");
  std::vector<std::byte> long_bytes;
  auto short_empty = std::make_unique<Simulation>(config());
  expect(short_empty->advance_one_tick({}).committed,
         "short empty campaign fixture commits");
  ResumableSave short_empty_source;
  expect(short_empty->export_base_state(short_empty_source.base_state),
         "short empty campaign base state exports");
  std::vector<std::byte> short_empty_bytes;
  expect(latticewake::persistence::encode_resumable_save(long_source,
                                                         long_bytes) ==
                 ArtifactError::None &&
             latticewake::persistence::encode_resumable_save(
                 short_empty_source, short_empty_bytes) ==
                 ArtifactError::None &&
             long_bytes.size() == short_empty_bytes.size() &&
             long_bytes.size() <=
                 latticewake::persistence::kMaximumArtifactHeaderBytes +
                     latticewake::persistence::kMaximumChunkPayloadBytes,
         "equal-cardinality schema-v6 artifact size is independent of campaign age");
  ResumableSave long_decoded;
  auto long_cold = std::make_unique<Simulation>(config());
  expect(latticewake::persistence::decode_resumable_save(long_bytes,
                                                         long_decoded) ==
                 ArtifactError::None &&
             latticewake::persistence::import_resumable_save(long_decoded,
                                                              *long_cold) ==
                 ArtifactError::None &&
             long_cold->tick() == 10000U &&
             long_cold->canonical_hash() == long_campaign->canonical_hash(),
         "tick-10000 artifact decodes and imports through Simulation");
  for (std::size_t index = 0; index < 8U; ++index) {
    const auto left = long_campaign->advance_one_tick({});
    const auto right = long_cold->advance_one_tick({});
    expect(left.committed && right.committed &&
               left.canonical_hash == right.canonical_hash,
           "tick-10000 continuation hashes remain exact");
  }

  auto transit_source = std::make_unique<Simulation>(config());
  expect(transit_source->advance_one_tick(move).committed,
         "transit wire fixture reaches seam");
  const std::array in_flight = {
      transition_command(2, 2, transit_source->preview_d4_transition())};
  expect(transit_source->advance_one_tick(in_flight).committed,
         "transit wire fixture captures InTransit phase");
  ResumableSave transit_save;
  expect(transit_source->export_base_state(transit_save.base_state),
         "InTransit state exports to persistence");
  std::vector<std::byte> transit_bytes;
  ResumableSave transit_decoded;
  auto transit_cold = std::make_unique<Simulation>(config());
  expect(latticewake::persistence::encode_resumable_save(transit_save,
                                                         transit_bytes) ==
                 ArtifactError::None &&
             latticewake::persistence::decode_resumable_save(transit_bytes,
                                                              transit_decoded) ==
                 ArtifactError::None &&
             latticewake::persistence::import_resumable_save(transit_decoded,
                                                              *transit_cold) ==
                 ArtifactError::None &&
             transit_cold->snapshot().player_phase ==
                 latticewake::universe::ActorTransitState::Phase::InTransit,
         "schema-v6 preserves an in-flight seam phase");

  auto expired_source = std::make_unique<Simulation>(config());
  const std::array bleeding = {
      command_for(1, 1, ActionKind::CombatProbe)};
  expect(expired_source->advance_one_tick(bleeding).committed &&
             expired_source->advance_one_tick({}).committed &&
             expired_source->advance_one_tick({}).committed &&
             expired_source->snapshot().ghost_status_count == 0U,
         "expired-status fixture reaches its exact proper-time boundary");
  ResumableSave expired_save;
  std::vector<std::byte> expired_bytes;
  ResumableSave expired_decoded;
  auto expired_cold = std::make_unique<Simulation>(config());
  expect(expired_source->export_base_state(expired_save.base_state) &&
             latticewake::persistence::encode_resumable_save(expired_save,
                                                              expired_bytes) ==
                 ArtifactError::None &&
             latticewake::persistence::decode_resumable_save(expired_bytes,
                                                              expired_decoded) ==
                 ArtifactError::None &&
             latticewake::persistence::import_resumable_save(expired_decoded,
                                                              *expired_cold) ==
                 ArtifactError::None &&
             expired_cold->snapshot().ghost_status_count == 0U &&
             expired_cold->canonical_hash() == expired_source->canonical_hash(),
         "schema-v6 preserves expired bleeding and its combat trail");
}

void test_resumable_content_setup_v5_wire_is_complete_and_atomic() {
  const SimulationConfig admitted = content_config();
  Simulation source(admitted);
  auto q = command_for(1U, 1U, ActionKind::TargetedQStrike);
  latticewake::sim::encode_action_payload(
      q, latticewake::sim::TargetActorPayload{
             .target_universe_generation = 1U, .target_spawn_serial = 2U});
  const auto q_receipt = source.advance_one_tick(std::span(&q, 1));
  const auto pulse = command_for(2U, 2U, ActionKind::RoutePulse);
  const auto pulse_receipt = source.advance_one_tick(std::span(&pulse, 1));
  auto bandage = command_for(3U, 3U, ActionKind::CausalBandage);
  latticewake::sim::encode_action_payload(
      bandage, latticewake::sim::TargetActorPayload{
                   .target_universe_generation = 1U,
                   .target_spawn_serial = 2U});
  const auto bandage_receipt = source.advance_one_tick(std::span(&bandage, 1));
  expect(q_receipt.committed && pulse_receipt.committed &&
             bandage_receipt.committed,
         "content-enabled Q/W/D commands commit before the cold-save boundary");

  ResumableSave save;
  expect(source.export_base_state(save.base_state),
         "content-enabled canonical base state exports");
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_resumable_save(save, bytes) ==
             ArtifactError::None &&
             bytes[latticewake::persistence::kArtifactHeaderBytes + 6U] ==
                 std::byte{8},
         "content-enabled save writes the schema-v8 base-state chunk");

  ResumableSave decoded;
  expect(latticewake::persistence::decode_resumable_save(bytes, decoded) ==
                 ArtifactError::None &&
             decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::
                     CanonicalBaseStateV8 &&
             decoded.base_state.configuration.content_setup ==
                 admitted.content_setup &&
             decoded.base_state.environment.content_setup ==
                 admitted.content_setup,
         "v8 cold decode preserves both 32-byte content setup pins exactly");
  Simulation cold(admitted);
  expect(latticewake::persistence::import_resumable_save(decoded, cold) ==
                 ArtifactError::None &&
             cold.canonical_hash() == source.canonical_hash(),
         "content-enabled D4 save imports through the canonical authority");
  const auto source_next = source.advance_one_tick({});
  const auto cold_next = cold.advance_one_tick({});
  expect(source_next.committed && cold_next.committed &&
             source_next.canonical_hash == cold_next.canonical_hash,
         "content-enabled Q/W/D cold continuation remains hash-exact");

  const std::size_t state_start =
      latticewake::persistence::kArtifactHeaderBytes + 12U;
  constexpr std::size_t kConfigurationCoreBytes = 41U;
  constexpr std::size_t kContentSetupBytes = 32U;
  constexpr std::size_t kEnvironmentCoreBytes = 117U;
  const std::size_t configuration_setup = state_start + kConfigurationCoreBytes;
  const std::size_t environment_setup = configuration_setup +
      kContentSetupBytes + kEnvironmentCoreBytes;
  const ResumableSave preserved = decoded;
  const auto refresh_checksum = [](std::vector<std::byte>& artifact) {
    replace_u64(artifact, 28U,
                payload_checksum(std::span(artifact).subspan(
                    latticewake::persistence::kArtifactHeaderBytes)));
  };
  const auto expect_rejected_without_publish =
      [&](std::vector<std::byte> corrupt, std::string_view label) {
        refresh_checksum(corrupt);
        expect(latticewake::persistence::decode_resumable_save(corrupt,
                                                               decoded) ==
                   ArtifactError::InvalidPayload &&
                   decoded.base_state.state_digest ==
                       preserved.base_state.state_digest,
               label);
      };

  std::vector<std::byte> cross_catalog = bytes;
  cross_catalog[configuration_setup + 4U] ^= std::byte{1};
  expect_rejected_without_publish(
      std::move(cross_catalog),
      "cross-content catalog pin corruption rejects without publishing output");

  std::vector<std::byte> incompatible_generation = bytes;
  // State offset 28 is ConfigurationImage.content_compatibility_generation.
  incompatible_generation[state_start + 28U] ^= std::byte{1};
  expect_rejected_without_publish(
      std::move(incompatible_generation),
      "content generation head corruption rejects without publishing output");

  std::vector<std::byte> invalid_controls = bytes;
  // Change both copies together so this proves control validation rather than
  // only the redundant-image equality check.
  invalid_controls[configuration_setup + 21U] ^= std::byte{1};
  invalid_controls[environment_setup + 21U] ^= std::byte{1};
  expect_rejected_without_publish(
      std::move(invalid_controls),
      "invalid active-control binding rejects without publishing output");

  std::vector<std::byte> dirty_reserved_entry = bytes;
  dirty_reserved_entry[configuration_setup + 23U] = std::byte{0xff};
  dirty_reserved_entry[environment_setup + 23U] = std::byte{0xff};
  expect_rejected_without_publish(
      std::move(dirty_reserved_entry),
      "reserved content control entry rejects without publishing output");

  std::vector<std::byte> missing_setup = bytes;
  const std::size_t state_length = read_u32(
      missing_setup, latticewake::persistence::kArtifactHeaderBytes + 8U);
  // Remove the second image first so offsets stay relative to the original
  // explicit v5 layout, then relabel as historical v3. A content-enabled
  // save must never become admissible merely by omitting its setup pins.
  missing_setup.erase(missing_setup.begin() +
                          static_cast<std::ptrdiff_t>(environment_setup),
                      missing_setup.begin() + static_cast<std::ptrdiff_t>(
                          environment_setup + kContentSetupBytes));
  missing_setup.erase(missing_setup.begin() +
                          static_cast<std::ptrdiff_t>(configuration_setup),
                      missing_setup.begin() + static_cast<std::ptrdiff_t>(
                          configuration_setup + kContentSetupBytes));
  missing_setup[latticewake::persistence::kArtifactHeaderBytes + 6U] =
      std::byte{3};
  replace_u32(missing_setup,
              latticewake::persistence::kArtifactHeaderBytes + 8U,
              static_cast<std::uint32_t>(state_length - 2U * kContentSetupBytes));
  replace_u32(missing_setup, 24U,
              static_cast<std::uint32_t>(missing_setup.size() -
                                         latticewake::persistence::kArtifactHeaderBytes));
  refresh_checksum(missing_setup);
  expect(latticewake::persistence::decode_resumable_save(missing_setup,
                                                         decoded) != ArtifactError::None &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "content-enabled bytes missing setup pins reject without publishing output");

  expect_encoder_allocation_atomic(
      [&save](std::vector<std::byte>& output) {
        return latticewake::persistence::encode_resumable_save(save, output);
      },
      "content-enabled v5 encoder preserves atomic output on allocation fault");
}

void test_resumable_encounter_wire_is_complete_and_atomic() {
  auto source = std::make_unique<Simulation>(config());
  latticewake::sim::checkpoint::CanonicalBaseState state{};
  expect(source->export_base_state(state),
         "encounter persistence fixture exports its initial canonical image");
  const std::array move = {command_for(1U, 1U, ActionKind::MovePositiveAxis0)};
  expect(source->advance_one_tick(move).committed,
         "completion persistence fixture reaches the forward seam");
  const std::array forward = {
      transition_command(2U, 2U, source->preview_d4_transition())};
  expect(source->advance_one_tick(forward).committed &&
             source->advance_one_tick({}).committed,
         "completion persistence fixture settles the outward fold");
  const std::array returned = {
      transition_command(4U, 3U, source->preview_d4_transition())};
  expect(source->advance_one_tick(returned).committed &&
             source->advance_one_tick({}).committed &&
             source->export_base_state(state),
         "completion persistence fixture fulfills the inverse Return Vow");
  const std::array restore_origin = {
      command_for(6U, 4U, ActionKind::MoveNegativeAxis0)};
  expect(source->advance_one_tick(restore_origin).committed &&
             source->export_base_state(state),
         "completion persistence fixture returns to the campaign origin");
  const auto telegraph = objective_command(
      7U, 1U, 1U, ActionKind::TelegraphBossStrike, state.d4.encounter);
  expect(source->advance_one_tick(std::span(&telegraph, 1)).committed &&
             source->export_base_state(state),
         "encounter persistence fixture commits a visible boss telegraph");
  const auto guard = objective_command(8U, 0U, 5U, ActionKind::GuardObjective,
                                       state.d4.encounter);
  expect(source->advance_one_tick(std::span(&guard, 1)).committed &&
             source->export_base_state(state),
         "encounter persistence fixture commits a player objective guard");
  const auto commit = objective_command(9U, 1U, 2U, ActionKind::CommitBossStrike,
                                        state.d4.encounter);
  expect(source->advance_one_tick(std::span(&commit, 1)).committed &&
             source->export_base_state(state),
         "completion persistence fixture commits the guarded boss strike");
  expect(state.d4.encounter.telegraph_tick == 0U &&
             state.d4.encounter.guard_tick == 0U &&
             state.d4.encounter.fountain_stock ==
                 latticewake::sim::integration::kD4FountainStockCapacity &&
             state.d4.encounter.objective_guard_count == 1U &&
             state.d4.completion.event_count == 1U &&
             state.d4.completion.committed_tick == 9U &&
             state.d4.return_vow.forward_settled &&
             state.d4.return_vow.return_settled &&
             state.d4.completion.facts_digest != 0U,
         "fixture has the canonical Return Vow and telegraph-to-guard completion event");

  ResumableSave source_save;
  source_save.base_state = state;
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_resumable_save(source_save, bytes) ==
             ArtifactError::None,
         "schema-v6 encodes every D4 encounter, completion, and Return Vow field");

  ResumableSave decoded;
  expect(latticewake::persistence::decode_resumable_save(bytes, decoded) ==
                 ArtifactError::None &&
             decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::
                     CanonicalBaseStateV8 &&
             decoded.base_state.d4.encounter.telegraph_tick == 0U &&
             decoded.base_state.d4.encounter.guard_tick == 0U &&
             decoded.base_state.d4.encounter.fountain_stock ==
                 latticewake::sim::integration::kD4FountainStockCapacity &&
             decoded.base_state.d4.encounter.objective_guard_count == 1U &&
             decoded.base_state.d4.encounter.boss_phase == state.d4.encounter.boss_phase &&
             decoded.base_state.d4.completion == state.d4.completion,
         "schema-v8 decode preserves telegraph, guard, fountain, phase, completion, and Return Vow");
  auto cold = std::make_unique<Simulation>(config());
  expect(latticewake::persistence::import_resumable_save(decoded, *cold) ==
                 ArtifactError::None &&
             cold->canonical_hash() == source->canonical_hash(),
         "completed save cold-loads through the canonical simulation authority");
  const auto live_next = source->advance_one_tick({});
  const auto cold_next = cold->advance_one_tick({});
  expect(live_next.committed && cold_next.committed &&
             live_next.canonical_hash == cold_next.canonical_hash &&
             cold->canonical_hash() != 0U,
         "completed cold-load continuation preserves the canonical hash");

  const std::size_t state_start =
      latticewake::persistence::kArtifactHeaderBytes + 12U;
  const std::size_t state_end = state_start +
      read_u32(bytes, latticewake::persistence::kArtifactHeaderBytes + 8U);
  // The v6 tail is encounter (113 bytes), completion (57 bytes), Return Vow
  // (308 bytes), climate (101 bytes when disabled), then canonical hash and state digest (16
  // bytes). These exact offsets make
  // each negative control mutate a single fixed-width wire field.
  constexpr std::size_t kDisabledClimateBytes = 101U;
  constexpr std::size_t kEncounterBytes = 113U;
  constexpr std::size_t kCompletionBytes = 57U;
  constexpr std::size_t kReturnVowBytes = 308U;
  constexpr std::size_t kDigestTailBytes = 16U;
  const std::size_t encounter_start =
      state_end - kDigestTailBytes - kDisabledClimateBytes - kReturnVowBytes -
      kCompletionBytes - kEncounterBytes;
  const std::size_t completion_start = encounter_start + kEncounterBytes;
  const std::size_t return_vow_start = completion_start + kCompletionBytes;
  const std::size_t climate_enabled_offset = state_end - kDigestTailBytes -
      kDisabledClimateBytes;
  const std::size_t phase_offset = encounter_start + kEncounterBytes - 1U;
  const std::size_t objective_head_offset = encounter_start + 4U + 8U * 8U;

  const ResumableSave preserved = decoded;
  std::vector<std::byte> dirty_bool = bytes;
  dirty_bool[climate_enabled_offset] = std::byte{2};
  replace_u64(dirty_bool, 28U,
              payload_checksum(std::span(dirty_bool).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(dirty_bool, decoded) ==
                 ArtifactError::InvalidPayload &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "dirty climate boolean rejects after checksum verification without publishing output");

  std::vector<std::byte> dirty_return_vow_bool = bytes;
  dirty_return_vow_bool[return_vow_start] = std::byte{2};
  replace_u64(dirty_return_vow_bool, 28U,
              payload_checksum(std::span(dirty_return_vow_bool).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(dirty_return_vow_bool,
                                                          decoded) ==
                 ArtifactError::InvalidPayload &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "dirty Return Vow boolean rejects without publishing output");

  std::vector<std::byte> invalid_phase = bytes;
  invalid_phase[phase_offset] = std::byte{0xff};
  replace_u64(invalid_phase, 28U,
              payload_checksum(std::span(invalid_phase).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(invalid_phase, decoded) ==
                 ArtifactError::InvalidPayload &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "invalid encounter phase fails the state digest without publishing output");

  std::vector<std::byte> wrong_head = bytes;
  wrong_head[objective_head_offset] ^= std::byte{1};
  replace_u64(wrong_head, 28U,
              payload_checksum(std::span(wrong_head).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(wrong_head, decoded) ==
                 ArtifactError::InvalidPayload &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "wrong encounter objective head fails the state digest without publishing output");

  std::vector<std::byte> corrupt = bytes;
  corrupt[phase_offset] ^= std::byte{1};
  expect(latticewake::persistence::decode_resumable_save(corrupt, decoded) ==
                 ArtifactError::ChecksumMismatch &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "encounter corruption fails aggregate checksum before semantic decode");
  std::vector<std::byte> truncated = bytes;
  truncated.pop_back();
  expect(latticewake::persistence::decode_resumable_save(truncated, decoded) ==
                 ArtifactError::Truncated &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "truncated encounter save rejects without publishing output");

  std::vector<std::byte> excessive_events = bytes;
  excessive_events[completion_start + 4U] = std::byte{2};
  replace_u64(excessive_events, 28U,
              payload_checksum(std::span(excessive_events).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(excessive_events, decoded) ==
                 ArtifactError::LimitExceeded &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "completion event_count above one rejects after checksum without publishing output");

  ResumableSave redigested_tamper = preserved;
  redigested_tamper.base_state.d4.completion.facts_digest ^= UINT64_C(1);
  redigested_tamper.base_state.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(
          redigested_tamper.base_state);
  std::vector<std::byte> rejected_tamper = {std::byte{0x3c}};
  expect(latticewake::persistence::encode_resumable_save(redigested_tamper,
                                                          rejected_tamper) ==
                 ArtifactError::InvalidPayload &&
             rejected_tamper == std::vector<std::byte>{std::byte{0x3c}},
         "re-digested completion fact tamper cannot pass authoritative export validation");

  ResumableSave invalid_encounter = preserved;
  invalid_encounter.base_state.d4.encounter.boss_phase = 0xffU;
  expect(latticewake::persistence::import_resumable_save(invalid_encounter, *cold) ==
                 ArtifactError::CheckpointRejected &&
             cold->canonical_hash() == source->canonical_hash(),
         "invalid encounter import maps to CheckpointRejected atomically");
}

void test_resumable_population_admission_v8_wire_is_complete_and_atomic() {
  using PopulationStatus =
      latticewake::sim::integration::D4PopulationAdmissionImportStatus;
  Simulation source(config());
  const auto admission = population_admission_fixture();
  expect(source.import_d4_population_admission(admission) ==
             PopulationStatus::Imported,
         "population fixture admits the sealed two-resident witness");

  ResumableSave save{};
  expect(source.export_base_state(save.base_state) &&
             save.base_state.version == 8U &&
             save.base_state.d4.population_admitted,
         "populated v8 base state exports its optional admission witness");
  std::vector<std::byte> bytes;
  ResumableSave decoded{};
  Simulation cold(config());
  expect(latticewake::persistence::encode_resumable_save(save, bytes) ==
                 ArtifactError::None &&
             bytes[latticewake::persistence::kArtifactHeaderBytes + 6U] ==
                 std::byte{8} &&
             latticewake::persistence::decode_resumable_save(bytes, decoded) ==
                 ArtifactError::None &&
             decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::
                     CanonicalBaseStateV8 &&
             decoded.base_state.d4.population_admitted &&
             decoded.base_state.d4.population_admission.receipt.canonical_digest ==
                 save.base_state.d4.population_admission.receipt.canonical_digest &&
             decoded.base_state.d4.population_admission.bindings[0].canonical_digest ==
                 save.base_state.d4.population_admission.bindings[0].canonical_digest &&
             decoded.base_state.d4.population_admission.bindings[1].canonical_digest ==
                 save.base_state.d4.population_admission.bindings[1].canonical_digest &&
             latticewake::persistence::import_resumable_save(decoded, cold) ==
                 ArtifactError::None &&
             cold.canonical_hash() == source.canonical_hash(),
         "v8 save transports every compact population witness field and cold-imports exactly");
  const auto source_next = source.advance_one_tick({});
  const auto cold_next = cold.advance_one_tick({});
  expect(source_next.committed && cold_next.committed &&
             source_next.canonical_hash == cold_next.canonical_hash,
         "population-admitted v8 cold continuation remains deterministic");

  const std::size_t witness_flag = population_admission_flag_offset(bytes);
  std::vector<std::byte> raw_digest_tamper = bytes;
  // The receipt digest follows the admitted flag, contract version, and
  // canonical-size fields. Recompute only the envelope checksum: the state
  // digest must reject this byte-level witness corruption before publication.
  raw_digest_tamper[witness_flag + 1U + 8U] ^= std::byte{1};
  replace_u64(raw_digest_tamper, 28U,
              payload_checksum(std::span(raw_digest_tamper).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  const auto decoded_before_raw_tamper = decoded.base_state.state_digest;
  expect(latticewake::persistence::decode_resumable_save(raw_digest_tamper,
                                                         decoded) ==
                 ArtifactError::InvalidPayload &&
             decoded.base_state.state_digest == decoded_before_raw_tamper,
         "raw population witness digest byte tamper rejects without publishing output");

  const auto before = cold.canonical_hash();
  const auto expect_import_rejected = [&](ResumableSave forged,
                                          std::string_view label) {
    forged.base_state.state_digest =
        latticewake::sim::checkpoint::compute_base_state_digest(forged.base_state);
    expect(latticewake::persistence::import_resumable_save(forged, cold) ==
               ArtifactError::CheckpointRejected &&
               cold.canonical_hash() == before,
           label);
  };
  auto wrong_digest = decoded;
  wrong_digest.base_state.d4.population_admission.receipt.canonical_digest ^= 1U;
  expect_import_rejected(wrong_digest,
                         "population receipt digest tamper rejects atomically after redigest");
  auto wrong_role = decoded;
  wrong_role.base_state.d4.population_admission.bindings[1].resident_role =
      latticewake::actors::population::ResidentRoleV1::Civilian;
  wrong_role.base_state.d4.population_admission.bindings[1].canonical_digest =
      population_binding_digest(wrong_role.base_state.d4.population_admission.bindings[1]);
  wrong_role.base_state.d4.population_admission.receipt.canonical_digest =
      population_result_digest(wrong_role.base_state.d4.population_admission);
  expect_import_rejected(wrong_role,
                         "population role tamper rejects atomically after redigest");
  auto wrong_head = decoded;
  ++wrong_head.base_state.d4.population_admission.bindings[0].issuer_sequence_head;
  wrong_head.base_state.d4.population_admission.bindings[0].canonical_digest =
      population_binding_digest(wrong_head.base_state.d4.population_admission.bindings[0]);
  wrong_head.base_state.d4.population_admission.receipt.canonical_digest =
      population_result_digest(wrong_head.base_state.d4.population_admission);
  expect_import_rejected(wrong_head,
                         "population issuer-head tamper rejects atomically after redigest");
  auto wrong_count = decoded;
  wrong_count.base_state.d4.population_admission.receipt.binding_count = 1U;
  wrong_count.base_state.d4.population_admission.receipt.canonical_digest =
      population_result_digest(wrong_count.base_state.d4.population_admission);
  expect_import_rejected(wrong_count,
                         "population binding-count tamper rejects atomically after redigest");
  auto wrong_identity = decoded;
  ++wrong_identity.base_state.d4.population_admission.bindings[1].resident_identity;
  wrong_identity.base_state.d4.population_admission.bindings[1].canonical_digest =
      population_binding_digest(wrong_identity.base_state.d4.population_admission.bindings[1]);
  wrong_identity.base_state.d4.population_admission.receipt.canonical_digest =
      population_result_digest(wrong_identity.base_state.d4.population_admission);
  expect_import_rejected(wrong_identity,
                         "population identity tamper rejects atomically after redigest");

  std::vector<std::byte> truncated = bytes;
  truncated.pop_back();
  const auto preserved = decoded.base_state.state_digest;
  expect(latticewake::persistence::decode_resumable_save(truncated, decoded) ==
                 ArtifactError::Truncated &&
             decoded.base_state.state_digest == preserved,
         "truncated population witness artifact leaves decoder output unchanged");

  // v5/v6 had no admission field.  Convert an explicitly absent v7 image by
  // removing precisely its false flag and recomputing the historical digest;
  // a populated witness is never eligible for this conversion.
  Simulation absent_source(config());
  ResumableSave absent{};
  expect(absent_source.export_base_state(absent.base_state) &&
             !absent.base_state.d4.population_admitted,
         "legacy transport fixture has the explicit absent population image");
  std::vector<std::byte> absent_v7;
  expect(latticewake::persistence::encode_resumable_save(absent, absent_v7) ==
             ArtifactError::None,
         "legacy transport fixture first writes a canonical v8 image");
  for (const std::uint16_t version : {std::uint16_t{5}, std::uint16_t{6}}) {
    std::vector<std::byte> legacy = absent_v7;
    const std::size_t v8_flag = population_admission_flag_offset(legacy);
    const std::size_t state = latticewake::persistence::kArtifactHeaderBytes + 12U;
    const std::size_t profile = state + 4U + 36U;
    const std::size_t issuer_count = state + 4U + 37U + 32U + 149U + 68U +
        4U + static_cast<std::size_t>(read_u32(legacy,
            state + 4U + 37U + 32U + 149U + 68U)) * 8U;
    expect(legacy[v8_flag] == std::byte{0},
           "legacy transport conversion locates the v8 false admission flag");
    // v5/v6 carried neither the profile byte nor v8's reserved issuer tail.
    legacy.erase(legacy.begin() + static_cast<std::ptrdiff_t>(profile));
    const std::size_t v7_issuer_count = issuer_count - 1U;
    replace_u32(legacy, v7_issuer_count, 4U);
    const std::size_t tail = v7_issuer_count + 4U + 4U * 8U;
    legacy.erase(legacy.begin() + static_cast<std::ptrdiff_t>(tail),
                 legacy.begin() + static_cast<std::ptrdiff_t>(tail + 4U * 8U));
    const std::size_t flag = v8_flag - 1U - 4U * 8U;
    expect(legacy[flag] == std::byte{0},
           "legacy transport conversion locates the false admission flag");
    legacy.erase(legacy.begin() + static_cast<std::ptrdiff_t>(flag));
    if (version == 5U) {
      constexpr std::size_t kDisabledClimateWireBytes = 101U;
      constexpr std::size_t kReturnVowWireBytes = 308U;
      constexpr std::size_t kDigestWireBytes = 16U;
      const std::size_t return_vow = legacy.size() - kDigestWireBytes -
          kDisabledClimateWireBytes - kReturnVowWireBytes;
      legacy.erase(legacy.begin() + static_cast<std::ptrdiff_t>(return_vow),
                   legacy.begin() + static_cast<std::ptrdiff_t>(
                       return_vow + kReturnVowWireBytes));
    }
    legacy[latticewake::persistence::kArtifactHeaderBytes + 6U] =
        static_cast<std::byte>(version);
    replace_u32(legacy, latticewake::persistence::kArtifactHeaderBytes + 8U,
                static_cast<std::uint32_t>(legacy.size() -
                                           latticewake::persistence::kArtifactHeaderBytes -
                                           12U));
    replace_u32(legacy, 24U,
                static_cast<std::uint32_t>(legacy.size() -
                                           latticewake::persistence::kArtifactHeaderBytes));
    auto legacy_state = absent.base_state;
    legacy_state.version = version;
    legacy_state.state_digest =
        latticewake::sim::checkpoint::compute_base_state_digest(legacy_state);
    replace_u32(legacy, latticewake::persistence::kArtifactHeaderBytes + 12U,
                legacy_state.version);
    replace_u64(legacy, legacy.size() - 8U, legacy_state.state_digest);
    replace_u64(legacy, 28U,
                payload_checksum(std::span(legacy).subspan(
                    latticewake::persistence::kArtifactHeaderBytes)));
    ResumableSave legacy_decoded{};
    Simulation legacy_cold(config());
    const auto expected_schema = version == 5U
        ? latticewake::persistence::ResumableSaveSourceSchema::CanonicalBaseStateV5
        : latticewake::persistence::ResumableSaveSourceSchema::CanonicalBaseStateV6;
    const ArtifactError decoded_status =
        latticewake::persistence::decode_resumable_save(legacy, legacy_decoded);
    expect(decoded_status == ArtifactError::None,
           version == 5U ? "v5 absent witness decodes" : "v6 absent witness decodes");
    expect(decoded_status == ArtifactError::None &&
               legacy_decoded.source_schema == expected_schema &&
               !legacy_decoded.base_state.d4.population_admitted,
           version == 5U ? "v5 absent witness migrates canonically"
                         : "v6 absent witness migrates canonically");
    const ArtifactError imported_status = decoded_status == ArtifactError::None
        ? latticewake::persistence::import_resumable_save(legacy_decoded, legacy_cold)
        : ArtifactError::InvalidPayload;
    expect(imported_status == ArtifactError::None &&
               legacy_cold.canonical_hash() == absent_source.canonical_hash(),
           version == 5U ? "v5 absent witness imports canonically"
                         : "v6 absent witness imports canonically");
  }

  std::vector<std::byte> v7 = absent_v7;
  const std::size_t v7_state_offset =
      latticewake::persistence::kArtifactHeaderBytes + 12U;
  const std::size_t v7_profile = v7_state_offset + 4U + 36U;
  const std::size_t v7_issuer_count = v7_state_offset + 4U + 37U + 32U + 149U + 68U +
      4U + static_cast<std::size_t>(read_u32(v7,
          v7_state_offset + 4U + 37U + 32U + 149U + 68U)) * 8U - 1U;
  v7.erase(v7.begin() + static_cast<std::ptrdiff_t>(v7_profile));
  replace_u32(v7, v7_issuer_count, 4U);
  const std::size_t v7_tail = v7_issuer_count + 4U + 4U * 8U;
  v7.erase(v7.begin() + static_cast<std::ptrdiff_t>(v7_tail),
           v7.begin() + static_cast<std::ptrdiff_t>(v7_tail + 4U * 8U));
  v7[latticewake::persistence::kArtifactHeaderBytes + 6U] = std::byte{7};
  replace_u32(v7, latticewake::persistence::kArtifactHeaderBytes + 8U,
              static_cast<std::uint32_t>(v7.size() -
                  latticewake::persistence::kArtifactHeaderBytes - 12U));
  replace_u32(v7, 24U, static_cast<std::uint32_t>(v7.size() -
      latticewake::persistence::kArtifactHeaderBytes));
  auto v7_state = absent.base_state;
  v7_state.version = 7U;
  v7_state.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(v7_state);
  replace_u32(v7, latticewake::persistence::kArtifactHeaderBytes + 12U,
              v7_state.version);
  replace_u64(v7, v7.size() - 8U, v7_state.state_digest);
  replace_u64(v7, 28U, payload_checksum(std::span(v7).subspan(
      latticewake::persistence::kArtifactHeaderBytes)));
  ResumableSave v7_decoded{};
  expect(latticewake::persistence::decode_resumable_save(v7, v7_decoded) ==
             ArtifactError::None &&
             v7_decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::CanonicalBaseStateV7 &&
             v7_decoded.base_state.version == 8U &&
             v7_decoded.base_state.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair &&
             v7_decoded.base_state.issuer_sequences[7] == 0U,
         "v7 digest transport normalizes profile and reserved lanes into v8");

  // This is a bounded transport regression, not a frozen historical corpus:
  // retain the pre-v5 default images while projecting the v8 container into
  // the v4 wire shape (v7 embedded digest domain, four issuer lanes).
  std::vector<std::byte> v4 = absent_v7;
  const std::size_t v8_flag = population_admission_flag_offset(v4);
  const std::size_t state = latticewake::persistence::kArtifactHeaderBytes + 12U;
  const std::size_t profile = state + 4U + 36U;
  const std::size_t issuer_count = state + 4U + 37U + 32U + 149U + 68U +
      4U + static_cast<std::size_t>(read_u32(v4,
          state + 4U + 37U + 32U + 149U + 68U)) * 8U;
  v4.erase(v4.begin() + static_cast<std::ptrdiff_t>(profile));
  const std::size_t v4_issuer_count = issuer_count - 1U;
  replace_u32(v4, v4_issuer_count, 4U);
  const std::size_t tail = v4_issuer_count + 4U + 4U * 8U;
  v4.erase(v4.begin() + static_cast<std::ptrdiff_t>(tail),
           v4.begin() + static_cast<std::ptrdiff_t>(tail + 4U * 8U));
  const std::size_t flag = v8_flag - 1U - 4U * 8U;
  v4.erase(v4.begin() + static_cast<std::ptrdiff_t>(flag));
  constexpr std::size_t kDisabledClimateWireBytes = 101U;
  constexpr std::size_t kReturnVowWireBytes = 308U;
  constexpr std::size_t kCompletionWireBytes = 57U;
  constexpr std::size_t kDigestWireBytes = 16U;
  std::size_t return_vow = v4.size() - kDigestWireBytes -
      kDisabledClimateWireBytes - kReturnVowWireBytes;
  v4.erase(v4.begin() + static_cast<std::ptrdiff_t>(return_vow),
           v4.begin() + static_cast<std::ptrdiff_t>(
               return_vow + kReturnVowWireBytes));
  const std::size_t completion = v4.size() - kDigestWireBytes -
      kDisabledClimateWireBytes - kCompletionWireBytes;
  v4.erase(v4.begin() + static_cast<std::ptrdiff_t>(completion),
           v4.begin() + static_cast<std::ptrdiff_t>(
               completion + kCompletionWireBytes));
  v4[latticewake::persistence::kArtifactHeaderBytes + 6U] = std::byte{4};
  replace_u32(v4, latticewake::persistence::kArtifactHeaderBytes + 8U,
              static_cast<std::uint32_t>(v4.size() -
                  latticewake::persistence::kArtifactHeaderBytes - 12U));
  replace_u32(v4, 24U, static_cast<std::uint32_t>(v4.size() -
      latticewake::persistence::kArtifactHeaderBytes));
  auto v4_state = absent.base_state;
  v4_state.version = 7U;
  v4_state.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(v4_state);
  replace_u32(v4, latticewake::persistence::kArtifactHeaderBytes + 12U,
              v4_state.version);
  replace_u64(v4, v4.size() - 8U, v4_state.state_digest);
  replace_u64(v4, 28U, payload_checksum(std::span(v4).subspan(
      latticewake::persistence::kArtifactHeaderBytes)));
  ResumableSave v4_decoded{};
  expect(latticewake::persistence::decode_resumable_save(v4, v4_decoded) ==
             ArtifactError::None &&
             v4_decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::CanonicalBaseStateV4 &&
             v4_decoded.base_state.version == 8U &&
             v4_decoded.base_state.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair &&
             v4_decoded.base_state.issuer_sequences[4] == 0U,
         "v4 embedded-v7 digest transport normalizes to v8 LegacyPair safely");
}

void test_resumable_return_vow_wire_is_complete_and_atomic() {
  Simulation source(config());
  const std::array move = {command_for(1U, 1U, ActionKind::MovePositiveAxis0)};
  expect(source.advance_one_tick(move).committed,
         "Return Vow persistence fixture reaches the forward seam");
  const std::array forward = {transition_command(2U, 2U,
                                                   source.preview_d4_transition())};
  expect(source.advance_one_tick(forward).committed && source.advance_one_tick({}).committed,
         "Return Vow persistence fixture settles the forward path");
  const std::array returned = {transition_command(4U, 3U,
                                                    source.preview_d4_transition())};
  expect(source.advance_one_tick(returned).committed && source.advance_one_tick({}).committed,
         "Return Vow persistence fixture settles the inverse path");

  latticewake::sim::checkpoint::CanonicalBaseState state{};
  expect(source.export_base_state(state) && state.d4.return_vow.forward_settled &&
             state.d4.return_vow.return_settled,
         "Return Vow fixture exports settled canonical evidence");
  ResumableSave save{};
  save.base_state = state;
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_resumable_save(save, bytes) ==
             ArtifactError::None,
         "schema-v6 encodes the full Return Vow evidence image");
  ResumableSave decoded{};
  expect(latticewake::persistence::decode_resumable_save(bytes, decoded) ==
                 ArtifactError::None &&
             decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::
                     CanonicalBaseStateV8 &&
             decoded.base_state.d4.return_vow == state.d4.return_vow,
         "schema-v8 cold decode retains every Return Vow scalar and coordinate");
  Simulation cold(config());
  expect(latticewake::persistence::import_resumable_save(decoded, cold) ==
                 ArtifactError::None &&
             cold.canonical_hash() == source.canonical_hash(),
         "Return Vow cold import preserves the authoritative canonical hash");

  const std::size_t state_start = latticewake::persistence::kArtifactHeaderBytes + 12U;
  const std::size_t state_end = state_start +
      read_u32(bytes, latticewake::persistence::kArtifactHeaderBytes + 8U);
  constexpr std::size_t kDisabledClimateBytes = 101U;
  constexpr std::size_t kReturnVowBytes = 308U;
  constexpr std::size_t kDigestTailBytes = 16U;
  const std::size_t return_vow_start = state_end - kDigestTailBytes -
      kDisabledClimateBytes - kReturnVowBytes;
  const ResumableSave preserved = decoded;

  std::vector<std::byte> dirty_bool = bytes;
  dirty_bool[return_vow_start + 1U] = std::byte{2};
  replace_u64(dirty_bool, 28U,
              payload_checksum(std::span(dirty_bool).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(dirty_bool, decoded) ==
                 ArtifactError::InvalidPayload &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "dirty Return Vow bool is rejected atomically");

  std::vector<std::byte> truncated = bytes;
  truncated.pop_back();
  expect(latticewake::persistence::decode_resumable_save(truncated, decoded) ==
                 ArtifactError::Truncated &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "truncated Return Vow artifact leaves decoder output untouched");

  std::vector<std::byte> old_version = bytes;
  old_version[latticewake::persistence::kArtifactHeaderBytes + 6U] = std::byte{5};
  replace_u64(old_version, 28U,
              payload_checksum(std::span(old_version).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  expect(latticewake::persistence::decode_resumable_save(old_version, decoded) !=
                 ArtifactError::None &&
             decoded.base_state.state_digest == preserved.base_state.state_digest,
         "a v6 Return Vow artifact cannot be relabeled as the old schema");
}

void test_resumable_d5_campaign_v6_is_durable_and_non_downgradable() {
  const auto content = campaign_catalog();
  const auto evidence = campaign_worldgen(content);
  const auto climate_manifest = persistence_climate_manifest();
  const std::array climate_events = {
      persistence_climate_event(climate_manifest)};
  auto campaign_config = SimulationConfig{
      .session_id = 91U,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1U,
      .content_compatibility_generation = 1U,
      .content_setup = campaign_content_setup(content)};
  campaign_config.resident_profile = latticewake::sim::D4ResidentProfile::MixedSeven;
  campaign_config.climate_setup =
      climate_config(climate_manifest, climate_events).climate_setup;
  const auto mixed_bootstrap = mixed_bootstrap_fixture();
  Simulation live(campaign_config);
  expect(live.import_mixed_seven_bootstrap(mixed_bootstrap.proposal,
                                           mixed_bootstrap.receipt) ==
             latticewake::sim::MixedSevenBootstrapImportStatusV1::Imported,
         "D5 persistence fixture admits a sealed v10 MixedSeven anchor");
  latticewake::sim::checkpoint::CanonicalBaseState d4{};
  expect(live.snapshot().dimension == 4U && live.canonical_hash() != 0U,
         "D5 persistence fixture admits the climate-enabled D4 authority");
  const std::array move = {command_for(1U, 1U, ActionKind::MovePositiveAxis0)};
  const auto moved = live.advance_one_tick(move);
  expect(moved.committed && live.export_base_state(d4) &&
             d4.version == latticewake::sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion &&
             d4.d4.climate.enabled && d4.d4.climate.event_count != 0U,
         "D5 persistence fixture exports a climate-enabled v10 MixedSeven D4 anchor");
  latticewake::sim::D4ResumableClimateSetupImage exported_climate_setup{};
  expect(live.export_d4_resumable_climate_setup(exported_climate_setup),
         "D5 persistence fixture exports immutable climate startup material");
  const auto climate_setup =
      resumable_climate_setup_image(exported_climate_setup);
  const std::array forward = {
      transition_command(2U, 2U, live.preview_d4_transition())};
  const auto forward_committed = live.advance_one_tick(forward);
  const auto forward_settled = live.advance_one_tick({});
  const std::array returned = {
      transition_command(4U, 3U, live.preview_d4_transition())};
  const auto return_committed = live.advance_one_tick(returned);
  const auto return_settled = live.advance_one_tick({});
  expect(moved.committed && forward_committed.committed &&
             forward_settled.committed && return_committed.committed &&
             return_settled.committed && live.export_base_state(d4),
         "D5 persistence fixture fulfills the canonical Return Vow");
  const std::array restore_origin = {
      command_for(6U, 4U, ActionKind::MoveNegativeAxis0)};
  expect(live.advance_one_tick(restore_origin).committed &&
             live.export_base_state(d4),
         "D5 persistence fixture returns to the successor ingress coordinate");
  auto telegraph = objective_command(7U, 1U, 1U, ActionKind::TelegraphBossStrike,
                                     d4.d4.encounter);
  expect(live.advance_one_tick(std::span(&telegraph, 1U)).committed &&
             live.export_base_state(d4),
         "D5 persistence fixture telegraphs boss");
  auto guard = objective_command(8U, 0U, 5U, ActionKind::GuardObjective,
                                 d4.d4.encounter);
  expect(live.advance_one_tick(std::span(&guard, 1U)).committed &&
             live.export_base_state(d4),
         "D5 persistence fixture guards objective");
  auto strike = objective_command(9U, 1U, 2U, ActionKind::CommitBossStrike,
                                  d4.d4.encounter);
  const auto strike_receipt = live.advance_one_tick(std::span(&strike, 1U));
  expect(strike_receipt.committed,
         "D5 persistence fixture completes D4 objective");
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const progression::D5CutoverRequest cutover{
      .expected_d4_canonical_hash = live.canonical_hash(),
      .world_candidate = &evidence.candidate,
      .world_admission = &evidence.admission,
      .projection = {.schema_id = policy.projection.schema_id,
                     .hidden_axis_mask = policy.projection.hidden_axis_mask,
                     .route_preview_capacity = policy.projection.required_route_previews,
                     .disclosure_flags = policy.projection.disclosure_flags}};
  const auto d5_cutover_status = live.cut_over_to_d5(cutover);
  expect(d5_cutover_status == progression::D4ToD5CutoverStatus::CutOver,
         "completed D4 fixture enters a single D5 campaign authority");
  auto consequence = live.campaign_snapshot();
  expect(live.confront_d5_deception(consequence.campaign_hash,
                                    consequence.d5_evidence_chain_head) ==
             progression::D5DeceptionStatus::Confronted,
         "D5 persistence fixture records the harmed faction confrontation");
  consequence = live.campaign_snapshot();
  expect(live.choose_d5_aftermath(
             progression::D5AftermathChoice::BindWitness,
             consequence.campaign_hash, consequence.d5_consequence_head) ==
             progression::D5ConsequenceStatus::Selected,
         "D5 persistence fixture records its explicit witness aftermath");
  const auto verify_phase = [&](std::string_view name) {
    progression::CampaignStateImage image{};
    ResumableSave phase_save{};
    phase_save.phase = progression::CampaignPhase::D5;
    phase_save.source_schema =
        latticewake::persistence::ResumableSaveSourceSchema::CampaignStateV11;
    std::vector<std::byte> phase_bytes;
    ResumableSave phase_decoded{};
    Simulation phase_cold(campaign_config);
    const bool exported = live.export_campaign_state(image);
    if (exported) {
      phase_save.base_state = image.d4_anchor;
      phase_save.campaign_state =
          std::make_shared<progression::CampaignStateImage>(image);
      phase_save.climate_setup = climate_setup;
    }
    expect(exported &&
               latticewake::persistence::encode_resumable_save(phase_save, phase_bytes) ==
                   ArtifactError::None &&
               latticewake::persistence::decode_resumable_save(phase_bytes, phase_decoded) ==
                   ArtifactError::None &&
               latticewake::persistence::import_resumable_save(phase_decoded, phase_cold) ==
                   ArtifactError::None &&
               phase_cold.canonical_hash() == live.canonical_hash() &&
               phase_cold.campaign_snapshot().d5.transit_phase ==
                   live.campaign_snapshot().d5.transit_phase,
           name);
  };
  verify_phase("D5 schema-v6 cold-restores the unselected route phase");
  const auto route = live.d5_route_previews()[0];
  expect(route.ready && live.submit_d5_intent({.kind = progression::D5IntentKind::SelectRoute,
                                                .route_id = route.route_id,
                                                .authority_head = route.authority_head}).status ==
                              progression::D5IntentStatus::Committed,
         "D5 persistence fixture saves an active selected route");
  verify_phase("D5 schema-v6 cold-restores the selected route phase");
  const auto pre_save_hash = live.canonical_hash();
  progression::CampaignStateImage campaign{};
  expect(live.export_campaign_state(campaign) && campaign.campaign_hash == pre_save_hash,
         "D5 export carries immutable anchor and current campaign hash");
  auto hostile_campaign = campaign;
  const auto hostile_lane = 3U;
  const auto hostile_slot =
      hostile_campaign.d4_anchor.d4.mixed_binding.lanes[hostile_lane]
          .actor.slot;
  ++hostile_campaign.d4_anchor.d4.roster.slots[hostile_slot]
        .actor.archetype.stable_id;
  auto& hostile_binding_receipt =
      hostile_campaign.d4_anchor.d4.mixed_binding_receipt;
  hostile_binding_receipt.roster_digest = v10_image_roster_digest(
      hostile_campaign.d4_anchor.d4.mixed_binding,
      hostile_campaign.d4_anchor.d4.roster);
  reseal_v10_binding_receipt(hostile_binding_receipt);
  hostile_campaign.d4_anchor.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(
          hostile_campaign.d4_anchor);
  hostile_campaign.completion.d4_state_digest =
      hostile_campaign.d4_anchor.state_digest;
  hostile_campaign.completion.attestation_digest =
      progression::compute_d4_completion_attestation_digest(
          hostile_campaign.completion);
  progression::D4ToD5CampaignCutover hostile_import_target{};
  expect(hostile_import_target.import_state(hostile_campaign) ==
                 progression::CampaignStateImportStatus::InvalidCompletion &&
             hostile_import_target.phase() == progression::CampaignPhase::D4 &&
             hostile_import_target.campaign_hash() == 0U,
         "public campaign import rejects a coherently re-sealed v10 roster archetype forgery atomically");
  ResumableSave save{};
  save.phase = progression::CampaignPhase::D5;
  save.source_schema = latticewake::persistence::ResumableSaveSourceSchema::CampaignStateV11;
  save.base_state = campaign.d4_anchor;
  save.campaign_state = std::make_shared<progression::CampaignStateImage>(campaign);
  save.climate_setup = climate_setup;
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_resumable_save(save, bytes) == ArtifactError::None,
         "schema-v6 writer emits D4 anchor plus D5 successor delta");
  ResumableSave decoded{};
  expect(latticewake::persistence::decode_resumable_save(bytes, decoded) == ArtifactError::None &&
             decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::CampaignStateV11 &&
             decoded.phase == progression::CampaignPhase::D5 &&
             decoded.campaign_state != nullptr &&
             decoded.campaign_state->campaign_hash == pre_save_hash,
         "schema-v9 cold decoder preserves phase and campaign identity");
  Simulation cold(campaign_config);
  expect(latticewake::persistence::import_resumable_save(decoded, cold) == ArtifactError::None &&
             cold.campaign_phase() == progression::CampaignPhase::D5 &&
             cold.canonical_hash() == live.canonical_hash(),
         "D5 campaign cold restores through private campaign admission");

  // A cold D5 load has no trustworthy D4 command prefix. Its verified campaign
  // image must therefore root a new replay segment before the first successor
  // intent, rather than allowing a continuation to commit without a witness.
  Simulation segment_cold(campaign_config);
  expect(latticewake::persistence::import_resumable_save(decoded, segment_cold) ==
                 ArtifactError::None,
         "D5 replay segment fixture cold-imports the durable campaign anchor");
  const auto segment_campaign = segment_cold.campaign_snapshot().d5;
  const auto segment_transition = policy.routes[0].steps[0].transition_id;
  const progression::D5Intent segment_step{
      .kind = progression::D5IntentKind::TraverseOrdinaryEdge,
      .route_id = segment_campaign.selected_route_id,
      .transition_id = segment_transition,
      .authority_head = segment_campaign.canonical_head};
  const auto segment_receipt = segment_cold.submit_d5_intent(segment_step);
  latticewake::sim::D5ReplayTranscript segment_transcript{};
  const bool exported_segment =
      segment_cold.export_d5_replay_transcript(segment_transcript);
  expect(segment_campaign.selected_route_id == route.route_id,
         "cold D5 continuation preserves the selected legal route");
  expect(segment_receipt.status == progression::D5IntentStatus::Committed,
         "cold D5 continuation commits its first successor intent");
  expect(exported_segment, "cold D5 continuation exports a replay segment");
  expect(segment_transcript.segment_anchor.has_value(),
         "cold D5 continuation retains its verified campaign anchor");
  expect(segment_transcript.segment_anchor.has_value() &&
             segment_transcript.segment_anchor->d4_anchor.d4.climate.enabled &&
             segment_transcript.segment_climate_setup.has_value() &&
             segment_transcript.segment_climate_setup->manifest_digest ==
                 climate_manifest.canonical_digest,
         "cold D5 continuation carries climate startup material with its enabled anchor");
  expect(segment_transcript.intents.size() == 1U &&
             segment_transcript.final_canonical_hash == segment_cold.canonical_hash(),
         "cold D5 continuation retains a rooted replay segment after its first intent");
  if (!segment_transcript.segment_anchor.has_value() ||
      segment_transcript.intents.size() != 1U) {
    return;
  }
  Replay continuation{.configuration = campaign_config};
  // Replay metadata has no setup image. The imported segment anchor carries
  // the complete climate setup, so its outer configuration remains the
  // pointer-free campaign identity.
  continuation.configuration.climate_setup = {};
  std::shared_ptr<const latticewake::persistence::ResumableClimateSetup>
      segment_climate_setup;
  if (segment_transcript.segment_climate_setup.has_value()) {
    auto setup = std::make_shared<latticewake::persistence::ResumableClimateSetup>();
    const auto& source = *segment_transcript.segment_climate_setup;
    setup->manifest = source.manifest;
    setup->evolution_contract_version = source.evolution_contract_version;
    setup->manifest_digest = source.manifest_digest;
    setup->input_digest = source.input_digest;
    setup->output_digest = source.output_digest;
    setup->universe_tick = source.universe_tick;
    setup->deterministic_seed = source.deterministic_seed;
    setup->scalar_cpu_fallback_complete = source.scalar_cpu_fallback_complete;
    setup->emitted_event_count = source.emitted_event_count;
    setup->emitted_events = source.emitted_events;
    segment_climate_setup = std::move(setup);
  }
  continuation.d5_segment_anchor = {
      .campaign = *segment_transcript.segment_anchor,
      .climate_setup = std::move(segment_climate_setup),
      .root_campaign_hash = segment_transcript.segment_anchor->campaign_hash};
  continuation.d5_intents = {{.sequence = 1U,
                              .intent = segment_transcript.intents[0].intent,
                              .canonical_hash =
                                  segment_transcript.intents[0].canonical_hash}};
  continuation.d5_final_checkpoint = {
      .intent_count = 1U,
      .canonical_hash = segment_transcript.final_canonical_hash};
  std::vector<std::byte> continuation_bytes;
  Replay continuation_decoded{};
  latticewake::sim::ImmutableSnapshot continuation_replayed{};
  const auto continuation_encoded =
      latticewake::persistence::encode_replay(continuation, continuation_bytes);
  const auto continuation_decoded_result =
      continuation_encoded == ArtifactError::None
          ? latticewake::persistence::decode_replay(continuation_bytes, continuation_decoded)
          : continuation_encoded;
  const auto continuation_replayed_result =
      continuation_decoded_result == ArtifactError::None
          ? latticewake::persistence::replay_cold(continuation_decoded, continuation_replayed)
          : continuation_decoded_result;
  expect(continuation_encoded == ArtifactError::None,
         "imported D5 replay segment encodes");
  expect(continuation_decoded_result == ArtifactError::None &&
             continuation_decoded.d5_segment_anchor.has_value() &&
             !continuation_decoded.d5_cutover.has_value(),
         "imported D5 replay segment decodes its distinct root");
  expect(continuation_replayed_result == ArtifactError::None &&
             continuation_replayed.canonical_hash == segment_cold.canonical_hash(),
         "imported D5 replay segment cold-replays to exact campaign parity");
  bool segment_decode_eventually_succeeds = false;
  for (std::ptrdiff_t failure_index = 0; failure_index < 256; ++failure_index) {
    Replay allocation_sentinel{};
    allocation_sentinel.configuration.session_id = UINT64_C(0xa55aa55a);
    allocation_fault::fail_after = failure_index;
    const auto allocation_result = latticewake::persistence::decode_replay(
        continuation_bytes, allocation_sentinel);
    allocation_fault::fail_after = -1;
    if (allocation_result == ArtifactError::None) {
      expect(allocation_sentinel.d5_segment_anchor.has_value(),
             "climate D5 segment decoder eventually succeeds under allocation sweep");
      segment_decode_eventually_succeeds = true;
      break;
    }
    expect(allocation_result == ArtifactError::AllocationFailure &&
               allocation_sentinel.configuration.session_id ==
                   UINT64_C(0xa55aa55a) &&
               !allocation_sentinel.d5_segment_anchor.has_value(),
           "climate D5 segment decode allocation failure is atomic");
  }
  expect(segment_decode_eventually_succeeds,
         "climate D5 segment allocation sweep reaches a successful decode");
  std::vector<std::byte> climate_identity_pattern;
  if (segment_transcript.segment_climate_setup.has_value()) {
    const auto& setup = *segment_transcript.segment_climate_setup;
    write_u32(climate_identity_pattern, setup.evolution_contract_version);
    write_u64(climate_identity_pattern, setup.manifest_digest);
    write_u64(climate_identity_pattern, setup.input_digest);
    write_u64(climate_identity_pattern, setup.output_digest);
    write_u64(climate_identity_pattern, setup.universe_tick);
    write_u64(climate_identity_pattern, setup.deterministic_seed);
    climate_identity_pattern.push_back(
        setup.scalar_cpu_fallback_complete ? std::byte{1} : std::byte{0});
    write_u32(climate_identity_pattern,
              static_cast<std::uint32_t>(setup.emitted_event_count));
  }
  auto hostile_climate_version_bytes = continuation_bytes;
  const auto climate_identity = std::search(
      hostile_climate_version_bytes.begin(), hostile_climate_version_bytes.end(),
      climate_identity_pattern.begin(), climate_identity_pattern.end());
  expect(!climate_identity_pattern.empty() &&
             climate_identity != hostile_climate_version_bytes.end(),
         "climate D5 segment wire exposes one exact setup identity for hostile testing");
  if (!climate_identity_pattern.empty() &&
      climate_identity != hostile_climate_version_bytes.end()) {
    const auto offset = static_cast<std::size_t>(
        climate_identity - hostile_climate_version_bytes.begin());
    replace_u32(hostile_climate_version_bytes, offset,
                segment_transcript.segment_climate_setup->evolution_contract_version + 1U);
    replace_u64(hostile_climate_version_bytes, 28U,
                payload_checksum(std::span(hostile_climate_version_bytes).subspan(
                    latticewake::persistence::kArtifactHeaderBytes)));
    Replay hostile_climate_version{};
    expect(latticewake::persistence::decode_replay(hostile_climate_version_bytes,
                                                    hostile_climate_version) ==
               ArtifactError::None,
           "re-checksummed climate-version hostile wire reaches semantic admission");
    const auto hostile_climate_sentinel = continuation_replayed;
    expect(latticewake::persistence::replay_cold(hostile_climate_version,
                                                  continuation_replayed) ==
                   ArtifactError::CheckpointRejected &&
               continuation_replayed.canonical_hash ==
                   hostile_climate_sentinel.canonical_hash,
           "cold replay rejects a re-checksummed climate contract relabel atomically");
    latticewake::persistence::replay_player::ReplayPlayerV1 hostile_player;
    const auto hostile_player_load =
        hostile_player.load(hostile_climate_version_bytes);
    const auto hostile_player_advance = hostile_player.advance();
    expect(hostile_player_load.status ==
                   latticewake::persistence::replay_player::ReplayPlayerStatusV1::Ready &&
               hostile_player_advance.status ==
                   latticewake::persistence::replay_player::ReplayPlayerStatusV1::
                       ReplayRejected &&
               hostile_player_advance.artifact_error ==
                   ArtifactError::CheckpointRejected,
           "ReplayPlayer rejects a re-checksummed climate contract relabel");
  }
  latticewake::persistence::replay_player::ReplayPlayerV1 segment_player;
  const auto segment_loaded = segment_player.load(continuation_bytes);
  const auto segment_root = segment_player.advance();
  const auto segment_terminal = segment_player.advance();
  const auto segment_restarted = segment_player.restart();
  const auto segment_root_restarted = segment_player.advance();
  const auto segment_terminal_restarted = segment_player.advance();
  const std::uint64_t segment_root_hash =
      segment_transcript.segment_anchor.has_value()
          ? segment_transcript.segment_anchor->campaign_hash
          : 0U;
  expect(segment_loaded.status ==
                 latticewake::persistence::replay_player::ReplayPlayerStatusV1::Ready &&
             segment_root.status ==
                 latticewake::persistence::replay_player::ReplayPlayerStatusV1::Advanced &&
             segment_root.snapshot.dimension == 5U &&
             segment_root.canonical_hash == segment_root_hash &&
             segment_terminal.status ==
                 latticewake::persistence::replay_player::ReplayPlayerStatusV1::Terminal &&
             segment_terminal.canonical_hash == segment_cold.canonical_hash() &&
             segment_restarted.status ==
                 latticewake::persistence::replay_player::ReplayPlayerStatusV1::Ready &&
             segment_root_restarted.status ==
                 latticewake::persistence::replay_player::ReplayPlayerStatusV1::Advanced &&
             segment_root_restarted.canonical_hash == segment_root_hash &&
             segment_terminal_restarted.status ==
                 latticewake::persistence::replay_player::ReplayPlayerStatusV1::Terminal &&
             segment_terminal_restarted.canonical_hash == segment_cold.canonical_hash(),
         "ReplayPlayer loads, advances, and restarts an imported D5 segment");
  const auto retained_replay = continuation_replayed;
  auto hostile_anchor = continuation_decoded;
  ++hostile_anchor.d5_segment_anchor->campaign.worldgen_link.world_candidate_digest;
  expect(latticewake::persistence::replay_cold(hostile_anchor,
                                                continuation_replayed) ==
                 ArtifactError::CheckpointRejected &&
             continuation_replayed.canonical_hash == retained_replay.canonical_hash,
         "hostile imported campaign anchor rejects before replay publication");
  auto hostile_receipt = continuation_decoded;
  ++hostile_receipt.d5_segment_anchor->campaign.completion.attestation_digest;
  expect(latticewake::persistence::replay_cold(hostile_receipt,
                                                continuation_replayed) ==
                 ArtifactError::CheckpointRejected &&
             continuation_replayed.canonical_hash == retained_replay.canonical_hash,
         "hostile imported completion receipt rejects before replay publication");
  allocation_fault::fail_after = 0;
  const auto allocation_replay = latticewake::persistence::replay_cold(
      continuation_decoded, continuation_replayed);
  allocation_fault::fail_after = -1;
  expect(allocation_replay == ArtifactError::AllocationFailure &&
             continuation_replayed.canonical_hash == retained_replay.canonical_hash,
         "cold segment allocation failure leaves replay output untouched");
  const auto selected = live.campaign_snapshot().d5;
  const auto cold_selected = cold.campaign_snapshot().d5;
  const auto transition = policy.routes[0].steps[0].transition_id;
  const auto live_step = live.submit_d5_intent({.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                                                 .route_id = route.route_id,
                                                 .transition_id = transition,
                                                 .authority_head = selected.canonical_head});
  const auto cold_step = cold.submit_d5_intent({.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                                                 .route_id = route.route_id,
                                                 .transition_id = transition,
                                                 .authority_head = cold_selected.canonical_head});
  expect(live_step.status == progression::D5IntentStatus::Committed &&
             cold_step.status == progression::D5IntentStatus::Committed &&
             cold.canonical_hash() == live.canonical_hash() &&
             cold.canonical_hash() != pre_save_hash,
         "D5 continuation advances the authoritative campaign hash identically");
  verify_phase("D5 schema-v6 cold-restores the ordinary-edge phase");
  const auto seam = live.preview_d5_seam(route.route_id);
  expect(seam.ready &&
             live.submit_d5_intent({.kind = progression::D5IntentKind::CommitSeam,
                                    .route_id = route.route_id,
                                    .transition_id = seam.plan.seam_id,
                                    .authority_head = live.campaign_snapshot().d5.canonical_head,
                                    .target_tick = live.campaign_snapshot().d5.tick}).status ==
                 progression::D5IntentStatus::Committed,
         "D5 persistence fixture enters a seam transit phase");
  verify_phase("D5 schema-v6 cold-restores the in-transit seam phase");
  expect(live.submit_d5_intent({.kind = progression::D5IntentKind::SettleTransit,
                                .route_id = route.route_id,
                                .authority_head = live.campaign_snapshot().d5.canonical_head,
                                .target_tick = seam.plan.arrival_tick}).status ==
                 progression::D5IntentStatus::Committed,
         "D5 persistence fixture settles the route phase");
  verify_phase("D5 schema-v6 cold-restores the settled route phase");

  ResumableSave downgraded = save;
  downgraded.source_schema = latticewake::persistence::ResumableSaveSourceSchema::CanonicalBaseStateV5;
  std::vector<std::byte> sentinel = {std::byte{0x7c}};
  expect(latticewake::persistence::encode_resumable_save(downgraded, sentinel) ==
                 ArtifactError::InvalidPayload &&
             sentinel == std::vector<std::byte>{std::byte{0x7c}},
         "D5 state cannot be downgraded into a schema-v5 writer");
  auto forged = std::make_shared<progression::CampaignStateImage>(*decoded.campaign_state);
  ++forged->worldgen_link.world_candidate_digest;
  decoded.campaign_state = forged;
  const auto before = cold.canonical_hash();
  expect(latticewake::persistence::import_resumable_save(decoded, cold) ==
                 ArtifactError::CheckpointRejected &&
             cold.canonical_hash() == before,
         "forged D5 worldgen receipt rejects atomically after cold decode");
}

Replay d5_campaign_replay(std::size_t route_index,
                          latticewake::sim::ImmutableSnapshot& expected) {
  const auto content = campaign_catalog();
  const auto evidence = campaign_worldgen(content);
  const SimulationConfig campaign_config{
      .session_id = 91U,
      .master_seed = 0x123456789abcdef0ULL,
      .ruleset_generation = 1U,
      .content_compatibility_generation = 1U,
      .content_setup = campaign_content_setup(content)};
  Simulation live(campaign_config);
  Replay replay{.configuration = campaign_config};
  latticewake::sim::checkpoint::CanonicalBaseState d4{};
  expect(live.export_base_state(d4), "campaign replay exports initial D4 state");
  const Command move = command_for(1U, 1U, ActionKind::MovePositiveAxis0);
  const auto move_receipt = live.advance_one_tick(std::span(&move, 1U));
  const Command forward = transition_command(2U, 2U, live.preview_d4_transition());
  const auto forward_receipt = live.advance_one_tick(std::span(&forward, 1U));
  const auto forward_settlement_receipt = live.advance_one_tick({});
  const Command returned = transition_command(4U, 3U, live.preview_d4_transition());
  const auto return_receipt = live.advance_one_tick(std::span(&returned, 1U));
  const auto return_settlement_receipt = live.advance_one_tick({});
  expect(move_receipt.committed && forward_receipt.committed &&
             forward_settlement_receipt.committed && return_receipt.committed &&
             return_settlement_receipt.committed && live.export_base_state(d4),
         "campaign replay records the complete Return Vow prefix");
  const Command restore_origin =
      command_for(6U, 4U, ActionKind::MoveNegativeAxis0);
  const auto origin_receipt =
      live.advance_one_tick(std::span(&restore_origin, 1U));
  expect(origin_receipt.committed && live.export_base_state(d4),
         "campaign replay records the return to the successor ingress coordinate");
  auto telegraph = objective_command(7U, 1U, 1U, ActionKind::TelegraphBossStrike,
                                    d4.d4.encounter);
  const auto telegraph_receipt = live.advance_one_tick(std::span(&telegraph, 1U));
  expect(live.export_base_state(d4), "campaign replay records telegraph state");
  auto guard = objective_command(8U, 0U, 5U, ActionKind::GuardObjective,
                                 d4.d4.encounter);
  const auto guard_receipt = live.advance_one_tick(std::span(&guard, 1U));
  expect(live.export_base_state(d4), "campaign replay records guard state");
  auto strike = objective_command(9U, 1U, 2U, ActionKind::CommitBossStrike,
                                  d4.d4.encounter);
  const auto strike_receipt = live.advance_one_tick(std::span(&strike, 1U));
  replay.ticks = {
      ReplayTick{.tick = 1U, .commands = {move}},
      ReplayTick{.tick = 2U, .commands = {forward}},
      ReplayTick{.tick = 3U, .commands = {}},
      ReplayTick{.tick = 4U, .commands = {returned}},
      ReplayTick{.tick = 5U, .commands = {}},
      ReplayTick{.tick = 6U, .commands = {restore_origin}},
      ReplayTick{.tick = 7U, .commands = {telegraph}},
      ReplayTick{.tick = 8U, .commands = {guard}},
      ReplayTick{.tick = 9U, .commands = {strike}},
  };
  replay.checkpoints = {
      HashCheckpoint{.tick = 1U, .canonical_hash = move_receipt.canonical_hash},
      HashCheckpoint{.tick = 2U, .canonical_hash = forward_receipt.canonical_hash},
      HashCheckpoint{.tick = 3U,
                     .canonical_hash = forward_settlement_receipt.canonical_hash},
      HashCheckpoint{.tick = 4U, .canonical_hash = return_receipt.canonical_hash},
      HashCheckpoint{.tick = 5U,
                     .canonical_hash = return_settlement_receipt.canonical_hash},
      HashCheckpoint{.tick = 6U, .canonical_hash = origin_receipt.canonical_hash},
      HashCheckpoint{.tick = 7U, .canonical_hash = telegraph_receipt.canonical_hash},
      HashCheckpoint{.tick = 8U, .canonical_hash = guard_receipt.canonical_hash},
      HashCheckpoint{.tick = 9U, .canonical_hash = strike_receipt.canonical_hash},
  };
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const progression::D5CutoverRequest cutover{
      .expected_d4_canonical_hash = live.canonical_hash(),
      .world_candidate = &evidence.candidate,
      .world_admission = &evidence.admission,
      .projection = {.schema_id = policy.projection.schema_id,
                     .hidden_axis_mask = policy.projection.hidden_axis_mask,
                     .route_preview_capacity = policy.projection.required_route_previews,
                     .disclosure_flags = policy.projection.disclosure_flags}};
  progression::D5ReplayCutoverImage cutover_image{};
  const bool cut_over =
      live.cut_over_to_d5(cutover) == progression::D4ToD5CutoverStatus::CutOver;
  auto consequence_before = live.campaign_snapshot();
  const bool confronted = cut_over &&
      live.confront_d5_deception(consequence_before.campaign_hash,
                                 consequence_before.d5_evidence_chain_head) ==
          progression::D5DeceptionStatus::Confronted;
  consequence_before = live.campaign_snapshot();
  const bool chose_aftermath = confronted &&
      live.choose_d5_aftermath(
          route_index == 0U ? progression::D5AftermathChoice::BindWitness
                            : progression::D5AftermathChoice::SealWake,
          consequence_before.campaign_hash,
          consequence_before.d5_consequence_head) ==
          progression::D5ConsequenceStatus::Selected;
  expect(telegraph_receipt.committed && guard_receipt.committed &&
             strike_receipt.committed && cut_over && chose_aftermath &&
             live.export_d5_replay_cutover(cutover_image),
         "campaign replay exports only simulation-admitted D4-to-D5 cutover input");
  replay.d5_cutover = cutover_image;
  const auto append_intent = [&](progression::D5Intent intent) {
    const auto receipt = live.submit_d5_intent(intent);
    expect(receipt.status == progression::D5IntentStatus::Committed,
           "campaign replay records a legal D5 intent");
    replay.d5_intents.push_back(
        {.sequence = static_cast<std::uint64_t>(replay.d5_intents.size()) + 1U,
         .intent = intent,
         .canonical_hash = live.canonical_hash()});
  };
  const auto route = live.d5_route_previews()[route_index];
  append_intent({.kind = progression::D5IntentKind::SelectRoute,
                 .route_id = route.route_id,
                 .authority_head = route.authority_head});
  const auto selected = live.campaign_snapshot().d5;
  append_intent({.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                 .route_id = route.route_id,
                 .transition_id = policy.routes[route_index].steps[0].transition_id,
                 .authority_head = selected.canonical_head});
  const auto seam = live.preview_d5_seam(route.route_id);
  const auto at_seam = live.campaign_snapshot().d5;
  append_intent({.kind = progression::D5IntentKind::CommitSeam,
                 .route_id = route.route_id,
                 .transition_id = seam.plan.seam_id,
                 .authority_head = at_seam.canonical_head,
                 .target_tick = at_seam.tick});
  const auto in_transit = live.campaign_snapshot().d5;
  append_intent({.kind = progression::D5IntentKind::SettleTransit,
                 .route_id = route.route_id,
                 .authority_head = in_transit.canonical_head,
                 .target_tick = seam.plan.arrival_tick});
  replay.d5_final_checkpoint = {
      .intent_count = replay.d5_intents.size(), .canonical_hash = live.canonical_hash()};
  expected = live.snapshot();
  return replay;
}

void test_d4_to_d5_campaign_replay_v2() {
  for (std::size_t route = 0; route < 2U; ++route) {
    latticewake::sim::ImmutableSnapshot expected{};
    const Replay source = d5_campaign_replay(route, expected);
    std::vector<std::byte> bytes;
    Replay decoded{};
    latticewake::sim::ImmutableSnapshot replayed{};
    const auto encoded_status = latticewake::persistence::encode_replay(source, bytes);
    const auto decoded_status = encoded_status == ArtifactError::None
                                    ? latticewake::persistence::decode_replay(bytes, decoded)
                                    : encoded_status;
    const auto replay_status = decoded_status == ArtifactError::None
                                   ? latticewake::persistence::replay_cold(decoded, replayed)
                                   : decoded_status;
    expect(encoded_status == ArtifactError::None &&
               bytes.size() <= latticewake::persistence::kMaximumArtifactHeaderBytes +
                                   latticewake::persistence::kMaximumArtifactPayloadBytes &&
               decoded_status == ArtifactError::None &&
               decoded.d5_cutover.has_value() && decoded.d5_final_checkpoint.has_value() &&
               replay_status == ArtifactError::None &&
               replayed.dimension == 5U && replayed.canonical_hash == expected.canonical_hash &&
               replayed.tick == expected.tick,
           route == 0U ? "replay-v2 cold replay completes D5 deadline-breach route"
                       : "replay-v2 cold replay completes D5 guarded-approach route");

    const auto untouched = replayed;
    Replay stale = decoded;
    ++stale.d5_cutover->expected_d4_canonical_hash;
    expect(latticewake::persistence::replay_cold(stale, replayed) ==
               ArtifactError::CheckpointRejected &&
               replayed.canonical_hash == untouched.canonical_hash,
           "stale trusted cutover input rejects atomically");
    Replay reordered = decoded;
    std::swap(reordered.d5_intents[0], reordered.d5_intents[1]);
    expect(latticewake::persistence::replay_cold(reordered, replayed) ==
               ArtifactError::SemanticOrder &&
               replayed.canonical_hash == untouched.canonical_hash,
           "reordered D5 intents reject before private authority mutation publishes");
    Replay duplicate = decoded;
    duplicate.d5_intents[1].sequence = duplicate.d5_intents[0].sequence;
    expect(latticewake::persistence::replay_cold(duplicate, replayed) ==
               ArtifactError::SemanticOrder &&
               replayed.canonical_hash == untouched.canonical_hash,
           "duplicate D5 intent sequence rejects atomically");
    Replay omitted = decoded;
    omitted.d5_intents.pop_back();
    expect(latticewake::persistence::replay_cold(omitted, replayed) ==
               ArtifactError::ReplayDiverged &&
               replayed.canonical_hash == untouched.canonical_hash,
           "omitted D5 intent fails the terminal active campaign checkpoint");
    Replay tampered = decoded;
    tampered.d5_intents.back().canonical_hash ^= UINT64_C(1);
    expect(latticewake::persistence::replay_cold(tampered, replayed) ==
               ArtifactError::ReplayDiverged &&
               replayed.canonical_hash == untouched.canonical_hash,
           "tampered sequential active campaign hash rejects atomically");
    Replay no_cutover = decoded;
    no_cutover.d5_cutover.reset();
    no_cutover.d5_final_checkpoint.reset();
    expect(latticewake::persistence::replay_cold(no_cutover, replayed) ==
               ArtifactError::InvalidPayload &&
               replayed.canonical_hash == untouched.canonical_hash,
           "D5 replay cannot downgrade to a D4-only command stream");
  }
}

void test_resumable_climate_wire_phases() {
  const auto manifest = persistence_climate_manifest();
  const std::array events = {persistence_climate_event(manifest)};
  const SimulationConfig climate_configuration = climate_config(manifest, events);

  const auto verify_phase = [&](Simulation& source, std::uint64_t expected_events,
                                std::string_view phase) {
    ResumableSave save;
    save.climate_setup = climate_setup_image(manifest, events);
    const auto setup_build = climate::make_climate_manifest(save.climate_setup->manifest);
    expect(setup_build.status == climate::ManifestStatus::Valid &&
               setup_build.manifest.has_value() &&
               setup_build.manifest->canonical_digest == manifest.canonical_digest,
           "climate save setup image rebuilds source manifest exactly");
    std::vector<std::byte> bytes;
    ResumableSave decoded;
    const bool exported = source.export_base_state(save.base_state);
    const ArtifactError encoded_result = exported
        ? latticewake::persistence::encode_resumable_save(save, bytes)
        : ArtifactError::InvalidPayload;
    const ArtifactError decoded_result = encoded_result == ArtifactError::None
        ? latticewake::persistence::decode_resumable_save(bytes, decoded)
        : encoded_result;
    expect(exported, "climate save source base state exports");
    expect(encoded_result == ArtifactError::None,
           "climate save encoder accepts setup plus canonical state");
    if (encoded_result != ArtifactError::None)
      std::cerr << "climate encode error=" << static_cast<unsigned>(encoded_result) << '\n';
    expect(decoded_result == ArtifactError::None,
           "climate save decoder accepts climate wire");
    if (decoded_result != ArtifactError::None)
      std::cerr << "climate decode error=" << static_cast<unsigned>(decoded_result) << '\n';
    expect(exported &&
               save.base_state.d4.climate.enabled &&
               save.base_state.d4.climate.event_count == expected_events &&
               encoded_result == ArtifactError::None &&
               bytes.size() <= latticewake::persistence::kMaximumArtifactHeaderBytes +
                                   latticewake::persistence::kMaximumChunkPayloadBytes &&
               decoded_result == ArtifactError::None &&
               decoded.base_state.d4.climate.enabled &&
               decoded.base_state.d4.climate.event_count == expected_events &&
               true,
           phase);
    ResumableSave allocation_sentinel{};
    allocation_sentinel.base_state.state_digest = UINT64_C(0xa55aa55a);
    allocation_sentinel.phase = latticewake::sim::progression::CampaignPhase::D5;
    allocation_fault::fail_after = 0;
    const ArtifactError allocation_result =
        latticewake::persistence::decode_resumable_save(bytes,
                                                         allocation_sentinel);
    allocation_fault::fail_after = -1;
    expect(allocation_result == ArtifactError::AllocationFailure &&
               allocation_sentinel.base_state.state_digest ==
                   UINT64_C(0xa55aa55a) &&
               allocation_sentinel.climate_setup == nullptr,
           "climate setup allocation failure leaves decoded save output untouched");
    // Rebuild from only the decoded pointer-free setup material.  This is the
    // cold-process boundary: it intentionally does not borrow the source
    // manifest or proposal spans.
    const auto rebuilt = decoded.climate_setup == nullptr
                             ? climate::ClimateManifestBuild{}
                             : climate::make_climate_manifest(
                                   decoded.climate_setup->manifest);
    SimulationConfig cold_configuration = config();
    if (rebuilt.manifest.has_value()) {
      cold_configuration.climate_setup = {
          .manifest = &*rebuilt.manifest,
          .proposal = {.manifest_digest = decoded.climate_setup->manifest_digest,
                       .input_digest = decoded.climate_setup->input_digest,
                       .output_digest = decoded.climate_setup->output_digest,
                       .universe_tick = decoded.climate_setup->universe_tick,
                       .deterministic_seed = decoded.climate_setup->deterministic_seed,
                       .scalar_cpu_fallback_complete = decoded.climate_setup->scalar_cpu_fallback_complete,
                       .emitted_events = std::span(decoded.climate_setup->emitted_events.data(),
                                                   decoded.climate_setup->emitted_event_count)}};
    }
    Simulation cold(cold_configuration);
    expect(rebuilt.status == climate::ManifestStatus::Valid && rebuilt.manifest.has_value() &&
               latticewake::persistence::import_resumable_save(decoded, cold) ==
                   ArtifactError::None && cold.canonical_hash() == source.canonical_hash(),
           "climate setup is rebuilt from decoded plain data before authoritative import");
    const auto source_next = source.advance_one_tick({});
    const auto cold_next = cold.advance_one_tick({});
    expect(source_next.committed && cold_next.committed &&
               source_next.canonical_hash == cold_next.canonical_hash,
           "climate wire cold-load continuation remains exact");
  };

  Simulation scheduled(climate_configuration);
  expect(scheduled.advance_one_tick({}).committed,
         "scheduled climate fixture admits at fixed tick one");
  verify_phase(scheduled, 1U,
               "schema-v5 climate save preserves scheduled weather event");

  Simulation active(climate_configuration);
  expect(active.advance_one_tick({}).committed && active.advance_one_tick({}).committed &&
             active.advance_one_tick({}).committed,
         "active climate fixture advances to its declared start tick");
  verify_phase(active, 1U,
               "schema-v5 climate save preserves active weather event");

  Simulation expired(climate_configuration);
  bool expired_committed = true;
  for (std::size_t tick = 0; tick < 6U; ++tick)
    expired_committed = expired.advance_one_tick({}).committed && expired_committed;
  expect(expired_committed, "expired climate fixture reaches post-expiry tick");
  verify_phase(expired, 0U,
               "schema-v5 climate save preserves expired weather event removal");

  const auto five_event_manifest = persistence_climate_manifest(5U);
  std::array<climate::WeatherEvent, 5> five_events{};
  for (std::size_t index = 0; index < five_events.size(); ++index) {
    five_events[index] = persistence_climate_event(five_event_manifest);
    five_events[index].event_id = static_cast<std::uint64_t>(index) + 1U;
  }
  Simulation overflow(climate_config(five_event_manifest, five_events));
  latticewake::sim::checkpoint::CanonicalBaseState sentinel;
  Simulation clear(config());
  expect(clear.export_base_state(sentinel),
         "climate capacity negative establishes an independent output image");
  const auto digest_before = sentinel.state_digest;
  expect(!overflow.advance_one_tick({}).committed &&
             sentinel.state_digest == digest_before,
         "over-four climate events reject startup without mutating a save image");

  std::vector<std::byte> replay_bytes;
  expect(latticewake::persistence::encode_replay(
             Replay{.configuration = climate_configuration}, replay_bytes) ==
             ArtifactError::InvalidPayload,
         "replay v1 rejects climate authority until it gains pointer-free setup material");
}

void test_mixed_seven_v10_save_and_replay_are_cold_resumable() {
  auto mixed_config = config();
  mixed_config.resident_profile = latticewake::sim::D4ResidentProfile::MixedSeven;
  const auto bootstrap = mixed_bootstrap_fixture();
  Simulation live(mixed_config);
  expect(live.import_mixed_seven_bootstrap(bootstrap.proposal, bootstrap.receipt) ==
             latticewake::sim::MixedSevenBootstrapImportStatusV1::Imported,
         "sealed MixedSeven fixture imports only through the proposal/receipt seam");
  const auto first = live.advance_one_tick({});
  latticewake::sim::checkpoint::CanonicalBaseState anchor{};
  latticewake::sim::tick::mixed_resident::MixedResidentSemanticSourceV1
      live_semantic{};
  expect(first.committed && live.export_base_state(anchor) &&
             live.export_mixed_resident_semantic_v1(live_semantic) &&
             live_semantic.state.state_tick == anchor.canonical.tick &&
             anchor.version == latticewake::sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion,
         "MixedSeven tick exports one v10 base authority and its derived semantic view");

  latticewake::sim::SimulationCheckpoint unsupported_checkpoint{};
  expect(!live.export_checkpoint(unsupported_checkpoint) &&
             live.import_checkpoint(unsupported_checkpoint) ==
                 latticewake::sim::CheckpointImportStatus::UnsupportedVersion,
         "v10 fails closed at the unversioned transcript checkpoint boundary");
  expect(live.import_d4_population_admission(population_admission_fixture()) ==
             latticewake::sim::integration::
                 D4PopulationAdmissionImportStatus::InvalidMapping,
         "MixedSeven rejects the independent LegacyPair population authority");

  ResumableSave source{};
  source.base_state = anchor;
  source.source_schema =
      latticewake::persistence::ResumableSaveSourceSchema::CanonicalBaseStateV10;
  std::vector<std::byte> save_bytes;
  ResumableSave decoded{};
  const auto v10_encode_status =
      latticewake::persistence::encode_resumable_save(source, save_bytes);
  const auto v10_decode_status = v10_encode_status == ArtifactError::None
      ? latticewake::persistence::decode_resumable_save(save_bytes, decoded)
      : ArtifactError::InvalidPayload;
  expect(v10_encode_status == ArtifactError::None &&
             v10_decode_status == ArtifactError::None &&
             decoded.base_state.version == latticewake::sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion,
         "SaveBaseState admits the exact emitted v10 wire contract");
  auto v10_as_v9 = save_bytes;
  v10_as_v9[latticewake::persistence::kArtifactHeaderBytes + 6U] = std::byte{9};
  replace_u64(v10_as_v9, 28U,
              payload_checksum(std::span(v10_as_v9).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  ResumableSave cross_decode{};
  expect(latticewake::persistence::decode_resumable_save(v10_as_v9,
                                                          cross_decode) !=
             ArtifactError::None,
         "v10 payload cannot cross-decode as v9");
  Simulation cold(mixed_config);
  latticewake::sim::tick::mixed_resident::MixedResidentSemanticSourceV1
      cold_semantic{};
  expect(latticewake::persistence::import_resumable_save(decoded, cold) == ArtifactError::None &&
             cold.canonical_hash() == live.canonical_hash() &&
             cold.export_mixed_resident_semantic_v1(cold_semantic) &&
             cold_semantic.state.canonical_digest ==
                 live_semantic.state.canonical_digest,
         "v10 save cold-imports the sealed authority and re-derives its semantic view");
  const auto live_next = live.advance_one_tick({});
  const auto cold_next = cold.advance_one_tick({});
  expect(live_next.committed && cold_next.committed &&
             live_next.canonical_hash == cold_next.canonical_hash,
         "v10 save continuation remains deterministic after cold import");

  auto receipt_tamper = decoded;
  receipt_tamper.base_state.d4.mixed_binding_receipt.roster_digest ^=
      UINT64_C(1);
  receipt_tamper.base_state.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(receipt_tamper.base_state);
  const auto before_tamper = cold.canonical_hash();
  expect(latticewake::persistence::import_resumable_save(receipt_tamper, cold) != ArtifactError::None &&
             cold.canonical_hash() == before_tamper,
         "redigested hostile v10 binding receipt rejects atomically");

  auto issuer_tamper = decoded;
  ++issuer_tamper.base_state.issuer_sequences[2U];
  issuer_tamper.base_state.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(
          issuer_tamper.base_state);
  expect(latticewake::persistence::import_resumable_save(issuer_tamper, cold) !=
                 ArtifactError::None &&
             cold.canonical_hash() == before_tamper,
         "re-digested v10 resident issuer sequence inconsistent with canonical tick rejects atomically");

  auto future_external_issuer = decoded;
  future_external_issuer.base_state.issuer_sequences[0U] =
      future_external_issuer.base_state.canonical.tick + 1U;
  future_external_issuer.base_state.canonical.last_issuer_sequence =
      future_external_issuer.base_state.issuer_sequences[0U];
  future_external_issuer.base_state.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(
          future_external_issuer.base_state);
  expect(latticewake::persistence::import_resumable_save(
             future_external_issuer, cold) != ArtifactError::None &&
             cold.canonical_hash() == before_tamper,
         "re-digested v10 external issuer sequence cannot claim a future canonical tick");

  auto shadow_tamper = decoded;
  shadow_tamper.base_state.d4.mixed_resident.lanes[0U].stable_identity = 1U;
  // The v10 digest deliberately omits the obsolete v9 carrier; import must
  // still reject any non-default shadow rather than accepting hidden state.
  shadow_tamper.base_state.state_digest =
      latticewake::sim::checkpoint::compute_base_state_digest(
          shadow_tamper.base_state);
  expect(latticewake::persistence::import_resumable_save(shadow_tamper, cold) !=
                 ArtifactError::None &&
             cold.canonical_hash() == before_tamper,
         "v10 rejects a non-default legacy MixedResidentState shadow atomically");

  Replay replay{};
  replay.configuration = mixed_config;
  replay.mixed_seven_bootstrap = bootstrap;
  replay.ticks.push_back({.tick = 1U, .commands = {}});
  replay.checkpoints.push_back({.tick = 1U, .canonical_hash = first.canonical_hash});
  std::vector<std::byte> replay_bytes;
  Replay replay_decoded{};
  latticewake::sim::ImmutableSnapshot replayed{};
  expect(latticewake::persistence::encode_replay(replay, replay_bytes) == ArtifactError::None &&
             latticewake::persistence::decode_replay(replay_bytes, replay_decoded) == ArtifactError::None &&
             latticewake::persistence::replay_cold(replay_decoded, replayed) == ArtifactError::None &&
             replayed.canonical_hash == first.canonical_hash,
         "nonempty MixedSeven replay cold-starts through the critical bootstrap chunk");

  using Player = latticewake::persistence::replay_player::ReplayPlayerV1;
  using PlayerStatus = latticewake::persistence::replay_player::ReplayPlayerStatusV1;
  Player player;
  const auto load = player.load(replay_bytes);
  const auto terminal = player.advance();
  const auto restart = player.restart();
  const auto restarted_terminal = player.advance();
  expect(load.status == PlayerStatus::Ready && terminal.status == PlayerStatus::Terminal &&
             terminal.canonical_hash == first.canonical_hash && restart.status == PlayerStatus::Ready &&
             restarted_terminal.status == PlayerStatus::Terminal &&
             restarted_terminal.canonical_hash == first.canonical_hash,
         "ReplayPlayer imports MixedSeven bootstrap before ticks and restart reproduces terminal hash");

  Replay missing = replay;
  missing.mixed_seven_bootstrap.reset();
  std::vector<std::byte> ignored;
  expect(latticewake::persistence::encode_replay(missing, ignored) == ArtifactError::InvalidPayload,
         "MixedSeven replay with a missing/empty bootstrap cannot encode");
  auto tampered_bytes = replay_bytes;
  constexpr std::size_t kHeader = latticewake::persistence::kArtifactHeaderBytes;
  const std::size_t metadata_extent = 12U + read_u32(tampered_bytes, kHeader + 8U);
  tampered_bytes[kHeader + metadata_extent + 12U] ^= std::byte{1};
  replace_u64(tampered_bytes, 28U, payload_checksum(std::span(tampered_bytes).subspan(kHeader)));
  const auto tampered_load = player.load(tampered_bytes);
  expect(tampered_load.status == PlayerStatus::DecodeRejected && player.loaded() && player.terminal(),
         "bootstrap payload tamper rejects atomically without replacing the terminal player session");

  const std::size_t bootstrap_offset = kHeader + metadata_extent;
  const std::size_t bootstrap_extent = 12U + read_u32(replay_bytes, bootstrap_offset + 8U);
  const std::size_t tick_offset = bootstrap_offset + bootstrap_extent;
  const std::size_t tick_extent = 12U + read_u32(replay_bytes, tick_offset + 8U);
  std::vector<std::byte> wrong_order;
  wrong_order.insert(wrong_order.end(), replay_bytes.begin(), replay_bytes.begin() + static_cast<std::ptrdiff_t>(kHeader + metadata_extent));
  wrong_order.insert(wrong_order.end(), replay_bytes.begin() + static_cast<std::ptrdiff_t>(tick_offset), replay_bytes.begin() + static_cast<std::ptrdiff_t>(tick_offset + tick_extent));
  wrong_order.insert(wrong_order.end(), replay_bytes.begin() + static_cast<std::ptrdiff_t>(bootstrap_offset), replay_bytes.begin() + static_cast<std::ptrdiff_t>(bootstrap_offset + bootstrap_extent));
  wrong_order.insert(wrong_order.end(), replay_bytes.begin() + static_cast<std::ptrdiff_t>(tick_offset + tick_extent), replay_bytes.end());
  replace_u64(wrong_order, 28U, payload_checksum(std::span(wrong_order).subspan(kHeader)));
  Replay unchanged = replay_decoded;
  expect(latticewake::persistence::decode_replay(wrong_order, unchanged) == ArtifactError::SemanticOrder &&
             unchanged.ticks.size() == replay_decoded.ticks.size(),
         "MixedSeven replay rejects a tick placed before its critical bootstrap atomically");
}

void test_mixed_seven_bootstrap_v1_read_v2_explicit_wire_migration() {
  auto mixed_config = config();
  mixed_config.resident_profile = latticewake::sim::D4ResidentProfile::MixedSeven;
  const auto bootstrap = mixed_bootstrap_fixture();
  Simulation live(mixed_config);
  expect(live.import_mixed_seven_bootstrap(bootstrap.proposal, bootstrap.receipt) ==
             latticewake::sim::MixedSevenBootstrapImportStatusV1::Imported,
         "bootstrap migration fixture imports the sealed startup authority");
  const auto first = live.advance_one_tick({});
  Replay replay{};
  replay.configuration = mixed_config;
  replay.mixed_seven_bootstrap = bootstrap;
  replay.ticks.push_back({.tick = 1U, .commands = {}});
  replay.checkpoints.push_back({.tick = 1U, .canonical_hash = first.canonical_hash});
  std::vector<std::byte> v2_bytes;
  expect(first.committed && latticewake::persistence::encode_replay(replay, v2_bytes) ==
                                ArtifactError::None,
         "new MixedSeven replay writes the explicit v2 bootstrap wire");

  constexpr std::size_t kHeader = latticewake::persistence::kArtifactHeaderBytes;
  const std::size_t metadata_extent = 12U + read_u32(v2_bytes, kHeader + 8U);
  const std::size_t bootstrap_chunk = kHeader + metadata_extent;
  const std::size_t bootstrap_payload = bootstrap_chunk + 12U;
  const std::size_t bootstrap_size = read_u32(v2_bytes, bootstrap_chunk + 8U);
  expect(std::to_integer<std::uint8_t>(v2_bytes[bootstrap_chunk + 6U]) ==
                 latticewake::persistence::kReplayMixedSevenBootstrapWireVersionV2 &&
             std::to_integer<std::uint8_t>(v2_bytes[bootstrap_chunk + 7U]) == 0U &&
             bootstrap_size == latticewake::persistence::kReplayMixedSevenBootstrapBytesV2,
         "new bootstrap chunk pins v2 and its 5678-byte LE field image");

  Replay v2_decoded{};
  latticewake::sim::ImmutableSnapshot v2_cold{};
  expect(latticewake::persistence::decode_replay(v2_bytes, v2_decoded) == ArtifactError::None &&
             latticewake::persistence::replay_cold(v2_decoded, v2_cold) == ArtifactError::None &&
             v2_cold.canonical_hash == first.canonical_hash,
         "v2 bootstrap cold replay preserves canonical parity");

  const auto v1_payload = bootstrap_v1_from_v2_payload(
      std::span(v2_bytes).subspan(bootstrap_payload, bootstrap_size));
  const auto authentic_v1_payload =
      authentic_legacy_bootstrap_v1_payload(bootstrap);
  expect(authentic_v1_payload == v1_payload,
         "authentic pre-migration native v1 bytes equal the explicit legacy field map");
  std::vector<std::byte> v1_bytes;
  v1_bytes.insert(v1_bytes.end(), v2_bytes.begin(),
                  v2_bytes.begin() + static_cast<std::ptrdiff_t>(bootstrap_payload));
  replace_u16(v1_bytes, bootstrap_chunk + 6U,
              latticewake::persistence::kReplayMixedSevenBootstrapWireVersionV1);
  replace_u32(v1_bytes, bootstrap_chunk + 8U,
              static_cast<std::uint32_t>(v1_payload.size()));
  v1_bytes.insert(v1_bytes.end(), v1_payload.begin(), v1_payload.end());
  v1_bytes.insert(v1_bytes.end(),
                  v2_bytes.begin() + static_cast<std::ptrdiff_t>(bootstrap_payload + bootstrap_size),
                  v2_bytes.end());
  replace_u32(v1_bytes, 24U,
              static_cast<std::uint32_t>(v1_bytes.size() - kHeader));
  replace_u64(v1_bytes, 28U,
              payload_checksum(std::span(v1_bytes).subspan(kHeader)));
  expect(v1_bytes.size() == v2_bytes.size() + 114U &&
             payload_checksum(std::span(v1_bytes).subspan(kHeader)) ==
                 UINT64_C(0x98889f36c409d2b2),
         "v1 bootstrap fixture bytes and checksum remain frozen");
  Replay v1_decoded{};
  latticewake::sim::ImmutableSnapshot v1_cold{};
  std::vector<std::byte> v1_reencoded;
  expect(latticewake::persistence::decode_replay(v1_bytes, v1_decoded) == ArtifactError::None &&
             latticewake::persistence::replay_cold(v1_decoded, v1_cold) == ArtifactError::None &&
             v1_cold.canonical_hash == first.canonical_hash &&
             latticewake::persistence::encode_replay(v1_decoded, v1_reencoded) == ArtifactError::None &&
             v1_reencoded == v2_bytes,
         "frozen v1 field-map remains readable and canonicalizes to the v2 writer");

  using Player = latticewake::persistence::replay_player::ReplayPlayerV1;
  using PlayerStatus = latticewake::persistence::replay_player::ReplayPlayerStatusV1;
  Player legacy_player;
  const auto legacy_load = legacy_player.load(v1_bytes);
  const auto legacy_terminal = legacy_player.advance();
  expect(legacy_load.status == PlayerStatus::Ready &&
             legacy_terminal.status == PlayerStatus::Terminal &&
             legacy_terminal.canonical_hash == first.canonical_hash,
         "ReplayPlayer directly consumes the authentic legacy v1 bootstrap artifact");

  auto relabeled_v2 = v2_bytes;
  replace_u16(relabeled_v2, bootstrap_chunk + 6U,
              latticewake::persistence::kReplayMixedSevenBootstrapWireVersionV1);
  replace_u64(relabeled_v2, 28U,
              payload_checksum(std::span(relabeled_v2).subspan(kHeader)));
  Replay sentinel = v1_decoded;
  expect(latticewake::persistence::decode_replay(relabeled_v2, sentinel) ==
                 ArtifactError::InvalidPayload &&
             sentinel.ticks.size() == v1_decoded.ticks.size(),
         "v2 payload relabeled as v1 rejects atomically");

  auto v2_trailing = v2_bytes;
  v2_trailing.insert(v2_trailing.begin() + static_cast<std::ptrdiff_t>(bootstrap_payload + bootstrap_size),
                     std::byte{0});
  replace_u32(v2_trailing, bootstrap_chunk + 8U,
              static_cast<std::uint32_t>(bootstrap_size + 1U));
  replace_u32(v2_trailing, 24U,
              static_cast<std::uint32_t>(v2_trailing.size() - kHeader));
  replace_u64(v2_trailing, 28U,
              payload_checksum(std::span(v2_trailing).subspan(kHeader)));
  expect(latticewake::persistence::decode_replay(v2_trailing, sentinel) ==
                 ArtifactError::InvalidPayload &&
             sentinel.ticks.size() == v1_decoded.ticks.size(),
         "v2 bootstrap rejects a checksummed trailing byte");

  auto v1_padding = v1_bytes;
  v1_padding[bootstrap_payload + 4U] = std::byte{1};
  replace_u64(v1_padding, 28U,
              payload_checksum(std::span(v1_padding).subspan(kHeader)));
  expect(latticewake::persistence::decode_replay(v1_padding, sentinel) ==
                 ArtifactError::InvalidPayload &&
             sentinel.ticks.size() == v1_decoded.ticks.size(),
         "v1 bootstrap rejects a checksummed mutation in former padding space");

  auto incompatible_endian = v2_bytes;
  incompatible_endian[8U] ^= std::byte{1};
  expect(latticewake::persistence::decode_replay(incompatible_endian, sentinel) ==
                 ArtifactError::IncompatibleEndian &&
             sentinel.ticks.size() == v1_decoded.ticks.size(),
         "bootstrap replay rejects an incompatible envelope endian marker atomically");
}

void test_v9_wire_golden_and_v10_cross_decode_rejection() {
  auto mixed_config = config();
  mixed_config.resident_profile = latticewake::sim::D4ResidentProfile::MixedSeven;
  const auto bootstrap = mixed_bootstrap_fixture();

  // Reconstruct the exact imported-v9 authority explicitly. This is a frozen
  // compatibility fixture, not a fresh-write path.
  Simulation legacy(config());
  latticewake::sim::checkpoint::CanonicalBaseState v9{};
  expect(legacy.export_base_state(v9), "v9 golden starts from the frozen D4 pair");
  v9.version = latticewake::sim::checkpoint::kCanonicalBaseStateMixedSevenVersion;
  v9.configuration.resident_profile =
      latticewake::sim::D4ResidentProfile::MixedSeven;
  v9.d4.mixed_resident_admitted = true;
  v9.d4.mixed_resident = bootstrap.proposal.residents.state;
  v9.d4.mixed_receipt = bootstrap.proposal.residents.receipt;
  v9.d4.mixed_bootstrap_identity = bootstrap.receipt.proposal_digest;
  v9.d4.mixed_bootstrap_receipt_digest = bootstrap.receipt.receipt_digest;
  latticewake::sim::integration::D4Environment environment(1U, {});
  latticewake::sim::integration::D4State d4(1U, environment);
  latticewake::sim::RandomStreams random(mixed_config.master_seed);
  auto base_hash = latticewake::sim::canonical_hash(v9.canonical, random);
  constexpr std::uint64_t prime = UINT64_C(1099511628211);
  const auto mix_u64 = [&](std::uint64_t& hash, std::uint64_t value) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      hash ^= static_cast<std::uint8_t>(value >> shift);
      hash *= prime;
    }
  };
  mix_u64(base_hash, UINT64_C(0x4434524553505246));
  base_hash ^= static_cast<std::uint8_t>(
      latticewake::sim::D4ResidentProfile::MixedSeven);
  base_hash *= prime;
  const auto core = latticewake::sim::integration::canonical_hash(
      base_hash, environment, d4, {0U, 0U, 0U, 0U});
  auto authority_hash = latticewake::sim::progression::bind_d4_completion_to_hash(
      core.value, v9.d4.completion);
  mix_u64(authority_hash, UINT64_C(0x4d49584544525339));
  mix_u64(authority_hash, v9.d4.mixed_resident.canonical_digest);
  mix_u64(authority_hash, v9.d4.mixed_receipt.canonical_digest);
  mix_u64(authority_hash, v9.d4.mixed_bootstrap_identity);
  mix_u64(authority_hash, v9.d4.mixed_bootstrap_receipt_digest);
  mix_u64(authority_hash, environment.law_receipt.receipt_digest);
  v9.canonical_hash = authority_hash;
  v9.state_digest = latticewake::sim::checkpoint::compute_base_state_digest(v9);
  Simulation imported(mixed_config);
  expect(imported.import_base_state(v9) ==
             latticewake::sim::checkpoint::BaseStateImportStatus::Imported,
         "explicit v9 fixture imports without shape inference");

  ResumableSave source{};
  source.source_schema =
      latticewake::persistence::ResumableSaveSourceSchema::CanonicalBaseStateV9;
  source.base_state = v9;
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_resumable_save(source, bytes) ==
             ArtifactError::None,
         "explicit imported-v9 authority retains its write discriminator");
  const auto golden_checksum = payload_checksum(std::span(bytes).subspan(
      latticewake::persistence::kArtifactHeaderBytes));
  // Byte-golden for the fixed fixture; any change requires a deliberate v9
  // compatibility decision rather than an implicit v10 layout spill.
  expect(bytes.size() == 4241U &&
             golden_checksum == UINT64_C(0x2dfec3213b6fb671),
         "v9 fixture bytes and checksum remain frozen");

  auto relabeled = bytes;
  relabeled[latticewake::persistence::kArtifactHeaderBytes + 6U] = std::byte{10};
  replace_u64(relabeled, 28U,
              payload_checksum(std::span(relabeled).subspan(
                  latticewake::persistence::kArtifactHeaderBytes)));
  ResumableSave rejected{};
  expect(latticewake::persistence::decode_resumable_save(relabeled, rejected) !=
             ArtifactError::None,
         "v9 payload cannot cross-decode as v10");
}

void test_legacy_v1_decode_only_conversion() {
  Simulation legacy_source(config());
  expect(legacy_source.advance_one_tick({}).committed,
         "legacy compatibility fixture commits one empty tick");
  latticewake::sim::SimulationCheckpoint legacy_checkpoint;
  expect(legacy_source.export_checkpoint(legacy_checkpoint),
         "legacy transcript checkpoint exports within the 4096-tick cap");
  const auto legacy_bytes = legacy_v1_artifact(legacy_checkpoint);
  ResumableSave sentinel;
  sentinel.base_state.state_digest = UINT64_C(0xa55aa55a);
  ResumableSave decoded = sentinel;
  expect(latticewake::persistence::decode_resumable_save(legacy_bytes,
                                                         decoded) ==
                 ArtifactError::None &&
             decoded.source_schema ==
                 latticewake::persistence::ResumableSaveSourceSchema::
                     LegacyTranscriptV1 &&
             decoded.base_state.canonical.tick == 1U,
         "valid v1 transcript decodes read-only and converts to base state");
  Simulation cold(config());
  expect(latticewake::persistence::import_resumable_save(decoded, cold) ==
                 ArtifactError::None &&
             cold.canonical_hash() == legacy_source.canonical_hash(),
         "converted v1 save imports through the base-state authority");
  std::vector<std::byte> rewritten;
  expect(latticewake::persistence::encode_resumable_save(decoded, rewritten) ==
                 ArtifactError::None &&
             read_u32(rewritten,
                      latticewake::persistence::kArtifactHeaderBytes) ==
                 static_cast<std::uint32_t>(
                     latticewake::persistence::ChunkType::SaveBaseState),
         "a converted v1 save can only be rewritten as schema v5");

  decoded = sentinel;
  allocation_fault::fail_after = 0;
  const auto allocation_result =
      latticewake::persistence::decode_resumable_save(legacy_bytes, decoded);
  allocation_fault::fail_after = -1;
  expect(allocation_result == ArtifactError::AllocationFailure &&
             decoded.base_state.state_digest ==
                 sentinel.base_state.state_digest,
         "v1 decode allocation failure leaves output untouched");
}

void test_profile_metadata_v3_artifact_transport() {
  constexpr std::size_t kFirstChunk =
      latticewake::persistence::kArtifactHeaderBytes;
  constexpr std::size_t kFirstPayload = kFirstChunk + 12U;
  const auto chunk_version = [](std::span<const std::byte> bytes) {
    return static_cast<std::uint16_t>(
        std::to_integer<std::uint16_t>(bytes[kFirstChunk + 6U]) |
        (std::to_integer<std::uint16_t>(bytes[kFirstChunk + 7U]) << 8U));
  };
  const auto refresh_outer_checksum = [](std::vector<std::byte>& bytes) {
    replace_u64(bytes, 28U,
                payload_checksum(std::span(bytes).subspan(
                    latticewake::persistence::kArtifactHeaderBytes)));
  };
  const auto repair_profile_checksum = [&](std::vector<std::byte>& bytes) {
    replace_u64(bytes, kFirstPayload + 56U,
                payload_checksum(
                    std::span(bytes).subspan(kFirstPayload, 56U)));
    refresh_outer_checksum(bytes);
  };

  auto mixed_config = config();
  mixed_config.resident_profile = latticewake::sim::D4ResidentProfile::MixedSeven;
  latticewake::sim::ImmutableSnapshot mixed_expected{};
  const Replay mixed_replay{.configuration = mixed_config};

  std::vector<std::byte> replay_bytes;
  expect(latticewake::persistence::encode_replay(mixed_replay, replay_bytes) ==
                 ArtifactError::InvalidPayload,
         "MixedSeven replay cannot encode an empty identity-only bootstrap or a zero authority hash");

  const ObservedSnapshot mixed_observed{
      .configuration = mixed_config,
      .observed_state = mixed_expected,
  };
  std::vector<std::byte> observed_bytes;
  ObservedSnapshot observed_decoded{};
  expect(latticewake::persistence::encode_observed_snapshot(
             mixed_observed, observed_bytes) == ArtifactError::None &&
             chunk_version(observed_bytes) == 3U &&
             read_u32(observed_bytes, kFirstChunk + 8U) == 88U &&
             latticewake::persistence::decode_observed_snapshot(
                 observed_bytes, observed_decoded) == ArtifactError::None &&
             observed_decoded.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::MixedSeven &&
             observed_decoded.observed_state.canonical_hash ==
                 mixed_expected.canonical_hash,
         "MixedSeven observed snapshot v3 preserves profile and observed state");

  const CrashJournal mixed_crash{
      .configuration = mixed_config,
      .last_committed_tick = mixed_expected.tick,
      .last_canonical_hash = mixed_expected.canonical_hash,
      .unflushed_ticks = {},
  };
  std::vector<std::byte> crash_bytes;
  CrashJournal crash_decoded{};
  expect(latticewake::persistence::encode_crash_journal(mixed_crash,
                                                         crash_bytes) ==
                 ArtifactError::None &&
             chunk_version(crash_bytes) == 3U &&
             read_u32(crash_bytes, kFirstChunk + 8U) == 80U &&
             latticewake::persistence::decode_crash_journal(
                 crash_bytes, crash_decoded) == ArtifactError::None &&
             crash_decoded.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::MixedSeven &&
             crash_decoded.last_canonical_hash == mixed_expected.canonical_hash,
         "MixedSeven crash metadata v3 preserves profile and journal heads");

  latticewake::sim::ImmutableSnapshot legacy_expected{};
  const Replay legacy_replay = valid_replay(legacy_expected);
  const ObservedSnapshot legacy_observed{
      .configuration = legacy_replay.configuration,
      .observed_state = legacy_expected,
  };
  const CrashJournal legacy_crash{
      .configuration = legacy_replay.configuration,
      .last_committed_tick = legacy_expected.tick,
      .last_canonical_hash = legacy_expected.canonical_hash,
  };
  std::vector<std::byte> legacy_observed_bytes;
  std::vector<std::byte> legacy_replay_bytes;
  std::vector<std::byte> legacy_crash_bytes;
  ObservedSnapshot legacy_observed_decoded{};
  Replay legacy_replay_decoded{};
  CrashJournal legacy_crash_decoded{};
  expect(latticewake::persistence::encode_observed_snapshot(
             legacy_observed, legacy_observed_bytes) == ArtifactError::None &&
             latticewake::persistence::encode_replay(
                 legacy_replay, legacy_replay_bytes) == ArtifactError::None &&
             latticewake::persistence::encode_crash_journal(
                 legacy_crash, legacy_crash_bytes) == ArtifactError::None &&
             chunk_version(legacy_observed_bytes) == 1U &&
             chunk_version(legacy_replay_bytes) == 1U &&
             chunk_version(legacy_crash_bytes) == 1U &&
             latticewake::persistence::decode_observed_snapshot(
                 legacy_observed_bytes, legacy_observed_decoded) ==
                 ArtifactError::None &&
             latticewake::persistence::decode_replay(
                 legacy_replay_bytes, legacy_replay_decoded) ==
                 ArtifactError::None &&
             latticewake::persistence::decode_crash_journal(
                 legacy_crash_bytes, legacy_crash_decoded) ==
                 ArtifactError::None &&
             legacy_observed_decoded.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair &&
             legacy_replay_decoded.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair &&
             legacy_crash_decoded.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair,
         "LegacyPair deterministically retains frozen snapshot/replay/crash v1 layouts");

  auto relabeled_legacy = legacy_observed_bytes;
  relabeled_legacy[kFirstChunk + 6U] = std::byte{3};
  relabeled_legacy[kFirstChunk + 7U] = std::byte{0};
  refresh_outer_checksum(relabeled_legacy);
  ObservedSnapshot relabel_sentinel{};
  relabel_sentinel.configuration.session_id = UINT64_C(0xdead);
  auto relabel_unchanged = relabel_sentinel;
  expect(latticewake::persistence::decode_observed_snapshot(
             relabeled_legacy, relabel_unchanged) ==
                 ArtifactError::InvalidPayload &&
             relabel_unchanged.configuration.session_id ==
                 relabel_sentinel.configuration.session_id,
         "changing only a legacy chunk version cannot reinterpret 36-byte bytes as v3");

  const std::vector<std::byte> encode_sentinel{std::byte{0x5a}};
  for (const auto raw_profile : {std::uint8_t{0}, std::uint8_t{3},
                                 std::uint8_t{255}}) {
    auto invalid_config = config();
    invalid_config.resident_profile =
        static_cast<latticewake::sim::D4ResidentProfile>(raw_profile);
    std::vector<std::byte> encoded = encode_sentinel;
    expect(latticewake::persistence::encode_observed_snapshot(
               ObservedSnapshot{.configuration = invalid_config}, encoded) ==
                   ArtifactError::InvalidPayload &&
               encoded == encode_sentinel,
           "invalid profile rejects observed encoding atomically");
    encoded = encode_sentinel;
    expect(latticewake::persistence::encode_replay(
               Replay{.configuration = invalid_config}, encoded) ==
                   ArtifactError::InvalidPayload &&
               encoded == encode_sentinel,
           "invalid profile rejects replay encoding atomically");
    encoded = encode_sentinel;
    expect(latticewake::persistence::encode_crash_journal(
               CrashJournal{.configuration = invalid_config}, encoded) ==
                   ArtifactError::InvalidPayload &&
               encoded == encode_sentinel,
           "invalid profile rejects crash encoding atomically");

    auto invalid_wire = observed_bytes;
    invalid_wire[kFirstPayload + 52U] =
        static_cast<std::byte>(raw_profile);
    repair_profile_checksum(invalid_wire);
    ObservedSnapshot sentinel{};
    sentinel.configuration.session_id = UINT64_C(0xa55a);
    sentinel.observed_state.canonical_hash = UINT64_C(0x5aa5);
    auto decoded = sentinel;
    expect(latticewake::persistence::decode_observed_snapshot(
               invalid_wire, decoded) == ArtifactError::InvalidPayload &&
               decoded.configuration.session_id ==
                   sentinel.configuration.session_id &&
               decoded.observed_state.canonical_hash ==
                   sentinel.observed_state.canonical_hash,
           "checksum-consistent invalid profile rejects observed decode atomically");
  }

  auto corrupt_observed = observed_bytes;
  corrupt_observed[kFirstPayload + 20U] ^= std::byte{1};
  refresh_outer_checksum(corrupt_observed);
  ObservedSnapshot observed_sentinel{};
  observed_sentinel.configuration.session_id = UINT64_C(0x1111);
  observed_sentinel.observed_state.canonical_hash = UINT64_C(0x2222);
  auto observed_unchanged = observed_sentinel;
  expect(latticewake::persistence::decode_observed_snapshot(
             corrupt_observed, observed_unchanged) ==
                 ArtifactError::InvalidPayload &&
             observed_unchanged.configuration.session_id ==
                 observed_sentinel.configuration.session_id &&
             observed_unchanged.observed_state.canonical_hash ==
                 observed_sentinel.observed_state.canonical_hash,
         "inner profile checksum tamper cannot publish an observed snapshot");

  auto corrupt_replay = legacy_replay_bytes;
  corrupt_replay[kFirstPayload + 24U] ^= std::byte{1};
  refresh_outer_checksum(corrupt_replay);
  Replay replay_sentinel{};
  replay_sentinel.configuration.session_id = UINT64_C(0x3333);
  replay_sentinel.ticks.push_back(ReplayTick{.tick = 77});
  auto replay_unchanged = replay_sentinel;
  expect(latticewake::persistence::decode_replay(corrupt_replay,
                                                  replay_unchanged) !=
                 ArtifactError::None &&
             replay_unchanged.configuration.session_id ==
                 replay_sentinel.configuration.session_id &&
             replay_unchanged.ticks.size() == replay_sentinel.ticks.size() &&
             replay_unchanged.ticks[0].tick == 77U,
         "inner profile checksum tamper cannot publish a replay");

  auto corrupt_crash = crash_bytes;
  corrupt_crash[kFirstPayload + 32U] ^= std::byte{1};
  refresh_outer_checksum(corrupt_crash);
  CrashJournal crash_sentinel{};
  crash_sentinel.configuration.session_id = UINT64_C(0x4444);
  crash_sentinel.last_canonical_hash = UINT64_C(0x5555);
  auto crash_unchanged = crash_sentinel;
  expect(latticewake::persistence::decode_crash_journal(
             corrupt_crash, crash_unchanged) == ArtifactError::InvalidPayload &&
             crash_unchanged.configuration.session_id ==
                 crash_sentinel.configuration.session_id &&
             crash_unchanged.last_canonical_hash ==
                 crash_sentinel.last_canonical_hash,
         "inner profile checksum tamper cannot publish a crash journal");

  auto truncated_replay = legacy_replay_bytes;
  truncated_replay.pop_back();
  replay_unchanged = replay_sentinel;
  expect(latticewake::persistence::decode_replay(truncated_replay,
                                                  replay_unchanged) ==
                 ArtifactError::Truncated &&
             replay_unchanged.configuration.session_id ==
                 replay_sentinel.configuration.session_id &&
             replay_unchanged.ticks[0].tick == 77U,
         "truncated v3 replay fails before atomic publication");

  auto trailing_observed = observed_bytes;
  trailing_observed.push_back(std::byte{0});
  replace_u32(trailing_observed, kFirstChunk + 8U,
              read_u32(trailing_observed, kFirstChunk + 8U) + 1U);
  replace_u32(trailing_observed, 24U,
              static_cast<std::uint32_t>(trailing_observed.size() -
                                         kFirstChunk));
  refresh_outer_checksum(trailing_observed);
  observed_unchanged = observed_sentinel;
  expect(latticewake::persistence::decode_observed_snapshot(
             trailing_observed, observed_unchanged) ==
                 ArtifactError::InvalidPayload &&
             observed_unchanged.configuration.session_id ==
                 observed_sentinel.configuration.session_id,
         "v3 snapshot trailing metadata bytes reject without reinterpretation");
}

}  // namespace

int main() {
  test_artifact_classification_and_streaming();
  test_observed_state_and_cold_replay();
  test_negative_envelope_controls();
  test_chunk_count_bomb_has_a_non_rss_cap();
  test_crash_journal_roundtrip();
  test_every_encoder_preserves_output_on_allocation_failure();
  test_resumable_d4_checkpoint_continues_exactly();
  test_resumable_content_setup_v5_wire_is_complete_and_atomic();
  test_resumable_encounter_wire_is_complete_and_atomic();
  test_resumable_population_admission_v8_wire_is_complete_and_atomic();
  test_resumable_return_vow_wire_is_complete_and_atomic();
  test_resumable_d5_campaign_v6_is_durable_and_non_downgradable();
  test_d4_to_d5_campaign_replay_v2();
  test_resumable_climate_wire_phases();
  test_mixed_seven_v10_save_and_replay_are_cold_resumable();
  test_mixed_seven_bootstrap_v1_read_v2_explicit_wire_migration();
  test_v9_wire_golden_and_v10_cross_decode_rejection();
  test_legacy_v1_decode_only_conversion();
  test_profile_metadata_v3_artifact_transport();
  if (failures == 0) std::cout << "persistence artifact focused tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
