#include "universe/climate/climate_manifest.hpp"

#include <limits>
#include <type_traits>
#include <utility>

namespace latticewake::universe::climate {
namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

template <std::size_t Capacity> class ByteWriter final {
public:
  explicit ByteWriter(std::array<std::byte, Capacity> &bytes) noexcept
      : bytes_(bytes) {}

  template <typename T> void integer(T value) noexcept {
    using Unsigned = std::make_unsigned_t<T>;
    const auto bits = static_cast<Unsigned>(value);
    for (std::size_t byte = 0; byte < sizeof(T); ++byte) {
      if (size_ >= Capacity) {
        overflow_ = true;
        return;
      }
      bytes_[size_++] = static_cast<std::byte>(
          static_cast<std::uint8_t>(bits >> (byte * 8U)));
    }
  }

  void boolean(bool value) noexcept {
    integer<std::uint8_t>(value ? UINT8_C(1) : UINT8_C(0));
  }

  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] bool overflowed() const noexcept { return overflow_; }

private:
  std::array<std::byte, Capacity> &bytes_;
  std::size_t size_ = 0;
  bool overflow_ = false;
};

std::uint64_t digest_bytes(std::span<const std::byte> bytes) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (const auto value : bytes) {
    hash ^= std::to_integer<std::uint8_t>(value);
    hash *= kFnvPrime;
  }
  return hash == 0 ? 1 : hash;
}

constexpr std::uint64_t greatest_common_divisor(std::uint64_t left,
                                                std::uint64_t right) noexcept {
  while (right != 0) {
    const auto remainder = left % right;
    left = right;
    right = remainder;
  }
  return left;
}

constexpr bool valid_forcing_kind(ForcingKind kind) noexcept {
  switch (kind) {
  case ForcingKind::CelestialIllumination:
  case ForcingKind::OrbitalGeometry:
  case ForcingKind::AxialOrFrameOrientation:
  case ForcingKind::Tidal:
  case ForcingKind::MaterialOrFieldResponse:
  case ForcingKind::EngineeredHabitat:
  case ForcingKind::LocalWeatherSource:
    return true;
  }
  return false;
}

constexpr bool valid_weather_family(WeatherFamily family) noexcept {
  switch (family) {
  case WeatherFamily::Wind:
  case WeatherFamily::Precipitation:
  case WeatherFamily::Fog:
  case WeatherFamily::Dust:
  case WeatherFamily::Ash:
  case WeatherFamily::ElectricalStorm:
  case WeatherFamily::SpectralStorm:
  case WeatherFamily::PressureEvent:
  case WeatherFamily::ThermalFront:
  case WeatherFamily::RadiationLikeHazard:
  case WeatherFamily::TidalFlooding:
  case WeatherFamily::SporeBloom:
  case WeatherFamily::EchoBloom:
  case WeatherFamily::EngineeredFountainWeather:
    return true;
  }
  return false;
}

constexpr bool valid_effect_kind(WeatherEffectKind kind) noexcept {
  switch (kind) {
  case WeatherEffectKind::TopologyRouteCost:
  case WeatherEffectKind::TraversalFriction:
  case WeatherEffectKind::VisibilityRange:
  case WeatherEffectKind::AudioPropagation:
  case WeatherEffectKind::MaterialFlux:
  case WeatherEffectKind::ResourceAvailability:
  case WeatherEffectKind::CombatModifier:
  case WeatherEffectKind::AiObservationVisibility:
  case WeatherEffectKind::PortalRisk:
  case WeatherEffectKind::PresentationDensity:
  case WeatherEffectKind::TrailLifetime:
  case WeatherEffectKind::FountainDemand:
  case WeatherEffectKind::BossWarningLead:
  case WeatherEffectKind::FactionRoutePreference:
  case WeatherEffectKind::QuestTiming:
  case WeatherEffectKind::SurvivalDrain:
  case WeatherEffectKind::PopulationMigrationPressure:
    return true;
  }
  return false;
}

constexpr bool valid_target_scope(EffectTargetScope scope) noexcept {
  switch (scope) {
  case EffectTargetScope::Zone:
  case EffectTargetScope::TopologyNode:
  case EffectTargetScope::TopologyEdge:
  case EffectTargetScope::TopologySeam:
  case EffectTargetScope::Resource:
  case EffectTargetScope::ActorPopulation:
  case EffectTargetScope::Faction:
  case EffectTargetScope::Quest:
  case EffectTargetScope::Boss:
    return true;
  }
  return false;
}

constexpr bool valid_combination_law(EffectCombinationLaw law) noexcept {
  return law == EffectCombinationLaw::AddChecked ||
         law == EffectCombinationLaw::Minimum ||
         law == EffectCombinationLaw::Maximum;
}

constexpr bool valid_topology_target_kind(TopologyTargetKind kind) noexcept {
  return kind == TopologyTargetKind::Node || kind == TopologyTargetKind::Edge ||
         kind == TopologyTargetKind::Seam ||
         kind == TopologyTargetKind::Resource;
}

constexpr EffectUnit unit_for(WeatherEffectKind kind) noexcept {
  switch (kind) {
  case WeatherEffectKind::TopologyRouteCost:
  case WeatherEffectKind::FactionRoutePreference:
    return EffectUnit::RouteCostUnits;
  case WeatherEffectKind::TraversalFriction:
    return EffectUnit::PermilleDelta;
  case WeatherEffectKind::VisibilityRange:
    return EffectUnit::DistanceMilliunits;
  case WeatherEffectKind::AudioPropagation:
    return EffectUnit::PropagationPermilleDelta;
  case WeatherEffectKind::MaterialFlux:
    return EffectUnit::MaterialUnits;
  case WeatherEffectKind::ResourceAvailability:
    return EffectUnit::ResourcePermilleDelta;
  case WeatherEffectKind::CombatModifier:
    return EffectUnit::CombatPermilleDelta;
  case WeatherEffectKind::AiObservationVisibility:
    return EffectUnit::ObservationDistanceMilliunits;
  case WeatherEffectKind::PortalRisk:
    return EffectUnit::RiskBasisPoints;
  case WeatherEffectKind::PresentationDensity:
    return EffectUnit::PresentationPermilleDelta;
  case WeatherEffectKind::TrailLifetime:
  case WeatherEffectKind::BossWarningLead:
  case WeatherEffectKind::QuestTiming:
    return EffectUnit::UniverseTickDelta;
  case WeatherEffectKind::FountainDemand:
    return EffectUnit::DemandPermilleDelta;
  case WeatherEffectKind::SurvivalDrain:
    return EffectUnit::ResourceMilliunitsPerTick;
  case WeatherEffectKind::PopulationMigrationPressure:
    return EffectUnit::PressureUnits;
  }
  return static_cast<EffectUnit>(0);
}

