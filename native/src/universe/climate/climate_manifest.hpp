#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace latticewake::universe::climate {

constexpr std::uint32_t kClimateManifestSchemaVersionV1 = 1;
constexpr std::uint32_t kClimateManifestSchemaVersionV2 = 2;
// Existing CLM-002 callers intentionally remain on v1 until their proposal
// interface is upgraded. Operational gameplay bindings are never inferred for
// a v1 manifest: a producer must opt in to v2 explicitly.
constexpr std::uint32_t kClimateManifestSchemaVersion =
    kClimateManifestSchemaVersionV1;

// These are resident metadata limits for one admitted manifest. They are not
// coordinate-volume limits and must not be multiplied across 4D-12D axes.
constexpr std::size_t kMaximumSeasons = 8;
constexpr std::size_t kMaximumForcings = 16;
constexpr std::size_t kMaximumClimateZones = 32;
constexpr std::size_t kMaximumWeatherEventTypes = 32;
constexpr std::size_t kMaximumEffectsPerEvent = 12;
constexpr std::size_t kMaximumCuesPerEvent = 8;
constexpr std::size_t kMaximumTopologyZoneBindings = 256;
constexpr std::size_t kMaximumCanonicalManifestBytes = 65536;
constexpr std::size_t kMaximumCanonicalEventBytes = 1024;

constexpr std::uint32_t kResidentRegionHardLimit = 4096;
constexpr std::uint32_t kResidentFrontHardLimit = 4096;
constexpr std::uint32_t kResidentBoundaryHardLimit = 8192;
constexpr std::uint32_t kResidentSourceHardLimit = 4096;
constexpr std::uint32_t kResidentObserverHardLimit = 1024;
constexpr std::uint32_t kResidentEventHardLimit = 1024;

enum class SeasonalMode : std::uint8_t { Aseasonal = 1, Cyclic = 2 };

struct SeasonDefinition {
  std::uint64_t season_id = 0;
  // Exact position in [0, cycle_duration.numerator). Definitions are ordered
  // by this value and the first season begins at zero.
  std::uint64_t start_phase_numerator = 0;

  friend constexpr bool operator==(const SeasonDefinition &,
                                   const SeasonDefinition &) = default;
};

struct RationalDuration {
  std::uint64_t numerator = 0;
  std::uint64_t denominator = 0;

  friend constexpr bool operator==(const RationalDuration &,
                                   const RationalDuration &) = default;
};

struct SeasonalCalendar {
  std::uint64_t calendar_id = 0;
  SeasonalMode mode = SeasonalMode::Aseasonal;
  // Cyclic phase origin in canonical Universe ticks. Aseasonal calendars have
  // no origin and must use zero to prevent semantically aliased identities.
  std::uint64_t epoch_universe_tick = 0;
  // Cycle duration measured in exact Universe ticks. A cyclic calendar uses a
  // reduced positive rational; an aseasonal calendar canonically uses 0/1.
  RationalDuration cycle_duration{0, 1};
  std::size_t season_count = 0;
  std::array<SeasonDefinition, kMaximumSeasons> seasons{};

  friend constexpr bool operator==(const SeasonalCalendar &,
                                   const SeasonalCalendar &) = default;
};

enum class ForcingKind : std::uint8_t {
  CelestialIllumination = 1,
  OrbitalGeometry,
  AxialOrFrameOrientation,
  Tidal,
  MaterialOrFieldResponse,
  EngineeredHabitat,
  LocalWeatherSource,
};

struct ForcingDefinition {
  std::uint64_t forcing_id = 0;
  ForcingKind kind = ForcingKind::LocalWeatherSource;
  std::uint64_t source_entity_id = 0;
  std::uint64_t driver_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t response_field_id = 0;
  std::uint64_t unit_id = 0;
  std::int64_t minimum_value = 0;
  std::int64_t maximum_value = 0;
  bool seasonal_driver = false;

