#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "codec/mobius/mobius_topology_v1.hpp"
#include "physics/time_causality.hpp"

namespace latticewake::observation::acoustic::v1 {

// This is a copied, presentation-only observation contract.  It does not
// retain pointers into Simulation, a world, an asset, or a codec buffer.  The
// source observation builder is responsible for acquiring the receipts and
// sparse paths at one canonical tick before calling build_observation_v1.
inline constexpr std::uint32_t kAcousticObservationContractVersionV1 = 1U;
inline constexpr std::uint8_t kMinimumOperationalDimensionV1 = 4U;
inline constexpr std::uint8_t kMaximumOperationalDimensionV1 = 12U;
inline constexpr std::size_t kMaximumAxesV1 = 12U;
inline constexpr std::size_t kMaximumBandsV1 = 32U;
inline constexpr std::size_t kMaximumEmitterPathsV1 = 96U;
inline constexpr std::size_t kMaximumMaterialsV1 = 32U;
inline constexpr std::size_t kMaximumBoundariesV1 = 32U;
inline constexpr std::size_t kMaximumBoundaryHopsV1 = 8U;
inline constexpr std::uint32_t kQ16OneV1 = UINT32_C(1) << 16U;
inline constexpr std::int32_t kQ15OneV1 = INT32_C(1) << 15U;
inline constexpr std::int64_t kQ32OneV1 = INT64_C(1) << 32U;

// Q16 values in this contract are presentation measurements.  They never
// become canonical state and may be refined by a higher-fidelity consumer
// without changing the semantic objects, arrival ticks, or replay identity.

enum class AcousticObservationStatusV1 : std::uint8_t {
  Ready = 0,
  ReadyWithCodecObjectSummary,
  Cancelled,
  DeadlineExceeded,
  WorkBudgetExceeded,
  InvalidContract,
  UnsupportedDimension,
  InvalidObserver,
  InvalidLawReceipt,
  InvalidMetricReceipt,
  InvalidMaterialReceipt,
  InvalidCausalReceipt,
  InvalidBoundaryReceipt,
  InvalidMobiusMetadata,
  InvalidPath,
  InvalidBand,
  InvalidOrder,
  PathCapacityExceeded,
  MissingMedium,
  VacuumSoundRejected,
  UnsupportedPropagationMode,
  CausalUnavailable,
  CausalNotArrived,
  CausalViolation,
  NumericOverflow,
  CriticalEquivalentMissing,
};

enum class AcousticMediumKindV1 : std::uint8_t {
  Vacuum = 1,
  Gas,
  Liquid,
  Solid,
  Plasma,
  Surface,
  Quasiparticle,
  NamedField,
};

enum class AcousticPropagationModeV1 : std::uint8_t {
  Pressure = 1,
  ElasticSurface,
  Phonon,
  FieldConversion,
};

enum class AcousticSpreadingLawV1 : std::uint8_t {
  DeclaredLinearMetric = 1,
  DeclaredDimensionPower,
  DeclaredSurfaceGuided,
  DeclaredModeConstrained,
};

enum class AcousticBoundaryKindV1 : std::uint8_t {
  MaterialInterface = 1,
  WorldDomain,
  PlaneSeam,
  Portal,
  CausalHorizon,
  ObservationOccluder,
};

enum class AcousticMediumModeV1 : std::uint8_t {
  Pressure = UINT8_C(1) << 0U,
  Surface = UINT8_C(1) << 1U,
  Phonon = UINT8_C(1) << 2U,
  FieldConversion = UINT8_C(1) << 3U,
};

[[nodiscard]] constexpr std::uint8_t mode_bit(
    AcousticMediumModeV1 mode) noexcept {
  return static_cast<std::uint8_t>(mode);
}

// The Universe law receipt is deliberately retained as the existing native
// receipt type.  The proper-time rate is copied beside it because the current
// validation receipt intentionally does not carry the rate itself.
struct AcousticLawReceiptV1 final {
  physics::LawValidationReceipt universe_law{};
  // The immutable law specification and application context are copied into
  // the observation packet so the worker can re-admit and revalidate the
  // receipt without trusting a caller-supplied digest by itself.
  physics::UniverseLawSpec law_spec{};
  physics::LawApplicationContext application{};
  physics::RationalRate proper_time_rate{};
  std::uint64_t universe_id = 0U;
  std::uint64_t world_id = 0U;
  std::uint64_t reference_frame_id = 0U;
  std::uint64_t topology_generation = 0U;
};

// A metric receipt is a bounded copied witness of the active metric.  It is
// not a second metric authority: metric_head/digest identify the source law,
// and the dimension-specific spreading law is explicit rather than inferred
// from a three-dimensional inverse-square convention.
struct AcousticMetricReceiptV1 final {
  AcousticObservationStatusV1 status =
      AcousticObservationStatusV1::InvalidMetricReceipt;
  std::uint64_t metric_id = 0U;
  std::uint64_t metric_head = 0U;
  std::uint64_t metric_digest = 0U;
  std::uint64_t context_digest = 0U;
  std::uint8_t dimension = 0U;
  std::array<std::int64_t, kMaximumAxesV1> diagonal_q32{};
  AcousticSpreadingLawV1 spreading_law =
      AcousticSpreadingLawV1::DeclaredLinearMetric;
  // Q16 amplitude exponent.  The value is authored by the active law and is
  // consumed as data; no dimensional exponent is selected in this function.
  std::uint32_t spreading_exponent_q16 = 0U;