constexpr bool target_allowed(WeatherEffectKind kind,
                              EffectTargetScope scope) noexcept {
  switch (kind) {
  case WeatherEffectKind::TopologyRouteCost:
    return scope == EffectTargetScope::TopologyEdge ||
           scope == EffectTargetScope::TopologySeam;
  case WeatherEffectKind::TraversalFriction:
    return scope == EffectTargetScope::Zone ||
           scope == EffectTargetScope::TopologyEdge;
  case WeatherEffectKind::VisibilityRange:
  case WeatherEffectKind::AudioPropagation:
  case WeatherEffectKind::AiObservationVisibility:
  case WeatherEffectKind::PresentationDensity:
    return scope == EffectTargetScope::Zone;
  case WeatherEffectKind::MaterialFlux:
    return scope == EffectTargetScope::Zone ||
           scope == EffectTargetScope::Resource;
  case WeatherEffectKind::ResourceAvailability:
  case WeatherEffectKind::FountainDemand:
    return scope == EffectTargetScope::Resource ||
           scope == EffectTargetScope::TopologyNode;
  case WeatherEffectKind::CombatModifier:
    return scope == EffectTargetScope::ActorPopulation ||
           scope == EffectTargetScope::Boss;
  case WeatherEffectKind::PortalRisk:
    return scope == EffectTargetScope::TopologySeam;
  case WeatherEffectKind::TrailLifetime:
  case WeatherEffectKind::SurvivalDrain:
    return scope == EffectTargetScope::ActorPopulation ||
           scope == EffectTargetScope::Zone;
  case WeatherEffectKind::BossWarningLead:
    return scope == EffectTargetScope::Boss;
  case WeatherEffectKind::FactionRoutePreference:
    return scope == EffectTargetScope::Faction;
  case WeatherEffectKind::QuestTiming:
    return scope == EffectTargetScope::Quest;
  case WeatherEffectKind::PopulationMigrationPressure:
    return scope == EffectTargetScope::ActorPopulation ||
           scope == EffectTargetScope::Faction;
  }
  return false;
}

constexpr bool
v1_effect_extension_is_clean(const EffectDefinition &effect) noexcept {
  return static_cast<std::uint8_t>(effect.target_scope) == 0 &&
         static_cast<std::uint8_t>(effect.combination_law) == 0 &&
         effect.target_id == 0 && effect.aggregate_minimum_value == 0 &&
         effect.aggregate_maximum_value == 0;
}

constexpr bool
v1_event_extension_is_clean(const WeatherEventTypeDefinition &type) noexcept {
  return type.zone_id == 0 && type.required_route_rule_id == 0 &&
         static_cast<std::uint8_t>(type.required_route_target_kind) == 0 &&
         type.required_route_target_id == 0 &&
         static_cast<std::uint8_t>(type.shelter_target_kind) == 0 &&
         type.shelter_target_id == 0 &&
         static_cast<std::uint8_t>(type.recovery_route_target_kind) == 0 &&
         type.recovery_route_target_id == 0;
}

constexpr bool valid_cue_kind(AccessibilityCueKind kind) noexcept {
  switch (kind) {
  case AccessibilityCueKind::Shape:
  case AccessibilityCueKind::Pattern:
  case AccessibilityCueKind::Text:
  case AccessibilityCueKind::Direction:
  case AccessibilityCueKind::Audio:
  case AccessibilityCueKind::Haptic:
  case AccessibilityCueKind::Color:
    return true;
  }
  return false;
}

constexpr bool valid_severity(HazardSeverity severity) noexcept {
  return severity == HazardSeverity::Advisory ||
         severity == HazardSeverity::Harmful ||
         severity == HazardSeverity::Lethal;
}

template <typename T, std::size_t Capacity>
bool unused_entries_are_clean(const std::array<T, Capacity> &entries,
                              std::size_t count) noexcept {
  for (std::size_t index = count; index < Capacity; ++index) {
    if (entries[index] != T{})
      return false;
  }
  return true;
}

template <typename Writer>
void encode_calendar(Writer &writer,
                     const SeasonalCalendar &calendar) noexcept {
  writer.integer(calendar.calendar_id);
  writer.integer(calendar.mode);
  writer.integer(calendar.epoch_universe_tick);
  writer.integer(calendar.cycle_duration.numerator);
  writer.integer(calendar.cycle_duration.denominator);
  writer.integer(static_cast<std::uint64_t>(calendar.season_count));
  for (std::size_t index = 0; index < calendar.season_count; ++index) {
    writer.integer(calendar.seasons[index].season_id);
    writer.integer(calendar.seasons[index].start_phase_numerator);
  }
}

template <typename Writer>
void encode_forcing(Writer &writer, const ForcingDefinition &forcing) noexcept {
  writer.integer(forcing.forcing_id);
  writer.integer(forcing.kind);
  writer.integer(forcing.source_entity_id);
  writer.integer(forcing.driver_head);
  writer.integer(forcing.law_head);
  writer.integer(forcing.response_field_id);
  writer.integer(forcing.unit_id);
  writer.integer(forcing.minimum_value);
  writer.integer(forcing.maximum_value);
  writer.boolean(forcing.seasonal_driver);
  writer.integer(forcing.controller_entity_id);
  writer.integer(forcing.energy_source_id);
  writer.integer(forcing.failure_mode_id);
  writer.integer(forcing.faction_owner_id);
}

template <typename Writer>
void encode_zone(Writer &writer, const ClimateZone &zone) noexcept {
  writer.integer(zone.zone_id);
  writer.integer(zone.topology_region_id);
  writer.integer(zone.topology_head);
  writer.integer(zone.active_axis_mask);
  writer.integer(zone.environmental_media_mask);
  writer.integer(zone.hazard_budget_units);
}

template <typename Writer>
void encode_event_type(Writer &writer, const WeatherEventTypeDefinition &type,
                       std::uint32_t schema_version) noexcept {
  writer.integer(type.event_type_id);
  writer.integer(type.family);
  writer.integer(type.severity);
  writer.integer(type.cause_forcing_id);
  writer.integer(type.minimum_warning_lead_ticks);
  writer.integer(type.shelter_rule_id);
  writer.integer(type.counterplay_rule_id);
  writer.integer(type.recovery_route_rule_id);
  writer.integer(static_cast<std::uint64_t>(type.effect_count));
  for (std::size_t index = 0; index < type.effect_count; ++index) {
    const auto &effect = type.effects[index];
    writer.integer(effect.kind);
    writer.integer(effect.unit_id);
    writer.integer(effect.minimum_value);
    writer.integer(effect.maximum_value);
    writer.boolean(effect.disclosed_to_player);
    if (schema_version == kClimateManifestSchemaVersionV2) {
      writer.integer(effect.target_scope);
      writer.integer(effect.combination_law);
      writer.integer(effect.target_id);
      writer.integer(effect.aggregate_minimum_value);
      writer.integer(effect.aggregate_maximum_value);
    }
  }
  writer.integer(static_cast<std::uint64_t>(type.cue_count));
  for (std::size_t index = 0; index < type.cue_count; ++index) {
    writer.integer(type.cues[index].kind);
    writer.integer(type.cues[index].cue_id);
  }
  if (schema_version == kClimateManifestSchemaVersionV2) {
    writer.integer(type.zone_id);
    writer.integer(type.required_route_rule_id);
    writer.integer(type.required_route_target_kind);
    writer.integer(type.required_route_target_id);
    writer.integer(type.shelter_target_kind);
    writer.integer(type.shelter_target_id);
    writer.integer(type.recovery_route_target_kind);
    writer.integer(type.recovery_route_target_id);
  }
}

