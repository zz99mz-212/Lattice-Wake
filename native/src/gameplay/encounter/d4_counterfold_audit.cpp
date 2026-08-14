#include "gameplay/encounter/d4_counterfold_audit.hpp"

#include <limits>
#include <string_view>
#include <utility>

namespace latticewake::gameplay::encounter {
namespace {

using content::catalog::Catalog;
using content::catalog::EntryCategory;

constexpr std::uint64_t kFnvOffset = UINT64_C(1469598103934665603);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::string_view kCatalogId = "catalog.slice-d4.1";

constexpr std::array<std::pair<D4EncounterMember, std::pair<EntryCategory, std::string_view>>,
                     kD4EncounterMemberCount>
    kRequiredMembers = {{
        {D4EncounterMember::Encounter,
         {EntryCategory::Encounter, "encounter.d4.counterfold-audit"}},
        {D4EncounterMember::PlayerChampion,
         {EntryCategory::Champion, "champion.pathfinder"}},
        {D4EncounterMember::AlliedChampion,
         {EntryCategory::Champion, "champion.foldwarden.ora"}},
        {D4EncounterMember::Ghost, {EntryCategory::Ghost, "ghost.counterfold"}},
        {D4EncounterMember::GhostFallbackPolicy,
         {EntryCategory::FallbackPolicy, "fallback.prism-herald"}},
        {D4EncounterMember::EnemyChampion,
         {EntryCategory::Champion, "champion.enemy.prism-herald"}},
        {D4EncounterMember::Boss, {EntryCategory::Boss, "boss.counterfold.judge"}},
        {D4EncounterMember::Quest, {EntryCategory::Quest, "quest.foldwarden-oath"}},
        {D4EncounterMember::FountainAnchor,
         {EntryCategory::Anchor, "anchor.garden-gate"}},
        {D4EncounterMember::FountainZone,
         {EntryCategory::ClimateZone, "zone.fountain-ring"}},
        {D4EncounterMember::CounterplayAbility,
         {EntryCategory::Ability, "ability.foldwarden.counterfold"}},
        {D4EncounterMember::Weather,
         {EntryCategory::Weather, "weather.counterfold-hail"}},
        {D4EncounterMember::BossTell,
         {EntryCategory::Tell, "tell.colossus.anchor-strike"}},
        {D4EncounterMember::WeatherTell,
         {EntryCategory::Tell, "tell.weather.counterfold-hail"}},
    }};

constexpr std::array<ControlDeclaration, kD4EncounterControlCount> kControls = {
    ControlDeclaration::ActiveSpectralStrike,
    ControlDeclaration::ActiveRoutePulse,
    ControlDeclaration::ReservedPendingCanonicalAction,
    ControlDeclaration::ReservedPendingCanonicalAction,
    ControlDeclaration::ActiveCausalBandage,
    ControlDeclaration::ReservedPendingCanonicalAction,
};

[[nodiscard]] constexpr std::size_t member_index(D4EncounterMember member) noexcept {
  return static_cast<std::size_t>(member);
}

[[nodiscard]] const content::catalog::AdmittedEntry *entry_at(
    const Catalog &catalog, std::uint8_t index) noexcept {
  return index < catalog.entry_count ? &catalog.entries[index] : nullptr;
}

[[nodiscard]] bool entry_references(const content::catalog::AdmittedEntry &entry,
                                    std::uint8_t target) noexcept {
  if (entry.reference_count > entry.references.size()) return false;
  for (std::size_t index = 0; index < entry.reference_count; ++index) {
    if (entry.references[index] == target) return true;
  }
  return false;
}

[[nodiscard]] bool binding_shape_valid(const D4CounterfoldAuditBinding &binding) noexcept {
  if (binding.contract_version != kD4EncounterContractVersion ||
      binding.head.catalog_digest == 0U || binding.head.content_generation == 0U ||
      binding.controls != kControls)
    return false;
  for (const auto index : binding.member_indexes) {
    if (index >= content::catalog::kMaximumEntries) return false;
  }
  return true;
}

[[nodiscard]] bool observation_valid(const D4CounterfoldAuditObservation &observation) noexcept {
  if (observation.content_head.catalog_digest == 0U ||
      observation.content_head.content_generation == 0U || observation.session_id == 0U ||
      observation.current_simulation_hash == 0U || observation.world_head == 0U ||
      observation.objective_head == 0U || observation.climate_head == 0U)
    return false;
  if (observation.counterfold_hail_disclosed &&
      observation.disclosed_weather_event_id == 0U)
    return false;
  if (observation.at_garden_gate_fountain && !observation.return_route_disclosed)
    return false;
  return true;
}

[[nodiscard]] bool command_authority_valid(const sim::Command &command,
                                           const D4CounterfoldAuditObservation &observation,
                                           std::uint64_t &target_tick) noexcept {
  if (observation.current_simulation_tick == std::numeric_limits<std::uint64_t>::max())
    return false;
  target_tick = observation.current_simulation_tick + 1U;
  return command.envelope_version == sim::kCommandEnvelopeVersion &&
         command.session_id == observation.session_id && command.target_tick == target_tick &&
         command.issuer_id == 0U && command.actor_id == 0U &&
         command.ruleset_generation == sim::kRulesetGeneration &&
         command.content_compatibility_generation == sim::kContentCompatibilityGeneration &&
         command.tick_pipeline_version == sim::kInitialTickPipelineVersion;
}

[[nodiscard]] bool confirmation_valid(const D4EncounterConfirmation &confirmation,
                                      const D4CounterfoldAuditObservation &observation) noexcept {
  return confirmation.contract_version == kD4EncounterContractVersion &&
         confirmation.content_head.catalog_digest == observation.content_head.catalog_digest &&
         confirmation.content_head.content_generation == observation.content_head.content_generation &&
         confirmation.simulation_tick == observation.current_simulation_tick &&
         confirmation.simulation_hash == observation.current_simulation_hash;
}

void write_u8(std::span<std::byte> output, std::size_t &cursor, std::uint8_t value) noexcept {
  output[cursor++] = static_cast<std::byte>(value);
}

void write_u32(std::span<std::byte> output, std::size_t &cursor, std::uint32_t value) noexcept {
  for (unsigned shift = 0; shift < 32U; shift += 8U)
    write_u8(output, cursor, static_cast<std::uint8_t>(value >> shift));
}

void write_u64(std::span<std::byte> output, std::size_t &cursor, std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U)
    write_u8(output, cursor, static_cast<std::uint8_t>(value >> shift));
}

[[nodiscard]] std::uint64_t digest(std::span<const std::byte> input) noexcept {
  std::uint64_t result = kFnvOffset;
  for (const auto byte : input) {
    result ^= static_cast<std::uint8_t>(byte);
    result *= kFnvPrime;
  }
  return result;
}

} // namespace