  // Required only for EngineeredHabitat; otherwise all four are zero. This
  // prevents a controller or its failure behavior from becoming presentation
  // state outside the canonical world contract.
  std::uint64_t controller_entity_id = 0;
  std::uint64_t energy_source_id = 0;
  std::uint64_t failure_mode_id = 0;
  std::uint64_t faction_owner_id = 0;

  friend constexpr bool operator==(const ForcingDefinition &,
                                   const ForcingDefinition &) = default;
};

enum class EnvironmentalMedium : std::uint32_t {
  Atmosphere = 1U << 0U,
  Ocean = 1U << 1U,
  VolatileField = 1U << 2U,
  EngineeredHabitat = 1U << 3U,
  PorousMaterial = 1U << 4U,
};

constexpr std::uint32_t kAllEnvironmentalMedia =
    static_cast<std::uint32_t>(EnvironmentalMedium::Atmosphere) |
    static_cast<std::uint32_t>(EnvironmentalMedium::Ocean) |
    static_cast<std::uint32_t>(EnvironmentalMedium::VolatileField) |
    static_cast<std::uint32_t>(EnvironmentalMedium::EngineeredHabitat) |
    static_cast<std::uint32_t>(EnvironmentalMedium::PorousMaterial);

struct ClimateZone {
  std::uint64_t zone_id = 0;
  // Stable sparse topology region; never an implied dense hypervolume.
  std::uint64_t topology_region_id = 0;
  std::uint64_t topology_head = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint32_t environmental_media_mask = 0;
  std::uint64_t hazard_budget_units = 0;

  friend constexpr bool operator==(const ClimateZone &,
                                   const ClimateZone &) = default;
};

enum class WeatherFamily : std::uint8_t {
  Wind = 1,
  Precipitation,
  Fog,
  Dust,
  Ash,
  ElectricalStorm,
  SpectralStorm,
  PressureEvent,
  ThermalFront,
  RadiationLikeHazard,
  TidalFlooding,
  SporeBloom,
  EchoBloom,
  EngineeredFountainWeather,
};

enum class WeatherEffectKind : std::uint8_t {
  TopologyRouteCost = 1,
  TraversalFriction,
  VisibilityRange,
  AudioPropagation,
  MaterialFlux,
  ResourceAvailability,
  CombatModifier,
  AiObservationVisibility,
  PortalRisk,
  PresentationDensity,
  TrailLifetime,
  FountainDemand,
  BossWarningLead,
  FactionRoutePreference,
  QuestTiming,
  SurvivalDrain,
  PopulationMigrationPressure,
};

// V2 unit identities are closed and stable. V1 retains its opaque nonzero
// unit IDs for byte-compatible playback, but a v2 producer must use exactly
// the unit prescribed for its effect kind.
enum class EffectUnit : std::uint64_t {
  RouteCostUnits = 1,
  PermilleDelta,
  DistanceMilliunits,
  PropagationPermilleDelta,
  MaterialUnits,
  ResourcePermilleDelta,
  CombatPermilleDelta,
  ObservationDistanceMilliunits,
  RiskBasisPoints,
  PresentationPermilleDelta,
  UniverseTickDelta,
  DemandPermilleDelta,
  PressureUnits,
  ResourceMilliunitsPerTick,
};

enum class EffectTargetScope : std::uint8_t {
  Zone = 1,
  TopologyNode,
  TopologyEdge,
  TopologySeam,
  Resource,
  ActorPopulation,
  Faction,
  Quest,
  Boss,
};

enum class EffectCombinationLaw : std::uint8_t {
  AddChecked = 1,
  Minimum,
  Maximum,
};

