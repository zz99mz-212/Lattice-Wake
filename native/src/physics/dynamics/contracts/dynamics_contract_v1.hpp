#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::dynamics::contracts {

// E1 contract only.  This is data admitted for a future deterministic D4
// rigid-body solver; it neither advances a Simulation nor resolves contacts.
constexpr std::uint32_t kDynamicsContractVersionV1 = 1;
constexpr std::uint8_t kMinimumOperationalDimensionV1 = 4;
constexpr std::uint8_t kMaximumOperationalDimensionV1 = 12;
constexpr std::size_t kMaximumAxesV1 = 12;
constexpr std::size_t kMaximumPlanesV1 = 66;
constexpr std::size_t kMaximumBodiesV1 = 32;
constexpr std::size_t kMaximumContactsV1 = 128;
constexpr std::size_t kMaximumMaterialsV1 = 32;
constexpr std::size_t kMaximumUnitsV1 = 8;
constexpr std::uint32_t kCanonicalTickHzV1 = 60;
constexpr std::uint8_t kMinimumSubstepsV1 = 2;
constexpr std::uint8_t kMaximumSubstepsV1 = 4;
constexpr std::uint8_t kMinimumSolverIterationsV1 = 2;
constexpr std::uint8_t kMaximumSolverIterationsV1 = 4;
constexpr std::uint8_t kFixedPointFractionalBitsV1 = 32;
constexpr std::int64_t kFixedPointOneV1 = INT64_C(1) << kFixedPointFractionalBitsV1;
constexpr std::uint32_t kMaximumLawCanonicalBytesV1 = 4096;
constexpr std::uint32_t kMaximumBodySetCanonicalBytesV1 = 98304;
constexpr std::uint32_t kMaximumMaterialSetCanonicalBytesV1 = 8192;
constexpr std::uint32_t kMaximumContactSetCanonicalBytesV1 = 32768;

// Every physical scalar in this contract is signed Q32.32.  UnitDefinitionV1
// gives its exact positive rational scale against the law's declared base
// system; no IEEE floating point enters canonical dynamics data.
enum class UnitKindV1 : std::uint8_t {
  Length = 1,
  Mass,
  Time,
  Velocity,
  Force,
  AngularRate,
  Compliance,
  Damping,
};

enum class ShapeKindV1 : std::uint8_t { Hypersphere = 1, Hyperbox = 2 };
enum class BroadphasePolicyV1 : std::uint8_t { StableSweepAndPrune = 1 };
enum class CcdPolicyV1 : std::uint8_t { ConservativeAdvancement = 1 };
enum class DerivedDetailTierV1 : std::uint8_t { Consumer = 1, Prosumer = 2 };

struct UnitDefinitionV1 {
  std::uint32_t unit_id = 0;
  UnitKindV1 kind = static_cast<UnitKindV1>(0);
  std::uint8_t q_fractional_bits = 0;
  std::uint16_t reserved0 = 0;
  std::uint64_t scale_numerator = 0;
  std::uint64_t scale_denominator = 0;
};

struct MetricDefinitionV1 {
  std::uint64_t metric_id = 0;
  std::uint64_t metric_head = 0;
  std::uint8_t dimension = 0;
  std::array<std::uint8_t, 7> reserved{};
  // Diagonal positive Q32.32 metric coefficients in canonical axis order.
  std::array<std::int64_t, kMaximumAxesV1> diagonal_q32{};
};

struct DynamicsLawV1 {
  std::uint32_t contract_version = kDynamicsContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t law_id = 0;
  std::uint64_t law_generation = 0;
  std::uint64_t law_head = 0;
  std::uint64_t parent_law_head = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t axis_schema_digest = 0;
  std::uint64_t coordinate_head = 0;
  std::uint64_t reference_frame_id = 0;
  std::uint64_t axis_ablation_receipt_id = 0;
  std::uint16_t operational_axis_mask = 0;
  std::uint8_t dimension = 0;
  std::uint8_t substeps = 0;
  std::uint8_t solver_iterations = 0;
  std::array<std::uint8_t, 3> reserved0{};
  std::uint32_t tick_hz = 0;
  std::uint32_t length_unit_id = 0;
  std::uint32_t mass_unit_id = 0;
  std::uint32_t time_unit_id = 0;
  std::uint32_t velocity_unit_id = 0;
  std::uint32_t force_unit_id = 0;
  std::uint32_t angular_rate_unit_id = 0;
  std::uint32_t compliance_unit_id = 0;
  std::uint32_t damping_unit_id = 0;
  MetricDefinitionV1 metric{};
  BroadphasePolicyV1 broadphase = static_cast<BroadphasePolicyV1>(0);
  CcdPolicyV1 ccd = static_cast<CcdPolicyV1>(0);
  std::array<std::uint8_t, 6> reserved1{};
  std::array<UnitDefinitionV1, kMaximumUnitsV1> units{};
  std::uint32_t max_bodies = 0;
  std::uint32_t max_contacts = 0;
  std::uint32_t max_broadphase_pairs = 0;
  std::uint32_t max_ccd_work_units = 0;
  std::array<std::uint8_t, 16> reserved2{};
};

