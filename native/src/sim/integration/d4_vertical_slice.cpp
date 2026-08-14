#include "sim/integration/d4_vertical_slice.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <new>
#include <span>

#include "sim/actors/canonical_encoding.hpp"
#include "sim/combat/canonical_encoding.hpp"
#include "universe/plane_catalog.hpp"

namespace latticewake::sim::integration {
namespace {

constexpr std::uint64_t kUniverseId = 101;
constexpr std::uint64_t kWorldId = 202;
constexpr std::uint64_t kTopologyGeneration = 3;
constexpr std::uint64_t kReferenceFrameId = 1;
constexpr std::uint64_t kLawHead = 8001;
constexpr std::uint64_t kTopologyHead = 9001;
constexpr std::uint64_t kDestinationHead = 9002;
// Population admission is a pre-tick composition seam. Both resident transit
// lanes are created at head one and no issuer sequence has yet been consumed.
// These independently derived genesis heads let cold import distinguish the
// sealed admission origin from a self-consistently re-digested later history.
constexpr std::uint64_t kD4PopulationGenesisTransitHead = 1U;
constexpr std::uint64_t kD4PopulationGenesisIssuerHead = 0U;
// Stable numeric identities resolved from the admitted D4 catalog by the
// composition layer.  These are intentionally not names/presentation text.
constexpr std::uint64_t kD4CounterfoldAuditEncounterId = UINT64_C(0x4d0a000000000001);
constexpr std::uint64_t kD4CounterfoldContentHead = UINT64_C(0x4d0a000000000040);
constexpr std::uint64_t kD4CounterfoldRosterHead = UINT64_C(0x4d0a000000000041);
constexpr std::uint64_t kD4PathfinderChampionId = UINT64_C(0x4d0a000000000101);
constexpr std::uint64_t kD4CounterfoldGhostId = UINT64_C(0x4d0a000000000102);
constexpr std::uint64_t kD4PrismHeraldId = UINT64_C(0x4d0a000000000103);
constexpr std::uint64_t kD4CounterfoldJudgeId = UINT64_C(0x4d0a000000000104);
constexpr std::uint64_t kD4FoldwardenOathObjectiveId = UINT64_C(0x4d0a000000000201);
constexpr std::uint64_t kD4FoldwardenOathObjectiveHead = UINT64_C(0x4d0a000000000202);
constexpr std::uint64_t kD4GardenGateFountainId = UINT64_C(0x4d0a000000000301);

[[nodiscard]] universe::Coordinate
coordinate_for(const universe::AxisSchema &schema,
               const std::array<std::int64_t, universe::kAxisCapacity> &axes,
               bool &ready) noexcept {
  universe::CoordinateStatus status{};
  const auto coordinate = universe::make_coordinate(schema, axes, status);
  ready = ready && status == universe::CoordinateStatus::Valid;
  return coordinate;
}

[[nodiscard]] universe::PlaneIdentity
plane_for(const universe::AxisSchema &schema, std::uint8_t first,
          std::uint8_t second, bool &ready) noexcept {
  universe::PlaneStatus status{};
  const auto catalog = universe::make_plane_catalog(schema, status);
  ready = ready && status == universe::PlaneStatus::Valid;
  for (std::size_t index = 0; index < catalog.count; ++index) {
    if (catalog.planes[index].axis_a == first &&
        catalog.planes[index].axis_b == second) {
      return catalog.planes[index];
    }
  }
  ready = false;
  return {};
}

[[nodiscard]] actors::ActorResources resources(std::int32_t vitality) noexcept {
  return {
      .vitality = {{vitality}, {vitality}},
      .stability = {{5000}, {5000}},
      .lattice_energy = {{10000}, {10000}},
      .supplies = {{1000}, {1000}},
  };
}

[[nodiscard]] constexpr actors::Team mixed_team_v10(
    state::mixed_resident::ResidentTeamV1 team) noexcept {
  using Team = state::mixed_resident::ResidentTeamV1;
  if (team == Team::Wayfarer) return actors::Team::Player;
  if (team == Team::Allied) return actors::Team::Allied;
  return actors::Team::Hostile;
}

[[nodiscard]] constexpr actors::ArchetypeClass mixed_class_v10(
    std::size_t lane) noexcept {
  if (lane == 0U) return actors::ArchetypeClass::Player;
  if (lane == 1U || lane == 3U) return actors::ArchetypeClass::Champion;
  if (lane == 2U || lane == 4U) return actors::ArchetypeClass::Ghost;
  return actors::ArchetypeClass::Boss;
}

[[nodiscard]] std::uint64_t mixed_derived_head_v10(
    std::uint64_t first, std::uint64_t second,
    std::uint64_t third) noexcept {
  constexpr std::uint64_t prime = UINT64_C(1099511628211);
  std::uint64_t value = UINT64_C(14695981039346656037);
  const auto mix = [&](std::uint64_t input) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      value ^= static_cast<std::uint8_t>(input >> shift);
      value *= prime;
    }
  };
  mix(UINT64_C(0x4434524553563130)); // D4RESV10
  mix(first);
  mix(second);
  mix(third);
  return value == 0U ? UINT64_C(1) : value;
}

[[nodiscard]] std::uint64_t node_for_exact_coordinate_v10(
    const D4Environment &environment,
    const universe::Coordinate &coordinate) noexcept {
  constexpr std::array<std::uint64_t, 4U> nodes{
      kD4PlayerNode, kD4SeamSourceNode, kD4SeamDestinationNode,
      kD4NegativeAxis0Node};
  for (const auto node_id : nodes) {
    const auto *node = environment.topology.find_node(node_id);
    if (node != nullptr && node->coordinate == coordinate) return node_id;
  }
  return 0U;
}

[[nodiscard]] bool increment_i64_toward_v10(std::int64_t &value,
                                             std::int64_t target) noexcept {
  if (value == target) return true;
  if (value < target) {
    if (value == std::numeric_limits<std::int64_t>::max()) return false;
    ++value;
  } else {
    if (value == std::numeric_limits<std::int64_t>::min()) return false;
    --value;
  }
  return true;
}

[[nodiscard]] std::uint64_t
read_u64(const std::array<std::byte, kMaximumCommandPayloadBytes> &bytes,
         std::size_t offset) noexcept {
  std::uint64_t value = 0;
  for (std::size_t index = 0; index < 8; ++index) {
    value =
        (value << 8U) | std::to_integer<std::uint8_t>(bytes[offset + index]);
  }
  return value;
}

void write_u64(std::array<std::byte, kMaximumCommandPayloadBytes> &bytes,
               std::size_t offset, std::uint64_t value) noexcept {
  for (std::size_t index = 0; index < 8; ++index) {
    const auto shift = static_cast<unsigned>((7U - index) * 8U);
    bytes[offset + index] = static_cast<std::byte>(value >> shift);
  }
}

class HashWriter final {
public:
  void u8(std::uint8_t value) noexcept {
    value_ ^= value;
    value_ *= UINT64_C(1099511628211);
  }
  void u32(std::uint32_t value) noexcept {
    for (int shift = 24; shift >= 0; shift -= 8) {
      u8(static_cast<std::uint8_t>(value >> static_cast<unsigned>(shift)));
    }
  }
  void u64(std::uint64_t value) noexcept {
    for (int shift = 56; shift >= 0; shift -= 8) {
      u8(static_cast<std::uint8_t>(value >> static_cast<unsigned>(shift)));
    }
  }
  void bytes(std::span<const std::byte> values) noexcept {
    for (const auto value : values)
      u8(std::to_integer<std::uint8_t>(value));
  }
  [[nodiscard]] std::uint64_t finish() const noexcept { return value_; }

private:
  std::uint64_t value_ = UINT64_C(14695981039346656037);
};

constexpr std::uint64_t kPopulationFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kPopulationFnvPrime = UINT64_C(1099511628211);

void population_mix(std::uint64_t &hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    hash ^= static_cast<std::uint8_t>(value >> shift);
    hash *= kPopulationFnvPrime;
  }
}

void population_mix(std::uint64_t &hash, std::uint32_t value) noexcept {
  population_mix(hash, static_cast<std::uint64_t>(value));
}

void population_mix(std::uint64_t &hash, std::uint16_t value) noexcept {
  population_mix(hash, static_cast<std::uint64_t>(value));
}

void population_mix(std::uint64_t &hash, std::uint8_t value) noexcept {
  population_mix(hash, static_cast<std::uint64_t>(value));
}

