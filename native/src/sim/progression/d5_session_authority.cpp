#include "sim/progression/d5_session_authority.hpp"

#include <limits>
#include <new>
#include <stdexcept>

namespace latticewake::sim::progression {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint8_t kD5ActorClass = 0U;
constexpr std::uint64_t kD5ImageDomain = UINT64_C(0x4435535441544531);

void hash_u64(std::uint64_t &value, std::uint64_t input) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    value ^= (input >> shift) & UINT64_C(0xff);
    value *= kFnvPrime;
  }
}

[[nodiscard]] bool
valid_attestation(const checkpoint::CanonicalBaseState &state,
                  const D4CompletionAttestation &completion) noexcept {
  return validate_d4_completion_attestation(state, completion) ==
         D4CompletionValidationStatus::Valid;
}

[[nodiscard]] bool
projection_accepted(const universe::progression::MandatoryAxisPolicy &policy,
                    const D5ProjectionAcceptance &projection) noexcept {
  return projection.version == 1U &&
         projection.schema_id == policy.projection.schema_id &&
         projection.hidden_axis_mask == policy.projection.hidden_axis_mask &&
         projection.route_preview_capacity >=
             policy.projection.required_route_previews &&
         (projection.disclosure_flags & policy.projection.disclosure_flags) ==
             policy.projection.disclosure_flags;
}

void hash_coordinate(std::uint64_t &value,
                     const universe::Coordinate &coordinate) noexcept {
  hash_u64(value, coordinate.dimension);
  hash_u64(value, coordinate.schema_digest);
  hash_u64(value, coordinate.universe_id);
  hash_u64(value, coordinate.world_id);
  hash_u64(value, coordinate.topology_epoch);
  for (const auto axis : coordinate.axes)
    hash_u64(value, static_cast<std::uint64_t>(axis));
  hash_u64(value, coordinate.edge_progress.edge_id);
  hash_u64(value, coordinate.edge_progress.units);
}

enum class MigrationMatchStatus : std::uint8_t {
  Valid,
  Invalid,
  AllocationFailure
};

[[nodiscard]] MigrationMatchStatus migration_matches(
    const persistence::migrations::MigrationResult &migration,
    const D4CompletionAttestation &completion,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::MandatoryAxisAdmission &admission) noexcept {
  using persistence::migrations::MigrationError;
  using persistence::migrations::SaveDocument;
  if (migration.original_bytes.empty() || migration.successor_bytes.empty() ||
      completion.completion_facts_digest == 0U ||
      migration.receipt.destination_digest == 0U ||
      migration.receipt.mandatory_axis_policy_digest != policy.policy_digest ||
      migration.receipt.mandatory_axis_evidence_head !=
          admission.evidence_head ||
      persistence::migrations::document_digest(migration.original_bytes) !=
          migration.receipt.source_digest ||
      persistence::migrations::document_digest(migration.successor_bytes) !=
          migration.receipt.destination_digest) {
    return MigrationMatchStatus::Invalid;
  }
  SaveDocument successor{};
  const auto decoded = persistence::migrations::decode_document(
      migration.successor_bytes, successor);
  if (decoded == MigrationError::AllocationFailure) {
    return MigrationMatchStatus::AllocationFailure;
  }
  return decoded == MigrationError::None &&
                 successor.receipt == migration.receipt &&
                 persistence::migrations::validate_d5_document_against_policy(
                     successor, policy, admission) == MigrationError::None
             ? MigrationMatchStatus::Valid
             : MigrationMatchStatus::Invalid;
}

} // namespace

