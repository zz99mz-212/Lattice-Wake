#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "sim/commands/command.hpp"
#include "sim/bootstrap/d4_content_setup.hpp"
#include "sim/checkpoint/canonical_state.hpp"
#include "sim/hash/canonical_hash.hpp"
#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "sim/progression/d4_to_d5_cutover.hpp"
#include "sim/progression/d6/v1/d6_campaign_state_v1.hpp"
#include "sim/random/prng.hpp"
#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"
#include "sim/tick/mixed_resident/mixed_resident_tick_v1.hpp"
#include "sim/tick/mixed_resident/mixed_resident_semantic_v1.hpp"
#include "sim/bootstrap/mixed_v2/mixed_seven_bootstrap_assembler_v1.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define LATTICEWAKE_SIM_INTERNAL_VISIBILITY __attribute__((visibility("hidden")))
#else
#define LATTICEWAKE_SIM_INTERNAL_VISIBILITY
#endif

namespace latticewake::sim {
class Simulation;
}
namespace latticewake::persistence::d6::v1 {
struct D6PersistencePackageV1;
}
namespace latticewake::sim::progression::d6::v1::product_trust {
struct D6ProductTrustCutoverRequestV1;
struct D6ProductTrustCutoverReceiptV1;
struct D6ProductTrustColdImportRequestV1;
enum class D6ProductTrustCutoverStatusV1 : std::uint8_t;
[[nodiscard]] D6ProductTrustCutoverStatusV1
cut_over_to_d6_product_trust_v1(
    ::latticewake::sim::Simulation& simulation,
    const D6ProductTrustCutoverRequestV1& request,
    D6ProductTrustCutoverReceiptV1& output) noexcept;
[[nodiscard]] D6ProductTrustCutoverStatusV1 import_d6_product_trust_v1(
    ::latticewake::sim::Simulation& simulation,
    const ::latticewake::persistence::d6::v1::D6PersistencePackageV1& package,
    const D6ProductTrustColdImportRequestV1& request,
    D6ProductTrustCutoverReceiptV1& output) noexcept;
}  // namespace latticewake::sim::progression::d6::v1::product_trust