[[nodiscard]] std::uint64_t population_binding_digest(
    const actors::population::D4PopulationResidentBindingV1 &value) noexcept {
  std::uint64_t hash = kPopulationFnvOffset;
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

[[nodiscard]] std::uint64_t population_result_digest(
    const actors::population::D4PopulationAdmissionResultV1 &result) noexcept {
  std::uint64_t hash = kPopulationFnvOffset;
  for (const auto &binding : result.bindings) population_mix(hash, binding.canonical_digest);
  const auto &receipt = result.receipt;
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

[[nodiscard]] bool active_population_lifecycle(
    ::latticewake::actors::population::ResidentLifecycleV1 lifecycle) noexcept {
  using Lifecycle = ::latticewake::actors::population::ResidentLifecycleV1;
  return lifecycle == Lifecycle::Active || lifecycle == Lifecycle::Injured;
}

[[nodiscard]] bool default_population_binding(
    const actors::population::D4PopulationResidentBindingV1 &value) noexcept {
  using ResidentLifecycle =
      ::latticewake::actors::population::ResidentLifecycleV1;
  using ResidentRole = ::latticewake::actors::population::ResidentRoleV1;
  using EnemyTier = ::latticewake::sim::encounter::generation::EnemyTierV1;
  return value.contract_version ==
             actors::population::kD4PopulationAdmissionContractVersion &&
         value.canonical_size == 0U && value.canonical_digest == 0U &&
         value.population_identity == 0U &&
         value.population_state_digest == 0U &&
         value.enemy_roster_identity == 0U && value.enemy_roster_digest == 0U &&
         value.resident_identity == 0U && value.law_generation_head == 0U &&
         value.habitat_receipt_id == 0U && value.faction_receipt_id == 0U &&
         value.doctrine_receipt_id == 0U && value.event_head == 0U &&
         value.lifecycle_proper_time == 0U && value.transit_state_head == 0U &&
         value.issuer_sequence_head == 0U &&
         value.stable_actor_identity == actors::StableActorIdentity{} &&
         value.actor_id == actors::ActorId{} && value.resident_index == 0U &&
         value.roster_entry_index == 0U && value.transit_lane == 0U &&
         value.issuer_lane == 0U && value.resident_role == ResidentRole::Civilian &&
         value.roster_tier == EnemyTier::Ordinary &&
         value.lifecycle == ResidentLifecycle::Developing && value.doctrine == 0U &&
         std::all_of(value.reserved.begin(), value.reserved.end(),
                     [](const std::uint8_t byte) { return byte == 0U; });
}

[[nodiscard]] bool default_population_receipt(
    const actors::population::D4PopulationAdmissionReceiptV1 &value) noexcept {
  return value.contract_version ==
             actors::population::kD4PopulationAdmissionContractVersion &&
         value.canonical_size == 0U && value.canonical_digest == 0U &&
         value.population_identity == 0U && value.population_state_digest == 0U &&
         value.enemy_roster_digest == 0U && value.event_head == 0U &&
         value.pending_event_identity == 0U && value.pending_event_sequence == 0U &&
         value.retained_bytes == 0U && value.scratch_bytes == 0U &&
         value.candidate_work_units == 0U && value.binding_count == 0U &&
         value.pending_event_count == 0U &&
         std::all_of(value.reserved.begin(), value.reserved.end(),
                     [](const std::uint8_t byte) { return byte == 0U; });
}

[[nodiscard]] bool default_population_admission_impl(
    const actors::population::D4PopulationAdmissionResultV1 &value) noexcept {
  if (!default_population_receipt(value.receipt)) return false;
  for (const auto &binding : value.bindings) {
    if (!default_population_binding(binding)) return false;
  }
  return true;
}

[[nodiscard]] bool valid_population_admission(
    const actors::population::D4PopulationAdmissionResultV1 &result,
    const D4State &state,
    const std::array<std::uint64_t, 4> &issuer_sequences) noexcept {
  using ::latticewake::actors::population::ResidentRoleV1;
  using ::latticewake::sim::actors::population::kD4PopulationAdmissionContractVersion;
  using ::latticewake::sim::actors::population::kD4PopulationAdmissionMaximumPendingEvents;
  const auto &receipt = result.receipt;
  if (receipt.contract_version != kD4PopulationAdmissionContractVersion ||
      receipt.canonical_size != sizeof(receipt) ||
      receipt.canonical_digest != population_result_digest(result) ||
      receipt.binding_count != kD4ResidentActorCount ||
      receipt.pending_event_count > kD4PopulationAdmissionMaximumPendingEvents ||
      receipt.population_identity == 0U || receipt.population_state_digest == 0U ||
      receipt.enemy_roster_digest == 0U || receipt.event_head == 0U ||
      receipt.retained_bytes != sizeof(result) || receipt.scratch_bytes != 0U ||
      receipt.candidate_work_units != 8U ||
      (receipt.pending_event_count == 0U &&
       (receipt.pending_event_identity != 0U || receipt.pending_event_sequence != 0U)) ||
      (receipt.pending_event_count == 1U &&
       (receipt.pending_event_identity <= receipt.event_head ||
        receipt.pending_event_sequence == 0U))) {
    return false;
  }
  for (const auto reserved : receipt.reserved) if (reserved != 0U) return false;
  const std::array<actors::ActorId, kD4ResidentActorCount> ids = {state.player, state.ghost};
  for (std::size_t lane = 0; lane < result.bindings.size(); ++lane) {
    const auto &binding = result.bindings[lane];
    actors::ActorView actor{};
    if (binding.contract_version != kD4PopulationAdmissionContractVersion ||
        binding.canonical_size != sizeof(binding) ||
        binding.canonical_digest != population_binding_digest(binding) ||
        binding.population_identity != receipt.population_identity ||
        binding.population_state_digest != receipt.population_state_digest ||
        binding.enemy_roster_digest != receipt.enemy_roster_digest ||
        binding.event_head != receipt.event_head || binding.resident_identity == 0U ||
        binding.enemy_roster_identity == 0U || binding.law_generation_head == 0U ||
        binding.habitat_receipt_id == 0U || binding.faction_receipt_id == 0U ||
        binding.doctrine_receipt_id == 0U || binding.lifecycle_proper_time == 0U ||
        binding.transit_lane != lane || binding.issuer_lane != lane ||
        binding.actor_id != ids[lane] || !state.roster.try_view(ids[lane], actor) ||
        actor.identity != binding.stable_actor_identity || actor.defeated ||
        binding.population_identity != actor.identity.universe_generation ||
        binding.resident_identity != actor.identity.spawn_serial ||
        state.transit[lane].actor_id != actor.identity.spawn_serial ||
        binding.transit_state_head != kD4PopulationGenesisTransitHead ||
        state.transit[lane].state_head < kD4PopulationGenesisTransitHead ||
        binding.issuer_sequence_head != kD4PopulationGenesisIssuerHead ||
        binding.issuer_sequence_head > issuer_sequences[lane] ||
        // Transit and issuer heads advance through legal commits, while the
        // admission receipt remains pinned to the independently known pre-tick
        // genesis image. Comparing against genesis—not the evolving live head
        // and not merely a nonfuture range—preserves liveness and rejects a
        // re-digested alternate historical origin during cold import.
        !active_population_lifecycle(binding.lifecycle)) {
      return false;
    }
    for (const auto reserved : binding.reserved) if (reserved != 0U) return false;
    if (lane == 0U) {
      if (actor.team != actors::Team::Player ||
          actor.archetype.classification != actors::ArchetypeClass::Player ||
          binding.resident_role != ResidentRoleV1::WayfarerChampion ||
          binding.roster_entry_index != 0xffU ||
          binding.roster_tier != encounter::generation::EnemyTierV1::Ordinary ||
          binding.doctrine != 0U) return false;
    } else {
      if (actor.team != actors::Team::Hostile ||
          actor.archetype.classification != actors::ArchetypeClass::Ghost ||
          binding.resident_role != ResidentRoleV1::Echo ||
          binding.roster_entry_index != 0U ||
          binding.roster_tier != encounter::generation::EnemyTierV1::Echo ||
          binding.doctrine > static_cast<std::uint8_t>(
              encounter::generation::EnemyDoctrineV1::ObjectivePressure)) return false;
    }
  }
  const auto &first = result.bindings[0];
  const auto &second = result.bindings[1];
  return first.resident_identity != second.resident_identity &&
         first.stable_actor_identity != second.stable_actor_identity &&
         first.actor_id != second.actor_id;
}

void encode_population_admission(
    HashWriter &writer,
    const actors::population::D4PopulationAdmissionResultV1 &result) noexcept {
  const auto &receipt = result.receipt;
  writer.u32(receipt.contract_version); writer.u32(receipt.canonical_size);
  writer.u64(receipt.canonical_digest); writer.u64(receipt.population_identity);
  writer.u64(receipt.population_state_digest); writer.u64(receipt.enemy_roster_digest);
  writer.u64(receipt.event_head); writer.u64(receipt.pending_event_identity);
  writer.u64(receipt.pending_event_sequence); writer.u32(receipt.retained_bytes);
  writer.u32(receipt.scratch_bytes); writer.u32(receipt.candidate_work_units);
  writer.u8(receipt.binding_count); writer.u8(receipt.pending_event_count);
  for (const auto byte : receipt.reserved) writer.u8(byte);
  for (const auto &binding : result.bindings) {
    writer.u32(binding.contract_version); writer.u32(binding.canonical_size);
    writer.u64(binding.canonical_digest); writer.u64(binding.population_identity);
    writer.u64(binding.population_state_digest); writer.u64(binding.enemy_roster_identity);
    writer.u64(binding.enemy_roster_digest); writer.u64(binding.resident_identity);
    writer.u64(binding.law_generation_head); writer.u64(binding.habitat_receipt_id);
    writer.u64(binding.faction_receipt_id); writer.u64(binding.doctrine_receipt_id);
    writer.u64(binding.event_head); writer.u64(binding.lifecycle_proper_time);
    writer.u64(binding.transit_state_head); writer.u64(binding.issuer_sequence_head);
    writer.u64(binding.stable_actor_identity.universe_generation);
    writer.u64(binding.stable_actor_identity.spawn_serial);
    writer.u32(binding.actor_id.slot); writer.u32(binding.actor_id.generation);
    writer.u8(binding.resident_index); writer.u8(binding.roster_entry_index);
    writer.u8(binding.transit_lane); writer.u8(binding.issuer_lane);
    writer.u8(static_cast<std::uint8_t>(binding.resident_role));
    writer.u8(static_cast<std::uint8_t>(binding.roster_tier));
    writer.u8(static_cast<std::uint8_t>(binding.lifecycle)); writer.u8(binding.doctrine);
    for (const auto byte : binding.reserved) writer.u8(byte);
  }
}

void encode_coordinate(HashWriter &writer,
                       const universe::Coordinate &coordinate) noexcept {
  writer.u8(coordinate.dimension);
  writer.u64(coordinate.schema_digest);
  writer.u64(coordinate.universe_id);
  writer.u64(coordinate.world_id);
  writer.u64(coordinate.topology_epoch);
  for (const auto axis : coordinate.axes)
    writer.u64(static_cast<std::uint64_t>(axis));
  writer.u64(coordinate.edge_progress.edge_id);
  writer.u64(coordinate.edge_progress.units);
}

void encode_transit(HashWriter &writer,
                    const universe::ActorTransitState &actor) noexcept {
  writer.u64(actor.actor_id);
  writer.u8(actor.actor_class);
  encode_coordinate(writer, actor.position);
  writer.u64(actor.node_id);
  writer.u8(static_cast<std::uint8_t>(actor.phase));
  writer.u64(actor.energy);
  writer.u64(actor.cooldown_until_tick);
  writer.u64(actor.state_head);
  writer.u64(actor.active_seam_id);
  encode_coordinate(writer, actor.transit_origin);
  writer.u64(actor.origin_node_id);
  encode_coordinate(writer, actor.pending_destination);
  writer.u64(actor.pending_destination_node_id);
  writer.u64(actor.departure_tick);
  writer.u64(actor.arrival_tick);
  writer.u8(static_cast<std::uint8_t>(actor.pending_occupancy_policy));
}

[[nodiscard]] bool encode_encounter(HashWriter &writer,
                                    const D4EncounterState &encounter) noexcept {
  writer.u32(encounter.version);
  writer.u64(encounter.encounter_id);
  writer.u64(encounter.content_head);
  writer.u64(encounter.roster_head);
  writer.u64(encounter.player_champion_id);
  writer.u64(encounter.ghost_id);
  writer.u64(encounter.enemy_champion_id);
  writer.u64(encounter.boss_id);
  writer.u64(encounter.objective_id);
  writer.u64(encounter.objective_head);
  writer.u64(encounter.fountain_id);
  writer.u64(encounter.telegraph_tick);
  writer.u64(encounter.guard_tick);
  writer.u32(encounter.fountain_stock);
  writer.u32(encounter.boss_strike_count);
  writer.u32(encounter.objective_guard_count);
  writer.u8(static_cast<std::uint8_t>(encounter.boss_phase));
  return encounter.version == kD4EncounterStateVersion &&
         encounter.encounter_id != 0 && encounter.content_head != 0 &&
         encounter.roster_head != 0 && encounter.player_champion_id != 0 &&
         encounter.ghost_id != 0 && encounter.enemy_champion_id != 0 &&
         encounter.boss_id != 0 && encounter.objective_id != 0 &&
         encounter.objective_head != 0 && encounter.fountain_id != 0 &&
         encounter.fountain_stock <= kD4FountainStockCapacity &&
         static_cast<std::uint8_t>(encounter.boss_phase) >=
             static_cast<std::uint8_t>(D4BossPhase::WeatherClaim) &&
         static_cast<std::uint8_t>(encounter.boss_phase) <=
             static_cast<std::uint8_t>(D4BossPhase::StrikeResolved);
}

[[nodiscard]] bool encode_weather_event(
    HashWriter &writer,
    const gameplay::climate::contract::WeatherEvent &event) noexcept {
  const auto encoded =
      gameplay::climate::contract::encode_weather_event_canonical(event);
  if (encoded.size == 0 || encoded.size > encoded.bytes.size()) return false;
  writer.u32(static_cast<std::uint32_t>(encoded.size));
  writer.bytes(std::span(encoded.bytes.data(), encoded.size));
  return true;
}

void encode_climate_binding(
    HashWriter &writer,
    const gameplay::climate::contract::TopologyZoneBinding &binding) noexcept {
  writer.u8(static_cast<std::uint8_t>(binding.target_kind));
  writer.u64(binding.target_id);
  writer.u64(binding.target_head);
  writer.u64(binding.zone_id);
  writer.u64(binding.safety_rule_id);
  writer.u8(binding.safety_roles);
  writer.u8(binding.preserved_during_weather ? 1U : 0U);
}

[[nodiscard]] bool encode_climate_runtime(HashWriter &writer,
                                          const D4ClimateRuntime &runtime) noexcept {
  writer.u8(runtime.enabled ? 1U : 0U);
  if (!runtime.enabled) return true;
  if (runtime.storage == nullptr) return false;
  const auto &storage = *runtime.storage;
  writer.u8(storage.proposal_pending ? 1U : 0U);
  const auto &proposal = storage.proposal;
  if (proposal.emitted_event_count > proposal.emitted_events.size()) return false;
  writer.u32(proposal.evolution_contract_version);
  writer.u64(proposal.manifest_digest);
  writer.u64(proposal.input_digest);
  writer.u64(proposal.output_digest);
  writer.u64(proposal.universe_tick);
  writer.u64(proposal.deterministic_seed);
  writer.u8(proposal.scalar_cpu_fallback_complete ? 1U : 0U);
  writer.u32(static_cast<std::uint32_t>(proposal.emitted_event_count));
  for (std::size_t index = 0; index < proposal.emitted_event_count; ++index) {
    if (!encode_weather_event(writer, proposal.emitted_events[index])) return false;
  }
  const auto &state = storage.state;
  if (state.event_count > state.events.size() || state.safety_count > state.safety.size() ||
      state.zone_effect_count > state.zone_effects.size()) return false;
  writer.u32(state.contract_version);
  writer.u64(state.universe_tick);
  writer.u64(state.context.universe_id);
  writer.u64(state.context.world_id);
  writer.u64(state.context.world_head);
  writer.u64(state.context.universe_law_head);
  writer.u64(state.context.celestial_solution_head);
  writer.u64(state.context.topology_head);
  writer.u64(state.context.material_head);
  writer.u64(state.context.field_head);
  writer.u64(state.seed.domain);
  writer.u64(state.seed.seed);
  writer.u64(state.seed.proposal_output_digest);
  writer.u64(state.head.state_id);
  writer.u64(state.head.generation);
  writer.u64(state.head.manifest_digest);
  writer.u64(state.head.proposal_output_digest);
  writer.u64(state.head.canonical_digest);
  writer.u32(static_cast<std::uint32_t>(state.event_count));
  for (std::size_t index = 0; index < state.event_count; ++index) {
    const auto &entry = state.events[index];
    if (!encode_weather_event(writer, entry.event)) return false;
    writer.u64(entry.event_digest);
    writer.u8(static_cast<std::uint8_t>(entry.phase));
  }
  writer.u32(static_cast<std::uint32_t>(state.safety_count));
  for (std::size_t index = 0; index < state.safety_count; ++index) {
    const auto &entry = state.safety[index];
    writer.u64(entry.event_id);
    writer.u64(entry.zone_id);
    writer.u64(entry.topology_head);
    encode_climate_binding(writer, entry.required_route);
    encode_climate_binding(writer, entry.shelter);
    encode_climate_binding(writer, entry.recovery_route);
  }
  writer.u32(static_cast<std::uint32_t>(state.zone_effect_count));
  for (std::size_t index = 0; index < state.zone_effect_count; ++index) {
    const auto &entry = state.zone_effects[index];
    writer.u64(entry.zone_id);
    writer.u8(static_cast<std::uint8_t>(entry.kind));
    writer.u64(entry.unit_id);
    writer.u8(static_cast<std::uint8_t>(entry.target_scope));
    writer.u64(entry.target_id);
    writer.u64(static_cast<std::uint64_t>(entry.value));
    writer.u64(entry.source_event_id);
  }
  return true;
}

[[nodiscard]] bool increment(std::uint64_t &value) noexcept {
  if (value == std::numeric_limits<std::uint64_t>::max())
    return false;
  ++value;
  return true;
}

[[nodiscard]] D4Rejection
apply_neighbor(const D4State &state_before, D4State &state,
               const universe::Neighbor &selected,
               const universe::SparseTopology &topology) noexcept {
  auto &actor = state.transit[0];
  const auto *node = topology.find_node(selected.node_id);
  if (node == nullptr ||
      actor.state_head == std::numeric_limits<std::uint64_t>::max()) {
    return D4Rejection::MovementStateOverflow;
  }
  std::uint64_t route_cost = 0;
  if (state_before.climate.enabled && state_before.climate.storage == nullptr)
    return D4Rejection::ClimateRejected;
  const auto *climate = state_before.climate.enabled
                            ? &state_before.climate.storage->state
                            : nullptr;
  if (climate != nullptr) {
    for (std::size_t index = 0; index < climate->zone_effect_count; ++index) {
      const auto &effect = climate->zone_effects[index];
      if (effect.kind != gameplay::climate::contract::WeatherEffectKind::TopologyRouteCost ||
          effect.target_scope != gameplay::climate::contract::EffectTargetScope::TopologyEdge ||
          effect.target_id != selected.edge_id ||
          effect.unit_id != static_cast<std::uint64_t>(
                                gameplay::climate::contract::EffectUnit::RouteCostUnits)) {
        continue;
      }
      if (effect.value < 0 || static_cast<std::uint64_t>(effect.value) >
                                  std::numeric_limits<std::uint64_t>::max() - route_cost) {
        return D4Rejection::ClimateRejected;
      }
      route_cost += static_cast<std::uint64_t>(effect.value);
    }
  }
  if (route_cost > actor.energy) return D4Rejection::ClimateRejected;
  actor.position = node->coordinate;
  actor.node_id = node->id;
  actor.energy -= route_cost;
  ++actor.state_head;
  return D4Rejection::None;
}

[[nodiscard]] bool stable_identity_matches(
    const actors::ActorView &actor,
    actors::StableActorIdentity observed) noexcept {
  return observed.universe_generation != 0 && observed.spawn_serial != 0 &&
         actor.identity == observed;
}

[[nodiscard]] std::uint64_t transition_receipt_id(
    std::uint64_t seam_id, std::uint64_t topology_head,
    std::uint64_t actor_state_head, std::uint64_t observation_tick) noexcept {
  // The receipt is never a pointer or a presentation token.  Reconstructing
  // it from all current immutable observation pins lets execution reject a
  // stale preview without storing a mutable consumer-side reservation.
  std::uint64_t value = UINT64_C(0x9e3779b97f4a7c15);
  const auto mix = [&value](std::uint64_t input) noexcept {
    value ^= input + UINT64_C(0x9e3779b97f4a7c15) + (value << 6U) +
             (value >> 2U);
  };
  mix(seam_id);
  mix(topology_head);
  mix(actor_state_head);
  mix(observation_tick);
  return value == 0 ? 1 : value;
}

// Reset in place: aggregate `{}` assignment can materialize a multi-megabyte
// temporary in every fixed-tick frame, including the climate-disabled path.
// Destruction/reconstruction preserves default member initialization without
// raw-clearing non-trivial contract types.
template <typename T> void reset_in_place(T &value) noexcept {
  std::destroy_at(std::addressof(value));
  std::construct_at(std::addressof(value));
}

void reset_climate_storage(D4ClimateStorage &storage) noexcept {
  reset_in_place(storage);
}

void encode_seam(HashWriter &writer,
                 const universe::SeamDefinition &seam) noexcept {
  writer.u64(seam.id);
  writer.u64(seam.inverse_id);
  writer.u64(seam.one_way_law_id);
  encode_coordinate(writer, seam.source_surface);
  writer.u64(seam.source_node_id);
  writer.u64(seam.destination_node_id);
  writer.u64(seam.plane.universe_id);
  writer.u64(seam.plane.schema_digest);
  writer.u8(seam.plane.dimension);
  writer.u8(seam.plane.axis_a);
  writer.u8(seam.plane.axis_b);
  writer.u64(seam.plane.axis_a_id);
  writer.u64(seam.plane.axis_b_id);
  writer.u8(seam.plane.catalog_index);
  for (std::size_t axis = 0; axis < universe::kAxisCapacity; ++axis) {
    writer.u8(seam.transform.source_for_destination[axis]);
    writer.u8(static_cast<std::uint8_t>(seam.transform.sign[axis]));
    writer.u64(static_cast<std::uint64_t>(seam.transform.translation[axis]));
  }
  writer.u64(seam.energy_cost);
  writer.u64(seam.transit_ticks);
  writer.u64(seam.cooldown_ticks);
  writer.u32(seam.risk_basis_points);
  writer.u32(seam.arrival_noise_milliunits);
  writer.u8(static_cast<std::uint8_t>(seam.occupancy_policy));
  writer.u64(seam.allowed_actor_mask);
  writer.u8(static_cast<std::uint8_t>(seam.ai_affordance));
  writer.u64(seam.preview_schema_id);
  writer.u64(seam.topology_head);
  writer.u64(seam.destination_head);
  writer.u64(seam.law_head);
  writer.u64(seam.preview_lifetime_ticks);
}

[[nodiscard]] bool encode_environment(HashWriter &writer,
                                      const D4Environment &environment) noexcept {
  if (!environment.ready) return false;
  writer.u8(environment.schema.dimension);
  writer.u64(environment.schema.universe_id);
  writer.u64(environment.schema.world_id);
  writer.u64(environment.schema.topology_epoch);
  writer.u64(environment.schema.spatial_unit_id);
  writer.u64(environment.schema.reference_frame_id);
  for (std::size_t axis = 0; axis < universe::kAxisCapacity; ++axis) {
    writer.u64(environment.schema.axis_ids[axis]);
    writer.u64(static_cast<std::uint64_t>(
        environment.schema.bounds[axis].minimum));
    writer.u64(static_cast<std::uint64_t>(
        environment.schema.bounds[axis].maximum));
  }
  writer.u64(environment.schema.schema_digest);
  encode_seam(writer, environment.seam);
  encode_seam(writer, environment.return_vow);
  writer.u64(environment.law_spec.law_id);
  writer.u64(environment.law_spec.generation);
  writer.u64(environment.law_spec.universe_id);
  writer.u64(environment.law_spec.world_id);
  writer.u64(environment.law_spec.reference_frame_id);
  writer.u64(environment.law_spec.topology_generation);
  writer.u64(environment.law_spec.ruleset_generation_first);
  writer.u64(environment.law_spec.ruleset_generation_last);
  writer.u64(environment.law_spec.parent_law_id);
  writer.u64(environment.law_spec.law_head);
  writer.u32(environment.law_spec.schema_version);
  writer.u8(static_cast<std::uint8_t>(environment.law_spec.time_unit));
  writer.u64(environment.law_spec.proper_time_rate.numerator);
  writer.u64(environment.law_spec.proper_time_rate.denominator);
  writer.u64(environment.law_context.universe_id);
  writer.u64(environment.law_context.world_id);
  writer.u64(environment.law_context.reference_frame_id);
  writer.u64(environment.law_context.topology_generation);
  writer.u64(environment.law_context.ruleset_generation);
  writer.u64(environment.law_context.active_parent_law_id);
  writer.u64(environment.law_context.active_law_head);
  writer.u8(static_cast<std::uint8_t>(environment.law_receipt.status));
  writer.u64(environment.law_receipt.law_id);
  writer.u64(environment.law_receipt.law_generation);
  writer.u64(environment.law_receipt.law_head);
  writer.u64(environment.law_receipt.applicability_digest);
  writer.u64(environment.law_receipt.receipt_digest);
  for (const auto node_id : {kD4PlayerNode, kD4SeamSourceNode,
                             kD4SeamDestinationNode, kD4NegativeAxis0Node}) {
    const auto *node = environment.topology.find_node(node_id);
    if (node == nullptr) return false;
    writer.u64(node->id);
    encode_coordinate(writer, node->coordinate);
    universe::TopologyStatus status{};
    const auto neighbors = environment.topology.neighbors(node_id, status);
    if (status != universe::TopologyStatus::Valid) return false;
    writer.u32(static_cast<std::uint32_t>(neighbors.count));
    for (std::size_t index = 0; index < neighbors.count; ++index) {
      writer.u64(neighbors.entries[index].node_id);
      writer.u64(neighbors.entries[index].edge_id);
      writer.u8(neighbors.entries[index].axis);
      writer.u8(static_cast<std::uint8_t>(neighbors.entries[index].sign));
    }
  }
  writer.u32(static_cast<std::uint32_t>(environment.causal_nodes.size()));
  for (const auto &node : environment.causal_nodes) writer.u64(node.id);
  writer.u32(static_cast<std::uint32_t>(environment.causal_edges.size()));
  for (const auto &edge : environment.causal_edges) {
    writer.u64(edge.id);
    writer.u64(edge.source_node_id);
    writer.u64(edge.destination_node_id);
    writer.u8(static_cast<std::uint8_t>(edge.transit_kind));
    writer.u64(static_cast<std::uint64_t>(edge.traversal_delay_ticks));
    writer.u64(static_cast<std::uint64_t>(edge.transit_delay_ticks));
  }
  writer.u8(environment.climate_manifest != nullptr ? 1U : 0U);
  writer.u8(environment.climate_setup_ready ? 1U : 0U);
  if (environment.climate_manifest != nullptr) {
    const auto &manifest = *environment.climate_manifest;
    writer.u32(manifest.schema_version);
    writer.u64(manifest.canonical_digest);
  }
  if (environment.climate_setup_ready) {
    const auto &proposal = environment.climate_proposal;
    if (proposal.emitted_event_count > proposal.emitted_events.size()) return false;
    writer.u32(proposal.evolution_contract_version);
    writer.u64(proposal.manifest_digest);
    writer.u64(proposal.input_digest);
    writer.u64(proposal.output_digest);
    writer.u64(proposal.universe_tick);
    writer.u64(proposal.deterministic_seed);
    writer.u8(proposal.scalar_cpu_fallback_complete ? 1U : 0U);
    writer.u32(static_cast<std::uint32_t>(proposal.emitted_event_count));
    for (std::size_t index = 0; index < proposal.emitted_event_count; ++index) {
      if (!encode_weather_event(writer, proposal.emitted_events[index])) return false;
    }
  }
  return true;
}

[[nodiscard]] const universe::SeamDefinition *seam_by_id(
    const D4Environment &environment, std::uint64_t seam_id) noexcept {
  if (seam_id == environment.seam.id) return &environment.seam;
  if (seam_id == environment.return_vow.id) return &environment.return_vow;
  return nullptr;
}

[[nodiscard]] const universe::SeamDefinition *seam_for_actor(
    const D4Environment &environment,
    const universe::ActorTransitState &actor) noexcept {
  if (actor.phase != universe::ActorTransitState::Phase::AtNode) return nullptr;
  if (actor.node_id == environment.seam.source_node_id &&
      actor.position == environment.seam.source_surface) {
    return &environment.seam;
  }
  if (actor.node_id == environment.return_vow.source_node_id &&
      actor.position == environment.return_vow.source_surface) {
    return &environment.return_vow;
  }
  return nullptr;
}

} // namespace

bool is_default_population_admission(
    const actors::population::D4PopulationAdmissionResultV1 &value) noexcept {
  return default_population_admission_impl(value);
}

D4Environment::D4Environment(std::uint64_t ruleset_generation,
                             const D4ClimateSetup &climate_setup) noexcept {
  bool valid = ruleset_generation != 0;
  std::array<std::uint64_t, universe::kAxisCapacity> ids{};
  std::array<universe::AxisBounds, universe::kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < 4; ++axis) {
    ids[axis] = 1001U + axis;
    bounds[axis] = {-8, 8};
  }
  universe::SchemaStatus schema_status{};
  schema = universe::make_axis_schema(4, kUniverseId, kWorldId,
                                      kTopologyGeneration, 1, kReferenceFrameId,
                                      ids, bounds, schema_status);
  valid = valid && schema_status == universe::SchemaStatus::Valid;
  topology = universe::SparseTopology(schema);

  std::array<std::int64_t, universe::kAxisCapacity> origin_axes{};
  auto source_axes = origin_axes;
  source_axes[0] = 1;
  auto negative_axes = origin_axes;
  negative_axes[0] = -1;
  const auto origin = coordinate_for(schema, origin_axes, valid);
  const auto source = coordinate_for(schema, source_axes, valid);
  const auto negative = coordinate_for(schema, negative_axes, valid);

  auto transform = universe::identity_transform(schema.dimension);
  transform.source_for_destination[0] = 3;
  transform.source_for_destination[3] = 0;
  seam = {
      .id = kD4SeamId,
      .inverse_id = kD4SeamId + 1U,
      .source_surface = source,
      .source_node_id = kD4SeamSourceNode,
      .destination_node_id = kD4SeamDestinationNode,
      .plane = plane_for(schema, 0, 3, valid),
      .transform = transform,
      .energy_cost = 1,
      .transit_ticks = 1,
      .cooldown_ticks = 2,
      .risk_basis_points = 0,
      .arrival_noise_milliunits = 0,
      .occupancy_policy = universe::OccupancyPolicy::Collide,
      .allowed_actor_mask = 1,
      .ai_affordance = universe::AiAffordance::PreviewAndUse,
      .preview_schema_id = 1,
      .topology_head = kTopologyHead,
      .destination_head = kDestinationHead,
      .law_head = kLawHead,
      .preview_lifetime_ticks = 1,
  };
  universe::Coordinate destination{};
  universe::SignedPermutationTransform inverse_transform{};
  valid =
      valid &&
      universe::validate_seam(schema, seam) == universe::SeamStatus::Valid &&
      universe::apply_transform(schema, seam.transform, source, destination) ==
          universe::SeamStatus::Valid &&
      universe::inverse_transform(schema, seam.plane, seam.transform,
                                  inverse_transform) ==
          universe::SeamStatus::Valid;
  return_vow = {
      .id = kD4ReturnVowSeamId,
      .inverse_id = kD4SeamId,
      .source_surface = destination,
      .source_node_id = kD4SeamDestinationNode,
      .destination_node_id = kD4SeamSourceNode,
      .plane = seam.plane,
      .transform = inverse_transform,
      .energy_cost = 1,
      .transit_ticks = 1,
      .cooldown_ticks = 2,
      .risk_basis_points = 0,
      .arrival_noise_milliunits = 0,
      .occupancy_policy = universe::OccupancyPolicy::Collide,
      .allowed_actor_mask = 1,
      .ai_affordance = universe::AiAffordance::PreviewAndUse,
      .preview_schema_id = 1,
      .topology_head = kTopologyHead,
      .destination_head = kDestinationHead,
      .law_head = kLawHead,
      .preview_lifetime_ticks = 1,
  };
  universe::Coordinate returned_source{};
  valid = valid && seam.inverse_id == return_vow.id &&
          return_vow.inverse_id == seam.id &&
          universe::validate_seam(schema, return_vow) ==
              universe::SeamStatus::Valid &&
          universe::apply_transform(schema, return_vow.transform, destination,
                                    returned_source) ==
              universe::SeamStatus::Valid &&
          returned_source == source;
  valid =
      valid &&
      topology.add_node({kD4PlayerNode, origin}) ==
          universe::TopologyStatus::Valid &&
      topology.add_node({kD4SeamSourceNode, source}) ==
          universe::TopologyStatus::Valid &&
      topology.add_node({kD4SeamDestinationNode, destination}) ==
          universe::TopologyStatus::Valid &&
      topology.add_node({kD4NegativeAxis0Node, negative}) ==
          universe::TopologyStatus::Valid &&
      topology.add_ordinary_edge({10, kD4PlayerNode, kD4SeamSourceNode}) ==
          universe::TopologyStatus::Valid &&
      topology.add_ordinary_edge({11, kD4PlayerNode, kD4NegativeAxis0Node}) ==
          universe::TopologyStatus::Valid;

  law_spec = {.law_id = 42,
              .generation = 1,
              .universe_id = kUniverseId,
              .world_id = kWorldId,
              .reference_frame_id = kReferenceFrameId,
              .topology_generation = kTopologyGeneration,
              .ruleset_generation_first = ruleset_generation,
              .ruleset_generation_last = ruleset_generation,
              .law_head = kLawHead,
              .proper_time_rate = {1, 1}};
  law_context = {.universe_id = kUniverseId,
                 .world_id = kWorldId,
                 .reference_frame_id = kReferenceFrameId,
                 .topology_generation = kTopologyGeneration,
                 .ruleset_generation = ruleset_generation,
                 .active_law_head = kLawHead};
  const auto law = physics::make_universe_law(law_spec);
  valid =
      valid && law.status == physics::LawStatus::Valid && law.law.has_value();
  if (law.law.has_value())
    law_receipt = physics::validate_universe_law(*law.law, law_context);
  valid = valid && law_receipt.status == physics::LawStatus::Valid;

  causal_nodes = {{{.id = kD4PlayerNode},
                   {.id = kD4SeamSourceNode},
                   {.id = kD4SeamDestinationNode}}};
  causal_edges = {{{.id = 1,
                    .source_node_id = kD4PlayerNode,
                    .destination_node_id = kD4SeamSourceNode,
                    .transit_kind = physics::CausalEdge::TransitKind::Ordinary,
                    .traversal_delay_ticks = 0},
                   {.id = 2,
                    .source_node_id = kD4SeamSourceNode,
                    .destination_node_id = kD4SeamDestinationNode,
                    .transit_kind = physics::CausalEdge::TransitKind::Seam,
                    .transit_delay_ticks = 1}}};
  if (climate_setup.manifest != nullptr) {
    const auto &proposal = climate_setup.proposal;
    if (proposal.emitted_events.size() > kD4ClimatePersistenceEventCapacity ||
        proposal.emitted_events.size() > climate_proposal.emitted_events.size()) {
      valid = false;
    } else {
      climate_manifest.reset(new (std::nothrow)
                                 gameplay::climate::contract::ClimateManifest(
                                     *climate_setup.manifest));
      valid = valid && climate_manifest != nullptr &&
              climate_manifest->universe_id == schema.universe_id &&
              climate_manifest->world_id == schema.world_id;
      climate_proposal = {
          .evolution_contract_version = proposal.evolution_contract_version,
          .manifest_digest = proposal.manifest_digest,
          .input_digest = proposal.input_digest,
          .output_digest = proposal.output_digest,
          .universe_tick = proposal.universe_tick,
          .deterministic_seed = proposal.deterministic_seed,
          .scalar_cpu_fallback_complete = proposal.scalar_cpu_fallback_complete,
          .emitted_event_count = proposal.emitted_events.size(),
      };
      for (std::size_t index = 0; index < climate_proposal.emitted_event_count;
           ++index) {
        climate_proposal.emitted_events[index] = proposal.emitted_events[index];
      }
      climate_setup_ready = true;
    }
  }
  ready = valid;
}