  friend constexpr bool operator==(const AcousticMetricReceiptV1&,
                                   const AcousticMetricReceiptV1&) = default;
};

// Material data is copied into a receipt before the observation worker starts.
// `absorption_per_unit_q16` is a declared attenuation coefficient, not an
// implicit global acoustic preset.  A zero coefficient means no absorption in
// that band; it does not mean vacuum.
struct AcousticMaterialReceiptV1 final {
  AcousticObservationStatusV1 status =
      AcousticObservationStatusV1::InvalidMaterialReceipt;
  std::uint64_t material_id = 0U;
  std::uint64_t law_head = 0U;
  std::uint64_t material_digest = 0U;
  AcousticMediumKindV1 medium = AcousticMediumKindV1::Vacuum;
  std::uint8_t admitted_mode_mask = 0U;
  std::uint16_t reserved0 = 0U;
  std::uint32_t propagation_speed_q16 = 0U;
  std::uint32_t base_transmission_q16 = kQ16OneV1;
  std::uint32_t base_reflection_q16 = 0U;
  std::uint32_t base_reverb_q16 = 0U;
  std::array<std::uint32_t, kMaximumBandsV1> absorption_per_unit_q16{};

  friend constexpr bool operator==(const AcousticMaterialReceiptV1&,
                                   const AcousticMaterialReceiptV1&) = default;
};

// A boundary receipt is the acoustics-facing copy of one canonical boundary
// identity.  Portal/seam orientation is consumed by both path transport and
// the Möbius spectral/spatial metadata emitted below.
struct AcousticBoundaryReceiptV1 final {
  AcousticObservationStatusV1 status =
      AcousticObservationStatusV1::InvalidBoundaryReceipt;
  std::uint64_t boundary_id = 0U;
  std::uint64_t topology_generation = 0U;
  std::uint64_t source_node_id = 0U;
  std::uint64_t destination_node_id = 0U;
  std::uint64_t receipt_digest = 0U;
  AcousticBoundaryKindV1 kind = AcousticBoundaryKindV1::MaterialInterface;
  codec::mobius::OrientationV1 orientation =
      codec::mobius::OrientationV1::Normal;
  std::uint32_t transmission_q16 = kQ16OneV1;
  std::uint32_t absorption_q16 = 0U;
  std::uint32_t reflection_q16 = 0U;
  std::uint32_t reverb_q16 = 0U;
  std::uint32_t transit_delay_ticks = 0U;
  std::int32_t phase_turn_q31 = 0;
  std::uint8_t admits_acoustic_transport = 1U;
  std::array<std::uint8_t, 3> reserved{};

  friend constexpr bool operator==(const AcousticBoundaryReceiptV1&,
                                   const AcousticBoundaryReceiptV1&) = default;
};

struct AcousticObserverV1 final {
  std::uint64_t observer_id = 0U;
  std::uint64_t universe_id = 0U;
  std::uint64_t world_id = 0U;
  std::uint64_t reference_frame_id = 0U;
  std::uint8_t dimension = 0U;
  std::uint16_t disclosed_axis_mask = 0U;
  std::uint8_t reserved0 = 0U;
  std::array<std::int32_t, kMaximumAxesV1> position_q16{};
  std::array<std::int32_t, kMaximumAxesV1> velocity_q16{};

  friend constexpr bool operator==(const AcousticObserverV1&,
                                   const AcousticObserverV1&) = default;
};

struct AcousticBandSampleV1 final {
  std::uint32_t center_frequency_millihz = 0U;
  std::uint32_t amplitude_q16 = 0U;
  std::int32_t phase_turn_q31 = 0;

