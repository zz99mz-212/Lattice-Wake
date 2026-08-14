#include "universe/seams/seam.hpp"

#include <limits>
#include <algorithm>

namespace latticewake::universe {
namespace {

bool try_negate(std::int64_t value, std::int64_t& result) noexcept {
  if (value == std::numeric_limits<std::int64_t>::min()) {
    return false;
  }
  result = -value;
  return true;
}

bool try_add(std::int64_t left, std::int64_t right, std::int64_t& result) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right)) {
    return false;
  }
  result = left + right;
  return true;
}

bool try_add_u64(std::uint64_t left, std::uint64_t right,
                 std::uint64_t& result) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) {
    return false;
  }
  result = left + right;
  return true;
}

bool valid_metadata_enum(OccupancyPolicy policy) noexcept {
  return policy == OccupancyPolicy::Reject || policy == OccupancyPolicy::Queue ||
         policy == OccupancyPolicy::Displace || policy == OccupancyPolicy::Collide;
}

}  // namespace

SignedPermutationTransform identity_transform(std::uint8_t dimension) noexcept {
  SignedPermutationTransform result;
  if (dimension < kMinimumDimension || dimension > kMaximumDimension) {
    return result;
  }
  for (std::uint8_t axis = 0; axis < dimension; ++axis) {
    result.source_for_destination[axis] = axis;
    result.sign[axis] = 1;
  }
  return result;
}

SeamStatus validate_transform(const AxisSchema& schema, const PlaneIdentity& plane,
                              const SignedPermutationTransform& transform) noexcept {
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    return SeamStatus::InvalidSchema;
  }
  if (validate_plane(schema, plane) != PlaneStatus::Valid) {
    return SeamStatus::InvalidPlane;
  }
  std::array<bool, kAxisCapacity> source_seen{};
  for (std::size_t destination = 0; destination < schema.dimension; ++destination) {
    const auto source = transform.source_for_destination[destination];
    if (source >= schema.dimension || source_seen[source]) {
      return SeamStatus::NonPermutation;
    }
    source_seen[source] = true;
    if (transform.sign[destination] != 1 && transform.sign[destination] != -1) {
      return SeamStatus::InvalidSign;
    }
    const bool in_plane = destination == plane.axis_a || destination == plane.axis_b;
    if (!in_plane && (source != destination || transform.sign[destination] != 1)) {
      return SeamStatus::NonPlaneMapping;
    }
  }
  if (transform.source_for_destination[plane.axis_a] != plane.axis_b ||
      transform.source_for_destination[plane.axis_b] != plane.axis_a) {
    return SeamStatus::NonPlaneMapping;
  }
  for (std::size_t axis = schema.dimension; axis < kAxisCapacity; ++axis) {
    if (transform.source_for_destination[axis] != 0 || transform.sign[axis] != 0 ||
        transform.translation[axis] != 0) {
      return SeamStatus::NonPlaneMapping;
    }
  }
  return SeamStatus::Valid;
}

SeamStatus apply_transform(const AxisSchema& schema,
                           const SignedPermutationTransform& transform,
                           const Coordinate& input, Coordinate& output) noexcept {
  if (validate_coordinate(schema, input) != CoordinateStatus::Valid) {
    return SeamStatus::InvalidSource;
  }
  Coordinate candidate = input;
  candidate.axes.fill(0);
  for (std::size_t destination = 0; destination < schema.dimension; ++destination) {
    const auto source = transform.source_for_destination[destination];
    if (source >= schema.dimension ||
        (transform.sign[destination] != 1 && transform.sign[destination] != -1)) {
      return SeamStatus::NonPermutation;
    }
    auto value = input.axes[source];
    if (transform.sign[destination] == -1 && !try_negate(value, value)) {
      return SeamStatus::ArithmeticOverflow;
    }
    if (!try_add(value, transform.translation[destination], candidate.axes[destination])) {
      return SeamStatus::ArithmeticOverflow;
    }
  }
  if (validate_coordinate(schema, candidate) != CoordinateStatus::Valid) {
    return SeamStatus::DestinationOutOfBounds;
  }
  output = candidate;
  return SeamStatus::Valid;
}

