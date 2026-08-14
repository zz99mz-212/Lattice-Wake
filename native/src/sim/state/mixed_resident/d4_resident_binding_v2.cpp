#include "sim/state/mixed_resident/d4_resident_binding_v2.hpp"

namespace latticewake::sim::state::mixed_resident {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct Encoder final {
  std::uint64_t hash = kFnvOffset;
  std::uint32_t size = 0U;

  void byte(std::uint8_t value) noexcept {
    hash = (hash ^ value) * kFnvPrime;
    ++size;
  }
  void u16(std::uint16_t value) noexcept {
    byte(static_cast<std::uint8_t>(value));
    byte(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
};

template <std::size_t Count>
[[nodiscard]] bool all_zero(
    const std::array<std::uint8_t, Count>& values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

void encode_heads(Encoder& encoder,
                  const MixedResidentCatalogHeadsV1& value) noexcept {
  encoder.u64(value.configuration_head);
  encoder.u64(value.content_catalog_head);
  encoder.u64(value.faction_catalog_head);
  encoder.u64(value.doctrine_catalog_head);
  encoder.u64(value.embodiment_catalog_head);
  encoder.u64(value.status_catalog_head);
}

void encode_lane(Encoder& encoder,
                 const D4ResidentBindingLaneV2& value) noexcept {
  encoder.u32(value.actor.slot);
  encoder.u32(value.actor.generation);
  encoder.u64(value.stable_identity.universe_generation);
  encoder.u64(value.stable_identity.spawn_serial);
  encoder.u64(value.faction_binding_identity);
  encoder.u64(value.content_binding_head);
  encoder.u64(value.faction_binding_head);
  encoder.u64(value.doctrine_binding_head);
  encoder.u64(value.embodiment_binding_head);
  encoder.u64(value.boss_parent_identity);
  encoder.u64(value.boss_phase_head);
  encoder.u32(value.boss_phase_generation);
  encoder.byte(static_cast<std::uint8_t>(value.role));
  encoder.byte(static_cast<std::uint8_t>(value.team));
  encoder.byte(value.lane);
  encoder.byte(value.transit_slot);
  encoder.byte(value.boss_component_ordinal);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
}

[[nodiscard]] Encoder encode_binding(
    const D4ResidentBindingSetV2& value) noexcept {
  Encoder encoder{};
  encoder.u32(value.version);
  encoder.u32(0U);
  encode_heads(encoder, value.heads);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.axis_schema_digest);
  encoder.u64(value.actor_content_generation);
  encoder.byte(value.active_lane_count);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  for (const auto& lane : value.lanes) encode_lane(encoder, lane);
  return encoder;
}

[[nodiscard]] bool heads_valid(
    const MixedResidentCatalogHeadsV1& value) noexcept {
  return value.configuration_head != 0U &&
         value.content_catalog_head != 0U &&
         value.faction_catalog_head != 0U &&
         value.doctrine_catalog_head != 0U &&
         value.embodiment_catalog_head != 0U &&
         value.status_catalog_head != 0U;
}

[[nodiscard]] ResidentRoleV1 expected_role(std::size_t lane) noexcept {
  return static_cast<ResidentRoleV1>(lane);
}

[[nodiscard]] ResidentTeamV1 expected_team(std::size_t lane) noexcept {
  if (lane == 0U) return ResidentTeamV1::Wayfarer;
  if (lane == 1U) return ResidentTeamV1::Allied;
  if (lane <= 4U) return ResidentTeamV1::Hostile;
  return ResidentTeamV1::Boss;
}

[[nodiscard]] actors::Team roster_team(ResidentTeamV1 team) noexcept {
  if (team == ResidentTeamV1::Wayfarer) return actors::Team::Player;
  if (team == ResidentTeamV1::Allied) return actors::Team::Allied;
  return actors::Team::Hostile;
}

[[nodiscard]] actors::ArchetypeClass roster_class(std::size_t lane) noexcept {
  if (lane == 0U) return actors::ArchetypeClass::Player;
  if (lane == 1U || lane == 3U) return actors::ArchetypeClass::Champion;
  if (lane == 2U || lane == 4U) return actors::ArchetypeClass::Ghost;
  return actors::ArchetypeClass::Boss;
}

[[nodiscard]] bool inactive_lane_zero(
    const D4ResidentBindingLaneV2& value) noexcept {
  return value == D4ResidentBindingLaneV2{};
}

[[nodiscard]] std::uint64_t roster_digest(
    const D4ResidentBindingSetV2& value,
    const actors::ActorRoster& roster) noexcept {
  Encoder encoder{};
  encoder.u64(roster.content_generation());
  encoder.u64(static_cast<std::uint64_t>(roster.size()));
  for (std::size_t lane = 0U; lane < value.active_lane_count; ++lane) {
    actors::ActorView view{};
    if (!roster.try_view(value.lanes[lane].actor, view)) return 0U;
    encoder.u32(view.id.slot);
    encoder.u32(view.id.generation);
    encoder.u64(view.identity.universe_generation);
    encoder.u64(view.identity.spawn_serial);
    encoder.u64(view.content_generation);
    encoder.byte(static_cast<std::uint8_t>(view.archetype.classification));
    encoder.u32(view.archetype.stable_id);
    encoder.u64(view.archetype.generation);
    encoder.byte(static_cast<std::uint8_t>(view.team));
  }
  return encoder.hash;
}

void seal_receipt(D4ResidentBindingReceiptV2& value) noexcept {
  Encoder encoder{};
  encoder.u32(value.version);
  encoder.u32(0U);
  encoder.byte(static_cast<std::uint8_t>(value.status));
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  encoder.u64(value.binding_digest);
  encoder.u64(value.roster_digest);
  encoder.u16(value.work_units);
  for (const auto reserved : value.reserved1) encoder.byte(reserved);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

}  // namespace

std::uint32_t canonical_d4_resident_binding_size_v2(
    const D4ResidentBindingSetV2& value) noexcept {
  return encode_binding(value).size;
}

std::uint64_t canonical_d4_resident_binding_digest_v2(
    const D4ResidentBindingSetV2& value) noexcept {
  return encode_binding(value).hash;
}

void seal_d4_resident_binding_v2(D4ResidentBindingSetV2& value) noexcept {
  const auto encoded = encode_binding(value);
  value.canonical_size = encoded.size;
  value.canonical_digest = encoded.hash;
}

D4ResidentBindingStatusV2 validate_d4_resident_binding_v2(
    const D4ResidentBindingSetV2& value) noexcept {
  if (value.version != kD4ResidentBindingVersionV2)
    return D4ResidentBindingStatusV2::UnsupportedVersion;
  if (!all_zero(value.reserved))
    return D4ResidentBindingStatusV2::ReservedNonZero;
  if (value.canonical_size != canonical_d4_resident_binding_size_v2(value) ||
      value.canonical_size > kD4ResidentBindingMaximumCanonicalBytesV2)
    return D4ResidentBindingStatusV2::NonCanonicalSize;
  if (value.canonical_digest != canonical_d4_resident_binding_digest_v2(value))
    return D4ResidentBindingStatusV2::NonCanonicalDigest;
  if (value.active_lane_count != kD4ResidentBindingActiveCountV2)
    return D4ResidentBindingStatusV2::InvalidCount;
  if (!heads_valid(value.heads) || value.universe_id == 0U ||
      value.world_id == 0U || value.axis_schema_digest == 0U ||
      value.actor_content_generation == 0U)
    return D4ResidentBindingStatusV2::InvalidAuthority;

  for (std::size_t index = 0U; index < value.lanes.size(); ++index) {
    const auto& lane = value.lanes[index];
    if (index >= value.active_lane_count) {
      if (!inactive_lane_zero(lane))
        return D4ResidentBindingStatusV2::InvalidLane;
      continue;
    }
    if (lane.actor == actors::kInvalidActorId ||
        lane.stable_identity.universe_generation == 0U ||
        lane.stable_identity.spawn_serial == 0U ||
        lane.faction_binding_identity == 0U ||
        lane.content_binding_head == 0U || lane.faction_binding_head == 0U ||
        lane.doctrine_binding_head == 0U ||
        lane.embodiment_binding_head == 0U || lane.lane != index ||
        lane.transit_slot >= actors::kMaximumActors ||
        !all_zero(lane.reserved))
      return D4ResidentBindingStatusV2::InvalidLane;
    if (lane.role != expected_role(index) || lane.team != expected_team(index))
      return D4ResidentBindingStatusV2::InvalidRoleOrTeam;
    const bool boss = index >= 5U;
    if ((!boss && (lane.boss_parent_identity != 0U ||
                   lane.boss_phase_head != 0U ||
                   lane.boss_phase_generation != 0U ||
                   lane.boss_component_ordinal != 0U)) ||
        (boss && (lane.boss_parent_identity == 0U ||
                  lane.boss_phase_head == 0U ||
                  lane.boss_phase_generation == 0U ||
                  lane.boss_component_ordinal != index - 5U)))
      return D4ResidentBindingStatusV2::InvalidBossBinding;
    for (std::size_t prior = 0U; prior < index; ++prior) {
      if (lane.actor == value.lanes[prior].actor)
        return D4ResidentBindingStatusV2::DuplicateActor;
      if (lane.stable_identity == value.lanes[prior].stable_identity)
        return D4ResidentBindingStatusV2::DuplicateIdentity;
      if (lane.faction_binding_identity ==
          value.lanes[prior].faction_binding_identity)
        return D4ResidentBindingStatusV2::DuplicateFactionIdentity;
      if (lane.transit_slot == value.lanes[prior].transit_slot)
        return D4ResidentBindingStatusV2::DuplicateTransitSlot;
    }
  }
  if (value.lanes[5U].boss_parent_identity !=
          value.lanes[6U].boss_parent_identity ||
      value.lanes[5U].boss_phase_head != value.lanes[6U].boss_phase_head ||
      value.lanes[5U].boss_phase_generation !=
          value.lanes[6U].boss_phase_generation)
    return D4ResidentBindingStatusV2::InvalidBossBinding;
  if (value.lanes[5U].boss_parent_identity ==
          value.lanes[5U].stable_identity.spawn_serial ||
      value.lanes[6U].boss_parent_identity ==
          value.lanes[6U].stable_identity.spawn_serial)
    return D4ResidentBindingStatusV2::InvalidBossBinding;
  return D4ResidentBindingStatusV2::Ready;
}

D4ResidentBindingReceiptV2 validate_d4_resident_binding_against_roster_v2(
    const D4ResidentBindingSetV2& value, const actors::ActorRoster& roster,
    std::uint16_t work_ceiling, bool cancellation_requested) noexcept {
  D4ResidentBindingReceiptV2 receipt{};
  receipt.binding_digest = value.canonical_digest;
  if (cancellation_requested) {
    receipt.status = D4ResidentBindingStatusV2::Cancelled;
    seal_receipt(receipt);
    return receipt;
  }
  if (work_ceiling < kD4ResidentBindingValidationWorkV2) {
    receipt.status = D4ResidentBindingStatusV2::WorkCeilingExceeded;
    seal_receipt(receipt);
    return receipt;
  }
  receipt.status = validate_d4_resident_binding_v2(value);
  if (receipt.status != D4ResidentBindingStatusV2::Ready) {
    seal_receipt(receipt);
    return receipt;
  }
  receipt.work_units = kD4ResidentBindingValidationWorkV2;
  if (roster.content_generation() != value.actor_content_generation) {
    receipt.status = D4ResidentBindingStatusV2::RosterMismatch;
    seal_receipt(receipt);
    return receipt;
  }
  receipt.roster_digest = roster_digest(value, roster);
  if (receipt.roster_digest == 0U) {
    receipt.status = D4ResidentBindingStatusV2::RosterMismatch;
    seal_receipt(receipt);
    return receipt;
  }
  for (std::size_t lane = 0U; lane < value.active_lane_count; ++lane) {
    actors::ActorView view{};
    const auto& binding = value.lanes[lane];
    if (!roster.try_view(binding.actor, view) ||
        view.id != binding.actor || view.identity != binding.stable_identity ||
        view.team != roster_team(binding.team) ||
        view.archetype.classification != roster_class(lane)) {
      receipt.status = D4ResidentBindingStatusV2::RosterMismatch;
      seal_receipt(receipt);
      return receipt;
    }
  }
  seal_receipt(receipt);
  return receipt;
}

}  // namespace latticewake::sim::state::mixed_resident
