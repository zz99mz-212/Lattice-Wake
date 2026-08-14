#include "interop/bootstrap_v6.hpp"

#include <cstring>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <new>
#include <span>
#include <string_view>
#include <utility>

#include "ai/runtime/live_d4_tick_v6.hpp"
#include "content/runtime/receipt_loader.hpp"

namespace latticewake::interop::bootstrap_v6 {
namespace {

static_assert(sizeof(arena_d4_bootstrap_handoff_v6) == 160U);
static_assert(alignof(arena_d4_bootstrap_handoff_v6) == alignof(std::uint64_t));
static_assert(offsetof(arena_d4_bootstrap_handoff_v6, bootstrap_receipt_le) ==
              56U);
static_assert(alignof(arena_d4_bootstrap_request_v6) == 8U);
static_assert(sizeof(arena_d4_bootstrap_season_v6) == 16U);
static_assert(sizeof(arena_d4_bootstrap_forcing_v6) == 104U);
static_assert(sizeof(arena_d4_bootstrap_zone_v6) == 40U);
static_assert(sizeof(arena_d4_bootstrap_effect_v6) == 56U);
static_assert(sizeof(arena_d4_bootstrap_cue_v6) == 16U);
static_assert(sizeof(arena_d4_bootstrap_topology_binding_v6) == 40U);
static_assert(sizeof(arena_d4_bootstrap_weather_effect_v6) == 24U);
static_assert(sizeof(arena_d4_bootstrap_weather_event_v6) == 464U);

constexpr std::uint64_t kD4CatalogDigest = UINT64_C(7555807121937391451);
constexpr std::uint32_t kD4ContentGeneration = 1;
constexpr std::uint32_t kD4CanonicalBytes = 10109;
constexpr std::uint8_t kD4CatalogIdentities = 67;

[[nodiscard]] bool base_config_is_boundary_clean(
    const sim::SimulationConfig& config) noexcept {
  return config.session_id != 0U && config.master_seed != 0U &&
         config.ruleset_generation != 0U &&
         config.content_compatibility_generation == kD4ContentGeneration &&
         config.tick_pipeline_version == sim::kTickPipelineVersion &&
         sim::valid_d4_resident_profile(config.resident_profile) &&
         config.resident_profile == sim::D4ResidentProfile::LegacyPair &&
         config.content_setup == sim::D4ContentSetup{} &&
         config.climate_setup.manifest == nullptr &&
         config.climate_setup.proposal.emitted_events.empty();
}

[[nodiscard]] arena_d4_bootstrap_handoff_v6 make_handoff(
    Status status, const sim::bootstrap::D4BootstrapReceipt& receipt,
    const sim::SimulationConfig* config) noexcept {
  arena_d4_bootstrap_handoff_v6 handoff{};
  handoff.struct_size = sizeof(handoff);
  handoff.abi_version = ARENA_D4_BOOTSTRAP_ABI_VERSION_V6;
  handoff.status = static_cast<arena_d4_bootstrap_status_v6>(status);
  handoff.content_generation = receipt.content.content_generation;
  handoff.catalog_digest = receipt.content.catalog_digest;
  handoff.climate_manifest_digest = receipt.climate.manifest_digest;
  handoff.climate_proposal_output_digest = receipt.climate.proposal_output_digest;
  if (config != nullptr) {
    handoff.session_id = config->session_id;
    handoff.master_seed = config->master_seed;
  }
  std::array<std::byte, sim::bootstrap::kD4BootstrapReceiptBytes> encoded{};
  const auto encoding =
      sim::bootstrap::encode_d4_bootstrap_receipt_le(receipt, encoded);
  if (encoding.status == sim::bootstrap::ReceiptEncodingStatus::Ready) {
    std::memcpy(handoff.bootstrap_receipt_le, encoded.data(), encoded.size());
  }
  return handoff;
}

[[nodiscard]] Result result_for(
    Status status, content::runtime::ReceiptLoadStatus content_status,
    universe::climate::ManifestStatus climate_status,
    const sim::bootstrap::D4BootstrapReceipt& receipt,
    const sim::SimulationConfig* config = nullptr) noexcept {
  return {.status = status,
          .content_status = content_status,
          .climate_status = climate_status,
          .bootstrap = receipt,
          .handoff = make_handoff(status, receipt, config)};
}

template <typename Image>
[[nodiscard]] bool image_is_zero(const Image& image) noexcept {
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(&image);
  for (std::size_t index = 0; index < sizeof(Image); ++index) {
    if (bytes[index] != 0U) return false;
  }
  return true;
}

[[nodiscard]] bool bytes_are_zero(const std::uint8_t* bytes,
                                  std::size_t count) noexcept {
  for (std::size_t index = 0; index < count; ++index) {
    if (bytes[index] != 0U) return false;
  }
  return true;
}

[[nodiscard]] constexpr bool canonical_bool(std::uint8_t value) noexcept {
  return value == 0U || value == 1U;
}

[[nodiscard]] constexpr bool in_closed_range(std::uint8_t value,
                                              std::uint8_t first,
                                              std::uint8_t last) noexcept {
  return value >= first && value <= last;
}

[[nodiscard]] bool valid_effect(const arena_d4_bootstrap_effect_v6& image) noexcept {
  return image.reserved0_must_be_zero == 0U &&
         canonical_bool(image.disclosed_to_player) &&
         in_closed_range(image.kind, ARENA_D4_EFFECT_ROUTE_COST_V6,
                         ARENA_D4_EFFECT_POPULATION_MIGRATION_V6) &&
         in_closed_range(image.target_scope, ARENA_D4_SCOPE_ZONE_V6,
                         ARENA_D4_SCOPE_BOSS_V6) &&
         in_closed_range(image.combination_law, ARENA_D4_COMBINE_ADD_CHECKED_V6,
                         ARENA_D4_COMBINE_MAXIMUM_V6);
}

[[nodiscard]] bool valid_event_type(
    const arena_d4_bootstrap_event_type_v6& image) noexcept {
  if (!bytes_are_zero(image.reserved0, sizeof(image.reserved0)) ||
      !in_closed_range(image.family, ARENA_D4_WEATHER_WIND_V6,
                       ARENA_D4_WEATHER_ENGINEERED_FOUNTAIN_V6) ||
      !in_closed_range(image.severity, ARENA_D4_HAZARD_ADVISORY_V6,
                       ARENA_D4_HAZARD_LETHAL_V6) ||
      !in_closed_range(image.required_route_target_kind,
                       ARENA_D4_TARGET_NODE_V6, ARENA_D4_TARGET_RESOURCE_V6) ||
      !in_closed_range(image.shelter_target_kind, ARENA_D4_TARGET_NODE_V6,
                       ARENA_D4_TARGET_RESOURCE_V6) ||
      !in_closed_range(image.recovery_route_target_kind,
                       ARENA_D4_TARGET_NODE_V6, ARENA_D4_TARGET_RESOURCE_V6) ||
      image.effect_count > ARENA_D4_BOOTSTRAP_MAX_EFFECTS_V6 ||
      image.cue_count > ARENA_D4_BOOTSTRAP_MAX_CUES_V6) {
    return false;
  }
  for (std::size_t index = 0; index < image.effect_count; ++index) {
    if (!valid_effect(image.effects[index])) return false;
  }
  for (std::size_t index = image.effect_count;
       index < ARENA_D4_BOOTSTRAP_MAX_EFFECTS_V6;
       ++index) {
    if (!image_is_zero(image.effects[index])) return false;
  }
  for (std::size_t index = 0; index < image.cue_count; ++index) {
    if (!bytes_are_zero(image.cues[index].reserved0,
                        sizeof(image.cues[index].reserved0)) ||
        !in_closed_range(image.cues[index].kind, ARENA_D4_CUE_SHAPE_V6,
                         ARENA_D4_CUE_COLOR_V6)) {
      return false;
    }
  }
  for (std::size_t index = image.cue_count;
       index < ARENA_D4_BOOTSTRAP_MAX_CUES_V6; ++index) {
    if (!image_is_zero(image.cues[index])) return false;
  }
  return true;
}

[[nodiscard]] bool valid_manifest_image(
    const arena_d4_bootstrap_manifest_v6& image) noexcept {
  if (image.schema_version != universe::climate::kClimateManifestSchemaVersionV2 ||
      image.reserved0_must_be_zero != 0U ||
      !bytes_are_zero(image.calendar.reserved0,
                      sizeof(image.calendar.reserved0)) ||
      image.calendar.reserved1_must_be_zero != 0U ||
      !in_closed_range(image.calendar.mode, ARENA_D4_SEASONAL_ASEASONAL_V6,
                       ARENA_D4_SEASONAL_CYCLIC_V6) ||
      image.calendar.season_count > ARENA_D4_BOOTSTRAP_MAX_SEASONS_V6 ||
      image.forcing_count > ARENA_D4_BOOTSTRAP_MAX_FORCINGS_V6 ||
      image.zone_count > ARENA_D4_BOOTSTRAP_MAX_ZONES_V6 ||
      image.event_type_count > ARENA_D4_BOOTSTRAP_MAX_EVENT_TYPES_V6 ||
      image.topology_binding_count > ARENA_D4_BOOTSTRAP_MAX_TOPOLOGY_BINDINGS_V6 ||
      image.resident_budget.reserved0_must_be_zero != 0U) {
    return false;
  }
  for (std::size_t index = image.calendar.season_count;
       index < ARENA_D4_BOOTSTRAP_MAX_SEASONS_V6; ++index) {
    if (!image_is_zero(image.calendar.seasons[index])) return false;
  }
  for (std::size_t index = 0; index < image.forcing_count; ++index) {
    const auto& forcing = image.forcings[index];
    if (!bytes_are_zero(forcing.reserved0, sizeof(forcing.reserved0)) ||
        !canonical_bool(forcing.seasonal_driver) ||
        !in_closed_range(forcing.kind, ARENA_D4_FORCING_CELESTIAL_ILLUMINATION_V6,
                         ARENA_D4_FORCING_LOCAL_WEATHER_SOURCE_V6)) {
      return false;
    }
  }
  for (std::size_t index = image.forcing_count;
       index < ARENA_D4_BOOTSTRAP_MAX_FORCINGS_V6; ++index) {
    if (!image_is_zero(image.forcings[index])) return false;
  }
  for (std::size_t index = 0; index < image.zone_count; ++index) {
    if (image.zones[index].reserved0_must_be_zero != 0U) return false;
  }
  for (std::size_t index = image.zone_count;
       index < ARENA_D4_BOOTSTRAP_MAX_ZONES_V6; ++index) {
    if (!image_is_zero(image.zones[index])) return false;
  }
  for (std::size_t index = 0; index < image.event_type_count; ++index) {
    if (!valid_event_type(image.event_types[index])) return false;
  }
  for (std::size_t index = image.event_type_count;
       index < ARENA_D4_BOOTSTRAP_MAX_EVENT_TYPES_V6; ++index) {
    if (!image_is_zero(image.event_types[index])) return false;
  }
  for (std::size_t index = 0; index < image.topology_binding_count; ++index) {
    const auto& binding = image.topology_bindings[index];
    if (!bytes_are_zero(binding.reserved0, sizeof(binding.reserved0)) ||
        !canonical_bool(binding.preserved_during_weather) ||
        !in_closed_range(binding.target_kind, ARENA_D4_TARGET_NODE_V6,
                         ARENA_D4_TARGET_RESOURCE_V6)) {
      return false;
    }
  }
  for (std::size_t index = image.topology_binding_count;
       index < ARENA_D4_BOOTSTRAP_MAX_TOPOLOGY_BINDINGS_V6; ++index) {
    if (!image_is_zero(image.topology_bindings[index])) return false;
  }
  return true;
}

[[nodiscard]] bool valid_weather_event(
    const arena_d4_bootstrap_weather_event_v6& image) noexcept {
  if (image.reserved0_must_be_zero != 0U ||
      image.manifest_schema_version !=
          universe::climate::kClimateManifestSchemaVersionV2 ||
      image.effect_count > ARENA_D4_BOOTSTRAP_MAX_EFFECTS_V6) {
    return false;
  }
  for (std::size_t index = 0; index < image.effect_count; ++index) {
    if (!bytes_are_zero(image.effects[index].reserved0,
                        sizeof(image.effects[index].reserved0)) ||
        !in_closed_range(image.effects[index].kind,
                         ARENA_D4_EFFECT_ROUTE_COST_V6,
                         ARENA_D4_EFFECT_POPULATION_MIGRATION_V6)) {
      return false;
    }
  }
  for (std::size_t index = image.effect_count;
       index < ARENA_D4_BOOTSTRAP_MAX_EFFECTS_V6; ++index) {
    if (!image_is_zero(image.effects[index])) return false;
  }
  return true;
}

[[nodiscard]] bool valid_request_image(
    const arena_d4_bootstrap_request_v6& image) noexcept {
  if (image.struct_size != sizeof(image) ||
      image.abi_version != ARENA_D4_BOOTSTRAP_ABI_VERSION_V6 ||
      image.reserved0_must_be_zero != 0U || image.reserved1_must_be_zero != 0U ||
      !bytes_are_zero(image.reserved2, sizeof(image.reserved2)) ||
      image.content_root_byte_count == 0U ||
      image.content_root_byte_count >= ARENA_D4_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V6 ||
      !bytes_are_zero(image.content_root_bytes + image.content_root_byte_count,
                      ARENA_D4_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V6 -
                          image.content_root_byte_count) ||
      image.emitted_event_count > ARENA_D4_BOOTSTRAP_MAX_PROPOSAL_EVENTS_V6 ||
      !canonical_bool(image.scalar_cpu_fallback_complete) ||
      !valid_manifest_image(image.manifest)) {
    return false;
  }
  for (std::size_t index = 0; index < image.content_root_byte_count; ++index) {
    if (image.content_root_bytes[index] == 0U) return false;
  }
  for (std::size_t index = 0; index < image.emitted_event_count; ++index) {
    if (!valid_weather_event(image.emitted_events[index])) return false;
  }
  for (std::size_t index = image.emitted_event_count;
       index < ARENA_D4_BOOTSTRAP_MAX_PROPOSAL_EVENTS_V6; ++index) {
    if (!image_is_zero(image.emitted_events[index])) return false;
  }
  const std::string_view root_bytes(
      reinterpret_cast<const char*>(image.content_root_bytes),
      image.content_root_byte_count);
  return std::filesystem::path(root_bytes).is_absolute();
}

[[nodiscard]] bool ranges_overlap(const void* first, std::size_t first_size,
                                  const void* second,
                                  std::size_t second_size) noexcept {
  const auto first_start = reinterpret_cast<std::uintptr_t>(first);
  const auto second_start = reinterpret_cast<std::uintptr_t>(second);
  if (first_start > UINTPTR_MAX - first_size ||
      second_start > UINTPTR_MAX - second_size) {
    return true;
  }
  return first_start < second_start + second_size &&
         second_start < first_start + first_size;
}

[[nodiscard]] bool valid_output_locations(
    const arena_d4_bootstrap_request_v6* request,
    arena_simulation_handle* out_handle,
    arena_d4_bootstrap_handoff_v6* out_handoff) noexcept {
  if (request == nullptr || out_handle == nullptr || out_handoff == nullptr ||
      (reinterpret_cast<std::uintptr_t>(request) & 7U) != 0U ||
      (reinterpret_cast<std::uintptr_t>(out_handle) & 7U) != 0U ||
      (reinterpret_cast<std::uintptr_t>(out_handoff) & 7U) != 0U ||
      ranges_overlap(out_handle, sizeof(*out_handle), out_handoff,
                     sizeof(*out_handoff)) ||
      ranges_overlap(request, sizeof(*request), out_handle,
                     sizeof(*out_handle)) ||
      ranges_overlap(request, sizeof(*request), out_handoff,
                     sizeof(*out_handoff))) {
    return false;
  }
  return true;
}

[[nodiscard]] D4BootstrapRequestV6 translate_request(
    const arena_d4_bootstrap_request_v6& image) {
  D4BootstrapRequestV6 request{};
  request.content_root.assign(
      reinterpret_cast<const char*>(image.content_root_bytes),
      image.content_root_byte_count);
  request.base_config = {.session_id = image.session_id,
                         .master_seed = image.master_seed,
                         .ruleset_generation = image.ruleset_generation,
                         .content_compatibility_generation =
                             image.content_compatibility_generation,
                         .tick_pipeline_version = image.tick_pipeline_version};
  auto& spec = request.climate.manifest;
  const auto& source = image.manifest;
  spec = {.schema_version = source.schema_version,
          .manifest_id = source.manifest_id,
          .generation = source.generation,
          .universe_id = source.universe_id,
          .world_id = source.world_id,
          .world_head = source.world_head,
          .universe_law_head = source.universe_law_head,
          .celestial_solution_head = source.celestial_solution_head,
          .topology_head = source.topology_head,
          .material_head = source.material_head,
          .field_head = source.field_head,
          .weather_grammar_id = source.weather_grammar_id,
          .forecast_model_id = source.forecast_model_id,
          .cpu_fallback_id = source.cpu_fallback_id,
          .calendar = {.calendar_id = source.calendar.calendar_id,
                       .mode = static_cast<universe::climate::SeasonalMode>(
                           source.calendar.mode),
                       .epoch_universe_tick = source.calendar.epoch_universe_tick,
                       .cycle_duration = {source.calendar.cycle_numerator,
                                          source.calendar.cycle_denominator},
                       .season_count = source.calendar.season_count},
          .forcing_count = source.forcing_count,
          .zone_count = source.zone_count,
          .event_type_count = source.event_type_count,
          .topology_binding_count = source.topology_binding_count,
          .resident_budget = {
              .maximum_active_regions = source.resident_budget.maximum_active_regions,
              .maximum_active_fronts = source.resident_budget.maximum_active_fronts,
              .maximum_active_boundaries = source.resident_budget.maximum_active_boundaries,
              .maximum_active_sources = source.resident_budget.maximum_active_sources,
              .maximum_observers = source.resident_budget.maximum_observers,
              .maximum_active_events = source.resident_budget.maximum_active_events,
              .maximum_event_duration_ticks = source.resident_budget.maximum_event_duration_ticks,
              .maximum_topology_zone_bindings = source.resident_budget.maximum_topology_zone_bindings}};
  for (std::size_t index = 0; index < source.calendar.season_count; ++index) {
    spec.calendar.seasons[index] = {source.calendar.seasons[index].season_id,
                                    source.calendar.seasons[index].start_phase_numerator};
  }
  for (std::size_t index = 0; index < source.forcing_count; ++index) {
    const auto& value = source.forcings[index];
    spec.forcings[index] = {.forcing_id = value.forcing_id,
                            .kind = static_cast<universe::climate::ForcingKind>(value.kind),
                            .source_entity_id = value.source_entity_id,
                            .driver_head = value.driver_head,
                            .law_head = value.law_head,
                            .response_field_id = value.response_field_id,
                            .unit_id = value.unit_id,
                            .minimum_value = value.minimum_value,
                            .maximum_value = value.maximum_value,
                            .seasonal_driver = value.seasonal_driver != 0U,
                            .controller_entity_id = value.controller_entity_id,
                            .energy_source_id = value.energy_source_id,
                            .failure_mode_id = value.failure_mode_id,
                            .faction_owner_id = value.faction_owner_id};
  }
  for (std::size_t index = 0; index < source.zone_count; ++index) {
    const auto& value = source.zones[index];
    spec.zones[index] = {.zone_id = value.zone_id,
                         .topology_region_id = value.topology_region_id,
                         .topology_head = value.topology_head,
                         .active_axis_mask = value.active_axis_mask,
                         .environmental_media_mask = value.environmental_media_mask,
                         .hazard_budget_units = value.hazard_budget_units};
  }
  for (std::size_t index = 0; index < source.event_type_count; ++index) {
    const auto& value = source.event_types[index];
    auto& target = spec.event_types[index];
    target = {.event_type_id = value.event_type_id,
              .family = static_cast<universe::climate::WeatherFamily>(value.family),
              .severity = static_cast<universe::climate::HazardSeverity>(value.severity),
              .cause_forcing_id = value.cause_forcing_id,
              .minimum_warning_lead_ticks = value.minimum_warning_lead_ticks,
              .shelter_rule_id = value.shelter_rule_id,
              .counterplay_rule_id = value.counterplay_rule_id,
              .recovery_route_rule_id = value.recovery_route_rule_id,
              .effect_count = value.effect_count,
              .cue_count = value.cue_count,
              .zone_id = value.zone_id,
              .required_route_rule_id = value.required_route_rule_id,
              .required_route_target_kind = static_cast<universe::climate::TopologyTargetKind>(value.required_route_target_kind),
              .required_route_target_id = value.required_route_target_id,
              .shelter_target_kind = static_cast<universe::climate::TopologyTargetKind>(value.shelter_target_kind),
              .shelter_target_id = value.shelter_target_id,
              .recovery_route_target_kind = static_cast<universe::climate::TopologyTargetKind>(value.recovery_route_target_kind),
              .recovery_route_target_id = value.recovery_route_target_id};
    for (std::size_t effect = 0; effect < value.effect_count; ++effect) {
      const auto& source_effect = value.effects[effect];
      target.effects[effect] = {
          .kind = static_cast<universe::climate::WeatherEffectKind>(source_effect.kind),
          .unit_id = source_effect.unit_id,
          .minimum_value = source_effect.minimum_value,
          .maximum_value = source_effect.maximum_value,
          .disclosed_to_player = source_effect.disclosed_to_player != 0U,
          .target_scope = static_cast<universe::climate::EffectTargetScope>(source_effect.target_scope),
          .combination_law = static_cast<universe::climate::EffectCombinationLaw>(source_effect.combination_law),
          .target_id = source_effect.target_id,
          .aggregate_minimum_value = source_effect.aggregate_minimum_value,
          .aggregate_maximum_value = source_effect.aggregate_maximum_value};
    }
    for (std::size_t cue = 0; cue < value.cue_count; ++cue) {
      target.cues[cue] = {.kind = static_cast<universe::climate::AccessibilityCueKind>(value.cues[cue].kind),
                          .cue_id = value.cues[cue].cue_id};
    }
  }
  for (std::size_t index = 0; index < source.topology_binding_count; ++index) {
    const auto& value = source.topology_bindings[index];
    spec.topology_bindings[index] = {
        .target_kind = static_cast<universe::climate::TopologyTargetKind>(value.target_kind),
        .target_id = value.target_id,
        .target_head = value.target_head,
        .zone_id = value.zone_id,
        .safety_rule_id = value.safety_rule_id,
        .safety_roles = value.safety_roles,
        .preserved_during_weather = value.preserved_during_weather != 0U};
  }
  request.climate.proposal_input_digest = image.proposal_input_digest;
  request.climate.proposal_output_digest = image.proposal_output_digest;
  request.climate.proposal_universe_tick = image.proposal_universe_tick;
  request.climate.deterministic_seed = image.deterministic_seed;
  request.climate.scalar_cpu_fallback_complete =
      image.scalar_cpu_fallback_complete != 0U;
  request.climate.emitted_event_count = image.emitted_event_count;
  for (std::size_t index = 0; index < image.emitted_event_count; ++index) {
    const auto& value = image.emitted_events[index];
    auto& target = request.climate.emitted_events[index];
    target = {.event_id = value.event_id,
              .manifest_id = value.manifest_id,
              .manifest_generation = value.manifest_generation,
              .manifest_digest = value.manifest_digest,
              .universe_id = value.universe_id,
              .world_id = value.world_id,
              .world_head = value.world_head,
              .law_head = value.law_head,
              .topology_head = value.topology_head,
              .event_type_id = value.event_type_id,
              .cause_forcing_id = value.cause_forcing_id,
              .season_id = value.season_id,
              .zone_id = value.zone_id,
              .start_universe_tick = value.start_universe_tick,
              .end_universe_tick = value.end_universe_tick,
              .update_cadence_ticks = value.update_cadence_ticks,
              .forecast = {.model_id = value.forecast_model_id,
                           .issued_universe_tick = value.forecast_issued_universe_tick,
                           .earliest_start_tick = value.forecast_earliest_start_tick,
                           .latest_start_tick = value.forecast_latest_start_tick,
                           .confidence_basis_points = value.forecast_confidence_basis_points},
              .effect_count = value.effect_count,
              .manifest_schema_version = value.manifest_schema_version};
    for (std::size_t effect = 0; effect < value.effect_count; ++effect) {
      target.effects[effect] = {
          .kind = static_cast<universe::climate::WeatherEffectKind>(value.effects[effect].kind),
          .unit_id = value.effects[effect].unit_id,
          .value = value.effects[effect].value};
    }
  }
  return request;
}

}  // namespace

struct Candidate::Storage final {
  content::catalog::CookedCatalog cooked{};
  content::catalog::Catalog catalog{};
  universe::climate::ClimateManifest manifest;
  std::array<universe::climate::WeatherEvent, kMaximumProposalEvents> events{};
  sim::bootstrap::D4BootstrapResult bootstrap{};