std::uint64_t compute_d5_session_state_image_digest(
    const D5SessionStateImage &image) noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u64(value, kD5ImageDomain);
  hash_u64(value, image.version);
  hash_u64(value, image.active ? 1U : 0U);
  hash_u64(value, image.objective_complete ? 1U : 0U);
  hash_u64(value, image.d4_state_digest);
  hash_u64(value, image.migration_destination_digest);
  hash_u64(value, image.policy_digest);
  hash_u64(value, image.canonical_head);
  hash_u64(value, image.tick);
  const auto &actor = image.actor;
  hash_u64(value, actor.actor_id);
  hash_u64(value, actor.actor_class);
  hash_coordinate(value, actor.position);
  hash_u64(value, actor.node_id);
  hash_u64(value, static_cast<std::uint8_t>(actor.phase));
  hash_u64(value, actor.energy);
  hash_u64(value, actor.cooldown_until_tick);
  hash_u64(value, actor.state_head);
  hash_u64(value, actor.active_seam_id);
  hash_coordinate(value, actor.transit_origin);
  hash_u64(value, actor.origin_node_id);
  hash_coordinate(value, actor.pending_destination);
  hash_u64(value, actor.pending_destination_node_id);
  hash_u64(value, actor.departure_tick);
  hash_u64(value, actor.arrival_tick);
  hash_u64(value, static_cast<std::uint8_t>(actor.pending_occupancy_policy));
  hash_u64(value, image.selected_route_id);
  hash_u64(value, image.next_route_step);
  return value;
}

bool D5SessionAuthority::cancel_before_bootstrap(
    const checkpoint::CanonicalBaseState &d4_state,
    const D4CompletionAttestation &completion) noexcept {
  return valid_attestation(d4_state, completion);
}

D5BootstrapStatus D5SessionAuthority::bootstrap(
    const checkpoint::CanonicalBaseState &d4_state,
    const D4CompletionAttestation &completion,
    const persistence::migrations::MigrationResult &migration,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::MandatoryAxisAdmission &admission,
    const D5ProjectionAcceptance &projection) noexcept {
  if (active_)
    return D5BootstrapStatus::AlreadyBootstrapped;
  const auto validation =
      validate_d4_completion_attestation(d4_state, completion);
  if (validation == D4CompletionValidationStatus::InvalidBaseState) {
    return D5BootstrapStatus::InvalidD4State;
  }
  if (validation == D4CompletionValidationStatus::StateMismatch) {
    return D5BootstrapStatus::StaleCompletionAttestation;
  }
  if (validation != D4CompletionValidationStatus::Valid) {
    return D5BootstrapStatus::InvalidCompletionAttestation;
  }
  const auto bridge = assess_d4_schema_bridge(d4_state, policy);
  if (bridge.status == D4SchemaBridgeStatus::InvalidPolicy) {
    return D5BootstrapStatus::InvalidMandatoryAxisProof;
  }
  if (bridge.status != D4SchemaBridgeStatus::Exact) {
    return D5BootstrapStatus::SchemaBridgeUnavailable;
  }
  if (!universe::progression::mandatory_axis_admission_matches(admission,
                                                               policy) ||
      completion.completion_event_identity !=
          policy.completion_event_identity ||
      completion.completion_event_version != policy.completion_event_version) {
    return D5BootstrapStatus::InvalidMandatoryAxisProof;
  }
  if (!projection_accepted(policy, projection)) {
    return D5BootstrapStatus::ProjectionUnavailable;
  }
  try {
    const auto migration_status =
        migration_matches(migration, completion, policy, admission);
    if (migration_status == MigrationMatchStatus::AllocationFailure) {
      return D5BootstrapStatus::AllocationFailure;
    }
    if (migration_status != MigrationMatchStatus::Valid) {
      return D5BootstrapStatus::InvalidMigration;
    }
  } catch (const std::bad_alloc &) {
    return D5BootstrapStatus::AllocationFailure;
  } catch (const std::length_error &) {
    return D5BootstrapStatus::AllocationFailure;
  }

  const universe::TopologyNode *start = nullptr;
  for (std::size_t index = 0; index < policy.node_count; ++index) {
    if (policy.nodes[index].id == policy.start_node_id) {
      start = &policy.nodes[index];
      break;
    }
  }
  if (start == nullptr)
    return D5BootstrapStatus::InvalidMandatoryAxisProof;
  D5SessionAuthority candidate;
  candidate.active_ = true;
  candidate.policy_ = policy;
  candidate.d4_state_digest_ = d4_state.state_digest;
  candidate.migration_destination_digest_ =
      migration.receipt.destination_digest;
  candidate.tick_ = d4_state.canonical.tick;
  candidate.node_id_ = start->id;
  for (std::size_t axis = 0; axis < candidate.axes_.size(); ++axis) {
    candidate.axes_[axis] = start->coordinate.axes[axis];
  }
  // The successor's route contract, not a global gameplay cap, determines
  // this narrow bootstrap reserve.  Broader resource inheritance belongs to
  // the future typed migration consumer.
  for (const auto &route : policy.routes) {
    if (route.expected_metrics.energy_cost > candidate.energy_) {
      candidate.energy_ = route.expected_metrics.energy_cost;
    }
  }
  candidate.actor_state_head_ = 1U;
  candidate.advance_head();
  *this = candidate;
  return D5BootstrapStatus::Bootstrapped;
}