BindingStatus bind_d4_counterfold_audit(const Catalog &catalog, D4EncounterContentHead head,
                                        D4CounterfoldAuditBinding &binding) noexcept {
  binding = {};
  if (head.catalog_digest == 0U || head.content_generation == 0U)
    return BindingStatus::InvalidContentHead;
  if (catalog.header.catalog_id.view() != kCatalogId || catalog.header.dimension != 4U ||
      catalog.header.content_generation != head.content_generation ||
      catalog.entry_count == 0U || catalog.entry_count > catalog.entries.size())
    return BindingStatus::InvalidCatalog;

  D4CounterfoldAuditBinding candidate{};
  candidate.head = head;
  candidate.controls = kControls;
  for (const auto &[member, expected] : kRequiredMembers) {
    const auto *found = content::catalog::find(catalog, expected.first, expected.second);
    if (found == nullptr) return BindingStatus::MissingRequiredIdentity;
    const auto index = static_cast<std::size_t>(found - catalog.entries.data());
    if (index >= catalog.entry_count) return BindingStatus::InvalidCatalog;
    candidate.member_indexes[member_index(member)] = static_cast<std::uint8_t>(index);
  }

  const auto *encounter = entry_at(
      catalog, candidate.member_indexes[member_index(D4EncounterMember::Encounter)]);
  if (encounter == nullptr) return BindingStatus::InvalidCatalog;
  for (const auto member : {D4EncounterMember::AlliedChampion,
                            D4EncounterMember::Ghost,
                            D4EncounterMember::EnemyChampion,
                            D4EncounterMember::Boss,
                            D4EncounterMember::Quest,
                            D4EncounterMember::Weather}) {
    if (!entry_references(*encounter,
                          candidate.member_indexes[member_index(member)]))
      return BindingStatus::MissingEncounterRelationship;
  }
  const auto *ghost = entry_at(
      catalog, candidate.member_indexes[member_index(D4EncounterMember::Ghost)]);
  if (ghost == nullptr || !entry_references(
                             *ghost,
                             candidate.member_indexes[member_index(
                                 D4EncounterMember::GhostFallbackPolicy)]))
    return BindingStatus::MissingEncounterRelationship;
  if (candidate.controls[static_cast<std::size_t>(ControlSlot::Q)] !=
          ControlDeclaration::ActiveSpectralStrike ||
      candidate.controls[static_cast<std::size_t>(ControlSlot::W)] !=
          ControlDeclaration::ActiveRoutePulse ||
      candidate.controls[static_cast<std::size_t>(ControlSlot::D)] !=
          ControlDeclaration::ActiveCausalBandage)
    return BindingStatus::MissingControlDeclaration;
  binding = candidate;
  return BindingStatus::Ready;
}

