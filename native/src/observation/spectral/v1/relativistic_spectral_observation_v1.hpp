#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::observation::spectral::v1 {

// This is a derived-observation contract.  It consumes copied, already
// admitted Universe receipts and publishes copied arrivals.  It never owns or
// mutates Simulation, physics, material, portal, or actor state.
inline constexpr std::uint32_t kObservationContractVersionV1 = 1;
inline constexpr std::uint8_t kMinimumDimensionV1 = 4;
inline constexpr std::uint8_t kMaximumDimensionV1 = 12;
inline constexpr std::size_t kMaximumAxesV1 = 12;
inline constexpr std::size_t kMaximumBandsV1 = 64;
inline constexpr std::size_t kMaximumPathsV1 = 128;
inline constexpr std::size_t kMaximumEmittersV1 = 128;
inline constexpr std::size_t kMaximumObserversV1 = 16;
inline constexpr std::size_t kMaximumMaterialsV1 = 128;
inline constexpr std::size_t kMaximumPortalsV1 = 64;
inline constexpr std::size_t kMaximumInteractionsPerPathV1 = 8;
inline constexpr std::size_t kMaximumSemanticCuesV1 = 128;
inline constexpr std::uint32_t kQ16OneV1 = UINT32_C(1) << 16U;
inline constexpr std::uint32_t kQ30OneV1 = UINT32_C(1) << 30U;
inline constexpr std::uint32_t kMaximumDistanceQ16V1 = UINT32_C(1) << 20U;
inline constexpr std::uint32_t kMaximumTravelTicksV1 = 1'000'000U;

enum class TopologyV1 : std::uint8_t {
  Planar = 1,
  Mobius = 2,
};

enum class OrientationV1 : std::uint8_t {
  Normal = 1,
  Reflected = 2,
};

enum class WaveModeV1 : std::uint8_t {
  ElectromagneticLike = 1,
  AcousticMedium = 2,
  NamedInstrumentConversion = 3,
};

enum class InteractionKindV1 : std::uint8_t {
  Material = 1,
  Portal = 2,
};

enum class ObservationStatusV1 : std::uint8_t {
  Ready = 0,
  InvalidVersion,
  InvalidIdentity,
  InvalidDimension,
  InvalidAxisMask,
  InvalidMetricReceipt,
  InvalidProperTimeReceipt,
  InvalidBasisReceipt,
  InvalidMobiusBinding,
  InvalidEmitterReceipt,
  InvalidObserverReceipt,
  InvalidMaterialReceipt,
  InvalidPortalReceipt,
  InvalidPathReceipt,
  InvalidSemanticCue,
  UnknownReference,
  CausalViolation,
  AcousticVacuum,
  Overflow,
  CapacityExceeded,
  InvalidBuffer,
  Cancelled,
  DeadlineExceeded,
};

struct ExecutionControlV1 final {
  const std::atomic_bool *cancelled = nullptr;
  bool has_deadline = false;
  std::chrono::steady_clock::time_point deadline{};
};

// The metric is copied from the active Universe law.  Diagonal Q32.32
// coefficients are sufficient for this adapter's bounded radial and
// projection calculations; a future non-diagonal metric must receive a new
// contract version rather than being silently approximated here.
struct MetricReceiptV1 final {
  std::uint64_t metric_id = 0;
  std::uint64_t metric_head = 0;
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  std::array<std::int64_t, kMaximumAxesV1> diagonal_q32{};
  std::uint64_t metric_digest = 0;
};

// Proper time is deliberately a separate receipt.  V1 admits the same exact
// {1/2, 1, 2} rates as the Universe time contract and stores half-tick quanta.
struct ProperTimeReceiptV1 final {
  std::uint64_t law_head = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t proper_subticks = 0;
  std::uint64_t rate_numerator = 0;
  std::uint64_t rate_denominator = 0;
  std::uint64_t receipt_digest = 0;
};

struct SpectralBandReceiptV1 final {
  std::uint64_t band_id = 0;
  // Center and support are an authored/procedural basis coordinate, not an
  // assumed RGB wavelength.  They are monotonically ordered Q16 values.
  std::uint32_t center_q16 = 0;
  std::uint32_t support_width_q16 = 0;
  std::uint32_t normalization_q30 = 0;
};

// A basis is a procedural child of Universe generation.  Its digest/seed are
// provenance pins for the codec, while the adapter only consumes the copied
// basis samples and never regenerates canonical world state.
struct SpectralBasisReceiptV1 final {
  std::uint64_t basis_id = 0;
  std::uint64_t generation = 0;
  std::uint64_t procedural_seed = 0;
  std::uint64_t basis_digest = 0;
  std::uint8_t band_count = 0;
  TopologyV1 topology = TopologyV1::Planar;
  std::array<SpectralBandReceiptV1, kMaximumBandsV1> bands{};
};

