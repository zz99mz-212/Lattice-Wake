#include "content/mixed_v2/binding/mixed_seven_binding_v1.hpp"

#include <array>
#include <string_view>

namespace latticewake::content::mixed_v2::binding {
namespace {

constexpr std::array<std::string_view, kMixedSevenLaneCapacityV1> kRoles = {
    "Wayfarer", "AlliedChampion", "OrdinaryHostile", "EnemyChampion", "Echo",
    "BossComponentA", "BossComponentB", "Reserved"};
constexpr std::array<std::string_view, kMixedSevenActiveLaneCountV1> kActorIds = {
    "actor.pathfinder", "actor.ora", "actor.garden-raider", "actor.prism-herald",
    "actor.counterfold", "", ""};
constexpr std::array<std::string_view, kMixedSevenActiveLaneCountV1> kComponentIds = {
    "", "", "", "", "", "boss-component.judge.forecast-dais",
    "boss-component.judge.return-ward"};
constexpr std::array<std::string_view, kMixedSevenActiveLaneCountV1> kFactionIds = {
    "faction.route-song", "faction.foldwardens", "faction.unmoored-court",
    "faction.prism-court", "faction.foldwardens", "faction.prism-court",
    "faction.foldwardens"};
constexpr std::array<std::string_view, kMixedSevenActiveLaneCountV1> kActionIds = {
    "ability.pathfinder.spectral-strike", "action.counterfold.return-ward",
    "action.garden-raider.press", "action.prism-herald.shear",
    "action.counterfold.return-ward", "action.prism-herald.shear",
    "action.counterfold.return-ward"};
constexpr std::array<std::string_view, kMixedSevenActiveLaneCountV1> kPrimaryTellIds = {
    "tell.spectral-strike", "tell.counterfold.ward", "tell.garden-raider.press",
    "tell.prism-herald.shear", "tell.counterfold.ward", "tell.prism-herald.shear",
    "tell.counterfold.ward"};
constexpr std::array<std::string_view, kMixedSevenActiveLaneCountV1> kSecondaryTellIds = {
    "tell.route-pulse", "", "", "", "", "", ""};
struct LaneKeys final {
  std::string_view lane;
  std::string_view role;
  std::string_view state;
  std::string_view actor;
  std::string_view component;
  std::string_view reference;
};
constexpr std::array<LaneKeys, kMixedSevenLaneCapacityV1> kLaneKeys = {{
    {".0.lane", ".0.role", ".0.state", ".0.actor_id", "", "lane.0"},
    {".1.lane", ".1.role", ".1.state", ".1.actor_id", "", "lane.1"},
    {".2.lane", ".2.role", ".2.state", ".2.actor_id", "", "lane.2"},
    {".3.lane", ".3.role", ".3.state", ".3.actor_id", "", "lane.3"},
    {".4.lane", ".4.role", ".4.state", ".4.actor_id", "", "lane.4"},
    {".5.lane", ".5.role", ".5.state", "", ".5.boss_component_id", "lane.5"},
    {".6.lane", ".6.role", ".6.state", "", ".6.boss_component_id", "lane.6"},
    {".7.lane", ".7.role", ".7.state", "", "", "lane.7"},
}};
constexpr std::array<std::string_view, 2U> kBossComponentIdKeys = {
    "components.0.id", "components.1.id"};
constexpr std::array<std::string_view, 2U> kBossComponentActionKeys = {
    "components.0.operational_action", "components.1.operational_action"};
constexpr std::array<std::string_view, 2U> kBossComponentPhaseKeys = {
    "components.0.phase", "components.1.phase"};
constexpr std::array<std::string_view, 2U> kBossComponentPhases = {
    "forecast-audit", "return-verdict"};

struct Work final {
  std::uint32_t used = 0U;
  bool exceeded = false;
  void add(std::uint32_t amount = 1U) noexcept {
    if (amount > kMixedSevenBindingMaximumWorkUnitsV1 - used) {
      exceeded = true;
      return;
    }
    used += amount;
  }
};

[[nodiscard]] bool cancelled(const MixedSevenBindingOptionsV1& options) noexcept {
  return options.cancellation != nullptr && options.cancellation(options.cancellation_context);
}

[[nodiscard]] MixedSevenBindingResultV1 fail(const MixedSevenBindingStatusV1 status,
                                              const Work& work) noexcept {
  return {.status = status, .work_units = work.used};
}

[[nodiscard]] std::string_view text(const BindingProposalV1& source,
                                    std::span<const std::byte> scratch,
                                    const std::uint16_t index) noexcept {
  return string_view(source, scratch, index);
}

[[nodiscard]] bool named(const BindingProposalV1& source, std::span<const std::byte> scratch,
                         const std::uint16_t index, const std::string_view value) noexcept {
  return text(source, scratch, index) == value;
}

[[nodiscard]] const RecordProposalV1* record(const BindingProposalV1& source,
                                              std::span<const std::byte> scratch,
                                              const std::string_view category,
                                              const std::string_view id,
                                              Work& work) noexcept {
  for (std::size_t index = 0U; index < source.record_count; ++index) {
    work.add();
    if (work.exceeded) return nullptr;
    const auto& candidate = source.records[index];
    if (named(source, scratch, candidate.category, category) && named(source, scratch, candidate.id, id)) {
      return &candidate;
    }
  }
  return nullptr;
}

[[nodiscard]] bool field(const BindingProposalV1& source, std::span<const std::byte> scratch,
                         const RecordProposalV1& source_record, const std::string_view key,
                         std::uint16_t& value, Work& work) noexcept {
  bool found = false;
  for (std::size_t index = 0U; index < source_record.field_count; ++index) {
    work.add();
    if (work.exceeded) return false;
    const auto& candidate = source.fields[source_record.first_field + index];
    if (named(source, scratch, candidate.key, key)) {
      if (found) return false;
      value = candidate.value;
      found = true;
    }
  }
  return found;
}

[[nodiscard]] bool field_named(const BindingProposalV1& source, std::span<const std::byte> scratch,
                               const RecordProposalV1& source_record,
                               const std::string_view key, const std::string_view expected,
                               Work& work) noexcept {
  std::uint16_t value = 0U;
  return field(source, scratch, source_record, key, value, work) &&
         named(source, scratch, value, expected);
}

[[nodiscard]] bool reference(const BindingProposalV1& source, std::span<const std::byte> scratch,
                             const std::string_view from, const std::string_view kind,
                             const std::uint16_t target, Work& work) noexcept {
  for (std::size_t index = 0U; index < source.reference_count; ++index) {
    work.add();
    if (work.exceeded) return false;
    const auto& candidate = source.references[index];
    if (named(source, scratch, candidate.from, from) && named(source, scratch, candidate.kind, kind) &&
        candidate.target == target) return true;
  }
  return false;
}

[[nodiscard]] StringIdentityV1 identity(const std::uint16_t index) noexcept {
  return {.string_index = index};
}

[[nodiscard]] bool source_receipt_valid(const ReceiptV1& receipt) noexcept {
  if (receipt.runtime_authority || receipt.format_version != 1U || receipt.schema_version != 2U ||
      receipt.profile_generation != kMixedSevenCatalogGenerationV1 || receipt.input_bytes == 0U ||
      receipt.payload_bytes == 0U) return false;
  for (const auto byte : receipt.transport_sha256.bytes) if (byte != 0U) return true;
  return false;
}

[[nodiscard]] bool adapter_field(const BindingProposalV1& source,
                                 std::span<const std::byte> scratch,
                                 const RecordProposalV1& actor, std::string_view key,
                                 StringIdentityV1& destination, Work& work) noexcept {
  std::uint16_t value = 0U;
  if (!field(source, scratch, actor, key, value, work) || text(source, scratch, value).empty()) return false;
  destination = identity(value);
  return true;
}

}  // namespace

MixedSevenBindingResultV1 bind_mixed_seven_v1(
    const BindingProposalV1& source, const ReceiptV1& source_receipt,
    const std::span<const std::byte> scratch, MixedSevenBindingProposalV1& output,
    MixedSevenBindingReceiptV1& receipt, const MixedSevenBindingOptionsV1 options) noexcept {
  Work work{};
  if (cancelled(options)) return fail(MixedSevenBindingStatusV1::Cancelled, work);
  if (!source_receipt_valid(source_receipt)) return fail(MixedSevenBindingStatusV1::InvalidSourceReceipt, work);

  const auto* profile = record(source, scratch, "profile", "profile.d4.mixed-seven", work);
  if (work.exceeded) return fail(MixedSevenBindingStatusV1::WorkBudgetExceeded, work);
  if (profile == nullptr || !field_named(source, scratch, *profile, "generation", "2", work) ||
      !field_named(source, scratch, *profile, "dimension", "4", work) ||
      !field_named(source, scratch, *profile, "profile_kind", "MixedSeven", work)) {
    return fail(MixedSevenBindingStatusV1::InvalidProfile, work);
  }
  const auto* catalog = record(source, scratch, "faction_catalog", "faction-catalog.d4.common", work);
  if (work.exceeded) return fail(MixedSevenBindingStatusV1::WorkBudgetExceeded, work);
  if (catalog == nullptr || !field_named(source, scratch, *catalog, "generation", "2", work)) {
    return fail(MixedSevenBindingStatusV1::InvalidCatalog, work);
  }
  const auto* roster = record(source, scratch, "encounter_roster", "encounter.d4.counterfold-judge", work);
  if (work.exceeded) return fail(MixedSevenBindingStatusV1::WorkBudgetExceeded, work);
  if (roster == nullptr) return fail(MixedSevenBindingStatusV1::MissingRecord, work);

  MixedSevenBindingProposalV1 candidate{};
  candidate.catalog_generation = kMixedSevenCatalogGenerationV1;
  candidate.profile_identity = identity(profile->id);
  candidate.faction_catalog_identity = identity(catalog->id);

  for (std::size_t lane = 0U; lane < kMixedSevenLaneCapacityV1; ++lane) {
    if (cancelled(options)) return fail(MixedSevenBindingStatusV1::Cancelled, work);
    const auto& keys = kLaneKeys[lane];
    std::uint16_t lane_value = 0U;
    if (!field(source, scratch, *roster, keys.lane, lane_value, work)) {
      return fail(MixedSevenBindingStatusV1::MissingLane, work);
    }
    const std::array<std::string_view, kMixedSevenLaneCapacityV1> lane_values = {
        "0", "1", "2", "3", "4", "5", "6", "7"};
    if (!named(source, scratch, lane_value, lane_values[lane])) {
      bool duplicate = false;
      for (std::size_t other = 0U; other < kMixedSevenLaneCapacityV1; ++other) {
        if (other == lane) continue;
        std::uint16_t other_value = 0U;
        if (field(source, scratch, *roster, kLaneKeys[other].lane, other_value, work) &&
            other_value == lane_value) duplicate = true;
      }
      return fail(duplicate ? MixedSevenBindingStatusV1::DuplicateLane : MixedSevenBindingStatusV1::WrongLane, work);
    }
    if (!field_named(source, scratch, *roster, keys.role, kRoles[lane], work)) {
      return fail(MixedSevenBindingStatusV1::InvalidLaneRole, work);
    }
    const auto expected_state = lane == 7U ? "reserved" : "active";
    if (!field_named(source, scratch, *roster, keys.state, expected_state, work)) {
      return fail(MixedSevenBindingStatusV1::InvalidLaneState, work);
    }
    auto& bound = candidate.lanes[lane];
    bound.lane = static_cast<std::uint8_t>(lane);
    bound.role = static_cast<MixedSevenLaneRoleV1>(lane);
    bound.active = lane < kMixedSevenActiveLaneCountV1 ? 1U : 0U;
    bound.faction_catalog_identity = identity(catalog->id);
    if (lane == 7U) {
      std::uint16_t forbidden_content = 0U;
      if (field(source, scratch, *roster, ".7.actor_id", forbidden_content, work) ||
          field(source, scratch, *roster, ".7.boss_component_id", forbidden_content, work)) {
        return fail(MixedSevenBindingStatusV1::WrongContentIdentity, work);
      }
      continue;
    }

    const bool actor_lane = lane < 5U;
    const auto content_key = actor_lane ? keys.actor : keys.component;
    const auto expected_content = actor_lane ? kActorIds[lane] : kComponentIds[lane];
    std::uint16_t content = 0U;
    if (!field(source, scratch, *roster, content_key, content, work)) {
      return fail(MixedSevenBindingStatusV1::WrongContentIdentity, work);
    }
    if (!named(source, scratch, content, expected_content)) {
      for (std::size_t previous = 0U; previous < lane; ++previous) {
        if (candidate.lanes[previous].content_identity.string_index == content) {
          return fail(MixedSevenBindingStatusV1::IdentityAlias, work);
        }
      }
      return fail(MixedSevenBindingStatusV1::WrongContentIdentity, work);
    }
    bound.content_identity = identity(content);
    if (!reference(source, scratch, keys.reference, actor_lane ? "actor" : "boss_component", content, work)) {
      return fail(MixedSevenBindingStatusV1::UnboundReference, work);
    }

    if (actor_lane) {
      const auto* actor = record(source, scratch, "actors", expected_content, work);
      if (actor == nullptr) return fail(MixedSevenBindingStatusV1::MissingRecord, work);
      std::uint16_t faction = 0U;
      if (!field(source, scratch, *actor, "faction_id", faction, work) ||
          !named(source, scratch, faction, kFactionIds[lane])) {
        return fail(MixedSevenBindingStatusV1::FactionLaundering, work);
      }
      const auto* faction_record = record(source, scratch, "factions", kFactionIds[lane], work);
      if (faction_record == nullptr || !field_named(source, scratch, *faction_record, "catalog_id",
                                                     "faction-catalog.d4.common", work) ||
          !field_named(source, scratch, *faction_record, "catalog_generation", "2", work)) {
        return fail(MixedSevenBindingStatusV1::InvalidFaction, work);
      }
      std::uint16_t faction_doctrine = 0U;
      std::uint16_t actor_doctrine = 0U;
      if (!field(source, scratch, *faction_record, "doctrine", faction_doctrine, work) ||
          !field(source, scratch, *actor, "doctrine", actor_doctrine, work) ||
          !reference(source, scratch, expected_content, "faction", faction, work)) {
        return fail(MixedSevenBindingStatusV1::InvalidDoctrine, work);
      }
      bound.faction_identity = identity(faction);
      bound.faction_doctrine_identity = identity(faction_doctrine);
      bound.actor_doctrine_identity = identity(actor_doctrine);
      std::uint16_t action = 0U;
      std::uint16_t tell = 0U;
      if (!field(source, scratch, *actor, "legal_actions.0", action, work) ||
          !named(source, scratch, action, kActionIds[lane]) ||
          !field(source, scratch, *actor, "tell_ids.0", tell, work) ||
          !named(source, scratch, tell, kPrimaryTellIds[lane]) ||
          !reference(source, scratch, expected_content, "action", action, work) ||
          !reference(source, scratch, expected_content, "tell", tell, work)) {
        return fail(MixedSevenBindingStatusV1::UnboundReference, work);
      }
      const auto* action_record = record(source, scratch, "abilities", kActionIds[lane], work);
      const auto* tell_record = record(source, scratch, "tells", kPrimaryTellIds[lane], work);
      if (action_record == nullptr || !reference(source, scratch, kActionIds[lane], "tell", tell, work)) {
        return fail(MixedSevenBindingStatusV1::InvalidAction, work);
      }
      if (tell_record == nullptr) return fail(MixedSevenBindingStatusV1::InvalidTell, work);
      bound.primary_action_identity = identity(action);
      bound.tell_identities[0] = identity(tell);
      bound.tell_count = 1U;
      std::uint16_t second_tell = 0U;
      const bool has_second_tell = field(source, scratch, *actor, "tell_ids.1", second_tell, work);
      if (kSecondaryTellIds[lane].empty()) {
        if (has_second_tell) return fail(MixedSevenBindingStatusV1::InvalidTell, work);
      } else {
        if (!has_second_tell || !named(source, scratch, second_tell, kSecondaryTellIds[lane]) ||
            !reference(source, scratch, expected_content, "tell", second_tell, work)) {
          return fail(MixedSevenBindingStatusV1::UnboundReference, work);
        }
        bound.tell_identities[1] = identity(second_tell);
        bound.tell_count = 2U;
      }
      auto& adapter = candidate.embodiment_requests[candidate.embodiment_request_count++];
      adapter.lane = static_cast<std::uint8_t>(lane);
      adapter.role = bound.role;
      adapter.actor_identity = identity(actor->id);
      adapter.faction_catalog_identity = bound.faction_catalog_identity;
      adapter.faction_identity = bound.faction_identity;
      adapter.faction_doctrine_identity = bound.faction_doctrine_identity;
      adapter.actor_doctrine_identity = bound.actor_doctrine_identity;
      adapter.primary_action_identity = bound.primary_action_identity;
      adapter.primary_tell_identity = bound.tell_identities[0];
      if (!adapter_field(source, scratch, *actor, "heads.content", adapter.content_head_identity, work) ||
          !adapter_field(source, scratch, *actor, "heads.law", adapter.law_head_identity, work) ||
          !adapter_field(source, scratch, *actor, "heads.habitat", adapter.habitat_head_identity, work) ||
          !adapter_field(source, scratch, *actor, "habitat_id", adapter.habitat_identity, work)) {
        return fail(MixedSevenBindingStatusV1::MissingRecord, work);
      }
    } else {
      const auto* boss = record(source, scratch, "bosses", "boss.counterfold.judge", work);
      if (boss == nullptr || !field_named(source, scratch, *boss, "parent_encounter_id",
                                          "encounter.d4.counterfold-judge", work) ||
          !reference(source, scratch, "boss.counterfold.judge", "encounter", roster->id, work)) {
        return fail(MixedSevenBindingStatusV1::InvalidBossParent, work);
      }
      const auto component = lane - 5U;
      std::uint16_t component_id = 0U;
      std::uint16_t action = 0U;
      if (!field(source, scratch, *boss, kBossComponentIdKeys[component], component_id, work) ||
          component_id != content || !field(source, scratch, *boss, kBossComponentActionKeys[component], action, work) ||
          !field_named(source, scratch, *boss, kBossComponentPhaseKeys[component],
                       kBossComponentPhases[component], work) ||
          !named(source, scratch, action, kActionIds[lane]) ||
          !reference(source, scratch, "boss.counterfold.judge", "action", action, work)) {
        return fail(MixedSevenBindingStatusV1::InvalidBossComponent, work);
      }
      const auto* action_record = record(source, scratch, "abilities", kActionIds[lane], work);
      std::uint16_t tell = 0U;
      if (action_record == nullptr || !field(source, scratch, *action_record, "tell_ids.0", tell, work) ||
          !named(source, scratch, tell, kPrimaryTellIds[lane]) ||
          !reference(source, scratch, kActionIds[lane], "tell", tell, work)) {
        return fail(MixedSevenBindingStatusV1::InvalidAction, work);
      }
      const auto* faction_record = record(source, scratch, "factions", kFactionIds[lane], work);
      std::uint16_t faction_doctrine = 0U;
      if (faction_record == nullptr || !field(source, scratch, *faction_record, "doctrine", faction_doctrine, work)) {
        return fail(MixedSevenBindingStatusV1::InvalidFaction, work);
      }
      std::uint16_t faction = faction_record->id;
      bound.faction_identity = identity(faction);
      bound.faction_doctrine_identity = identity(faction_doctrine);
      bound.primary_action_identity = identity(action);
      bound.tell_identities[0] = identity(tell);
      bound.tell_count = 1U;
      bound.boss_parent_identity = identity(boss->id);
    }
  }
  if (work.exceeded) return fail(MixedSevenBindingStatusV1::WorkBudgetExceeded, work);
  if (candidate.embodiment_request_count != 5U) return fail(MixedSevenBindingStatusV1::NonCanonicalResult, work);

  MixedSevenBindingReceiptV1 receipt_candidate{};
  receipt_candidate.active_lane_count = static_cast<std::uint8_t>(kMixedSevenActiveLaneCountV1);
  receipt_candidate.catalog_generation = kMixedSevenCatalogGenerationV1;
  receipt_candidate.work_units = work.used;
  receipt_candidate.source_transport_sha256 = source_receipt.transport_sha256;
  output = candidate;
  receipt = receipt_candidate;
  return {.status = MixedSevenBindingStatusV1::Ready, .work_units = work.used};
}

}  // namespace latticewake::content::mixed_v2::binding