D5BootstrapStatus D5SessionAuthority::bootstrap_inherited(
    const checkpoint::CanonicalBaseState &d4_state,
    const D4CompletionAttestation &completion,
    const persistence::migrations::MigrationResult &migration,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::MandatoryAxisAdmission &admission,
    const D5ProjectionAcceptance &projection,
    const D5InheritedActor &inherited) noexcept {
  if (active_)
    return D5BootstrapStatus::AlreadyBootstrapped;
  if (inherited.d4_actor_id == actors::kInvalidActorId ||
      inherited.actor.id != inherited.d4_actor_id ||
      inherited.actor.team != actors::Team::Player || inherited.actor.defeated ||
      inherited.actor.resources.lattice_energy.current.milli_units < 0 ||
      inherited.d4_position.dimension != policy.predecessor_schema.dimension ||
      inherited.d4_position.schema_digest != policy.predecessor_schema.schema_digest ||
      inherited.d4_position.axes[0] != policy.nodes[0].coordinate.axes[0] ||
      inherited.d4_position.axes[1] != policy.nodes[0].coordinate.axes[1] ||
      inherited.d4_position.axes[2] != policy.nodes[0].coordinate.axes[2] ||
      inherited.d4_position.axes[3] != policy.nodes[0].coordinate.axes[3]) {
    return D5BootstrapStatus::InvalidD4State;
  }
  D5SessionAuthority candidate{};
  const auto status = candidate.bootstrap(d4_state, completion, migration,
                                          policy, admission, projection);
  if (status != D5BootstrapStatus::Bootstrapped)
    return status;
  candidate.actor_id_ =
      (static_cast<std::uint64_t>(inherited.d4_actor_id.generation) << 32U) |
      inherited.d4_actor_id.slot;
  // The seam contract's actor class is a traversal-clearance lane (0 is the
  // player-compatible lane in this fixed product policy), not the actor's
  // archetype.  The inherited stable ActorId above remains the identity that
  // binds the D5 carrier to the D4 champion.
  candidate.actor_class_ = kD5ActorClass;
  candidate.energy_ = static_cast<std::uint64_t>(
      inherited.actor.resources.lattice_energy.current.milli_units);
  candidate.advance_head();
  *this = candidate;
  return D5BootstrapStatus::Bootstrapped;
}

const universe::progression::RouteWitness *
D5SessionAuthority::find_route(std::uint64_t route_id) const noexcept {
  for (const auto &route : policy_.routes) {
    if (route.route_id == route_id)
      return &route;
  }
  return nullptr;
}

const universe::TopologyNode *
D5SessionAuthority::find_node(std::uint64_t node_id) const noexcept {
  for (std::size_t index = 0; index < policy_.node_count; ++index) {
    if (policy_.nodes[index].id == node_id)
      return &policy_.nodes[index];
  }
  return nullptr;
}

