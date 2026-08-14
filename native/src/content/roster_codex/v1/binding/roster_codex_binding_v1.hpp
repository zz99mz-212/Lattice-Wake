#pragma once

#include "content/roster_codex/v1/roster_codex_reader_v1.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace latticewake::content::roster_codex::v1::binding {

constexpr std::uint32_t kBindingWorkCeilingV1 = 100000U;
enum class BindingStatusV1 : std::uint8_t { Ready = 0U, Cancelled, InvalidReceipt, StaleReceipt, InvalidProposal, CountMismatch, IdentityAlias, MissingField, InvalidOrder, InvalidCrossReference, WorkCeilingExceeded };
struct IdentityV1 final { StringSpanV1 span{}; };
struct AbilityV1 final { IdentityV1 slot{}, name{}, intent{}; };
struct TellV1 final { IdentityV1 owner{}, visual{}, pattern{}, text{}, audio{}, haptic{}; };
struct ChampionV1 final { IdentityV1 id{}, name{}, role{}, passive{}, growth{}; std::array<AbilityV1,4U> abilities{}; IdentityV1 consumable_d{}, consumable_f{}; };
struct EchoV1 final { IdentityV1 id{}, morphology{}, doctrine{}, habitat{}, pressure{}; };
struct FactionV1 final { IdentityV1 id{}, doctrine{}, habitat_evidence{}; };
struct EnemyV1 final { IdentityV1 id{}, role{}, faction{}, method{}; };
struct BossV1 final { IdentityV1 id{}, faction{}, strategy{}, consequence{}; std::array<IdentityV1,8U> components{}; std::uint8_t component_count = 0U; };
struct ProgressionV1 final { IdentityV1 dimension{}, new_axis{}, plane_count{}; std::array<IdentityV1,12U> axes{}; std::uint8_t axis_count = 0U; };
struct TrainingV1 final { IdentityV1 actor_kind{}, entity_id{}, training_label{}, observation_contract{}, action_contract{}, fallback_policy{}; };
struct LoreV1 final { IdentityV1 id{}, kind{}, truth_status{}, source_faction{}, text{}; };

// Immutable authoring selection candidate. It contains no simulation handle,
// allocator, callback, or content authority; a root-owned cook-to-simulation
// selector must make any later gameplay admission.
struct ProposalV1 final {
  bool runtime_authority = false;
  std::array<ChampionV1,8U> champions{};
  std::array<FactionV1,5U> factions{};
  std::array<EchoV1,12U> echoes{};
  std::array<EnemyV1,8U> enemies{};
  std::array<BossV1,6U> bosses{};
  std::array<ProgressionV1,9U> progression{};
  std::array<TrainingV1,34U> training{};
  std::array<LoreV1,64U> lore{};
  std::uint8_t lore_count = 0U;
  std::array<TellV1,26U> tells{};
  std::uint8_t tell_count = 0U;
  std::array<IdentityV1,4U> qwer{};
  std::array<IdentityV1,2U> df{};
};
struct ReceiptV1 final { bool runtime_authority = false; std::uint32_t work_units = 0U; DigestV1 source_payload_sha256{}; };
using CancellationProbeV1 = bool (*)(void*) noexcept;
struct OptionsV1 final { CancellationProbeV1 cancellation = nullptr; void* cancellation_context = nullptr; };
struct ResultV1 final { BindingStatusV1 status = BindingStatusV1::InvalidProposal; std::uint32_t work_units = 0U; };

[[nodiscard]] ResultV1 bind_roster_codex_v1(const latticewake::content::roster_codex::v1::ProposalV1& source,
                                             const latticewake::content::roster_codex::v1::ReceiptV1& source_receipt,
                                             std::span<const std::byte> scratch, ProposalV1& output,
                                             ReceiptV1& receipt, OptionsV1 options = {}) noexcept;
}  // namespace latticewake::content::roster_codex::v1::binding