SeamStatus inverse_transform(const AxisSchema& schema, const PlaneIdentity& plane,
                             const SignedPermutationTransform& transform,
                             SignedPermutationTransform& inverse) noexcept {
  const auto validation = validate_transform(schema, plane, transform);
  if (validation != SeamStatus::Valid) {
    return validation;
  }
  SignedPermutationTransform candidate;
  for (std::size_t destination = 0; destination < schema.dimension; ++destination) {
    const auto source = transform.source_for_destination[destination];
    candidate.source_for_destination[source] = static_cast<std::uint8_t>(destination);
    candidate.sign[source] = transform.sign[destination];
    std::int64_t translation = 0;
    if (transform.sign[destination] == 1) {
      if (!try_negate(transform.translation[destination], translation)) {
        return SeamStatus::ArithmeticOverflow;
      }
    } else {
      translation = transform.translation[destination];
    }
    candidate.translation[source] = translation;
  }
  const auto inverse_validation = validate_transform(schema, plane, candidate);
  if (inverse_validation != SeamStatus::Valid) {
    return inverse_validation;
  }
  inverse = candidate;
  return SeamStatus::Valid;
}

SeamStatus validate_seam(const AxisSchema& schema, const SeamDefinition& seam) noexcept {
  if (validate_axis_schema(schema) != SchemaStatus::Valid) {
    return SeamStatus::InvalidSchema;
  }
  if (seam.id == 0 || seam.source_node_id == 0 || seam.destination_node_id == 0 ||
      seam.preview_schema_id == 0 || seam.topology_head == 0 ||
      seam.destination_head == 0 || seam.law_head == 0) {
    return SeamStatus::MissingIdentity;
  }
  if ((seam.inverse_id == 0) == (seam.one_way_law_id == 0)) {
    return SeamStatus::InvalidInverseDeclaration;
  }
  if (validate_coordinate(schema, seam.source_surface) != CoordinateStatus::Valid) {
    return SeamStatus::InvalidSource;
  }
  if (!is_canonical_endpoint_progress(seam.source_surface.edge_progress)) {
    return SeamStatus::InvalidSource;
  }
  const auto transform_status = validate_transform(schema, seam.plane, seam.transform);
  if (transform_status != SeamStatus::Valid) {
    return transform_status;
  }
  SignedPermutationTransform inverse;
  if (seam.inverse_id != 0 &&
      inverse_transform(schema, seam.plane, seam.transform, inverse) != SeamStatus::Valid) {
    return SeamStatus::InvalidInverseDeclaration;
  }
  if (seam.transit_ticks == 0 || seam.preview_lifetime_ticks == 0 ||
      seam.risk_basis_points > 10000 || seam.allowed_actor_mask == 0 ||
      !valid_metadata_enum(seam.occupancy_policy) ||
      (seam.ai_affordance != AiAffordance::Forbidden &&
       seam.ai_affordance != AiAffordance::PreviewAndUse)) {
    return SeamStatus::InvalidMetadata;
  }
  Coordinate destination;
  return apply_transform(schema, seam.transform, seam.source_surface, destination);
}

TransitPlan resolve_transit(const AxisSchema& schema, const SeamDefinition& seam,
                            const ActorTransitState& actor,
                            const TransitRequest& request) noexcept {
  TransitPlan plan;
  plan.seam_id = seam.id;
  plan.source_state = actor;
  plan.request = request;
  const auto seam_status = validate_seam(schema, seam);
  if (seam_status != SeamStatus::Valid) {
    plan.status = seam_status == SeamStatus::ArithmeticOverflow
                      ? TransitStatus::ArithmeticOverflow
                      : TransitStatus::InvalidSeam;
    return plan;
  }
  if (actor.actor_id == 0 || actor.actor_class >= 64 ||
      validate_coordinate(schema, actor.position) != CoordinateStatus::Valid) {
    plan.status = TransitStatus::InvalidActor;
    return plan;
  }
  if (actor.phase != ActorTransitState::Phase::AtNode ||
      actor.node_id != seam.source_node_id) {
    plan.status = TransitStatus::ActorAlreadyInTransit;
    return plan;
  }
  if (actor.position != seam.source_surface) {
    plan.status = TransitStatus::ActorNotAtSource;
    return plan;
  }
  if ((seam.allowed_actor_mask & (std::uint64_t{1} << actor.actor_class)) == 0) {
    plan.status = TransitStatus::ActorNotAllowed;
    return plan;
  }
  if (request.topology_head != seam.topology_head) {
    plan.status = TransitStatus::SourceHeadMismatch;
    return plan;
  }
  if (request.destination_head != seam.destination_head) {
    plan.status = TransitStatus::DestinationHeadMismatch;
    return plan;
  }
  if (request.law_head != seam.law_head) {
    plan.status = TransitStatus::LawHeadMismatch;
    return plan;
  }
  if (request.actor_state_head != actor.state_head) {
    plan.status = TransitStatus::ActorHeadMismatch;
    return plan;
  }
  if (actor.energy < seam.energy_cost) {
    plan.status = TransitStatus::InsufficientEnergy;
    return plan;
  }
  if (request.observation_tick < actor.cooldown_until_tick) {
    plan.status = TransitStatus::CooldownActive;
    return plan;
  }
  if (!try_add_u64(request.observation_tick, seam.preview_lifetime_ticks,
                   plan.expires_at_tick) ||
      !try_add_u64(request.observation_tick, seam.transit_ticks,
                   plan.arrival_tick) ||
      !try_add_u64(request.observation_tick, seam.cooldown_ticks,
                   plan.cooldown_until_tick)) {
    plan.status = TransitStatus::ArithmeticOverflow;
    return plan;
  }
  const auto transform_status =
      apply_transform(schema, seam.transform, actor.position, plan.destination);
  if (transform_status != SeamStatus::Valid) {
    plan.status = transform_status == SeamStatus::ArithmeticOverflow
                      ? TransitStatus::ArithmeticOverflow
                      : TransitStatus::DestinationInvalid;
    return plan;
  }
  plan.remaining_energy = actor.energy - seam.energy_cost;
  plan.departure_tick = request.observation_tick;
  plan.return_policy = seam.inverse_id != 0 ? ReturnPolicy::ExactInverse
                                            : ReturnPolicy::OneWayByLaw;
  plan.status = TransitStatus::Ready;
  return plan;
}