D4EncounterReceipt reduce_d4_counterfold_audit(
    const D4CounterfoldAuditRequest &request) noexcept {
  D4EncounterReceipt receipt{};
  if (request.binding == nullptr) return receipt;
  if (!binding_shape_valid(*request.binding)) {
    receipt.status = EncounterStatus::InvalidBinding;
    return receipt;
  }
  receipt.catalog_digest = request.binding->head.catalog_digest;
  receipt.binding_status = BindingStatus::Ready;
  receipt.examined_members = static_cast<std::uint32_t>(kD4EncounterMemberCount);
  receipt.operation_count = receipt.examined_members;
  if (request.observation.content_head.catalog_digest != request.binding->head.catalog_digest ||
      request.observation.content_head.content_generation !=
          request.binding->head.content_generation) {
    receipt.status = EncounterStatus::StaleContentHead;
    return receipt;
  }
  if (!observation_valid(request.observation)) {
    receipt.status = EncounterStatus::InvalidObservation;
    return receipt;
  }
  receipt.simulation_hash = request.observation.current_simulation_hash;
  receipt.weather_event_id = request.observation.disclosed_weather_event_id;
  if (request.previous != nullptr &&
      !confirmation_valid(*request.previous, request.observation)) {
    receipt.status = EncounterStatus::StaleConfirmation;
    return receipt;
  }
  if (sim::validate_action_payload(request.command) != sim::ActionPayloadStatus::Ready) {
    receipt.status = EncounterStatus::MalformedCommand;
    return receipt;
  }
  if (!command_authority_valid(request.command, request.observation, receipt.target_tick)) {
    receipt.status = EncounterStatus::WrongCommandAuthority;
    return receipt;
  }
  ++receipt.operation_count;

  const bool pulse_confirmed = request.previous != nullptr &&
                               request.previous->route_pulse_committed;
  switch (request.command.kind) {
  case sim::ActionKind::RoutePulse:
    if (!request.observation.counterfold_hail_disclosed ||
        !request.observation.return_route_disclosed) {
      receipt.status = EncounterStatus::WeatherCounterplayMissing;
      return receipt;
    }
    receipt.status = EncounterStatus::Ready;
    receipt.candidate = {.lifecycle = EncounterLifecycle::CounterplayPrepared,
                         .boss_phase = BossPhase::CounterfoldTelegraphPending,
                         .required_action = RequiredCanonicalAction::TelegraphBossStrike,
                         .tell_member_index = request.binding->member_indexes[member_index(
                             D4EncounterMember::WeatherTell)],
                         .requires_confirmation = true,
                         .fountain_recovery_proposed = false,
                         .quest_objective_proposed = true};
    return receipt;
  case sim::ActionKind::CausalBandage:
    if (!request.observation.at_garden_gate_fountain ||
        !request.observation.fountain_supply_admitted ||
        request.command.payload_size != sim::kMaximumCommandPayloadBytes ||
        sim::detail::read_u64_le(request.command.payload, 0) !=
            request.observation.player_target.target_universe_generation ||
        sim::detail::read_u64_le(request.command.payload, 8) !=
            request.observation.player_target.target_spawn_serial) {
      receipt.status = EncounterStatus::FountainUnavailable;
      return receipt;
    }
    receipt.status = EncounterStatus::Ready;
    receipt.candidate = {.lifecycle = pulse_confirmed
                                          ? EncounterLifecycle::CounterplayPrepared
                                          : EncounterLifecycle::FountainRecoveryProposed,
                         .boss_phase = BossPhase::WeatherClaim,
                         .required_action = RequiredCanonicalAction::None,
                         .tell_member_index = request.binding->member_indexes[member_index(
                             D4EncounterMember::FountainAnchor)],
                         .requires_confirmation = true,
                         .fountain_recovery_proposed = true,
                         .quest_objective_proposed = false};
    return receipt;
  case sim::ActionKind::TelegraphBossStrike:
  case sim::ActionKind::CommitBossStrike:
  case sim::ActionKind::GuardObjective:
    receipt.status = EncounterStatus::CanonicalActionUnavailable;
    return receipt;
  default:
    receipt.status = EncounterStatus::WrongControlIntent;
    return receipt;
  }
}