namespace latticewake::sim {

constexpr std::uint32_t kTickRateHz = 60;
constexpr std::uint32_t kTickPipelineVersion = kInitialTickPipelineVersion;
// A resumable checkpoint is bounded independently of the live simulation.  It
// records the admitted authority transcript needed to reconstruct the current
// D4 state; simulation replays that transcript into a private candidate and
// compares every pinned canonical head before publishing it.
constexpr std::size_t kMaximumCheckpointTicks = 4096;
constexpr std::uint32_t kSimulationCheckpointVersion = 3;
// Public C++ projection contract.  This is deliberately separate from both
// canonical save state and the C ABI: it is a copied, bounded consumer image
// with no ownership transfer, pointers, or mutable simulation references.
constexpr std::uint32_t kD4ProjectionSnapshotVersionV1 = 1;
constexpr std::size_t kMaximumD4ProjectionTopologyEdgesV1 = 2;
constexpr std::size_t kMaximumD4ProjectionActorsV1 =
    integration::kD4ResidentActorCount;
constexpr std::size_t kMaximumD4ProjectionClimateEventsV1 =
    integration::kD4ClimatePersistenceEventCapacity;
constexpr std::size_t kMaximumD4ProjectionClimateEffectsPerEventV1 =
    universe::climate::kMaximumEffectsPerEvent;
constexpr std::size_t kMaximumD4ProjectionClimateCuesPerEventV1 =
    universe::climate::kMaximumCuesPerEvent;

enum class TickPhase : std::uint8_t {
  CommandAdmission = 1,
  DimensionalTransitionEligibility,
  IntentValidation,
  MovementIntegration,
  CollisionAndContact,
  CombatAndStatus,
  AbilitiesAndConsumables,
  PickupsEconomyAndFountains,
  ObjectivesAndProgression,
  SpawnAndDespawn,
  ProperTimeAndDelayedEvents,
  CanonicalHashAndCheckpoint,
  ImmutableSnapshotPublication,
};

constexpr std::array<TickPhase, 13> kCanonicalPhaseOrder = {
    TickPhase::CommandAdmission,
    TickPhase::DimensionalTransitionEligibility,
    TickPhase::IntentValidation,
    TickPhase::MovementIntegration,
    TickPhase::CollisionAndContact,
    TickPhase::CombatAndStatus,
    TickPhase::AbilitiesAndConsumables,
    TickPhase::PickupsEconomyAndFountains,
    TickPhase::ObjectivesAndProgression,
    TickPhase::SpawnAndDespawn,
    TickPhase::ProperTimeAndDelayedEvents,
    TickPhase::CanonicalHashAndCheckpoint,
    TickPhase::ImmutableSnapshotPublication,
};

namespace detail {

// Narrow arithmetic primitives are exposed only to permit focused boundary
// tests; production callers advance state solely through Simulation.
[[nodiscard]] bool try_next_tick(std::uint64_t current,
                                 std::uint64_t &next) noexcept;
[[nodiscard]] bool try_add_axis0(std::int64_t current, std::int64_t delta,
                                 std::int64_t &next) noexcept;

} // namespace detail

struct SimulationConfig {
  std::uint64_t session_id = 0;
  std::uint64_t master_seed = 0;
  std::uint64_t ruleset_generation = kRulesetGeneration;
  std::uint64_t content_compatibility_generation =
      kContentCompatibilityGeneration;
  std::uint32_t tick_pipeline_version = kTickPipelineVersion;
  // Schema-only selector. LegacyPair is the rollback-safe default; no
  // additional resident is created until a later population admission cut.
  D4ResidentProfile resident_profile = D4ResidentProfile::LegacyPair;
  // Empty retains the legacy source-compatible D4 setup.  A non-empty image
  // must be a fully admitted D4 catalog/control contract and becomes part of
  // canonical identity, cold-import compatibility, and replay evidence.
  D4ContentSetup content_setup{};
  // Native setup input only. Simulation copies any admitted climate contract
  // before the first tick; the caller-owned spans are never retained.
  integration::D4ClimateSetup climate_setup{};
};

struct TickReceipt {
  bool committed = false;
  CommandRejection rejection = CommandRejection::None;
  std::uint64_t committed_tick = 0;
  std::uint64_t canonical_hash = 0;
  std::array<TickPhase, kCanonicalPhaseOrder.size()> phases{};
  std::size_t phase_count = 0;
  integration::D4Rejection d4_rejection = integration::D4Rejection::None;
};

enum class MixedSevenBootstrapImportStatusV1 : std::uint8_t {
  Imported = 0U,
  Cancelled,
  InvalidProfile,
  InvalidTiming,
  InvalidSource,
  StaleAuthority,
  AlreadyImported,
};

struct ImmutableSnapshot {
  std::uint64_t tick = 0;
  // Compatibility projection retained for the existing C ABI. The D4 actor
  // transit coordinate below is authoritative.
  std::int64_t actor0_axis0 = 0;
  std::uint64_t canonical_hash = 0;
  std::uint8_t dimension = 4;
  std::array<std::int64_t, 4> player_axes{};
  std::array<std::int64_t, 4> ghost_axes{};
  universe::ActorTransitState::Phase player_phase =
      universe::ActorTransitState::Phase::AtNode;
  std::int32_t ghost_vitality_milliunits = 0;
  std::size_t ghost_status_count = 0;
  std::size_t combat_event_count = 0;
  std::uint64_t universe_ticks = 0;
  std::uint64_t proper_subticks = 0;
  std::size_t causal_event_count = 0;
  std::uint64_t last_causal_observation_tick = 0;
};

// The edge endpoints are copied rather than referring to SparseTopology, so a
// projection consumer can never observe or mutate a live topology container.
struct D4ProjectionTopologyEdgeV1 final {
  std::uint64_t edge_id = 0;
  std::uint64_t endpoint_a_node_id = 0;
  std::uint64_t endpoint_b_node_id = 0;
  universe::Coordinate endpoint_a{};
  universe::Coordinate endpoint_b{};
};

struct D4ProjectionActorV1 final {
  std::uint64_t actor_id = 0;
  std::uint64_t actor_type_id = 0;
  std::uint16_t known_axis_mask = 0;
  universe::Coordinate position{};
};

// This is the disclosed seam surface and heads needed for a presentation-only
// preview.  It intentionally does not carry a mutable transit plan.
struct D4ProjectionSeamV1 final {
  std::uint64_t seam_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t destination_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t preview_lifetime_ticks = 0;
  std::uint32_t risk_basis_points = 0;
  universe::Coordinate source{};
  universe::Coordinate destination{};
};

// Numeric values are the frozen v1 values of the climate contract enums.  A
// presentation consumer receives only disclosed mechanic targets and the
// accessibility kinds it can render; it never receives a manifest pointer.
struct D4ProjectionClimateEffectV1 final {
  std::uint8_t kind = 0;
  std::uint8_t target_scope = 0;
  std::uint64_t unit_id = 0;
  std::uint64_t target_id = 0;
  std::int64_t value = 0;
};

struct D4ProjectionClimateCueV1 final {
  std::uint8_t kind = 0;
  std::uint64_t cue_id = 0;
};

struct D4ProjectionClimateEventV1 final {
  std::uint64_t event_id = 0;
  std::uint64_t event_type_id = 0;
  std::uint64_t zone_id = 0;
  std::uint64_t start_universe_tick = 0;
  std::uint64_t end_universe_tick = 0;
  std::uint8_t phase = 0;
  std::uint8_t severity = 0;
  std::size_t mechanical_effect_count = 0;
  std::size_t accessible_cue_count = 0;
  std::array<D4ProjectionClimateEffectV1,
             kMaximumD4ProjectionClimateEffectsPerEventV1>
      mechanical_effects{};
  std::array<D4ProjectionClimateCueV1,
             kMaximumD4ProjectionClimateCuesPerEventV1>
      accessible_cues{};
};

// Caller-owned output contract.  `source_generation` is a presentation stamp
// (tick + 1), never an additional simulation clock.  A false return leaves
// the caller's output unchanged; a true return publishes this complete copied
// image in one assignment.  The Simulation owner serializes exports with
// ticks/imports, as it does all read surfaces.
struct D4ProjectionSnapshotV1 final {
  std::uint32_t version = kD4ProjectionSnapshotVersionV1;
  std::uint32_t structure_size = 0;
  std::uint64_t source_generation = 0;
  std::uint64_t tick = 0;
  std::uint64_t canonical_hash = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  universe::AxisSchema schema{};
  std::size_t topology_edge_count = 0;
  std::size_t actor_count = 0;
  std::size_t climate_event_count = 0;
  D4ProjectionSeamV1 seam{};
  integration::D4TransitionPreview transition_preview{};
  std::array<D4ProjectionTopologyEdgeV1,
             kMaximumD4ProjectionTopologyEdgesV1>
      topology_edges{};
  std::array<D4ProjectionActorV1, kMaximumD4ProjectionActorsV1> actors{};
  std::array<D4ProjectionClimateEventV1,
             kMaximumD4ProjectionClimateEventsV1>
      climate_events{};
};

struct CheckpointTick {
  std::uint64_t tick = 0;
  std::array<Command, kMaximumCommandsPerTick> commands{};
  std::size_t command_count = 0;
};

// Pointer-free climate bootstrap material copied from the authoritative D4
// environment.  Persistence consumers may serialize this image to recreate a
// climate-enabled D4 anchor; neither the manifest nor the proposal storage is
// exposed by address or retained by the caller.
struct D4ResumableClimateSetupImage final {
  universe::climate::ClimateManifestSpec manifest{};
  std::uint32_t evolution_contract_version =
      gameplay::climate::evolution::kClimateEvolutionContractVersion;
  std::uint64_t manifest_digest = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_digest = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t deterministic_seed = 0;
  bool scalar_cpu_fallback_complete = false;
  std::size_t emitted_event_count = 0;
  std::array<universe::climate::WeatherEvent,
             integration::kD4ClimatePersistenceEventCapacity>
      emitted_events{};
};

// D5 intents have their own admission order and campaign head. This copied
// transcript remains bounded by the same 4096-entry persistence budget as the
// D4 fixed-tick witness; its resident backing is fixed before D5 becomes
// visible, so an admitted campaign can never lose its replay witness to a
// later allocation failure.
struct D5ReplayTranscriptEntry final {
  progression::D5Intent intent{};
  std::uint64_t canonical_hash = 0;
};

struct D5ReplayTranscript final {
  // Exactly one root is present. A local cutover roots in replayed D4 ticks;
  // a continuation segment roots in a fully verified imported D5 campaign
  // image and records only successor intents from that immutable campaign
  // head onward.
  progression::D5ReplayCutoverImage cutover{};
  std::optional<progression::CampaignStateImage> segment_anchor{};
  // Present exactly when the imported anchor's D4 climate state is enabled.
  // It is copied, pointer-free startup material for cold segment replay.
  std::optional<D4ResumableClimateSetupImage> segment_climate_setup{};
  std::vector<D5ReplayTranscriptEntry> intents{};
  std::uint64_t final_canonical_hash = 0;
};

struct SimulationCheckpoint {
  std::uint32_t version = kSimulationCheckpointVersion;
  SimulationConfig configuration{};
  CanonicalStateForHash canonical{};
  std::array<std::uint64_t, kRandomDomainCount> random_domain_states{};
  std::array<std::uint64_t, kMaximumIssuers> issuer_sequences{};
  checkpoint::D4CompletionImage d4_completion{};
  std::uint64_t canonical_hash = 0;
  // The transcript is canonical state: the present D4 roster, lifecycle,
  // resources, status, inventory, transit, combat trail, time and causal
  // ledger are all reconstructed only by normal fixed-tick admission.  No
  // persistence caller receives mutable access to those internals.
  std::vector<CheckpointTick> admitted_ticks{};
};

enum class CheckpointImportStatus : std::uint8_t {
  Imported = 0,
  UnsupportedVersion,
  IncompatibleConfiguration,
  LimitExceeded,
  InvalidTranscript,
  StateMismatch,
  AllocationFailure,
};

class Simulation final {
public:
  explicit Simulation(SimulationConfig config) noexcept;

