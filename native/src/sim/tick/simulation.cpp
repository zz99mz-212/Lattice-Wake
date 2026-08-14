#include "sim/tick/simulation.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <utility>

#include "sim/actors/canonical_encoding.hpp"
#include "sim/combat/canonical_encoding.hpp"

namespace latticewake::sim {
namespace detail {

bool try_next_tick(std::uint64_t current, std::uint64_t &next) noexcept {
  if (current == std::numeric_limits<std::uint64_t>::max())
    return false;
  next = current + 1U;
  return true;
}

bool try_add_axis0(std::int64_t current, std::int64_t delta,
                   std::int64_t &next) noexcept {
  // The fixed command batch bounds delta to [-8, 8], so both threshold
  // expressions are representable under this kernel's admission contract.
  if (delta > 0 && current > std::numeric_limits<std::int64_t>::max() - delta)
    return false;
  if (delta < 0 && current < std::numeric_limits<std::int64_t>::min() - delta)
    return false;
  next = current + delta;
  return true;
}

} // namespace detail
namespace {

template <typename T> void reset_in_place(T &value) noexcept {
  std::destroy_at(std::addressof(value));
  std::construct_at(std::addressof(value));
}

[[nodiscard]] bool command_less(const Command &left,
                                const Command &right) noexcept {
  if (left.target_tick != right.target_tick)
    return left.target_tick < right.target_tick;
  if (left.issuer_id != right.issuer_id)
    return left.issuer_id < right.issuer_id;
  if (left.issuer_sequence != right.issuer_sequence)
    return left.issuer_sequence < right.issuer_sequence;
  return static_cast<std::uint16_t>(left.kind) <
         static_cast<std::uint16_t>(right.kind);
}

void sift_command_heap(std::span<Command> values, std::size_t root,
                       std::size_t count) noexcept {
  for (;;) {
    const std::size_t left = root * 2U + 1U;
    if (left >= count)
      return;
    std::size_t greater = left;
    const std::size_t right = left + 1U;
    if (right < count && command_less(values[greater], values[right]))
      greater = right;
    if (!command_less(values[root], values[greater]))
      return;
    std::swap(values[root], values[greater]);
    root = greater;
  }
}

void sort_commands(std::span<Command> values) noexcept {
  if (values.size() < 2U)
    return;
  for (std::size_t root = values.size() / 2U; root > 0U; --root)
    sift_command_heap(values, root - 1U, values.size());
  for (std::size_t count = values.size(); count > 1U; --count) {
    std::swap(values[0], values[count - 1U]);
    sift_command_heap(values, 0U, count - 1U);
  }
}

[[nodiscard]] bool known_action(ActionKind kind) noexcept {
  return is_known_action(kind);
}

[[nodiscard]] bool same_config(const SimulationConfig &left,
                               const SimulationConfig &right) noexcept {
  return left.session_id == right.session_id &&
         left.master_seed == right.master_seed &&
         left.ruleset_generation == right.ruleset_generation &&
         left.content_compatibility_generation ==
             right.content_compatibility_generation &&
         left.tick_pipeline_version == right.tick_pipeline_version &&
         left.resident_profile == right.resident_profile &&
         left.content_setup == right.content_setup;
}

[[nodiscard]] constexpr bool content_setup_empty(
    const D4ContentSetup &setup) noexcept {
  return setup == D4ContentSetup{};
}

[[nodiscard]] bool config_content_valid(const SimulationConfig &config) noexcept {
  return valid_d4_resident_profile(config.resident_profile) &&
         (content_setup_empty(config.content_setup) ||
          (valid_d4_content_setup(config.content_setup) &&
           config.content_setup.content_generation ==
               config.content_compatibility_generation));
}

[[nodiscard]] constexpr bool valid_issuer_sequences_for_profile(
    D4ResidentProfile profile,
    const std::array<std::uint64_t, kMaximumIssuers> &sequences,
    bool single_authority_v10 = false,
    std::uint64_t canonical_tick = 0U) noexcept {
  if (!valid_d4_resident_profile(profile)) return false;
  if (single_authority_v10) {
    if (profile != D4ResidentProfile::MixedSeven || sequences[7U] != 0U)
      return false;
    // Issuer slots 2-6 are owned exclusively by the deterministic resident
    // policies and advance exactly once per committed v10 tick. Slots 0/1
    // remain the externally sequenced player/ordinary-hostile authorities.
    for (std::size_t slot = 2U; slot <= 6U; ++slot)
      if (sequences[slot] != canonical_tick) return false;
    // External issuers may skip ticks but cannot have issued more than one
    // admitted command per canonical tick or claim a future sequence.
    return sequences[0U] <= canonical_tick && sequences[1U] <= canonical_tick;
  }
  // The legacy D4 actor roster owns only lanes 0-3.  MixedSeven owns its
  // seven issuer sequences in the separately sealed resident image, so these
  // legacy lanes remain zero for both profiles.
  for (std::size_t lane = 4U; lane < sequences.size(); ++lane) {
    if (sequences[lane] != 0U) return false;
  }
  return true;
}

[[nodiscard]] state::mixed_resident::MixedResidentImportContextV1
mixed_context(const state::mixed_resident::MixedResidentStateV1& state) noexcept {
  return {.expected_heads = state.heads, .universe_id = state.universe_id,
          .world_id = state.world_id, .axis_schema_digest = state.axis_schema_digest};
}

template <std::size_t Count>
[[nodiscard]] constexpr bool all_zero_bytes(
    const std::array<std::uint8_t, Count>& values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

[[nodiscard]] bool default_mixed_resident_lane(
    const state::mixed_resident::MixedResidentLaneV1& value) noexcept {
  using namespace state::mixed_resident;
  return value.stable_identity == 0U &&
         value.faction_binding_identity == 0U &&
         value.content_binding_head == 0U &&
         value.faction_binding_head == 0U &&
         value.doctrine_binding_head == 0U &&
         value.embodiment_binding_head == 0U && value.issuer_sequence == 0U &&
         value.issuer_sequence_head == 0U &&
         value.coordinate.coordinate_head == 0U &&
         value.coordinate.reference_frame_id == 0U &&
         value.coordinate.axes ==
             std::array<std::int64_t, kMixedResidentDimensionV1>{} &&
         value.health_status.current_health == 0U &&
         value.health_status.maximum_health == 0U &&
         value.health_status.status_mask == 0U &&
         value.health_status.reserved0 == 0U &&
         value.health_status.status_head == 0U &&
         value.boss.parent_identity == 0U && value.boss.phase_head == 0U &&
         value.boss.phase_generation == 0U &&
         value.boss.component_ordinal == 0U && value.boss.active == 0U &&
         value.boss.retired == 0U && value.boss.reserved0 == 0U &&
         value.role == static_cast<ResidentRoleV1>(0U) &&
         value.team == static_cast<ResidentTeamV1>(0U) && value.lane == 0U &&
         value.reserved0 == 0U && all_zero_bytes(value.reserved1);
}

[[nodiscard]] bool default_mixed_resident_shadow(
    const checkpoint::D4StateImage& d4) noexcept {
  using namespace state::mixed_resident;
  const auto& value = d4.mixed_resident;
  const auto& receipt = d4.mixed_receipt;
  if (d4.mixed_resident_admitted ||
      value.contract_version != kMixedResidentStateContractVersionV1 ||
      value.canonical_size != 0U || value.canonical_digest != 0U ||
      value.heads.configuration_head != 0U ||
      value.heads.content_catalog_head != 0U ||
      value.heads.faction_catalog_head != 0U ||
      value.heads.doctrine_catalog_head != 0U ||
      value.heads.embodiment_catalog_head != 0U ||
      value.heads.status_catalog_head != 0U || value.universe_id != 0U ||
      value.world_id != 0U || value.axis_schema_digest != 0U ||
      value.state_tick != 0U || value.dimension != 0U ||
      value.active_lane_count != 0U || !all_zero_bytes(value.reserved) ||
      receipt.contract_version != kMixedResidentStateContractVersionV1 ||
      receipt.canonical_size != 0U || receipt.canonical_digest != 0U ||
      receipt.status != MixedResidentStateStatusV1::InvalidReceipt ||
      !all_zero_bytes(receipt.reserved) || receipt.state_digest != 0U ||
      receipt.context_digest != 0U || receipt.work_units != 0U ||
      !all_zero_bytes(receipt.reserved1)) {
    return false;
  }
  for (const auto& lane : value.lanes)
    if (!default_mixed_resident_lane(lane)) return false;
  return true;
}

[[nodiscard]] checkpoint::D4ResidentBindingImageV10 binding_image_v10(
    const state::mixed_resident::D4ResidentBindingSetV2& value) noexcept {
  checkpoint::D4ResidentBindingImageV10 image{
      .version = value.version,
      .canonical_size = value.canonical_size,
      .canonical_digest = value.canonical_digest,
      .heads = value.heads,
      .universe_id = value.universe_id,
      .world_id = value.world_id,
      .axis_schema_digest = value.axis_schema_digest,
      .actor_content_generation = value.actor_content_generation,
      .active_lane_count = value.active_lane_count,
      .reserved = value.reserved};
  for (std::size_t lane = 0U; lane < image.lanes.size(); ++lane)
    image.lanes[lane] = value.lanes[lane];
  return image;
}

[[nodiscard]] state::mixed_resident::D4ResidentBindingSetV2 binding_from_image_v10(
    const checkpoint::D4ResidentBindingImageV10& image) noexcept {
  state::mixed_resident::D4ResidentBindingSetV2 value{};
  value.version = image.version;
  value.canonical_size = image.canonical_size;
  value.canonical_digest = image.canonical_digest;
  value.heads = image.heads;
  value.universe_id = image.universe_id;
  value.world_id = image.world_id;
  value.axis_schema_digest = image.axis_schema_digest;
  value.actor_content_generation = image.actor_content_generation;
  value.active_lane_count = image.active_lane_count;
  value.reserved = image.reserved;
  for (std::size_t lane = 0U; lane < image.lanes.size(); ++lane)
    value.lanes[lane] = image.lanes[lane];
  return value;
}

[[nodiscard]] std::uint64_t mixed_identity(std::uint64_t stable, std::uint64_t head,
                                           std::uint8_t lane, std::uint64_t domain) noexcept {
  constexpr std::uint64_t prime = UINT64_C(1099511628211);
  std::uint64_t value = UINT64_C(14695981039346656037);
  const auto mix = [&](std::uint64_t input) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) { value ^= static_cast<std::uint8_t>(input >> shift); value *= prime; }
  };
  mix(domain); mix(stable); mix(head); mix(lane); return value;
}

[[nodiscard]] std::uint64_t bind_mixed_resident_to_hash(
    std::uint64_t value, const state::mixed_resident::MixedResidentStateV1& state,
    const state::mixed_resident::MixedResidentValidationReceiptV1& receipt,
    std::uint64_t bootstrap_identity, std::uint64_t bootstrap_receipt_digest,
    std::uint64_t law_identity) noexcept {
  constexpr std::uint64_t prime = UINT64_C(1099511628211);
  const auto mix = [&](std::uint64_t input) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) { value ^= static_cast<std::uint8_t>(input >> shift); value *= prime; }
  };
  mix(UINT64_C(0x4d49584544525339)); // MIXEDRS9
  mix(state.canonical_digest); mix(receipt.canonical_digest); mix(bootstrap_identity);
  mix(bootstrap_receipt_digest); mix(law_identity); return value;
}

[[nodiscard]] tick::mixed_resident::MixedResidentTickRequestV1
make_mixed_tick_request(const state::mixed_resident::MixedResidentStateV1& state,
                        const state::mixed_resident::MixedResidentValidationReceiptV1& receipt,
                        const integration::D4Environment& environment,
                        std::span<const Command> commands, std::uint64_t next_tick) noexcept {
  namespace mixed = tick::mixed_resident;
  mixed::MixedResidentTickRequestV1 request{};
  request.state = &state; request.state_receipt = &receipt;
  request.authority.state_context = mixed_context(state);
  request.authority.configuration_head = state.heads.configuration_head;
  request.authority.content_head = state.heads.content_catalog_head;
  request.authority.doctrine_head = state.heads.doctrine_catalog_head;
  request.authority.law_head = environment.law_spec.law_head;
  request.authority.law_identity = environment.law_receipt.receipt_digest;
  request.tick = next_tick; request.deadline_tick = next_tick;
  request.work_ceiling = mixed::kMixedResidentTickMinimumWorkV1;
  for (std::size_t lane = 0U; lane < request.pins.size(); ++lane) {
    const auto stable = state.lanes[lane].stable_identity;
    request.pins[lane] = {.content_identity = mixed_identity(stable, state.heads.content_catalog_head,
        static_cast<std::uint8_t>(lane), UINT64_C(0x434f4e54454e5439)),
      .doctrine_identity = mixed_identity(stable, state.heads.doctrine_catalog_head,
        static_cast<std::uint8_t>(lane), UINT64_C(0x444f435452494e39)),
      .content_head = state.heads.content_catalog_head,
      .doctrine_head = state.heads.doctrine_catalog_head, .lane = static_cast<std::uint8_t>(lane)};
    const auto intent = lane == 0U ? mixed::MixedResidentIntentV1::WayfarerCommand
      : lane == 1U ? mixed::MixedResidentIntentV1::AlliedSupport
      : lane == 2U ? mixed::MixedResidentIntentV1::HostilePressure
      : lane == 3U ? mixed::MixedResidentIntentV1::ChampionCounter
      : lane == 4U ? mixed::MixedResidentIntentV1::EchoMorph : mixed::MixedResidentIntentV1::BossTelegraph;
    request.fallbacks[lane] = {.content_identity = request.pins[lane].content_identity,
      .doctrine_identity = request.pins[lane].doctrine_identity,
      .deterministic_fallback_identity = mixed_identity(stable, state.heads.doctrine_catalog_head,
        static_cast<std::uint8_t>(lane), UINT64_C(0x46414c4c4241434b)),
      .lane = static_cast<std::uint8_t>(lane), .intent = intent};
  }
  request.wayfarer_command = {.issuer_sequence = state.lanes[0].issuer_sequence + 1U,
      .content_identity = request.pins[0].content_identity,
      .doctrine_identity = request.pins[0].doctrine_identity};
  for (const auto& command : commands) {
    if (command.issuer_id != 0U) continue;
    if (command.kind == ActionKind::MovePositiveAxis0) {
      request.wayfarer_command.axis_delta[0] = 1;
      request.wayfarer_command.kind = mixed::MixedResidentWayfarerCommandKindV1::Step;
    } else if (command.kind == ActionKind::MoveNegativeAxis0) {
      request.wayfarer_command.axis_delta[0] = -1;
      request.wayfarer_command.kind = mixed::MixedResidentWayfarerCommandKindV1::Step;
    } else if (command.kind == ActionKind::TargetedQStrike || command.kind == ActionKind::CombatProbe) {
      request.wayfarer_command.kind = mixed::MixedResidentWayfarerCommandKindV1::Strike;
    } else if (command.kind == ActionKind::GuardObjective) {
      request.wayfarer_command.kind = mixed::MixedResidentWayfarerCommandKindV1::Guard;
    }
    break;
  }
  return request;
}

[[nodiscard]] constexpr std::array<std::uint64_t, 4>
d4_issuer_lanes(const std::array<std::uint64_t, kMaximumIssuers> &sequences) noexcept {
  return {sequences[0], sequences[1], sequences[2], sequences[3]};
}

[[nodiscard]] std::uint64_t bind_content_setup_to_hash(
    std::uint64_t value, const D4ContentSetup &setup) noexcept {
  // Preserve the legacy no-content identity exactly. Content-enabled D4 uses
  // a domain-separated fixed little-endian image.
  if (content_setup_empty(setup)) return value;
  constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
  auto mix_u8 = [&](std::uint8_t byte) noexcept {
    value ^= byte;
    value *= kFnvPrime;
  };
  auto mix_u32 = [&](std::uint32_t input) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      mix_u8(static_cast<std::uint8_t>(input >> shift));
  };
  auto mix_u64 = [&](std::uint64_t input) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      mix_u8(static_cast<std::uint8_t>(input >> shift));
  };
  mix_u64(UINT64_C(0x4434434f4e54454e)); // D4CONTEN domain
  mix_u32(setup.contract_version);
  mix_u64(setup.catalog_digest);
  mix_u32(setup.content_generation);
  mix_u32(setup.canonical_bytes);
  for (const auto &binding : setup.active_controls) {
    mix_u8(static_cast<std::uint8_t>(binding.control));
    mix_u32(static_cast<std::uint16_t>(binding.action));
    mix_u8(binding.content_entry);
  }
  return value;
}

[[nodiscard]] std::uint64_t bind_resident_profile_to_hash(
    std::uint64_t value, D4ResidentProfile profile) noexcept {
  // Preserve every LegacyPair hash byte-for-byte. MixedSeven has a distinct
  // configuration identity even before its actor population is admitted.
  if (profile == D4ResidentProfile::LegacyPair) return value;
  constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
  auto mix_u8 = [&](std::uint8_t byte) noexcept {
    value ^= byte;
    value *= kFnvPrime;
  };
  constexpr std::uint64_t kDomain = UINT64_C(0x4434524553505246); // D4RESPRF
  for (unsigned shift = 0; shift < 64U; shift += 8U)
    mix_u8(static_cast<std::uint8_t>(kDomain >> shift));
  mix_u8(static_cast<std::uint8_t>(profile));
  return value;
}