  friend constexpr bool operator==(const AcousticBandSampleV1&,
                                   const AcousticBandSampleV1&) = default;
};

// One path is a sparse, already-discovered emitter route.  It contains no
// dense D-dimensional volume.  `source_position_q16` and the tangent are
// disclosure-filtered by the upstream observation authority.
struct AcousticEmitterPathV1 final {
  std::uint64_t path_id = 0U;
  std::uint64_t emitter_id = 0U;
  std::uint64_t event_id = 0U;
  std::uint64_t causal_event_id = 0U;
  std::uint64_t semantic_identity = 0U;
  std::uint64_t caption_id = 0U;
  std::uint64_t visual_cue_id = 0U;
  std::uint64_t haptic_pattern_id = 0U;
  std::uint8_t priority = 0U;
  std::uint16_t known_axis_mask = 0U;
  std::uint16_t boundary_count = 0U;
  std::array<std::int32_t, kMaximumAxesV1> source_position_q16{};
  std::array<std::int32_t, kMaximumAxesV1> source_velocity_q16{};
  // Q15 tangent in the disclosed axes; it is path-local and not canonical.
  std::array<std::int16_t, kMaximumAxesV1> tangent_q15{};
  std::uint32_t route_length_q16 = 0U;
  std::uint32_t source_gain_q16 = 0U;
  std::uint32_t occlusion_q16 = kQ16OneV1;
  std::uint32_t reverb_q16 = 0U;
  AcousticPropagationModeV1 propagation_mode =
      AcousticPropagationModeV1::Pressure;
  std::uint32_t material_id = 0U;
  std::uint64_t field_conversion_id = 0U;
  std::uint32_t field_conversion_energy_q16 = 0U;
  std::uint64_t arrival_node_id = 0U;
  std::array<std::uint64_t, kMaximumBoundaryHopsV1> boundary_ids{};
  std::uint8_t band_count = 0U;
  bool accessibility_critical = false;
  std::array<std::uint8_t, 2> reserved{};
  std::array<AcousticBandSampleV1, kMaximumBandsV1> bands{};

  friend constexpr bool operator==(const AcousticEmitterPathV1&,
                                   const AcousticEmitterPathV1&) = default;
};

struct AcousticCausalReceiptV1 final {
  physics::CausalityStatus status = physics::CausalityStatus::MissingTopologyGeneration;
  std::uint64_t topology_generation = 0U;
  physics::CausalPropagation propagation{};
  std::uint64_t receipt_digest = 0U;

  friend constexpr bool operator==(const AcousticCausalReceiptV1&,
                                   const AcousticCausalReceiptV1&) = default;
};

struct AcousticObservationRequestV1 final {
  std::uint32_t version = kAcousticObservationContractVersionV1;
  std::uint32_t structure_size = 0U;
  std::uint64_t source_generation = 0U;
  std::uint64_t observation_tick = 0U;
  std::uint64_t source_state_digest = 0U;
  AcousticObserverV1 observer{};
  AcousticLawReceiptV1 law{};
  AcousticMetricReceiptV1 metric{};
  AcousticCausalReceiptV1 causal{};
  codec::mobius::AudioTimeFrequencyMetadataV1 codec_metadata{};
  std::size_t material_count = 0U;
  std::array<AcousticMaterialReceiptV1, kMaximumMaterialsV1> materials{};
  std::size_t boundary_count = 0U;
  std::array<AcousticBoundaryReceiptV1, kMaximumBoundariesV1> boundaries{};
  std::size_t path_count = 0U;
  std::array<AcousticEmitterPathV1, kMaximumEmitterPathsV1> paths{};
};

struct AcousticObservationControlV1 final {
  const std::atomic_bool* cancellation_requested = nullptr;
  bool has_deadline = false;
  std::chrono::steady_clock::time_point deadline{};
  std::uint64_t work_budget = 0U;
};

struct AcousticSemanticObjectV1 final {
  std::uint64_t semantic_identity = 0U;
  std::uint64_t path_id = 0U;
  std::uint64_t emitter_id = 0U;
  std::uint64_t event_id = 0U;
  std::uint64_t arrival_tick = 0U;
  std::uint32_t causal_delay_ticks = 0U;
  std::uint32_t metric_distance_q16 = 0U;
  std::uint32_t route_distance_q16 = 0U;
  std::uint32_t spreading_q16 = 0U;
  std::uint32_t doppler_q16 = kQ16OneV1;
  std::uint32_t proper_time_scale_q16 = kQ16OneV1;
  std::int32_t relative_velocity_q16 = 0;
  std::uint32_t reverb_q16 = 0U;
  std::uint32_t reverb_delay_ticks = 0U;
  AcousticMediumKindV1 medium = AcousticMediumKindV1::Vacuum;
  AcousticPropagationModeV1 propagation_mode =
      AcousticPropagationModeV1::Pressure;
  codec::mobius::OrientationV1 spatial_orientation =
      codec::mobius::OrientationV1::Normal;
  std::uint8_t dimension = 0U;
  std::uint16_t known_axis_mask = 0U;
  std::uint8_t band_count = 0U;
  bool accessibility_critical = false;
  std::array<std::int16_t, kMaximumAxesV1> direction_q15{};
  std::array<std::uint32_t, kMaximumBandsV1> band_gain_q16{};
  std::array<std::uint32_t, kMaximumBandsV1> shifted_frequency_millihz{};
  std::array<std::int32_t, kMaximumBandsV1> band_phase_turn_q31{};