  Storage(universe::climate::ClimateManifest source,
          const D4BootstrapClimateInputV6& climate) noexcept
      : manifest(std::move(source)), events(climate.emitted_events) {}
};

Candidate::Candidate() noexcept = default;
Candidate::~Candidate() = default;
Candidate::Candidate(Candidate&&) noexcept = default;
Candidate& Candidate::operator=(Candidate&&) noexcept = default;

Result make_d4_bootstrap_candidate_v6(const D4BootstrapRequestV6& request,
                                      Candidate& candidate) noexcept {
  sim::bootstrap::D4BootstrapReceipt empty_receipt{};
  if (request.contract_version != kContractVersion || request.content_root.empty() ||
      !base_config_is_boundary_clean(request.base_config) ||
      request.climate.emitted_event_count > kMaximumProposalEvents) {
    return result_for(Status::InvalidRequest,
                      content::runtime::ReceiptLoadStatus::InvalidRootPath,
                      universe::climate::ManifestStatus::MissingIdentity,
                      empty_receipt, &request.base_config);
  }

  try {
    content::catalog::CookedCatalog cooked{};
    content::catalog::Catalog catalog{};
    const auto loaded = content::runtime::load_catalog_receipt(
        request.content_root, cooked, catalog);
    if (loaded.status != content::runtime::ReceiptLoadStatus::Valid) {
      return result_for(Status::ContentReceiptRejected, loaded.status,
                        universe::climate::ManifestStatus::MissingIdentity,
                        empty_receipt, &request.base_config);
    }
    if (loaded.content_generation != kD4ContentGeneration ||
        loaded.cooked.canonical_digest != kD4CatalogDigest ||
        loaded.object_bytes != kD4CanonicalBytes ||
        catalog.entry_count != kD4CatalogIdentities) {
      return result_for(Status::ForeignContentHead, loaded.status,
                        universe::climate::ManifestStatus::MissingIdentity,
                        empty_receipt, &request.base_config);
    }

    const auto built = universe::climate::make_climate_manifest(
        request.climate.manifest);
    if (built.status != universe::climate::ManifestStatus::Valid ||
        !built.manifest.has_value()) {
      return result_for(Status::ClimateRejected, loaded.status, built.status,
                        empty_receipt, &request.base_config);
    }

    auto staged = std::make_unique<Candidate::Storage>(*built.manifest,
                                                        request.climate);
    staged->cooked = cooked;
    staged->catalog = catalog;
    const auto proposal_events = std::span(staged->events).first(
        request.climate.emitted_event_count);
    const gameplay::climate::ClimateGameplayProposal proposal{
        .manifest_digest = staged->manifest.canonical_digest,
        .input_digest = request.climate.proposal_input_digest,
        .output_digest = request.climate.proposal_output_digest,
        .universe_tick = request.climate.proposal_universe_tick,
        .deterministic_seed = request.climate.deterministic_seed,
        .scalar_cpu_fallback_complete =
            request.climate.scalar_cpu_fallback_complete,
        .emitted_events = proposal_events};
    const sim::bootstrap::D4ContentHead content_head{
        .catalog_digest = loaded.cooked.canonical_digest,
        .content_generation = loaded.content_generation,
        .canonical_bytes = static_cast<std::uint32_t>(loaded.object_bytes)};
    const sim::bootstrap::D4ClimateHead climate_head{
        .manifest_id = staged->manifest.manifest_id,
        .manifest_generation = staged->manifest.generation,
        .manifest_digest = staged->manifest.canonical_digest,
        .proposal_input_digest = proposal.input_digest,
        .proposal_output_digest = proposal.output_digest,
        .proposal_universe_tick = proposal.universe_tick};
    staged->bootstrap = sim::bootstrap::make_d4_bootstrap(
        {.catalog = &staged->catalog,
         .climate_manifest = &staged->manifest,
         .climate_proposal = proposal,
         .expected_content = content_head,
         .expected_climate = climate_head,
         .base_config = request.base_config});
    if (staged->bootstrap.receipt.status != sim::bootstrap::BootstrapStatus::Ready) {
      return result_for(Status::AdmissionRejected, loaded.status, built.status,
                        staged->bootstrap.receipt, &request.base_config);
    }

    const auto receipt = staged->bootstrap.receipt;
    candidate.storage_ = std::move(staged);
    candidate.consumed_ = false;
    return result_for(Status::Ready, loaded.status, built.status, receipt,
                      &request.base_config);
  } catch (const std::bad_alloc&) {
    return result_for(Status::AllocationFailure,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, empty_receipt,
                      &request.base_config);
  } catch (...) {
    return result_for(Status::AdmissionRejected,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, empty_receipt,
                      &request.base_config);
  }
}

Result make_d4_bootstrap_simulation_v6(Candidate& candidate,
                                       std::optional<sim::Simulation>& output) noexcept {
  sim::bootstrap::D4BootstrapReceipt empty_receipt{};
  if (candidate.storage_ == nullptr) {
    return result_for(Status::InvalidRequest,
                      content::runtime::ReceiptLoadStatus::InvalidRootPath,
                      universe::climate::ManifestStatus::MissingIdentity,
                      empty_receipt);
  }
  const auto& result = candidate.storage_->bootstrap;
  if (candidate.consumed_) {
    return result_for(Status::CandidateConsumed,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, result.receipt,
                      &result.simulation_config);
  }
  auto live = sim::bootstrap::make_d4_bootstrap_simulation(result);
  if (!live.has_value()) {
    return result_for(Status::AdmissionRejected,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, result.receipt,
                      &result.simulation_config);
  }
  output = std::move(live);
  candidate.consumed_ = true;
  return result_for(Status::Ready, content::runtime::ReceiptLoadStatus::Valid,
                    universe::climate::ManifestStatus::Valid, result.receipt,
                    &result.simulation_config);
}

Result publish_d4_bootstrap_candidate_v6(Candidate& candidate,
                                         arena_simulation_handle* out_handle) noexcept {
  sim::bootstrap::D4BootstrapReceipt empty_receipt{};
  if (out_handle == nullptr || candidate.storage_ == nullptr) {
    return result_for(Status::InvalidRequest,
                      content::runtime::ReceiptLoadStatus::InvalidRootPath,
                      universe::climate::ManifestStatus::MissingIdentity,
                      empty_receipt);
  }
  const auto& result = candidate.storage_->bootstrap;
  if (candidate.consumed_) {
    return result_for(Status::CandidateConsumed,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, result.receipt,
                      &result.simulation_config);
  }
  auto live = sim::bootstrap::make_d4_bootstrap_simulation(result);
  if (!live.has_value()) {
    return result_for(Status::AdmissionRejected,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, result.receipt,
                      &result.simulation_config);
  }
  // The admitted tick-one climate proposal is canonical bootstrap work. It
  // must settle before a base-state observation exists for AI; performing it
  // before registry publication prevents any caller from observing or racing
  // the proposal-pending authority.
  sim::checkpoint::CanonicalBaseState ai_source{};
  if (!live->export_base_state(ai_source)) {
    const auto settled = live->advance_one_tick({});
    if (!settled.committed || !live->export_base_state(ai_source)) {
      return result_for(Status::AdmissionRejected,
                        content::runtime::ReceiptLoadStatus::Valid,
                        universe::climate::ManifestStatus::Valid,
                        result.receipt, &result.simulation_config);
    }
  }
  if (ai_source.configuration.content_setup.catalog_digest !=
          result.receipt.content.catalog_digest ||
      ai_source.configuration.content_setup.catalog_digest != kD4CatalogDigest) {
    return result_for(Status::AdmissionRejected,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid,
                      result.receipt, &result.simulation_config);
  }
  arena_simulation_handle staged_handle = 0U;
  const arena_result published =
      ::latticewake::interop::publish_bootstrapped_simulation_v6(
          std::move(*live), &staged_handle);
  if (published != ARENA_RESULT_OK) {
    const Status status =
        published == ARENA_RESULT_ALLOCATION_FAILURE
            ? Status::AllocationFailure
            : published == ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED
                  ? Status::HandleCapacity
                  : Status::HandlePublicationRejected;
    return result_for(status, content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, result.receipt,
                      &result.simulation_config);
  }

  // Production v6 pins one deterministic scalar resident-ghost policy to the
  // exact catalog that passed receipt and bootstrap admission. AI remains a
  // copied consumer and can publish only through the normal issuer-1 command
  // lane in Simulation's next fixed batch.
  ai::runtime::LiveD4GhostAiConfigV6 ai_config{};
  ai_config.expected_catalog_digest = result.receipt.content.catalog_digest;
  ai_config.candidates[0] = ai_config.scalar_fallback;
  const arena_result enabled = ai::runtime::enable_live_d4_ghost_ai_v6(
      staged_handle, candidate.storage_->catalog, ai_config);
  if (enabled != ARENA_RESULT_OK) {
    // The handle was never copied to caller-owned output. Destruction rolls
    // back registry publication; candidate storage remains available for an
    // explicit retry and no second Simulation authority survives.
    const arena_result destroyed = arena_simulation_destroy(staged_handle);
    (void)destroyed;
    return result_for(enabled == ARENA_RESULT_ALLOCATION_FAILURE
                          ? Status::AllocationFailure
                          : Status::HandlePublicationRejected,
                      content::runtime::ReceiptLoadStatus::Valid,
                      universe::climate::ManifestStatus::Valid, result.receipt,
                      &result.simulation_config);
  }
  *out_handle = staged_handle;
  candidate.consumed_ = true;
  return result_for(Status::Ready, content::runtime::ReceiptLoadStatus::Valid,
                    universe::climate::ManifestStatus::Valid, result.receipt,
                    &result.simulation_config);
}

}  // namespace latticewake::interop::bootstrap_v6