[[nodiscard]] bool same_canonical(const CanonicalStateForHash &left,
                                  const CanonicalStateForHash &right) noexcept {
  return left.tick == right.tick && left.session_id == right.session_id &&
         left.ruleset_generation == right.ruleset_generation &&
         left.content_compatibility_generation ==
             right.content_compatibility_generation &&
         left.tick_pipeline_version == right.tick_pipeline_version &&
         left.actor0_axis0 == right.actor0_axis0 &&
         left.combat_entropy == right.combat_entropy &&
         left.accepted_command_count == right.accepted_command_count &&
         left.last_issuer_sequence == right.last_issuer_sequence;
}

[[nodiscard]] checkpoint::ConfigurationImage
configuration_image(const SimulationConfig &config) noexcept {
  return {.session_id = config.session_id,
          .master_seed = config.master_seed,
          .ruleset_generation = config.ruleset_generation,
          .content_compatibility_generation =
              config.content_compatibility_generation,
          .tick_pipeline_version = config.tick_pipeline_version,
          .resident_profile = config.resident_profile,
          .content_setup = config.content_setup};
}

[[nodiscard]] checkpoint::EnvironmentPins
environment_pins(const integration::D4Environment &environment,
                 const D4ContentSetup &content_setup,
                 std::uint32_t canonical_encoding_version =
                     integration::kD4CanonicalEncodingVersion) noexcept {
  const auto digest = integration::environment_digest(environment);
  return {
      .dimension = environment.schema.dimension,
      .universe_id = environment.schema.universe_id,
      .world_id = environment.schema.world_id,
      .topology_epoch = environment.schema.topology_epoch,
      .schema_digest = environment.schema.schema_digest,
      .law_generation = environment.law_spec.generation,
      .law_head = environment.law_spec.law_head,
      .law_receipt_digest = environment.law_receipt.receipt_digest,
      .seam_id = environment.seam.id,
      .seam_topology_head = environment.seam.topology_head,
      .seam_destination_head = environment.seam.destination_head,
      .environment_digest = digest.encoded ? digest.value : 0,
      .d4_canonical_encoding_version =
          canonical_encoding_version,
      .actor_roster_encoding_version =
          actors::kActorRosterCanonicalEncodingVersion,
      .combat_encoding_version = combat::kCombatCanonicalEncodingVersion,
      .climate_gameplay_contract_version =
          environment.climate_manifest != nullptr
              ? gameplay::climate::kClimateGameplayContractVersion
              : 0,
      .climate_manifest_schema_version =
          environment.climate_manifest != nullptr
              ? environment.climate_manifest->schema_version
              : 0,
      .climate_manifest_digest = environment.climate_manifest != nullptr
                                     ? environment.climate_manifest->canonical_digest
                                     : 0,
      .content_setup = content_setup,
  };
}

[[nodiscard]] integration::D4ClimateSetup
climate_setup_from_environment(
    const integration::D4Environment &environment) noexcept {
  if (environment.climate_manifest == nullptr ||
      !environment.climate_setup_ready) {
    return {};
  }
  const auto &source = environment.climate_proposal;
  return {.manifest = &*environment.climate_manifest,
          .proposal = {.evolution_contract_version = source.evolution_contract_version,
                       .manifest_digest = source.manifest_digest,
                       .input_digest = source.input_digest,
                       .output_digest = source.output_digest,
                       .universe_tick = source.universe_tick,
                       .deterministic_seed = source.deterministic_seed,
                       .scalar_cpu_fallback_complete =
                           source.scalar_cpu_fallback_complete,
                       .emitted_events = std::span(source.emitted_events.data(),
                                                   source.emitted_event_count)}};
}

[[nodiscard]] bool same_weather_event(
    const universe::climate::WeatherEvent& left,
    const universe::climate::WeatherEvent& right) noexcept {
  if (left.event_id != right.event_id ||
      left.manifest_id != right.manifest_id ||
      left.manifest_generation != right.manifest_generation ||
      left.manifest_digest != right.manifest_digest ||
      left.universe_id != right.universe_id || left.world_id != right.world_id ||
      left.world_head != right.world_head || left.law_head != right.law_head ||
      left.topology_head != right.topology_head ||
      left.event_type_id != right.event_type_id ||
      left.cause_forcing_id != right.cause_forcing_id ||
      left.season_id != right.season_id || left.zone_id != right.zone_id ||
      left.start_universe_tick != right.start_universe_tick ||
      left.end_universe_tick != right.end_universe_tick ||
      left.update_cadence_ticks != right.update_cadence_ticks ||
      left.forecast != right.forecast || left.effect_count != right.effect_count ||
      left.manifest_schema_version != right.manifest_schema_version ||
      left.effect_count > left.effects.size()) {
    return false;
  }
  for (std::size_t index = 0U; index < left.effects.size(); ++index) {
    if (left.effects[index] != right.effects[index]) return false;
  }
  return true;
}

// A decoded climate setup is never accepted merely because its enabled bit is
// present. Both manifest specs are independently admitted, their canonical
// identities must match, and every proposal scalar/event is compared before a
// D6 cold candidate is allowed to use it.
[[nodiscard]] bool same_resumable_climate_setup(
    const D4ResumableClimateSetupImage& left,
    const D4ResumableClimateSetupImage& right) noexcept {
  if (left.evolution_contract_version != right.evolution_contract_version ||
      left.manifest_digest != right.manifest_digest ||
      left.input_digest != right.input_digest ||
      left.output_digest != right.output_digest ||
      left.universe_tick != right.universe_tick ||
      left.deterministic_seed != right.deterministic_seed ||
      left.scalar_cpu_fallback_complete != right.scalar_cpu_fallback_complete ||
      left.emitted_event_count != right.emitted_event_count ||
      left.emitted_event_count > left.emitted_events.size() ||
      left.evolution_contract_version !=
          gameplay::climate::evolution::kClimateEvolutionContractVersion) {
    return false;
  }
  const auto left_manifest = universe::climate::make_climate_manifest(left.manifest);
  const auto right_manifest =
      universe::climate::make_climate_manifest(right.manifest);
  if (left_manifest.status != universe::climate::ManifestStatus::Valid ||
      right_manifest.status != universe::climate::ManifestStatus::Valid ||
      !left_manifest.manifest.has_value() || !right_manifest.manifest.has_value() ||
      left_manifest.manifest->canonical_digest != left.manifest_digest ||
      right_manifest.manifest->canonical_digest != right.manifest_digest ||
      left_manifest.manifest->canonical_digest !=
          right_manifest.manifest->canonical_digest) {
    return false;
  }
  for (std::size_t index = 0U; index < left.emitted_events.size(); ++index) {
    if (!same_weather_event(left.emitted_events[index],
                            right.emitted_events[index])) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] std::uint16_t disclosed_axis_mask(
    const universe::AxisSchema &schema) noexcept {
  if (schema.dimension == 0 || schema.dimension > 16) return 0;
  return static_cast<std::uint16_t>((UINT32_C(1) << schema.dimension) - 1U);
}

[[nodiscard]] bool export_projection_edge(
    const integration::D4Environment &environment, std::uint64_t edge_id,
    std::uint64_t endpoint_a_id, std::uint64_t endpoint_b_id,
    D4ProjectionTopologyEdgeV1 &output) noexcept {
  const auto *endpoint_a = environment.topology.find_node(endpoint_a_id);
  const auto *endpoint_b = environment.topology.find_node(endpoint_b_id);
  if (endpoint_a == nullptr || endpoint_b == nullptr ||
      universe::validate_coordinate(environment.schema,
                                    endpoint_a->coordinate) !=
          universe::CoordinateStatus::Valid ||
      universe::validate_coordinate(environment.schema,
                                    endpoint_b->coordinate) !=
          universe::CoordinateStatus::Valid) {
    return false;
  }
  universe::TopologyStatus topology_status{};
  const auto neighbors = environment.topology.neighbors(endpoint_a_id,
                                                        topology_status);
  const auto linked = std::find_if(
      neighbors.entries.begin(), neighbors.entries.begin() + neighbors.count,
      [edge_id, endpoint_b_id](const universe::Neighbor &neighbor) {
        return neighbor.edge_id == edge_id && neighbor.node_id == endpoint_b_id;
      });
  if (topology_status != universe::TopologyStatus::Valid ||
      linked == neighbors.entries.begin() + neighbors.count) {
    return false;
  }
  output = {.edge_id = edge_id,
            .endpoint_a_node_id = endpoint_a_id,
            .endpoint_b_node_id = endpoint_b_id,
            .endpoint_a = endpoint_a->coordinate,
            .endpoint_b = endpoint_b->coordinate};
  return true;
}

[[nodiscard]] const gameplay::climate::contract::WeatherEventTypeDefinition *
projection_event_type(
    const gameplay::climate::contract::ClimateManifest &manifest,
    std::uint64_t event_type_id) noexcept {
  for (std::size_t index = 0; index < manifest.event_type_count; ++index) {
    if (manifest.event_types[index].event_type_id == event_type_id)
      return &manifest.event_types[index];
  }
  return nullptr;
}

[[nodiscard]] bool projection_accessible_cue(
    gameplay::climate::contract::AccessibilityCueKind kind) noexcept {
  using CueKind = gameplay::climate::contract::AccessibilityCueKind;
  return kind == CueKind::Pattern || kind == CueKind::Text ||
         kind == CueKind::Audio;
}

[[nodiscard]] bool export_projection_climate_event(
    const gameplay::climate::contract::ClimateManifest &manifest,
    const gameplay::climate::ClimateGameplayEvent &source,
    D4ProjectionClimateEventV1 &output) noexcept {
  const auto *type = projection_event_type(manifest, source.event.event_type_id);
  if (type == nullptr || source.event.effect_count > source.event.effects.size() ||
      type->effect_count > type->effects.size() ||
      type->cue_count > type->cues.size()) {
    return false;
  }
  D4ProjectionClimateEventV1 candidate{
      .event_id = source.event.event_id,
      .event_type_id = source.event.event_type_id,
      .zone_id = source.event.zone_id,
      .start_universe_tick = source.event.start_universe_tick,
      .end_universe_tick = source.event.end_universe_tick,
      .phase = static_cast<std::uint8_t>(source.phase),
      .severity = static_cast<std::uint8_t>(type->severity),
  };
  if (candidate.event_id == 0 || candidate.event_type_id == 0 ||
      candidate.zone_id == 0 || candidate.phase == 0 ||
      candidate.severity == 0) {
    return false;
  }
  for (std::size_t effect_index = 0; effect_index < source.event.effect_count;
       ++effect_index) {
    const auto &value = source.event.effects[effect_index];
    const auto definition = std::find_if(
        type->effects.begin(), type->effects.begin() + type->effect_count,
        [&value](const auto &entry) {
          return entry.kind == value.kind && entry.unit_id == value.unit_id;
        });
    if (definition == type->effects.begin() + type->effect_count) return false;
    if (!definition->disclosed_to_player) continue;
    if (candidate.mechanical_effect_count ==
        candidate.mechanical_effects.size()) {
      return false;
    }
    candidate.mechanical_effects[candidate.mechanical_effect_count++] = {
        .kind = static_cast<std::uint8_t>(value.kind),
        .target_scope = static_cast<std::uint8_t>(definition->target_scope),
        .unit_id = value.unit_id,
        .target_id = definition->target_id,
        .value = value.value,
    };
  }
  for (std::size_t cue_index = 0; cue_index < type->cue_count; ++cue_index) {
    const auto &cue = type->cues[cue_index];
    if (!projection_accessible_cue(cue.kind)) continue;
    if (cue.cue_id == 0 ||
        candidate.accessible_cue_count == candidate.accessible_cues.size()) {
      return false;
    }
    candidate.accessible_cues[candidate.accessible_cue_count++] = {
        .kind = static_cast<std::uint8_t>(cue.kind), .cue_id = cue.cue_id};
  }
  output = candidate;
  return true;
}

class StableIdentitySet final {
public:
  [[nodiscard]] bool insert(actors::StableActorIdentity identity) noexcept {
    std::size_t slot = hash(identity) % entries_.size();
    for (std::size_t probe = 0; probe < entries_.size(); ++probe) {
      if (!occupied_[slot]) {
        occupied_[slot] = true;
        entries_[slot] = identity;
        return true;
      }
      if (entries_[slot] == identity) return false;
      slot = (slot + 1U) % entries_.size();
    }
    return false;
  }

  [[nodiscard]] bool contains(
      actors::StableActorIdentity identity) const noexcept {
    std::size_t slot = hash(identity) % entries_.size();
    for (std::size_t probe = 0; probe < entries_.size(); ++probe) {
      if (!occupied_[slot]) return false;
      if (entries_[slot] == identity) return true;
      slot = (slot + 1U) % entries_.size();
    }
    return false;
  }

private:
  [[nodiscard]] static std::size_t hash(
      actors::StableActorIdentity identity) noexcept {
    std::uint64_t value = identity.universe_generation;
    value ^= identity.spawn_serial + UINT64_C(0x9e3779b97f4a7c15) +
             (value << 6U) + (value >> 2U);
    value ^= value >> 30U;
    return static_cast<std::size_t>(value);
  }

  std::array<actors::StableActorIdentity,
             2U * actors::kMaximumActorIdentityHistory> entries_{};
  std::array<bool, 2U * actors::kMaximumActorIdentityHistory> occupied_{};
};

[[nodiscard]] bool actor_in_roster(
    const checkpoint::ActorRosterImage &roster,
    actors::ActorId actor) noexcept {
  return actor.generation != 0 && actor.slot < roster.slots.size() &&
         roster.slots[actor.slot].occupied &&
         roster.slots[actor.slot].generation == actor.generation &&
         roster.slots[actor.slot].actor.id == actor;
}

[[nodiscard]] bool valid_roster_image(
    const checkpoint::D4StateImage &state,
    std::uint64_t content_generation,
    std::size_t expected_active_count) noexcept {
  const auto &roster = state.roster;
  if (content_generation == 0 || roster.content_generation != content_generation ||
      roster.active_count != expected_active_count ||
      roster.identity_history_count > roster.identity_history.size()) {
    return false;
  }
  StableIdentitySet history_set;
  for (std::size_t index = 0; index < roster.identity_history_count; ++index) {
    const auto identity = roster.identity_history[index];
    if (identity.universe_generation == 0 || identity.spawn_serial == 0) {
      return false;
    }
    if (!history_set.insert(identity)) return false;
  }
  for (std::size_t index = roster.identity_history_count;
       index < roster.identity_history.size(); ++index) {
    if (roster.identity_history[index] != actors::StableActorIdentity{}) {
      return false;
    }
  }

  std::size_t occupied = 0;
  StableIdentitySet live_set;
  for (std::size_t index = 0; index < roster.slots.size(); ++index) {
    const auto &slot = roster.slots[index];
    if (slot.generation == 0) return false;
    if (!slot.occupied) {
      if (slot.actor != actors::ActorView{}) return false;
      continue;
    }
    ++occupied;
    if (slot.actor.id.slot != index ||
        slot.actor.id.generation != slot.generation ||
        slot.actor.content_generation != content_generation) {
      return false;
    }
    actors::ActorCanonicalBytes encoded;
    if (!actors::try_encode_actor_view(slot.actor, encoded)) return false;
    if (!history_set.contains(slot.actor.identity) ||
        !live_set.insert(slot.actor.identity)) return false;
  }
  if (occupied != roster.active_count ||
      !actor_in_roster(roster, state.player) ||
      !actor_in_roster(roster, state.ghost) || state.player == state.ghost) {
    return false;
  }
  const auto &player = roster.slots[state.player.slot].actor;
  const auto &ghost = roster.slots[state.ghost.slot].actor;
  return player.team == actors::Team::Player &&
         player.archetype.classification == actors::ArchetypeClass::Player &&
         ghost.team == actors::Team::Hostile &&
         ghost.archetype.classification == actors::ArchetypeClass::Ghost;
}

[[nodiscard]] bool optional_coordinate_valid(
    const universe::AxisSchema &schema,
    const universe::Coordinate &coordinate) noexcept {
  return coordinate == universe::Coordinate{} ||
         universe::validate_coordinate(schema, coordinate) ==
             universe::CoordinateStatus::Valid;
}

[[nodiscard]] bool valid_return_vow_image(
    const checkpoint::D4ReturnVowImage &image,
    const integration::D4Environment &environment,
    std::uint64_t canonical_tick) noexcept {
  if (!image.forward_settled) {
    return !image.return_settled && image.forward_arrival_tick == 0U &&
           image.return_arrival_tick == 0U &&
           image.origin == universe::Coordinate{} &&
           image.folded_destination == universe::Coordinate{};
  }
  if (image.forward_arrival_tick == 0U ||
      image.forward_arrival_tick > canonical_tick ||
      image.origin != environment.seam.source_surface ||
      image.folded_destination != environment.return_vow.source_surface) {
    return false;
  }
  universe::Coordinate folded{};
  if (universe::apply_transform(environment.schema, environment.seam.transform,
                                image.origin, folded) !=
          universe::SeamStatus::Valid ||
      folded != image.folded_destination) {
    return false;
  }
  if (!image.return_settled) return image.return_arrival_tick == 0U;
  if (image.return_arrival_tick <= image.forward_arrival_tick ||
      image.return_arrival_tick > canonical_tick) {
    return false;
  }
  universe::Coordinate returned{};
  return universe::apply_transform(environment.schema,
                                   environment.return_vow.transform,
                                   image.folded_destination, returned) ==
             universe::SeamStatus::Valid &&
         returned == image.origin;
}

[[nodiscard]] bool valid_transit_image(
    const checkpoint::D4StateImage &state,
    const integration::D4Environment &environment,
    std::uint64_t tick, bool single_authority_v10) noexcept {
  const std::array selected = {state.player, state.ghost};
  const std::size_t transit_count = single_authority_v10
      ? integration::kD4ResidentTransitCapacityV10
      : integration::kD4ResidentActorCount;
  if (state.active_transit_count != transit_count) return false;
  for (std::size_t index = transit_count; index < state.transit.size(); ++index) {
    if (state.transit[index] != universe::ActorTransitState{}) return false;
  }
  for (std::size_t index = 0; index < transit_count; ++index) {
    const auto &transit = state.transit[index];
    const actors::ActorView *actor = nullptr;
    if (!single_authority_v10) {
      actor = &state.roster.slots[selected[index].slot].actor;
    } else {
      for (const auto &slot : state.roster.slots) {
        if (slot.occupied &&
            slot.actor.identity.spawn_serial == transit.actor_id) {
          actor = &slot.actor;
          break;
        }
      }
    }
    if (actor == nullptr || transit.actor_id != actor->identity.spawn_serial ||
        (!single_authority_v10 && transit.actor_class != index) ||
        transit.state_head == 0 ||
        transit.energy > 10 ||
        universe::validate_coordinate(environment.schema, transit.position) !=
            universe::CoordinateStatus::Valid ||
        !optional_coordinate_valid(environment.schema, transit.transit_origin) ||
        !optional_coordinate_valid(environment.schema,
                                   transit.pending_destination)) {
      return false;
    }
    if (transit.phase == universe::ActorTransitState::Phase::AtNode) {
      const auto *node = environment.topology.find_node(transit.node_id);
      if (node == nullptr || node->coordinate != transit.position ||
          transit.active_seam_id != 0 ||
          transit.pending_destination_node_id != 0) {
        return false;
      }
    } else if (transit.phase ==
               universe::ActorTransitState::Phase::InTransit) {
      const auto *active_seam = transit.active_seam_id == environment.seam.id
                                    ? &environment.seam
                                    : transit.active_seam_id ==
                                              environment.return_vow.id
                                          ? &environment.return_vow
                                          : nullptr;
      const auto *origin =
          environment.topology.find_node(transit.origin_node_id);
      const auto *destination = environment.topology.find_node(
          transit.pending_destination_node_id);
      if (index != 0 || transit.node_id != 0 ||
          active_seam == nullptr || origin == nullptr ||
          destination == nullptr || origin->coordinate != transit.transit_origin ||
          destination->coordinate != transit.pending_destination ||
          transit.position != transit.transit_origin ||
          transit.departure_tick > tick || transit.arrival_tick <= tick ||
          transit.arrival_tick - transit.departure_tick !=
              active_seam->transit_ticks ||
          transit.cooldown_until_tick < transit.arrival_tick ||
          transit.pending_occupancy_policy !=
              active_seam->occupancy_policy) {
        return false;
      }
    } else if (single_authority_v10 &&
               transit.phase ==
                   universe::ActorTransitState::Phase::Displaced) {
      if (transit.node_id != 0U || transit.active_seam_id != 0U ||
          transit.pending_destination_node_id != 0U ||
          transit.departure_tick != 0U || transit.arrival_tick != 0U) {
        return false;
      }
    } else {
      return false;
    }
  }
  return state.transit[0].actor_id != state.transit[1].actor_id;
}

[[nodiscard]] bool valid_combat_image(
    const checkpoint::D4StateImage &state) noexcept {
  const auto &ledger = state.combat;
  if (ledger.event_count > ledger.events.size() ||
      ledger.next_event_id != ledger.event_count + 1U) {
    return false;
  }
  std::array<std::array<std::uint32_t, 2>, actors::kMaximumActors>
      latest_remaining{};
  std::array<std::array<bool, 2>, actors::kMaximumActors> status_seen{};
  std::uint64_t expected_primary_causation = 1;
  for (std::size_t index = 0; index < ledger.event_count; ++index) {
    const auto &event = ledger.events[index];
    if (event.event_id != index + 1U || event.causation_id == 0 ||
        event.predecessor_event_id >= event.event_id ||
        (event.predecessor_event_id != 0 &&
         event.predecessor_event_id > index)) {
      return false;
    }
    const bool valid_basis =
        event.time_basis == combat::CombatTimeBasis::ProperTime ||
        event.time_basis == combat::CombatTimeBasis::UniverseTime;
    if (!valid_basis) return false;
    if (event.kind == combat::TrailEventKind::BleedingStarted) {
      if (index == 0 || event.predecessor_event_id != event.event_id - 1U ||
          ledger.events[index - 1U].kind != combat::TrailEventKind::Damage ||
          ledger.events[index - 1U].causation_id != event.causation_id ||
          event.bleeding_intensity.milli_units <= 0 ||
          event.remaining_ticks == 0 ||
          !actor_in_roster(state.roster, event.source) ||
          !actor_in_roster(state.roster, event.target)) {
        return false;
      }
    } else {
      if (event.causation_id != expected_primary_causation) return false;
      ++expected_primary_causation;
      if (event.kind == combat::TrailEventKind::Damage) {
        const bool valid_damage =
            event.damage_type == combat::DamageType::Contact ||
            event.damage_type == combat::DamageType::Spectral ||
            event.damage_type == combat::DamageType::SeamStress;
        if (!valid_damage || !actor_in_roster(state.roster, event.source) ||
            !actor_in_roster(state.roster, event.target) ||
            event.source == event.target ||
            event.vitality_effect.milli_units < 0 ||
            event.stability_effect.milli_units < 0) {
          return false;
        }
      } else if (event.kind == combat::TrailEventKind::Healing) {
        if (!actor_in_roster(state.roster, event.source) ||
            !actor_in_roster(state.roster, event.target) ||
            event.vitality_effect.milli_units <= 0) {
          return false;
        }
      } else if (event.kind == combat::TrailEventKind::BleedingAdvanced) {
        if (!actor_in_roster(state.roster, event.target) ||
            event.bleeding_intensity.milli_units <= 0) {
          return false;
        }
      } else {
        return false;
      }
    }
    if (event.kind == combat::TrailEventKind::BleedingStarted ||
        event.kind == combat::TrailEventKind::BleedingAdvanced) {
      const auto basis = static_cast<std::size_t>(event.time_basis) - 1U;
      status_seen[event.target.slot][basis] = true;
      latest_remaining[event.target.slot][basis] = event.remaining_ticks;
    }
  }
  for (std::size_t index = ledger.event_count; index < ledger.events.size(); ++index) {
    if (ledger.events[index] != combat::CombatTrailEvent{}) return false;
  }
  if (state.next_combat_causation_id != expected_primary_causation) {
    return false;
  }
  for (const auto &slot : state.roster.slots) {
    if (!slot.occupied) continue;
    std::array<bool, 2> active{};
    for (std::size_t index = 0; index < slot.actor.status_count; ++index) {
      const auto &status = slot.actor.statuses[index];
      const auto basis = static_cast<std::size_t>(status.time_basis) - 1U;
      active[basis] = true;
      if (!status_seen[slot.actor.id.slot][basis] ||
          latest_remaining[slot.actor.id.slot][basis] !=
              status.remaining_ticks) {
        return false;
      }
    }
    for (std::size_t basis = 0; basis < active.size(); ++basis) {
      if (!active[basis] && status_seen[slot.actor.id.slot][basis] &&
          latest_remaining[slot.actor.id.slot][basis] != 0) {
        return false;
      }
    }
  }
  return true;
}

[[nodiscard]] bool valid_time_and_causality(
    const checkpoint::D4StateImage &state,
    const integration::D4Environment &environment,
    std::uint64_t tick) noexcept {
  if (state.time.universe_ticks != tick ||
      tick > std::numeric_limits<std::uint64_t>::max() / 2U ||
      state.time.proper_subticks != tick * 2U ||
      state.causal.count == 0 ||
      state.causal.count > state.causal.events.size()) {
    return false;
  }
  for (std::size_t index = 0; index < state.causal.count; ++index) {
    const auto &event = state.causal.events[index];
    if (event.id != index + 1U || event.observation_tick > tick ||
        event.predecessor_id >= event.id) {
      return false;
    }
    bool known_node = false;
    for (const auto &node : environment.causal_nodes) {
      known_node = known_node || node.id == event.node_id;
    }
    if (!known_node) return false;
    if (index == 0) {
      if (event.predecessor_id != 0 ||
          event.node_id != integration::kD4PlayerNode ||
          event.observation_tick != 0) {
        return false;
      }
    } else if (event.predecessor_id == 0 ||
               event.predecessor_id > index) {
      return false;
    }
  }
  for (std::size_t index = state.causal.count;
       index < state.causal.events.size(); ++index) {
    if (state.causal.events[index] != physics::CausalEvent{}) return false;
  }
  return true;
}

[[nodiscard]] bool valid_encounter_image(
    const checkpoint::D4EncounterImage &encounter,
    const checkpoint::D4StateImage &state, std::uint64_t tick) noexcept {
  using integration::D4BossPhase;
  if (encounter.version != integration::kD4EncounterStateVersion ||
      encounter.encounter_id == 0 || encounter.content_head == 0 ||
      encounter.roster_head == 0 || encounter.player_champion_id == 0 ||
      encounter.ghost_id == 0 || encounter.enemy_champion_id == 0 ||
      encounter.boss_id == 0 || encounter.objective_id == 0 ||
      encounter.objective_head == 0 || encounter.fountain_id == 0 ||
      encounter.fountain_stock > integration::kD4FountainStockCapacity ||
      encounter.telegraph_tick > tick || encounter.guard_tick > tick)
    return false;
  const auto phase = static_cast<D4BossPhase>(encounter.boss_phase);
  if (phase != D4BossPhase::WeatherClaim && phase != D4BossPhase::TelegraphVisible &&
      phase != D4BossPhase::TelegraphGuarded && phase != D4BossPhase::StrikeResolved)
    return false;
  if ((phase == D4BossPhase::TelegraphVisible ||
       phase == D4BossPhase::TelegraphGuarded) && encounter.telegraph_tick == 0)
    return false;
  if (phase == D4BossPhase::TelegraphGuarded &&
      (encounter.guard_tick == 0 || encounter.guard_tick < encounter.telegraph_tick ||
       encounter.objective_guard_count == 0))
    return false;
  if (phase != D4BossPhase::TelegraphGuarded && encounter.guard_tick != 0)
    return false;
  // The conceptual boss role is bound to the sole hostile resident actor in
  // this thin slice; canonical combat never references a planner-only actor.
  return actor_in_roster(state.roster, state.player) &&
         actor_in_roster(state.roster, state.ghost);
}

} // namespace