ReceiptEncoding encode_d4_encounter_receipt_le(const D4EncounterReceipt &receipt,
                                                std::span<std::byte> output) noexcept {
  // Version + status/binding/candidate flags + six scalar fields. This bound
  // is intentionally fixed so language bindings can preallocate once.
  constexpr std::size_t kEncodedSize = 64;
  if (output.size() < kEncodedSize)
    return {.status = ReceiptEncodingStatus::BufferTooSmall};
  if (receipt.status == EncounterStatus::MissingBinding || receipt.catalog_digest == 0U)
    return {.status = ReceiptEncodingStatus::InvalidReceipt};
  std::array<std::byte, kEncodedSize> staged{};
  std::size_t cursor = 0;
  write_u32(staged, cursor, kD4EncounterContractVersion);
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.status));
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.binding_status));
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.candidate.lifecycle));
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.candidate.boss_phase));
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.candidate.required_action));
  write_u8(staged, cursor, receipt.candidate.tell_member_index);
  write_u8(staged, cursor, receipt.candidate.requires_confirmation ? 1U : 0U);
  write_u8(staged, cursor, receipt.candidate.fountain_recovery_proposed ? 1U : 0U);
  write_u8(staged, cursor, receipt.candidate.quest_objective_proposed ? 1U : 0U);
  write_u8(staged, cursor, 0U);
  write_u8(staged, cursor, 0U);
  write_u8(staged, cursor, 0U);
  write_u8(staged, cursor, 0U);
  write_u32(staged, cursor, receipt.examined_members);
  write_u32(staged, cursor, receipt.operation_count);
  write_u64(staged, cursor, receipt.catalog_digest);
  write_u64(staged, cursor, receipt.simulation_hash);
  write_u64(staged, cursor, receipt.target_tick);
  write_u64(staged, cursor, receipt.weather_event_id);
  while (cursor < staged.size()) write_u8(staged, cursor, 0U);
  for (std::size_t index = 0; index < staged.size(); ++index) output[index] = staged[index];
  return {.status = ReceiptEncodingStatus::Ready,
          .bytes_written = staged.size(),
          .digest = digest(staged)};
}

} // namespace latticewake::gameplay::encounter
