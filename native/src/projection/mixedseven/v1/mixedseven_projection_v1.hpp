#pragma once

#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::projection::mixedseven::v1 {

// This is a copied, semantic D4 view contract.  It deliberately does not
// include Simulation, an actor pointer, a renderer object, or an intent
// boundary.  A future presenter may translate this image into a ScenePacket;
// it cannot use the image to mutate the canonical resident state.
constexpr std::uint32_t kMixedSevenProjectionContractVersionV1 = 1U;
constexpr std::size_t kMixedSevenRoleCountV1 =
    sim::state::mixed_resident::kMixedResidentActiveCountV1;
constexpr std::size_t kMixedSevenCoordinatePlaneCountV1 = 4U;
constexpr std::size_t kMixedSevenPortalCountV1 = 1U;
constexpr std::size_t kMixedSevenTellCountV1 = kMixedSevenRoleCountV1;
constexpr std::size_t kMixedSevenDescriptorCapacityV1 =
    kMixedSevenRoleCountV1 + kMixedSevenCoordinatePlaneCountV1 +
    kMixedSevenPortalCountV1 + kMixedSevenTellCountV1;
// The budget reserves the resident validator's declared ceiling plus one
// unit for each fixed descriptor.  This remains bounded even when a future
// implementation elects to spend the full validation allowance.
constexpr std::uint16_t kMixedSevenProjectionMinimumWorkV1 = 147U;
constexpr std::uint16_t kMixedSevenProjectionMaximumWorkV1 = 256U;
constexpr std::uint8_t kMixedSevenProjectionDimensionV1 = 4U;
constexpr std::uint32_t kMixedSevenMaximumPortalCostUnitsV1 = 1000000U;
constexpr std::uint16_t kMixedSevenMaximumUncertaintyBasisPointsV1 = 10000U;
constexpr std::uint16_t kMixedSevenPresentationCatalogReceiptWorkV1 = 32U;

enum class MixedSevenProjectionStatusV1 : std::uint8_t {
  Published = 0U,
  Cancelled,
  InvalidRequest,
  UnsupportedContractVersion,
  InvalidBudget,
  InvalidConfiguration,
  ConfigurationMismatch,
  StaleOrForgedState,
  StaleOrForgedReceipt,
  InvalidRolePin,
  InvalidCoordinatePlanePin,
  InvalidPortalPin,
  InvalidTellPin,
  DuplicateIdentity,
  ArithmeticOverflow,
  CapacityExceeded,
};

enum class MixedSevenAccessibilityModeV1 : std::uint8_t {
  Standard = 0U,
  HighContrast = 1U,
  ReducedMotion = 2U,
  AudioFirst = 3U,
};

enum class MixedSevenDescriptorKindV1 : std::uint8_t {
  Empty = 0U,
  Resident = 1U,
  CoordinatePlane = 2U,
  Portal = 3U,
  Tell = 4U,
};

enum MixedSevenDescriptorFlagV1 : std::uint16_t {
  MixedSevenDescriptorActiveV1 = UINT16_C(1) << 0U,
  MixedSevenDescriptorVisibleV1 = UINT16_C(1) << 1U,
  MixedSevenDescriptorHighContrastV1 = UINT16_C(1) << 2U,
  MixedSevenDescriptorReducedMotionV1 = UINT16_C(1) << 3U,
  MixedSevenDescriptorAudioFirstV1 = UINT16_C(1) << 4U,
  MixedSevenDescriptorRetiredV1 = UINT16_C(1) << 5U,
  MixedSevenDescriptorBossV1 = UINT16_C(1) << 6U,
  MixedSevenDescriptorPreviewV1 = UINT16_C(1) << 7U,
  MixedSevenDescriptorReadableTellV1 = UINT16_C(1) << 8U,
  MixedSevenDescriptorDestinationKnownV1 = UINT16_C(1) << 9U,
  MixedSevenDescriptorReturnPolicyV1 = UINT16_C(1) << 10U,
  MixedSevenDescriptorUncertainV1 = UINT16_C(1) << 11U,
};

// These IDs are supplied by the admitted presentation/catalog proposal.  A
// projection builder never guesses a champion name, ghost lineage, boss
// phase, or sound from a numeric stable identity.
struct MixedSevenVisualPinV1 final {
  std::uint32_t silhouette_id = 0U;
  std::uint32_t accessibility_pattern_id = 0U;
  std::uint32_t audio_id = 0U;
  std::uint32_t text_id = 0U;
  std::uint32_t haptic_id = 0U;
  std::uint32_t reduced_motion_id = 0U;
  std::uint32_t audio_first_id = 0U;