  friend constexpr bool operator==(const AcousticSemanticObjectV1&,
                                   const AcousticSemanticObjectV1&) = default;
};

struct AcousticEquivalentV1 final {
  std::uint64_t semantic_identity = 0U;
  std::uint64_t caption_id = 0U;
  std::uint64_t visual_cue_id = 0U;
  std::uint64_t haptic_pattern_id = 0U;
  bool accessibility_critical = false;

  friend constexpr bool operator==(const AcousticEquivalentV1&,
                                   const AcousticEquivalentV1&) = default;
};

struct AcousticObservationReceiptV1 final {
  AcousticObservationStatusV1 status =
      AcousticObservationStatusV1::InvalidContract;
  std::uint32_t contract_version = 0U;
  std::uint64_t source_generation = 0U;
  std::uint64_t observation_tick = 0U;
  std::uint64_t work_units = 0U;
  std::uint64_t path_count = 0U;
  std::uint64_t bands_processed = 0U;
  std::uint64_t boundary_hops_processed = 0U;
  std::uint64_t cancellation_polls = 0U;
  std::uint16_t critical_object_count = 0U;
  std::uint8_t codec_object_count = 0U;
  std::uint8_t rendered_voice_count = 0U;
  bool cpu_reference = true;
  bool codec_object_summary_bounded = false;
  std::uint64_t observation_digest = 0U;

  [[nodiscard]] constexpr bool ready() const noexcept {
    return status == AcousticObservationStatusV1::Ready ||
           status == AcousticObservationStatusV1::ReadyWithCodecObjectSummary;
  }

  friend constexpr bool operator==(const AcousticObservationReceiptV1&,
                                   const AcousticObservationReceiptV1&) = default;
};

struct AcousticObservationOutputV1 final {
  std::size_t object_count = 0U;
  std::array<AcousticSemanticObjectV1, kMaximumEmitterPathsV1> objects{};
  std::array<AcousticEquivalentV1, kMaximumEmitterPathsV1> equivalents{};
  codec::mobius::AudioTimeFrequencyMetadataV1 codec_metadata{};
  AcousticObservationReceiptV1 receipt{};
};

[[nodiscard]] AcousticObservationStatusV1 build_observation_v1(
    const AcousticObservationRequestV1& request,
    const AcousticObservationControlV1& control,
    AcousticObservationOutputV1& output) noexcept;

[[nodiscard]] const char* acoustic_observation_status_name_v1(
    AcousticObservationStatusV1 status) noexcept;

static_assert(std::is_standard_layout_v<AcousticLawReceiptV1> &&
              std::is_trivially_copyable_v<AcousticLawReceiptV1>);
static_assert(std::is_standard_layout_v<AcousticMetricReceiptV1> &&
              std::is_trivially_copyable_v<AcousticMetricReceiptV1>);
static_assert(std::is_standard_layout_v<AcousticMaterialReceiptV1> &&
              std::is_trivially_copyable_v<AcousticMaterialReceiptV1>);
static_assert(std::is_standard_layout_v<AcousticBoundaryReceiptV1> &&
              std::is_trivially_copyable_v<AcousticBoundaryReceiptV1>);
static_assert(std::is_standard_layout_v<AcousticEmitterPathV1> &&
              std::is_trivially_copyable_v<AcousticEmitterPathV1>);
static_assert(std::is_standard_layout_v<AcousticObservationOutputV1> &&
              std::is_trivially_copyable_v<AcousticObservationOutputV1>);

}  // namespace latticewake::observation::acoustic::v1
