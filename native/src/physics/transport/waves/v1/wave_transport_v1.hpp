#pragma once

// Universe-native wave transport is an observation lane.  It consumes
// immutable, already-admitted universe receipts and produces copied
// observations; it never advances a law, edits a packet, or mutates canonical
// simulation state.  The representation is deliberately sparse: a packet is
// a ray/path record and interactions are an ordered list, not a sampled
// D-dimensional volume.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace latticewake::physics::transport::waves::v1 {

inline constexpr std::uint32_t kWaveTransportContractVersionV1 = 1;
inline constexpr std::uint8_t kMinimumOperationalDimensionV1 = 4;
inline constexpr std::uint8_t kMaximumOperationalDimensionV1 = 12;
inline constexpr std::size_t kMaximumAxesV1 = 12;
inline constexpr std::size_t kMaximumTransformComponentsV1 =
    kMaximumAxesV1 * kMaximumAxesV1;
inline constexpr std::size_t kMaximumPacketsV1 = 256;
inline constexpr std::size_t kMaximumInteractionsV1 = 512;
inline constexpr std::size_t kMaximumMaterialsV1 = 32;
inline constexpr std::size_t kMaximumBoundariesV1 = 64;
inline constexpr std::size_t kMaximumModesV1 = 48;
inline constexpr std::size_t kMaximumPolarizationsV1 = 8;
inline constexpr std::uint32_t kCanonicalTickHzV1 = 60;
inline constexpr std::int64_t kQ24OneV1 = INT64_C(1) << 24;
inline constexpr std::int64_t kQ24HalfV1 = kQ24OneV1 / 2;
inline constexpr std::uint16_t kBasisPointsOneV1 = 10'000;

enum class WaveKindV1 : std::uint8_t {
  PhotonLikeRadiance = 1,
  PhononLikePressure = 2,
};

// Photon-like packets may cross vacuum.  Phonon-like packets are longitudinal
// disturbances of a declared medium and are rejected without one.
enum class MediumKindV1 : std::uint8_t {
  Vacuum = 1,
  Dielectric = 2,
  Gas = 3,
  Liquid = 4,
  Solid = 5,
};

enum class BoundaryKindV1 : std::uint8_t {
  Open = 1,
  Absorber = 2,
  Occluder = 3,
  ScatteringVolume = 4,
  Refractor = 5,
  Portal = 6,
  Seam = 7,
};

enum class WaveTransportStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  UnsupportedContractVersion,
  InvalidIdentity,
  InvalidDimension,
  InvalidAxisMask,
  InvalidReceipt,
  NonCanonicalSize,
  NonCanonicalDigest,
  ReservedNonZero,
  CapacityExceeded,
  DuplicateOrUnsorted,
  InvalidEnum,
  InvalidFixedPoint,
  InvalidMetric,
  InvalidLaw,
  InvalidMaterial,
  InvalidField,
  InvalidBoundary,
  InvalidCausalReceipt,
  InvalidObserver,
  InvalidPacket,
  InvalidInteraction,
  MissingMaterial,
  MissingBoundary,
  MediumRequired,
  UnsupportedMode,
  UnsupportedPolarization,
  InvalidTransform,
  InvalidPath,
  CausalOrderViolation,
  ArithmeticOverflow,
  WorkBudgetExceeded,
};

enum class WaveObservationFlagV1 : std::uint16_t {
  None = 0,
  Arrived = 1U << 0U,
  Blocked = 1U << 1U,
  Absorbed = 1U << 2U,
  Scattered = 1U << 3U,
  Refracted = 1U << 4U,
  CrossedPortal = 1U << 5U,
  CrossedSeam = 1U << 6U,
  DopplerShifted = 1U << 7U,
  Redshifted = 1U << 8U,
};

[[nodiscard]] constexpr std::uint16_t operator|(WaveObservationFlagV1 left,
                                                 WaveObservationFlagV1 right) noexcept {
  return static_cast<std::uint16_t>(left) | static_cast<std::uint16_t>(right);
}

struct VecQ24V1 final {
  std::array<std::int64_t, kMaximumAxesV1> component{};
};

struct MatrixQ24V1 final {
  std::array<std::int64_t, kMaximumTransformComponentsV1> component{};
};

struct MetricReceiptV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t receipt_id = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t coordinate_head = 0;
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint8_t reserved0 = 0;
  std::array<std::int64_t, kMaximumAxesV1> diagonal_q24{};
  std::int64_t vacuum_speed_q24 = 0;
  std::int64_t maximum_path_length_q24 = 0;
  std::array<std::uint8_t, 8> reserved1{};
};

struct LawReceiptV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t receipt_id = 0;
  std::uint64_t law_head = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t parent_law_head = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t causal_head = 0;
  std::uint8_t dimension = 0;
  std::uint16_t active_axis_mask = 0;
  std::uint8_t reserved0 = 0;
  std::uint32_t tick_hz = 0;
  std::uint64_t generation = 0;
  std::uint64_t observer_proper_time_numerator = 0;
  std::uint64_t observer_proper_time_denominator = 0;
  std::uint64_t maximum_work_units = 0;
  std::array<std::uint8_t, 8> reserved1{};
};