D4State::D4State(std::uint64_t content_generation,
                 const D4Environment &environment) noexcept
    : roster(content_generation) {
  if (!environment.ready || content_generation == 0)
    return;
  const actors::ActorDefinition player_definition{
      .content_generation = content_generation,
      .identity = {.universe_generation = 1, .spawn_serial = 1},
      .archetype = {.classification = actors::ArchetypeClass::Player,
                    .stable_id = 1,
                    .generation = content_generation},
      .team = actors::Team::Player,
      .resources = resources(10000)};
  const actors::ActorDefinition ghost_definition{
      .content_generation = content_generation,
      .identity = {.universe_generation = 1, .spawn_serial = 2},
      .archetype = {.classification = actors::ArchetypeClass::Ghost,
                    .stable_id = 2,
                    .generation = content_generation},
      .team = actors::Team::Hostile,
      .resources = resources(6000)};
  bool valid = roster.try_create(player_definition, player) ==
                   actors::ActorAdmission::None &&
               roster.try_create(ghost_definition, ghost) ==
                   actors::ActorAdmission::None;
  const auto *origin = environment.topology.find_node(kD4PlayerNode);
  const auto *destination =
      environment.topology.find_node(kD4SeamDestinationNode);
  valid = valid && origin != nullptr && destination != nullptr;
  if (!valid)
    return;
  transit[0] = {.actor_id = 1,
                .actor_class = 0,
                .position = origin->coordinate,
                .node_id = kD4PlayerNode,
                .phase = universe::ActorTransitState::Phase::AtNode,
                .energy = 10,
                .state_head = 1};
  transit[1] = {.actor_id = 2,
                .actor_class = 1,
                .position = destination->coordinate,
                .node_id = kD4SeamDestinationNode,
                .phase = universe::ActorTransitState::Phase::AtNode,
                .energy = 10,
                .state_head = 1};
  causal_ledger.count = 1;
  causal_ledger.events[0] = {
      .id = 1, .node_id = kD4PlayerNode, .observation_tick = 0};
  encounter = {.version = kD4EncounterStateVersion,
               .encounter_id = kD4CounterfoldAuditEncounterId,
               .content_head = kD4CounterfoldContentHead,
               .roster_head = kD4CounterfoldRosterHead,
               .player_champion_id = kD4PathfinderChampionId,
               .ghost_id = kD4CounterfoldGhostId,
               .enemy_champion_id = kD4PrismHeraldId,
               .boss_id = kD4CounterfoldJudgeId,
               .objective_id = kD4FoldwardenOathObjectiveId,
               .objective_head = kD4FoldwardenOathObjectiveHead,
               .fountain_id = kD4GardenGateFountainId,
               .fountain_stock = kD4FountainStockCapacity,
               .boss_phase = D4BossPhase::WeatherClaim};
  if (environment.climate_manifest != nullptr) {
    if (!environment.climate_setup_ready) return;
    climate.enabled = true;
    climate.storage.reset(new (std::nothrow) D4ClimateStorage{});
    climate.scratch.reset(new (std::nothrow) D4ClimateStorage{});
    if (climate.storage == nullptr || climate.scratch == nullptr) return;
    climate.storage->proposal_pending = true;
    climate.storage->proposal = environment.climate_proposal;
  }
  ready = true;
}

