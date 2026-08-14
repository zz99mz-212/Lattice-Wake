#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

namespace latticewake::sim::state::mixed_resident {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint16_t kRequiredWorkUnits = 96;

struct Encoder final {
  std::uint64_t hash = kFnvOffset;
  std::uint32_t size = 0;
  void byte(std::uint8_t value) noexcept { hash = (hash ^ value) * kFnvPrime; ++size; }
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t index = 0; index < 4; ++index) byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t index = 0; index < 8; ++index) byte(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
  void i64(std::int64_t value) noexcept { u64(static_cast<std::uint64_t>(value)); }
};

template <std::size_t Count>
bool all_zero(const std::array<std::uint8_t, Count>& values) noexcept {
  for (const auto value : values) if (value != 0) return false;
  return true;
}

template <typename Value>
bool object_is_zero(const Value& value) noexcept {
  const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
  for (std::size_t index = 0; index < sizeof(Value); ++index)
    if (bytes[index] != 0) return false;
  return true;
}

void encode_heads(Encoder& encoder, const MixedResidentCatalogHeadsV1& value) noexcept {
  encoder.u64(value.configuration_head);
  encoder.u64(value.content_catalog_head);
  encoder.u64(value.faction_catalog_head);
  encoder.u64(value.doctrine_catalog_head);
  encoder.u64(value.embodiment_catalog_head);
  encoder.u64(value.status_catalog_head);
}

void encode_lane(Encoder& encoder, const MixedResidentLaneV1& value) noexcept {
  encoder.u64(value.stable_identity);
  encoder.u64(value.faction_binding_identity);
  encoder.u64(value.content_binding_head);
  encoder.u64(value.faction_binding_head);
  encoder.u64(value.doctrine_binding_head);
  encoder.u64(value.embodiment_binding_head);
  encoder.u64(value.issuer_sequence);
  encoder.u64(value.issuer_sequence_head);
  encoder.u64(value.coordinate.coordinate_head);
  encoder.u64(value.coordinate.reference_frame_id);
  for (const auto axis : value.coordinate.axes) encoder.i64(axis);
  encoder.u32(value.health_status.current_health);
  encoder.u32(value.health_status.maximum_health);
  encoder.u32(value.health_status.status_mask);
  encoder.u32(value.health_status.reserved0);
  encoder.u64(value.health_status.status_head);
  encoder.u64(value.boss.parent_identity);
  encoder.u64(value.boss.phase_head);
  encoder.u32(value.boss.phase_generation);
  encoder.byte(value.boss.component_ordinal);
  encoder.byte(value.boss.active);
  encoder.byte(value.boss.retired);
  encoder.byte(value.boss.reserved0);
  encoder.byte(static_cast<std::uint8_t>(value.role));
  encoder.byte(static_cast<std::uint8_t>(value.team));
  encoder.byte(value.lane);
  encoder.byte(value.reserved0);
  for (const auto reserved : value.reserved1) encoder.byte(reserved);
}

Encoder encode_state(const MixedResidentStateV1& value) noexcept {
  Encoder encoder{};
  encoder.u32(value.contract_version);
  encoder.u32(0);
  encode_heads(encoder, value.heads);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.axis_schema_digest);
  encoder.u64(value.state_tick);
  encoder.byte(value.dimension);
  encoder.byte(value.active_lane_count);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  for (const auto& lane : value.lanes) encode_lane(encoder, lane);
  return encoder;
}

bool valid_heads(const MixedResidentCatalogHeadsV1& heads) noexcept {
  return heads.configuration_head != 0 && heads.content_catalog_head != 0 &&
         heads.faction_catalog_head != 0 && heads.doctrine_catalog_head != 0 &&
         heads.embodiment_catalog_head != 0 && heads.status_catalog_head != 0;
}

bool equal_heads(const MixedResidentCatalogHeadsV1& left,
                 const MixedResidentCatalogHeadsV1& right) noexcept {
  return left.configuration_head == right.configuration_head &&
         left.content_catalog_head == right.content_catalog_head &&
         left.faction_catalog_head == right.faction_catalog_head &&
         left.doctrine_catalog_head == right.doctrine_catalog_head &&
         left.embodiment_catalog_head == right.embodiment_catalog_head &&
         left.status_catalog_head == right.status_catalog_head;
}

ResidentTeamV1 expected_team(std::size_t lane) noexcept {
  switch (lane) {
    case 0: return ResidentTeamV1::Wayfarer;
    case 1: return ResidentTeamV1::Allied;
    case 2:
    case 3:
    case 4: return ResidentTeamV1::Hostile;
    case 5:
    case 6: return ResidentTeamV1::Boss;
    default: return static_cast<ResidentTeamV1>(0);
  }
}