struct EffectDefinition {
  WeatherEffectKind kind = WeatherEffectKind::PresentationDensity;
  std::uint64_t unit_id = 0;
  std::int64_t minimum_value = 0;
  std::int64_t maximum_value = 0;
  // A mechanical effect cannot be hidden from bounded player instruments.
  bool disclosed_to_player = false;
  // V2-only operational binding. V1 requires these fields to remain their
  // zero/default representation and preserves the original canonical bytes.
  EffectTargetScope target_scope = static_cast<EffectTargetScope>(0);
  EffectCombinationLaw combination_law = static_cast<EffectCombinationLaw>(0);
  std::uint64_t target_id = 0;
  std::int64_t aggregate_minimum_value = 0;
  std::int64_t aggregate_maximum_value = 0;

  friend constexpr bool operator==(const EffectDefinition &,
                                   const EffectDefinition &) = default;
};

enum class AccessibilityCueKind : std::uint8_t {
  Shape = 1,
  Pattern,
  Text,
  Direction,
  Audio,
  Haptic,
  Color,
};

struct AccessibilityCue {
  AccessibilityCueKind kind = AccessibilityCueKind::Color;
  std::uint64_t cue_id = 0;

  friend constexpr bool operator==(const AccessibilityCue &,
                                   const AccessibilityCue &) = default;
};

enum class HazardSeverity : std::uint8_t { Advisory = 1, Harmful, Lethal };

enum class TopologyTargetKind : std::uint8_t {
  Node = 1,
  Edge,
  Seam,
  Resource,
};

struct WeatherEventTypeDefinition {
  std::uint64_t event_type_id = 0;
  WeatherFamily family = WeatherFamily::Wind;
  HazardSeverity severity = HazardSeverity::Advisory;
  std::uint64_t cause_forcing_id = 0;
  std::uint64_t minimum_warning_lead_ticks = 0;
  std::uint64_t shelter_rule_id = 0;
  std::uint64_t counterplay_rule_id = 0;
  std::uint64_t recovery_route_rule_id = 0;
  std::size_t effect_count = 0;
  std::array<EffectDefinition, kMaximumEffectsPerEvent> effects{};
  std::size_t cue_count = 0;
  std::array<AccessibilityCue, kMaximumCuesPerEvent> cues{};
  // V2 events are admitted only in this declared sparse zone. V1 uses zero
  // and retains its historical any-admitted-zone behavior.
  std::uint64_t zone_id = 0;
  std::uint64_t required_route_rule_id = 0;
  TopologyTargetKind required_route_target_kind =
      static_cast<TopologyTargetKind>(0);
  std::uint64_t required_route_target_id = 0;
  TopologyTargetKind shelter_target_kind = static_cast<TopologyTargetKind>(0);
  std::uint64_t shelter_target_id = 0;
  TopologyTargetKind recovery_route_target_kind =
      static_cast<TopologyTargetKind>(0);
  std::uint64_t recovery_route_target_id = 0;

  friend constexpr bool
  operator==(const WeatherEventTypeDefinition &,
             const WeatherEventTypeDefinition &) = default;
};

enum class TopologySafetyRole : std::uint8_t {
  RequiredRoute = 1U << 0U,
  Shelter = 1U << 1U,
  RecoveryRoute = 1U << 2U,
};

constexpr std::uint8_t kAllTopologySafetyRoles =
    static_cast<std::uint8_t>(TopologySafetyRole::RequiredRoute) |
    static_cast<std::uint8_t>(TopologySafetyRole::Shelter) |
    static_cast<std::uint8_t>(TopologySafetyRole::RecoveryRoute);

// A sparse binding names only a gameplay-relevant topology or resource
// identity. It does not enumerate a zone's coordinate volume. Node/edge/seam
// entries pin topology_head; resource entries pin material_head.
struct TopologyZoneBinding {
  TopologyTargetKind target_kind = static_cast<TopologyTargetKind>(0);
  std::uint64_t target_id = 0;
  std::uint64_t target_head = 0;
  std::uint64_t zone_id = 0;
  std::uint64_t safety_rule_id = 0;
  std::uint8_t safety_roles = 0;
  // Required-route, shelter, and recovery identities remain available during
  // the event. Climate may alter cost/risk but cannot delete their topology.
  bool preserved_during_weather = false;