D4ResidentCoreStatusV10 admit_mixed_resident_core_v10(
    const D4Environment &environment,
    const state::mixed_resident::MixedResidentStateV1 &source,
    D4State &state,
    state::mixed_resident::D4ResidentBindingSetV2 &binding,
    state::mixed_resident::D4ResidentBindingReceiptV2 &receipt) noexcept {
  namespace mixed = state::mixed_resident;
  if (!environment.ready || !state.ready || source.state_tick != 0U ||
      source.universe_id != environment.schema.universe_id ||
      source.world_id != environment.schema.world_id ||
      source.axis_schema_digest != environment.schema.schema_digest ||
      mixed::validate_mixed_resident_state_v1(
          source, {.expected_heads = source.heads,
                   .universe_id = source.universe_id,
                   .world_id = source.world_id,
                   .axis_schema_digest = source.axis_schema_digest}) !=
          mixed::MixedResidentStateStatusV1::Ready) {
    return D4ResidentCoreStatusV10::InvalidSource;
  }

  actors::ActorRoster roster(state.roster.content_generation());
  std::array<actors::ActorId, kD4ResidentTransitCapacityV10> actors{};
  std::array<universe::ActorTransitState, kD4ResidentTransitCapacityV10>
      transit{};
  mixed::D4ResidentBindingSetV2 candidate{};
  candidate.heads = source.heads;
  candidate.universe_id = source.universe_id;
  candidate.world_id = source.world_id;
  candidate.axis_schema_digest = source.axis_schema_digest;
  candidate.actor_content_generation = state.roster.content_generation();
  candidate.active_lane_count =
      static_cast<std::uint8_t>(kD4ResidentTransitCapacityV10);

  for (std::size_t lane = 0U; lane < kD4ResidentTransitCapacityV10;
       ++lane) {
    const auto &source_lane = source.lanes[lane];
    if (source_lane.health_status.current_health >
            static_cast<std::uint32_t>(
                std::numeric_limits<std::int32_t>::max()) ||
        source_lane.health_status.maximum_health >
            static_cast<std::uint32_t>(
                std::numeric_limits<std::int32_t>::max()) ||
        ((lane == 0U || lane == 2U) &&
         source_lane.health_status.current_health == 0U)) {
      return D4ResidentCoreStatusV10::ResourceRangeExceeded;
    }
    auto actor_resources = resources(static_cast<std::int32_t>(
        source_lane.health_status.maximum_health));
    actor_resources.vitality.current.milli_units =
        static_cast<std::int32_t>(source_lane.health_status.current_health);
    const actors::ActorDefinition definition{
        .content_generation = state.roster.content_generation(),
        .identity = {.universe_generation = source.universe_id,
                     .spawn_serial = source_lane.stable_identity},
        .archetype = {.classification = mixed_class_v10(lane),
                      .stable_id = static_cast<std::uint32_t>(lane + 1U),
                      .generation = state.roster.content_generation()},
        .team = mixed_team_v10(source_lane.team),
        .resources = actor_resources};
    if (roster.try_create(definition, actors[lane]) !=
        actors::ActorAdmission::None) {
      return D4ResidentCoreStatusV10::RosterRejected;
    }

    std::array<std::int64_t, universe::kAxisCapacity> axes{};
    for (std::size_t axis = 0U; axis < source_lane.coordinate.axes.size();
         ++axis) {
      axes[axis] = source_lane.coordinate.axes[axis];
    }
    universe::CoordinateStatus coordinate_status{};
    const auto coordinate =
        universe::make_coordinate(environment.schema, axes, coordinate_status);
    if (coordinate_status != universe::CoordinateStatus::Valid)
      return D4ResidentCoreStatusV10::CoordinateRejected;
    const auto node_id = node_for_exact_coordinate_v10(environment, coordinate);
    const auto slot = kD4ResidentTransitSlotByLaneV10[lane];
    transit[slot] = {
        .actor_id = definition.identity.spawn_serial,
        .actor_class = static_cast<std::uint8_t>(lane),
        .position = coordinate,
        .node_id = node_id,
        .phase = node_id == 0U
                     ? universe::ActorTransitState::Phase::Displaced
                     : universe::ActorTransitState::Phase::AtNode,
        .energy = 10U,
        .state_head = source_lane.coordinate.coordinate_head};

    auto &bound = candidate.lanes[lane];
    bound.actor = actors[lane];
    bound.stable_identity = definition.identity;
    bound.faction_binding_identity = source_lane.faction_binding_identity;
    bound.content_binding_head = source_lane.content_binding_head;
    bound.faction_binding_head = source_lane.faction_binding_head;
    bound.doctrine_binding_head = source_lane.doctrine_binding_head;
    bound.embodiment_binding_head = source_lane.embodiment_binding_head;
    bound.boss_parent_identity = source_lane.boss.parent_identity;
    bound.boss_phase_head = source_lane.boss.phase_head;
    bound.boss_phase_generation = source_lane.boss.phase_generation;
    bound.role = source_lane.role;
    bound.team = source_lane.team;
    bound.lane = static_cast<std::uint8_t>(lane);
    bound.transit_slot = slot;
    bound.boss_component_ordinal = source_lane.boss.component_ordinal;
  }
  mixed::seal_d4_resident_binding_v2(candidate);
  const auto candidate_receipt =
      mixed::validate_d4_resident_binding_against_roster_v2(candidate, roster);
  if (candidate_receipt.status != mixed::D4ResidentBindingStatusV2::Ready)
    return D4ResidentCoreStatusV10::BindingRejected;

  state.roster = roster;
  state.player = actors[0U];
  state.ghost = actors[2U];
  state.transit = transit;
  state.active_transit_count = kD4ResidentTransitCapacityV10;
  binding = candidate;
  receipt = candidate_receipt;
  return D4ResidentCoreStatusV10::Ready;
}