  friend constexpr bool operator==(const MixedSevenVisualPinV1&,
                                   const MixedSevenVisualPinV1&) = default;
};

struct MixedSevenRoleVisualPinV1 final {
  std::uint64_t stable_identity = 0U;
  std::uint64_t source_head = 0U;
  MixedSevenVisualPinV1 visual{};

  friend constexpr bool operator==(const MixedSevenRoleVisualPinV1&,
                                   const MixedSevenRoleVisualPinV1&) = default;
};

struct MixedSevenCoordinatePlanePinV1 final {
  std::uint64_t stable_identity = 0U;
  std::uint64_t source_head = 0U;
  std::uint64_t axis_id = 0U;
  std::uint8_t axis_index = 0U;
  std::array<std::uint8_t, 7U> reserved{};
  MixedSevenVisualPinV1 visual{};

  friend constexpr bool operator==(const MixedSevenCoordinatePlanePinV1&,
                                   const MixedSevenCoordinatePlanePinV1&) =
      default;
};

struct MixedSevenPortalPinV1 final {
  std::uint64_t stable_identity = 0U;
  std::uint64_t source_head = 0U;
  std::uint64_t topology_head = 0U;
  std::uint64_t source_coordinate_head = 0U;
  std::uint64_t destination_coordinate_head = 0U;
  std::uint64_t source_reference_frame_id = 0U;
  std::uint64_t destination_reference_frame_id = 0U;
  std::uint64_t destination_head = 0U;
  std::uint64_t source_node_id = 0U;
  std::uint64_t destination_node_id = 0U;
  std::uint64_t return_node_id = 0U;
  std::uint64_t return_coordinate_head = 0U;
  std::uint64_t return_reference_frame_id = 0U;
  std::uint64_t expires_at_tick = 0U;
  std::uint32_t risk_basis_points = 0U;
  std::uint32_t traversal_cost_units = 0U;
  std::uint32_t return_cost_units = 0U;
  std::uint16_t uncertainty_basis_points = 0U;
  std::uint8_t enabled = 0U;
  enum class ReturnPolicyV1 : std::uint8_t {
    None = 0U,
    OneWay = 1U,
    ReturnToSource = 2U,
    ReturnToAnchor = 3U,
    Bidirectional = 4U,
  };
  ReturnPolicyV1 return_policy = ReturnPolicyV1::None;
  std::array<std::uint8_t, 2U> reserved{};
  std::array<std::int64_t, kMixedSevenProjectionDimensionV1> source_axes{};
  std::array<std::int64_t, kMixedSevenProjectionDimensionV1> destination_axes{};
  std::array<std::int64_t, kMixedSevenProjectionDimensionV1> return_axes{};
  MixedSevenVisualPinV1 visual{};

  friend constexpr bool operator==(const MixedSevenPortalPinV1&,
                                   const MixedSevenPortalPinV1&) = default;
};

struct MixedSevenTellPinV1 final {
  std::uint64_t stable_identity = 0U;
  std::uint64_t source_head = 0U;
  std::uint8_t target_lane = 0U;
  std::uint8_t enabled = 0U;
  std::uint16_t severity_basis_points = 0U;
  std::uint32_t lead_ticks = 0U;
  std::array<std::uint8_t, 4U> reserved{};
  MixedSevenVisualPinV1 visual{};

  friend constexpr bool operator==(const MixedSevenTellPinV1&,
                                   const MixedSevenTellPinV1&) = default;
};

// `state_context` is the exact context used to seal the resident receipt.
// The other heads are independent presentation sub-catalog pins.  They are
// copied into the output and are never treated as Simulation authority.
struct MixedSevenProjectionConfigPinsV1 final {
  std::uint32_t contract_version = kMixedSevenProjectionContractVersionV1;
  std::uint32_t structure_size = sizeof(MixedSevenProjectionConfigPinsV1);
  sim::state::mixed_resident::MixedResidentImportContextV1 state_context{};
  std::uint64_t configuration_head = 0U;
  std::uint64_t coordinate_plane_head = 0U;
  std::uint64_t portal_catalog_head = 0U;
  std::uint64_t portal_topology_head = 0U;
  std::uint64_t tell_catalog_head = 0U;
  std::uint32_t reduced_motion_policy_id = 0U;
  std::uint32_t audio_first_policy_id = 0U;
  MixedSevenAccessibilityModeV1 accessibility_mode =
      MixedSevenAccessibilityModeV1::Standard;
  std::uint8_t coordinate_plane_count =
      static_cast<std::uint8_t>(kMixedSevenCoordinatePlaneCountV1);
  std::uint8_t portal_count = static_cast<std::uint8_t>(kMixedSevenPortalCountV1);
  std::uint8_t tell_count = static_cast<std::uint8_t>(kMixedSevenTellCountV1);
  std::array<MixedSevenRoleVisualPinV1, kMixedSevenRoleCountV1> roles{};
  std::array<MixedSevenCoordinatePlanePinV1,
             kMixedSevenCoordinatePlaneCountV1>
      coordinate_planes{};
  std::array<MixedSevenPortalPinV1, kMixedSevenPortalCountV1> portals{};
  std::array<MixedSevenTellPinV1, kMixedSevenTellCountV1> tells{};
  std::array<std::uint8_t, 4U> reserved{};

};