// The codec binding has independent spectral and spatial child identities.
// A Mobius observation is admitted only when both children declare the same
// half-twist and reflected seam orientation.  This is the hand-off receipt
// consumed later by codec::mobius and the LSC spectral transform.
struct MobiusBindingV1 final {
  std::uint64_t binding_id = 0;
  std::uint64_t spectral_generation = 0;
  std::uint64_t spatial_generation = 0;
  std::uint64_t spectral_basis_id = 0;
  std::uint64_t spatial_basis_id = 0;
  std::uint64_t binding_digest = 0;
  TopologyV1 topology = TopologyV1::Planar;
  bool half_twist_enabled = false;
  OrientationV1 spectral_orientation = OrientationV1::Normal;
  OrientationV1 spatial_orientation = OrientationV1::Normal;
};

struct LawBindingV1 final {
  std::uint32_t contract_version = kObservationContractVersionV1;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t reference_frame_id = 0;
  std::uint64_t coordinate_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t material_head = 0;
  std::uint64_t field_head = 0;
  std::uint64_t portal_head = 0;
  std::uint64_t topology_generation = 0;
  std::uint64_t universe_tick = 0;
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  MetricReceiptV1 metric{};
  ProperTimeReceiptV1 proper_time{};
  SpectralBasisReceiptV1 spectral_basis{};
  MobiusBindingV1 mobius{};
};

struct WaveEmitterReceiptV1 final {
  std::uint64_t emitter_id = 0;
  std::uint64_t law_head = 0;
  std::uint64_t proper_time_receipt_digest = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t coordinate_head = 0;
  std::uint64_t field_head = 0;
  std::uint64_t basis_id = 0;
  std::uint64_t emission_tick = 0;
  std::uint64_t semantic_cue_id = 0;
  std::uint8_t dimension = 0;
  WaveModeV1 mode = WaveModeV1::ElectromagneticLike;
  std::array<std::int32_t, kMaximumAxesV1> position_q16{};
  // Velocity is a dimensionless fraction of the admitted wave-speed unit.
  // V1 bounds every component to +/- 1/2 to keep the Doppler ratio finite.
  std::array<std::int32_t, kMaximumAxesV1> velocity_q30{};
  std::array<std::uint32_t, kMaximumBandsV1> band_energy_q30{};
};

struct WaveObserverReceiptV1 final {
  std::uint64_t observer_id = 0;
  std::uint64_t law_head = 0;
  std::uint64_t proper_time_receipt_digest = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t coordinate_head = 0;
  std::uint64_t field_head = 0;
  std::uint64_t basis_id = 0;
  std::uint64_t observation_tick = 0;
  std::uint8_t dimension = 0;
  // These are the three axes exposed to the 3D observer.  Other axes remain
  // in the copied hidden-axis mask of each arrival and modulate projection.
  std::uint16_t visible_axis_mask = 0;
  std::array<std::uint8_t, 3> visible_axis{};
  std::array<std::int8_t, 3> visible_sign{};
  std::array<std::int32_t, kMaximumAxesV1> position_q16{};
  std::array<std::int32_t, kMaximumAxesV1> velocity_q30{};
};

struct WaveMaterialReceiptV1 final {
  std::uint64_t material_id = 0;
  std::uint64_t law_head = 0;
  std::uint64_t proper_time_receipt_digest = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t material_head = 0;
  std::uint64_t field_head = 0;
  std::uint64_t basis_id = 0;
  std::uint8_t dimension = 0;
  bool supports_electromagnetic = false;
  bool supports_acoustic = false;
  std::uint16_t reserved = 0;
  // Q16 coefficients: zero transmits, one absorbs/scatters/occludes all.
  std::array<std::uint32_t, kMaximumBandsV1> absorption_q16{};
  std::array<std::uint32_t, kMaximumBandsV1> scattering_q16{};
  std::uint32_t occlusion_q16 = 0;
  std::uint32_t medium_speed_q16 = 0;
};

struct WavePortalReceiptV1 final {
  std::uint64_t portal_id = 0;
  std::uint64_t law_head = 0;
  std::uint64_t proper_time_receipt_digest = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t field_head = 0;
  std::uint64_t portal_head = 0;
  std::uint64_t source_universe_id = 0;
  std::uint64_t source_world_id = 0;
  std::uint64_t destination_universe_id = 0;
  std::uint64_t destination_world_id = 0;
  std::uint8_t dimension = 0;
  OrientationV1 spatial_orientation = OrientationV1::Normal;
  bool half_twist_enabled = false;
  std::uint16_t reserved = 0;
  std::uint32_t causal_delay_ticks = 0;
  std::array<std::uint32_t, kMaximumBandsV1> transmission_q16{};
};

struct WaveInteractionRefV1 final {
  InteractionKindV1 kind = InteractionKindV1::Material;
  std::uint8_t index = 0;
  std::uint16_t reserved = 0;
};