bool validate_mixed_resident_core_v10(
    const D4Environment &environment, const D4State &state,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const state::mixed_resident::D4ResidentBindingReceiptV2 &receipt) noexcept {
  namespace mixed = state::mixed_resident;
  if (!environment.ready || !state.ready ||
      state.active_transit_count != kD4ResidentTransitCapacityV10 ||
      binding.universe_id != environment.schema.universe_id ||
      binding.world_id != environment.schema.world_id ||
      binding.axis_schema_digest != environment.schema.schema_digest)
    return false;
  const auto expected =
      mixed::validate_d4_resident_binding_against_roster_v2(binding,
                                                            state.roster);
  if (expected.status != mixed::D4ResidentBindingStatusV2::Ready ||
      expected.version != receipt.version ||
      expected.canonical_size != receipt.canonical_size ||
      expected.canonical_digest != receipt.canonical_digest ||
      expected.status != receipt.status ||
      expected.reserved != receipt.reserved ||
      expected.binding_digest != receipt.binding_digest ||
      expected.roster_digest != receipt.roster_digest ||
      expected.work_units != receipt.work_units ||
      expected.reserved1 != receipt.reserved1 ||
      binding.lanes[0U].actor != state.player ||
      binding.lanes[2U].actor != state.ghost) {
    return false;
  }
  std::array<bool, kD4ResidentTransitCapacityV10> seen{};
  for (std::size_t lane = 0U; lane < kD4ResidentTransitCapacityV10;
       ++lane) {
    const auto slot = binding.lanes[lane].transit_slot;
    if (slot >= state.active_transit_count || seen[slot]) return false;
    seen[slot] = true;
    const auto &transit = state.transit[slot];
    if (transit.actor_id != binding.lanes[lane].stable_identity.spawn_serial ||
        transit.actor_class != static_cast<std::uint8_t>(lane) ||
        transit.state_head == 0U ||
        transit.energy > 10U ||
        universe::validate_coordinate(environment.schema, transit.position) !=
            universe::CoordinateStatus::Valid) {
      return false;
    }
    if (transit.phase == universe::ActorTransitState::Phase::AtNode) {
      const auto *node = environment.topology.find_node(transit.node_id);
      if (node == nullptr || node->coordinate != transit.position ||
          transit.active_seam_id != 0U ||
          transit.pending_destination_node_id != 0U)
        return false;
    } else if (transit.phase ==
               universe::ActorTransitState::Phase::Displaced) {
      if (transit.node_id != 0U || transit.active_seam_id != 0U ||
          transit.pending_destination_node_id != 0U ||
          transit.departure_tick != 0U || transit.arrival_tick != 0U)
        return false;
    } else if (slot != 0U) {
      // Only the player has a currently admitted seam traversal command.
      return false;
    }
  }
  return true;
}

D4ResidentCoreStatusV10 advance_mixed_resident_core_v10(
    const D4Environment &environment, D4State &state,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding) noexcept {
  if (state.active_transit_count != kD4ResidentTransitCapacityV10)
    return D4ResidentCoreStatusV10::InvalidSource;
  const auto player_slot = binding.lanes[0U].transit_slot;
  if (player_slot >= state.active_transit_count)
    return D4ResidentCoreStatusV10::BindingRejected;
  const auto player = state.transit[player_slot].position;
  constexpr std::array<std::uint8_t, 4U> axes{1U, 0U, 2U, 3U};
  for (std::size_t index = 0U; index < axes.size(); ++index) {
    const std::size_t lane = index + 1U;
    const auto slot = binding.lanes[lane].transit_slot;
    if (slot >= state.active_transit_count)
      return D4ResidentCoreStatusV10::BindingRejected;
    auto &transit = state.transit[slot];
    if (!increment_i64_toward_v10(transit.position.axes[axes[index]],
                                  player.axes[axes[index]]) ||
        transit.state_head == std::numeric_limits<std::uint64_t>::max()) {
      return D4ResidentCoreStatusV10::ArithmeticOverflow;
    }
    ++transit.state_head;
    const auto node_id = node_for_exact_coordinate_v10(environment,
                                                        transit.position);
    transit.node_id = node_id;
    transit.phase = node_id == 0U
                        ? universe::ActorTransitState::Phase::Displaced
                        : universe::ActorTransitState::Phase::AtNode;
  }
  return D4ResidentCoreStatusV10::Ready;
}

bool derive_mixed_resident_semantic_v10(
    const D4Environment &environment, const D4State &state,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const std::array<std::uint64_t, 8> &issuer_sequences,
    state::mixed_resident::MixedResidentStateV1 &output) noexcept {
  namespace mixed = state::mixed_resident;
  const auto receipt =
      mixed::validate_d4_resident_binding_against_roster_v2(binding,
                                                            state.roster);
  if (!validate_mixed_resident_core_v10(environment, state, binding, receipt) ||
      issuer_sequences[7U] != 0U)
    return false;
  mixed::MixedResidentStateV1 candidate{};
  candidate.heads = binding.heads;
  candidate.universe_id = binding.universe_id;
  candidate.world_id = binding.world_id;
  candidate.axis_schema_digest = binding.axis_schema_digest;
  candidate.state_tick = state.time.universe_ticks;
  candidate.dimension = mixed::kMixedResidentDimensionV1;
  candidate.active_lane_count =
      static_cast<std::uint8_t>(kD4ResidentTransitCapacityV10);
  const auto boss_head = mixed_derived_head_v10(
      binding.lanes[5U].boss_phase_head, state.encounter.objective_head,
      state.encounter.boss_strike_count);
  const auto boss_generation =
      static_cast<std::uint32_t>(state.encounter.boss_phase);
  if (boss_generation == 0U) return false;
  for (std::size_t lane = 0U; lane < kD4ResidentTransitCapacityV10;
       ++lane) {
    const auto &bound = binding.lanes[lane];
    const auto &transit = state.transit[bound.transit_slot];
    actors::ActorView actor{};
    if (!state.roster.try_view(bound.actor, actor) ||
        actor.resources.vitality.current.milli_units < 0 ||
        actor.resources.vitality.maximum.milli_units <= 0)
      return false;
    auto &target = candidate.lanes[lane];
    target.stable_identity = bound.stable_identity.spawn_serial;
    target.faction_binding_identity = bound.faction_binding_identity;
    target.content_binding_head = bound.content_binding_head;
    target.faction_binding_head = bound.faction_binding_head;
    target.doctrine_binding_head = bound.doctrine_binding_head;
    target.embodiment_binding_head = bound.embodiment_binding_head;
    target.issuer_sequence = issuer_sequences[bound.transit_slot];
    target.issuer_sequence_head = mixed_derived_head_v10(
        bound.doctrine_binding_head, issuer_sequences[bound.transit_slot], lane);
    target.coordinate.coordinate_head = transit.state_head;
    target.coordinate.reference_frame_id = environment.schema.reference_frame_id;
    for (std::size_t axis = 0U; axis < target.coordinate.axes.size(); ++axis)
      target.coordinate.axes[axis] = transit.position.axes[axis];
    target.health_status.current_health = static_cast<std::uint32_t>(
        actor.resources.vitality.current.milli_units);
    target.health_status.maximum_health = static_cast<std::uint32_t>(
        actor.resources.vitality.maximum.milli_units);
    target.health_status.status_head = binding.heads.status_catalog_head;
    target.role = bound.role;
    target.team = bound.team;
    target.lane = static_cast<std::uint8_t>(lane);
    if (lane >= 5U) {
      target.health_status.status_mask =
          actor.defeated ? mixed::kStatusRetiredBitV1 : 0U;
      target.boss = {.parent_identity = bound.boss_parent_identity,
                     .phase_head = boss_head,
                     .phase_generation = boss_generation,
                     .component_ordinal = bound.boss_component_ordinal,
                     .active = static_cast<std::uint8_t>(actor.defeated ? 0U
                                                                        : 1U),
                     .retired = static_cast<std::uint8_t>(actor.defeated ? 1U
                                                                         : 0U)};
    }
  }
  mixed::seal_mixed_resident_state_v1(candidate);
  if (mixed::validate_mixed_resident_state_v1(
          candidate, {.expected_heads = candidate.heads,
                      .universe_id = candidate.universe_id,
                      .world_id = candidate.world_id,
                      .axis_schema_digest = candidate.axis_schema_digest}) !=
      mixed::MixedResidentStateStatusV1::Ready)
    return false;
  output = candidate;
  return true;
}