Simulation::Simulation(SimulationConfig config) noexcept
    : config_(config), d4_environment_(config.ruleset_generation, config.climate_setup),
      d4_state_(config.content_compatibility_generation, d4_environment_),
      canonical_{.tick = 0,
                 .session_id = config.session_id,
                 .ruleset_generation = config.ruleset_generation,
                 .content_compatibility_generation =
                     config.content_compatibility_generation,
                 .tick_pipeline_version = config.tick_pipeline_version},
      random_(config.master_seed) {
  try {
    admitted_ticks_.reserve(kMaximumCheckpointTicks);
  } catch (const std::bad_alloc &) {
    // A live simulation may still run, but cannot claim it can create a
    // bounded resumable checkpoint once its fixed transcript budget is absent.
    checkpoint_history_ready_ = false;
  }
  const auto base_hash = bind_resident_profile_to_hash(
      bind_content_setup_to_hash(latticewake::sim::canonical_hash(canonical_, random_),
                                 config_.content_setup),
      config_.resident_profile);
  const auto d4_hash = integration::canonical_hash(
      base_hash, d4_environment_, d4_state_, d4_issuer_lanes(last_issuer_sequences_));
  canonical_hash_ = progression::bind_d4_completion_to_hash(
      d4_hash.value, d4_completion_);
  canonical_encoding_ready_ = d4_hash.encoded && canonical_hash_ != 0U &&
                              config_content_valid(config_);
  // MixedSeven remains fail-closed until its separately validated startup
  // image has been copied by import_mixed_seven_bootstrap.
  if (config_.resident_profile == D4ResidentProfile::MixedSeven)
    canonical_encoding_ready_ = false;
  if (!canonical_encoding_ready_) canonical_hash_ = 0U;
  // The setup input is copied into D4Environment/D4State above. Never retain
  // caller-owned pointers or spans after construction.
  config_.climate_setup = {};
}

CommandRejection
Simulation::validate_batch(std::span<const Command> commands) const noexcept {
  if (commands.size() > kMaximumCommandsPerTick)
    return CommandRejection::TooManyCommands;
  std::uint64_t next_tick = 0;
  if (!detail::try_next_tick(canonical_.tick, next_tick))
    return CommandRejection::TickOverflow;
  // No implementation for another phase order is present in this binary.
  // Rejecting it prevents accidental relabeling of the fixed pipeline.
  if (config_.tick_pipeline_version != kTickPipelineVersion ||
      !config_content_valid(config_) ||
      !valid_issuer_sequences_for_profile(config_.resident_profile,
          last_issuer_sequences_, mixed_resident_authority_ ==
                                      MixedResidentAuthority::SingleAuthorityV10,
          canonical_.tick)) {
    return CommandRejection::UnsupportedTickPipeline;
  }
  const std::uint64_t expected_tick = canonical_.tick + 1U;
  for (std::size_t command_index = 0; command_index < commands.size();
       ++command_index) {
    const Command &command = commands[command_index];
    if (command.envelope_version != kCommandEnvelopeVersion)
      return CommandRejection::UnsupportedEnvelopeVersion;
    if (command.session_id != config_.session_id)
      return CommandRejection::WrongSession;
    if (command.target_tick < expected_tick)
      return CommandRejection::StaleTick;
    if (command.target_tick > expected_tick)
      return CommandRejection::FutureTick;
    if (command.issuer_id >= kMaximumIssuers ||
        command.issuer_id != command.actor_id) {
      return CommandRejection::UnauthorizedIssuer;
    }
    if (command.issuer_sequence <= last_issuer_sequences_[command.issuer_id]) {
      return CommandRejection::DuplicateIssuerSequence;
    }
    for (std::size_t previous_index = 0; previous_index < command_index;
         ++previous_index) {
      const Command &previous = commands[previous_index];
      if (previous.issuer_id == command.issuer_id &&
          previous.issuer_sequence == command.issuer_sequence) {
        return CommandRejection::DuplicateIssuerSequence;
      }
    }
    if (command.ruleset_generation != config_.ruleset_generation)
      return CommandRejection::UnsupportedRuleset;
    if (command.content_compatibility_generation !=
        config_.content_compatibility_generation) {
      return CommandRejection::IncompatibleContent;
    }
    if (command.tick_pipeline_version != config_.tick_pipeline_version) {
      return CommandRejection::UnsupportedTickPipeline;
    }
    if (!known_action(command.kind))
      return CommandRejection::UnknownAction;
    switch (integration::admit_resident_command(
        d4_state_, command.issuer_id, command.actor_id, command.kind)) {
    case integration::D4ResidentCommandAdmission::Ready:
      break;
    case integration::D4ResidentCommandAdmission::UnauthorizedIssuer:
      return CommandRejection::UnauthorizedIssuer;
    case integration::D4ResidentCommandAdmission::UnknownOrInactiveActor:
      return CommandRejection::UnknownActor;
    case integration::D4ResidentCommandAdmission::IllegalAction:
      // CommandRejection is an append-only public vocabulary. A known action
      // outside this actor's immutable allowlist is intentionally presented
      // as unavailable rather than inventing a new envelope-level error.
      return CommandRejection::UnknownAction;
    }
    if (command.payload_size > command.payload.size() ||
        !integration::valid_command_payload(command)) {
      return CommandRejection::MalformedPayload;
    }
  }
  return CommandRejection::None;
}