struct WavePathReceiptV1 final {
  std::uint64_t path_id = 0;
  std::uint64_t law_head = 0;
  std::uint64_t proper_time_receipt_digest = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t emitter_id = 0;
  std::uint64_t observer_id = 0;
  std::uint64_t emission_tick = 0;
  std::uint8_t dimension = 0;
  std::uint8_t emitter_index = 0;
  std::uint8_t observer_index = 0;
  std::uint8_t interaction_count = 0;
  WaveModeV1 mode = WaveModeV1::ElectromagneticLike;
  std::uint8_t transport_axis = 0;
  std::uint16_t reserved = 0;
  std::uint32_t distance_q16 = 0;
  std::uint32_t travel_ticks = 0;
  std::uint32_t causal_delay_ticks = 0;
  std::array<WaveInteractionRefV1, kMaximumInteractionsPerPathV1>
      interactions{};
};

// Critical cues are intentionally not reduced to color.  These IDs are
// copied into the derived observation and can be consumed by pattern, text,
// audio, and haptic adapters independently of spectral fidelity.
struct SemanticCueReceiptV1 final {
  std::uint64_t cue_id = 0;
  std::uint64_t path_id = 0;
  std::uint64_t caption_id = 0;
  std::uint64_t visual_cue_id = 0;
  std::uint64_t audio_cue_id = 0;
  std::uint64_t haptic_cue_id = 0;
  std::uint64_t pattern_id = 0;
  bool accessibility_critical = false;
  std::uint8_t reserved[7]{};
};

struct ObservationInputV1 final {
  LawBindingV1 law{};
  std::span<const WaveEmitterReceiptV1> emitters{};
  std::span<const WaveObserverReceiptV1> observers{};
  std::span<const WaveMaterialReceiptV1> materials{};
  std::span<const WavePortalReceiptV1> portals{};
  std::span<const WavePathReceiptV1> paths{};
  std::span<const SemanticCueReceiptV1> semantic_cues{};
};

struct SpectralArrivalV1 final {
  std::uint64_t path_id = 0;
  std::uint64_t emitter_id = 0;
  std::uint64_t observer_id = 0;
  std::uint64_t arrival_tick = 0;
  std::uint32_t frequency_ratio_q30 = kQ30OneV1;
  std::uint32_t attenuation_q30 = kQ30OneV1;
  std::uint32_t scattering_q30 = 0;
  std::uint32_t occlusion_q30 = 0;
  std::uint32_t projection_weight_q30 = kQ30OneV1;
  std::uint16_t hidden_axis_mask = 0;
  OrientationV1 spatial_orientation = OrientationV1::Normal;
  OrientationV1 spectral_orientation = OrientationV1::Normal;
  std::array<std::int32_t, 3> projected_direction_q30{};
  std::array<std::uint32_t, kMaximumBandsV1> band_energy_q30{};
};

struct SemanticCueObservationV1 final {
  std::uint64_t cue_id = 0;
  std::uint64_t path_id = 0;
  std::uint64_t caption_id = 0;
  std::uint64_t visual_cue_id = 0;
  std::uint64_t audio_cue_id = 0;
  std::uint64_t haptic_cue_id = 0;
  std::uint64_t pattern_id = 0;
  bool accessibility_critical = false;
  std::uint8_t reserved[7]{};
};

struct ObservationReceiptV1 final {
  std::uint64_t law_head = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t proper_time_receipt_digest = 0;
  std::uint64_t spectral_basis_digest = 0;
  std::uint64_t mobius_binding_digest = 0;
  std::uint64_t observation_digest = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint32_t path_count = 0;
  std::uint32_t arrival_count = 0;
  std::uint32_t semantic_cue_count = 0;
  std::uint8_t dimension = 0;
  TopologyV1 topology = TopologyV1::Planar;
  OrientationV1 spectral_orientation = OrientationV1::Normal;
  OrientationV1 spatial_orientation = OrientationV1::Normal;
};

struct ObservationOutputV1 final {
  std::uint8_t band_count = 0;
  std::uint32_t arrival_count = 0;
  std::uint32_t semantic_cue_count = 0;
  std::array<SpectralArrivalV1, kMaximumPathsV1> arrivals{};
  std::array<SemanticCueObservationV1, kMaximumSemanticCuesV1>
      semantic_cues{};
  std::array<std::uint64_t, kMaximumBandsV1> aggregate_band_energy_q30{};
  ObservationReceiptV1 receipt{};
};

// On every rejection, cancellation, or deadline expiry `output` remains
// byte-for-byte unchanged.  The successful candidate is copied once at the
// final commit boundary.  Work is O(active paths * bands * fixed interactions)
// and uses no heap allocation or dense D-dimensional storage.
[[nodiscard]] ObservationStatusV1 observe_v1(
    const ObservationInputV1 &input, const ExecutionControlV1 &control,
    ObservationOutputV1 &output) noexcept;

[[nodiscard]] const char *status_name_v1(ObservationStatusV1 status) noexcept;

} // namespace latticewake::observation::spectral::v1