const universe::SeamDefinition *
D5SessionAuthority::find_seam(std::uint64_t seam_id) const noexcept {
  for (std::size_t index = 0; index < policy_.seam_count; ++index) {
    if (policy_.seams[index].id == seam_id)
      return &policy_.seams[index];
  }
  return nullptr;
}

universe::ActorTransitState D5SessionAuthority::actor_state() const noexcept {
  universe::ActorTransitState actor{};
  actor.actor_id = actor_id_;
  actor.actor_class = actor_class_;
  actor.position.dimension = policy_.successor_schema.dimension;
  actor.position.schema_digest = policy_.successor_schema.schema_digest;
  actor.position.universe_id = policy_.successor_schema.universe_id;
  actor.position.world_id = policy_.successor_schema.world_id;
  actor.position.topology_epoch = policy_.successor_schema.topology_epoch;
  for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
    actor.position.axes[axis] = axes_[axis];
  }
  actor.node_id = node_id_;
  actor.phase = phase_;
  actor.energy = energy_;
  actor.cooldown_until_tick = cooldown_until_tick_;
  actor.state_head = actor_state_head_;
  actor.active_seam_id = active_seam_id_;
  actor.transit_origin = transit_origin_;
  actor.origin_node_id = origin_node_id_;
  actor.pending_destination = pending_destination_;
  actor.pending_destination_node_id = pending_destination_node_id_;
  actor.departure_tick = departure_tick_;
  actor.arrival_tick = arrival_tick_;
  actor.pending_occupancy_policy = pending_occupancy_policy_;
  return actor;
}

void D5SessionAuthority::adopt_actor_state(
    const universe::ActorTransitState &actor) noexcept {
  node_id_ = actor.node_id;
  for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
    axes_[axis] = actor.position.axes[axis];
  }
  energy_ = actor.energy;
  cooldown_until_tick_ = actor.cooldown_until_tick;
  actor_state_head_ = actor.state_head;
  phase_ = actor.phase;
  active_seam_id_ = actor.active_seam_id;
  transit_origin_ = actor.transit_origin;
  origin_node_id_ = actor.origin_node_id;
  pending_destination_ = actor.pending_destination;
  pending_destination_node_id_ = actor.pending_destination_node_id;
  departure_tick_ = actor.departure_tick;
  arrival_tick_ = actor.arrival_tick;
  pending_occupancy_policy_ = actor.pending_occupancy_policy;
}

void D5SessionAuthority::advance_head() noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u64(value, kD5SessionVersion);
  hash_u64(value, d4_state_digest_);
  hash_u64(value, migration_destination_digest_);
  hash_u64(value, policy_.policy_digest);
  hash_u64(value, actor_id_);
  hash_u64(value, actor_class_);
  hash_u64(value, tick_);
  hash_u64(value, node_id_);
  for (const auto axis : axes_)
    hash_u64(value, static_cast<std::uint64_t>(axis));
  hash_u64(value, energy_);
  hash_u64(value, cooldown_until_tick_);
  hash_u64(value, actor_state_head_);
  hash_u64(value, selected_route_id_);
  hash_u64(value, next_route_step_);
  hash_u64(value, static_cast<std::uint8_t>(phase_));
  hash_u64(value, active_seam_id_);
  hash_coordinate(value, transit_origin_);
  hash_u64(value, origin_node_id_);
  hash_coordinate(value, pending_destination_);
  hash_u64(value, pending_destination_node_id_);
  hash_u64(value, departure_tick_);
  hash_u64(value, arrival_tick_);
  hash_u64(value, static_cast<std::uint8_t>(pending_occupancy_policy_));
  hash_u64(value, objective_complete_ ? 1U : 0U);
  canonical_head_ = value;
}

D5Snapshot D5SessionAuthority::snapshot() const noexcept {
  return {.active = active_,
          .objective_complete = objective_complete_,
          .tick = tick_,
          .canonical_head = canonical_head_,
          .node_id = node_id_,
          .axes = axes_,
          .energy = energy_,
          .selected_route_id = selected_route_id_,
          .next_route_step = next_route_step_,
          .transit_phase = phase_};
}