  friend constexpr bool operator==(const TopologyZoneBinding &,
                                   const TopologyZoneBinding &) = default;
};

struct ClimateResidentBudget {
  std::uint32_t maximum_active_regions = 0;
  std::uint32_t maximum_active_fronts = 0;
  std::uint32_t maximum_active_boundaries = 0;
  std::uint32_t maximum_active_sources = 0;
  std::uint32_t maximum_observers = 0;
  std::uint32_t maximum_active_events = 0;
  std::uint64_t maximum_event_duration_ticks = 0;
  // V2 only. This is a resident sparse-metadata bound, not a world-volume cap.
  std::uint32_t maximum_topology_zone_bindings = 0;

  friend constexpr bool operator==(const ClimateResidentBudget &,
                                   const ClimateResidentBudget &) = default;
};

struct ClimateManifestSpec {
  std::uint32_t schema_version = kClimateManifestSchemaVersion;
  std::uint64_t manifest_id = 0;
  std::uint64_t generation = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t world_head = 0;
  std::uint64_t universe_law_head = 0;
  std::uint64_t celestial_solution_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t material_head = 0;
  std::uint64_t field_head = 0;
  std::uint64_t weather_grammar_id = 0;
  std::uint64_t forecast_model_id = 0;
  std::uint64_t cpu_fallback_id = 0;
  SeasonalCalendar calendar{};
  std::size_t forcing_count = 0;
  std::array<ForcingDefinition, kMaximumForcings> forcings{};
  std::size_t zone_count = 0;
  std::array<ClimateZone, kMaximumClimateZones> zones{};
  std::size_t event_type_count = 0;
  std::array<WeatherEventTypeDefinition, kMaximumWeatherEventTypes>
      event_types{};
  std::size_t topology_binding_count = 0;
  std::array<TopologyZoneBinding, kMaximumTopologyZoneBindings>
      topology_bindings{};
  ClimateResidentBudget resident_budget{};
};

enum class ManifestStatus : std::uint8_t {
  Valid = 0,
  MissingIdentity,
  UnsupportedSchemaVersion,
  CapacityExceeded,
  InvalidResidentBudget,
  InvalidCalendar,
  EntriesNotStrictlyOrdered,
  InvalidForcingKind,
  InvalidForcing,
  ClimateLawOverride,
  MissingSeasonalForcing,
  AseasonalHasSeasonalForcing,
  InvalidZone,
  InvalidWeatherFamily,
  InvalidEventType,
  UnknownForcingReference,
  InvalidEffect,
  CosmeticOnlyEvent,
  MissingAccessibilityEquivalent,
  DirtyUnusedEntry,
  DigestMismatch,
  InvalidEffectUnit,
  InvalidEffectTarget,
  InvalidCombinationLaw,
  InvalidAggregateBounds,
  InvalidTopologyBinding,
  BindingHeadMismatch,
  MissingTopologyBinding,
  MissingSafetyMetadata,
};

struct ClimateManifestBuild;

// Immutable after admission. A modified contract must be rebuilt with a new
// generation; no caller can mutate an admitted manifest in place.
class ClimateManifest final {
public:
  const std::uint32_t schema_version;
  const std::uint64_t manifest_id;
  const std::uint64_t generation;
  const std::uint64_t universe_id;
  const std::uint64_t world_id;
  const std::uint64_t world_head;
  const std::uint64_t universe_law_head;
  const std::uint64_t celestial_solution_head;
  const std::uint64_t topology_head;
  const std::uint64_t material_head;
  const std::uint64_t field_head;
  const std::uint64_t weather_grammar_id;
  const std::uint64_t forecast_model_id;
  const std::uint64_t cpu_fallback_id;
  const SeasonalCalendar calendar;
  const std::size_t forcing_count;
  const std::array<ForcingDefinition, kMaximumForcings> forcings;
  const std::size_t zone_count;
  const std::array<ClimateZone, kMaximumClimateZones> zones;
  const std::size_t event_type_count;
  const std::array<WeatherEventTypeDefinition, kMaximumWeatherEventTypes>
      event_types;
  const std::size_t topology_binding_count;
  const std::array<TopologyZoneBinding, kMaximumTopologyZoneBindings>
      topology_bindings;
  const ClimateResidentBudget resident_budget;
  const std::uint64_t canonical_digest;