TransitStatus commit_transit(const AxisSchema& schema, const SeamDefinition& seam,
                             const TransitPlan& preview, std::uint64_t commit_tick,
                             ActorTransitState& actor) noexcept {
  if (preview.status != TransitStatus::Ready) {
    return TransitStatus::PlanMismatch;
  }
  if (commit_tick > preview.expires_at_tick) {
    return TransitStatus::PreviewExpired;
  }
  if (commit_tick != preview.departure_tick) {
    return TransitStatus::PlanMismatch;
  }
  if (actor != preview.source_state) {
    return TransitStatus::ActorHeadMismatch;
  }
  const auto fresh = resolve_transit(schema, seam, actor, preview.request);
  if (fresh != preview) {
    return TransitStatus::PlanMismatch;
  }
  ActorTransitState candidate = actor;
  candidate.energy = preview.remaining_energy;
  candidate.cooldown_until_tick = preview.cooldown_until_tick;
  candidate.phase = ActorTransitState::Phase::InTransit;
  candidate.active_seam_id = seam.id;
  candidate.transit_origin = actor.position;
  candidate.origin_node_id = actor.node_id;
  candidate.pending_destination = preview.destination;
  candidate.pending_destination_node_id = seam.destination_node_id;
  candidate.departure_tick = preview.departure_tick;
  candidate.arrival_tick = preview.arrival_tick;
  candidate.pending_occupancy_policy = seam.occupancy_policy;
  candidate.node_id = 0;
  if (candidate.state_head == std::numeric_limits<std::uint64_t>::max()) {
    return TransitStatus::ArithmeticOverflow;
  }
  ++candidate.state_head;
  actor = candidate;
  return TransitStatus::Ready;
}

PreviewCancellationStatus cancel_before_commit(
    const TransitPlan& preview, const ActorTransitState& actor) noexcept {
  if (preview.status != TransitStatus::Ready) {
    return PreviewCancellationStatus::InvalidPlan;
  }
  return actor == preview.source_state
             ? PreviewCancellationStatus::Cancelled
             : PreviewCancellationStatus::ActorStateChanged;
}

