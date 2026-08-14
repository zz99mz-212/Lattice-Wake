#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "gameplay/climate/climate_gameplay.hpp"
#include "physics/time_causality.hpp"
#include "sim/actors/actor.hpp"
#include "sim/actors/population/d4_population_admission_v1.hpp"
#include "sim/combat/combat.hpp"
#include "sim/commands/command.hpp"
#include "sim/state/mixed_resident/d4_resident_binding_v2.hpp"
#include "universe/seams/seam.hpp"
#include "universe/topology/sparse_topology.hpp"

namespace latticewake::sim::integration {

// v5 binds each admitted issuer head to the resident's immutable stable
// identity.  The command envelope itself remains v1: this is canonical-state
// encoding, not an ABI reinterpretation.
// v6 adds the registered Return Vow seam and its settled, bounded journey
// evidence.  The evidence is simulation-owned rather than a presentation
// acknowledgement, so it participates in every canonical hash.
// v7 binds an optional, sealed D4 population admission receipt to the one
// simulation authority.  It records identity/lane provenance only; roster
// resources, inventory, status, position, and combat remain owned elsewhere.
constexpr std::uint32_t kD4CanonicalEncodingVersion = 7;
constexpr std::size_t kD4ResidentActorCount = 2;
constexpr std::uint32_t kD4SingleAuthorityCanonicalEncodingVersionV10 = 8;
constexpr std::size_t kD4ResidentTransitCapacityV10 =
    state::mixed_resident::kD4ResidentBindingActiveCountV2;
// Role lane -> canonical transit slot. Player and ordinary hostile retain the
// two operational D4 slots; every other resident receives a distinct owner.
constexpr std::array<std::uint8_t, kD4ResidentTransitCapacityV10>
    kD4ResidentTransitSlotByLaneV10{0U, 2U, 1U, 3U, 4U, 5U, 6U};
constexpr std::uint64_t kD4PlayerNode = 1;
constexpr std::uint64_t kD4SeamSourceNode = 2;
constexpr std::uint64_t kD4SeamDestinationNode = 3;
constexpr std::uint64_t kD4NegativeAxis0Node = 4;
constexpr std::uint64_t kD4SeamId = 700;
constexpr std::uint64_t kD4ReturnVowSeamId = 701;
constexpr std::uint8_t kD4TransitionPayloadBytes = 16;
// The D4 vertical slice persists exactly this many active-or-scheduled weather
// events in its canonical base-state image. D4 admission must never publish a
// climate timeline that cannot be saved and resumed by the same profile.
constexpr std::size_t kD4ClimatePersistenceEventCapacity = 4;

// ENC-D4-001 owns a single fixed encounter record.  Its identifiers are
// admitted content-stable heads, never display strings or planner pointers.
// The resident actor roster remains the two-actor D4 slice; this record binds
// the authored champion/ghost/enemy-champion/boss roles to that bounded live
// authority without introducing an unbounded actor population.
constexpr std::uint32_t kD4EncounterStateVersion = 1;
constexpr std::uint32_t kD4FountainStockCapacity = 3;

enum class D4BossPhase : std::uint8_t {
  WeatherClaim = 1,
  TelegraphVisible,
  TelegraphGuarded,
  StrikeResolved,
};

struct D4EncounterState final {
  std::uint32_t version = kD4EncounterStateVersion;
  std::uint64_t encounter_id = 0;
  std::uint64_t content_head = 0;
  std::uint64_t roster_head = 0;
  std::uint64_t player_champion_id = 0;
  std::uint64_t ghost_id = 0;
  std::uint64_t enemy_champion_id = 0;
  std::uint64_t boss_id = 0;
  std::uint64_t objective_id = 0;
  std::uint64_t objective_head = 0;
  std::uint64_t fountain_id = 0;
  std::uint64_t telegraph_tick = 0;
  std::uint64_t guard_tick = 0;
  std::uint32_t fountain_stock = 0;
  std::uint32_t boss_strike_count = 0;
  std::uint32_t objective_guard_count = 0;
  D4BossPhase boss_phase = D4BossPhase::WeatherClaim;
};

// The Return Vow is deliberately tiny: it witnesses the one required D4
// forward/return journey without introducing a dense coordinate volume or an
// unbounded event ledger.  Values become true only after a transit settles at
// the exact transform-derived endpoint.
struct D4ReturnVowEvidence final {
  bool forward_settled = false;
  bool return_settled = false;
  std::uint64_t forward_arrival_tick = 0;
  std::uint64_t return_arrival_tick = 0;
  universe::Coordinate origin{};
  universe::Coordinate folded_destination{};
};

// Setup-only admission seam for CLM-003A.  The caller retains ownership only
// during Simulation construction: D4Environment copies the immutable manifest
// and D4State copies this bounded proposal.  Neither rendering nor a device
// job can retain or replace either value after startup.
struct D4ClimateSetup final {
  const gameplay::climate::contract::ClimateManifest *manifest = nullptr;
  gameplay::climate::ClimateGameplayProposal proposal{};
};

struct D4ClimateProposal final {
  std::uint32_t evolution_contract_version =
      gameplay::climate::evolution::kClimateEvolutionContractVersion;
  std::uint64_t manifest_digest = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_digest = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t deterministic_seed = 0;
  bool scalar_cpu_fallback_complete = false;
  std::size_t emitted_event_count = 0;
  std::array<gameplay::climate::contract::WeatherEvent,
             gameplay::climate::kMaximumClimateGameplayEvents>
      emitted_events{};
};

struct D4ClimateStorage final {
  bool proposal_pending = false;
  D4ClimateProposal proposal{};
  gameplay::climate::ClimateGameplayState state{};
  // Fixed resident candidate/workspace prevents CLM-003A's maximum sparse
  // page from consuming an unbounded fixed-tick stack frame. They are scratch,
  // never hash or export state, and only `state` publishes after Ready.
  gameplay::climate::ClimateGameplayState candidate_state{};
  gameplay::climate::ClimateGameplayWorkspace workspace{};
};

struct D4ClimateRuntime final {
  bool enabled = false;
  std::shared_ptr<D4ClimateStorage> storage{};
  std::shared_ptr<D4ClimateStorage> scratch{};
};

enum class D4Rejection : std::uint8_t {
  None = 0,
  SetupUnavailable,
  MalformedIntent,
  IllegalMovement,
  MovementStateOverflow,
  DuplicateTransition,
  WrongSeamPreview,
  StaleActorPreview,
  TransitionRejected,
  IllegalCombat,
  CombatRejected,
  CausalityRejected,
  TimeRejected,
  CanonicalEncodingRejected = 13,
  // Source-local v3 D4 detail. Existing v2 C ABI maps unknown internal
  // rejections generically and must not have its frozen numeric values moved.
  ClimateRejected = 14,
  // These values are source-local D4 detail.  They deliberately append to the
  // existing diagnostic vocabulary so frozen v1/v2 ABI mappings retain their
  // numeric meanings.
  StaleTopology = 15,
  UnknownObservedEdge,
  StaleTarget,
  UnsupportedAction,
  StaleObjective,
  IllegalEncounter,
  TelegraphMissing,
  TelegraphEarly,
  FountainUnavailable,
  FountainExhausted,
  EncounterStateOverflow,
};

struct D4TransitionPreview {
  bool ready = false;
  // This is a deterministic, expiring semantic receipt derived from the
  // immutable seam identity, topology head, observed actor head, and exact
  // observation tick. It is distinct from the seam id.
  std::uint64_t receipt_id = 0;
  std::uint64_t seam_id = 0;
  std::uint64_t actor_state_head = 0;
  std::uint64_t observation_tick = 0;
  std::uint64_t expires_at_tick = 0;
  std::uint64_t arrival_tick = 0;
  std::array<std::int64_t, 4> destination_axes{};
};

struct D4Environment final {
  explicit D4Environment(std::uint64_t ruleset_generation,
                         const D4ClimateSetup &climate_setup = {}) noexcept;

