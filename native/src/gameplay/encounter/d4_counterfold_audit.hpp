#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "content/catalog/catalog.hpp"
#include "sim/commands/command.hpp"

// ENC-D4-001 is a pure, fixed-capacity encounter planner for the authored
// Counterfold Audit.  It is deliberately not simulation state.  The caller
// may turn a Ready candidate into a confirmation only after the exact command
// has committed through sim::Simulation and the returned hash has been copied
// into D4EncounterConfirmation.  This keeps commands, combat, fountain stock,
// objectives, bosses, and saves under the canonical simulation authority.
namespace latticewake::gameplay::encounter {

constexpr std::uint32_t kD4EncounterContractVersion = 1;
constexpr std::size_t kD4EncounterControlCount = 6;
constexpr std::size_t kMaximumD4EncounterReceiptBytes = 160;

enum class D4EncounterMember : std::uint8_t {
  Encounter = 0,
  PlayerChampion,
  AlliedChampion,
  Ghost,
  GhostFallbackPolicy,
  EnemyChampion,
  Boss,
  Quest,
  FountainAnchor,
  FountainZone,
  CounterplayAbility,
  Weather,
  BossTell,
  WeatherTell,
  Count,
};

constexpr std::size_t kD4EncounterMemberCount =
    static_cast<std::size_t>(D4EncounterMember::Count);

enum class ControlSlot : std::uint8_t { Q = 0, W, E, R, D, F };

enum class ControlDeclaration : std::uint8_t {
  ActiveSpectralStrike = 1,
  ActiveRoutePulse,
  ActiveCausalBandage,
  ReservedPendingCanonicalAction,
};

enum class EncounterLifecycle : std::uint8_t {
  Forecasted = 1,
  CounterplayPrepared,
  BossTelegraphPending,
  FountainRecoveryProposed,
};

enum class BossPhase : std::uint8_t {
  WeatherClaim = 1,
  CounterfoldTelegraphPending,
};

enum class RequiredCanonicalAction : std::uint8_t {
  None = 0,
  TelegraphBossStrike,
  CommitBossStrike,
  GuardObjective,
};

// This is the identity head published by the cooked-content runtime.  The
// runtime must provide the digest of its fully admitted catalog; the planner
// cannot recompute that digest without owning the catalog loading lifecycle.
struct D4EncounterContentHead final {
  std::uint64_t catalog_digest = 0;
  std::uint32_t content_generation = 0;
};

// Indexes are into a specific admitted Catalog whose identity is pinned by
// `head`.  They are not durable IDs and may not cross a content-head change.
struct D4CounterfoldAuditBinding final {
  std::uint32_t contract_version = kD4EncounterContractVersion;
  D4EncounterContentHead head{};
  std::array<std::uint8_t, kD4EncounterMemberCount> member_indexes{};
  std::array<ControlDeclaration, kD4EncounterControlCount> controls{};
};

enum class BindingStatus : std::uint8_t {
  Ready = 0,
  InvalidContentHead,
  InvalidCatalog,
  MissingRequiredIdentity,
  MissingEncounterRelationship,
  MissingControlDeclaration,
};

// Bind the stable authored identities in catalog.slice-d4.1.  `catalog` must
// already have passed catalog::admit(); this function makes no parser, loader,
// or allocation authority.  On failure `binding` is reset to zero.
[[nodiscard]] BindingStatus bind_d4_counterfold_audit(
    const content::catalog::Catalog &catalog, D4EncounterContentHead head,
    D4CounterfoldAuditBinding &binding) noexcept;

// Composers obtain this after a real Simulation tick commits.  It pins the
// derived encounter continuation to the exact native hash and tick, while
// remaining a consumer-side confirmation rather than a canonical state field.
struct D4EncounterConfirmation final {
  std::uint32_t contract_version = kD4EncounterContractVersion;
  D4EncounterContentHead content_head{};
  std::uint64_t simulation_tick = 0;
  std::uint64_t simulation_hash = 0;
  EncounterLifecycle lifecycle = EncounterLifecycle::Forecasted;
  BossPhase boss_phase = BossPhase::WeatherClaim;
  bool route_pulse_committed = false;
  bool bandage_committed = false;
};

// All observations are disclosed snapshots copied by the composition owner.
// In particular, a weather forecast may be visible only when the climate
// system has already published it; no AI or encounter code can query hidden
// canonical weather state through this structure.
struct D4CounterfoldAuditObservation final {
  D4EncounterContentHead content_head{};
  std::uint64_t session_id = 0;
  std::uint64_t current_simulation_tick = 0;
  std::uint64_t current_simulation_hash = 0;
  std::uint64_t world_head = 0;
  std::uint64_t objective_head = 0;
  std::uint64_t climate_head = 0;
  std::uint64_t disclosed_weather_event_id = 0;
  bool counterfold_hail_disclosed = false;
  bool return_route_disclosed = false;
  bool at_garden_gate_fountain = false;
  bool fountain_supply_admitted = false;
  // Stable targets copied from the current roster publication.  They make a
  // future target-bearing action fail closed if the roster has changed.
  sim::TargetActorPayload player_target{};
  sim::TargetActorPayload ghost_target{};
};

struct D4CounterfoldAuditRequest final {
  const D4CounterfoldAuditBinding *binding = nullptr;
  const D4EncounterConfirmation *previous = nullptr;
  D4CounterfoldAuditObservation observation{};
  sim::Command command{};
};

enum class EncounterStatus : std::uint8_t {
  Ready = 0,
  MissingBinding,
  InvalidBinding,
  StaleContentHead,
  InvalidObservation,
  StaleConfirmation,
  MalformedCommand,
  WrongCommandAuthority,
  WrongControlIntent,
  WeatherCounterplayMissing,
  FountainUnavailable,
  CanonicalActionUnavailable,
};

// A candidate is safe to render as a predicted consequence but never to save
// or use as gameplay authority. `requires_confirmation` stays true even for
// a ready command because a later simulation rejection must discard it.
struct D4EncounterCandidate final {
  EncounterLifecycle lifecycle = EncounterLifecycle::Forecasted;
  BossPhase boss_phase = BossPhase::WeatherClaim;
  RequiredCanonicalAction required_action = RequiredCanonicalAction::None;
  std::uint8_t tell_member_index = 0;
  bool requires_confirmation = true;
  bool fountain_recovery_proposed = false;
  bool quest_objective_proposed = false;
};

struct D4EncounterReceipt final {
  EncounterStatus status = EncounterStatus::MissingBinding;
  BindingStatus binding_status = BindingStatus::InvalidCatalog;
  std::uint64_t catalog_digest = 0;
  std::uint64_t simulation_hash = 0;
  std::uint64_t target_tick = 0;
  std::uint64_t weather_event_id = 0;
  std::uint32_t examined_members = 0;
  std::uint32_t operation_count = 0;
  D4EncounterCandidate candidate{};
};

// O(M) with M=14 stable members and no allocation. It validates only the
// encounter counterplay command surface currently consumed by this reducer:
// RoutePulse (authored Pathfinder W) and CausalBandage (authored D).
// Pathfinder's executable Spectral Strike remains the Q combat command owned
// by Simulation; it does not silently advance the weather counterplay phase.
// E/R/F remain explicit reserved slots.
// Boss telegraph/commit and objective actions are reported as unavailable,
// rather than being smuggled around Simulation.
[[nodiscard]] D4EncounterReceipt reduce_d4_counterfold_audit(
    const D4CounterfoldAuditRequest &request) noexcept;

enum class ReceiptEncodingStatus : std::uint8_t {
  Ready = 0,
  BufferTooSmall,
  InvalidReceipt,
};

struct ReceiptEncoding final {
  ReceiptEncodingStatus status = ReceiptEncodingStatus::InvalidReceipt;
  std::size_t bytes_written = 0;
  std::uint64_t digest = 0;
};

// Writes fixed semantic fields in canonical little-endian order, never native
// object bytes. A failed write leaves `output` untouched.
[[nodiscard]] ReceiptEncoding encode_d4_encounter_receipt_le(
    const D4EncounterReceipt &receipt, std::span<std::byte> output) noexcept;

} // namespace latticewake::gameplay::encounter