std::array<D5RoutePreview, kD5RoutePreviewCount>
D5SessionAuthority::route_previews() const noexcept {
  std::array<D5RoutePreview, kD5RoutePreviewCount> output{};
  if (!active_ || objective_complete_)
    return output;
  for (std::size_t index = 0; index < output.size(); ++index) {
    const auto &route = policy_.routes[index];
    output[index] = {.ready =
                         selected_route_id_ == 0U &&
                         node_id_ == policy_.start_node_id &&
                         phase_ == universe::ActorTransitState::Phase::AtNode,
                     .route_id = route.route_id,
                     .authority_head = canonical_head_,
                     .start_node_id = policy_.start_node_id,
                     .objective_node_id = policy_.objective_node_id,
                     .metrics = route.expected_metrics,
                     .required_hidden_axis = policy_.added_axis_index};
  }
  return output;
}

D5SeamPreview
D5SessionAuthority::preview_seam(std::uint64_t route_id) const noexcept {
  D5SeamPreview output{};
  if (!active_ || objective_complete_ || route_id != selected_route_id_) {
    return output;
  }
  const auto *route = find_route(route_id);
  if (route == nullptr || next_route_step_ >= route->step_count)
    return output;
  const auto &step = route->steps[next_route_step_];
  if (step.kind != universe::progression::RouteStepKind::Seam ||
      step.from_node_id != node_id_) {
    return output;
  }
  const auto *seam = find_seam(step.transition_id);
  if (seam == nullptr)
    return output;
  const universe::TransitRequest request{
      .observation_tick = tick_,
      .topology_head = policy_.heads.topology_head,
      .destination_head = policy_.heads.universe_head,
      .law_head = policy_.heads.law_head,
      .actor_state_head = actor_state_head_,
  };
  const auto plan = universe::preview_transit(policy_.successor_schema, *seam,
                                              actor_state(), request);
  output = {.ready = plan.status == universe::TransitStatus::Ready,
            .route_id = route_id,
            .authority_head = canonical_head_,
            .plan = plan};
  return output;
}

D5IntentReceipt
D5SessionAuthority::reject(D5IntentStatus status) const noexcept {
  return {.status = status,
          .canonical_head = canonical_head_,
          .committed_tick = tick_};
}