  // Exactly one tick is attempted.  Any rejected batch leaves every canonical
  // byte and the last hash unchanged.  The caller may render a returned
  // immutable snapshot, but no presentation input is accepted by this API.
  [[nodiscard]] TickReceipt advance_one_tick(std::span<const Command> commands);

  // One phase owns time at a time.  D4's fixed-step clock is immutable after
  // cutover; D5/D6 expose their live successor clock rather than a stale D4
  // tick to any trust, replay, or presentation consumer.
  [[nodiscard]] std::uint64_t tick() const noexcept {
    if (d6_campaign_.active()) return d6_campaign_.snapshot().topology.tick;
    return campaign_.phase() == progression::CampaignPhase::D5
               ? campaign_.d5_session().snapshot().tick
               : canonical_.tick;
  }
  // Immutable protocol identity needed by the sole opaque-handle registry.
  // This accessor exposes no mutable configuration or bootstrap ownership.
  [[nodiscard]] std::uint64_t session_id() const noexcept {
    return config_.session_id;
  }
  [[nodiscard]] std::uint64_t canonical_hash() const noexcept {
    if (d6_campaign_.active()) return d6_campaign_.canonical_hash();
    return campaign_.phase() == progression::CampaignPhase::D5
               ? campaign_.campaign_hash()
               : canonical_hash_;
  }
  [[nodiscard]] ImmutableSnapshot snapshot() const noexcept;
  // Copies the public D4 projection contract without allocating or retaining
  // caller memory.  This is the sole native render-adapter source; it is not
  // a persistence format and cannot be imported into canonical state.
  [[nodiscard]] bool export_d4_projection_snapshot_v1(
      D4ProjectionSnapshotV1 &snapshot) const noexcept;
  // Preview and cancellation are pure consumer operations. They cannot
  // reserve a seam or mutate the canonical tick state.
  [[nodiscard]] integration::D4TransitionPreview
  preview_d4_transition() const noexcept;
  [[nodiscard]] bool cancel_d4_transition(
      const integration::D4TransitionPreview &preview) const noexcept;