struct ShapeDescriptorV1 {
  ShapeKindV1 kind = static_cast<ShapeKindV1>(0);
  std::uint8_t dimension = 0;
  std::uint16_t reserved0 = 0;
  std::uint32_t length_unit_id = 0;
  // Hyperspheres use positive radius and zero extents.  Hyperboxes use zero
  // radius and positive active-axis half extents.
  std::int64_t radius_q32 = 0;
  std::array<std::int64_t, kMaximumAxesV1> half_extents_q32{};
};

// An orientation in D dimensions is an orthogonal D x D Q32.32 frame.  Its
// angular velocity is a bivector indexed lexicographically by (axis_i,axis_j)
// for i < j, yielding D(D-1)/2 active plane components.
struct NDimensionalOrientationV1 {
  std::uint8_t dimension = 0;
  std::array<std::uint8_t, 7> reserved{};
  std::array<std::int64_t, kMaximumAxesV1 * kMaximumAxesV1> frame_q32{};
  std::array<std::int64_t, kMaximumPlanesV1> angular_velocity_q32{};
};

struct BodyStateV1 {
  std::uint64_t body_id = 0;
  std::uint64_t stable_order_key = 0;
  std::uint64_t law_head = 0;
  std::uint64_t coordinate_head = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t reference_frame_id = 0;
  std::uint32_t material_id = 0;
  std::uint32_t length_unit_id = 0;
  std::uint32_t mass_unit_id = 0;
  std::uint32_t velocity_unit_id = 0;
  std::uint32_t force_unit_id = 0;
  std::uint32_t angular_rate_unit_id = 0;
  std::uint8_t dimension = 0;
  std::array<std::uint8_t, 3> reserved0{};
  std::int64_t mass_q32 = 0;
  std::int64_t inverse_mass_q32 = 0;
  std::array<std::int64_t, kMaximumAxesV1> position_q32{};
  std::array<std::int64_t, kMaximumAxesV1> velocity_q32{};
  std::array<std::int64_t, kMaximumAxesV1> force_q32{};
  ShapeDescriptorV1 shape{};
  NDimensionalOrientationV1 orientation{};
  std::array<std::uint8_t, 16> reserved1{};
};

struct MaterialV1 {
  std::uint32_t material_id = 0;
  std::uint32_t reserved0 = 0;
  std::uint64_t law_head = 0;
  std::uint64_t stable_order_key = 0;
  // Friction and restitution are dimensionless Q32.32. Compliance and
  // damping use the law-pinned compliance and damping units respectively.
  std::int64_t friction_q32 = 0;
  std::int64_t restitution_q32 = 0;
  std::int64_t compliance_q32 = 0;
  std::int64_t damping_q32 = 0;
  std::array<std::uint8_t, 16> reserved1{};
};

struct ContactV1 {
  std::uint64_t contact_id = 0;
  std::uint64_t stable_order_key = 0;
  std::uint64_t law_head = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t body_a_id = 0;
  std::uint64_t body_b_id = 0;
  std::uint8_t dimension = 0;
  std::array<std::uint8_t, 7> reserved0{};
  std::int64_t penetration_q32 = 0;
  std::array<std::int64_t, kMaximumAxesV1> normal_q32{};
  std::array<std::uint8_t, 16> reserved1{};
};

struct BodySetV1 {
  std::uint32_t contract_version = kDynamicsContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint32_t body_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<BodyStateV1, kMaximumBodiesV1> bodies{};
};

struct MaterialSetV1 {
  std::uint32_t contract_version = kDynamicsContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint32_t material_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<MaterialV1, kMaximumMaterialsV1> materials{};
};

struct ContactSetV1 {
  std::uint32_t contract_version = kDynamicsContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint32_t contact_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<ContactV1, kMaximumContactsV1> contacts{};
};

// Hardware may choose a derived presentation/diagnostic detail tier. It is
// deliberately outside every canonical digest and cannot alter rules, order,
// body/contact budgets, or solver policy.
struct DerivedDetailRequestV1 {
  DerivedDetailTierV1 tier = static_cast<DerivedDetailTierV1>(0);
  std::array<std::uint8_t, 7> reserved0{};
  std::uint64_t law_digest = 0;
  std::uint32_t requested_visual_detail = 0;
  std::uint32_t reserved1 = 0;
};

struct DynamicsApplicationContextV1 {
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t axis_schema_digest = 0;
  std::uint64_t coordinate_head = 0;
  std::uint64_t reference_frame_id = 0;
  std::uint64_t metric_head = 0;
  std::uint64_t active_law_head = 0;
};

