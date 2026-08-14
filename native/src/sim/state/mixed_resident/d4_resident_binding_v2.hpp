#pragma once

#include "sim/actors/actor.hpp"
#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::state::mixed_resident {

// Migration authority for removing MixedResidentStateV1 as an independently
// mutable gameplay state. Each lane names exactly one canonical ActorRoster
// entry and one future D4 transit slot; health, resources, statuses, position,
// and boss progress are deliberately absent because they must be derived from
// their canonical owners.
constexpr std::uint32_t kD4ResidentBindingVersionV2 = 2U;
constexpr std::size_t kD4ResidentBindingCapacityV2 = actors::kMaximumActors;
constexpr std::size_t kD4ResidentBindingActiveCountV2 = 7U;
constexpr std::uint16_t kD4ResidentBindingValidationWorkV2 = 192U;
constexpr std::uint32_t kD4ResidentBindingMaximumCanonicalBytesV2 = 4096U;

struct D4ResidentBindingLaneV2 final {
  actors::ActorId actor{};
  actors::StableActorIdentity stable_identity{};
  std::uint64_t faction_binding_identity = 0U;
  std::uint64_t content_binding_head = 0U;
  std::uint64_t faction_binding_head = 0U;
  std::uint64_t doctrine_binding_head = 0U;
  std::uint64_t embodiment_binding_head = 0U;
  std::uint64_t boss_parent_identity = 0U;
  std::uint64_t boss_phase_head = 0U;
  std::uint32_t boss_phase_generation = 0U;
  ResidentRoleV1 role = ResidentRoleV1::Wayfarer;
  ResidentTeamV1 team = ResidentTeamV1::Wayfarer;
  std::uint8_t lane = 0U;
  std::uint8_t transit_slot = 0U;
  std::uint8_t boss_component_ordinal = 0U;
  std::array<std::uint8_t, 3U> reserved{};

  friend constexpr bool operator==(const D4ResidentBindingLaneV2&,
                                   const D4ResidentBindingLaneV2&) = default;
};

struct D4ResidentBindingSetV2 final {
  std::uint32_t version = kD4ResidentBindingVersionV2;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_digest = 0U;
  MixedResidentCatalogHeadsV1 heads{};
  std::uint64_t universe_id = 0U;
  std::uint64_t world_id = 0U;
  std::uint64_t axis_schema_digest = 0U;
  std::uint64_t actor_content_generation = 0U;
  std::uint8_t active_lane_count = 0U;
  std::array<std::uint8_t, 7U> reserved{};
  std::array<D4ResidentBindingLaneV2, kD4ResidentBindingCapacityV2> lanes{};

};

enum class D4ResidentBindingStatusV2 : std::uint8_t {
  Ready = 0U,
  Cancelled,
  InvalidRequest,
  UnsupportedVersion,
  ReservedNonZero,
  InvalidCount,
  InvalidAuthority,
  InvalidLane,
  DuplicateActor,
  DuplicateIdentity,
  DuplicateFactionIdentity,
  DuplicateTransitSlot,
  InvalidRoleOrTeam,
  InvalidBossBinding,
  RosterMismatch,
  NonCanonicalSize,
  NonCanonicalDigest,
  WorkCeilingExceeded,
};

struct D4ResidentBindingReceiptV2 final {
  std::uint32_t version = kD4ResidentBindingVersionV2;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_digest = 0U;
  D4ResidentBindingStatusV2 status = D4ResidentBindingStatusV2::InvalidRequest;
  std::array<std::uint8_t, 7U> reserved{};
  std::uint64_t binding_digest = 0U;
  std::uint64_t roster_digest = 0U;
  std::uint16_t work_units = 0U;
  std::array<std::uint8_t, 6U> reserved1{};
};

[[nodiscard]] std::uint32_t canonical_d4_resident_binding_size_v2(
    const D4ResidentBindingSetV2& value) noexcept;
[[nodiscard]] std::uint64_t canonical_d4_resident_binding_digest_v2(
    const D4ResidentBindingSetV2& value) noexcept;
void seal_d4_resident_binding_v2(D4ResidentBindingSetV2& value) noexcept;

[[nodiscard]] D4ResidentBindingStatusV2 validate_d4_resident_binding_v2(
    const D4ResidentBindingSetV2& value) noexcept;

// Roster equality is semantic and fieldwise. Object-representation comparison
// is forbidden because ActorView contains padding and because padding is not
// canonical state.
[[nodiscard]] D4ResidentBindingReceiptV2
validate_d4_resident_binding_against_roster_v2(
    const D4ResidentBindingSetV2& value, const actors::ActorRoster& roster,
    std::uint16_t work_ceiling = kD4ResidentBindingValidationWorkV2,
    bool cancellation_requested = false) noexcept;

static_assert(std::is_standard_layout_v<D4ResidentBindingSetV2>);
static_assert(std::is_trivially_copyable_v<D4ResidentBindingSetV2>);
static_assert(sizeof(D4ResidentBindingSetV2) <=
              kD4ResidentBindingMaximumCanonicalBytesV2);

}  // namespace latticewake::sim::state::mixed_resident