  // Export makes a plain-data, versioned checkpoint.  Import constructs and
  // validates a complete private candidate before replacing this simulation;
  // rejected data leaves this instance byte-for-byte authoritative.
  [[nodiscard]] bool export_checkpoint(SimulationCheckpoint &checkpoint) const;
  [[nodiscard]] CheckpointImportStatus
  import_checkpoint(const SimulationCheckpoint &checkpoint);

  // Age-independent canonical base state. Unlike SimulationCheckpoint v1,
  // this surface never stores or replays the command history. Import validates
  // a complete private candidate and publishes it atomically.
  [[nodiscard]] bool export_base_state(
      checkpoint::CanonicalBaseState &state) const noexcept;
  // Available only when D4 climate was admitted with a complete immutable
  // setup. A false return leaves `setup` untouched.
  [[nodiscard]] bool export_d4_resumable_climate_setup(
      D4ResumableClimateSetupImage &setup) const noexcept;
  [[nodiscard]] checkpoint::BaseStateImportStatus import_base_state(
      const checkpoint::CanonicalBaseState &state) noexcept;
  // Startup-only consumption of a compact producer receipt. `true` cancels
  // before validation and leaves the complete simulation/hash unchanged.
  [[nodiscard]] integration::D4PopulationAdmissionImportStatus
  import_d4_population_admission(
      const actors::population::D4PopulationAdmissionResultV1 &admission,
      bool cancellation_requested = false) noexcept;
  [[nodiscard]] MixedSevenBootstrapImportStatusV1 import_mixed_seven_bootstrap(
      const bootstrap::mixed_v2::MixedSevenBootstrapProposalV1& proposal,
      const bootstrap::mixed_v2::MixedSevenBootstrapReceiptV1& receipt,
      bool cancellation_requested = false) noexcept;
  // Copies the complete bounded MixedSeven roster from canonical D4 state.
  // False means this Simulation is not an admitted MixedSeven D4 authority;
  // the caller-owned output remains unchanged.
  [[nodiscard]] LATTICEWAKE_SIM_INTERNAL_VISIBILITY bool export_mixed_resident_semantic_v1(
      tick::mixed_resident::MixedResidentSemanticSourceV1& output) const noexcept;

