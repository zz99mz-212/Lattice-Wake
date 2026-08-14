#pragma once

// E1 proposal-only deterministic acoustic observation lane. It consumes
// immutable law/medium/path inputs and publishes copied observations. It does
// not mutate canonical universe state, advance material decay, own an audio
// device, or claim production-grade physical calibration.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace latticewake::physics::transport::acoustics::v2 {

inline constexpr std::uint32_t kAcousticContractVersionV2 = 2;
inline constexpr std::uint8_t kMinimumDimensionV2 = 4;
inline constexpr std::uint8_t kMaximumDimensionV2 = 12;
inline constexpr std::size_t kMaximumAxesV2 = 12;
inline constexpr std::size_t kMaximumBandsV2 = 16;
inline constexpr std::size_t kMaximumConstituentsV2 = 8;
inline constexpr std::size_t kMaximumMediaV2 = 16;
inline constexpr std::size_t kMaximumSeamsV2 = 8;
inline constexpr std::size_t kMaximumPathsV2 = 16;
inline constexpr std::size_t kMaximumStepsV2 = 256;
inline constexpr std::size_t kMaximumResultsV2 =
    kMaximumPathsV2 * kMaximumBandsV2;
inline constexpr std::uint64_t kQ32OneV2 = UINT64_C(1) << 32U;
inline constexpr std::uint64_t kPartsPerBillionV2 = UINT64_C(1'000'000'000);
inline constexpr std::uint64_t kAttosecondsPerSecondV2 =
    UINT64_C(1'000'000'000'000'000'000);

enum class AcousticStatusV2 : std::uint8_t {
  Ready = 0,
  Cancelled,
  UnsupportedContractVersion,
  InvalidIdentity,
  InvalidDimension,
  InvalidAxisMask,
  InvalidMetric,
  InvalidFrame,
  InvalidProperTime,
  InvalidProvenance,
  InvalidUncertainty,
  InvalidMedium,
  InvalidComposition,
  InvalidBandLaw,
  InvalidEvolutionInput,
  InvalidMobiusOperator,
  InvalidPath,
  InvalidInterface,
  NonCanonicalDigest,
  ReservedNonZero,
  CapacityExceeded,
  DuplicateOrUnsorted,
  MissingMedium,
  MissingMobiusOperator,
  ScratchTooSmall,
  ArithmeticOverflow,
  WorkBudgetExceeded,
};

enum class MediumPhaseV2 : std::uint8_t {
  Gas = 1,
  Liquid = 2,
  Solid = 3,
  PlasmaEffective = 4,
};

enum class StepInteractionV2 : std::uint8_t {
  None = 0,
  MaterialInterface = 1,
  MobiusSeam = 2,
};

enum class BandRoleV2 : std::uint8_t {
  Ordinary = 1,
  DcInvariant = 2,
  NyquistInvariant = 3,
};

struct TemperatureMilliKelvinV2 final {
  std::uint32_t value = 0;
};

struct PressureMilliPascalV2 final {
  std::uint64_t value = 0;
};

struct RelativeHumidityPartsPerMillionV2 final {
  std::uint32_t value = 0;
};

struct DensityMilligramsPerCubicMeterV2 final {
  std::uint64_t value = 0;
};

struct VecQ32V2 final {
  std::array<std::int64_t, kMaximumAxesV2> component{};

  friend constexpr bool operator==(const VecQ32V2&, const VecQ32V2&) = default;
};

struct SignedPermutationFrameV2 final {
  // Each active row names exactly one active source axis and a sign. This is a
  // lossless orthonormal frame subset with no floating-point tolerance.
  std::array<std::uint8_t, kMaximumAxesV2> source_axis{};
  std::array<std::int8_t, kMaximumAxesV2> sign{};
};

struct UncertaintyV2 final {
  std::uint32_t lower_parts_per_million = 0;
  std::uint32_t upper_parts_per_million = 0;
  std::uint32_t confidence_parts_per_million = 0;
  std::uint32_t reserved = 0;
};

struct ProvenanceV2 final {
  std::uint64_t source_receipt_id = 0;
  std::uint32_t source_version = 0;
  std::uint32_t reviewed_subset_version = 0;
  std::uint64_t source_digest = 0;
  std::uint64_t review_receipt_id = 0;
  std::uint64_t review_digest = 0;
  UncertaintyV2 uncertainty{};
};

struct MetricReceiptV2 final {
  std::uint64_t metric_receipt_id = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t coordinate_head = 0;
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint8_t reserved0 = 0;
  // Positive diagonal spatial metric in Q32.32. Path distances are already
  // proper metres resolved by the producer against this exact metric head.
  std::array<std::uint64_t, kMaximumAxesV2> diagonal_q32{};
  ProvenanceV2 provenance{};
};

struct FrameReceiptV2 final {
  std::uint64_t frame_receipt_id = 0;
  std::uint64_t frame_head = 0;
  std::uint64_t metric_head = 0;
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint8_t reserved0 = 0;
  SignedPermutationFrameV2 basis{};
  ProvenanceV2 provenance{};
};

struct ProperTimeReceiptV2 final {
  std::uint64_t proper_time_receipt_id = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t epoch_tick = 0;
  std::uint64_t rate_numerator = 0;
  std::uint64_t rate_denominator = 0;
  ProvenanceV2 provenance{};
};

struct AcousticLawReceiptV2 final {
  std::uint64_t law_receipt_id = 0;
  std::uint64_t law_head = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t frame_head = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t maximum_work_units = 0;
  std::uint32_t band_count = 0;
  std::uint32_t reserved = 0;
  ProvenanceV2 provenance{};
};

struct CompositionFractionV2 final {
  std::uint64_t constituent_id = 0;
  std::uint32_t mole_fraction_parts_per_billion = 0;
  std::uint32_t reserved = 0;
};

struct BandLawV2 final {
  std::uint32_t band_id = 0;
  BandRoleV2 role = static_cast<BandRoleV2>(0);
  std::array<std::uint8_t, 3> reserved0{};
  std::uint64_t center_frequency_q32 = 0;
  // Caller-reviewed amplitude-energy loss coefficient. The E1 reference uses
  // a deterministic piecewise-linear retention per sparse segment.
  std::uint64_t absorption_parts_per_billion_per_meter = 0;
  std::uint64_t dispersion_attoseconds_per_meter = 0;
  ProvenanceV2 provenance{};
};

struct MaterialEvolutionInputV2 final {
  // These are copied outputs of a separately admitted material/decay lane.
  // Acoustic v2 never changes age, isotope populations, or decay state.
  std::uint64_t evolution_receipt_id = 0;
  std::uint64_t decay_law_head = 0;
  std::uint64_t decay_state_digest = 0;
  std::uint64_t material_age_attoseconds = 0;
  std::uint64_t density_scale_parts_per_billion = kPartsPerBillionV2;
  std::uint64_t impedance_scale_parts_per_billion = kPartsPerBillionV2;
  std::uint64_t absorption_scale_parts_per_billion = kPartsPerBillionV2;
  ProvenanceV2 provenance{};
};

struct MediumTransportV2 final {
  std::uint64_t medium_id = 0;
  std::uint64_t material_head = 0;
  MediumPhaseV2 phase = static_cast<MediumPhaseV2>(0);
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint8_t constituent_count = 0;
  std::uint8_t reserved0 = 0;
  TemperatureMilliKelvinV2 temperature{};
  PressureMilliPascalV2 pressure{};
  RelativeHumidityPartsPerMillionV2 relative_humidity{};
  DensityMilligramsPerCubicMeterV2 density{};
  std::uint64_t sound_speed_meters_per_second_q32 = 0;
  std::uint64_t acoustic_impedance_q32 = 0;
  VecQ32V2 uniform_flow_meters_per_second_q32{};
  std::array<CompositionFractionV2, kMaximumConstituentsV2> composition{};
  std::array<BandLawV2, kMaximumBandsV2> bands{};
  MaterialEvolutionInputV2 evolution{};
  ProvenanceV2 provenance{};
};

struct MobiusSeamOperatorV2 final {
  std::uint64_t seam_id = 0;
  std::uint64_t topology_receipt_id = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t review_receipt_id = 0;
  std::uint64_t operator_digest = 0;
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint8_t longitudinal_axis = 0;
  std::uint8_t reflected_axis = 0;
  std::int8_t orientation_sign = 0;
  std::uint8_t half_twist_count = 0;
  std::uint8_t operator_order = 0;
  std::uint8_t scalar_pressure_sign = 0;
  std::uint8_t spectral_conjugation = 0;
  std::array<std::uint8_t, 6> reserved{};
  std::uint64_t energy_scale_parts_per_billion = 0;
  ProvenanceV2 provenance{};
};

struct AcousticTransportContextV2 final {
  std::uint32_t contract_version = kAcousticContractVersionV2;
  std::uint32_t canonical_size = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t context_digest = 0;
  MetricReceiptV2 metric{};
  FrameReceiptV2 frame{};
  ProperTimeReceiptV2 proper_time{};
  AcousticLawReceiptV2 law{};
  std::uint16_t medium_count = 0;
  std::uint16_t seam_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<MediumTransportV2, kMaximumMediaV2> media{};
  std::array<MobiusSeamOperatorV2, kMaximumSeamsV2> seams{};
};

struct ContextAdmissionV2 final {
  AcousticStatusV2 status = AcousticStatusV2::NonCanonicalDigest;
  std::uint64_t context_digest = 0;
  std::uint64_t law_head = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t frame_head = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t admission_digest = 0;
};

struct AcousticPathStepV2 final {
  std::uint64_t stable_order_key = 0;
  std::uint64_t medium_id = 0;
  std::uint64_t distance_meters_q32 = 0;
  VecQ32V2 direction{};
  StepInteractionV2 interaction = StepInteractionV2::None;
  std::array<std::uint8_t, 7> reserved0{};
  std::uint64_t destination_medium_id = 0;
  std::uint64_t mobius_seam_id = 0;
  std::uint64_t boundary_receipt_id = 0;
  std::uint64_t boundary_loss_parts_per_billion = 0;
  std::uint64_t scattering_share_parts_per_billion = 0;
  std::uint64_t diffraction_share_parts_per_billion = 0;
};

struct SparseAcousticPathV2 final {
  std::uint64_t path_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t observer_node_id = 0;
  std::uint32_t first_step = 0;
  std::uint32_t step_count = 0;
  std::uint64_t path_provenance_receipt_id = 0;
  // All active paths partition one emission. Shares must be nonzero and sum
  // exactly to one billion; the final path receives integer rounding residue.
  std::uint64_t emission_energy_share_parts_per_billion = 0;
};

struct AcousticPathBatchV2 final {
  std::uint32_t path_count = 0;
  std::uint32_t step_count = 0;
  std::array<std::uint8_t, 8> reserved{};
  std::array<SparseAcousticPathV2, kMaximumPathsV2> paths{};
  std::array<AcousticPathStepV2, kMaximumStepsV2> steps{};
};

struct AcousticEmissionV2 final {
  std::uint64_t emission_id = 0;
  std::uint64_t source_event_id = 0;
  std::uint64_t emitted_tick = 0;
  VecQ32V2 source_velocity_meters_per_second_q32{};
  VecQ32V2 observer_velocity_meters_per_second_q32{};
  std::array<std::uint64_t, kMaximumBandsV2> emitted_energy_q32{};
  // Signed turns in Q32.32. DC/Nyquist-invariant bands must be zero.
  std::array<std::int64_t, kMaximumBandsV2> emitted_phase_turns_q32{};
};

struct BandScratchV2 final {
  std::uint64_t energy_q32 = 0;
  std::uint64_t absorbed_q32 = 0;
  std::uint64_t reflected_q32 = 0;
  std::uint64_t scattered_q32 = 0;
  std::uint64_t diffracted_q32 = 0;
  std::uint64_t delay_attoseconds = 0;
  std::int64_t phase_turns_q32 = 0;
};

struct AcousticScratchV2 final {
  BandScratchV2* bands = nullptr;
  std::size_t capacity = 0;
};

struct AcousticExecutionControlV2 final {
  const std::atomic_bool* cancellation_requested = nullptr;
};

struct AcousticBandObservationV2 final {
  std::uint64_t path_id = 0;
  std::uint32_t band_id = 0;
  std::uint32_t reserved = 0;
  std::uint64_t emitted_energy_q32 = 0;
  std::uint64_t received_energy_q32 = 0;
  std::uint64_t absorbed_energy_q32 = 0;
  std::uint64_t reflected_energy_q32 = 0;
  std::uint64_t scattered_energy_q32 = 0;
  std::uint64_t diffracted_energy_q32 = 0;
  std::uint64_t universe_delay_attoseconds = 0;
  std::uint64_t observer_proper_delay_attoseconds = 0;
  std::uint64_t observed_frequency_q32 = 0;
  std::int64_t observed_phase_turns_q32 = 0;
  VecQ32V2 arrival_direction{};
};

struct AcousticTransportReceiptV2 final {
  AcousticStatusV2 status = AcousticStatusV2::InvalidPath;
  std::uint64_t context_digest = 0;
  std::uint32_t path_count = 0;
  std::uint32_t observation_count = 0;
  std::uint64_t step_count = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t observation_digest = 0;
};

struct AcousticObservationBatchV2 final {
  std::uint32_t observation_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<AcousticBandObservationV2, kMaximumResultsV2> observations{};
  AcousticTransportReceiptV2 receipt{};
};

[[nodiscard]] constexpr std::uint16_t active_axis_mask_v2(
    std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>(
      dimension == 0U ? 0U : (UINT32_C(1) << dimension) - 1U);
}

[[nodiscard]] std::size_t required_scratch_bands_v2(
    const AcousticTransportContextV2& context) noexcept;
void seal_mobius_operator_v2(MobiusSeamOperatorV2& value) noexcept;
void seal_context_v2(AcousticTransportContextV2& value) noexcept;
[[nodiscard]] std::uint64_t digest_mobius_operator_v2(
    const MobiusSeamOperatorV2& value) noexcept;
[[nodiscard]] std::uint64_t digest_context_v2(
    const AcousticTransportContextV2& value) noexcept;
[[nodiscard]] AcousticStatusV2 validate_context_v2(
    const AcousticTransportContextV2& value,
    ContextAdmissionV2& admission) noexcept;

// Output is copy-committed only after every path succeeds. Caller scratch is
// expendable and may be overwritten on any return. Runtime and output storage
// are O(bands + paths*bands), and work is O(steps*bands), all hard-bounded by
// the versioned capacities above.
[[nodiscard]] AcousticStatusV2 transport_acoustics_v2(
    const AcousticTransportContextV2& context,
    const ContextAdmissionV2& admission,
    const AcousticEmissionV2& emission,
    const AcousticPathBatchV2& paths,
    AcousticScratchV2 scratch,
    const AcousticExecutionControlV2& control,
    AcousticObservationBatchV2& output) noexcept;

}  // namespace latticewake::physics::transport::acoustics::v2