// A presentation catalog is admitted separately from the resident state.
// The receipt commits the complete fixed-capacity pin image through
// `canonical_digest` and then seals the receipt fields themselves with
// `receipt_digest`.  A caller cannot change a pin and reuse an old receipt.
struct MixedSevenPresentationCatalogReceiptV1 final {
  std::uint32_t contract_version = kMixedSevenProjectionContractVersionV1;
  std::uint32_t canonical_size = sizeof(MixedSevenProjectionConfigPinsV1);
  std::uint64_t canonical_digest = 0U;
  std::uint64_t receipt_digest = 0U;
  std::uint64_t configuration_head = 0U;
  std::uint64_t coordinate_plane_head = 0U;
  std::uint64_t portal_catalog_head = 0U;
  std::uint64_t portal_topology_head = 0U;
  std::uint64_t tell_catalog_head = 0U;
  std::uint32_t reduced_motion_policy_id = 0U;
  std::uint32_t audio_first_policy_id = 0U;
  std::uint8_t role_count = 0U;
  std::uint8_t coordinate_plane_count = 0U;
  std::uint8_t portal_count = 0U;
  std::uint8_t tell_count = 0U;
  std::uint16_t work_units = 0U;
  std::array<std::uint8_t, 6U> reserved{};

  friend constexpr bool operator==(
      const MixedSevenPresentationCatalogReceiptV1&,
      const MixedSevenPresentationCatalogReceiptV1&) = default;
};

struct MixedSevenSceneDescriptorV1 final {
  std::uint64_t stable_identity = 0U;
  std::uint64_t source_head = 0U;
  std::uint64_t coordinate_head = 0U;
  std::uint64_t reference_frame_id = 0U;
  MixedSevenDescriptorKindV1 kind = MixedSevenDescriptorKindV1::Empty;
  sim::state::mixed_resident::ResidentRoleV1 role =
      static_cast<sim::state::mixed_resident::ResidentRoleV1>(0U);
  sim::state::mixed_resident::ResidentTeamV1 team =
      static_cast<sim::state::mixed_resident::ResidentTeamV1>(0U);
  std::uint8_t ordinal = 0U;
  std::uint8_t axis_index = 0U;
  std::uint16_t flags = 0U;
  std::array<std::int64_t, kMixedSevenProjectionDimensionV1> axes{};
  std::array<std::int64_t, kMixedSevenProjectionDimensionV1> destination_axes{};
  std::array<std::int64_t, kMixedSevenProjectionDimensionV1> return_axes{};
  std::uint32_t current_health = 0U;
  std::uint32_t maximum_health = 0U;
  std::uint32_t status_mask = 0U;
  std::uint32_t severity_basis_points = 0U;
  std::uint32_t lead_ticks = 0U;
  std::uint32_t traversal_cost_units = 0U;
  std::uint32_t return_cost_units = 0U;
  std::uint16_t uncertainty_basis_points = 0U;
  MixedSevenPortalPinV1::ReturnPolicyV1 return_policy =
      MixedSevenPortalPinV1::ReturnPolicyV1::None;
  std::uint8_t reserved0 = 0U;
  std::uint64_t destination_head = 0U;
  std::uint64_t topology_head = 0U;
  std::uint64_t source_coordinate_head = 0U;
  std::uint64_t destination_coordinate_head = 0U;
  std::uint64_t source_reference_frame_id = 0U;
  std::uint64_t destination_reference_frame_id = 0U;
  std::uint64_t expires_at_tick = 0U;
  std::uint64_t return_node_id = 0U;
  std::uint64_t return_coordinate_head = 0U;
  std::uint64_t return_reference_frame_id = 0U;
  std::uint64_t source_node_id = 0U;
  std::uint64_t destination_node_id = 0U;
  std::uint64_t source_identity = 0U;
  std::uint8_t enabled = 0U;
  std::array<std::uint8_t, 7U> reserved1{};
  MixedSevenVisualPinV1 visual{};

