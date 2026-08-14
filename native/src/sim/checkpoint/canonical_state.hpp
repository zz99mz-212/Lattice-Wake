#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "physics/time_causality.hpp"
#include "sim/actors/actor.hpp"
#include "sim/actors/population/d4_population_admission_v1.hpp"
#include "sim/combat/combat.hpp"
#include "sim/bootstrap/d4_content_setup.hpp"
#include "sim/hash/canonical_hash.hpp"
#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/random/prng.hpp"
#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

namespace latticewake::sim {

// This configuration selects the resident schema only.  It does not create
// actors or alter the live D4 encounter; that authority remains with the
// explicitly admitted runtime population contract.
enum class D4ResidentProfile : std::uint8_t {
  LegacyPair = 1,
  MixedSeven = 2,
};

[[nodiscard]] constexpr bool
valid_d4_resident_profile(D4ResidentProfile value) noexcept {
  return value == D4ResidentProfile::LegacyPair ||
         value == D4ResidentProfile::MixedSeven;
}

// Eight immutable issuer lanes are reserved in canonical state.  The current
// D4 runtime consumes only lanes 0-3; profile-gated use of the additional
// lanes is a later, separately admitted population change.
constexpr std::size_t kMaximumIssuers = 8;

namespace checkpoint {

// Source-local canonical base-state contract. It is deliberately independent
// of the durable artifact envelope: persistence may encode this value, but
// only Simulation may validate and publish it as live authority.
// Version 8 adds the resident profile and all eight reserved issuer lanes.
// Version 7's optional sealed D4 population admission witness remains a
// decode-only historical layout.  False plus its default result is the
// explicit legacy representation; no lifecycle event is inferred or executed
// during import.
constexpr std::uint32_t kCanonicalBaseStateVersion = 8;
constexpr std::uint32_t kCanonicalBaseStateDigestVersion = 8;
constexpr std::uint32_t kCanonicalBaseStateLegacyPairVersion = kCanonicalBaseStateVersion;
constexpr std::uint32_t kCanonicalBaseStateMixedSevenVersion = 9;
constexpr std::uint32_t kCanonicalBaseStateMixedSevenDigestVersion = 9;
constexpr std::uint32_t kCanonicalBaseStateSingleAuthorityVersion = 10;
constexpr std::uint32_t kCanonicalBaseStateSingleAuthorityDigestVersion = 10;
// Persistence is a consumer of this base-state contract. Keep its existing
// qualified spelling while D4 admission owns the single capacity authority.
constexpr std::size_t kD4ClimatePersistenceEventCapacity =
    integration::kD4ClimatePersistenceEventCapacity;

struct ConfigurationImage final {
  std::uint64_t session_id = 0;
  std::uint64_t master_seed = 0;
  std::uint64_t ruleset_generation = 0;
  std::uint64_t content_compatibility_generation = 0;
  std::uint32_t tick_pipeline_version = 0;
  D4ResidentProfile resident_profile = D4ResidentProfile::LegacyPair;
  D4ContentSetup content_setup{};

  friend constexpr bool operator==(const ConfigurationImage &,
                                   const ConfigurationImage &) = default;
};

// Redundant, explicit compatibility pins make rejection explainable before a
// state candidate is populated. environment_digest binds the complete derived
// D4 environment; the named heads prevent a matching aggregate digest from
// silently substituting a different declared contract.
struct EnvironmentPins final {
  std::uint8_t dimension = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t topology_epoch = 0;
  std::uint64_t schema_digest = 0;
  std::uint64_t law_generation = 0;
  std::uint64_t law_head = 0;
  std::uint64_t law_receipt_digest = 0;
  std::uint64_t seam_id = 0;
  std::uint64_t seam_topology_head = 0;
  std::uint64_t seam_destination_head = 0;
  std::uint64_t environment_digest = 0;
  std::uint32_t d4_canonical_encoding_version = 0;
  std::uint32_t actor_roster_encoding_version = 0;
  std::uint32_t combat_encoding_version = 0;
  std::uint32_t climate_gameplay_contract_version = 0;
  std::uint32_t climate_manifest_schema_version = 0;
  std::uint64_t climate_manifest_digest = 0;
  // Redundant to ConfigurationImage by design: this proves the catalog/control
  // identity was present in the canonical environment derived for the state.
  D4ContentSetup content_setup{};

  friend constexpr bool operator==(const EnvironmentPins &,
                                   const EnvironmentPins &) = default;
};

struct ActorSlotImage final {
  std::uint32_t generation = 1;
  bool occupied = false;
  actors::ActorView actor{};

  friend constexpr bool operator==(const ActorSlotImage &,
                                   const ActorSlotImage &) = default;
};

struct ActorRosterImage final {
  std::uint64_t content_generation = 0;
  std::array<ActorSlotImage, actors::kMaximumActors> slots{};
  std::array<actors::StableActorIdentity, actors::kMaximumActorIdentityHistory>
      identity_history{};
  std::size_t identity_history_count = 0;
  std::size_t active_count = 0;