template <typename Writer>
void encode_topology_binding(Writer &writer,
                             const TopologyZoneBinding &binding) noexcept {
  writer.integer(binding.target_kind);
  writer.integer(binding.target_id);
  writer.integer(binding.target_head);
  writer.integer(binding.zone_id);
  writer.integer(binding.safety_rule_id);
  writer.integer(binding.safety_roles);
  writer.boolean(binding.preserved_during_weather);
}

template <typename Writer, typename ManifestLike>
void encode_manifest_contract(Writer &writer,
                              const ManifestLike &spec) noexcept {
  writer.integer(spec.schema_version);
  writer.integer(spec.manifest_id);
  writer.integer(spec.generation);
  writer.integer(spec.universe_id);
  writer.integer(spec.world_id);
  writer.integer(spec.world_head);
  writer.integer(spec.universe_law_head);
  writer.integer(spec.celestial_solution_head);
  writer.integer(spec.topology_head);
  writer.integer(spec.material_head);
  writer.integer(spec.field_head);
  writer.integer(spec.weather_grammar_id);
  writer.integer(spec.forecast_model_id);
  writer.integer(spec.cpu_fallback_id);
  encode_calendar(writer, spec.calendar);
  writer.integer(static_cast<std::uint64_t>(spec.forcing_count));
  for (std::size_t index = 0; index < spec.forcing_count; ++index) {
    encode_forcing(writer, spec.forcings[index]);
  }
  writer.integer(static_cast<std::uint64_t>(spec.zone_count));
  for (std::size_t index = 0; index < spec.zone_count; ++index) {
    encode_zone(writer, spec.zones[index]);
  }
  writer.integer(static_cast<std::uint64_t>(spec.event_type_count));
  for (std::size_t index = 0; index < spec.event_type_count; ++index) {
    encode_event_type(writer, spec.event_types[index], spec.schema_version);
  }
  const auto &budget = spec.resident_budget;
  writer.integer(budget.maximum_active_regions);
  writer.integer(budget.maximum_active_fronts);
  writer.integer(budget.maximum_active_boundaries);
  writer.integer(budget.maximum_active_sources);
  writer.integer(budget.maximum_observers);
  writer.integer(budget.maximum_active_events);
  writer.integer(budget.maximum_event_duration_ticks);
  if (spec.schema_version == kClimateManifestSchemaVersionV2) {
    writer.integer(budget.maximum_topology_zone_bindings);
    writer.integer(static_cast<std::uint64_t>(spec.topology_binding_count));
    for (std::size_t index = 0; index < spec.topology_binding_count; ++index) {
      encode_topology_binding(writer, spec.topology_bindings[index]);
    }
  }
}

ManifestStatus validate_calendar(const SeasonalCalendar &calendar) noexcept {
  if (calendar.calendar_id == 0 || calendar.season_count > kMaximumSeasons ||
      !unused_entries_are_clean(calendar.seasons, calendar.season_count)) {
    return calendar.season_count > kMaximumSeasons
               ? ManifestStatus::CapacityExceeded
               : ManifestStatus::InvalidCalendar;
  }
  if (calendar.mode == SeasonalMode::Aseasonal) {
    // Aseasonal calendars have no phase origin. Requiring the sole canonical
    // epoch avoids distinct save/replay identities for identical behavior.
    return calendar.epoch_universe_tick == 0 &&
                   calendar.cycle_duration == RationalDuration{0, 1} &&
                   calendar.season_count == 0
               ? ManifestStatus::Valid
               : ManifestStatus::InvalidCalendar;
  }
  if (calendar.mode != SeasonalMode::Cyclic || calendar.season_count == 0 ||
      calendar.cycle_duration.numerator == 0 ||
      calendar.cycle_duration.denominator == 0 ||
      greatest_common_divisor(calendar.cycle_duration.numerator,
                              calendar.cycle_duration.denominator) != 1 ||
      calendar.seasons[0].start_phase_numerator != 0) {
    return ManifestStatus::InvalidCalendar;
  }
  for (std::size_t index = 0; index < calendar.season_count; ++index) {
    const auto &season = calendar.seasons[index];
    if (season.season_id == 0 ||
        season.start_phase_numerator >= calendar.cycle_duration.numerator) {
      return ManifestStatus::InvalidCalendar;
    }
    if (index > 0 &&
        (calendar.seasons[index - 1].start_phase_numerator >=
             season.start_phase_numerator ||
         calendar.seasons[index - 1].season_id >= season.season_id)) {
      return ManifestStatus::EntriesNotStrictlyOrdered;
    }
  }
  return ManifestStatus::Valid;
}

bool has_forcing(const ClimateManifestSpec &spec,
                 std::uint64_t forcing_id) noexcept {
  std::size_t first = 0;
  std::size_t last = spec.forcing_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2;
    if (spec.forcings[middle].forcing_id < forcing_id) {
      first = middle + 1;
    } else {
      last = middle;
    }
  }
  return first < spec.forcing_count &&
         spec.forcings[first].forcing_id == forcing_id;
}

bool has_zone(const ClimateManifestSpec &spec, std::uint64_t zone_id) noexcept {
  std::size_t first = 0;
  std::size_t last = spec.zone_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (spec.zones[middle].zone_id < zone_id) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < spec.zone_count && spec.zones[first].zone_id == zone_id;
}

constexpr bool binding_less(const TopologyZoneBinding &left,
                            const TopologyZoneBinding &right) noexcept {
  const auto left_kind = static_cast<std::uint8_t>(left.target_kind);
  const auto right_kind = static_cast<std::uint8_t>(right.target_kind);
  return left_kind < right_kind ||
         (left_kind == right_kind && left.target_id < right.target_id);
}

const TopologyZoneBinding *find_binding(const ClimateManifestSpec &spec,
                                        TopologyTargetKind kind,
                                        std::uint64_t target_id) noexcept {
  std::size_t first = 0;
  std::size_t last = spec.topology_binding_count;
  const TopologyZoneBinding key{.target_kind = kind, .target_id = target_id};
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (binding_less(spec.topology_bindings[middle], key)) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < spec.topology_binding_count &&
                 spec.topology_bindings[first].target_kind == kind &&
                 spec.topology_bindings[first].target_id == target_id
             ? &spec.topology_bindings[first]
             : nullptr;
}

constexpr TopologyTargetKind
topology_kind_for(EffectTargetScope scope) noexcept {
  switch (scope) {
  case EffectTargetScope::TopologyNode:
    return TopologyTargetKind::Node;
  case EffectTargetScope::TopologyEdge:
    return TopologyTargetKind::Edge;
  case EffectTargetScope::TopologySeam:
    return TopologyTargetKind::Seam;
  case EffectTargetScope::Resource:
    return TopologyTargetKind::Resource;
  default:
    return static_cast<TopologyTargetKind>(0);
  }
}

constexpr bool is_topology_bound_scope(EffectTargetScope scope) noexcept {
  return scope == EffectTargetScope::TopologyNode ||
         scope == EffectTargetScope::TopologyEdge ||
         scope == EffectTargetScope::TopologySeam ||
         scope == EffectTargetScope::Resource;
}