bool empty_boss(const BossPhaseWitnessV1& boss) noexcept {
  return boss.parent_identity == 0 && boss.phase_head == 0 && boss.phase_generation == 0 &&
         boss.component_ordinal == 0 && boss.active == 0 && boss.retired == 0 && boss.reserved0 == 0;
}

std::uint64_t context_digest(const MixedResidentImportContextV1& context) noexcept {
  Encoder encoder{};
  encode_heads(encoder, context.expected_heads);
  encoder.u64(context.universe_id);
  encoder.u64(context.world_id);
  encoder.u64(context.axis_schema_digest);
  return encoder.hash;
}

void seal_receipt(MixedResidentValidationReceiptV1& value) noexcept {
  Encoder encoder{};
  encoder.u32(value.contract_version);
  encoder.u32(0);
  encoder.byte(static_cast<std::uint8_t>(value.status));
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  encoder.u64(value.state_digest);
  encoder.u64(value.context_digest);
  encoder.u32(value.work_units);
  for (const auto reserved : value.reserved1) encoder.byte(reserved);
  value.canonical_size = encoder.size;
  value.canonical_digest = encoder.hash;
}

}  // namespace

std::uint32_t canonical_mixed_resident_state_size_v1(const MixedResidentStateV1& state) noexcept {
  return encode_state(state).size;
}

std::uint64_t canonical_mixed_resident_state_digest_v1(const MixedResidentStateV1& state) noexcept {
  return encode_state(state).hash;
}

void seal_mixed_resident_state_v1(MixedResidentStateV1& state) noexcept {
  state.canonical_size = canonical_mixed_resident_state_size_v1(state);
  state.canonical_digest = canonical_mixed_resident_state_digest_v1(state);
}