namespace {

[[nodiscard]] bool resident_issuer_binding(const D4State &state,
                                           std::uint32_t issuer_id,
                                           actors::ActorView &view) noexcept {
  if (!state.ready || issuer_id >= kD4ResidentActorCount)
    return false;
  const actors::ActorId actor =
      issuer_id == 0U ? state.player : state.ghost;
  if (!state.roster.try_view(actor, view) ||
      view.identity.universe_generation == 0 ||
      view.identity.spawn_serial == 0 ||
      state.transit[issuer_id].actor_id != view.identity.spawn_serial) {
    return false;
  }
  if (issuer_id == 0U) {
    return view.team == actors::Team::Player &&
           view.archetype.classification == actors::ArchetypeClass::Player;
  }
  return view.team == actors::Team::Hostile &&
         view.archetype.classification == actors::ArchetypeClass::Ghost;
}

[[nodiscard]] bool action_allowed_for_resident(std::uint32_t issuer_id,
                                                ActionKind kind) noexcept {
  if (issuer_id == 0U) {
    // The D4 player owns every implemented player action. Boss telegraph and
    // commit remain explicitly hostile-resident intents.
    return kind != ActionKind::TelegraphBossStrike &&
           kind != ActionKind::CommitBossStrike;
  }
  // The hostile's first universally legal policy output is Wait. Existing
  // encounter actions remain available only to this immutable resident,
  // preserving the authored Counterfold telegraph/commit authority.
  return kind == ActionKind::Wait || kind == ActionKind::TelegraphBossStrike ||
         kind == ActionKind::CommitBossStrike;
}

} // namespace

D4ResidentCommandAdmission admit_resident_command(
    const D4State &state, std::uint32_t issuer_id, std::uint32_t actor_id,
    ActionKind kind) noexcept {
  if (issuer_id != actor_id)
    return D4ResidentCommandAdmission::UnauthorizedIssuer;
  actors::ActorView actor{};
  if (!resident_issuer_binding(state, issuer_id, actor) || actor.defeated)
    return D4ResidentCommandAdmission::UnknownOrInactiveActor;
  return action_allowed_for_resident(issuer_id, kind)
             ? D4ResidentCommandAdmission::Ready
             : D4ResidentCommandAdmission::IllegalAction;
}

bool valid_resident_issuer_heads(
    const D4State &state,
    const std::array<std::uint64_t, 4> &issuer_sequences) noexcept {
  actors::ActorView player{};
  actors::ActorView ghost{};
  if (!resident_issuer_binding(state, 0U, player) ||
      !resident_issuer_binding(state, 1U, ghost)) {
    return false;
  }
  for (std::size_t index = kD4ResidentActorCount;
       index < issuer_sequences.size(); ++index) {
    if (issuer_sequences[index] != 0)
      return false;
  }
  return true;
}

D4PopulationAdmissionImportStatus admit_population_admission(
    const actors::population::D4PopulationAdmissionResultV1 &admission,
    bool cancellation_requested,
    const std::array<std::uint64_t, 4> &issuer_sequences,
    D4State &state) noexcept {
  if (cancellation_requested) return D4PopulationAdmissionImportStatus::Cancelled;
  // This is a composition/startup seam.  Permitting a replacement after a
  // fixed tick would make population provenance a second temporal authority.
  if (!state.ready || state.population_admitted)
    return D4PopulationAdmissionImportStatus::InvalidTiming;
  if (!valid_resident_issuer_heads(state, issuer_sequences))
    return D4PopulationAdmissionImportStatus::InvalidMapping;
  if (!valid_population_admission(admission, state, issuer_sequences))
    return D4PopulationAdmissionImportStatus::InvalidAdmission;
  state.population_admission = admission;
  state.population_admitted = true;
  return D4PopulationAdmissionImportStatus::Imported;
}

bool valid_command_payload(const Command &command) noexcept {
  // v1 transition payloads predate the v2 little-endian semantic payload
  // vocabulary and are retained exactly for replay/ABI compatibility.
  if (command.kind == ActionKind::CombatProbe ||
      command.kind == ActionKind::MoveNegativeAxis0) {
    return command.payload_size == 0;
  }
  if (command.kind == ActionKind::MovePositiveAxis0) {
    return command.payload_size == 0 ||
           command.payload_size == kD4TransitionPayloadBytes;
  }
  return validate_action_payload(command) == ActionPayloadStatus::Ready;
}

bool write_transition_payload(const D4TransitionPreview &preview,
                              Command &command) noexcept {
  if (!preview.ready || command.kind != ActionKind::MovePositiveAxis0)
    return false;
  command.payload.fill(std::byte{0});
  write_u64(command.payload, 0, preview.seam_id);
  write_u64(command.payload, 8, preview.actor_state_head);
  command.payload_size = kD4TransitionPayloadBytes;
  return true;
}

bool read_transition_payload(const Command &command, std::uint64_t &seam_id,
                             std::uint64_t &actor_state_head) noexcept {
  if (command.kind != ActionKind::MovePositiveAxis0 ||
      command.payload_size != kD4TransitionPayloadBytes)
    return false;
  seam_id = read_u64(command.payload, 0);
  actor_state_head = read_u64(command.payload, 8);
  return true;
}

D4TransitionPreview
preview_transition(const D4Environment &environment, const D4State &state,
                   std::uint64_t observation_tick) noexcept {
  D4TransitionPreview result;
  if (!environment.ready || !state.ready || observation_tick == 0)
    return result;
  const auto &actor = state.transit[0];
  const auto *seam = seam_for_actor(environment, actor);
  if (seam == nullptr) return result;
  const universe::TransitRequest request{
      .observation_tick = observation_tick,
      .topology_head = seam->topology_head,
      .destination_head = seam->destination_head,
      .law_head = seam->law_head,
      .actor_state_head = actor.state_head};
  const auto plan =
      universe::preview_transit(environment.schema, *seam, actor, request);
  if (plan.status != universe::TransitStatus::Ready)
    return result;
  result.ready = true;
  result.receipt_id = transition_receipt_id(
      plan.seam_id, seam->topology_head, actor.state_head, observation_tick);
  result.seam_id = plan.seam_id;
  result.actor_state_head = actor.state_head;
  result.observation_tick = observation_tick;
  result.expires_at_tick = plan.expires_at_tick;
  result.arrival_tick = plan.arrival_tick;
  for (std::size_t axis = 0; axis < result.destination_axes.size(); ++axis) {
    result.destination_axes[axis] = plan.destination.axes[axis];
  }
  return result;
}

bool cancel_transition(const D4Environment &environment, const D4State &state,
                       const D4TransitionPreview &preview) noexcept {
  const auto *seam = seam_by_id(environment, preview.seam_id);
  if (!preview.ready || seam == nullptr ||
      seam_for_actor(environment, state.transit[0]) != seam ||
      preview.actor_state_head != state.transit[0].state_head)
    return false;
  const universe::TransitRequest request{
      .observation_tick = preview.observation_tick,
      .topology_head = seam->topology_head,
      .destination_head = seam->destination_head,
      .law_head = seam->law_head,
      .actor_state_head = preview.actor_state_head};
  const auto plan = universe::preview_transit(
      environment.schema, *seam, state.transit[0], request);
  return universe::cancel_before_commit(plan, state.transit[0]) ==
         universe::PreviewCancellationStatus::Cancelled;
}

D4Rejection apply_ordinary_move(const D4Environment &environment,
                                D4State &state, std::int8_t sign) noexcept {
  auto &actor = state.transit[0];
  if (actor.phase != universe::ActorTransitState::Phase::AtNode ||
      (sign != -1 && sign != 1))
    return D4Rejection::IllegalMovement;
  universe::TopologyStatus status{};
  const auto neighbors = environment.topology.neighbors(actor.node_id, status);
  if (status != universe::TopologyStatus::Valid)
    return D4Rejection::IllegalMovement;
  const universe::Neighbor *selected = nullptr;
  for (std::size_t index = 0; index < neighbors.count; ++index) {
    if (neighbors.entries[index].axis == 0 &&
        neighbors.entries[index].sign == sign) {
      selected = &neighbors.entries[index];
      break;
    }
  }
  if (selected == nullptr)
    return D4Rejection::IllegalMovement;
  return apply_neighbor(state, state, *selected, environment.topology);
}

D4Rejection apply_observed_edge_move(const D4Environment &environment,
                                     D4State &state, std::uint64_t edge_id,
                                     std::uint64_t topology_head) noexcept {
  if (topology_head != environment.seam.topology_head)
    return D4Rejection::StaleTopology;
  const auto &actor = state.transit[0];
  if (actor.phase != universe::ActorTransitState::Phase::AtNode)
    return D4Rejection::IllegalMovement;
  universe::TopologyStatus status{};
  const auto neighbors = environment.topology.neighbors(actor.node_id, status);
  if (status != universe::TopologyStatus::Valid)
    return D4Rejection::IllegalMovement;
  for (std::size_t index = 0; index < neighbors.count; ++index) {
    if (neighbors.entries[index].edge_id == edge_id)
      return apply_neighbor(state, state, neighbors.entries[index],
                            environment.topology);
  }
  return D4Rejection::UnknownObservedEdge;
}

D4Rejection commit_transition(const D4Environment &environment, D4State &state,
                              const D4TransitionPreview &preview,
                              std::uint64_t commit_tick) noexcept {
  const auto *seam = seam_by_id(environment, preview.seam_id);
  if (!preview.ready || seam == nullptr ||
      seam_for_actor(environment, state.transit[0]) != seam) {
    return D4Rejection::WrongSeamPreview;
  }
  if (preview.actor_state_head != state.transit[0].state_head) {
    return D4Rejection::StaleActorPreview;
  }
  const universe::TransitRequest request{
      .observation_tick = preview.observation_tick,
      .topology_head = seam->topology_head,
      .destination_head = seam->destination_head,
      .law_head = seam->law_head,
      .actor_state_head = preview.actor_state_head};
  const auto plan = universe::preview_transit(
      environment.schema, *seam, state.transit[0], request);
  return universe::commit_transit(environment.schema, *seam, plan,
                                  commit_tick, state.transit[0]) ==
                 universe::TransitStatus::Ready
             ? D4Rejection::None
             : D4Rejection::TransitionRejected;
}

D4Rejection settle_transitions(const D4Environment &environment, D4State &state,
                               std::uint64_t tick) noexcept {
  const auto player_before = state.transit[0];
  if (state.active_transit_count > state.transit.size())
    return D4Rejection::TransitionRejected;
  const auto receipt = universe::settle_due_transits(
      environment.schema, tick,
      std::span(state.transit).first(state.active_transit_count));
  if (receipt.status == universe::SettlementStatus::InvalidActorState ||
      receipt.status == universe::SettlementStatus::CapacityExceeded) {
    return D4Rejection::TransitionRejected;
  }
  const auto &player_after = state.transit[0];
  if (player_before.phase != universe::ActorTransitState::Phase::InTransit ||
      player_before.arrival_tick != tick ||
      player_after.phase != universe::ActorTransitState::Phase::AtNode) {
    return D4Rejection::None;
  }
  if (player_before.active_seam_id == environment.seam.id &&
      player_before.transit_origin == environment.seam.source_surface &&
      player_before.pending_destination == environment.return_vow.source_surface &&
      player_after.node_id == environment.return_vow.source_node_id &&
      player_after.position == environment.return_vow.source_surface &&
      !state.return_vow.forward_settled) {
    state.return_vow = {.forward_settled = true,
                        .forward_arrival_tick = tick,
                        .origin = player_before.transit_origin,
                        .folded_destination = player_after.position};
  } else if (player_before.active_seam_id == environment.return_vow.id &&
             state.return_vow.forward_settled &&
             !state.return_vow.return_settled &&
             player_before.transit_origin ==
                 state.return_vow.folded_destination &&
             player_before.pending_destination == state.return_vow.origin &&
             player_after.node_id == environment.seam.source_node_id &&
             player_after.position == state.return_vow.origin &&
             tick > state.return_vow.forward_arrival_tick) {
    state.return_vow.return_settled = true;
    state.return_vow.return_arrival_tick = tick;
  }
  return D4Rejection::None;
}