constexpr bool range_valid_for_kind(const EffectDefinition &effect) noexcept {
  switch (effect.kind) {
  case WeatherEffectKind::PortalRisk:
    return effect.minimum_value >= 0 && effect.maximum_value <= 10000;
  case WeatherEffectKind::TraversalFriction:
  case WeatherEffectKind::AudioPropagation:
  case WeatherEffectKind::ResourceAvailability:
  case WeatherEffectKind::CombatModifier:
  case WeatherEffectKind::PresentationDensity:
  case WeatherEffectKind::FountainDemand:
    return effect.minimum_value >= -1000 && effect.maximum_value <= 10000;
  case WeatherEffectKind::VisibilityRange:
  case WeatherEffectKind::AiObservationVisibility:
  case WeatherEffectKind::TopologyRouteCost:
  case WeatherEffectKind::BossWarningLead:
  case WeatherEffectKind::SurvivalDrain:
    return effect.minimum_value >= 0;
  case WeatherEffectKind::MaterialFlux:
  case WeatherEffectKind::TrailLifetime:
  case WeatherEffectKind::FactionRoutePreference:
  case WeatherEffectKind::QuestTiming:
  case WeatherEffectKind::PopulationMigrationPressure:
    return true;
  }
  return false;
}

bool checked_multiply(std::int64_t value, std::uint64_t multiplier,
                      std::int64_t &result) noexcept {
  if (value == 0 || multiplier == 0) {
    result = 0;
    return true;
  }
  if (value > 0) {
    const auto magnitude = static_cast<std::uint64_t>(value);
    if (magnitude >
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) /
            multiplier) {
      return false;
    }
    result = static_cast<std::int64_t>(magnitude * multiplier);
    return true;
  }
  const auto magnitude = UINT64_C(0) - static_cast<std::uint64_t>(value);
  constexpr auto minimum_magnitude = UINT64_C(1) << 63U;
  if (magnitude > minimum_magnitude / multiplier)
    return false;
  const auto product = magnitude * multiplier;
  if (product == minimum_magnitude) {
    result = std::numeric_limits<std::int64_t>::min();
  } else {
    result = -static_cast<std::int64_t>(product);
  }
  return true;
}

bool checked_add(std::int64_t left, std::int64_t right,
                 std::int64_t &result) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right)) {
    return false;
  }
  result = left + right;
  return true;
}

const WeatherEventTypeDefinition *
find_event_type(const ClimateManifest &manifest,
                std::uint64_t type_id) noexcept {
  std::size_t first = 0;
  std::size_t last = manifest.event_type_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2;
    if (manifest.event_types[middle].event_type_id < type_id) {
      first = middle + 1;
    } else {
      last = middle;
    }
  }
  return first < manifest.event_type_count &&
                 manifest.event_types[first].event_type_id == type_id
             ? &manifest.event_types[first]
             : nullptr;
}

bool manifest_has_forcing(const ClimateManifest &manifest,
                          std::uint64_t forcing_id) noexcept {
  std::size_t first = 0;
  std::size_t last = manifest.forcing_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2;
    if (manifest.forcings[middle].forcing_id < forcing_id) {
      first = middle + 1;
    } else {
      last = middle;
    }
  }
  return first < manifest.forcing_count &&
         manifest.forcings[first].forcing_id == forcing_id;
}

bool manifest_has_zone(const ClimateManifest &manifest,
                       std::uint64_t zone_id) noexcept {
  std::size_t first = 0;
  std::size_t last = manifest.zone_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2;
    if (manifest.zones[middle].zone_id < zone_id) {
      first = middle + 1;
    } else {
      last = middle;
    }
  }
  return first < manifest.zone_count &&
         manifest.zones[first].zone_id == zone_id;
}