  ClimateManifest(const ClimateManifest &) = default;
  ClimateManifest(ClimateManifest &&) = default;
  ClimateManifest &operator=(const ClimateManifest &) = delete;
  ClimateManifest &operator=(ClimateManifest &&) = delete;

private:
  explicit ClimateManifest(const ClimateManifestSpec &spec,
                           std::uint64_t digest) noexcept;
  friend ClimateManifestBuild
  make_climate_manifest(const ClimateManifestSpec &spec) noexcept;
};

struct ClimateManifestBuild {
  ManifestStatus status = ManifestStatus::MissingIdentity;
  std::optional<ClimateManifest> manifest{};
};

[[nodiscard]] ClimateManifestBuild
make_climate_manifest(const ClimateManifestSpec &spec) noexcept;

enum class EffectCombinationStatus : std::uint8_t {
  Combined = 0,
  UnsupportedSchema,
  InvalidDefinition,
  IncomingOutOfRange,
  CurrentOutOfRange,
  ArithmeticOverflow,
  AggregateOutOfRange,
};

// V2 fixed integer effect algebra. The function is pure and allocation-free;
// CLM-003 may consume it but this contract does not admit gameplay state.
[[nodiscard]] EffectCombinationStatus
combine_effect_value(std::uint32_t manifest_schema_version,
                     const EffectDefinition &definition, std::int64_t current,
                     std::int64_t incoming, std::int64_t &combined) noexcept;

// O(log N) over the strictly ordered sparse binding table.
[[nodiscard]] const TopologyZoneBinding *
find_topology_zone_binding(const ClimateManifest &manifest,
                           TopologyTargetKind kind,
                           std::uint64_t target_id) noexcept;

struct ClimateApplicationContext {
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t world_head = 0;
  std::uint64_t universe_law_head = 0;
  std::uint64_t celestial_solution_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t material_head = 0;
  std::uint64_t field_head = 0;
};

enum class ContextStatus : std::uint8_t {
  Valid = 0,
  ForeignUniverse,
  ForeignWorld,
  StaleWorldHead,
  LawHeadMismatch,
  StaleCelestialSolution,
  StaleTopology,
  StaleMaterial,
  StaleField,
  DigestMismatch,
};

[[nodiscard]] ContextStatus
validate_climate_context(const ClimateManifest &manifest,
                         const ClimateApplicationContext &context) noexcept;

enum class SeasonPhaseStatus : std::uint8_t { Cyclic = 0, Aseasonal };

struct SeasonPhase {
  SeasonPhaseStatus status = SeasonPhaseStatus::Aseasonal;
  std::uint64_t season_id = 0;
  std::uint64_t phase_numerator = 0;
  std::uint64_t phase_denominator = 1;
  std::uint64_t next_season_id = 0;
  std::uint64_t next_transition_phase_numerator = 0;

  friend constexpr bool operator==(const SeasonPhase &,
                                   const SeasonPhase &) = default;
};

// Pure function of an admitted calendar and canonical Universe tick. It has no
// wall-clock, frame-rate, graphics-tier, worker, or device input.
[[nodiscard]] SeasonPhase season_phase_at(const ClimateManifest &manifest,
                                          std::uint64_t universe_tick) noexcept;