MixedResidentStateStatusV1 validate_mixed_resident_state_v1(
    const MixedResidentStateV1& state,
    const MixedResidentImportContextV1& context) noexcept {
  if (state.contract_version != kMixedResidentStateContractVersionV1)
    return MixedResidentStateStatusV1::UnsupportedContractVersion;
  if (!all_zero(state.reserved)) return MixedResidentStateStatusV1::ReservedNonZero;
  if (state.canonical_size != canonical_mixed_resident_state_size_v1(state) ||
      state.canonical_size > kMixedResidentMaximumCanonicalBytesV1)
    return MixedResidentStateStatusV1::NonCanonicalSize;
  if (state.canonical_digest != canonical_mixed_resident_state_digest_v1(state))
    return MixedResidentStateStatusV1::NonCanonicalDigest;
  if (state.dimension != kMixedResidentDimensionV1 || state.active_lane_count != kMixedResidentActiveCountV1)
    return state.dimension != kMixedResidentDimensionV1 ? MixedResidentStateStatusV1::InvalidDimension
                                                        : MixedResidentStateStatusV1::InvalidCount;
  if (state.universe_id == 0 || state.world_id == 0 || state.axis_schema_digest == 0 ||
      !valid_heads(state.heads))
    return MixedResidentStateStatusV1::InvalidHeads;
  if (!equal_heads(state.heads, context.expected_heads) || state.universe_id != context.universe_id ||
      state.world_id != context.world_id || state.axis_schema_digest != context.axis_schema_digest)
    return MixedResidentStateStatusV1::CatalogHeadMismatch;
  for (std::size_t lane_index = 0; lane_index < kMixedResidentActiveCountV1; ++lane_index) {
    const auto& lane = state.lanes[lane_index];
    if (lane.stable_identity == 0 || lane.faction_binding_identity == 0 ||
        lane.stable_identity == lane.faction_binding_identity)
      return MixedResidentStateStatusV1::InvalidIdentity;
    if (lane.lane != lane_index || lane.role != static_cast<ResidentRoleV1>(lane_index))
      return MixedResidentStateStatusV1::InvalidRoleLane;
    if (lane.team != expected_team(lane_index)) return MixedResidentStateStatusV1::InvalidTeam;
    if (lane.content_binding_head != state.heads.content_catalog_head ||
        lane.faction_binding_head != state.heads.faction_catalog_head ||
        lane.doctrine_binding_head != state.heads.doctrine_catalog_head ||
        lane.embodiment_binding_head != state.heads.embodiment_catalog_head)
      return MixedResidentStateStatusV1::CatalogHeadMismatch;
    if (lane.issuer_sequence_head == 0 || lane.coordinate.coordinate_head == 0 ||
        lane.coordinate.reference_frame_id == 0)
      return MixedResidentStateStatusV1::InvalidCoordinate;
    if (lane.health_status.reserved0 != 0 || lane.health_status.status_head != state.heads.status_catalog_head ||
        lane.health_status.maximum_health == 0 || lane.health_status.current_health > lane.health_status.maximum_health ||
        (lane.health_status.status_mask & ~kStatusRetiredBitV1) != 0)
      return MixedResidentStateStatusV1::InvalidHealthStatus;
    if (lane.reserved0 != 0 || !all_zero(lane.reserved1)) return MixedResidentStateStatusV1::ReservedNonZero;
    for (std::size_t previous = 0; previous < lane_index; ++previous) {
      if (state.lanes[previous].stable_identity == lane.stable_identity)
        return MixedResidentStateStatusV1::DuplicateIdentity;
      if (state.lanes[previous].faction_binding_identity == lane.faction_binding_identity)
        return MixedResidentStateStatusV1::SharedFactionBindingIdentity;
    }
    if (lane_index < 5) {
      if (!empty_boss(lane.boss) || (lane.health_status.status_mask & kStatusRetiredBitV1) != 0)
        return MixedResidentStateStatusV1::BossLaundering;
    } else {
      if (lane.boss.parent_identity == 0 || lane.boss.parent_identity == lane.stable_identity ||
          lane.boss.phase_head == 0 || lane.boss.phase_generation == 0 ||
          lane.boss.component_ordinal != lane_index - 5U || lane.boss.reserved0 != 0 ||
          (lane.boss.active != 0 && lane.boss.active != 1) ||
          (lane.boss.retired != 0 && lane.boss.retired != 1) || lane.boss.active == lane.boss.retired)
        return MixedResidentStateStatusV1::InvalidBossWitness;
      const bool retired = lane.boss.retired == 1;
      if (retired != ((lane.health_status.status_mask & kStatusRetiredBitV1) != 0) ||
          (retired ? lane.health_status.current_health != 0 : lane.health_status.current_health == 0))
        return MixedResidentStateStatusV1::InvalidBossWitness;
    }
  }
  const auto& boss_a = state.lanes[5].boss;
  const auto& boss_b = state.lanes[6].boss;
  if (boss_a.parent_identity != boss_b.parent_identity || boss_a.phase_head != boss_b.phase_head ||
      boss_a.phase_generation != boss_b.phase_generation)
    return MixedResidentStateStatusV1::BossLaundering;
  if (!object_is_zero(state.lanes[kMixedResidentReservedLaneV1]))
    return MixedResidentStateStatusV1::HiddenIssuerLane;
  return MixedResidentStateStatusV1::Ready;
}

MixedResidentValidationReceiptV1 validate_mixed_resident_state_v1(
    const MixedResidentStateV1& state, const MixedResidentImportContextV1& context,
    std::uint16_t work_ceiling) noexcept {
  MixedResidentValidationReceiptV1 receipt{};
  if (work_ceiling < kRequiredWorkUnits || work_ceiling > kMixedResidentValidationWorkCeilingV1) {
    receipt.status = MixedResidentStateStatusV1::WorkCeilingExceeded;
    seal_receipt(receipt);
    return receipt;
  }
  receipt.status = validate_mixed_resident_state_v1(state, context);
  if (receipt.status == MixedResidentStateStatusV1::Ready) {
    receipt.state_digest = state.canonical_digest;
    receipt.context_digest = context_digest(context);
    receipt.work_units = kRequiredWorkUnits;
  }
  seal_receipt(receipt);
  return receipt;
}

MixedResidentStateStatusV1 import_mixed_resident_state_v1(
    const MixedResidentImportRequestV1& request,
    MixedResidentImportResultV1& output) noexcept {
  if (request.cancellation_requested == 1) return MixedResidentStateStatusV1::Cancelled;
  if (request.cancellation_requested != 0 || !all_zero(request.reserved) || request.source == nullptr)
    return MixedResidentStateStatusV1::InvalidRequest;
  const auto receipt = validate_mixed_resident_state_v1(*request.source, request.context,
                                                        request.work_ceiling);
  if (receipt.status != MixedResidentStateStatusV1::Ready) return receipt.status;
  MixedResidentImportResultV1 candidate{.state = *request.source, .receipt = receipt};
  output = candidate;
  return MixedResidentStateStatusV1::Ready;
}

}  // namespace latticewake::sim::state::mixed_resident