ManifestStatus validate_spec(const ClimateManifestSpec &spec) noexcept {
  const bool schema_v1 = spec.schema_version == kClimateManifestSchemaVersionV1;
  const bool schema_v2 = spec.schema_version == kClimateManifestSchemaVersionV2;
  if (!schema_v1 && !schema_v2) {
    return ManifestStatus::UnsupportedSchemaVersion;
  }
  if (spec.manifest_id == 0 || spec.generation == 0 || spec.universe_id == 0 ||
      spec.world_id == 0 || spec.world_head == 0 ||
      spec.universe_law_head == 0 || spec.celestial_solution_head == 0 ||
      spec.topology_head == 0 || spec.material_head == 0 ||
      spec.field_head == 0 || spec.weather_grammar_id == 0 ||
      spec.forecast_model_id == 0 || spec.cpu_fallback_id == 0) {
    return ManifestStatus::MissingIdentity;
  }
  if (spec.forcing_count > kMaximumForcings ||
      spec.zone_count > kMaximumClimateZones ||
      spec.event_type_count > kMaximumWeatherEventTypes ||
      spec.topology_binding_count > kMaximumTopologyZoneBindings) {
    return ManifestStatus::CapacityExceeded;
  }
  const auto calendar_status = validate_calendar(spec.calendar);
  if (calendar_status != ManifestStatus::Valid)
    return calendar_status;

  const auto &budget = spec.resident_budget;
  if (budget.maximum_active_regions == 0 || budget.maximum_active_events == 0 ||
      budget.maximum_event_duration_ticks == 0 ||
      budget.maximum_active_regions > kResidentRegionHardLimit ||
      budget.maximum_active_fronts > kResidentFrontHardLimit ||
      budget.maximum_active_boundaries > kResidentBoundaryHardLimit ||
      budget.maximum_active_sources > kResidentSourceHardLimit ||
      budget.maximum_observers > kResidentObserverHardLimit ||
      budget.maximum_active_events > kResidentEventHardLimit ||
      (schema_v1 && budget.maximum_topology_zone_bindings != 0) ||
      (schema_v2 &&
       (budget.maximum_topology_zone_bindings == 0 ||
        budget.maximum_topology_zone_bindings > kMaximumTopologyZoneBindings ||
        spec.topology_binding_count > budget.maximum_topology_zone_bindings))) {
    return ManifestStatus::InvalidResidentBudget;
  }
  if (!unused_entries_are_clean(spec.forcings, spec.forcing_count) ||
      !unused_entries_are_clean(spec.zones, spec.zone_count) ||
      !unused_entries_are_clean(spec.event_types, spec.event_type_count) ||
      !unused_entries_are_clean(spec.topology_bindings,
                                spec.topology_binding_count)) {
    return ManifestStatus::DirtyUnusedEntry;
  }
  if (schema_v1 && spec.topology_binding_count != 0) {
    return ManifestStatus::InvalidTopologyBinding;
  }

  bool has_seasonal_driver = false;
  for (std::size_t index = 0; index < spec.forcing_count; ++index) {
    const auto &forcing = spec.forcings[index];
    if (index > 0 &&
        spec.forcings[index - 1].forcing_id >= forcing.forcing_id) {
      return ManifestStatus::EntriesNotStrictlyOrdered;
    }
    if (!valid_forcing_kind(forcing.kind)) {
      return ManifestStatus::InvalidForcingKind;
    }
    if (forcing.forcing_id == 0 || forcing.source_entity_id == 0 ||
        forcing.driver_head == 0 || forcing.response_field_id == 0 ||
        forcing.unit_id == 0 || forcing.minimum_value > forcing.maximum_value) {
      return ManifestStatus::InvalidForcing;
    }
    if (forcing.law_head != spec.universe_law_head) {
      return ManifestStatus::ClimateLawOverride;
    }
    const bool engineered = forcing.kind == ForcingKind::EngineeredHabitat;
    const bool complete_engineering =
        forcing.controller_entity_id != 0 && forcing.energy_source_id != 0 &&
        forcing.failure_mode_id != 0 && forcing.faction_owner_id != 0;
    const bool empty_engineering =
        forcing.controller_entity_id == 0 && forcing.energy_source_id == 0 &&
        forcing.failure_mode_id == 0 && forcing.faction_owner_id == 0;
    if ((engineered && !complete_engineering) ||
        (!engineered && !empty_engineering)) {
      return ManifestStatus::InvalidForcing;
    }
    has_seasonal_driver = has_seasonal_driver || forcing.seasonal_driver;
  }
  if (spec.calendar.mode == SeasonalMode::Cyclic && !has_seasonal_driver) {
    return ManifestStatus::MissingSeasonalForcing;
  }
  if (spec.calendar.mode == SeasonalMode::Aseasonal && has_seasonal_driver) {
    return ManifestStatus::AseasonalHasSeasonalForcing;
  }

  for (std::size_t index = 0; index < spec.zone_count; ++index) {
    const auto &zone = spec.zones[index];
    if (index > 0 && spec.zones[index - 1].zone_id >= zone.zone_id) {
      return ManifestStatus::EntriesNotStrictlyOrdered;
    }
    if (zone.zone_id == 0 || zone.topology_region_id == 0 ||
        zone.topology_head != spec.topology_head ||
        zone.active_axis_mask == 0 ||
        (zone.active_axis_mask & UINT16_C(0xf000)) != 0 ||
        zone.environmental_media_mask == 0 ||
        (zone.environmental_media_mask & ~kAllEnvironmentalMedia) != 0 ||
        zone.hazard_budget_units == 0) {
      return ManifestStatus::InvalidZone;
    }
  }

  if (schema_v2) {
    for (std::size_t index = 0; index < spec.topology_binding_count; ++index) {
      const auto &binding = spec.topology_bindings[index];
      if (index > 0 &&
          !binding_less(spec.topology_bindings[index - 1], binding)) {
        return ManifestStatus::EntriesNotStrictlyOrdered;
      }
      if (!valid_topology_target_kind(binding.target_kind) ||
          binding.target_id == 0 || binding.zone_id == 0 ||
          !has_zone(spec, binding.zone_id) ||
          (binding.safety_roles & ~kAllTopologySafetyRoles) != 0 ||
          ((binding.safety_roles == 0) != (binding.safety_rule_id == 0)) ||
          ((binding.safety_roles != 0) != binding.preserved_during_weather)) {
        return ManifestStatus::InvalidTopologyBinding;
      }
      const auto expected_head =
          binding.target_kind == TopologyTargetKind::Resource
              ? spec.material_head
              : spec.topology_head;
      if (binding.target_head != expected_head) {
        return ManifestStatus::BindingHeadMismatch;
      }
      const bool shelter =
          (binding.safety_roles &
           static_cast<std::uint8_t>(TopologySafetyRole::Shelter)) != 0;
      const bool route =
          (binding.safety_roles &
           (static_cast<std::uint8_t>(TopologySafetyRole::RequiredRoute) |
            static_cast<std::uint8_t>(TopologySafetyRole::RecoveryRoute))) != 0;
      if ((shelter && binding.target_kind != TopologyTargetKind::Node) ||
          (route && binding.target_kind != TopologyTargetKind::Edge &&
           binding.target_kind != TopologyTargetKind::Seam)) {
        return ManifestStatus::InvalidTopologyBinding;
      }
    }
  }

  for (std::size_t index = 0; index < spec.event_type_count; ++index) {
    const auto &type = spec.event_types[index];
    if (index > 0 &&
        spec.event_types[index - 1].event_type_id >= type.event_type_id) {
      return ManifestStatus::EntriesNotStrictlyOrdered;
    }
    if (!valid_weather_family(type.family)) {
      return ManifestStatus::InvalidWeatherFamily;
    }
    if (type.event_type_id == 0 || !valid_severity(type.severity) ||
        type.cause_forcing_id == 0 || type.minimum_warning_lead_ticks == 0 ||
        type.shelter_rule_id == 0 || type.counterplay_rule_id == 0 ||
        type.recovery_route_rule_id == 0 || type.effect_count == 0 ||
        type.effect_count > kMaximumEffectsPerEvent || type.cue_count == 0 ||
        type.cue_count > kMaximumCuesPerEvent) {
      return type.effect_count > kMaximumEffectsPerEvent ||
                     type.cue_count > kMaximumCuesPerEvent
                 ? ManifestStatus::CapacityExceeded
                 : ManifestStatus::InvalidEventType;
    }
    if (!has_forcing(spec, type.cause_forcing_id)) {
      return ManifestStatus::UnknownForcingReference;
    }
    if (schema_v1 && !v1_event_extension_is_clean(type)) {
      return ManifestStatus::InvalidEventType;
    }
    if (schema_v2 &&
        (type.zone_id == 0 || !has_zone(spec, type.zone_id) ||
         type.required_route_rule_id == 0 ||
         !valid_topology_target_kind(type.required_route_target_kind) ||
         type.required_route_target_id == 0 ||
         !valid_topology_target_kind(type.shelter_target_kind) ||
         type.shelter_target_id == 0 ||
         !valid_topology_target_kind(type.recovery_route_target_kind) ||
         type.recovery_route_target_id == 0)) {
      return ManifestStatus::MissingSafetyMetadata;
    }
    if (schema_v2) {
      const auto *required = find_binding(spec, type.required_route_target_kind,
                                          type.required_route_target_id);
      const auto *shelter =
          find_binding(spec, type.shelter_target_kind, type.shelter_target_id);
      const auto *recovery = find_binding(spec, type.recovery_route_target_kind,
                                          type.recovery_route_target_id);
      const auto has_role = [](const TopologyZoneBinding *binding,
                               std::uint64_t zone_id, std::uint64_t rule_id,
                               TopologySafetyRole role) noexcept {
        return binding != nullptr && binding->zone_id == zone_id &&
               binding->safety_rule_id == rule_id &&
               (binding->safety_roles & static_cast<std::uint8_t>(role)) != 0;
      };
      if (!has_role(required, type.zone_id, type.required_route_rule_id,
                    TopologySafetyRole::RequiredRoute) ||
          !has_role(shelter, type.zone_id, type.shelter_rule_id,
                    TopologySafetyRole::Shelter) ||
          !has_role(recovery, type.zone_id, type.recovery_route_rule_id,
                    TopologySafetyRole::RecoveryRoute)) {
        return ManifestStatus::MissingSafetyMetadata;
      }
    }
    if (!unused_entries_are_clean(type.effects, type.effect_count) ||
        !unused_entries_are_clean(type.cues, type.cue_count)) {
      return ManifestStatus::DirtyUnusedEntry;
    }
    bool has_mechanical_effect = false;
    for (std::size_t effect_index = 0; effect_index < type.effect_count;
         ++effect_index) {
      const auto &effect = type.effects[effect_index];
      if (!valid_effect_kind(effect.kind) || effect.unit_id == 0 ||
          effect.minimum_value > effect.maximum_value ||
          (effect.kind != WeatherEffectKind::PresentationDensity &&
           !effect.disclosed_to_player)) {
        return ManifestStatus::InvalidEffect;
      }
      if (schema_v1) {
        if (!v1_effect_extension_is_clean(effect)) {
          return ManifestStatus::InvalidEffect;
        }
        if (effect_index > 0 &&
            static_cast<std::uint8_t>(type.effects[effect_index - 1].kind) >=
                static_cast<std::uint8_t>(effect.kind)) {
          return ManifestStatus::EntriesNotStrictlyOrdered;
        }
      } else {
        if (effect.unit_id !=
            static_cast<std::uint64_t>(unit_for(effect.kind))) {
          return ManifestStatus::InvalidEffectUnit;
        }
        if (!valid_target_scope(effect.target_scope) || effect.target_id == 0 ||
            !target_allowed(effect.kind, effect.target_scope) ||
            (effect.target_scope == EffectTargetScope::Zone &&
             effect.target_id != type.zone_id)) {
          return ManifestStatus::InvalidEffectTarget;
        }
        if (!valid_combination_law(effect.combination_law)) {
          return ManifestStatus::InvalidCombinationLaw;
        }
        if (!range_valid_for_kind(effect) ||
            effect.aggregate_minimum_value > effect.minimum_value ||
            effect.aggregate_maximum_value < effect.maximum_value ||
            effect.aggregate_minimum_value > effect.aggregate_maximum_value) {
          return ManifestStatus::InvalidAggregateBounds;
        }
        if (effect.combination_law == EffectCombinationLaw::AddChecked) {
          std::int64_t minimum_total = 0;
          std::int64_t maximum_total = 0;
          if (!checked_multiply(effect.minimum_value,
                                budget.maximum_active_events, minimum_total) ||
              !checked_multiply(effect.maximum_value,
                                budget.maximum_active_events, maximum_total) ||
              minimum_total < effect.aggregate_minimum_value ||
              maximum_total > effect.aggregate_maximum_value) {
            return ManifestStatus::InvalidAggregateBounds;
          }
        }
        if (is_topology_bound_scope(effect.target_scope)) {
          const auto *binding = find_binding(
              spec, topology_kind_for(effect.target_scope), effect.target_id);
          if (binding == nullptr || binding->zone_id != type.zone_id) {
            return ManifestStatus::MissingTopologyBinding;
          }
        }
        if (effect_index > 0) {
          const auto &prior = type.effects[effect_index - 1];
          const auto prior_kind = static_cast<std::uint8_t>(prior.kind);
          const auto current_kind = static_cast<std::uint8_t>(effect.kind);
          const auto prior_scope =
              static_cast<std::uint8_t>(prior.target_scope);
          const auto current_scope =
              static_cast<std::uint8_t>(effect.target_scope);
          if (prior_kind > current_kind ||
              (prior_kind == current_kind && prior_scope > current_scope) ||
              (prior_kind == current_kind && prior_scope == current_scope &&
               prior.target_id >= effect.target_id)) {
            return ManifestStatus::EntriesNotStrictlyOrdered;
          }
        }
      }
      has_mechanical_effect =
          has_mechanical_effect ||
          effect.kind != WeatherEffectKind::PresentationDensity;
    }
    if (!has_mechanical_effect)
      return ManifestStatus::CosmeticOnlyEvent;

    bool has_spatial = false;
    bool has_text = false;
    bool has_nonvisual = false;
    for (std::size_t cue_index = 0; cue_index < type.cue_count; ++cue_index) {
      const auto &cue = type.cues[cue_index];
      if (!valid_cue_kind(cue.kind) || cue.cue_id == 0) {
        return ManifestStatus::MissingAccessibilityEquivalent;
      }
      if (cue_index > 0 &&
          static_cast<std::uint8_t>(type.cues[cue_index - 1].kind) >=
              static_cast<std::uint8_t>(cue.kind)) {
        return ManifestStatus::EntriesNotStrictlyOrdered;
      }
      has_spatial = has_spatial || cue.kind == AccessibilityCueKind::Shape ||
                    cue.kind == AccessibilityCueKind::Pattern ||
                    cue.kind == AccessibilityCueKind::Direction;
      has_text = has_text || cue.kind == AccessibilityCueKind::Text;
      has_nonvisual = has_nonvisual ||
                      cue.kind == AccessibilityCueKind::Audio ||
                      cue.kind == AccessibilityCueKind::Haptic;
    }
    if (!has_spatial || !has_text || !has_nonvisual) {
      return ManifestStatus::MissingAccessibilityEquivalent;
    }
  }
  return ManifestStatus::Valid;
}