SettlementReceipt settle_due_transits(const AxisSchema& schema, std::uint64_t tick,
                                      std::span<ActorTransitState> actors) noexcept {
  SettlementReceipt receipt;
  if (actors.size() > kMaximumTransitActors) {
    receipt.status = SettlementStatus::CapacityExceeded;
    return receipt;
  }
  std::array<ActorTransitState, kMaximumTransitActors> candidate{};
  std::array<std::size_t, kMaximumTransitActors> due{};
  std::size_t due_count = 0;
  for (std::size_t index = 0; index < actors.size(); ++index) {
    candidate[index] = actors[index];
    if (candidate[index].actor_id == 0) {
      receipt.status = SettlementStatus::InvalidActorState;
      return receipt;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      if (candidate[prior].actor_id == candidate[index].actor_id) {
        receipt.status = SettlementStatus::InvalidActorState;
        return receipt;
      }
    }
    const auto phase = candidate[index].phase;
    if (phase == ActorTransitState::Phase::AtNode) {
      if (candidate[index].node_id == 0 ||
          validate_coordinate(schema, candidate[index].position) != CoordinateStatus::Valid) {
        receipt.status = SettlementStatus::InvalidActorState;
        return receipt;
      }
      continue;
    }
    if ((phase == ActorTransitState::Phase::InTransit ||
         phase == ActorTransitState::Phase::Queued) &&
        candidate[index].arrival_tick <= tick) {
      if (candidate[index].pending_destination_node_id == 0 ||
          validate_coordinate(schema, candidate[index].pending_destination) !=
              CoordinateStatus::Valid) {
        receipt.status = SettlementStatus::InvalidActorState;
        return receipt;
      }
      due[due_count++] = index;
    }
  }
  if (due_count == 0) {
    return receipt;
  }
  for (std::size_t index = 0; index < actors.size(); ++index) {
    if (candidate[index].state_head == std::numeric_limits<std::uint64_t>::max()) {
      receipt.status = SettlementStatus::InvalidActorState;
      return receipt;
    }
  }
  std::sort(due.begin(), due.begin() + due_count,
            [&candidate](std::size_t left, std::size_t right) {
              return candidate[left].actor_id < candidate[right].actor_id;
            });

  const auto occupy = [](ActorTransitState& actor) noexcept {
    actor.position = actor.pending_destination;
    actor.node_id = actor.pending_destination_node_id;
    actor.phase = ActorTransitState::Phase::AtNode;
    actor.active_seam_id = 0;
    actor.pending_destination_node_id = 0;
    ++actor.state_head;
  };
  const auto return_to_origin = [](ActorTransitState& actor) noexcept {
    actor.position = actor.transit_origin;
    actor.node_id = actor.origin_node_id;
    actor.phase = ActorTransitState::Phase::AtNode;
    actor.active_seam_id = 0;
    actor.pending_destination_node_id = 0;
    ++actor.state_head;
  };

  for (std::size_t due_position = 0; due_position < due_count; ++due_position) {
    auto& arrival = candidate[due[due_position]];
    std::array<std::size_t, kMaximumTransitActors> occupants{};
    std::size_t occupant_count = 0;
    for (std::size_t index = 0; index < actors.size(); ++index) {
      if (index != due[due_position] &&
          candidate[index].phase == ActorTransitState::Phase::AtNode &&
          candidate[index].node_id == arrival.pending_destination_node_id) {
        occupants[occupant_count++] = index;
      }
    }

    switch (arrival.pending_occupancy_policy) {
      case OccupancyPolicy::Reject:
        if (occupant_count != 0) {
          return_to_origin(arrival);
          ++receipt.rejected_to_origin;
        } else {
          occupy(arrival);
          ++receipt.arrived;
        }
        break;
      case OccupancyPolicy::Queue:
        if (occupant_count != 0) {
          arrival.phase = ActorTransitState::Phase::Queued;
          ++arrival.state_head;
          ++receipt.queued;
        } else {
          occupy(arrival);
          ++receipt.arrived;
        }
        break;
      case OccupancyPolicy::Displace: {
        bool arrival_wins = true;
        for (std::size_t position = 0; position < occupant_count; ++position) {
          auto& occupant = candidate[occupants[position]];
          if (occupant.actor_id < arrival.actor_id) {
            arrival_wins = false;
          }
        }
        if (arrival_wins) {
          for (std::size_t position = 0; position < occupant_count; ++position) {
            auto& occupant = candidate[occupants[position]];
            occupant.phase = ActorTransitState::Phase::Displaced;
            occupant.node_id = 0;
            ++occupant.state_head;
            ++receipt.displaced;
          }
          occupy(arrival);
          ++receipt.arrived;
        } else {
          arrival.phase = ActorTransitState::Phase::Displaced;
          arrival.node_id = 0;
          ++arrival.state_head;
          ++receipt.displaced;
        }
        break;
      }
      case OccupancyPolicy::Collide:
        occupy(arrival);
        ++receipt.arrived;
        break;
    }
  }
  for (std::size_t index = 0; index < actors.size(); ++index) {
    actors[index] = candidate[index];
  }
  receipt.status = SettlementStatus::Settled;
  return receipt;
}

}  // namespace latticewake::universe