  universe::AxisSchema schema{};
  universe::SparseTopology topology{universe::AxisSchema{}};
  universe::SeamDefinition seam{};
  universe::SeamDefinition return_vow{};
  physics::UniverseLawSpec law_spec{};
  physics::LawApplicationContext law_context{};
  physics::LawValidationReceipt law_receipt{};
  std::array<physics::CausalNode, 3> causal_nodes{};
  std::array<physics::CausalEdge, 2> causal_edges{};
  std::unique_ptr<const gameplay::climate::contract::ClimateManifest>
      climate_manifest{};
  D4ClimateProposal climate_proposal{};
  bool climate_setup_ready = false;
  bool ready = false;
};

struct D4State final {
  explicit D4State(std::uint64_t content_generation,
                   const D4Environment &environment) noexcept;

  actors::ActorRoster roster;
  actors::ActorId player{};
  actors::ActorId ghost{};
  std::array<universe::ActorTransitState, kD4ResidentTransitCapacityV10>
      transit{};
  std::size_t active_transit_count = kD4ResidentActorCount;
  combat::CombatLedger combat_ledger{};
  physics::TimeState time{};
  physics::CausalEventLedger causal_ledger{};
  std::uint64_t next_combat_causation_id = 1;
  D4EncounterState encounter{};
  D4ReturnVowEvidence return_vow{};
  // False plus a default D4PopulationAdmissionResultV1 is the explicit legacy
  // representation.  When true this is a sealed source-admission witness,
  // never a second actor, combat, transit, or lifecycle authority.
  bool population_admitted = false;
  actors::population::D4PopulationAdmissionResultV1 population_admission{};
  D4ClimateRuntime climate{};
  bool ready = false;
};

enum class D4ResidentCoreStatusV10 : std::uint8_t {
  Ready = 0,
  InvalidSource,
  ResourceRangeExceeded,
  CoordinateRejected,
  RosterRejected,
  BindingRejected,
  ArithmeticOverflow,
};

[[nodiscard]] D4ResidentCoreStatusV10 admit_mixed_resident_core_v10(
    const D4Environment &environment,
    const state::mixed_resident::MixedResidentStateV1 &source,
    D4State &state,
    state::mixed_resident::D4ResidentBindingSetV2 &binding,
    state::mixed_resident::D4ResidentBindingReceiptV2 &receipt) noexcept;

[[nodiscard]] D4ResidentCoreStatusV10 advance_mixed_resident_core_v10(
    const D4Environment &environment, D4State &state,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding) noexcept;

[[nodiscard]] bool validate_mixed_resident_core_v10(
    const D4Environment &environment, const D4State &state,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const state::mixed_resident::D4ResidentBindingReceiptV2 &receipt) noexcept;

[[nodiscard]] bool derive_mixed_resident_semantic_v10(
    const D4Environment &environment, const D4State &state,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const std::array<std::uint64_t, 8> &issuer_sequences,
    state::mixed_resident::MixedResidentStateV1 &output) noexcept;

enum class D4PopulationAdmissionImportStatus : std::uint8_t {
  Imported = 0,
  Cancelled,
  InvalidTiming,
  InvalidAdmission,
  InvalidMapping,
};

// Tests the semantic legacy-empty value field by field. Object-representation
// comparison is forbidden because the fixed structs contain ABI padding whose
// bytes are not canonical state.
[[nodiscard]] bool is_default_population_admission(
    const actors::population::D4PopulationAdmissionResultV1 &admission) noexcept;

// The population producer is deliberately not linked into latticewake_sim:
// its static target already consumes the simulation target.  This boundary
// verifier consumes only the sealed, pointer-free V1 value and independently
// rechecks its canonical form before the simulation copies it.
[[nodiscard]] D4PopulationAdmissionImportStatus
admit_population_admission(
    const actors::population::D4PopulationAdmissionResultV1 &admission,
                           bool cancellation_requested,
                           const std::array<std::uint64_t, 4> &issuer_sequences,
                           D4State &state) noexcept;

// Commands use compact issuer/actor lanes rather than exposing ActorId over a
// public boundary.  This resolver is the sole bridge from those lanes to a
// resident's immutable roster identity.  It is deliberately fixed-capacity:
// D4 has exactly one player issuer (0) and one hostile issuer (1).
enum class D4ResidentCommandAdmission : std::uint8_t {
  Ready = 0,
  UnauthorizedIssuer,
  UnknownOrInactiveActor,
  IllegalAction,
};

[[nodiscard]] D4ResidentCommandAdmission admit_resident_command(
    const D4State &state, std::uint32_t issuer_id, std::uint32_t actor_id,
    ActionKind kind) noexcept;

// This validates the complete four-lane checkpoint/hash head. Only the two
// declared resident issuers may carry heads; the actor-to-issuer association
// is re-derived from the immutable roster rather than caller-controlled data.
[[nodiscard]] bool valid_resident_issuer_heads(
    const D4State &state,
    const std::array<std::uint64_t, 4> &issuer_sequences) noexcept;

[[nodiscard]] bool valid_command_payload(const Command &command) noexcept;
[[nodiscard]] bool write_transition_payload(const D4TransitionPreview &preview,
                                            Command &command) noexcept;
[[nodiscard]] bool
read_transition_payload(const Command &command, std::uint64_t &seam_id,
                        std::uint64_t &actor_state_head) noexcept;

[[nodiscard]] D4TransitionPreview
preview_transition(const D4Environment &environment, const D4State &state,
                   std::uint64_t observation_tick) noexcept;
[[nodiscard]] bool
cancel_transition(const D4Environment &environment, const D4State &state,
                  const D4TransitionPreview &preview) noexcept;

[[nodiscard]] D4Rejection apply_ordinary_move(const D4Environment &environment,
                                              D4State &state,
                                              std::int8_t sign) noexcept;
// v2 traversal resolves the supplied immutable edge identity and topology
// head at execution.  It never derives an edge from a coordinate delta.
[[nodiscard]] D4Rejection
apply_observed_edge_move(const D4Environment &environment, D4State &state,
                         std::uint64_t edge_id,
                         std::uint64_t topology_head) noexcept;
[[nodiscard]] D4Rejection commit_transition(const D4Environment &environment,
                                            D4State &state,
                                            const D4TransitionPreview &preview,
                                            std::uint64_t commit_tick) noexcept;
[[nodiscard]] D4Rejection settle_transitions(const D4Environment &environment,
                                             D4State &state,
                                             std::uint64_t tick) noexcept;
[[nodiscard]] bool has_completed_return_vow(
    const D4Environment &environment, const D4State &state) noexcept;
[[nodiscard]] D4Rejection apply_q(const D4Environment &environment,
                                  D4State &state, std::uint64_t tick,
                                  std::uint64_t combat_entropy) noexcept;
[[nodiscard]] D4Rejection
apply_targeted_q(const D4Environment &environment, D4State &state,
                 std::uint64_t tick, std::uint64_t combat_entropy,
                 actors::StableActorIdentity target) noexcept;
// A Route Pulse uses the resident causal graph to publish the one configured
// outgoing route from the D4 player node.  The causal ledger is canonical and
// therefore survives hash/base-state export without a presentation sidecar.
[[nodiscard]] D4Rejection apply_route_pulse(const D4Environment &environment,
                                            D4State &state,
                                            std::uint64_t tick) noexcept;
// The current slice's only consumable-compatible contract is combat healing.
// It records an explicit predecessor in the canonical combat trail.
[[nodiscard]] D4Rejection
apply_causal_bandage(D4State &state,
                     actors::StableActorIdentity target) noexcept;
[[nodiscard]] D4Rejection
apply_telegraph_boss_strike(D4State &state, std::uint64_t tick,
                            ObjectivePayload target) noexcept;
[[nodiscard]] D4Rejection
apply_guard_objective(D4State &state, std::uint64_t tick,
                      ObjectivePayload target) noexcept;
[[nodiscard]] D4Rejection
apply_commit_boss_strike(D4State &state, std::uint64_t tick,
                         ObjectivePayload target) noexcept;
[[nodiscard]] D4Rejection
advance_time_and_status(const D4Environment &environment,
                        D4State &state) noexcept;
[[nodiscard]] D4Rejection
advance_climate(const D4Environment &environment, D4State &state,
                std::uint64_t universe_tick) noexcept;

struct D4CanonicalHash {
  bool encoded = false;
  std::uint64_t value = 0;
};

[[nodiscard]] D4CanonicalHash
environment_digest(const D4Environment &environment) noexcept;
[[nodiscard]] D4CanonicalHash
climate_runtime_digest(const D4ClimateRuntime &runtime) noexcept;

[[nodiscard]] D4CanonicalHash
canonical_hash(std::uint64_t base_hash, const D4Environment &environment,
               const D4State &state,
               const std::array<std::uint64_t, 4> &issuer_sequences) noexcept;

[[nodiscard]] D4CanonicalHash canonical_hash_mixed_v10(
    std::uint64_t base_hash, const D4Environment &environment,
    const D4State &state,
    const std::array<std::uint64_t, 8> &issuer_sequences,
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const state::mixed_resident::D4ResidentBindingReceiptV2 &receipt) noexcept;

} // namespace latticewake::sim::integration