bool has_completed_return_vow(const D4Environment &environment,
                              const D4State &state) noexcept {
  const auto &evidence = state.return_vow;
  if (!evidence.forward_settled || !evidence.return_settled ||
      evidence.forward_arrival_tick == 0 || evidence.return_arrival_tick == 0 ||
      evidence.return_arrival_tick <= evidence.forward_arrival_tick ||
      evidence.origin != environment.seam.source_surface ||
      evidence.folded_destination != environment.return_vow.source_surface) {
    return false;
  }
  universe::Coordinate destination{};
  universe::Coordinate returned{};
  return universe::apply_transform(environment.schema, environment.seam.transform,
                                   evidence.origin, destination) ==
             universe::SeamStatus::Valid &&
         destination == evidence.folded_destination &&
         universe::apply_transform(environment.schema,
                                   environment.return_vow.transform,
                                   evidence.folded_destination, returned) ==
             universe::SeamStatus::Valid &&
         returned == evidence.origin;
}

D4Rejection apply_targeted_q(const D4Environment &environment, D4State &state,
                             std::uint64_t tick,
                             std::uint64_t combat_entropy,
                             actors::StableActorIdentity target) noexcept {
  actors::ActorView player_view;
  actors::ActorView ghost_view;
  if (!state.roster.try_view(state.player, player_view) ||
      !state.roster.try_view(state.ghost, ghost_view) || player_view.defeated ||
      ghost_view.defeated || player_view.team != actors::Team::Player ||
      ghost_view.team != actors::Team::Hostile ||
      !stable_identity_matches(ghost_view, target))
    return D4Rejection::StaleTarget;
  if (player_view.identity.universe_generation == 0 ||
      player_view.identity.spawn_serial == 0)
    return D4Rejection::IllegalCombat;

  const physics::CausalGraphView graph{.topology_generation =
                                           kTopologyGeneration,
                                       .nodes = environment.causal_nodes,
                                       .edges = environment.causal_edges};
  const auto propagation = physics::propagate_causality(
      graph, {.topology_generation = kTopologyGeneration,
              .source_event_id = 1,
              .source_node_id = kD4PlayerNode,
              .cause_tick = 0});
  if (propagation.status != physics::CausalityStatus::Ready ||
      state.causal_ledger.count == 0 ||
      state.causal_ledger.count == physics::kMaximumCausalEvents) {
    return D4Rejection::CausalityRejected;
  }
  auto next_causal = state.causal_ledger;
  std::uint64_t event_id = next_causal.events[next_causal.count - 1U].id;
  if (!increment(event_id)) return D4Rejection::CausalityRejected;
  const std::array event = {
      physics::CausalEvent{.id = event_id,
                           .predecessor_id = 1,
                           .node_id = kD4SeamDestinationNode,
                           .observation_tick = tick}};
  if (physics::admit_causal_events(propagation, tick, event, false, next_causal)
          .status != physics::EventAdmissionStatus::Admitted) {
    return D4Rejection::CausalityRejected;
  }

  auto next_roster = state.roster;
  auto next_ledger = state.combat_ledger;
  combat::CombatResolver resolver;
  const std::int32_t entropy_damage =
      static_cast<std::int32_t>(combat_entropy & 0x3fU);
  const combat::DamageRequest request{
      .causation_id = state.next_combat_causation_id,
      .source = state.player,
      .target = state.ghost,
      .type = combat::DamageType::Spectral,
      .time_basis = combat::CombatTimeBasis::ProperTime,
      .vitality_damage = {1000 + entropy_damage},
      .stability_damage = {250},
      .bleeding = {.intensity = {100},
                   .duration_ticks = 3,
                   .time_basis = combat::CombatTimeBasis::ProperTime}};
  const auto receipt = resolver.apply_damage(next_roster, next_ledger, request);
  auto next_causation = state.next_combat_causation_id;
  if (!receipt.committed || !increment(next_causation)) {
    return D4Rejection::CombatRejected;
  }
  state.roster = next_roster;
  state.combat_ledger = next_ledger;
  state.causal_ledger = next_causal;
  state.next_combat_causation_id = next_causation;
  return D4Rejection::None;
}

D4Rejection apply_q(const D4Environment &environment, D4State &state,
                    std::uint64_t tick,
                    std::uint64_t combat_entropy) noexcept {
  actors::ActorView ghost_view;
  if (!state.roster.try_view(state.ghost, ghost_view))
    return D4Rejection::IllegalCombat;
  return apply_targeted_q(environment, state, tick, combat_entropy,
                          ghost_view.identity);
}

D4Rejection apply_route_pulse(const D4Environment &environment, D4State &state,
                               std::uint64_t tick) noexcept {
  if (state.transit[0].phase != universe::ActorTransitState::Phase::AtNode ||
      state.transit[0].node_id != kD4PlayerNode || tick == 0 ||
      state.causal_ledger.count == 0 ||
      state.causal_ledger.count == physics::kMaximumCausalEvents) {
    return D4Rejection::CausalityRejected;
  }
  const physics::CausalGraphView graph{.topology_generation =
                                           kTopologyGeneration,
                                       .nodes = environment.causal_nodes,
                                       .edges = environment.causal_edges};
  const auto propagation = physics::propagate_causality(
      graph, {.topology_generation = kTopologyGeneration,
              .source_event_id = 1,
              .source_node_id = kD4PlayerNode,
              .cause_tick = 0});
  if (propagation.status != physics::CausalityStatus::Ready)
    return D4Rejection::CausalityRejected;
  auto next_causal = state.causal_ledger;
  std::uint64_t event_id = next_causal.events[next_causal.count - 1U].id;
  if (!increment(event_id)) return D4Rejection::CausalityRejected;
  const std::array event = {
      physics::CausalEvent{.id = event_id,
                           .predecessor_id = 1,
                           .node_id = kD4SeamSourceNode,
                           .observation_tick = tick}};
  if (physics::admit_causal_events(propagation, tick, event, false, next_causal)
          .status != physics::EventAdmissionStatus::Admitted) {
    return D4Rejection::CausalityRejected;
  }
  state.causal_ledger = next_causal;
  return D4Rejection::None;
}

D4Rejection apply_causal_bandage(D4State &state,
                                  actors::StableActorIdentity target) noexcept {
  actors::ActorView player_view;
  actors::ActorView target_view;
  if (!state.roster.try_view(state.player, player_view) || player_view.defeated)
    return D4Rejection::IllegalCombat;
  actors::ActorId target_id{};
  if (state.roster.try_view(state.ghost, target_view) &&
      stable_identity_matches(target_view, target)) {
    target_id = state.ghost;
  } else if (stable_identity_matches(player_view, target)) {
    target_id = state.player;
  } else {
    return D4Rejection::StaleTarget;
  }
  if (state.combat_ledger.event_count() == 0)
    return D4Rejection::CausalityRejected;
  combat::CombatTrailEvent predecessor;
  if (!state.combat_ledger.try_event(state.combat_ledger.event_count() - 1U,
                                     predecessor)) {
    return D4Rejection::CombatRejected;
  }
  if (target_id == state.player) {
    if (state.transit[0].phase != universe::ActorTransitState::Phase::AtNode ||
        state.transit[0].node_id != kD4PlayerNode ||
        state.encounter.fountain_id == 0)
      return D4Rejection::FountainUnavailable;
    if (state.encounter.fountain_stock == 0)
      return D4Rejection::FountainExhausted;
  }
  auto next_roster = state.roster;
  auto next_ledger = state.combat_ledger;
  auto next_causation = state.next_combat_causation_id;
  combat::CombatResolver resolver;
  const auto receipt = resolver.apply_healing(
      next_roster, next_ledger,
      {.causation_id = next_causation,
       .predecessor_event_id = predecessor.event_id,
       .source = state.player,
       .target = target_id,
       .time_basis = combat::CombatTimeBasis::ProperTime,
       .vitality_healing = {500}});
  if (!receipt.committed || !increment(next_causation))
    return D4Rejection::CombatRejected;
  state.roster = next_roster;
  state.combat_ledger = next_ledger;
  state.next_combat_causation_id = next_causation;
  if (target_id == state.player) --state.encounter.fountain_stock;
  return D4Rejection::None;
}

D4Rejection apply_telegraph_boss_strike(D4State &state, std::uint64_t tick,
                                        ObjectivePayload target) noexcept {
  auto &encounter = state.encounter;
  if (tick == 0 || target.objective_id != encounter.objective_id)
    return D4Rejection::StaleObjective;
  if (target.objective_head != encounter.objective_head)
    return D4Rejection::StaleObjective;
  if (encounter.boss_phase != D4BossPhase::WeatherClaim &&
      encounter.boss_phase != D4BossPhase::StrikeResolved)
    return D4Rejection::IllegalEncounter;
  encounter.boss_phase = D4BossPhase::TelegraphVisible;
  encounter.telegraph_tick = tick;
  encounter.guard_tick = 0;
  return D4Rejection::None;
}

D4Rejection apply_guard_objective(D4State &state, std::uint64_t tick,
                                  ObjectivePayload target) noexcept {
  auto &encounter = state.encounter;
  if (tick == 0 || target.objective_id != encounter.objective_id ||
      target.objective_head != encounter.objective_head)
    return D4Rejection::StaleObjective;
  if (encounter.boss_phase != D4BossPhase::TelegraphVisible ||
      encounter.telegraph_tick == 0 || tick <= encounter.telegraph_tick)
    return D4Rejection::TelegraphMissing;
  if (encounter.objective_guard_count == std::numeric_limits<std::uint32_t>::max() ||
      encounter.objective_head == std::numeric_limits<std::uint64_t>::max())
    return D4Rejection::EncounterStateOverflow;
  ++encounter.objective_guard_count;
  ++encounter.objective_head;
  encounter.guard_tick = tick;
  encounter.boss_phase = D4BossPhase::TelegraphGuarded;
  return D4Rejection::None;
}

D4Rejection apply_commit_boss_strike(D4State &state, std::uint64_t tick,
                                     ObjectivePayload target) noexcept {
  auto &encounter = state.encounter;
  if (tick == 0 || target.objective_id != encounter.objective_id ||
      target.objective_head != encounter.objective_head)
    return D4Rejection::StaleObjective;
  if (encounter.boss_phase != D4BossPhase::TelegraphVisible &&
      encounter.boss_phase != D4BossPhase::TelegraphGuarded)
    return D4Rejection::TelegraphMissing;
  if (encounter.telegraph_tick == 0 || tick <= encounter.telegraph_tick)
    return D4Rejection::TelegraphEarly;
  if (encounter.boss_strike_count == std::numeric_limits<std::uint32_t>::max())
    return D4Rejection::EncounterStateOverflow;
  const bool guarded = encounter.boss_phase == D4BossPhase::TelegraphGuarded;
  auto next_roster = state.roster;
  auto next_ledger = state.combat_ledger;
  auto next_causation = state.next_combat_causation_id;
  combat::CombatResolver resolver;
  const auto receipt = resolver.apply_damage(
      next_roster, next_ledger,
      {.causation_id = next_causation,
       .predecessor_event_id = next_ledger.event_count() == 0
                                   ? combat::kNoPredecessorEvent
                                   : next_ledger.next_event_id() - 1U,
       .source = state.ghost,
       .target = state.player,
       .type = combat::DamageType::Spectral,
       .time_basis = combat::CombatTimeBasis::UniverseTime,
       .vitality_damage = {guarded ? 250 : 1500},
       .stability_damage = {guarded ? 100 : 500}});
  if (!receipt.committed || !increment(next_causation))
    return D4Rejection::CombatRejected;
  state.roster = next_roster;
  state.combat_ledger = next_ledger;
  state.next_combat_causation_id = next_causation;
  ++encounter.boss_strike_count;
  encounter.boss_phase = D4BossPhase::StrikeResolved;
  encounter.telegraph_tick = 0;
  encounter.guard_tick = 0;
  return D4Rejection::None;
}