  friend constexpr bool operator==(const MixedSevenSceneDescriptorV1&,
                                   const MixedSevenSceneDescriptorV1&) =
      default;
};

struct MixedSevenProjectionSnapshotV1 final {
  std::uint32_t contract_version = kMixedSevenProjectionContractVersionV1;
  std::uint32_t structure_size = sizeof(MixedSevenProjectionSnapshotV1);
  std::uint64_t source_generation = 0U;
  std::uint64_t simulation_tick = 0U;
  std::uint64_t canonical_state_digest = 0U;
  std::uint64_t state_receipt_digest = 0U;
  std::uint64_t configuration_digest = 0U;
  std::uint64_t presentation_receipt_digest = 0U;
  std::uint64_t projection_digest = 0U;
  std::uint64_t universe_id = 0U;
  std::uint64_t world_id = 0U;
  std::uint64_t axis_schema_digest = 0U;
  std::uint8_t dimension = 0U;
  std::uint8_t descriptor_count = 0U;
  MixedSevenAccessibilityModeV1 accessibility_mode =
      MixedSevenAccessibilityModeV1::Standard;
  std::uint32_t reduced_motion_policy_id = 0U;
  std::uint32_t audio_first_policy_id = 0U;
  std::array<std::uint8_t, 5U> reserved{};
  std::array<MixedSevenSceneDescriptorV1, kMixedSevenDescriptorCapacityV1>
      descriptors{};

  friend constexpr bool operator==(const MixedSevenProjectionSnapshotV1&,
                                   const MixedSevenProjectionSnapshotV1&) =
      default;
};

struct MixedSevenProjectionRequestV1 final {
  const sim::state::mixed_resident::MixedResidentStateV1* state = nullptr;
  const sim::state::mixed_resident::MixedResidentValidationReceiptV1*
      state_receipt = nullptr;
  const MixedSevenPresentationCatalogReceiptV1* catalog_receipt = nullptr;
  MixedSevenProjectionConfigPinsV1 config{};
  std::uint16_t work_ceiling = kMixedSevenProjectionMinimumWorkV1;
  std::uint8_t cancellation_requested = 0U;
  std::array<std::uint8_t, 5U> reserved{};
};

[[nodiscard]] std::uint64_t mixed_seven_projection_config_digest_v1(
    const MixedSevenProjectionConfigPinsV1& config) noexcept;
void seal_mixed_seven_presentation_catalog_receipt_v1(
    const MixedSevenProjectionConfigPinsV1& config,
    MixedSevenPresentationCatalogReceiptV1& receipt) noexcept;
[[nodiscard]] bool verify_mixed_seven_presentation_catalog_receipt_v1(
    const MixedSevenProjectionConfigPinsV1& config,
    const MixedSevenPresentationCatalogReceiptV1& receipt) noexcept;
[[nodiscard]] std::uint64_t mixed_seven_projection_digest_v1(
    const MixedSevenProjectionSnapshotV1& snapshot) noexcept;

// The builder consumes an immutable state/receipt pair and copies every
// scalar needed by a presenter into `output`.  `output` is unchanged for all
// non-Published statuses, including cancellation and budget exhaustion.
[[nodiscard]] MixedSevenProjectionStatusV1
build_mixed_seven_projection_v1(
    const MixedSevenProjectionRequestV1& request,
    MixedSevenProjectionSnapshotV1& output) noexcept;

static_assert(std::is_standard_layout_v<MixedSevenProjectionConfigPinsV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenProjectionConfigPinsV1>);
static_assert(std::is_standard_layout_v<MixedSevenPresentationCatalogReceiptV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenPresentationCatalogReceiptV1>);
static_assert(std::is_standard_layout_v<MixedSevenSceneDescriptorV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenSceneDescriptorV1>);
static_assert(std::is_standard_layout_v<MixedSevenProjectionSnapshotV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenProjectionSnapshotV1>);
static_assert(kMixedSevenDescriptorCapacityV1 == 19U);
static_assert(sizeof(MixedSevenProjectionSnapshotV1) <= 16U * 1024U);

}  // namespace latticewake::projection::mixedseven::v1