struct MaterialReceiptV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t material_id = 0;
  std::uint64_t material_head = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  MediumKindV1 kind = static_cast<MediumKindV1>(0);
  std::uint8_t dimension = 0;
  std::uint16_t reserved0 = 0;
  std::int64_t signal_speed_q24 = 0;
  std::int64_t refractive_index_q24 = 0;
  std::uint16_t absorption_basis_points = 0;
  std::uint16_t scattering_basis_points = 0;
  std::uint64_t field_head = 0;
  std::array<std::uint8_t, 8> reserved1{};
};

struct FieldReceiptV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t field_id = 0;
  std::uint64_t field_head = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint8_t dimension = 0;
  std::uint8_t maximum_mode_id = 0;
  std::uint16_t active_mode_mask_low = 0;
  std::uint64_t active_mode_mask = 0;
  std::uint8_t active_polarization_mask = 0;
  std::array<std::uint8_t, 7> reserved0{};
  std::int64_t minimum_frequency_q24 = 0;
  std::int64_t maximum_frequency_q24 = 0;
  std::array<std::uint8_t, 8> reserved1{};
};

struct BoundaryReceiptV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t boundary_id = 0;
  std::uint64_t boundary_head = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  std::uint64_t transform_id = 0;
  BoundaryKindV1 kind = static_cast<BoundaryKindV1>(0);
  std::uint8_t dimension = 0;
  std::uint16_t reserved0 = 0;
  std::uint64_t medium_before_id = 0;
  std::uint64_t medium_after_id = 0;
  std::uint16_t transmission_basis_points = kBasisPointsOneV1;
  std::uint16_t absorption_basis_points = 0;
  std::uint16_t scattering_basis_points = 0;
  std::uint16_t reserved1 = 0;
  std::int64_t refractive_index_before_q24 = kQ24OneV1;
  std::int64_t refractive_index_after_q24 = kQ24OneV1;
  std::uint64_t transit_ticks = 0;
  VecQ24V1 normal{};
  MatrixQ24V1 transform{};
  std::array<std::uint8_t, 8> reserved2{};
};

struct CausalReceiptV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t receipt_id = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t topology_generation = 0;
  std::uint64_t law_head = 0;
  std::uint64_t observation_tick = 0;
  std::uint64_t maximum_transit_ticks = 0;
  std::uint32_t maximum_interactions = 0;
  std::array<std::uint8_t, 12> reserved{};
};

struct ObserverReceiptV1 final {
  std::uint64_t observer_id = 0;
  std::uint64_t node_id = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint8_t dimension = 0;
  std::array<std::uint8_t, 7> reserved0{};
  VecQ24V1 position{};
  VecQ24V1 velocity{};
};

struct WaveTransportContextV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t context_digest = 0;
  MetricReceiptV1 metric{};
  LawReceiptV1 law{};
  FieldReceiptV1 field{};
  CausalReceiptV1 causal{};
  ObserverReceiptV1 observer{};
  std::uint16_t material_count = 0;
  std::uint16_t boundary_count = 0;
  std::array<std::uint8_t, 12> reserved0{};
  std::array<MaterialReceiptV1, kMaximumMaterialsV1> materials{};
  std::array<BoundaryReceiptV1, kMaximumBoundariesV1> boundaries{};
};

struct ContextAdmissionReceiptV1 final {
  WaveTransportStatusV1 status = WaveTransportStatusV1::InvalidReceipt;
  std::uint64_t context_digest = 0;
  std::uint64_t metric_digest = 0;
  std::uint64_t law_digest = 0;
  std::uint64_t field_digest = 0;
  std::uint64_t causal_digest = 0;
  std::uint64_t receipt_digest = 0;
};

// A packet is a finite path emitted by the canonical field/ray producer.  Its
// source velocity and redshift factor are immutable inputs, not values the
// observation lane may rewrite.  Distance is Q24 length and signal speed is
// Q24 length per universe tick.
struct WavePacketV1 final {
  std::uint32_t contract_version = kWaveTransportContractVersionV1;
  std::uint32_t reserved0 = 0;
  std::uint64_t packet_id = 0;
  std::uint64_t stable_order_key = 0;
  std::uint64_t source_event_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t emitted_tick = 0;
  WaveKindV1 kind = static_cast<WaveKindV1>(0);
  std::uint8_t dimension = 0;
  std::uint8_t mode_id = 0;
  std::uint8_t polarization_mask = 0;
  std::uint64_t medium_id = 0;
  VecQ24V1 origin{};
  VecQ24V1 direction{};
  VecQ24V1 source_velocity{};
  std::int64_t path_length_q24 = 0;
  std::int64_t frequency_q24 = 0;
  std::int64_t amplitude_q24 = 0;
  std::int64_t emission_redshift_q24 = kQ24OneV1;
  std::uint64_t causal_event_id = 0;
  std::array<std::uint8_t, 8> reserved1{};
};