TickReceipt Simulation::advance_one_tick(std::span<const Command> commands) {
  TickReceipt receipt;
  if (campaign_phase() != progression::CampaignPhase::D4) {
    // The D4 command envelope cannot mutate a completed predecessor after the
    // campaign authority has published D5.  Callers use submit_d5_intent on
    // the same Simulation handle instead.
    receipt.rejection = CommandRejection::UnknownAction;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash();
    return receipt;
  }
  const CommandRejection rejection = validate_batch(commands);
  if (rejection != CommandRejection::None) {
    receipt.rejection = rejection;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }
  if (!d4_environment_.ready || !d4_state_.ready ||
      !canonical_encoding_ready_ ||
      (config_.resident_profile == D4ResidentProfile::MixedSeven && !mixed_resident_admitted_) ||
      !valid_issuer_sequences_for_profile(config_.resident_profile,
          last_issuer_sequences_, mixed_resident_authority_ ==
                                      MixedResidentAuthority::SingleAuthorityV10,
          canonical_.tick)) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = integration::D4Rejection::SetupUnavailable;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }

  // Work on copies so all admission failures and any future pre-commit
  // cancellation path remain atomic with respect to canonical authority.
  CanonicalStateForHash next = canonical_;
  RandomStreams next_random = random_;
  auto next_sequences = last_issuer_sequences_;
  integration::D4State next_d4 = d4_state_;
  auto next_mixed_resident = mixed_resident_;
  auto next_mixed_receipt = mixed_resident_receipt_;
  auto next_binding_receipt = mixed_binding_receipt_;
  checkpoint::D4CompletionImage next_completion = d4_completion_;
  std::array<Command, kMaximumCommandsPerTick> ordered{};
  std::copy(commands.begin(), commands.end(), ordered.begin());
  // The explicit heapsort avoids implementation-specific insertion-sort
  // thresholds reading beyond this bounded array while preserving the
  // deterministic O(C log C), no-allocation ordering contract.
  sort_commands(std::span(ordered).first(commands.size()));
  std::size_t transition_count = 0;
  std::size_t combat_count = 0;
  std::size_t route_pulse_count = 0;
  std::size_t bandage_count = 0;
  std::size_t telegraph_count = 0;
  std::size_t commit_count = 0;
  std::size_t guard_count = 0;
  bool guarded_boss_strike_committed = false;
  integration::D4TransitionPreview transition_preview{};
  std::array<bool, kMaximumIssuers> externally_advanced{};

  const auto phase = [&receipt](TickPhase value) {
    receipt.phases[receipt.phase_count++] = value;
  };

  phase(TickPhase::CommandAdmission);
  for (std::size_t index = 0; index < commands.size(); ++index) {
    const Command &command = ordered[index];
    next_sequences[command.issuer_id] = command.issuer_sequence;
    externally_advanced[command.issuer_id] = true;
    ++next.accepted_command_count;
    if ((command.kind == ActionKind::MovePositiveAxis0 &&
         command.payload_size != 0) ||
        command.kind == ActionKind::TransitionObservedSeam) {
      ++transition_count;
    }
    if (command.kind == ActionKind::CombatProbe ||
        command.kind == ActionKind::TargetedQStrike)
      ++combat_count;
    if (command.kind == ActionKind::RoutePulse) ++route_pulse_count;
    if (command.kind == ActionKind::CausalBandage) ++bandage_count;
    if (command.kind == ActionKind::TelegraphBossStrike) ++telegraph_count;
    if (command.kind == ActionKind::CommitBossStrike) ++commit_count;
    if (command.kind == ActionKind::GuardObjective) ++guard_count;
  }

  phase(TickPhase::DimensionalTransitionEligibility);
  if (transition_count > 1) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = integration::D4Rejection::DuplicateTransition;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }
  if (transition_count == 1) {
    transition_preview = integration::preview_transition(
        d4_environment_, next_d4, canonical_.tick + 1U);
    for (std::size_t index = 0; index < commands.size(); ++index) {
      const Command &command = ordered[index];
      const bool legacy_transition =
          command.kind == ActionKind::MovePositiveAxis0 &&
          command.payload_size != 0;
      const bool semantic_transition =
          command.kind == ActionKind::TransitionObservedSeam;
      if (!legacy_transition && !semantic_transition)
        continue;
      std::uint64_t seam_id = 0;
      std::uint64_t actor_state_head = 0;
      if (legacy_transition &&
          (!integration::read_transition_payload(command, seam_id,
                                                  actor_state_head) ||
           (seam_id != d4_environment_.seam.id &&
            seam_id != d4_environment_.return_vow.id))) {
        receipt.rejection = CommandRejection::MalformedPayload;
        receipt.d4_rejection = integration::D4Rejection::WrongSeamPreview;
        receipt.committed_tick = canonical_.tick;
        receipt.canonical_hash = canonical_hash_;
        return receipt;
      }
      if (legacy_transition && actor_state_head != next_d4.transit[0].state_head) {
        receipt.rejection = CommandRejection::MalformedPayload;
        receipt.d4_rejection = integration::D4Rejection::StaleActorPreview;
        receipt.committed_tick = canonical_.tick;
        receipt.canonical_hash = canonical_hash_;
        return receipt;
      }
      if (legacy_transition && transition_preview.ready &&
          seam_id != transition_preview.seam_id) {
        receipt.rejection = CommandRejection::MalformedPayload;
        receipt.d4_rejection = integration::D4Rejection::WrongSeamPreview;
        receipt.committed_tick = canonical_.tick;
        receipt.canonical_hash = canonical_hash_;
        return receipt;
      }
      if (semantic_transition) {
        const auto receipt_id = detail::read_u64_le(command.payload, 0);
        const auto topology_head = detail::read_u64_le(command.payload, 8);
        // This receipt is issued by the canonical pure preview operation from
        // the exact target tick, topology head, and actor state head. It is
        // not a seam id or a presentation-owned opaque token.
        if (receipt_id != transition_preview.receipt_id) {
          receipt.rejection = CommandRejection::MalformedPayload;
          receipt.d4_rejection = integration::D4Rejection::WrongSeamPreview;
          receipt.committed_tick = canonical_.tick;
          receipt.canonical_hash = canonical_hash_;
          return receipt;
        }
        if (topology_head != d4_environment_.seam.topology_head) {
          receipt.rejection = CommandRejection::MalformedPayload;
          receipt.d4_rejection = integration::D4Rejection::StaleTopology;
          receipt.committed_tick = canonical_.tick;
          receipt.canonical_hash = canonical_hash_;
          return receipt;
        }
      }
      if (!transition_preview.ready) {
        receipt.rejection = CommandRejection::MalformedPayload;
        receipt.d4_rejection = integration::D4Rejection::TransitionRejected;
        receipt.committed_tick = canonical_.tick;
        receipt.canonical_hash = canonical_hash_;
        return receipt;
      }
    }
  }
  phase(TickPhase::IntentValidation);
  if (combat_count > 1 || route_pulse_count > 1 || bandage_count > 1 ||
      telegraph_count > 1 || commit_count > 1 || guard_count > 1) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = integration::D4Rejection::IllegalCombat;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }
  for (std::size_t index = 0; index < commands.size(); ++index) {
    switch (ordered[index].kind) {
    case ActionKind::TrackTrail:
    case ActionKind::DenySeam:
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.d4_rejection = integration::D4Rejection::UnsupportedAction;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    default:
      break;
    }
  }
  phase(TickPhase::MovementIntegration);
  for (std::size_t index = 0; index < commands.size(); ++index) {
    const Command &command = ordered[index];
    integration::D4Rejection d4_rejection = integration::D4Rejection::None;
    if (command.kind == ActionKind::MovePositiveAxis0 &&
        command.payload_size == 0) {
      d4_rejection =
          integration::apply_ordinary_move(d4_environment_, next_d4, 1);
    } else if (command.kind == ActionKind::MoveNegativeAxis0) {
      d4_rejection =
          integration::apply_ordinary_move(d4_environment_, next_d4, -1);
    } else if (command.kind == ActionKind::TraverseObservedEdge) {
      d4_rejection = integration::apply_observed_edge_move(
          d4_environment_, next_d4,
          detail::read_u64_le(command.payload, 0),
          detail::read_u64_le(command.payload, 8));
    }
    if (d4_rejection != integration::D4Rejection::None) {
      receipt.rejection = CommandRejection::MovementOverflow;
      receipt.d4_rejection = d4_rejection;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
  }
  if (transition_count == 1) {
    const auto d4_rejection = integration::commit_transition(
        d4_environment_, next_d4, transition_preview, canonical_.tick + 1U);
    if (d4_rejection != integration::D4Rejection::None) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.d4_rejection = d4_rejection;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
  }
  phase(TickPhase::CollisionAndContact);
  const auto settlement = integration::settle_transitions(
      d4_environment_, next_d4, canonical_.tick + 1U);
  if (settlement != integration::D4Rejection::None) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = settlement;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }
  phase(TickPhase::CombatAndStatus);
  if (telegraph_count == 1 || commit_count == 1) {
    for (std::size_t index = 0; index < commands.size(); ++index) {
      const Command &command = ordered[index];
      integration::D4Rejection d4_rejection = integration::D4Rejection::None;
      const ObjectivePayload target{
          .objective_id = detail::read_u64_le(command.payload, 0),
          .objective_head = detail::read_u64_le(command.payload, 8)};
      if (command.kind == ActionKind::TelegraphBossStrike)
        d4_rejection = integration::apply_telegraph_boss_strike(
            next_d4, canonical_.tick + 1U, target);
      else if (command.kind == ActionKind::CommitBossStrike) {
        const bool guarded = next_d4.encounter.boss_phase ==
                             integration::D4BossPhase::TelegraphGuarded;
        d4_rejection = integration::apply_commit_boss_strike(
            next_d4, canonical_.tick + 1U, target);
        guarded_boss_strike_committed =
            d4_rejection == integration::D4Rejection::None && guarded;
      } else
        continue;
      if (d4_rejection != integration::D4Rejection::None) {
        receipt.rejection = CommandRejection::MalformedPayload;
        receipt.d4_rejection = d4_rejection;
        receipt.committed_tick = canonical_.tick;
        receipt.canonical_hash = canonical_hash_;
        return receipt;
      }
    }
  }
  if (combat_count == 1) {
    next.combat_entropy = next_random.next(RandomDomain::Combat);
    integration::D4Rejection d4_rejection = integration::D4Rejection::None;
    for (std::size_t index = 0; index < commands.size(); ++index) {
      const Command &command = ordered[index];
      if (command.kind == ActionKind::CombatProbe) {
        d4_rejection = integration::apply_q(
            d4_environment_, next_d4, canonical_.tick + 1U,
            next.combat_entropy);
      } else if (command.kind == ActionKind::TargetedQStrike) {
        d4_rejection = integration::apply_targeted_q(
            d4_environment_, next_d4, canonical_.tick + 1U,
            next.combat_entropy,
            {.universe_generation = detail::read_u64_le(command.payload, 0),
             .spawn_serial = detail::read_u64_le(command.payload, 8)});
      }
    }
    if (d4_rejection != integration::D4Rejection::None) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.d4_rejection = d4_rejection;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
  }
  phase(TickPhase::AbilitiesAndConsumables);
  if (bandage_count == 1) {
    for (std::size_t index = 0; index < commands.size(); ++index) {
      const Command &command = ordered[index];
      if (command.kind != ActionKind::CausalBandage) continue;
      const auto d4_rejection = integration::apply_causal_bandage(
          next_d4,
          {.universe_generation = detail::read_u64_le(command.payload, 0),
           .spawn_serial = detail::read_u64_le(command.payload, 8)});
      if (d4_rejection != integration::D4Rejection::None) {
        receipt.rejection = CommandRejection::MalformedPayload;
        receipt.d4_rejection = d4_rejection;
        receipt.committed_tick = canonical_.tick;
        receipt.canonical_hash = canonical_hash_;
        return receipt;
      }
    }
  }
  phase(TickPhase::PickupsEconomyAndFountains);
  phase(TickPhase::ObjectivesAndProgression);
  if (guard_count == 1) {
    for (std::size_t index = 0; index < commands.size(); ++index) {
      const Command &command = ordered[index];
      if (command.kind != ActionKind::GuardObjective) continue;
      const auto d4_rejection = integration::apply_guard_objective(
          next_d4, canonical_.tick + 1U,
          {.objective_id = detail::read_u64_le(command.payload, 0),
           .objective_head = detail::read_u64_le(command.payload, 8)});
      if (d4_rejection != integration::D4Rejection::None) {
        receipt.rejection = CommandRejection::MalformedPayload;
        receipt.d4_rejection = d4_rejection;
        receipt.committed_tick = canonical_.tick;
        receipt.canonical_hash = canonical_hash_;
        return receipt;
      }
    }
  }
  if (route_pulse_count == 1) {
    const auto d4_rejection = integration::apply_route_pulse(
        d4_environment_, next_d4, canonical_.tick + 1U);
    if (d4_rejection != integration::D4Rejection::None) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.d4_rejection = d4_rejection;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
  }
  phase(TickPhase::SpawnAndDespawn);
  phase(TickPhase::ProperTimeAndDelayedEvents);
  const auto time_rejection =
      integration::advance_time_and_status(d4_environment_, next_d4);
  if (time_rejection != integration::D4Rejection::None) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = time_rejection;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }
  const auto climate_rejection = integration::advance_climate(
      d4_environment_, next_d4, canonical_.tick + 1U);
  if (climate_rejection != integration::D4Rejection::None) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = climate_rejection;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }
  // validate_batch already proved this increment cannot wrap.
  ++next.tick;
  next.actor0_axis0 = next_d4.transit[0].position.axes[0];
  next.last_issuer_sequence = next_sequences[0];

  actors::ActorView player{};
  const bool player_active =
      next_d4.roster.try_view(next_d4.player, player) && !player.defeated;
  const auto completion_status = progression::derive_d4_completion_event(
      next_completion,
      {.committed_tick = next.tick,
       .objective_id = next_d4.encounter.objective_id,
       .objective_head = next_d4.encounter.objective_head,
       .objective_guard_count = next_d4.encounter.objective_guard_count,
       .boss_strike_count = next_d4.encounter.boss_strike_count,
       .combat_event_count = next_d4.combat_ledger.event_count(),
       // A guarded boss strike is necessary but no longer sufficient: the
       // one-shot completion event names a material, settled x1-x4 traversal
       // and exact Return Vow settlement owned by the canonical D4 state.
       .guarded_strike_resolved =
           guarded_boss_strike_committed &&
           integration::has_completed_return_vow(d4_environment_, next_d4),
       .player_active = player_active},
      next_completion);
  if (completion_status ==
      progression::D4CompletionEventStatus::InvalidExistingEvent) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = integration::D4Rejection::CanonicalEncodingRejected;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }

  if (mixed_resident_authority_ == MixedResidentAuthority::ImportedV9) {
    tick::mixed_resident::MixedResidentTickProposalV1 proposal{};
    const auto mixed_request = make_mixed_tick_request(
        mixed_resident_, mixed_resident_receipt_, d4_environment_,
        std::span(ordered).first(commands.size()), canonical_.tick + 1U);
    if (tick::mixed_resident::propose_mixed_resident_tick_v1(mixed_request, proposal) !=
        tick::mixed_resident::MixedResidentTickStatusV1::Ready) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
    next_mixed_resident = proposal.next_state;
    next_mixed_receipt = state::mixed_resident::validate_mixed_resident_state_v1(
        next_mixed_resident, mixed_context(next_mixed_resident),
        state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
    if (next_mixed_receipt.status != state::mixed_resident::MixedResidentStateStatusV1::Ready) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
  } else if (mixed_resident_authority_ ==
             MixedResidentAuthority::SingleAuthorityV10) {
    next_binding_receipt =
        state::mixed_resident::validate_d4_resident_binding_against_roster_v2(
            mixed_binding_, next_d4.roster);
    if (next_binding_receipt.status !=
        state::mixed_resident::D4ResidentBindingStatusV2::Ready) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
    for (std::size_t lane = 1U;
         lane < integration::kD4ResidentTransitCapacityV10; ++lane) {
      // Role lane 2 is the existing ordinary-hostile command authority in
      // issuer slot 1. Its head advances only when that legal command commits.
      if (lane == 2U) continue;
      const auto issuer = integration::kD4ResidentTransitSlotByLaneV10[lane];
      if (!externally_advanced[issuer]) {
        if (next_sequences[issuer] ==
            std::numeric_limits<std::uint64_t>::max()) {
          receipt.rejection = CommandRejection::MalformedPayload;
          receipt.committed_tick = canonical_.tick;
          receipt.canonical_hash = canonical_hash_;
          return receipt;
        }
        ++next_sequences[issuer];
      }
    }
    if (integration::advance_mixed_resident_core_v10(
            d4_environment_, next_d4, mixed_binding_) !=
            integration::D4ResidentCoreStatusV10::Ready ||
        !integration::derive_mixed_resident_semantic_v10(
            d4_environment_, next_d4, mixed_binding_, next_sequences,
            next_mixed_resident)) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.d4_rejection = integration::D4Rejection::CanonicalEncodingRejected;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
    next_mixed_receipt = state::mixed_resident::validate_mixed_resident_state_v1(
        next_mixed_resident, mixed_context(next_mixed_resident),
        state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
    if (next_mixed_receipt.status !=
        state::mixed_resident::MixedResidentStateStatusV1::Ready) {
      receipt.rejection = CommandRejection::MalformedPayload;
      receipt.committed_tick = canonical_.tick;
      receipt.canonical_hash = canonical_hash_;
      return receipt;
    }
  }

  phase(TickPhase::CanonicalHashAndCheckpoint);
  const std::uint64_t base_hash = bind_resident_profile_to_hash(
      bind_content_setup_to_hash(latticewake::sim::canonical_hash(next, next_random),
                                 config_.content_setup),
      config_.resident_profile);
  const auto next_hash = mixed_resident_authority_ ==
                                 MixedResidentAuthority::SingleAuthorityV10
      ? integration::canonical_hash_mixed_v10(
            base_hash, d4_environment_, next_d4, next_sequences,
            mixed_binding_, next_binding_receipt)
      : integration::canonical_hash(base_hash, d4_environment_, next_d4,
                                    d4_issuer_lanes(next_sequences));
  auto completion_hash = progression::bind_d4_completion_to_hash(
      next_hash.value, next_completion);
  if (mixed_resident_authority_ == MixedResidentAuthority::ImportedV9)
    completion_hash = bind_mixed_resident_to_hash(completion_hash, next_mixed_resident,
        next_mixed_receipt, mixed_bootstrap_identity_, mixed_bootstrap_receipt_digest_, mixed_law_identity_);
  if (!next_hash.encoded || completion_hash == 0U) {
    receipt.rejection = CommandRejection::MalformedPayload;
    receipt.d4_rejection = integration::D4Rejection::CanonicalEncodingRejected;
    receipt.committed_tick = canonical_.tick;
    receipt.canonical_hash = canonical_hash_;
    return receipt;
  }
  phase(TickPhase::ImmutableSnapshotPublication);

  canonical_ = next;
  random_ = next_random;
  d4_state_ = next_d4;
  d4_completion_ = next_completion;
  mixed_resident_ = next_mixed_resident;
  mixed_resident_receipt_ = next_mixed_receipt;
  mixed_binding_receipt_ = next_binding_receipt;
  last_issuer_sequences_ = next_sequences;
  canonical_hash_ = completion_hash;
  if (!checkpoint_history_ready_ ||
      admitted_ticks_.size() == kMaximumCheckpointTicks) {
    // The authoritative tick remains valid even when this optional, bounded
    // persistence witness is exhausted. Export then fails closed.
    checkpoint_history_ready_ = false;
  } else {
    CheckpointTick transcript_tick;
    transcript_tick.tick = canonical_.tick;
    transcript_tick.command_count = commands.size();
    std::copy(commands.begin(), commands.end(), transcript_tick.commands.begin());
    admitted_ticks_.push_back(transcript_tick);
  }
  receipt.committed = true;
  receipt.committed_tick = canonical_.tick;
  receipt.canonical_hash = canonical_hash_;
  return receipt;
}

ImmutableSnapshot Simulation::snapshot() const noexcept {
  if (d6_campaign_.active()) {
    const auto d6 = d6_campaign_.snapshot();
    ImmutableSnapshot result{
        .tick = d6.topology.tick,
        .actor0_axis0 = d6.topology.axes[0],
        .canonical_hash = d6.canonical_hash,
        .dimension = 6U,
    };
    for (std::size_t axis = 0; axis < result.player_axes.size(); ++axis)
      result.player_axes[axis] = d6.topology.axes[axis];
    return result;
  }
  if (campaign_.phase() == progression::CampaignPhase::D5) {
    const auto campaign = campaign_.snapshot();
    ImmutableSnapshot result{
        .tick = campaign.d5.tick,
        .actor0_axis0 = campaign.d5.axes[0],
        .canonical_hash = campaign.campaign_hash,
        .dimension = 5U,
        .player_phase = campaign.d5.transit_phase,
    };
    for (std::size_t axis = 0; axis < result.player_axes.size(); ++axis)
      result.player_axes[axis] = campaign.d5.axes[axis];
    // The legacy snapshot has no fifth coordinate slot. D5 consumers must
    // use campaign_snapshot for x5 and route disclosure; this compatibility
    // view still advertises the active dimension and campaign hash rather
    // than presenting stale D4 values as current authority.
    return result;
  }
  ImmutableSnapshot result{
      .tick = canonical_.tick,
      .actor0_axis0 = d4_state_.transit[0].position.axes[0],
      .canonical_hash = canonical_hash_,
      .player_phase = d4_state_.transit[0].phase,
      .combat_event_count = d4_state_.combat_ledger.event_count(),
      .universe_ticks = d4_state_.time.universe_ticks,
      .proper_subticks = d4_state_.time.proper_subticks,
      .causal_event_count = d4_state_.causal_ledger.count};
  for (std::size_t axis = 0; axis < result.player_axes.size(); ++axis) {
    result.player_axes[axis] = d4_state_.transit[0].position.axes[axis];
    result.ghost_axes[axis] = d4_state_.transit[1].position.axes[axis];
  }
  actors::ActorView ghost;
  if (d4_state_.roster.try_view(d4_state_.ghost, ghost)) {
    result.ghost_vitality_milliunits =
        ghost.resources.vitality.current.milli_units;
    result.ghost_status_count = ghost.status_count;
  }
  if (d4_state_.causal_ledger.count != 0) {
    result.last_causal_observation_tick =
        d4_state_.causal_ledger.events[d4_state_.causal_ledger.count - 1U]
            .observation_tick;
  }
  return result;
}

bool Simulation::export_mixed_resident_semantic_v1(
    tick::mixed_resident::MixedResidentSemanticSourceV1& output) const noexcept {
  auto semantic = mixed_resident_;
  if (mixed_resident_authority_ ==
          MixedResidentAuthority::SingleAuthorityV10 &&
      !integration::derive_mixed_resident_semantic_v10(
          d4_environment_, d4_state_, mixed_binding_, last_issuer_sequences_,
          semantic)) {
    return false;
  }
  const auto semantic_receipt =
      state::mixed_resident::validate_mixed_resident_state_v1(
          semantic, mixed_context(semantic),
          state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
  if (campaign_.phase() != progression::CampaignPhase::D4 ||
      config_.resident_profile != D4ResidentProfile::MixedSeven ||
      !mixed_resident_admitted_ || !canonical_encoding_ready_ ||
      canonical_hash_ == 0U || mixed_bootstrap_identity_ == 0U ||
      mixed_bootstrap_receipt_digest_ == 0U || mixed_law_identity_ == 0U ||
      semantic.state_tick != canonical_.tick ||
      semantic.canonical_digest != semantic_receipt.state_digest ||
      semantic_receipt.status !=
          state::mixed_resident::MixedResidentStateStatusV1::Ready) {
    return false;
  }
  tick::mixed_resident::MixedResidentSemanticSourceV1 candidate{};
  candidate.canonical_hash = canonical_hash_;
  candidate.bootstrap_proposal_digest = mixed_bootstrap_identity_;
  candidate.bootstrap_receipt_digest = mixed_bootstrap_receipt_digest_;
  candidate.law_identity = mixed_law_identity_;
  candidate.state = semantic;
  output = candidate;
  return true;
}

bool Simulation::export_d4_projection_snapshot_v1(
    D4ProjectionSnapshotV1 &snapshot) const noexcept {
  if (campaign_.phase() != progression::CampaignPhase::D4 ||
      !d4_environment_.ready || !d4_state_.ready ||
      !canonical_encoding_ready_ ||
      canonical_.tick == std::numeric_limits<std::uint64_t>::max()) {
    return false;
  }
  const auto schema_status = universe::validate_axis_schema(d4_environment_.schema);
  if (schema_status != universe::SchemaStatus::Valid) return false;
  const auto axis_mask = disclosed_axis_mask(d4_environment_.schema);
  if (axis_mask == 0) return false;

  D4ProjectionSnapshotV1 candidate{};
  candidate.version = kD4ProjectionSnapshotVersionV1;
  candidate.structure_size =
      static_cast<std::uint32_t>(sizeof(D4ProjectionSnapshotV1));
  candidate.source_generation = canonical_.tick + 1U;
  candidate.tick = canonical_.tick;
  candidate.canonical_hash = canonical_hash_;
  candidate.topology_head = d4_environment_.seam.topology_head;
  candidate.law_head = d4_environment_.seam.law_head;
  candidate.schema = d4_environment_.schema;

  universe::Coordinate seam_destination{};
  if (d4_environment_.seam.id == 0 || candidate.topology_head == 0 ||
      candidate.law_head == 0 ||
      universe::validate_seam(candidate.schema, d4_environment_.seam) !=
          universe::SeamStatus::Valid ||
      universe::apply_transform(candidate.schema, d4_environment_.seam.transform,
                                d4_environment_.seam.source_surface,
                                seam_destination) !=
          universe::SeamStatus::Valid) {
    return false;
  }
  candidate.seam = {
      .seam_id = d4_environment_.seam.id,
      .source_node_id = d4_environment_.seam.source_node_id,
      .destination_node_id = d4_environment_.seam.destination_node_id,
      .topology_head = d4_environment_.seam.topology_head,
      .destination_head = d4_environment_.seam.destination_head,
      .law_head = d4_environment_.seam.law_head,
      .preview_lifetime_ticks = d4_environment_.seam.preview_lifetime_ticks,
      .risk_basis_points = d4_environment_.seam.risk_basis_points,
      .source = d4_environment_.seam.source_surface,
      .destination = seam_destination,
  };
  if (candidate.seam.source_node_id == 0 ||
      candidate.seam.destination_node_id == 0 ||
      candidate.seam.destination_head == 0) {
    return false;
  }

  constexpr std::array<std::array<std::uint64_t, 3>,
                       kMaximumD4ProjectionTopologyEdgesV1>
      kProjectionEdges{{{10, integration::kD4PlayerNode,
                          integration::kD4SeamSourceNode},
                         {11, integration::kD4PlayerNode,
                          integration::kD4NegativeAxis0Node}}};
  for (std::size_t index = 0; index < kProjectionEdges.size(); ++index) {
    if (!export_projection_edge(d4_environment_, kProjectionEdges[index][0],
                                kProjectionEdges[index][1],
                                kProjectionEdges[index][2],
                                candidate.topology_edges[index])) {
      return false;
    }
  }
  candidate.topology_edge_count = kProjectionEdges.size();

  const std::array actor_ids{d4_state_.player, d4_state_.ghost};
  for (std::size_t index = 0; index < actor_ids.size(); ++index) {
    actors::ActorView actor{};
    const auto &transit = d4_state_.transit[index];
    if (!d4_state_.roster.try_view(actor_ids[index], actor) ||
        actor.identity.spawn_serial == 0 || actor.archetype.stable_id == 0 ||
        transit.actor_id != actor.identity.spawn_serial ||
        universe::validate_coordinate(candidate.schema, transit.position) !=
            universe::CoordinateStatus::Valid) {
      return false;
    }
    candidate.actors[index] = {.actor_id = actor.identity.spawn_serial,
                               .actor_type_id = actor.archetype.stable_id,
                               .known_axis_mask = axis_mask,
                               .position = transit.position};
  }
  candidate.actor_count = actor_ids.size();
  candidate.transition_preview = integration::preview_transition(
      d4_environment_, d4_state_, candidate.source_generation);

  if (d4_state_.climate.enabled) {
    const auto &runtime = d4_state_.climate;
    if (d4_environment_.climate_manifest == nullptr || runtime.storage == nullptr ||
        runtime.storage->proposal_pending ||
        runtime.storage->state.event_count > candidate.climate_events.size()) {
      return false;
    }
    const auto &state = runtime.storage->state;
    if (state.contract_version != gameplay::climate::kClimateGameplayContractVersion ||
        state.head.state_id == 0 || state.head.generation == 0 ||
        state.head.manifest_digest !=
            d4_environment_.climate_manifest->canonical_digest) {
      return false;
    }
    for (std::size_t index = 0; index < state.event_count; ++index) {
      if (!export_projection_climate_event(*d4_environment_.climate_manifest,
                                           state.events[index],
                                           candidate.climate_events[index])) {
        return false;
      }
    }
    candidate.climate_event_count = state.event_count;
  }

  // No mutation occurs before this final copy.  The caller owns `snapshot`
  // and the simulation never retains its address or any subobject pointer.
  snapshot = candidate;
  return true;
}

integration::D4TransitionPreview
Simulation::preview_d4_transition() const noexcept {
  if (campaign_phase() != progression::CampaignPhase::D4) return {};
  std::uint64_t next_tick = 0;
  if (!detail::try_next_tick(canonical_.tick, next_tick))
    return {};
  return integration::preview_transition(d4_environment_, d4_state_, next_tick);
}

bool Simulation::cancel_d4_transition(
    const integration::D4TransitionPreview &preview) const noexcept {
  if (campaign_phase() != progression::CampaignPhase::D4) return false;
  return integration::cancel_transition(d4_environment_, d4_state_, preview);
}

bool Simulation::export_checkpoint(SimulationCheckpoint &checkpoint) const {
  // A live D5 replay still serializes its immutable D4 predecessor prefix.
  // D6 has no admitted persistence/replay schema, so close only that phase.
  if (d6_campaign_.active() ||
      mixed_resident_authority_ == MixedResidentAuthority::SingleAuthorityV10 ||
      d4_state_.climate.enabled || !canonical_encoding_ready_ ||
      !config_content_valid(config_) ||
      !valid_issuer_sequences_for_profile(config_.resident_profile,
                                          last_issuer_sequences_) ||
      !checkpoint_history_ready_ || admitted_ticks_.size() != canonical_.tick ||
      admitted_ticks_.size() > kMaximumCheckpointTicks) {
    return false;
  }
  try {
    SimulationCheckpoint candidate;
    candidate.version = kSimulationCheckpointVersion;
    candidate.configuration = config_;
    candidate.canonical = canonical_;
    for (std::size_t index = 0; index < candidate.random_domain_states.size();
         ++index) {
      candidate.random_domain_states[index] =
          random_.state(static_cast<RandomDomain>(index));
    }
    candidate.issuer_sequences = last_issuer_sequences_;
    candidate.d4_completion = d4_completion_;
    candidate.canonical_hash = canonical_hash_;
    candidate.admitted_ticks = admitted_ticks_;
    checkpoint = std::move(candidate);
    return true;
  } catch (const std::bad_alloc &) {
    return false;
  }
}

CheckpointImportStatus
Simulation::import_checkpoint(const SimulationCheckpoint &checkpoint) {
  if (campaign_phase() != progression::CampaignPhase::D4)
    return CheckpointImportStatus::StateMismatch;
  if (checkpoint.version != kSimulationCheckpointVersion)
    return CheckpointImportStatus::UnsupportedVersion;
  // Checkpoint V1 has no authority-version discriminator and cannot carry the
  // seven canonical transit owners or their roster binding. A live v10 core
  // therefore rejects it instead of reconstructing a second actor authority.
  if (mixed_resident_authority_ == MixedResidentAuthority::SingleAuthorityV10)
    return CheckpointImportStatus::UnsupportedVersion;
  if (!canonical_encoding_ready_ || !config_content_valid(config_) ||
      !config_content_valid(checkpoint.configuration) ||
      !valid_issuer_sequences_for_profile(
          checkpoint.configuration.resident_profile,
          checkpoint.issuer_sequences) ||
      !same_config(checkpoint.configuration, config_))
    return CheckpointImportStatus::IncompatibleConfiguration;
  if (checkpoint.admitted_ticks.size() > kMaximumCheckpointTicks ||
      checkpoint.admitted_ticks.size() != checkpoint.canonical.tick)
    return CheckpointImportStatus::LimitExceeded;

  try {
    Simulation candidate(checkpoint.configuration);
    if (!candidate.checkpoint_history_ready_)
      return CheckpointImportStatus::AllocationFailure;
    for (std::size_t index = 0; index < checkpoint.admitted_ticks.size(); ++index) {
      const CheckpointTick &transcript_tick = checkpoint.admitted_ticks[index];
      if (transcript_tick.tick != index + 1U ||
          transcript_tick.command_count > transcript_tick.commands.size()) {
        return CheckpointImportStatus::InvalidTranscript;
      }
      const TickReceipt receipt = candidate.advance_one_tick(
          std::span(transcript_tick.commands).first(transcript_tick.command_count));
      if (!receipt.committed)
        return CheckpointImportStatus::InvalidTranscript;
    }
    std::array<std::uint64_t, kRandomDomainCount> random_states{};
    for (std::size_t index = 0; index < random_states.size(); ++index) {
      random_states[index] = candidate.random_.state(static_cast<RandomDomain>(index));
    }
    if (!same_canonical(candidate.canonical_, checkpoint.canonical) ||
        random_states != checkpoint.random_domain_states ||
        candidate.last_issuer_sequences_ != checkpoint.issuer_sequences ||
        candidate.d4_completion_ != checkpoint.d4_completion ||
        candidate.canonical_hash_ != checkpoint.canonical_hash) {
      return CheckpointImportStatus::StateMismatch;
    }
    *this = std::move(candidate);
    return CheckpointImportStatus::Imported;
  } catch (const std::bad_alloc &) {
    return CheckpointImportStatus::AllocationFailure;
  }
}

bool Simulation::export_base_state(
    checkpoint::CanonicalBaseState &state) const noexcept {
  // D5 save/replay envelopes embed this frozen D4 anchor. D6 must not export
  // through the older schema until its own successor format is admitted.
  if (d6_campaign_.active() ||
      !d4_environment_.ready || !d4_state_.ready ||
      !canonical_encoding_ready_) {
    return false;
  }
  const auto digest = integration::environment_digest(d4_environment_);
  if (!digest.encoded) return false;

  checkpoint::CanonicalBaseState candidate;
  candidate.version = config_.resident_profile == D4ResidentProfile::LegacyPair
      ? checkpoint::kCanonicalBaseStateLegacyPairVersion
      : mixed_resident_authority_ == MixedResidentAuthority::ImportedV9
            ? checkpoint::kCanonicalBaseStateMixedSevenVersion
            : mixed_resident_authority_ ==
                      MixedResidentAuthority::SingleAuthorityV10
                  ? checkpoint::kCanonicalBaseStateSingleAuthorityVersion
                  : 0U;
  if (candidate.version == 0U) return false;
  if (!valid_issuer_sequences_for_profile(
          config_.resident_profile, last_issuer_sequences_,
          mixed_resident_authority_ == MixedResidentAuthority::SingleAuthorityV10,
          canonical_.tick)) {
    return false;
  }
  candidate.configuration = configuration_image(config_);
  candidate.environment = environment_pins(
      d4_environment_, config_.content_setup,
      candidate.version == checkpoint::kCanonicalBaseStateSingleAuthorityVersion
          ? integration::kD4SingleAuthorityCanonicalEncodingVersionV10
          : integration::kD4CanonicalEncodingVersion);
  candidate.canonical = canonical_;
  for (std::size_t index = 0;
       index < candidate.random_domain_states.size(); ++index) {
    candidate.random_domain_states[index] =
        random_.state(static_cast<RandomDomain>(index));
  }
  candidate.issuer_sequences = last_issuer_sequences_;

  auto &roster = candidate.d4.roster;
  roster.content_generation = d4_state_.roster.content_generation_;
  roster.identity_history_count = d4_state_.roster.identity_history_count_;
  roster.active_count = d4_state_.roster.size_;
  for (std::size_t index = 0; index < roster.slots.size(); ++index) {
    const auto &source = d4_state_.roster.slots_[index];
    roster.slots[index] = {.generation = source.generation,
                           .occupied = source.occupied,
                           .actor = source.actor};
  }
  roster.identity_history = d4_state_.roster.identity_history_;
  candidate.d4.player = d4_state_.player;
  candidate.d4.ghost = d4_state_.ghost;
  candidate.d4.transit = d4_state_.transit;
  candidate.d4.active_transit_count = d4_state_.active_transit_count;
  candidate.d4.combat.events = d4_state_.combat_ledger.events_;
  candidate.d4.combat.event_count = d4_state_.combat_ledger.count_;
  candidate.d4.combat.next_event_id = d4_state_.combat_ledger.next_event_id_;
  candidate.d4.time = d4_state_.time;
  candidate.d4.causal = d4_state_.causal_ledger;
  candidate.d4.next_combat_causation_id =
      d4_state_.next_combat_causation_id;
  candidate.d4.encounter = {
      .version = d4_state_.encounter.version,
      .encounter_id = d4_state_.encounter.encounter_id,
      .content_head = d4_state_.encounter.content_head,
      .roster_head = d4_state_.encounter.roster_head,
      .player_champion_id = d4_state_.encounter.player_champion_id,
      .ghost_id = d4_state_.encounter.ghost_id,
      .enemy_champion_id = d4_state_.encounter.enemy_champion_id,
      .boss_id = d4_state_.encounter.boss_id,
      .objective_id = d4_state_.encounter.objective_id,
      .objective_head = d4_state_.encounter.objective_head,
      .fountain_id = d4_state_.encounter.fountain_id,
      .telegraph_tick = d4_state_.encounter.telegraph_tick,
      .guard_tick = d4_state_.encounter.guard_tick,
      .fountain_stock = d4_state_.encounter.fountain_stock,
      .boss_strike_count = d4_state_.encounter.boss_strike_count,
      .objective_guard_count = d4_state_.encounter.objective_guard_count,
      .boss_phase = static_cast<std::uint8_t>(d4_state_.encounter.boss_phase)};
  candidate.d4.completion = d4_completion_;
  candidate.d4.return_vow = {
      .forward_settled = d4_state_.return_vow.forward_settled,
      .return_settled = d4_state_.return_vow.return_settled,
      .forward_arrival_tick = d4_state_.return_vow.forward_arrival_tick,
      .return_arrival_tick = d4_state_.return_vow.return_arrival_tick,
      .origin = d4_state_.return_vow.origin,
      .folded_destination = d4_state_.return_vow.folded_destination};
  candidate.d4.population_admitted = d4_state_.population_admitted;
  candidate.d4.population_admission = d4_state_.population_admission;
  if (mixed_resident_authority_ == MixedResidentAuthority::ImportedV9) {
    if (!mixed_resident_admitted_) return false;
    candidate.d4.mixed_resident_admitted = true;
    candidate.d4.mixed_resident = mixed_resident_;
    candidate.d4.mixed_receipt = mixed_resident_receipt_;
    candidate.d4.mixed_bootstrap_identity = mixed_bootstrap_identity_;
    candidate.d4.mixed_bootstrap_receipt_digest = mixed_bootstrap_receipt_digest_;
  } else if (mixed_resident_authority_ ==
             MixedResidentAuthority::SingleAuthorityV10) {
    if (!mixed_resident_admitted_ ||
        !integration::validate_mixed_resident_core_v10(
            d4_environment_, d4_state_, mixed_binding_,
            mixed_binding_receipt_)) {
      return false;
    }
    // V10 persists no independent MixedResidentStateV1 authority. Keep its
    // legacy carrier at the exact semantic default so import can reject any
    // hidden, future-affecting shadow even though v10 hashing omits it.
    candidate.d4.mixed_resident_admitted = false;
    candidate.d4.mixed_resident = {};
    candidate.d4.mixed_receipt = {};
    candidate.d4.mixed_single_authority_admitted = true;
    candidate.d4.mixed_binding = binding_image_v10(mixed_binding_);
    candidate.d4.mixed_binding_receipt = mixed_binding_receipt_;
    candidate.d4.mixed_bootstrap_identity = mixed_bootstrap_identity_;
    candidate.d4.mixed_bootstrap_receipt_digest =
        mixed_bootstrap_receipt_digest_;
  }
  if (d4_state_.climate.enabled) {
    const auto &runtime = d4_state_.climate;
    if (runtime.storage == nullptr || runtime.storage->proposal_pending ||
        runtime.storage->state.event_count >
            integration::kD4ClimatePersistenceEventCapacity) {
      return false;
    }
    const auto &source = runtime.storage->state;
    candidate.d4.climate = {.enabled = true,
                             .state_id = source.head.state_id,
                             .generation = source.head.generation,
                             .output_digest = source.head.proposal_output_digest,
                             .seed = source.seed.seed,
                             .context = source.context,
                             .event_count = source.event_count};
    for (std::size_t index = 0; index < source.event_count; ++index)
      candidate.d4.climate.events[index] = source.events[index].event;
  }
  candidate.canonical_hash = canonical_hash_;
  candidate.state_digest = checkpoint::compute_base_state_digest(candidate);
  state = candidate;
  return true;
}

bool Simulation::export_d4_resumable_climate_setup(
    D4ResumableClimateSetupImage &setup) const noexcept {
  // D5 replay segments still need the immutable D4 climate startup material
  // that roots their verified campaign anchor. D6 has no admitted persistence
  // schema yet, so only the live D6 successor must close this export seam.
  if (d6_campaign_.active() ||
      d4_environment_.climate_manifest == nullptr ||
      !d4_environment_.climate_setup_ready) {
    return false;
  }
  const auto &manifest = *d4_environment_.climate_manifest;
  const auto &proposal = d4_environment_.climate_proposal;
  if (proposal.emitted_event_count > proposal.emitted_events.size() ||
      proposal.emitted_event_count >
          integration::kD4ClimatePersistenceEventCapacity ||
      proposal.manifest_digest != manifest.canonical_digest) {
    return false;
  }
  D4ResumableClimateSetupImage candidate{};
  candidate.manifest = {
      .schema_version = manifest.schema_version,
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
  candidate.evolution_contract_version = proposal.evolution_contract_version;
  candidate.manifest_digest = proposal.manifest_digest;
  candidate.input_digest = proposal.input_digest;
  candidate.output_digest = proposal.output_digest;
  candidate.universe_tick = proposal.universe_tick;
  candidate.deterministic_seed = proposal.deterministic_seed;
  candidate.scalar_cpu_fallback_complete =
      proposal.scalar_cpu_fallback_complete;
  candidate.emitted_event_count = proposal.emitted_event_count;
  for (std::size_t index = 0; index < candidate.emitted_event_count; ++index) {
    candidate.emitted_events[index] = proposal.emitted_events[index];
  }
  setup = candidate;
  return true;
}

progression::TrustedD4CompletionIssueStatus
Simulation::issue_d4_completion_attestation(
    const progression::D4CompletionIssueRequest &request,
    progression::D4CompletionAttestation &output) const noexcept {
  using progression::TrustedD4CompletionIssueStatus;
  if (request.cancellation_requested)
    return TrustedD4CompletionIssueStatus::Cancelled;
  if (request.expected_canonical_hash != 0U &&
      request.expected_canonical_hash != canonical_hash_) {
    return TrustedD4CompletionIssueStatus::StaleCanonicalHash;
  }
  checkpoint::CanonicalBaseState state{};
  if (!export_base_state(state))
    return TrustedD4CompletionIssueStatus::CanonicalExportUnavailable;
  const auto &completion = state.d4.completion;
  if (completion.event_count == 0U)
    return TrustedD4CompletionIssueStatus::Incomplete;
  if (!progression::valid_d4_completion_image(completion,
                                               state.canonical.tick)) {
    return TrustedD4CompletionIssueStatus::InvalidCanonicalEvent;
  }
  progression::D4CompletionAttestation candidate{
      .session_id = state.configuration.session_id,
      .committed_tick = state.canonical.tick,
      .d4_state_digest = state.state_digest,
      .d4_canonical_hash = state.canonical_hash,
      .d4_schema_digest = state.environment.schema_digest,
      .source_document_digest = completion.facts_digest,
      .completion_event_identity = completion.event_identity,
      .completion_event_version = completion.event_version,
      .completion_facts_digest = completion.facts_digest,
      .objective_id = completion.objective_id,
      .objective_head = completion.objective_head,
      .objective_guard_count = completion.objective_guard_count,
      .boss_strike_count = completion.boss_strike_count,
  };
  candidate.attestation_digest =
      progression::compute_d4_completion_attestation_digest(candidate);
  if (candidate.attestation_digest == 0U)
    return TrustedD4CompletionIssueStatus::InvalidCanonicalEvent;
  output = candidate;
  return TrustedD4CompletionIssueStatus::Issued;
}

progression::D4ToD5CutoverStatus
Simulation::cut_over_to_d5(const progression::D5CutoverRequest &request) noexcept {
  if (campaign_phase() != progression::CampaignPhase::D4)
    return progression::D4ToD5CutoverStatus::AlreadyInD5;
  if (request.cancellation_requested)
    return progression::D4ToD5CutoverStatus::Cancelled;
  checkpoint::CanonicalBaseState state{};
  if (!export_base_state(state))
    return progression::D4ToD5CutoverStatus::CanonicalExportUnavailable;
  progression::D4CompletionAttestation completion{};
  const auto issued = issue_d4_completion_attestation(
      {.expected_canonical_hash = request.expected_d4_canonical_hash}, completion);
  if (issued == progression::TrustedD4CompletionIssueStatus::StaleCanonicalHash)
    return progression::D4ToD5CutoverStatus::StaleCanonicalHash;
  if (issued == progression::TrustedD4CompletionIssueStatus::CanonicalExportUnavailable)
    return progression::D4ToD5CutoverStatus::CanonicalExportUnavailable;
  if (issued != progression::TrustedD4CompletionIssueStatus::Issued)
    return progression::D4ToD5CutoverStatus::InvalidCompletion;
  // The campaign and replay witness publish together. Keep every fallible
  // campaign construction step in a private value candidate, then construct
  // its fixed replay cutover image before exposing D5 on this handle.
  auto candidate_campaign = campaign_;
  const auto result = candidate_campaign.cut_over(state, completion, request);
  if (result != progression::D4ToD5CutoverStatus::CutOver) return result;

  progression::CampaignStateImage campaign{};
  if (!candidate_campaign.export_state(campaign) ||
      campaign.d4_anchor.canonical_hash == 0U ||
      campaign.d5.tick != campaign.completion.committed_tick ||
      campaign.d5.objective_complete || campaign.d5.selected_route_id != 0U ||
      campaign.d5.next_route_step != 0U ||
      campaign.d5.actor.phase != universe::ActorTransitState::Phase::AtNode) {
    // Candidate-only failure: D4 remains the canonical authority and the
    // caller receives the existing explicit cutover failure result.
    return progression::D4ToD5CutoverStatus::SessionRejected;
  }
  progression::D5ReplayCutoverImage replay_cutover{
      .expected_d4_canonical_hash = campaign.d4_anchor.canonical_hash,
      .campaign = campaign};
  replay_cutover.campaign.d4_anchor = {};

  campaign_ = candidate_campaign;
  d5_replay_cutover_ = replay_cutover;
  d5_replay_segment_anchor_.reset();
  d5_replay_intent_count_ = 0;
  d5_replay_cutover_ready_ = true;
  d5_replay_history_ready_ = true;
  return result;
}

bool Simulation::export_d5_replay_cutover(
    progression::D5ReplayCutoverImage &state) const noexcept {
  if (d6_campaign_.active() || campaign_.phase() != progression::CampaignPhase::D5)
    return false;
  progression::CampaignStateImage campaign{};
  if (!export_campaign_state(campaign) ||
      campaign.d4_anchor.canonical_hash == 0U ||
      campaign.d5.tick != campaign.completion.committed_tick ||
      campaign.d5.objective_complete || campaign.d5.selected_route_id != 0U ||
      campaign.d5.next_route_step != 0U ||
      campaign.d5.actor.phase != universe::ActorTransitState::Phase::AtNode) {
    return false;
  }
  progression::D5ReplayCutoverImage candidate{
      .expected_d4_canonical_hash = campaign.d4_anchor.canonical_hash,
      .campaign = campaign};
  // The D4 anchor is not persisted in a replay cutover record.  The only
  // valid anchor comes from the preceding local replay transcript.
  candidate.campaign.d4_anchor = {};
  state = candidate;
  return true;
}

bool Simulation::export_d5_replay_transcript(
    D5ReplayTranscript &transcript) const {
  if (d6_campaign_.active() || campaign_.phase() != progression::CampaignPhase::D5 ||
      !d5_replay_history_ready_ ||
      (d5_replay_cutover_ready_ == d5_replay_segment_anchor_.has_value()) ||
      d5_replay_intent_count_ > kMaximumCheckpointTicks ||
      campaign_.campaign_hash() == 0U) {
    return false;
  }
  try {
    D5ReplayTranscript candidate{};
    candidate.cutover = d5_replay_cutover_;
    candidate.segment_anchor = d5_replay_segment_anchor_;
    if (candidate.segment_anchor.has_value() &&
        candidate.segment_anchor->d4_anchor.d4.climate.enabled) {
      D4ResumableClimateSetupImage climate_setup{};
      if (!export_d4_resumable_climate_setup(climate_setup)) return false;
      candidate.segment_climate_setup = climate_setup;
    }
    candidate.intents.assign(d5_replay_intents_.begin(),
                             d5_replay_intents_.begin() +
                                 static_cast<std::ptrdiff_t>(d5_replay_intent_count_));
    candidate.final_canonical_hash = campaign_.campaign_hash();
    transcript = std::move(candidate);
    return true;
  } catch (const std::bad_alloc &) {
    return false;
  }
}

progression::D5ReplayCutoverStatus Simulation::apply_d5_replay_cutover(
    const progression::D5ReplayCutoverImage &state) noexcept {
  try {
    if (campaign_.phase() != progression::CampaignPhase::D4)
      return progression::D5ReplayCutoverStatus::AlreadyInD5;
    if (state.version != progression::kD5ReplayCutoverImageVersion)
      return progression::D5ReplayCutoverStatus::UnsupportedVersion;
    checkpoint::CanonicalBaseState anchor{};
    if (!export_base_state(anchor) || state.expected_d4_canonical_hash == 0U ||
        state.expected_d4_canonical_hash != anchor.canonical_hash ||
        state.campaign.d4_anchor.canonical_hash != 0U ||
        state.campaign.d4_anchor.state_digest != 0U ||
        state.campaign.phase != progression::CampaignPhase::D5 ||
        state.campaign.d5.tick != state.campaign.completion.committed_tick ||
        state.campaign.d5.objective_complete ||
        state.campaign.d5.selected_route_id != 0U ||
        state.campaign.d5.next_route_step != 0U ||
        state.campaign.d5.actor.phase != universe::ActorTransitState::Phase::AtNode) {
      return progression::D5ReplayCutoverStatus::StaleD4Head;
    }
    progression::CampaignStateImage candidate = state.campaign;
    candidate.d4_anchor = anchor;
    const auto imported = import_campaign_state(candidate);
    if (imported == progression::CampaignStateImportStatus::Imported)
      return progression::D5ReplayCutoverStatus::Applied;
    if (imported == progression::CampaignStateImportStatus::AllocationFailure)
      return progression::D5ReplayCutoverStatus::AllocationFailure;
    return progression::D5ReplayCutoverStatus::InvalidCutover;
  } catch (const std::bad_alloc &) {
    return progression::D5ReplayCutoverStatus::AllocationFailure;
  }
}

bool Simulation::export_campaign_state(
    progression::CampaignStateImage &state) const noexcept {
  return !d6_campaign_.active() && campaign_.export_state(state);
}

progression::CampaignStateImportStatus Simulation::import_campaign_state(
  const progression::CampaignStateImage &state) noexcept {
  try {
    if (d6_campaign_.active())
      return progression::CampaignStateImportStatus::AlreadyInD5;
    // Import the D4 anchor into an isolated authority first. This is a
    // replacement boundary, so an existing D5 authority may be replaced only
    // after the complete candidate validates; no partially restored campaign
    // can become visible. The campaign cutover then validates and adopts its
    // D5 successor state without any persistence caller acquiring access to
    // private campaign fields.
    SimulationConfig candidate_config = config_;
    candidate_config.climate_setup = climate_setup_from_environment(d4_environment_);
    Simulation candidate(candidate_config);
    const auto base = candidate.import_base_state(state.d4_anchor);
    if (base != checkpoint::BaseStateImportStatus::Imported)
      return base == checkpoint::BaseStateImportStatus::UnsupportedVersion
                 ? progression::CampaignStateImportStatus::UnsupportedVersion
                 : progression::CampaignStateImportStatus::InvalidAnchor;
    const auto campaign = candidate.campaign_.import_state(state);
    if (campaign != progression::CampaignStateImportStatus::Imported)
      return campaign;
    // A D5 save has no trustworthy D4 command prefix to reconstruct.  Its
    // verified campaign image is therefore the immutable root of a new,
    // explicitly versioned replay segment; successor intents remain fully
    // replayable without inventing predecessor commands.
    candidate.d5_replay_segment_anchor_ = state;
    candidate.d5_replay_intent_count_ = 0;
    candidate.d5_replay_cutover_ = {};
    candidate.d5_replay_cutover_ready_ = false;
    candidate.d5_replay_history_ready_ = true;
    *this = std::move(candidate);
    return progression::CampaignStateImportStatus::Imported;
  } catch (const std::bad_alloc &) {
    return progression::CampaignStateImportStatus::AllocationFailure;
  }
}

progression::D5IntentReceipt
Simulation::submit_d5_intent(const progression::D5Intent &intent) noexcept {
  if (d6_campaign_.active()) {
    const auto d5 = campaign_.d5_session().snapshot();
    return {.status = progression::D5IntentStatus::NotInD5,
            .canonical_head = d5.canonical_head,
            .committed_tick = d5.tick};
  }
  if (campaign_.phase() != progression::CampaignPhase::D5 ||
      !d5_replay_history_ready_) {
    return campaign_.submit(intent);
  }

  // A full transcript cannot be truncated: refuse before candidate mutation.
  // This guard is unreachable for the bounded D5 product route, but keeps the
  // storage limit explicit if a future route expands the intent budget.
  if (d5_replay_intent_count_ >= kMaximumCheckpointTicks) {
    const auto snapshot = campaign_.d5_session().snapshot();
    return {.status = progression::D5IntentStatus::IllegalStep,
            .canonical_head = snapshot.canonical_head,
            .committed_tick = snapshot.tick};
  }

  auto candidate_campaign = campaign_;
  const auto receipt = candidate_campaign.submit(intent);
  if (receipt.status != progression::D5IntentStatus::Committed) return receipt;
  const auto candidate_hash = candidate_campaign.campaign_hash();
  if (candidate_hash == 0U) {
    const auto snapshot = campaign_.d5_session().snapshot();
    return {.status = progression::D5IntentStatus::IllegalStep,
            .canonical_head = snapshot.canonical_head,
            .committed_tick = snapshot.tick};
  }

  d5_replay_intents_[d5_replay_intent_count_] = {
      .intent = intent, .canonical_hash = candidate_hash};
  campaign_ = candidate_campaign;
  ++d5_replay_intent_count_;
  return receipt;
}

progression::D5ConsequenceStatus Simulation::choose_d5_aftermath(
    progression::D5AftermathChoice choice,
    std::uint64_t expected_campaign_hash,
    std::uint64_t expected_consequence_head) noexcept {
  if (d6_campaign_.active() ||
      campaign_.phase() != progression::CampaignPhase::D5)
    return progression::D5ConsequenceStatus::InvalidState;
  try {
    auto candidate = std::make_unique<progression::D4ToD5CampaignCutover>(
        campaign_);
    const auto status = candidate->choose_aftermath(
        choice, expected_campaign_hash, expected_consequence_head);
    if (status != progression::D5ConsequenceStatus::Selected) return status;
    progression::CampaignStateImage anchor{};
    if (!candidate->export_state(anchor))
      return progression::D5ConsequenceStatus::InvalidState;
    campaign_ = *candidate;
    if (d5_replay_cutover_ready_) {
      // The mandatory choice occurs before every legal route intent. Fold it
      // into the still-empty cutover witness so a full D4 replay retains the
      // explicit choice without adding an inferred command or truncating its
      // predecessor history.
      d5_replay_cutover_ = {
          .expected_d4_canonical_hash = anchor.d4_anchor.canonical_hash,
          .campaign = anchor};
      d5_replay_cutover_.campaign.d4_anchor = {};
      d5_replay_segment_anchor_.reset();
    } else {
      // A cold-imported legacy campaign has no D4 command prefix. Its chosen
      // consequence becomes the independently validated segment root.
      d5_replay_segment_anchor_ = anchor;
      d5_replay_cutover_ = {};
      d5_replay_cutover_ready_ = false;
    }
    d5_replay_intent_count_ = 0U;
    d5_replay_history_ready_ = true;
    return status;
  } catch (const std::bad_alloc &) {
    return progression::D5ConsequenceStatus::AllocationFailure;
  }
}

progression::D5DeceptionStatus Simulation::confront_d5_deception(
    std::uint64_t expected_campaign_hash,
    std::uint64_t expected_evidence_chain_head) noexcept {
  if (d6_campaign_.active() ||
      campaign_.phase() != progression::CampaignPhase::D5)
    return progression::D5DeceptionStatus::InvalidState;
  try {
    auto candidate = std::make_unique<progression::D4ToD5CampaignCutover>(
        campaign_);
    const auto status = candidate->confront_deception(
        expected_campaign_hash, expected_evidence_chain_head);
    if (status != progression::D5DeceptionStatus::Confronted) return status;
    progression::CampaignStateImage anchor{};
    if (!candidate->export_state(anchor))
      return progression::D5DeceptionStatus::InvalidState;
    campaign_ = *candidate;
    if (d5_replay_cutover_ready_) {
      d5_replay_cutover_ = {
          .expected_d4_canonical_hash = anchor.d4_anchor.canonical_hash,
          .campaign = anchor};
      d5_replay_cutover_.campaign.d4_anchor = {};
      d5_replay_segment_anchor_.reset();
    } else {
      d5_replay_segment_anchor_ = anchor;
      d5_replay_cutover_ = {};
      d5_replay_cutover_ready_ = false;
    }
    d5_replay_intent_count_ = 0U;
    d5_replay_history_ready_ = true;
    return status;
  } catch (const std::bad_alloc &) {
    return progression::D5DeceptionStatus::InvalidState;
  }
}

progression::d6::v1::D5ToD6CutoverStatus Simulation::cut_over_to_d6(
    const progression::d6::v1::D5ToD6CutoverRequest &request) noexcept {
  // D6CampaignState owns all fallible proposal/activation work in a private
  // candidate.  Its assignment below is the only publication point on this
  // Simulation handle, so neither a failed migration nor an external
  // attestation rejection can expose a partial D6 successor.
  if (d6_campaign_.active())
    return progression::d6::v1::D5ToD6CutoverStatus::AlreadyInD6;
  try {
    auto candidate = d6_campaign_;
    auto candidate_request = request;
    // The caller may not choose or omit climate startup evidence.  When the
    // live D5 root is climate-enabled, freeze the exact authoritative D4
    // bootstrap image before D6 becomes visible; otherwise retain no image.
    candidate_request.predecessor_climate_setup.reset();
    const auto *anchor = campaign_.d4_anchor();
    if (!request.cancellation_requested && anchor != nullptr &&
        anchor->d4.climate.enabled) {
      auto climate = std::make_shared<D4ResumableClimateSetupImage>();
      if (!export_d4_resumable_climate_setup(*climate))
        return progression::d6::v1::D5ToD6CutoverStatus::ProposalRejected;
      candidate_request.predecessor_climate_setup = std::move(climate);
    }
    const auto result = candidate.cut_over(campaign_, candidate_request);
    if (result != progression::d6::v1::D5ToD6CutoverStatus::CutOver)
      return result;
    d6_campaign_ = candidate;
    return result;
  } catch (const std::bad_alloc &) {
    return progression::d6::v1::D5ToD6CutoverStatus::AllocationFailure;
  } catch (const std::length_error &) {
    return progression::d6::v1::D5ToD6CutoverStatus::AllocationFailure;
  }
}

progression::d6::v1::D6CampaignImportStatus
Simulation::import_d6_campaign_state(
    const progression::CampaignStateImage& predecessor,
    const progression::d6::v1::D6CampaignPersistenceImage& image,
    const progression::d6::v1::D6CampaignColdImportRequest& request) noexcept {
  using progression::d6::v1::D6CampaignImportStatus;
  if (request.cancellation_requested) return D6CampaignImportStatus::Cancelled;
  try {
    if (d6_campaign_.active()) return D6CampaignImportStatus::InvalidImage;
    const bool predecessor_climate_enabled =
        predecessor.d4_anchor.d4.climate.enabled;
    if (predecessor_climate_enabled !=
        static_cast<bool>(request.predecessor_climate_setup)) {
      return D6CampaignImportStatus::InvalidImage;
    }
    std::optional<universe::climate::ClimateManifest> decoded_climate{};
    if (predecessor_climate_enabled) {
      D4ResumableClimateSetupImage target_climate{};
      if (!export_d4_resumable_climate_setup(target_climate) ||
          !same_resumable_climate_setup(
              *request.predecessor_climate_setup, target_climate)) {
        return D6CampaignImportStatus::InvalidImage;
      }
      const auto built = universe::climate::make_climate_manifest(
          request.predecessor_climate_setup->manifest);
      if (built.status != universe::climate::ManifestStatus::Valid ||
          !built.manifest.has_value() ||
          built.manifest->canonical_digest !=
              request.predecessor_climate_setup->manifest_digest) {
        return D6CampaignImportStatus::InvalidImage;
      }
      decoded_climate.emplace(*built.manifest);
    } else if (d4_environment_.climate_manifest != nullptr ||
               d4_environment_.climate_setup_ready) {
      // A target already configured with different climate startup material
      // must never silently accept a climate-free predecessor package.
      return D6CampaignImportStatus::InvalidImage;
    }
    // Campaign import builds a complete private D4/D5 authority from the
    // immutable anchor. D6 replay/import then constructs a second fixed
    // candidate from that exact predecessor. Only the final assignment can
    // change this handle, so malformed state cannot expose a partial D5/D6
    // successor.
    SimulationConfig candidate_config = config_;
    candidate_config.climate_setup = predecessor_climate_enabled
        ? integration::D4ClimateSetup{
              .manifest = &*decoded_climate,
              .proposal = {
                  .evolution_contract_version =
                      request.predecessor_climate_setup->evolution_contract_version,
                  .manifest_digest =
                      request.predecessor_climate_setup->manifest_digest,
                  .input_digest = request.predecessor_climate_setup->input_digest,
                  .output_digest = request.predecessor_climate_setup->output_digest,
                  .universe_tick = request.predecessor_climate_setup->universe_tick,
                  .deterministic_seed =
                      request.predecessor_climate_setup->deterministic_seed,
                  .scalar_cpu_fallback_complete =
                      request.predecessor_climate_setup->scalar_cpu_fallback_complete,
                  .emitted_events = std::span(
                      request.predecessor_climate_setup->emitted_events.data(),
                      request.predecessor_climate_setup->emitted_event_count)}}
        : integration::D4ClimateSetup{};
    Simulation candidate(candidate_config);
    if (candidate.import_campaign_state(predecessor) !=
        progression::CampaignStateImportStatus::Imported)
      return D6CampaignImportStatus::InvalidImage;
    const auto imported = candidate.d6_campaign_.import_persistence_image(
        candidate.campaign_, image, request);
    if (imported != D6CampaignImportStatus::Imported) return imported;
    *this = std::move(candidate);
    return D6CampaignImportStatus::Imported;
  } catch (const std::bad_alloc&) {
    // The D6 image itself is fixed; this can only arise while reconstructing
    // the legacy D4/D5 immutable predecessor. Preserve the source authority.
    return D6CampaignImportStatus::AllocationFailure;
  }
}

std::unique_ptr<Simulation> Simulation::make_d6_cold_staging_candidate() const
    noexcept {
  try {
    SimulationConfig candidate_config = config_;
    candidate_config.climate_setup = climate_setup_from_environment(d4_environment_);
    return std::make_unique<Simulation>(candidate_config);
  } catch (const std::bad_alloc&) {
    return nullptr;
  } catch (const std::length_error&) {
    return nullptr;
  }
}

progression::high_dimensions::HighDimensionIntentReceipt
Simulation::submit_d6_intent(
    const progression::high_dimensions::HighDimensionIntent &intent) noexcept {
  return d6_campaign_.submit(intent);
}

checkpoint::BaseStateImportStatus Simulation::import_base_state(
    const checkpoint::CanonicalBaseState &state) noexcept {
  using checkpoint::BaseStateImportStatus;
  const bool imported_v9 =
      state.version == checkpoint::kCanonicalBaseStateMixedSevenVersion;
  const bool single_authority_v10 =
      state.version == checkpoint::kCanonicalBaseStateSingleAuthorityVersion;
  if (campaign_phase() != progression::CampaignPhase::D4)
    return BaseStateImportStatus::CanonicalHashMismatch;
  if ((state.configuration.resident_profile == D4ResidentProfile::LegacyPair &&
      state.version != checkpoint::kCanonicalBaseStateLegacyPairVersion) ||
      (state.configuration.resident_profile == D4ResidentProfile::MixedSeven &&
       !imported_v9 && !single_authority_v10)) {
    return BaseStateImportStatus::UnsupportedVersion;
  }
  if (!config_content_valid(config_) ||
      !valid_d4_resident_profile(state.configuration.resident_profile) ||
      state.configuration != configuration_image(config_)) {
    return BaseStateImportStatus::IncompatibleConfiguration;
  }
  const auto expected_environment =
      environment_pins(
          d4_environment_, config_.content_setup,
          single_authority_v10
              ? integration::kD4SingleAuthorityCanonicalEncodingVersionV10
              : integration::kD4CanonicalEncodingVersion);
  if (expected_environment.environment_digest == 0 ||
      state.environment != expected_environment) {
    return BaseStateImportStatus::IncompatibleEnvironment;
  }
  if (state.state_digest != checkpoint::compute_base_state_digest(state)) {
    return BaseStateImportStatus::StateDigestMismatch;
  }
  if (state.canonical.session_id != state.configuration.session_id ||
      state.canonical.ruleset_generation !=
          state.configuration.ruleset_generation ||
      state.canonical.content_compatibility_generation !=
          state.configuration.content_compatibility_generation ||
      state.canonical.tick_pipeline_version !=
          state.configuration.tick_pipeline_version) {
    return BaseStateImportStatus::IncompatibleConfiguration;
  }
  if (!valid_roster_image(
          state.d4,
          state.configuration.content_compatibility_generation,
          single_authority_v10
              ? integration::kD4ResidentTransitCapacityV10
              : integration::kD4ResidentActorCount)) {
    return BaseStateImportStatus::InvalidRoster;
  }
  if (!valid_transit_image(state.d4, d4_environment_,
                           state.canonical.tick, single_authority_v10)) {
    return BaseStateImportStatus::InvalidTransit;
  }
  if (!valid_combat_image(state.d4)) {
    return BaseStateImportStatus::InvalidCombat;
  }
  if (!valid_time_and_causality(state.d4, d4_environment_,
                                state.canonical.tick)) {
    return BaseStateImportStatus::InvalidTimeOrCausality;
  }
  if (!valid_encounter_image(state.d4.encounter, state.d4,
                             state.canonical.tick)) {
    return BaseStateImportStatus::InvalidEncounter;
  }
  if (!progression::valid_d4_completion_image(state.d4.completion,
                                               state.canonical.tick) ||
      (state.d4.completion.event_count == 1U &&
       (state.d4.completion.objective_id != state.d4.encounter.objective_id ||
        state.d4.completion.objective_head > state.d4.encounter.objective_head ||
        state.d4.completion.objective_guard_count >
            state.d4.encounter.objective_guard_count ||
        state.d4.completion.boss_strike_count >
            state.d4.encounter.boss_strike_count))) {
    return BaseStateImportStatus::InvalidEncounter;
  }
  if (!valid_return_vow_image(state.d4.return_vow, d4_environment_,
                              state.canonical.tick) ||
      (state.d4.completion.event_count == 1U &&
       !state.d4.return_vow.return_settled)) {
    return BaseStateImportStatus::InvalidReturnVow;
  }
  if (state.canonical.actor0_axis0 != state.d4.transit[0].position.axes[0] ||
      state.canonical.last_issuer_sequence != state.issuer_sequences[0] ||
      !valid_issuer_sequences_for_profile(
          state.configuration.resident_profile, state.issuer_sequences,
          single_authority_v10, state.canonical.tick)) {
    return BaseStateImportStatus::InvalidIssuerState;
  }
  if (state.configuration.resident_profile == D4ResidentProfile::LegacyPair) {
    if (!default_mixed_resident_shadow(state.d4) ||
        state.d4.mixed_bootstrap_identity != 0U || state.d4.mixed_bootstrap_receipt_digest != 0U)
      return BaseStateImportStatus::IncompatibleConfiguration;
  } else if (imported_v9) {
    const auto mixed_validation = ::latticewake::sim::state::mixed_resident::validate_mixed_resident_state_v1(
        state.d4.mixed_resident, mixed_context(state.d4.mixed_resident),
        ::latticewake::sim::state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
    if (!state.d4.mixed_resident_admitted || mixed_validation.status !=
        ::latticewake::sim::state::mixed_resident::MixedResidentStateStatusV1::Ready ||
        mixed_validation.contract_version != state.d4.mixed_receipt.contract_version ||
        mixed_validation.canonical_size != state.d4.mixed_receipt.canonical_size ||
        mixed_validation.canonical_digest != state.d4.mixed_receipt.canonical_digest ||
        mixed_validation.status != state.d4.mixed_receipt.status ||
        mixed_validation.state_digest != state.d4.mixed_receipt.state_digest ||
        mixed_validation.context_digest != state.d4.mixed_receipt.context_digest ||
        mixed_validation.work_units != state.d4.mixed_receipt.work_units ||
        mixed_validation.reserved != state.d4.mixed_receipt.reserved ||
        mixed_validation.reserved1 != state.d4.mixed_receipt.reserved1 ||
        state.d4.mixed_resident.state_tick != state.canonical.tick ||
        state.d4.mixed_bootstrap_identity == 0U || state.d4.mixed_bootstrap_receipt_digest == 0U)
      return BaseStateImportStatus::InvalidIssuerState;
  } else {
    if (!state.d4.mixed_single_authority_admitted ||
        !default_mixed_resident_shadow(state.d4) ||
        state.d4.mixed_bootstrap_identity == 0U ||
        state.d4.mixed_bootstrap_receipt_digest == 0U) {
      return BaseStateImportStatus::InvalidIssuerState;
    }
  }

  SimulationConfig candidate_config = config_;
  candidate_config.climate_setup = climate_setup_from_environment(d4_environment_);
  Simulation candidate(candidate_config);
  candidate.canonical_ = state.canonical;
  candidate.random_.master_seed_ = state.configuration.master_seed;
  for (std::size_t index = 0;
       index < state.random_domain_states.size(); ++index) {
    candidate.random_.streams_[index] =
        SplitMix64(state.random_domain_states[index]);
  }
  candidate.last_issuer_sequences_ = state.issuer_sequences;
  candidate.d4_completion_ = state.d4.completion;
  candidate.mixed_resident_admitted_ = state.d4.mixed_resident_admitted;
  candidate.mixed_resident_ = state.d4.mixed_resident;
  candidate.mixed_resident_receipt_ = state.d4.mixed_receipt;
  candidate.mixed_bootstrap_identity_ = state.d4.mixed_bootstrap_identity;
  candidate.mixed_bootstrap_receipt_digest_ = state.d4.mixed_bootstrap_receipt_digest;
  candidate.mixed_law_identity_ = candidate.d4_environment_.law_receipt.receipt_digest;
  candidate.mixed_resident_authority_ = imported_v9
      ? MixedResidentAuthority::ImportedV9
      : single_authority_v10 ? MixedResidentAuthority::SingleAuthorityV10
                             : MixedResidentAuthority::None;
  candidate.mixed_binding_ = binding_from_image_v10(state.d4.mixed_binding);
  candidate.mixed_binding_receipt_ = state.d4.mixed_binding_receipt;

  auto &roster = candidate.d4_state_.roster;
  roster.content_generation_ = state.d4.roster.content_generation;
  roster.identity_history_ = state.d4.roster.identity_history;
  roster.identity_history_count_ = state.d4.roster.identity_history_count;
  roster.size_ = state.d4.roster.active_count;
  for (std::size_t index = 0; index < roster.slots_.size(); ++index) {
    roster.slots_[index].generation = state.d4.roster.slots[index].generation;
    roster.slots_[index].occupied = state.d4.roster.slots[index].occupied;
    roster.slots_[index].actor = state.d4.roster.slots[index].actor;
  }
  candidate.d4_state_.player = state.d4.player;
  candidate.d4_state_.ghost = state.d4.ghost;
  candidate.d4_state_.transit = state.d4.transit;
  candidate.d4_state_.active_transit_count = state.d4.active_transit_count;
  candidate.d4_state_.combat_ledger.events_ = state.d4.combat.events;
  candidate.d4_state_.combat_ledger.count_ = state.d4.combat.event_count;
  candidate.d4_state_.combat_ledger.next_event_id_ =
      state.d4.combat.next_event_id;
  candidate.d4_state_.time = state.d4.time;
  candidate.d4_state_.causal_ledger = state.d4.causal;
  candidate.d4_state_.next_combat_causation_id =
      state.d4.next_combat_causation_id;
  candidate.d4_state_.encounter = {
      .version = state.d4.encounter.version,
      .encounter_id = state.d4.encounter.encounter_id,
      .content_head = state.d4.encounter.content_head,
      .roster_head = state.d4.encounter.roster_head,
      .player_champion_id = state.d4.encounter.player_champion_id,
      .ghost_id = state.d4.encounter.ghost_id,
      .enemy_champion_id = state.d4.encounter.enemy_champion_id,
      .boss_id = state.d4.encounter.boss_id,
      .objective_id = state.d4.encounter.objective_id,
      .objective_head = state.d4.encounter.objective_head,
      .fountain_id = state.d4.encounter.fountain_id,
      .telegraph_tick = state.d4.encounter.telegraph_tick,
      .guard_tick = state.d4.encounter.guard_tick,
      .fountain_stock = state.d4.encounter.fountain_stock,
      .boss_strike_count = state.d4.encounter.boss_strike_count,
      .objective_guard_count = state.d4.encounter.objective_guard_count,
      .boss_phase = static_cast<integration::D4BossPhase>(state.d4.encounter.boss_phase)};
  candidate.d4_state_.return_vow = {
      .forward_settled = state.d4.return_vow.forward_settled,
      .return_settled = state.d4.return_vow.return_settled,
      .forward_arrival_tick = state.d4.return_vow.forward_arrival_tick,
      .return_arrival_tick = state.d4.return_vow.return_arrival_tick,
      .origin = state.d4.return_vow.origin,
      .folded_destination = state.d4.return_vow.folded_destination};
  if (state.d4.climate.enabled) {
    if (state.d4.climate.event_count > state.d4.climate.events.size() ||
        candidate.d4_environment_.climate_manifest == nullptr ||
        candidate.d4_state_.climate.storage == nullptr) {
      return BaseStateImportStatus::InvalidTimeOrCausality;
    }
    std::array<universe::climate::WeatherEvent,
               integration::kD4ClimatePersistenceEventCapacity>
        ordered = state.d4.climate.events;
    for (std::size_t index = 1; index < state.d4.climate.event_count; ++index) {
      const auto held = ordered[index];
      std::size_t destination = index;
      while (destination > 0 && held.event_id < ordered[destination - 1U].event_id) {
        ordered[destination] = ordered[destination - 1U];
        --destination;
      }
      ordered[destination] = held;
    }
    auto &runtime = candidate.d4_state_.climate;
    auto &storage = *runtime.storage;
    const auto receipt = gameplay::climate::reduce_climate_gameplay(
        *candidate.d4_environment_.climate_manifest,
        {.state_id = state.d4.climate.state_id,
         .generation = state.d4.climate.generation,
         .context = state.d4.climate.context,
         .proposal = {.manifest_digest =
                          candidate.d4_environment_.climate_manifest->canonical_digest,
                      .input_digest = state.d4.climate.output_digest,
                      .output_digest = state.d4.climate.output_digest,
                      .universe_tick = state.canonical.tick,
                      .deterministic_seed = state.d4.climate.seed,
                      .scalar_cpu_fallback_complete = true,
                      .emitted_events = std::span(ordered.data(),
                                                  state.d4.climate.event_count)}},
        storage.candidate_state, storage.workspace);
    if (receipt.status != gameplay::climate::ClimateGameplayStatus::Ready)
      return BaseStateImportStatus::InvalidTimeOrCausality;
    storage.state = storage.candidate_state;
    reset_in_place(storage.candidate_state);
    storage.proposal_pending = false;
    reset_in_place(storage.proposal);
  }
  candidate.d4_state_.ready = true;
  if (single_authority_v10 && state.d4.population_admitted)
    return BaseStateImportStatus::InvalidPopulationAdmission;
  if (state.d4.population_admitted) {
    if (integration::admit_population_admission(
            state.d4.population_admission, false,
            d4_issuer_lanes(state.issuer_sequences),
            candidate.d4_state_) !=
        integration::D4PopulationAdmissionImportStatus::Imported) {
      return BaseStateImportStatus::InvalidPopulationAdmission;
    }
  } else {
    if (!integration::is_default_population_admission(
            state.d4.population_admission)) {
      return BaseStateImportStatus::InvalidPopulationAdmission;
    }
  }
  if (!single_authority_v10 && !integration::valid_resident_issuer_heads(
          candidate.d4_state_, d4_issuer_lanes(state.issuer_sequences))) {
    return BaseStateImportStatus::InvalidIssuerState;
  }
  if (single_authority_v10) {
    if (!integration::validate_mixed_resident_core_v10(
            candidate.d4_environment_, candidate.d4_state_,
            candidate.mixed_binding_, candidate.mixed_binding_receipt_) ||
        !integration::derive_mixed_resident_semantic_v10(
            candidate.d4_environment_, candidate.d4_state_,
            candidate.mixed_binding_, candidate.last_issuer_sequences_,
            candidate.mixed_resident_)) {
      return BaseStateImportStatus::InvalidIssuerState;
    }
    candidate.mixed_resident_receipt_ =
        state::mixed_resident::validate_mixed_resident_state_v1(
            candidate.mixed_resident_,
            mixed_context(candidate.mixed_resident_),
            state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
    candidate.mixed_resident_admitted_ =
        candidate.mixed_resident_receipt_.status ==
        state::mixed_resident::MixedResidentStateStatusV1::Ready;
    if (!candidate.mixed_resident_admitted_)
      return BaseStateImportStatus::InvalidIssuerState;
  }

  const auto base_hash = bind_resident_profile_to_hash(
      bind_content_setup_to_hash(
          latticewake::sim::canonical_hash(candidate.canonical_, candidate.random_),
          candidate.config_.content_setup),
      candidate.config_.resident_profile);
  const auto restored_hash = single_authority_v10
      ? integration::canonical_hash_mixed_v10(
            base_hash, candidate.d4_environment_, candidate.d4_state_,
            candidate.last_issuer_sequences_, candidate.mixed_binding_,
            candidate.mixed_binding_receipt_)
      : integration::canonical_hash(
            base_hash, candidate.d4_environment_, candidate.d4_state_,
            d4_issuer_lanes(candidate.last_issuer_sequences_));
  auto completion_hash = progression::bind_d4_completion_to_hash(
      restored_hash.value, candidate.d4_completion_);
  if (imported_v9)
    completion_hash = bind_mixed_resident_to_hash(completion_hash, candidate.mixed_resident_,
        candidate.mixed_resident_receipt_, candidate.mixed_bootstrap_identity_,
        candidate.mixed_bootstrap_receipt_digest_, candidate.mixed_law_identity_);
  if (!restored_hash.encoded || completion_hash == 0U ||
      completion_hash != state.canonical_hash) {
    return BaseStateImportStatus::CanonicalHashMismatch;
  }
  candidate.canonical_hash_ = completion_hash;
  candidate.canonical_encoding_ready_ = true;
  candidate.admitted_ticks_.clear();
  candidate.checkpoint_history_ready_ = state.canonical.tick == 0;

  checkpoint::CanonicalBaseState round_trip;
  if (!candidate.export_base_state(round_trip) ||
      round_trip.state_digest != state.state_digest ||
      round_trip.canonical_hash != state.canonical_hash) {
    return BaseStateImportStatus::CanonicalHashMismatch;
  }
  *this = std::move(candidate);
  return BaseStateImportStatus::Imported;
}

integration::D4PopulationAdmissionImportStatus
Simulation::import_d4_population_admission(
    const actors::population::D4PopulationAdmissionResultV1 &admission,
    bool cancellation_requested) noexcept {
  using integration::D4PopulationAdmissionImportStatus;
  if (cancellation_requested)
    return D4PopulationAdmissionImportStatus::Cancelled;
  if (config_.resident_profile != D4ResidentProfile::LegacyPair)
    return D4PopulationAdmissionImportStatus::InvalidMapping;
  if (canonical_.tick != 0U)
    return D4PopulationAdmissionImportStatus::InvalidTiming;
  auto candidate_state = d4_state_;
  const auto status = integration::admit_population_admission(
      admission, false, d4_issuer_lanes(last_issuer_sequences_), candidate_state);
  if (status != D4PopulationAdmissionImportStatus::Imported) return status;
  const auto base_hash = bind_resident_profile_to_hash(
      bind_content_setup_to_hash(latticewake::sim::canonical_hash(canonical_, random_),
                                 config_.content_setup),
      config_.resident_profile);
  const auto d4_hash = integration::canonical_hash(
      base_hash, d4_environment_, candidate_state,
      d4_issuer_lanes(last_issuer_sequences_));
  const auto candidate_hash = progression::bind_d4_completion_to_hash(
      d4_hash.value, d4_completion_);
  if (!d4_hash.encoded || candidate_hash == 0U)
    return D4PopulationAdmissionImportStatus::InvalidAdmission;
  d4_state_ = std::move(candidate_state);
  canonical_hash_ = candidate_hash;
  canonical_encoding_ready_ = true;
  return D4PopulationAdmissionImportStatus::Imported;
}

MixedSevenBootstrapImportStatusV1 Simulation::import_mixed_seven_bootstrap(
    const bootstrap::mixed_v2::MixedSevenBootstrapProposalV1& proposal,
    const bootstrap::mixed_v2::MixedSevenBootstrapReceiptV1& receipt,
    bool cancellation_requested) noexcept {
  if (cancellation_requested) return MixedSevenBootstrapImportStatusV1::Cancelled;
  if (config_.resident_profile != D4ResidentProfile::MixedSeven)
    return MixedSevenBootstrapImportStatusV1::InvalidProfile;
  if (canonical_.tick != 0U) return MixedSevenBootstrapImportStatusV1::InvalidTiming;
  if (mixed_resident_admitted_) return MixedSevenBootstrapImportStatusV1::AlreadyImported;
  if (bootstrap::mixed_v2::validate_mixed_seven_bootstrap_v1(proposal, receipt) !=
      bootstrap::mixed_v2::MixedSevenBootstrapStatusV1::Ready)
    return MixedSevenBootstrapImportStatusV1::InvalidSource;
  // The runtime owns the expected D4 law and coordinate identities. A valid
  // producer image for another universe/configuration is never transferable.
  const auto& source = proposal.residents;
  if (proposal.heads.d4_law_generation_head != d4_environment_.law_spec.law_head ||
      proposal.heads.d4_habitat_head == 0U ||
      source.state.universe_id != d4_environment_.schema.universe_id ||
      source.state.world_id != d4_environment_.schema.world_id ||
      source.state.axis_schema_digest != d4_environment_.schema.schema_digest ||
      source.state.state_tick != 0U || receipt.proposal_digest == 0U ||
      receipt.receipt_digest == 0U)
    return MixedSevenBootstrapImportStatusV1::StaleAuthority;
  const auto expected = state::mixed_resident::validate_mixed_resident_state_v1(
      source.state, mixed_context(source.state),
      state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
  if (expected.status != state::mixed_resident::MixedResidentStateStatusV1::Ready ||
      expected.contract_version != source.receipt.contract_version ||
      expected.canonical_size != source.receipt.canonical_size ||
      expected.canonical_digest != source.receipt.canonical_digest ||
      expected.state_digest != source.receipt.state_digest ||
      expected.context_digest != source.receipt.context_digest ||
      expected.work_units != source.receipt.work_units ||
      expected.reserved != source.receipt.reserved ||
      expected.reserved1 != source.receipt.reserved1)
    return MixedSevenBootstrapImportStatusV1::InvalidSource;
  auto candidate_state = d4_state_;
  state::mixed_resident::D4ResidentBindingSetV2 candidate_binding{};
  state::mixed_resident::D4ResidentBindingReceiptV2 candidate_binding_receipt{};
  if (integration::admit_mixed_resident_core_v10(
          d4_environment_, source.state, candidate_state, candidate_binding,
          candidate_binding_receipt) !=
      integration::D4ResidentCoreStatusV10::Ready) {
    return MixedSevenBootstrapImportStatusV1::InvalidSource;
  }
  state::mixed_resident::MixedResidentStateV1 derived_semantic{};
  if (!integration::derive_mixed_resident_semantic_v10(
          d4_environment_, candidate_state, candidate_binding,
          last_issuer_sequences_, derived_semantic)) {
    return MixedSevenBootstrapImportStatusV1::InvalidSource;
  }
  const auto derived_receipt = state::mixed_resident::validate_mixed_resident_state_v1(
      derived_semantic, mixed_context(derived_semantic),
      state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
  if (derived_receipt.status !=
      state::mixed_resident::MixedResidentStateStatusV1::Ready) {
    return MixedSevenBootstrapImportStatusV1::InvalidSource;
  }
  const auto base_hash = bind_resident_profile_to_hash(
      bind_content_setup_to_hash(latticewake::sim::canonical_hash(canonical_, random_),
                                 config_.content_setup), config_.resident_profile);
  const auto d4_hash = integration::canonical_hash_mixed_v10(
      base_hash, d4_environment_, candidate_state, last_issuer_sequences_,
      candidate_binding, candidate_binding_receipt);
  const auto completion_hash = progression::bind_d4_completion_to_hash(d4_hash.value, d4_completion_);
  const auto candidate_hash = completion_hash;
  if (!d4_hash.encoded || candidate_hash == 0U)
    return MixedSevenBootstrapImportStatusV1::InvalidSource;
  d4_state_ = std::move(candidate_state);
  mixed_resident_ = derived_semantic;
  mixed_resident_receipt_ = derived_receipt;
  mixed_bootstrap_identity_ = receipt.proposal_digest;
  mixed_bootstrap_receipt_digest_ = receipt.receipt_digest;
  mixed_law_identity_ = d4_environment_.law_receipt.receipt_digest;
  mixed_binding_ = candidate_binding;
  mixed_binding_receipt_ = candidate_binding_receipt;
  mixed_resident_authority_ = MixedResidentAuthority::SingleAuthorityV10;
  mixed_resident_admitted_ = true;
  canonical_hash_ = candidate_hash;
  canonical_encoding_ready_ = true;
  return MixedSevenBootstrapImportStatusV1::Imported;
}

} // namespace latticewake::sim