extern "C" arena_d4_bootstrap_status_v6 arena_simulation_create_d4_bootstrap_v6(
    const arena_d4_bootstrap_request_v6* request, std::uint32_t request_bytes,
    arena_simulation_handle* out_handle,
    arena_d4_bootstrap_handoff_v6* out_handoff,
    std::uint32_t handoff_bytes) {
  using namespace latticewake::interop::bootstrap_v6;
  if (request_bytes != sizeof(arena_d4_bootstrap_request_v6) ||
      handoff_bytes != sizeof(arena_d4_bootstrap_handoff_v6) ||
      !valid_output_locations(request, out_handle, out_handoff) ||
      !valid_request_image(*request)) {
    return ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6;
  }
  try {
    const auto native_request = translate_request(*request);
    Candidate candidate{};
    const auto admitted = make_d4_bootstrap_candidate_v6(native_request, candidate);
    if (admitted.status != Status::Ready) {
      return static_cast<arena_d4_bootstrap_status_v6>(admitted.status);
    }
    arena_simulation_handle staged_handle = 0U;
    const auto published =
        publish_d4_bootstrap_candidate_v6(candidate, &staged_handle);
    if (published.status != Status::Ready)
      return static_cast<arena_d4_bootstrap_status_v6>(published.status);
    // Commit both caller-owned outputs only after the native registry has
    // accepted the sole Simulation authority.
    *out_handle = staged_handle;
    *out_handoff = published.handoff;
    return ARENA_D4_BOOTSTRAP_READY_V6;
  } catch (const std::bad_alloc&) {
    return ARENA_D4_BOOTSTRAP_ALLOCATION_FAILURE_V6;
  } catch (...) {
    return ARENA_D4_BOOTSTRAP_ADMISSION_REJECTED_V6;
  }
}