D5IntentReceipt D5SessionAuthority::submit(const D5Intent &intent) noexcept {
  if (!active_)
    return reject(D5IntentStatus::NotInD5);
  if (objective_complete_)
    return reject(D5IntentStatus::ObjectiveComplete);
  if (intent.authority_head != canonical_head_)
    return reject(D5IntentStatus::StalePreview);
  D5SessionAuthority candidate = *this;
  const auto *route = candidate.find_route(intent.route_id);
  if (intent.kind == D5IntentKind::SelectRoute) {
    if (route == nullptr || candidate.selected_route_id_ != 0U ||
        candidate.node_id_ != candidate.policy_.start_node_id ||
        candidate.phase_ != universe::ActorTransitState::Phase::AtNode) {
      return reject(D5IntentStatus::IllegalRoute);
    }
    candidate.selected_route_id_ = route->route_id;
    candidate.next_route_step_ = 0U;
  } else if (intent.kind == D5IntentKind::TraverseOrdinaryEdge) {
    if (route == nullptr || route->route_id != candidate.selected_route_id_ ||
        candidate.next_route_step_ >= route->step_count) {
      return reject(D5IntentStatus::IllegalStep);
    }
    const auto &step = route->steps[candidate.next_route_step_];
    const auto *node = candidate.find_node(step.to_node_id);
    if (step.kind != universe::progression::RouteStepKind::OrdinaryEdge ||
        step.transition_id != intent.transition_id ||
        step.from_node_id != candidate.node_id_ || node == nullptr ||
        candidate.tick_ == std::numeric_limits<std::uint64_t>::max()) {
      return reject(D5IntentStatus::IllegalStep);
    }
    candidate.node_id_ = node->id;
    for (std::size_t axis = 0; axis < candidate.axes_.size(); ++axis) {
      candidate.axes_[axis] = node->coordinate.axes[axis];
    }
    ++candidate.tick_;
    ++candidate.next_route_step_;
    ++candidate.actor_state_head_;
  } else if (intent.kind == D5IntentKind::CommitSeam) {
    const auto preview = candidate.preview_seam(intent.route_id);
    if (!preview.ready || intent.transition_id != preview.plan.seam_id ||
        intent.target_tick != candidate.tick_) {
      return reject(D5IntentStatus::IllegalTransit);
    }
    const auto *seam = candidate.find_seam(preview.plan.seam_id);
    auto actor = candidate.actor_state();
    if (seam == nullptr ||
        universe::commit_transit(candidate.policy_.successor_schema, *seam,
                                 preview.plan, candidate.tick_,
                                 actor) != universe::TransitStatus::Ready) {
      return reject(D5IntentStatus::IllegalTransit);
    }
    candidate.adopt_actor_state(actor);
    ++candidate.next_route_step_;
  } else if (intent.kind == D5IntentKind::SettleTransit) {
    if (route == nullptr ||
        candidate.phase_ != universe::ActorTransitState::Phase::InTransit ||
        intent.target_tick != candidate.arrival_tick_) {
      return reject(intent.target_tick < candidate.arrival_tick_
                        ? D5IntentStatus::TransitNotDue
                        : D5IntentStatus::IllegalTransit);
    }
    auto actor = candidate.actor_state();
    std::array<universe::ActorTransitState, 1> actors{actor};
    const auto settled = universe::settle_due_transits(
        candidate.policy_.successor_schema, intent.target_tick, actors);
    if (settled.status != universe::SettlementStatus::Settled ||
        settled.arrived != 1U) {
      return reject(D5IntentStatus::IllegalTransit);
    }
    candidate.tick_ = intent.target_tick;
    candidate.adopt_actor_state(actors[0]);
    if (candidate.node_id_ == candidate.policy_.objective_node_id &&
        candidate.next_route_step_ == route->step_count &&
        candidate.axes_[4] != 0) {
      candidate.objective_complete_ = true;
    }
    if (!candidate.objective_complete_)
      return reject(D5IntentStatus::IllegalTransit);
  } else {
    return reject(D5IntentStatus::IllegalStep);
  }
  candidate.advance_head();
  *this = candidate;
  return {.status = D5IntentStatus::Committed,
          .canonical_head = canonical_head_,
          .committed_tick = tick_};
}

bool D5SessionAuthority::export_state(
    D5SessionStateImage &output) const noexcept {
  if (!active_)
    return false;
  D5SessionStateImage candidate{
      .active = active_,
      .objective_complete = objective_complete_,
      .d4_state_digest = d4_state_digest_,
      .migration_destination_digest = migration_destination_digest_,
      .policy_digest = policy_.policy_digest,
      .canonical_head = canonical_head_,
      .tick = tick_,
      .actor = actor_state(),
      .selected_route_id = selected_route_id_,
      .next_route_step = next_route_step_,
  };
  candidate.image_digest = compute_d5_session_state_image_digest(candidate);
  if (candidate.image_digest == 0U)
    return false;
  output = candidate;
  return true;
}