D4Rejection advance_time_and_status(const D4Environment &environment,
                                    D4State &state) noexcept {
  const auto build = physics::make_universe_law(environment.law_spec);
  if (!build.law.has_value())
    return D4Rejection::TimeRejected;
  const auto advanced =
      physics::advance_time(*build.law, environment.law_context,
                            environment.law_receipt, state.time, 1, false);
  if (advanced.status != physics::TimeAdvanceStatus::Advanced) {
    return D4Rejection::TimeRejected;
  }
  actors::ActorView ghost;
  if (!state.roster.try_view(state.ghost, ghost))
    return D4Rejection::TimeRejected;
  bool has_proper_bleeding = false;
  for (std::size_t index = 0; index < ghost.status_count; ++index) {
    has_proper_bleeding =
        has_proper_bleeding ||
        (ghost.statuses[index].kind == actors::StatusKind::Bleeding &&
         ghost.statuses[index].time_basis ==
             actors::StatusTimeBasis::ProperTime);
  }
  if (has_proper_bleeding) {
    auto next_roster = state.roster;
    auto next_ledger = state.combat_ledger;
    auto next_causation = state.next_combat_causation_id;
    combat::CombatResolver resolver;
    const auto receipt = resolver.advance_time(
        next_roster, next_ledger,
        {.causation_id = next_causation,
         .target = state.ghost,
         .time_basis = combat::CombatTimeBasis::ProperTime,
         .elapsed_ticks = 1});
    if (!receipt.committed || !increment(next_causation)) {
      return D4Rejection::TimeRejected;
    }
    state.roster = next_roster;
    state.combat_ledger = next_ledger;
    state.next_combat_causation_id = next_causation;
  }
  state.time = advanced.state;
  return D4Rejection::None;
}

D4Rejection advance_climate(const D4Environment &environment, D4State &state,
                             std::uint64_t universe_tick) noexcept {
  if (!state.climate.enabled) return D4Rejection::None;
  if (environment.climate_manifest == nullptr || universe_tick == 0)
    return D4Rejection::ClimateRejected;
  auto &runtime = state.climate;
  if (runtime.storage == nullptr || runtime.scratch == nullptr)
    return D4Rejection::ClimateRejected;
  const auto &published = *runtime.storage;
  auto &candidate = *runtime.scratch;
  reset_climate_storage(candidate);
  gameplay::climate::ClimateGameplayProposal proposal{};
  if (published.proposal_pending) {
    if (published.proposal.universe_tick != universe_tick ||
        published.proposal.emitted_event_count > published.proposal.emitted_events.size()) {
      return D4Rejection::ClimateRejected;
    }
    proposal = {.evolution_contract_version = published.proposal.evolution_contract_version,
                .manifest_digest = published.proposal.manifest_digest,
                .input_digest = published.proposal.input_digest,
                .output_digest = published.proposal.output_digest,
                .universe_tick = published.proposal.universe_tick,
                .deterministic_seed = published.proposal.deterministic_seed,
                .scalar_cpu_fallback_complete = published.proposal.scalar_cpu_fallback_complete,
                .emitted_events = std::span(published.proposal.emitted_events.data(),
                                            published.proposal.emitted_event_count)};
  } else {
    if (published.state.head.state_id == 0 || published.state.head.generation ==
                                                std::numeric_limits<std::uint64_t>::max() ||
        published.state.seed.seed == 0 || published.state.head.canonical_digest == 0) {
      return D4Rejection::ClimateRejected;
    }
    proposal = {.manifest_digest = published.state.head.manifest_digest,
                .input_digest = published.state.head.canonical_digest,
                .output_digest = published.state.head.canonical_digest,
                .universe_tick = universe_tick,
                .deterministic_seed = published.state.seed.seed,
                .scalar_cpu_fallback_complete = true,
                .emitted_events = {}};
  }
  const auto &manifest = *environment.climate_manifest;
  const auto receipt = gameplay::climate::reduce_climate_gameplay(
      manifest,
      {.state_id = published.proposal_pending ? 1U : published.state.head.state_id,
       .generation = published.proposal_pending ? 1U : published.state.head.generation + 1U,
       .context = published.proposal_pending
                      ? gameplay::climate::contract::ClimateApplicationContext{
                            .universe_id = manifest.universe_id,
                            .world_id = manifest.world_id,
                            .world_head = manifest.world_head,
                            .universe_law_head = manifest.universe_law_head,
                            .celestial_solution_head = manifest.celestial_solution_head,
                            .topology_head = manifest.topology_head,
                            .material_head = manifest.material_head,
                            .field_head = manifest.field_head}
                      : published.state.context,
       .previous = published.proposal_pending ? nullptr : &published.state,
       .proposal = proposal},
      candidate.candidate_state, candidate.workspace);
  if (receipt.status != gameplay::climate::ClimateGameplayStatus::Ready)
    return D4Rejection::ClimateRejected;
  if (candidate.candidate_state.event_count >
      kD4ClimatePersistenceEventCapacity) {
    return D4Rejection::ClimateRejected;
  }
  candidate.state = candidate.candidate_state;
  reset_in_place(candidate.candidate_state);
  candidate.proposal_pending = false;
  reset_in_place(candidate.proposal);
  std::swap(runtime.storage, runtime.scratch);
  return D4Rejection::None;
}

D4CanonicalHash
canonical_hash(std::uint64_t base_hash, const D4Environment &environment,
               const D4State &state,
               const std::array<std::uint64_t, 4> &issuer_sequences) noexcept {
  if (!environment.ready || !state.ready)
    return {};
  HashWriter writer;
  writer.u32(kD4CanonicalEncodingVersion);
  writer.u64(base_hash);
  if (!encode_environment(writer, environment)) return {};
  writer.u8(state.ready ? 1U : 0U);
  if (!valid_resident_issuer_heads(state, issuer_sequences)) return {};
  writer.u8(state.population_admitted ? 1U : 0U);
  if (state.population_admitted) {
    if (!valid_population_admission(state.population_admission, state,
                                    issuer_sequences)) return {};
    encode_population_admission(writer, state.population_admission);
  } else if (!default_population_admission_impl(state.population_admission)) {
    return {};
  }
  // Each head is explicitly attached to the stable resident identity that is
  // permitted to advance it. This prevents an otherwise identical numeric
  // issuer lane from silently rebinding after a roster change or cold import.
  writer.u32(static_cast<std::uint32_t>(kD4ResidentActorCount));
  for (std::uint32_t issuer = 0; issuer < kD4ResidentActorCount; ++issuer) {
    actors::ActorView actor{};
    if (!resident_issuer_binding(state, issuer, actor)) return {};
    writer.u32(issuer);
    writer.u64(actor.identity.universe_generation);
    writer.u64(actor.identity.spawn_serial);
    writer.u64(issuer_sequences[issuer]);
  }
  for (std::size_t slot = 0U; slot < kD4ResidentActorCount; ++slot)
    encode_transit(writer, state.transit[slot]);
  writer.u32(state.player.slot);
  writer.u32(state.player.generation);
  writer.u32(state.ghost.slot);
  writer.u32(state.ghost.generation);
  actors::ActorRosterCanonicalBytes roster_bytes;
  if (!actors::try_encode_actor_roster(state.roster, roster_bytes)) return {};
  writer.u32(static_cast<std::uint32_t>(roster_bytes.size));
  writer.bytes(std::span(roster_bytes.bytes.data(), roster_bytes.size));
  combat::CombatCanonicalBytes combat_bytes;
  if (!combat::try_encode_combat_ledger(state.combat_ledger, combat_bytes))
    return {};
  writer.u32(static_cast<std::uint32_t>(combat_bytes.size));
  writer.bytes(std::span(combat_bytes.bytes.data(), combat_bytes.size));
  writer.u64(state.time.universe_ticks);
  writer.u64(state.time.proper_subticks);
  writer.u64(state.next_combat_causation_id);
  if (!encode_encounter(writer, state.encounter)) return {};
  const auto &return_vow = state.return_vow;
  if (!return_vow.forward_settled) {
    if (return_vow.return_settled || return_vow.forward_arrival_tick != 0 ||
        return_vow.return_arrival_tick != 0 ||
        return_vow.origin != universe::Coordinate{} ||
        return_vow.folded_destination != universe::Coordinate{}) {
      return {};
    }
  } else {
    universe::Coordinate expected_destination{};
    if (return_vow.forward_arrival_tick == 0 ||
        return_vow.origin != environment.seam.source_surface ||
        universe::apply_transform(environment.schema, environment.seam.transform,
                                  return_vow.origin, expected_destination) !=
            universe::SeamStatus::Valid ||
        expected_destination != return_vow.folded_destination ||
        return_vow.folded_destination != environment.return_vow.source_surface ||
        (!return_vow.return_settled && return_vow.return_arrival_tick != 0) ||
        (return_vow.return_settled &&
         !has_completed_return_vow(environment, state))) {
      return {};
    }
  }
  writer.u8(return_vow.forward_settled ? 1U : 0U);
  writer.u8(return_vow.return_settled ? 1U : 0U);
  writer.u64(return_vow.forward_arrival_tick);
  writer.u64(return_vow.return_arrival_tick);
  encode_coordinate(writer, return_vow.origin);
  encode_coordinate(writer, return_vow.folded_destination);
  writer.u32(static_cast<std::uint32_t>(state.causal_ledger.count));
  for (std::size_t index = 0; index < state.causal_ledger.count; ++index) {
    const auto &event = state.causal_ledger.events[index];
    writer.u64(event.id);
    writer.u64(event.predecessor_id);
    writer.u64(event.node_id);
    writer.u64(event.observation_tick);
  }
  if (!encode_climate_runtime(writer, state.climate)) return {};
  return {.encoded = true, .value = writer.finish()};
}

D4CanonicalHash canonical_hash_mixed_v10(
    std::uint64_t base_hash, const D4Environment &environment,
    const D4State &state,
    const std::array<std::uint64_t, 8> &issuer_sequences,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const state::mixed_resident::D4ResidentBindingReceiptV2 &receipt) noexcept {
  namespace mixed = state::mixed_resident;
  if (issuer_sequences[7U] != 0U ||
      !validate_mixed_resident_core_v10(environment, state, binding, receipt))
    return {};

  // Bind the v10-only owners ahead of the unchanged D4 v7 core encoding. The
  // legacy encoder below still owns exactly two operational lanes, preserving
  // every v8/v9 hash byte while v10 commits the remaining five transit owners,
  // all seven issuer heads, and the independently revalidated binding receipt.
  HashWriter extension;
  extension.u32(kD4SingleAuthorityCanonicalEncodingVersionV10);
  extension.u64(base_hash);
  extension.u32(static_cast<std::uint32_t>(state.active_transit_count));
  for (const auto sequence : issuer_sequences) extension.u64(sequence);
  for (std::size_t slot = kD4ResidentActorCount;
       slot < state.active_transit_count; ++slot) {
    encode_transit(extension, state.transit[slot]);
  }
  extension.u32(binding.version);
  extension.u32(binding.canonical_size);
  extension.u64(binding.canonical_digest);
  extension.u64(receipt.binding_digest);
  extension.u64(receipt.roster_digest);
  extension.u32(receipt.work_units);
  for (std::size_t lane = 0U; lane < binding.active_lane_count; ++lane) {
    const auto &value = binding.lanes[lane];
    extension.u32(value.actor.slot);
    extension.u32(value.actor.generation);
    extension.u64(value.stable_identity.universe_generation);
    extension.u64(value.stable_identity.spawn_serial);
    extension.u64(value.faction_binding_identity);
    extension.u64(value.content_binding_head);
    extension.u64(value.faction_binding_head);
    extension.u64(value.doctrine_binding_head);
    extension.u64(value.embodiment_binding_head);
    extension.u64(value.boss_parent_identity);
    extension.u64(value.boss_phase_head);
    extension.u32(value.boss_phase_generation);
    extension.u8(static_cast<std::uint8_t>(value.role));
    extension.u8(static_cast<std::uint8_t>(value.team));
    extension.u8(value.lane);
    extension.u8(value.transit_slot);
    extension.u8(value.boss_component_ordinal);
  }

  const std::array<std::uint64_t, 4U> legacy_issuer_view{
      issuer_sequences[0U], issuer_sequences[1U], 0U, 0U};
  return canonical_hash(extension.finish(), environment, state,
                        legacy_issuer_view);
}

D4CanonicalHash climate_runtime_digest(
    const D4ClimateRuntime &runtime) noexcept {
  HashWriter writer;
  writer.u32(kD4CanonicalEncodingVersion);
  if (!encode_climate_runtime(writer, runtime)) return {};
  return {.encoded = true, .value = writer.finish()};
}

D4CanonicalHash environment_digest(
    const D4Environment &environment) noexcept {
  HashWriter writer;
  writer.u32(kD4CanonicalEncodingVersion);
  if (!encode_environment(writer, environment)) return {};
  return {.encoded = true, .value = writer.finish()};
}

} // namespace latticewake::sim::integration
