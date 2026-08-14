#pragma once

#include <array>
#include <cstdint>

#include "universe/progression/mandatory_axis_policy.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace latticewake::universe::progression {

// Stable identities for the first D5 mandatory-axis proof fixture. They are
// fixture-local content identities, not a claim that a campaign catalog or
// live D5 simulation already exists.
struct D5FixtureIdentity final {
  static constexpr std::uint64_t kStartNode = 1U;
  static constexpr std::uint64_t kFastRouteSourceNode = 2U;
  static constexpr std::uint64_t kSafeRouteSourceNode = 3U;
  static constexpr std::uint64_t kObjectiveNode = 4U;
  static constexpr std::uint64_t kFastOrdinaryEdge = 10U;
  static constexpr std::uint64_t kSafeOrdinaryEdge = 11U;
  static constexpr std::uint64_t kFastSeam = 100U;
  static constexpr std::uint64_t kFastInverseSeam = 101U;
  static constexpr std::uint64_t kSafeSeam = 200U;
  static constexpr std::uint64_t kSafeInverseSeam = 201U;
  static constexpr std::uint64_t kFastRoute = 1000U;
  static constexpr std::uint64_t kSafeRoute = 2000U;
};

// Product contract for campaign card 2.  x5 is the Counterfold pursuit-phase
// coordinate: one integral step selects an adjacent causally distinct patrol
// phase while preserving x1-x4.  It is canonical gameplay state (not a render
// layer); the ingress slice is x5=0 and the first objective is x5=1.  A legal
// ordinary edge or seam may change it by one unit, so removing x5 must sever
// every admitted route to the objective.
enum class D5AxisGameplayMeaning : std::uint8_t {
  CounterfoldPursuitPhase = 1,
};

enum class D5RouteTactic : std::uint8_t {
  DeadlineBreach = 1,
  GuardedApproach,
};

// There is exactly one topology authority during D4 -> D5 cutover.  The
// mandatory-axis policy below owns the four resident nodes, two ordinary
// edges, and four reciprocal seams.  WORLDGEN-001 remains a deterministic
// streamed-world proposal and is linked by receipt only; its generated
// nodes/edges never replace or augment the cutover topology.
enum class D5CutoverTopologyAuthority : std::uint8_t {
  MandatoryAxisPolicy = 1,
};

struct D5RouteTradeoff final {
  std::uint64_t route_id = 0;
  D5RouteTactic tactic = D5RouteTactic::DeadlineBreach;
  RouteMetrics metrics{};

  friend constexpr bool operator==(const D5RouteTradeoff &,
                                   const D5RouteTradeoff &) = default;
};

struct D5ProductContract final {
  std::uint32_t version = 1U;
  D5AxisGameplayMeaning axis_meaning =
      D5AxisGameplayMeaning::CounterfoldPursuitPhase;
  D5CutoverTopologyAuthority topology_authority =
      D5CutoverTopologyAuthority::MandatoryAxisPolicy;
  std::uint8_t axis_index = 4U;
  std::uint64_t axis_id = 1005U;
  std::int64_t ingress_coordinate = 0;
  std::int64_t first_objective_coordinate = 1;
  std::int64_t maximum_legal_step = 1;
  // Exact D4 bootstrap content image: digest/generation/canonical byte count.
  // Session, seed, and climate pins remain state-specific and must cross the
  // campaign handoff through canonical D4 state rather than this static policy.
  std::uint64_t content_head = UINT64_C(7555807121937391451);
  std::uint32_t content_generation = 1U;
  std::uint32_t content_canonical_bytes = 10109U;
  std::uint64_t world_seed = UINT64_C(0x443550524f445631);
  std::uint64_t world_candidate_digest = 0;
  std::uint64_t world_admission_evidence_head = 0;
  std::array<D5RouteTradeoff, kMandatoryRouteCount> routes{};
};

// Receipt-only link from the deterministic WORLDGEN-001 product seed to the
// cutover policy.  It deliberately carries no generated nodes or edges, which
// prevents the streamed proposal from becoming a second topology authority.
struct D5ProductWorldgenLink final {
  std::uint32_t version = 1U;
  D5CutoverTopologyAuthority topology_authority =
      D5CutoverTopologyAuthority::MandatoryAxisPolicy;
  std::uint64_t policy_digest = 0;
  std::uint64_t policy_topology_head = 0;
  std::uint64_t schema_digest = 0;
  std::uint64_t content_head = 0;
  std::uint64_t world_seed = 0;
  std::uint64_t world_candidate_digest = 0;
  std::uint64_t world_admission_evidence_head = 0;
  std::uint16_t mandatory_axis_mask = 0;

  friend constexpr bool operator==(const D5ProductWorldgenLink &,
                                   const D5ProductWorldgenLink &) = default;
};

enum class D5ProductWorldgenLinkStatus : std::uint8_t {
  Bound = 0,
  InvalidProductPolicy,
  InvalidPolicyAdmission,
  ForeignWorldCandidate,
  ForeignWorldAdmission,
};

// Returns a zero/invalid policy only if an underlying coordinate, plane, or
// inverse-transform contract unexpectedly rejects the fixed fixture.
[[nodiscard]] MandatoryAxisPolicy make_d5_mandatory_axis_fixture() noexcept;

// Live product policy.  Its predecessor is the exact schema constructed by
// integration::D4Environment today: universe 101, world 202, topology epoch 3,
// spatial unit/reference frame 1/1, axes 1001..1004, bounds [-8,8].
[[nodiscard]] MandatoryAxisPolicy make_d5_live_product_fixture() noexcept;

[[nodiscard]] D5ProductContract d5_live_product_contract() noexcept;

// Validates the frozen product seed/receipt pins and emits a compact link.
// Failure is atomic.  The caller must still retain the full immutable
// WorldCandidate and WorldAdmission for WORLDGEN-001 revalidation; this link
// is campaign compatibility evidence, never a substitute admission.
[[nodiscard]] D5ProductWorldgenLinkStatus bind_d5_product_worldgen_receipt(
    const MandatoryAxisPolicy &policy,
    const MandatoryAxisAdmission &policy_admission,
    const worldgen::WorldCandidate &candidate,
    const worldgen::WorldAdmission &world_admission,
    D5ProductWorldgenLink &output) noexcept;

// Full composition-layer gate.  It invokes WORLDGEN-001's own canonical
// admission verifier before producing the receipt-only progression link.  The
// template keeps content/worldgen linkage out of binaries that use only the
// historical or product mandatory-axis policy.
template <typename Catalog>
[[nodiscard]] D5ProductWorldgenLinkStatus bind_verified_d5_product_worldgen(
    const MandatoryAxisPolicy &policy,
    const MandatoryAxisAdmission &policy_admission,
    const worldgen::WorldCandidate &candidate,
    const worldgen::WorldAdmission &world_admission, const Catalog &catalog,
    D5ProductWorldgenLink &output) noexcept {
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  if (!worldgen::world_admission_matches(world_admission, candidate, catalog,
                                         proof)) {
    return D5ProductWorldgenLinkStatus::ForeignWorldAdmission;
  }
  return bind_d5_product_worldgen_receipt(policy, policy_admission, candidate,
                                          world_admission, output);
}

} // namespace latticewake::universe::progression