D5StateImportStatus D5SessionAuthority::import_state(
    const D5SessionStateImage &image,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::MandatoryAxisAdmission &admission,
    const D5ProjectionAcceptance &projection) noexcept {
  if (active_)
    return D5StateImportStatus::AlreadyActive;
  if (image.version != kD5SessionStateImageVersion) {
    return D5StateImportStatus::UnsupportedVersion;
  }
  if (image.image_digest == 0U ||
      image.image_digest != compute_d5_session_state_image_digest(image)) {
    return D5StateImportStatus::DigestMismatch;
  }
  if (!universe::progression::mandatory_axis_admission_matches(admission,
                                                               policy) ||
      image.policy_digest != policy.policy_digest) {
    return D5StateImportStatus::PolicyMismatch;
  }
  if (!projection_accepted(policy, projection)) {
    return D5StateImportStatus::ProjectionUnavailable;
  }
  if (!image.active || image.d4_state_digest == 0U ||
      image.migration_destination_digest == 0U || image.canonical_head == 0U ||
      image.actor.actor_id == 0U ||
      image.actor.actor_class != kD5ActorClass ||
      image.actor.state_head == 0U ||
      universe::validate_coordinate(policy.successor_schema,
                                    image.actor.position) !=
          universe::CoordinateStatus::Valid) {
    return D5StateImportStatus::InvalidState;
  }

  D5SessionAuthority candidate;
  candidate.active_ = true;
  candidate.objective_complete_ = image.objective_complete;
  candidate.policy_ = policy;
  candidate.d4_state_digest_ = image.d4_state_digest;
  candidate.migration_destination_digest_ = image.migration_destination_digest;
  candidate.tick_ = image.tick;
  candidate.selected_route_id_ = image.selected_route_id;
  candidate.next_route_step_ = image.next_route_step;
  candidate.actor_id_ = image.actor.actor_id;
  candidate.actor_class_ = image.actor.actor_class;
  candidate.adopt_actor_state(image.actor);

  const auto *route = candidate.find_route(candidate.selected_route_id_);
  if (candidate.selected_route_id_ == 0U) {
    if (candidate.next_route_step_ != 0U || candidate.objective_complete_ ||
        candidate.node_id_ != policy.start_node_id ||
        candidate.phase_ != universe::ActorTransitState::Phase::AtNode) {
      return D5StateImportStatus::InvalidState;
    }
  } else if (route == nullptr ||
             candidate.next_route_step_ > route->step_count) {
    return D5StateImportStatus::InvalidState;
  }
  if (candidate.phase_ == universe::ActorTransitState::Phase::AtNode) {
    const auto *node = candidate.find_node(candidate.node_id_);
    if (node == nullptr || image.actor.position != node->coordinate ||
        candidate.active_seam_id_ != 0U ||
        candidate.pending_destination_node_id_ != 0U) {
      return D5StateImportStatus::InvalidState;
    }
  } else if (candidate.phase_ ==
             universe::ActorTransitState::Phase::InTransit) {
    if (route == nullptr || candidate.next_route_step_ == 0U) {
      return D5StateImportStatus::InvalidState;
    }
    const auto *seam = candidate.find_seam(candidate.active_seam_id_);
    const auto &step = route->steps[candidate.next_route_step_ - 1U];
    if (seam == nullptr || candidate.node_id_ != 0U ||
        step.kind != universe::progression::RouteStepKind::Seam ||
        step.transition_id != candidate.active_seam_id_ ||
        candidate.origin_node_id_ != seam->source_node_id ||
        candidate.pending_destination_node_id_ != seam->destination_node_id ||
        candidate.departure_tick_ > candidate.tick_ ||
        candidate.arrival_tick_ <= candidate.tick_ ||
        universe::validate_coordinate(policy.successor_schema,
                                      candidate.pending_destination_) !=
            universe::CoordinateStatus::Valid) {
      return D5StateImportStatus::InvalidState;
    }
  } else {
    return D5StateImportStatus::InvalidState;
  }
  if (candidate.objective_complete_) {
    if (route == nullptr ||
        candidate.phase_ != universe::ActorTransitState::Phase::AtNode ||
        candidate.node_id_ != policy.objective_node_id ||
        candidate.next_route_step_ != route->step_count ||
        candidate.axes_[policy.added_axis_index] ==
            policy.added_axis_spawn_coordinate) {
      return D5StateImportStatus::InvalidState;
    }
  }
  candidate.advance_head();
  if (candidate.canonical_head_ != image.canonical_head) {
    return D5StateImportStatus::InvalidState;
  }
  *this = candidate;
  return D5StateImportStatus::Imported;
}

} // namespace latticewake::sim::progression