  // Trusted campaign-card issuer. The request can only cancel or pin the
  // expected canonical head; objective facts come exclusively from the
  // canonical one-shot completion event emitted by advance_one_tick.
  [[nodiscard]] progression::TrustedD4CompletionIssueStatus
  issue_d4_completion_attestation(
      const progression::D4CompletionIssueRequest &request,
      progression::D4CompletionAttestation &output) const noexcept;

  // Single-handle campaign cutover.  D4 material is exported privately,
  // attested by this Simulation, then atomically adopted as D5's immutable
  // anchor.  D5 intents remain inside this same Simulation instance.
  [[nodiscard]] progression::D4ToD5CutoverStatus
  cut_over_to_d5(const progression::D5CutoverRequest &request) noexcept;
  // Replay-only campaign seam. Export succeeds only for the just-admitted D5
  // bootstrap state; D5 movement remains a sequence of ordinary intents.
  // Application reconstructs the D4 anchor privately from prior commands and
  // never accepts a caller-provided D4 state or cutover request.
  [[nodiscard]] bool export_d5_replay_cutover(
      progression::D5ReplayCutoverImage &state) const noexcept;
  // A local cutover exports its D4-rooted witness. An imported campaign
  // exports a distinct, versioned segment rooted at its verified immutable
  // campaign image and records only subsequently committed D5 intents.
  [[nodiscard]] bool export_d5_replay_transcript(
      D5ReplayTranscript &transcript) const;
  [[nodiscard]] progression::D5ReplayCutoverStatus apply_d5_replay_cutover(
      const progression::D5ReplayCutoverImage &state) noexcept;
  // Campaign-state persistence is separate from D4 base-state persistence:
  // once D5 is active, the immutable D4 anchor and successor delta must be
  // restored together through the campaign authority.
  [[nodiscard]] bool export_campaign_state(
      progression::CampaignStateImage &state) const noexcept;
  [[nodiscard]] progression::CampaignStateImportStatus import_campaign_state(
      const progression::CampaignStateImage &state) noexcept;
  [[nodiscard]] progression::CampaignPhase campaign_phase() const noexcept {
    return d6_campaign_.active() ? progression::CampaignPhase::D6
                                 : campaign_.phase();
  }
  [[nodiscard]] std::uint64_t campaign_hash() const noexcept {
    return canonical_hash();
  }
  [[nodiscard]] progression::D5CampaignSnapshot campaign_snapshot() const noexcept {
    if (!d6_campaign_.active()) return campaign_.snapshot();
    return {.phase = progression::CampaignPhase::D6,
            .campaign_hash = d6_campaign_.canonical_hash()};
  }
  [[nodiscard]] const progression::D5ConsequenceState *
  d5_consequence_state() const noexcept {
    return d6_campaign_.active() ? nullptr : campaign_.consequence_state();
  }
  [[nodiscard]] LATTICEWAKE_SIM_INTERNAL_VISIBILITY const progression::D5DeceptionState *
  d5_deception_state() const noexcept {
    return d6_campaign_.active() ? nullptr : campaign_.deception_state();
  }
  [[nodiscard]] std::array<progression::D5RoutePreview,
                           progression::kD5RoutePreviewCount>
  d5_route_previews() const noexcept {
    return d6_campaign_.active()
               ? std::array<progression::D5RoutePreview,
                            progression::kD5RoutePreviewCount>{}
               : campaign_.route_previews();
  }
  [[nodiscard]] progression::D5SeamPreview
  preview_d5_seam(std::uint64_t route_id) const noexcept {
    return d6_campaign_.active() ? progression::D5SeamPreview{}
                                 : campaign_.preview_seam(route_id);
  }
  [[nodiscard]] progression::D5ConsequenceStatus choose_d5_aftermath(
      progression::D5AftermathChoice choice,
      std::uint64_t expected_campaign_hash,
      std::uint64_t expected_consequence_head) noexcept;
  [[nodiscard]] LATTICEWAKE_SIM_INTERNAL_VISIBILITY progression::D5DeceptionStatus confront_d5_deception(
      std::uint64_t expected_campaign_hash,
      std::uint64_t expected_evidence_chain_head) noexcept;
  [[nodiscard]] progression::D5IntentReceipt
  submit_d5_intent(const progression::D5Intent &intent) noexcept;

