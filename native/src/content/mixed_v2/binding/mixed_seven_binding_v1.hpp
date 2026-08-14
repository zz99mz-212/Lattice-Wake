#pragma once

#include "content/mixed_v2/mixed_seven_reader_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

// This is a source-local authoring binding proposal.  It does not admit an
// encounter, create an actor, persist state, or add a simulation authority.
namespace latticewake::content::mixed_v2::binding {

constexpr std::uint32_t kMixedSevenBindingContractVersionV1 = 1U;
constexpr std::uint32_t kMixedSevenCatalogGenerationV1 = 2U;
constexpr std::size_t kMixedSevenLaneCapacityV1 = 8U;
constexpr std::size_t kMixedSevenActiveLaneCountV1 = 7U;
constexpr std::size_t kMixedSevenMaximumTellsPerLaneV1 = 2U;
// The reader caps all source arrays. This ceiling covers one linear pass over
// each plus the bounded field lookups required by the fixed seven lanes.
constexpr std::uint32_t kMixedSevenBindingMaximumWorkUnitsV1 = 65'536U;

enum class MixedSevenBindingStatusV1 : std::uint8_t {
  Ready = 0U,
  Cancelled,
  InvalidCancellation,
  InvalidSourceReceipt,
  WorkBudgetExceeded,
  MissingRecord,
  InvalidProfile,
  InvalidCatalog,
  MissingLane,
  DuplicateLane,
  WrongLane,
  InvalidLaneRole,
  InvalidLaneState,
  WrongContentIdentity,
  IdentityAlias,
  FactionLaundering,
  InvalidFaction,
  InvalidDoctrine,
  UnboundReference,
  InvalidTell,
  InvalidAction,
  InvalidBossParent,
  InvalidBossComponent,
  NonCanonicalResult,
};

// An identity is a checked index into the reader-owned string table. It is
// deliberately not a hash, pointer, runtime entity id, or C ABI handle.
struct StringIdentityV1 final {
  std::uint16_t string_index = 0U;
  friend constexpr bool operator==(const StringIdentityV1&,
                                   const StringIdentityV1&) = default;
};

enum class MixedSevenLaneRoleV1 : std::uint8_t {
  Wayfarer = 0U,
  AlliedChampion,
  OrdinaryHostile,
  EnemyChampion,
  Echo,
  BossComponentA,
  BossComponentB,
  Reserved,
};

// Exactly the source facts a future simulation-owned bootstrap may translate
// into a D4GenerationRequestV2. The adapter is intentionally descriptive and
// has no seed, result, actor handle, allocator, callback, or creation switch.
struct EmbodimentGenerationAdapterRequestV1 final {
  std::uint32_t contract_version = kMixedSevenBindingContractVersionV1;
  std::uint8_t lane = 0U;
  MixedSevenLaneRoleV1 role = MixedSevenLaneRoleV1::Wayfarer;
  std::array<std::uint8_t, 2U> reserved0{};
  StringIdentityV1 actor_identity{};
  StringIdentityV1 faction_catalog_identity{};
  StringIdentityV1 faction_identity{};
  StringIdentityV1 faction_doctrine_identity{};
  StringIdentityV1 actor_doctrine_identity{};
  StringIdentityV1 content_head_identity{};
  StringIdentityV1 law_head_identity{};
  StringIdentityV1 habitat_head_identity{};
  StringIdentityV1 habitat_identity{};
  StringIdentityV1 primary_action_identity{};
  StringIdentityV1 primary_tell_identity{};
};

struct MixedSevenLaneBindingV1 final {
  std::uint8_t lane = 0U;
  MixedSevenLaneRoleV1 role = MixedSevenLaneRoleV1::Wayfarer;
  std::uint8_t active = 0U;
  std::uint8_t tell_count = 0U;
  StringIdentityV1 content_identity{};
  StringIdentityV1 faction_catalog_identity{};
  StringIdentityV1 faction_identity{};
  StringIdentityV1 faction_doctrine_identity{};
  StringIdentityV1 actor_doctrine_identity{};
  std::array<StringIdentityV1, kMixedSevenMaximumTellsPerLaneV1> tell_identities{};
  StringIdentityV1 primary_action_identity{};
  StringIdentityV1 boss_parent_identity{};
};

// Fixed-capacity and immutable after a Ready result. Its identity indices are
// valid only while the exact reader proposal and caller-owned scratch remain
// available to its future consumer.
struct MixedSevenBindingProposalV1 final {
  std::uint32_t contract_version = kMixedSevenBindingContractVersionV1;
  std::uint32_t catalog_generation = 0U;
  StringIdentityV1 profile_identity{};
  StringIdentityV1 faction_catalog_identity{};
  std::array<MixedSevenLaneBindingV1, kMixedSevenLaneCapacityV1> lanes{};
  std::array<EmbodimentGenerationAdapterRequestV1, kMixedSevenActiveLaneCountV1>
      embodiment_requests{};
  std::uint8_t embodiment_request_count = 0U;
  std::array<std::uint8_t, 3U> reserved{};
};

struct MixedSevenBindingReceiptV1 final {
  // Explicitly false: this receipt records authoring validation only.
  bool runtime_authority = false;
  std::uint8_t active_lane_count = 0U;
  std::uint16_t reserved0 = 0U;
  std::uint32_t contract_version = kMixedSevenBindingContractVersionV1;
  std::uint32_t catalog_generation = 0U;
  std::uint32_t work_units = 0U;
  DigestV1 source_transport_sha256{};
};

struct MixedSevenBindingResultV1 final {
  MixedSevenBindingStatusV1 status = MixedSevenBindingStatusV1::InvalidSourceReceipt;
  std::uint32_t work_units = 0U;
};

using MixedSevenCancellationProbeV1 = bool (*)(void* context) noexcept;

struct MixedSevenBindingOptionsV1 final {
  MixedSevenCancellationProbeV1 cancellation = nullptr;
  void* cancellation_context = nullptr;
};

// On every non-Ready result, output and receipt retain their prior values.
// scratch is never copied into the output and remains caller-owned.
[[nodiscard]] MixedSevenBindingResultV1 bind_mixed_seven_v1(
    const BindingProposalV1& source, const ReceiptV1& source_receipt,
    std::span<const std::byte> string_scratch, MixedSevenBindingProposalV1& output,
    MixedSevenBindingReceiptV1& receipt,
    MixedSevenBindingOptionsV1 options = {}) noexcept;

static_assert(std::is_trivially_copyable_v<StringIdentityV1>);
static_assert(std::is_trivially_copyable_v<EmbodimentGenerationAdapterRequestV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenBindingProposalV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenBindingReceiptV1>);
static_assert(sizeof(MixedSevenBindingProposalV1) <= 2048U);

}  // namespace latticewake::content::mixed_v2::binding