std::uint64_t add_mod(std::uint64_t left, std::uint64_t right,
                      std::uint64_t modulus) noexcept {
  // Both operands are below modulus. This form cannot overflow.
  return left >= modulus - right ? left - (modulus - right) : left + right;
}

std::uint64_t multiply_mod(std::uint64_t value, std::uint64_t multiplier,
                           std::uint64_t modulus) noexcept {
  value %= modulus;
  std::uint64_t result = 0;
  while (multiplier != 0) {
    if ((multiplier & UINT64_C(1)) != 0) {
      result = add_mod(result, value, modulus);
    }
    multiplier >>= 1U;
    if (multiplier != 0)
      value = add_mod(value, value, modulus);
  }
  return result;
}

} // namespace

ClimateManifest::ClimateManifest(const ClimateManifestSpec &spec,
                                 std::uint64_t digest) noexcept
    : schema_version(spec.schema_version), manifest_id(spec.manifest_id),
      generation(spec.generation), universe_id(spec.universe_id),
      world_id(spec.world_id), world_head(spec.world_head),
      universe_law_head(spec.universe_law_head),
      celestial_solution_head(spec.celestial_solution_head),
      topology_head(spec.topology_head), material_head(spec.material_head),
      field_head(spec.field_head), weather_grammar_id(spec.weather_grammar_id),
      forecast_model_id(spec.forecast_model_id),
      cpu_fallback_id(spec.cpu_fallback_id), calendar(spec.calendar),
      forcing_count(spec.forcing_count), forcings(spec.forcings),
      zone_count(spec.zone_count), zones(spec.zones),
      event_type_count(spec.event_type_count), event_types(spec.event_types),
      topology_binding_count(spec.topology_binding_count),
      topology_bindings(spec.topology_bindings),
      resident_budget(spec.resident_budget), canonical_digest(digest) {}

ClimateManifestBuild
make_climate_manifest(const ClimateManifestSpec &spec) noexcept {
  ClimateManifestBuild result{};
  result.status = validate_spec(spec);
  if (result.status != ManifestStatus::Valid)
    return result;

  CanonicalManifestEncoding encoding{};
  ByteWriter writer(encoding.bytes);
  encode_manifest_contract(writer, spec);
  if (writer.overflowed()) {
    result.status = ManifestStatus::CapacityExceeded;
    return result;
  }
  encoding.size = writer.size();
  const auto digest = digest_bytes(
      std::span<const std::byte>(encoding.bytes.data(), encoding.size));
  ClimateManifest manifest(spec, digest);
  result.manifest.emplace(std::move(manifest));
  return result;
}