  [[nodiscard]] progression::d6::v1::D6CampaignSnapshot
  d6_campaign_snapshot() const noexcept { return d6_campaign_.snapshot(); }
  [[nodiscard]] std::array<progression::high_dimensions::HighDimensionRoutePreview,
                           progression::high_dimensions::kHighDimensionSessionRoutePreviewCount>
  d6_route_previews() const noexcept { return d6_campaign_.route_previews(); }
  [[nodiscard]] progression::high_dimensions::HighDimensionTransitionPreview
  d6_transition_preview() const noexcept {
    return d6_campaign_.transition_preview();
  }
  [[nodiscard]] universe::progression::high_dimensions::HighDimensionProjectionContract
  d6_projection_contract() const noexcept {
    return d6_campaign_.projection_contract();
  }
  [[nodiscard]] bool export_d6_transcript(
      progression::d6::v1::D6Transcript &transcript) const noexcept {
    return d6_campaign_.export_transcript(transcript);
  }
  // D6-COLD-001 images remain native C++ persistence data only. Production
  // cold admission is owned by product_trust, which reconstructs the full D5
  // predecessor and independently derives SAV-004 plus its one-shot verifier
  // token before invoking this private raw seam. No image self-admits.
  [[nodiscard]] bool export_d6_campaign_state(
      progression::d6::v1::D6CampaignPersistenceImage& image) const noexcept {
    return d6_campaign_.export_persistence_image(image);
  }
  // Downstream persistence may borrow this immutable owner to encode the
  // exact D5 root and SAV-004 documents retained at the live cutover.  It is
  // not a route back into D5 mutation and never changes Simulation state.
  [[nodiscard]] bool export_d6_persistence_material(
      std::shared_ptr<const progression::d6::v1::D6CampaignPersistenceMaterialV1>&
          material) const noexcept {
    return d6_campaign_.export_persistence_material(material);
  }
  [[nodiscard]] LATTICEWAKE_SIM_INTERNAL_VISIBILITY
  progression::high_dimensions::HighDimensionIntentReceipt
  submit_d6_intent(const progression::high_dimensions::HighDimensionIntent &intent) noexcept;

private:
  enum class MixedResidentAuthority : std::uint8_t {
    None = 0U,
    ImportedV9,
    SingleAuthorityV10,
  };
  // D6 raw activation/import accepts a caller-owned migration and verifier.
  // Keeping these private prevents ordinary engine, persistence, ABI, and UI
  // callers from treating an arbitrary callback as a production authority.
  // Product trust is the sole production composition; the test adapter is
  // restricted to focused hostile/rollback controls.
  friend struct progression::d6::v1::test_access::SimulationD6RawAccessV1;
  friend progression::d6::v1::product_trust::D6ProductTrustCutoverStatusV1
  progression::d6::v1::product_trust::cut_over_to_d6_product_trust_v1(
      Simulation&, const progression::d6::v1::product_trust::D6ProductTrustCutoverRequestV1&,
      progression::d6::v1::product_trust::D6ProductTrustCutoverReceiptV1&) noexcept;
  friend progression::d6::v1::product_trust::D6ProductTrustCutoverStatusV1
  progression::d6::v1::product_trust::import_d6_product_trust_v1(
      Simulation&,
      const ::latticewake::persistence::d6::v1::D6PersistencePackageV1&,
      const progression::d6::v1::product_trust::D6ProductTrustColdImportRequestV1&,
      progression::d6::v1::product_trust::D6ProductTrustCutoverReceiptV1&) noexcept;
  [[nodiscard]] LATTICEWAKE_SIM_INTERNAL_VISIBILITY
  progression::d6::v1::D5ToD6CutoverStatus
  cut_over_to_d6(const progression::d6::v1::D5ToD6CutoverRequest &request) noexcept;
  [[nodiscard]] LATTICEWAKE_SIM_INTERNAL_VISIBILITY
  progression::d6::v1::D6CampaignImportStatus
  import_d6_campaign_state(
      const progression::CampaignStateImage& predecessor,
      const progression::d6::v1::D6CampaignPersistenceImage& image,
      const progression::d6::v1::D6CampaignColdImportRequest& request) noexcept;
  // Product-only cold import staging factory. It rebuilds a heap-owned
  // same-configuration D4 authority whose climate setup points at this
  // Simulation's owned environment rather than any caller-borrowed span.
  // The returned instance is never published; it supplies the phase-aware D5
  // tick sampled by the one-shot verifier token during cold replay.
  [[nodiscard]] LATTICEWAKE_SIM_INTERNAL_VISIBILITY std::unique_ptr<Simulation>
  make_d6_cold_staging_candidate() const noexcept;
  [[nodiscard]] CommandRejection
  validate_batch(std::span<const Command> commands) const noexcept;