  ActorRosterImage() noexcept {
    for (auto &slot : slots) {
      slot.generation = 1;
    }
  }
};

struct CombatLedgerImage final {
  std::array<combat::CombatTrailEvent, combat::kMaximumTrailEvents> events{};
  std::size_t event_count = 0;
  std::uint64_t next_event_id = 1;
};

struct D4ClimateImage final {
  bool enabled = false;
  std::uint64_t state_id = 0;
  std::uint64_t generation = 0;
  std::uint64_t output_digest = 0;
  std::uint64_t seed = 0;
  universe::climate::ClimateApplicationContext context{};
  std::size_t event_count = 0;
  std::array<universe::climate::WeatherEvent,
             integration::kD4ClimatePersistenceEventCapacity>
      events{};
};

// Compact pointer-free v10 persistence mirror. The live binding contract has
// ActorRoster capacity for validation, but only its seven active role lanes
// are durable; inactive live-capacity tails are reconstructed as exact zeros.
struct D4ResidentBindingImageV10 final {
  std::uint32_t version = state::mixed_resident::kD4ResidentBindingVersionV2;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_digest = 0U;
  state::mixed_resident::MixedResidentCatalogHeadsV1 heads{};
  std::uint64_t universe_id = 0U;
  std::uint64_t world_id = 0U;
  std::uint64_t axis_schema_digest = 0U;
  std::uint64_t actor_content_generation = 0U;
  std::uint8_t active_lane_count = 0U;
  std::array<std::uint8_t, 7U> reserved{};
  std::array<state::mixed_resident::D4ResidentBindingLaneV2,
             integration::kD4ResidentTransitCapacityV10>
      lanes{};
};

// Plain-data mirror of integration::D4EncounterState. This compact, bounded
// image is part of the authoritative base state, not a planner receipt.
struct D4EncounterImage final {
  std::uint32_t version = 0;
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
  std::uint8_t boss_phase = 0;
};

// One canonical campaign-card completion event. The simulation emits it only
// after the guarded objective and resulting boss strike have both committed.
// event_count is therefore permanently 0 or 1; no caller can supply this
// image through a gameplay command or attestation request.
struct D4CompletionImage final {
  std::uint32_t version = 1;
  std::uint8_t event_count = 0;
  std::uint64_t event_identity = 0;
  std::uint32_t event_version = 0;
  std::uint64_t committed_tick = 0;
  std::uint64_t objective_id = 0;
  std::uint64_t objective_head = 0;
  std::uint32_t objective_guard_count = 0;
  std::uint32_t boss_strike_count = 0;
  std::uint64_t facts_digest = 0;

  friend constexpr bool operator==(const D4CompletionImage &,
                                   const D4CompletionImage &) = default;
};

// Pointer-free persistence mirror of integration::D4ReturnVowEvidence.  This
// is canonical progression evidence, not a UI acknowledgement or a replay
// convenience.  The simulation validates its seam transforms and tick order
// before accepting the image as live state.
struct D4ReturnVowImage final {
  bool forward_settled = false;
  bool return_settled = false;
  std::uint64_t forward_arrival_tick = 0;
  std::uint64_t return_arrival_tick = 0;
  universe::Coordinate origin{};
  universe::Coordinate folded_destination{};

  friend constexpr bool operator==(const D4ReturnVowImage &,
                                   const D4ReturnVowImage &) = default;
};

struct D4StateImage final {
  ActorRosterImage roster{};
  actors::ActorId player{};
  actors::ActorId ghost{};
  std::array<universe::ActorTransitState,
             integration::kD4ResidentTransitCapacityV10>
      transit{};
  std::size_t active_transit_count = integration::kD4ResidentActorCount;
  CombatLedgerImage combat{};
  physics::TimeState time{};
  physics::CausalEventLedger causal{};
  std::uint64_t next_combat_causation_id = 1;
  D4EncounterImage encounter{};
  D4CompletionImage completion{};
  D4ReturnVowImage return_vow{};
  bool population_admitted = false;
  actors::population::D4PopulationAdmissionResultV1 population_admission{};
  D4ClimateImage climate{};
  // v9 only.  v8 is permanently the LegacyPair layout and must retain this
  // default image; no profile relabel can manufacture an operational lane.
  bool mixed_resident_admitted = false;
  state::mixed_resident::MixedResidentStateV1 mixed_resident{};
  state::mixed_resident::MixedResidentValidationReceiptV1 mixed_receipt{};
  std::uint64_t mixed_bootstrap_identity = 0;
  std::uint64_t mixed_bootstrap_receipt_digest = 0;
  // v10 only. The receipt is always revalidated against `roster` on import;
  // these bytes are evidence, never a self-sealing admission shortcut.
  bool mixed_single_authority_admitted = false;
  D4ResidentBindingImageV10 mixed_binding{};
  state::mixed_resident::D4ResidentBindingReceiptV2 mixed_binding_receipt{};
};

struct CanonicalBaseState final {
  std::uint32_t version = kCanonicalBaseStateVersion;
  ConfigurationImage configuration{};
  EnvironmentPins environment{};
  CanonicalStateForHash canonical{};
  std::array<std::uint64_t, kRandomDomainCount> random_domain_states{};
  std::array<std::uint64_t, kMaximumIssuers> issuer_sequences{};
  D4StateImage d4{};
  std::uint64_t canonical_hash = 0;
  // FNV-1a is a deterministic divergence witness, not authentication.
  std::uint64_t state_digest = 0;
};

enum class BaseStateImportStatus : std::uint8_t {
  Imported = 0,
  UnsupportedVersion,
  IncompatibleConfiguration,
  IncompatibleEnvironment,
  StateDigestMismatch,
  InvalidRoster,
  InvalidTransit,
  InvalidCombat,
  InvalidTimeOrCausality,
  InvalidIssuerState,
  InvalidEncounter,
  InvalidReturnVow,
  InvalidPopulationAdmission,
  CanonicalHashMismatch,
};

// Hashes every future-affecting field in O(resident slots + identity history +
// transit actors + combat events + causal events). Import separately requires
// inactive tails to be canonical zero values, preventing data smuggling
// through storage that the live simulation would otherwise ignore.
[[nodiscard]] std::uint64_t
compute_base_state_digest(const CanonicalBaseState &state) noexcept;

} // namespace checkpoint
} // namespace latticewake::sim
