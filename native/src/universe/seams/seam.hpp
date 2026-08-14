#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "universe/coordinate.hpp"
#include "universe/plane_catalog.hpp"

namespace latticewake::universe {

enum class OccupancyPolicy : std::uint8_t { Reject = 1, Queue, Displace, Collide };
enum class AiAffordance : std::uint8_t { Forbidden = 1, PreviewAndUse };
enum class ReturnPolicy : std::uint8_t { ExactInverse = 1, OneWayByLaw };

// output[destination_axis] = sign[destination_axis] *
// input[source_for_destination[destination_axis]] + translation[destination_axis]
struct SignedPermutationTransform {
  std::array<std::uint8_t, kAxisCapacity> source_for_destination{};
  std::array<std::int8_t, kAxisCapacity> sign{};
  std::array<std::int64_t, kAxisCapacity> translation{};

  friend constexpr bool operator==(const SignedPermutationTransform&,
                                   const SignedPermutationTransform&) = default;
};

struct SeamDefinition {
  std::uint64_t id = 0;
  std::uint64_t inverse_id = 0;
  std::uint64_t one_way_law_id = 0;
  Coordinate source_surface{};
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  PlaneIdentity plane{};
  SignedPermutationTransform transform{};
  std::uint64_t energy_cost = 0;
  std::uint64_t transit_ticks = 0;
  std::uint64_t cooldown_ticks = 0;
  std::uint32_t risk_basis_points = 0;
  std::uint32_t arrival_noise_milliunits = 0;
  OccupancyPolicy occupancy_policy = OccupancyPolicy::Reject;
  std::uint64_t allowed_actor_mask = 0;
  AiAffordance ai_affordance = AiAffordance::Forbidden;
  std::uint64_t preview_schema_id = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t destination_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t preview_lifetime_ticks = 0;
};

enum class SeamStatus : std::uint8_t {
  Valid = 0,
  InvalidSchema,
  MissingIdentity,
  InvalidPlane,
  InvalidSign,
  NonPermutation,
  NonPlaneMapping,
  InvalidInverseDeclaration,
  InvalidMetadata,
  InvalidSource,
  ArithmeticOverflow,
  DestinationOutOfBounds,
};

[[nodiscard]] SignedPermutationTransform identity_transform(std::uint8_t dimension) noexcept;
[[nodiscard]] SeamStatus validate_transform(const AxisSchema& schema,
                                            const PlaneIdentity& plane,
                                            const SignedPermutationTransform& transform) noexcept;
[[nodiscard]] SeamStatus apply_transform(const AxisSchema& schema,
                                         const SignedPermutationTransform& transform,
                                         const Coordinate& input,
                                         Coordinate& output) noexcept;
[[nodiscard]] SeamStatus inverse_transform(const AxisSchema& schema,
                                           const PlaneIdentity& plane,
                                           const SignedPermutationTransform& transform,
                                           SignedPermutationTransform& inverse) noexcept;
[[nodiscard]] SeamStatus validate_seam(const AxisSchema& schema,
                                       const SeamDefinition& seam) noexcept;

struct ActorTransitState {
  enum class Phase : std::uint8_t { AtNode = 1, InTransit, Queued, Displaced };

  std::uint64_t actor_id = 0;
  std::uint8_t actor_class = 0;
  Coordinate position{};
  std::uint64_t node_id = 0;
  Phase phase = Phase::AtNode;
  std::uint64_t energy = 0;
  std::uint64_t cooldown_until_tick = 0;
  std::uint64_t state_head = 0;
  std::uint64_t active_seam_id = 0;
  Coordinate transit_origin{};
  std::uint64_t origin_node_id = 0;
  Coordinate pending_destination{};
  std::uint64_t pending_destination_node_id = 0;
  std::uint64_t departure_tick = 0;
  std::uint64_t arrival_tick = 0;
  OccupancyPolicy pending_occupancy_policy = OccupancyPolicy::Reject;

  friend constexpr bool operator==(const ActorTransitState&, const ActorTransitState&) = default;
};

struct TransitRequest {
  std::uint64_t observation_tick = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t destination_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t actor_state_head = 0;

  friend constexpr bool operator==(const TransitRequest&, const TransitRequest&) = default;
};

enum class TransitStatus : std::uint8_t {
  Ready = 0,
  InvalidSeam,
  InvalidActor,
  ActorNotAtSource,
  ActorNotAllowed,
  InsufficientEnergy,
  CooldownActive,
  SourceHeadMismatch,
  DestinationHeadMismatch,
  LawHeadMismatch,
  ActorHeadMismatch,
  PreviewExpired,
  DestinationInvalid,
  ArithmeticOverflow,
  PlanMismatch,
  ActorAlreadyInTransit,
  BatchCapacityExceeded,
};

struct TransitPlan {
  TransitStatus status = TransitStatus::InvalidSeam;
  std::uint64_t seam_id = 0;
  ActorTransitState source_state{};
  TransitRequest request{};
  Coordinate destination{};
  std::uint64_t remaining_energy = 0;
  std::uint64_t cooldown_until_tick = 0;
  std::uint64_t departure_tick = 0;
  std::uint64_t arrival_tick = 0;
  std::uint64_t expires_at_tick = 0;
  ReturnPolicy return_policy = ReturnPolicy::ExactInverse;

  friend constexpr bool operator==(const TransitPlan&, const TransitPlan&) = default;
};

[[nodiscard]] TransitPlan resolve_transit(const AxisSchema& schema,
                                          const SeamDefinition& seam,
                                          const ActorTransitState& actor,
                                          const TransitRequest& request) noexcept;

// Preview is only a semantic name for the pure resolver: no topology,
// occupancy, energy, or cooldown object is mutable through this call.
[[nodiscard]] inline TransitPlan preview_transit(const AxisSchema& schema,
                                                 const SeamDefinition& seam,
                                                 const ActorTransitState& actor,
                                                 const TransitRequest& request) noexcept {
  return resolve_transit(schema, seam, actor, request);
}

[[nodiscard]] TransitStatus commit_transit(const AxisSchema& schema,
                                           const SeamDefinition& seam,
                                           const TransitPlan& preview,
                                           std::uint64_t commit_tick,
                                           ActorTransitState& actor) noexcept;

enum class PreviewCancellationStatus : std::uint8_t {
  Cancelled = 0,
  InvalidPlan,
  ActorStateChanged,
};

// Cancellation exists only before commit. Both arguments are const, making
// discarding a valid preview an explicit no-reservation/no-mutation operation.
[[nodiscard]] PreviewCancellationStatus cancel_before_commit(
    const TransitPlan& preview,
    const ActorTransitState& actor) noexcept;

constexpr std::size_t kMaximumTransitActors = 16;

enum class SettlementStatus : std::uint8_t {
  Settled = 0,
  NoDueTransit,
  CapacityExceeded,
  InvalidActorState,
};

struct SettlementReceipt {
  SettlementStatus status = SettlementStatus::NoDueTransit;
  std::size_t arrived = 0;
  std::size_t queued = 0;
  std::size_t rejected_to_origin = 0;
  std::size_t displaced = 0;
};

// Processes due arrivals in stable actor-ID order on a bounded copy, then
// publishes the complete batch. InTransit and Queued actors have no endpoint
// occupancy until this function admits their arrival.
[[nodiscard]] SettlementReceipt settle_due_transits(
    const AxisSchema& schema, std::uint64_t tick,
    std::span<ActorTransitState> actors) noexcept;

}  // namespace latticewake::universe