EffectCombinationStatus
combine_effect_value(std::uint32_t manifest_schema_version,
                     const EffectDefinition &definition, std::int64_t current,
                     std::int64_t incoming, std::int64_t &combined) noexcept {
  if (manifest_schema_version != kClimateManifestSchemaVersionV2) {
    return EffectCombinationStatus::UnsupportedSchema;
  }
  if (!valid_effect_kind(definition.kind) ||
      definition.unit_id !=
          static_cast<std::uint64_t>(unit_for(definition.kind)) ||
      !valid_target_scope(definition.target_scope) ||
      !target_allowed(definition.kind, definition.target_scope) ||
      definition.target_id == 0 ||
      !valid_combination_law(definition.combination_law) ||
      definition.minimum_value > definition.maximum_value ||
      definition.aggregate_minimum_value > definition.minimum_value ||
      definition.aggregate_maximum_value < definition.maximum_value ||
      definition.aggregate_minimum_value > definition.aggregate_maximum_value ||
      !range_valid_for_kind(definition)) {
    return EffectCombinationStatus::InvalidDefinition;
  }
  if (incoming < definition.minimum_value ||
      incoming > definition.maximum_value) {
    return EffectCombinationStatus::IncomingOutOfRange;
  }
  if (current < definition.aggregate_minimum_value ||
      current > definition.aggregate_maximum_value) {
    return EffectCombinationStatus::CurrentOutOfRange;
  }
  std::int64_t candidate = 0;
  switch (definition.combination_law) {
  case EffectCombinationLaw::AddChecked:
    if (!checked_add(current, incoming, candidate)) {
      return EffectCombinationStatus::ArithmeticOverflow;
    }
    break;
  case EffectCombinationLaw::Minimum:
    candidate = current < incoming ? current : incoming;
    break;
  case EffectCombinationLaw::Maximum:
    candidate = current > incoming ? current : incoming;
    break;
  }
  if (candidate < definition.aggregate_minimum_value ||
      candidate > definition.aggregate_maximum_value) {
    return EffectCombinationStatus::AggregateOutOfRange;
  }
  combined = candidate;
  return EffectCombinationStatus::Combined;
}

const TopologyZoneBinding *
find_topology_zone_binding(const ClimateManifest &manifest,
                           TopologyTargetKind kind,
                           std::uint64_t target_id) noexcept {
  if (manifest.schema_version != kClimateManifestSchemaVersionV2 ||
      !valid_topology_target_kind(kind) || target_id == 0) {
    return nullptr;
  }
  std::size_t first = 0;
  std::size_t last = manifest.topology_binding_count;
  const TopologyZoneBinding key{.target_kind = kind, .target_id = target_id};
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (binding_less(manifest.topology_bindings[middle], key)) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < manifest.topology_binding_count &&
                 manifest.topology_bindings[first].target_kind == kind &&
                 manifest.topology_bindings[first].target_id == target_id
             ? &manifest.topology_bindings[first]
             : nullptr;
}

CanonicalManifestEncoding
encode_manifest_canonical(const ClimateManifest &manifest) noexcept {
  CanonicalManifestEncoding encoding{};
  ByteWriter writer(encoding.bytes);
  encode_manifest_contract(writer, manifest);
  encoding.size = writer.overflowed() ? 0 : writer.size();
  return encoding;
}

ContextStatus
validate_climate_context(const ClimateManifest &manifest,
                         const ClimateApplicationContext &context) noexcept {
  const auto encoding = encode_manifest_canonical(manifest);
  if (encoding.size == 0 ||
      digest_bytes(std::span<const std::byte>(
          encoding.bytes.data(), encoding.size)) != manifest.canonical_digest) {
    return ContextStatus::DigestMismatch;
  }
  if (context.universe_id != manifest.universe_id) {
    return ContextStatus::ForeignUniverse;
  }
  if (context.world_id != manifest.world_id)
    return ContextStatus::ForeignWorld;
  if (context.world_head != manifest.world_head) {
    return ContextStatus::StaleWorldHead;
  }
  if (context.universe_law_head != manifest.universe_law_head) {
    return ContextStatus::LawHeadMismatch;
  }
  if (context.celestial_solution_head != manifest.celestial_solution_head) {
    return ContextStatus::StaleCelestialSolution;
  }
  if (context.topology_head != manifest.topology_head) {
    return ContextStatus::StaleTopology;
  }
  if (context.material_head != manifest.material_head) {
    return ContextStatus::StaleMaterial;
  }
  if (context.field_head != manifest.field_head)
    return ContextStatus::StaleField;
  return ContextStatus::Valid;
}

SeasonPhase season_phase_at(const ClimateManifest &manifest,
                            std::uint64_t universe_tick) noexcept {
  const auto &calendar = manifest.calendar;
  if (calendar.mode == SeasonalMode::Aseasonal)
    return {};

  const bool before_epoch = universe_tick < calendar.epoch_universe_tick;
  const std::uint64_t elapsed =
      before_epoch ? calendar.epoch_universe_tick - universe_tick
                   : universe_tick - calendar.epoch_universe_tick;
  std::uint64_t phase =
      multiply_mod(elapsed, calendar.cycle_duration.denominator,
                   calendar.cycle_duration.numerator);
  if (before_epoch && phase != 0) {
    phase = calendar.cycle_duration.numerator - phase;
  }

  std::size_t season_index = 0;
  for (std::size_t index = 1; index < calendar.season_count; ++index) {
    if (calendar.seasons[index].start_phase_numerator > phase)
      break;
    season_index = index;
  }
  const std::size_t next_index = (season_index + 1) % calendar.season_count;
  return SeasonPhase{
      .status = SeasonPhaseStatus::Cyclic,
      .season_id = calendar.seasons[season_index].season_id,
      .phase_numerator = phase,
      .phase_denominator = calendar.cycle_duration.numerator,
      .next_season_id = calendar.seasons[next_index].season_id,
      .next_transition_phase_numerator =
          next_index == 0 ? calendar.cycle_duration.numerator
                          : calendar.seasons[next_index].start_phase_numerator,
  };
}

