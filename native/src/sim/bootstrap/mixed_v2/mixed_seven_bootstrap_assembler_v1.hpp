#pragma once

#include "actors/generation/embodiment/embodiment_generator_v2.hpp"
#include "content/mixed_v2/binding/mixed_seven_binding_v1.hpp"
#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::bootstrap::mixed_v2 {

// Proposal-only bridge. The production factory independently consumes this
// sealed image through Simulation's startup admission seam; this code itself
// never mutates Simulation.
// The v1 mixed encounter generation/admission/scheduler contracts are
// intentionally bypassed: each accepts one D4MixedEncounterHeadsV1 faction
// head and would collapse this profile's distinct lane bindings. The explicit
// v2 roster below is their fail-closed replacement until v9 has a per-entry
// faction-aware canonical admission transaction.
constexpr std::uint32_t kMixedSevenBootstrapContractVersionV1 = 1U;
constexpr std::size_t kMixedSevenBootstrapActorCountV1 = 5U;
constexpr std::size_t kMixedSevenBootstrapLaneCountV1 = 7U;
constexpr std::uint32_t kMixedSevenBootstrapMaximumWorkUnitsV1 = 1024U;

enum class MixedSevenBootstrapStatusV1 : std::uint8_t {
  Ready = 0U,
  Cancelled,
  InvalidCancellation,
  InvalidArgument,
  StaleOrForgedBinding,
  CatalogConfigurationMismatch,
  PerEntryFactionLoss,
  InvalidInitialState,
  InvalidEmbodiment,
  InvalidBossStructure,
  WorkBudgetExceeded,
  ResidentImportRejected,
  NonCanonicalResult,
};

struct MixedSevenBootstrapHeadsV1 final {
  state::mixed_resident::MixedResidentCatalogHeadsV1 resident{};
  std::uint64_t d4_law_generation_head = 0U;
  std::uint64_t d4_habitat_head = 0U;
};

struct MixedSevenInitialLaneV1 final {
  std::uint64_t issuer_sequence = 0U;
  std::uint64_t issuer_sequence_head = 0U;
  state::mixed_resident::D4CoordinateStateV1 coordinate{};
  state::mixed_resident::HealthStatusStateV1 health_status{};
};

// The textual identities must exactly match the upstream typed binding. The
// numeric faction_binding_identity is deliberately a per-entry receipt token,
// not a reinterpretation of the faction string or a shared encounter head.
struct MixedSevenActorBootstrapInputV1 final {
  content::mixed_v2::binding::StringIdentityV1 actor_identity{};
  content::mixed_v2::binding::StringIdentityV1 faction_identity{};
  content::mixed_v2::binding::StringIdentityV1 faction_doctrine_identity{};
  ::latticewake::actors::generation::embodiment::D4GenerationRequestV2 generation{};
  std::uint64_t faction_binding_identity = 0U;
  std::uint8_t doctrine_role = 0U;
  std::uint8_t counter_class = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

struct MixedSevenBossComponentInputV1 final {
  content::mixed_v2::binding::StringIdentityV1 component_identity{};
  content::mixed_v2::binding::StringIdentityV1 faction_identity{};
  content::mixed_v2::binding::StringIdentityV1 faction_doctrine_identity{};
  std::uint64_t stable_identity = 0U;
  std::uint64_t faction_binding_identity = 0U;
  std::uint64_t parent_identity = 0U;
  std::uint64_t phase_head = 0U;
  std::uint32_t phase_generation = 0U;
  std::uint8_t active = 0U;
  std::uint8_t retired = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

struct MixedSevenBootstrapRequestV1 final {
  const content::mixed_v2::binding::MixedSevenBindingProposalV1* binding = nullptr;
  const content::mixed_v2::binding::MixedSevenBindingReceiptV1* binding_receipt = nullptr;
  MixedSevenBootstrapHeadsV1 heads{};
  content::mixed_v2::DigestV1 expected_source_transport_sha256{};
  state::mixed_resident::MixedResidentImportContextV1 resident_context{};
  std::uint64_t deterministic_generation_seed = 0U;
  std::uint64_t boss_parent_identity = 0U;
  std::array<MixedSevenActorBootstrapInputV1, kMixedSevenBootstrapActorCountV1> actors{};
  std::array<MixedSevenBossComponentInputV1, 2U> boss_components{};
  std::array<MixedSevenInitialLaneV1, kMixedSevenBootstrapLaneCountV1> initial_lanes{};
  std::uint16_t work_ceiling = 0U;
  std::uint8_t cancellation_requested = 0U;
  std::array<std::uint8_t, 5U> reserved{};
};

struct MixedSevenBootstrapRosterBindingV1 final {
  content::mixed_v2::binding::MixedSevenLaneBindingV1 content{};
  std::uint64_t stable_identity = 0U;
  std::uint64_t faction_binding_identity = 0U;
  std::uint8_t issuer_lane = 0U;
  std::array<std::uint8_t, 7U> reserved{};
};

struct MixedSevenBootstrapReceiptV1 final {
  bool runtime_authority = false;
  std::uint8_t active_roster_count = 0U;
  std::uint16_t work_units = 0U;
  std::uint32_t contract_version = kMixedSevenBootstrapContractVersionV1;
  content::mixed_v2::DigestV1 source_transport_sha256{};
  std::uint64_t resident_state_digest = 0U;
  std::uint64_t proposal_digest = 0U;
  std::uint64_t receipt_digest = 0U;
};

// Immutable-after-success assembly. The resident import is a canonical v1
// receipt image, while actor generation results remain proposal evidence.
struct MixedSevenBootstrapProposalV1 final {
  std::uint32_t contract_version = kMixedSevenBootstrapContractVersionV1;
  MixedSevenBootstrapHeadsV1 heads{};
  std::uint64_t deterministic_generation_seed = 0U;
  std::array<MixedSevenBootstrapRosterBindingV1, kMixedSevenBootstrapLaneCountV1> roster{};
  std::array<::latticewake::actors::generation::embodiment::D4GenerationResultV2,
             kMixedSevenBootstrapActorCountV1> actor_embodiments{};
  state::mixed_resident::MixedResidentImportResultV1 residents{};
  std::array<std::uint8_t, 4U> reserved{};
};

struct MixedSevenBootstrapResultV1 final {
  MixedSevenBootstrapStatusV1 status = MixedSevenBootstrapStatusV1::InvalidArgument;
  std::uint16_t work_units = 0U;
};

[[nodiscard]] MixedSevenBootstrapResultV1 assemble_mixed_seven_bootstrap_v1(
    const MixedSevenBootstrapRequestV1& request, MixedSevenBootstrapProposalV1& output,
    MixedSevenBootstrapReceiptV1& receipt) noexcept;
[[nodiscard]] MixedSevenBootstrapStatusV1 validate_mixed_seven_bootstrap_v1(
    const MixedSevenBootstrapProposalV1& proposal,
    const MixedSevenBootstrapReceiptV1& receipt) noexcept;

static_assert(std::is_trivially_copyable_v<MixedSevenBootstrapRequestV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenBootstrapProposalV1>);
static_assert(std::is_trivially_copyable_v<MixedSevenBootstrapReceiptV1>);
static_assert(sizeof(MixedSevenBootstrapProposalV1) <= 16U * 1024U);

}  // namespace latticewake::sim::bootstrap::mixed_v2