struct WavePacketBatchV1 final {
  std::uint32_t packet_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<WavePacketV1, kMaximumPacketsV1> packets{};
};

// Interactions are emitted by a spatial/causal broadphase in stable source
// order.  They contain only a boundary slot and distance; medium coefficients
// and the transform are read from the admitted context, preventing a caller
// from forging a portal, occluder, or refractive law at observation time.
struct WaveInteractionV1 final {
  std::uint64_t packet_id = 0;
  std::uint16_t boundary_index = 0;
  std::uint16_t reserved0 = 0;
  std::int64_t distance_from_source_q24 = 0;
  std::uint64_t causal_event_id = 0;
  std::array<std::uint8_t, 8> reserved1{};
};

struct WaveInteractionBatchV1 final {
  std::uint32_t interaction_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<WaveInteractionV1, kMaximumInteractionsV1> interactions{};
};

struct WaveExecutionControlV1 final {
  const std::atomic_bool* cancellation_requested = nullptr;
};

struct WaveObservationV1 final {
  std::uint64_t packet_id = 0;
  std::uint64_t source_event_id = 0;
  WaveKindV1 kind = static_cast<WaveKindV1>(0);
  std::uint8_t dimension = 0;
  std::uint8_t mode_id = 0;
  std::uint8_t polarization_mask = 0;
  std::uint16_t flags = 0;
  std::uint64_t arrival_tick = 0;
  std::uint64_t observer_proper_subticks = 0;
  std::int64_t observed_frequency_q24 = 0;
  std::int64_t observed_radiance_q24 = 0;
  std::int64_t observed_pressure_q24 = 0;
  VecQ24V1 arrival_position{};
  VecQ24V1 arrival_direction{};
};

struct WaveTransportReceiptV1 final {
  WaveTransportStatusV1 status = WaveTransportStatusV1::InvalidReceipt;
  std::uint64_t context_digest = 0;
  std::uint32_t packet_count = 0;
  std::uint32_t interaction_count = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t observation_digest = 0;
};

struct WaveObservationBatchV1 final {
  std::uint32_t observation_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<WaveObservationV1, kMaximumPacketsV1> observations{};
  WaveTransportReceiptV1 receipt{};
};

[[nodiscard]] constexpr bool is_valid_dimension_v1(std::uint8_t dimension) noexcept {
  return dimension >= kMinimumOperationalDimensionV1 &&
         dimension <= kMaximumOperationalDimensionV1;
}

[[nodiscard]] constexpr std::uint16_t active_axis_mask_v1(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>(dimension == 0U
                                        ? 0U
                                        : (UINT32_C(1) << dimension) - 1U);
}

// Sealing computes explicit canonical encodings; native object padding is not
// part of any digest and therefore cannot become an accidental ABI/save format.
void seal_metric_v1(MetricReceiptV1& value) noexcept;
void seal_law_v1(LawReceiptV1& value) noexcept;
void seal_material_v1(MaterialReceiptV1& value) noexcept;
void seal_field_v1(FieldReceiptV1& value) noexcept;
void seal_boundary_v1(BoundaryReceiptV1& value) noexcept;
void seal_causal_v1(CausalReceiptV1& value) noexcept;
void seal_context_v1(WaveTransportContextV1& value) noexcept;

[[nodiscard]] std::uint64_t digest_metric_v1(const MetricReceiptV1& value) noexcept;
[[nodiscard]] std::uint64_t digest_law_v1(const LawReceiptV1& value) noexcept;
[[nodiscard]] std::uint64_t digest_material_v1(const MaterialReceiptV1& value) noexcept;
[[nodiscard]] std::uint64_t digest_field_v1(const FieldReceiptV1& value) noexcept;
[[nodiscard]] std::uint64_t digest_boundary_v1(const BoundaryReceiptV1& value) noexcept;
[[nodiscard]] std::uint64_t digest_causal_v1(const CausalReceiptV1& value) noexcept;
[[nodiscard]] std::uint64_t digest_context_v1(const WaveTransportContextV1& value) noexcept;

[[nodiscard]] WaveTransportStatusV1 validate_context_v1(
    const WaveTransportContextV1& value,
    ContextAdmissionReceiptV1& receipt) noexcept;

// On every failure, including cancellation, output remains byte-for-byte
// unchanged.  The returned observations are copied derived views and contain
// no canonical law, material, field, or boundary authority.
[[nodiscard]] WaveTransportStatusV1 transport_v1(
    const WaveTransportContextV1& context, const ContextAdmissionReceiptV1& admission,
    const WavePacketBatchV1& packets, const WaveInteractionBatchV1& interactions,
    const WaveExecutionControlV1& control, WaveObservationBatchV1& output) noexcept;

}  // namespace latticewake::physics::transport::waves::v1