WeatherEventStatus
validate_weather_event(const ClimateManifest &manifest,
                       const ClimateApplicationContext &context,
                       const WeatherEvent &event) noexcept {
  if (validate_climate_context(manifest, context) != ContextStatus::Valid) {
    return WeatherEventStatus::InvalidClimateContext;
  }
  if (event.event_id == 0 || event.event_type_id == 0 ||
      event.cause_forcing_id == 0 || event.zone_id == 0) {
    return WeatherEventStatus::MissingIdentity;
  }
  if (event.manifest_id != manifest.manifest_id ||
      event.manifest_generation != manifest.generation ||
      event.manifest_digest != manifest.canonical_digest ||
      event.manifest_schema_version != manifest.schema_version) {
    return WeatherEventStatus::ForeignManifest;
  }
  if (event.universe_id != manifest.universe_id) {
    return WeatherEventStatus::ForeignUniverse;
  }
  if (event.world_id != manifest.world_id)
    return WeatherEventStatus::ForeignWorld;
  if (event.world_head != manifest.world_head) {
    return WeatherEventStatus::StaleWorldHead;
  }
  if (event.law_head != manifest.universe_law_head) {
    return WeatherEventStatus::LawHeadMismatch;
  }
  if (event.topology_head != manifest.topology_head) {
    return WeatherEventStatus::StaleTopology;
  }

  const auto *type = find_event_type(manifest, event.event_type_id);
  if (type == nullptr)
    return WeatherEventStatus::UnknownEventType;
  if (event.cause_forcing_id != type->cause_forcing_id ||
      !manifest_has_forcing(manifest, event.cause_forcing_id)) {
    return WeatherEventStatus::UnknownForcing;
  }
  if (!manifest_has_zone(manifest, event.zone_id)) {
    return WeatherEventStatus::UnknownZone;
  }
  if (manifest.schema_version == kClimateManifestSchemaVersionV2 &&
      event.zone_id != type->zone_id) {
    return WeatherEventStatus::UnknownZone;
  }
  const auto phase = season_phase_at(manifest, event.start_universe_tick);
  if ((phase.status == SeasonPhaseStatus::Aseasonal && event.season_id != 0) ||
      (phase.status == SeasonPhaseStatus::Cyclic &&
       event.season_id != phase.season_id)) {
    return WeatherEventStatus::SeasonMismatch;
  }

  const auto &forecast = event.forecast;
  if (forecast.model_id != manifest.forecast_model_id ||
      forecast.confidence_basis_points == 0 ||
      forecast.confidence_basis_points > 10000 ||
      forecast.issued_universe_tick > forecast.earliest_start_tick ||
      forecast.earliest_start_tick > forecast.latest_start_tick ||
      event.start_universe_tick < forecast.earliest_start_tick ||
      event.start_universe_tick > forecast.latest_start_tick) {
    return WeatherEventStatus::InvalidForecast;
  }
  if (event.start_universe_tick < forecast.issued_universe_tick ||
      event.start_universe_tick - forecast.issued_universe_tick <
          type->minimum_warning_lead_ticks) {
    return WeatherEventStatus::InsufficientWarning;
  }
  if (event.end_universe_tick <= event.start_universe_tick) {
    return WeatherEventStatus::InvalidInterval;
  }
  const auto duration = event.end_universe_tick - event.start_universe_tick;
  if (event.end_universe_tick == std::numeric_limits<std::uint64_t>::max() ||
      duration > manifest.resident_budget.maximum_event_duration_ticks) {
    return WeatherEventStatus::UnboundedEvent;
  }
  if (event.update_cadence_ticks == 0 ||
      event.update_cadence_ticks > duration) {
    return WeatherEventStatus::InvalidCadence;
  }
  if (event.effect_count != type->effect_count ||
      event.effect_count > kMaximumEffectsPerEvent ||
      !unused_entries_are_clean(event.effects, event.effect_count)) {
    return WeatherEventStatus::InvalidEffects;
  }
  for (std::size_t index = 0; index < event.effect_count; ++index) {
    const auto &value = event.effects[index];
    const auto &definition = type->effects[index];
    if (value.kind != definition.kind || value.unit_id != definition.unit_id ||
        value.value < definition.minimum_value ||
        value.value > definition.maximum_value) {
      return WeatherEventStatus::InvalidEffects;
    }
  }
  return WeatherEventStatus::Valid;
}

WeatherBatchValidation
validate_weather_event_batch(const ClimateManifest &manifest,
                             const ClimateApplicationContext &context,
                             std::span<const WeatherEvent> events) noexcept {
  WeatherBatchValidation result{};
  if (events.size() > manifest.resident_budget.maximum_active_events ||
      events.size() > kResidentEventHardLimit) {
    result.status = WeatherEventStatus::CapacityExceeded;
    return result;
  }
  std::uint64_t previous_id = 0;
  for (const auto &event : events) {
    ++result.examined_events;
    if (event.event_id <= previous_id) {
      result.status = WeatherEventStatus::EventsNotStrictlyOrdered;
      return result;
    }
    result.status = validate_weather_event(manifest, context, event);
    if (result.status != WeatherEventStatus::Valid)
      return result;
    result.examined_effects += event.effect_count;
    previous_id = event.event_id;
  }
  return result;
}

CanonicalEventEncoding
encode_weather_event_canonical(const WeatherEvent &event) noexcept {
  CanonicalEventEncoding encoding{};
  if (event.manifest_schema_version != kClimateManifestSchemaVersionV1 &&
      event.manifest_schema_version != kClimateManifestSchemaVersionV2) {
    return encoding;
  }
  ByteWriter writer(encoding.bytes);
  writer.integer(event.event_id);
  writer.integer(event.manifest_id);
  writer.integer(event.manifest_generation);
  writer.integer(event.manifest_digest);
  writer.integer(event.universe_id);
  writer.integer(event.world_id);
  writer.integer(event.world_head);
  writer.integer(event.law_head);
  writer.integer(event.topology_head);
  writer.integer(event.event_type_id);
  writer.integer(event.cause_forcing_id);
  writer.integer(event.season_id);
  writer.integer(event.zone_id);
  writer.integer(event.start_universe_tick);
  writer.integer(event.end_universe_tick);
  writer.integer(event.update_cadence_ticks);
  writer.integer(event.forecast.model_id);
  writer.integer(event.forecast.issued_universe_tick);
  writer.integer(event.forecast.earliest_start_tick);
  writer.integer(event.forecast.latest_start_tick);
  writer.integer(event.forecast.confidence_basis_points);
  writer.integer(static_cast<std::uint64_t>(event.effect_count));
  for (std::size_t index = 0; index < event.effect_count; ++index) {
    writer.integer(event.effects[index].kind);
    writer.integer(event.effects[index].unit_id);
    writer.integer(event.effects[index].value);
  }
  if (event.manifest_schema_version == kClimateManifestSchemaVersionV2) {
    writer.integer(event.manifest_schema_version);
  }
  encoding.size = writer.overflowed() ? 0 : writer.size();
  return encoding;
}

std::uint64_t compute_weather_event_digest(const WeatherEvent &event) noexcept {
  const auto encoding = encode_weather_event_canonical(event);
  return encoding.size == 0 ? 0
                            : digest_bytes(std::span<const std::byte>(
                                  encoding.bytes.data(), encoding.size));
}

bool manifests_exactly_equal(const ClimateManifest &left,
                             const ClimateManifest &right) noexcept {
  if (left.canonical_digest != right.canonical_digest)
    return false;
  const auto left_bytes = encode_manifest_canonical(left);
  const auto right_bytes = encode_manifest_canonical(right);
  if (left_bytes.size == 0 || left_bytes.size != right_bytes.size)
    return false;
  for (std::size_t index = 0; index < left_bytes.size; ++index) {
    if (left_bytes.bytes[index] != right_bytes.bytes[index])
      return false;
  }
  return true;
}

} // namespace latticewake::universe::climate