  SimulationConfig config_;
  integration::D4Environment d4_environment_;
  integration::D4State d4_state_;
  CanonicalStateForHash canonical_;
  RandomStreams random_;
  std::array<std::uint64_t, kMaximumIssuers> last_issuer_sequences_{};
  checkpoint::D4CompletionImage d4_completion_{};
  bool mixed_resident_admitted_ = false;
  state::mixed_resident::MixedResidentStateV1 mixed_resident_{};
  state::mixed_resident::MixedResidentValidationReceiptV1 mixed_resident_receipt_{};
  std::uint64_t mixed_bootstrap_identity_ = 0;
  std::uint64_t mixed_bootstrap_receipt_digest_ = 0;
  std::uint64_t mixed_law_identity_ = 0;
  MixedResidentAuthority mixed_resident_authority_ =
      MixedResidentAuthority::None;
  state::mixed_resident::D4ResidentBindingSetV2 mixed_binding_{};
  state::mixed_resident::D4ResidentBindingReceiptV2 mixed_binding_receipt_{};
  progression::D4ToD5CampaignCutover campaign_{};
  progression::d6::v1::D6CampaignState d6_campaign_{};
  std::vector<CheckpointTick> admitted_ticks_{};
  progression::D5ReplayCutoverImage d5_replay_cutover_{};
  std::optional<progression::CampaignStateImage> d5_replay_segment_anchor_{};
  std::array<D5ReplayTranscriptEntry, kMaximumCheckpointTicks>
      d5_replay_intents_{};
  std::size_t d5_replay_intent_count_ = 0;
  bool d5_replay_cutover_ready_ = false;
  bool d5_replay_history_ready_ = false;
  std::uint64_t canonical_hash_ = 0;
  bool canonical_encoding_ready_ = false;
  bool checkpoint_history_ready_ = true;
};

} // namespace latticewake::sim

#undef LATTICEWAKE_SIM_INTERNAL_VISIBILITY