enum class DynamicsStatusV1 : std::uint8_t {
  Ready = 0,
  UnsupportedContractVersion,
  ReservedNonZero,
  InvalidIdentifier,
  InvalidDimension,
  AxisAblationRejected,
  InvalidUnit,
  UnitMismatch,
  InvalidMetric,
  InvalidTickPolicy,
  InvalidSolverBudget,
  InvalidBroadphasePolicy,
  InvalidCcdPolicy,
  FixedPointRangeOverflow,
  NonCanonicalSize,
  NonCanonicalDigest,
  CapacityExceeded,
  DuplicateOrUnsortedOrderKey,
  StaleLawHead,
  StaleCoordinateHead,
  StaleMetricHead,
  ForeignApplicationContext,
  InvalidShape,
  InvalidBody,
  InvalidOrientation,
  InvalidMaterial,
  InvalidContact,
  UnknownReference,
  InvalidReceipt,
  Cancelled,
};

struct DynamicsValidationReceiptV1 {
  DynamicsStatusV1 status = DynamicsStatusV1::InvalidReceipt;
  std::uint8_t reserved0[7]{};
  std::uint64_t law_id = 0;
  std::uint64_t law_generation = 0;
  std::uint64_t law_head = 0;
  std::uint64_t law_digest = 0;
  std::uint64_t context_digest = 0;
  std::uint64_t receipt_digest = 0;

  friend constexpr bool operator==(const DynamicsValidationReceiptV1&,
                                   const DynamicsValidationReceiptV1&) = default;
};

struct DynamicsAdmissionReceiptV1 {
  DynamicsStatusV1 status = DynamicsStatusV1::InvalidReceipt;
  std::uint8_t reserved0[7]{};
  std::uint64_t law_head = 0;
  std::uint64_t law_digest = 0;
  std::uint64_t body_set_digest = 0;
  std::uint64_t material_set_digest = 0;
  std::uint64_t contact_set_digest = 0;
  std::uint64_t receipt_digest = 0;
};

[[nodiscard]] std::uint32_t canonical_law_size_v1(const DynamicsLawV1& value) noexcept;
[[nodiscard]] std::uint64_t canonical_law_digest_v1(const DynamicsLawV1& value) noexcept;
void seal_law_v1(DynamicsLawV1& value) noexcept;
[[nodiscard]] std::uint32_t canonical_body_set_size_v1(const BodySetV1& value) noexcept;
[[nodiscard]] std::uint64_t canonical_body_set_digest_v1(const BodySetV1& value) noexcept;
void seal_body_set_v1(BodySetV1& value) noexcept;
[[nodiscard]] std::uint32_t canonical_material_set_size_v1(const MaterialSetV1& value) noexcept;
[[nodiscard]] std::uint64_t canonical_material_set_digest_v1(const MaterialSetV1& value) noexcept;
void seal_material_set_v1(MaterialSetV1& value) noexcept;
[[nodiscard]] std::uint32_t canonical_contact_set_size_v1(const ContactSetV1& value) noexcept;
[[nodiscard]] std::uint64_t canonical_contact_set_digest_v1(const ContactSetV1& value) noexcept;
void seal_contact_set_v1(ContactSetV1& value) noexcept;

[[nodiscard]] DynamicsStatusV1 validate_law_v1(const DynamicsLawV1& law) noexcept;
[[nodiscard]] DynamicsValidationReceiptV1 validate_law_v1(
    const DynamicsLawV1& law, const DynamicsApplicationContextV1& context) noexcept;
[[nodiscard]] DynamicsStatusV1 validate_detail_request_v1(
    const DynamicsLawV1& law, const DerivedDetailRequestV1& request) noexcept;

// Writes output only on Ready. Cancellation and every rejection leave the
// caller's output byte-for-byte unchanged; this is the future solver's atomic
// admission seam.
[[nodiscard]] DynamicsStatusV1 admit_dynamics_state_v1(
    const DynamicsLawV1& law, const DynamicsApplicationContextV1& context,
    const DynamicsValidationReceiptV1& law_receipt, const BodySetV1& bodies,
    const MaterialSetV1& materials, const ContactSetV1& contacts,
    bool cancellation_requested, DynamicsAdmissionReceiptV1& output) noexcept;

static_assert(std::is_standard_layout_v<DynamicsLawV1> &&
              std::is_trivially_copyable_v<DynamicsLawV1>);
static_assert(std::is_standard_layout_v<BodySetV1> &&
              std::is_trivially_copyable_v<BodySetV1>);
static_assert(sizeof(BodySetV1) <= kMaximumBodySetCanonicalBytesV1);
static_assert(sizeof(ContactSetV1) <= kMaximumContactSetCanonicalBytesV1);

}  // namespace latticewake::physics::dynamics::contracts