struct ForecastWindow {
  std::uint64_t model_id = 0;
  std::uint64_t issued_universe_tick = 0;
  std::uint64_t earliest_start_tick = 0;
  std::uint64_t latest_start_tick = 0;
  std::uint32_t confidence_basis_points = 0;

  friend constexpr bool operator==(const ForecastWindow &,
                                   const ForecastWindow &) = default;
};

struct WeatherEffectValue {
  WeatherEffectKind kind = WeatherEffectKind::PresentationDensity;
  std::uint64_t unit_id = 0;
  std::int64_t value = 0;

  friend constexpr bool operator==(const WeatherEffectValue &,
                                   const WeatherEffectValue &) = default;
};

struct WeatherEvent {
  std::uint64_t event_id = 0;
  std::uint64_t manifest_id = 0;
  std::uint64_t manifest_generation = 0;
  std::uint64_t manifest_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t world_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t event_type_id = 0;
  std::uint64_t cause_forcing_id = 0;
  std::uint64_t season_id = 0;
  std::uint64_t zone_id = 0;
  std::uint64_t start_universe_tick = 0;
  std::uint64_t end_universe_tick = 0;
  std::uint64_t update_cadence_ticks = 0;
  ForecastWindow forecast{};
  std::size_t effect_count = 0;
  std::array<WeatherEffectValue, kMaximumEffectsPerEvent> effects{};
  // V1 remains byte-compatible; v2 appends this explicit discriminator to the
  // event encoding and requires it to match the manifest.
  std::uint32_t manifest_schema_version = kClimateManifestSchemaVersionV1;
};

enum class WeatherEventStatus : std::uint8_t {
  Valid = 0,
  InvalidClimateContext,
  MissingIdentity,
  ForeignManifest,
  ForeignUniverse,
  ForeignWorld,
  StaleWorldHead,
  LawHeadMismatch,
  StaleTopology,
  UnknownEventType,
  UnknownForcing,
  UnknownZone,
  SeasonMismatch,
  InvalidForecast,
  InsufficientWarning,
  InvalidInterval,
  UnboundedEvent,
  InvalidCadence,
  InvalidEffects,
  EventsNotStrictlyOrdered,
  CapacityExceeded,
};

[[nodiscard]] WeatherEventStatus
validate_weather_event(const ClimateManifest &manifest,
                       const ClimateApplicationContext &context,
                       const WeatherEvent &event) noexcept;

struct WeatherBatchValidation {
  WeatherEventStatus status = WeatherEventStatus::Valid;
  std::size_t examined_events = 0;
  std::size_t examined_effects = 0;
};

// O(E * K) for emitted events and their bounded effect lists; rejects above
// the manifest resident event budget before touching the input entries.
[[nodiscard]] WeatherBatchValidation
validate_weather_event_batch(const ClimateManifest &manifest,
                             const ClimateApplicationContext &context,
                             std::span<const WeatherEvent> events) noexcept;

struct CanonicalManifestEncoding {
  std::size_t size = 0;
  std::array<std::byte, kMaximumCanonicalManifestBytes> bytes{};
};

struct CanonicalEventEncoding {
  std::size_t size = 0;
  std::array<std::byte, kMaximumCanonicalEventBytes> bytes{};
};

[[nodiscard]] CanonicalManifestEncoding
encode_manifest_canonical(const ClimateManifest &manifest) noexcept;
[[nodiscard]] CanonicalEventEncoding
encode_weather_event_canonical(const WeatherEvent &event) noexcept;
[[nodiscard]] std::uint64_t
compute_weather_event_digest(const WeatherEvent &event) noexcept;

// Digests are rejection/indexing aids. Equality always compares the complete
// canonical byte stream so a collision cannot establish identity.
[[nodiscard]] bool
manifests_exactly_equal(const ClimateManifest &left,
                        const ClimateManifest &right) noexcept;

} // namespace latticewake::universe::climate
