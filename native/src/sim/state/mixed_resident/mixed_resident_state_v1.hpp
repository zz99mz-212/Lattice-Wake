#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::state::mixed_resident {

// Canonical fixed-capacity state for the opt-in MixedSeven D4 profile. The
// legacy pair remains a distinct profile; Simulation owns and hashes exactly
// one admitted profile and transports this image through save/replay.
constexpr std::uint32_t kMixedResidentStateContractVersionV1 = 1;
constexpr std::uint8_t kMixedResidentDimensionV1 = 4;
constexpr std::size_t kMixedResidentCapacityV1 = 8;
constexpr std::size_t kMixedResidentActiveCountV1 = 7;
constexpr std::uint8_t kMixedResidentReservedLaneV1 = 7;
constexpr std::uint16_t kMixedResidentValidationWorkCeilingV1 = 128;
constexpr std::uint32_t kMixedResidentMaximumCanonicalBytesV1 = 8192;
constexpr std::uint32_t kStatusRetiredBitV1 = UINT32_C(1) << 0U;

enum class ResidentRoleV1 : std::uint8_t {
  Wayfarer = 0,
  AlliedChampion = 1,
  OrdinaryHostile = 2,
  EnemyChampion = 3,
  Echo = 4,
  BossComponentA = 5,
  BossComponentB = 6,
};

enum class ResidentTeamV1 : std::uint8_t {
  Wayfarer = 1,
  Allied = 2,
  Hostile = 3,
  Boss = 4,
};

struct MixedResidentCatalogHeadsV1 final {
  std::uint64_t configuration_head = 0;
  std::uint64_t content_catalog_head = 0;
  std::uint64_t faction_catalog_head = 0;
  std::uint64_t doctrine_catalog_head = 0;
  std::uint64_t embodiment_catalog_head = 0;
  std::uint64_t status_catalog_head = 0;
};

struct D4CoordinateStateV1 final {
  std::uint64_t coordinate_head = 0;
  std::uint64_t reference_frame_id = 0;
  std::array<std::int64_t, kMixedResidentDimensionV1> axes{};
};

struct HealthStatusStateV1 final {
  std::uint32_t current_health = 0;
  std::uint32_t maximum_health = 0;
  std::uint32_t status_mask = 0;
  std::uint32_t reserved0 = 0;
  std::uint64_t status_head = 0;
};

// These witnesses make a two-component boss explicit. No ordinary resident
// can acquire boss ancestry by setting a parent field; retired components are
// represented, never erased, and cannot be marked active.
struct BossPhaseWitnessV1 final {
  std::uint64_t parent_identity = 0;
  std::uint64_t phase_head = 0;
  std::uint32_t phase_generation = 0;
  std::uint8_t component_ordinal = 0;
  std::uint8_t active = 0;
  std::uint8_t retired = 0;
  std::uint8_t reserved0 = 0;
};

struct MixedResidentLaneV1 final {
  std::uint64_t stable_identity = 0;
  std::uint64_t faction_binding_identity = 0;
  std::uint64_t content_binding_head = 0;
  std::uint64_t faction_binding_head = 0;
  std::uint64_t doctrine_binding_head = 0;
  std::uint64_t embodiment_binding_head = 0;
  std::uint64_t issuer_sequence = 0;
  std::uint64_t issuer_sequence_head = 0;
  D4CoordinateStateV1 coordinate{};
  HealthStatusStateV1 health_status{};
  BossPhaseWitnessV1 boss{};
  ResidentRoleV1 role = static_cast<ResidentRoleV1>(0);
  ResidentTeamV1 team = static_cast<ResidentTeamV1>(0);
  std::uint8_t lane = 0;
  std::uint8_t reserved0 = 0;
  std::array<std::uint8_t, 16> reserved1{};
};

struct MixedResidentStateV1 final {
  std::uint32_t contract_version = kMixedResidentStateContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  MixedResidentCatalogHeadsV1 heads{};
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t axis_schema_digest = 0;
  std::uint64_t state_tick = 0;
  std::uint8_t dimension = 0;
  std::uint8_t active_lane_count = 0;
  std::array<std::uint8_t, 6> reserved{};
  std::array<MixedResidentLaneV1, kMixedResidentCapacityV1> lanes{};
};

struct MixedResidentImportContextV1 final {
  MixedResidentCatalogHeadsV1 expected_heads{};
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t axis_schema_digest = 0;
};

enum class MixedResidentStateStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidRequest,
  UnsupportedContractVersion,
  ReservedNonZero,
  InvalidIdentity,
  InvalidDimension,
  InvalidCount,
  InvalidHeads,
  CatalogHeadMismatch,
  InvalidRoleLane,
  InvalidTeam,
  DuplicateIdentity,
  SharedFactionBindingIdentity,
  HiddenIssuerLane,
  InvalidCoordinate,
  InvalidHealthStatus,
  InvalidBossWitness,
  BossLaundering,
  NonCanonicalSize,
  NonCanonicalDigest,
  InvalidReceipt,
  WorkCeilingExceeded,
};

struct MixedResidentValidationReceiptV1 final {
  std::uint32_t contract_version = kMixedResidentStateContractVersionV1;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  MixedResidentStateStatusV1 status = MixedResidentStateStatusV1::InvalidReceipt;
  std::array<std::uint8_t, 7> reserved{};
  std::uint64_t state_digest = 0;
  std::uint64_t context_digest = 0;
  std::uint16_t work_units = 0;
  std::array<std::uint8_t, 6> reserved1{};
};

struct MixedResidentImportRequestV1 final {
  const MixedResidentStateV1* source = nullptr;
  MixedResidentImportContextV1 context{};
  std::uint16_t work_ceiling = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 5> reserved{};
};

struct MixedResidentImportResultV1 final {
  MixedResidentStateV1 state{};
  MixedResidentValidationReceiptV1 receipt{};
};

[[nodiscard]] std::uint32_t canonical_mixed_resident_state_size_v1(
    const MixedResidentStateV1& state) noexcept;
[[nodiscard]] std::uint64_t canonical_mixed_resident_state_digest_v1(
    const MixedResidentStateV1& state) noexcept;
void seal_mixed_resident_state_v1(MixedResidentStateV1& state) noexcept;
[[nodiscard]] MixedResidentStateStatusV1 validate_mixed_resident_state_v1(
    const MixedResidentStateV1& state,
    const MixedResidentImportContextV1& context) noexcept;
[[nodiscard]] MixedResidentValidationReceiptV1 validate_mixed_resident_state_v1(
    const MixedResidentStateV1& state,
    const MixedResidentImportContextV1& context, std::uint16_t work_ceiling) noexcept;

// Copy-commit import: output changes only after all fixed-capacity validation
// succeeds. It retains no source pointer and performs no I/O or allocation.
[[nodiscard]] MixedResidentStateStatusV1 import_mixed_resident_state_v1(
    const MixedResidentImportRequestV1& request,
    MixedResidentImportResultV1& output) noexcept;

static_assert(std::is_standard_layout_v<MixedResidentStateV1>);
static_assert(std::is_trivially_copyable_v<MixedResidentStateV1>);
static_assert(std::is_trivially_copyable_v<MixedResidentImportResultV1>);
static_assert(sizeof(MixedResidentStateV1) <= kMixedResidentMaximumCanonicalBytesV1);

}  // namespace latticewake::sim::state::mixed_resident
