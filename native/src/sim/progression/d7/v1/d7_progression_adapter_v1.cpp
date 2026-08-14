#include "sim/progression/d7/v1/d7_progression_adapter_v1.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <memory>
#include <new>

#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"

namespace latticewake::sim::progression::d7::v1 {
namespace {

namespace d6_persistence = persistence::d6::v1;
namespace migration = persistence::migrations::high_dimensions;
namespace high = universe::progression::high_dimensions;
namespace production = universe::progression::production::v1;
namespace substrate = universe::worldgen::high_dimensions::v1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kCutsetDomain = UINT64_C(0x4437435554534554);  // D7CUTSET
constexpr std::uint64_t kProductionDomain = UINT64_C(0x443750524f445631); // D7PRODV1
constexpr std::uint64_t kProposalDomain = UINT64_C(0x443750524f503031); // D7PROP01
constexpr std::uint64_t kUniverseId = UINT64_C(0x443750524f445631);
constexpr std::uint64_t kWorldId = UINT64_C(0x4437574f524c4431);
constexpr std::uint64_t kUniverseHead = UINT64_C(0x4437504845414401);
constexpr std::uint64_t kTopologyHead = UINT64_C(0x4437504845414402);
constexpr std::uint64_t kLawHead = UINT64_C(0x4437504845414403);
constexpr std::uint64_t kContentHead = UINT64_C(0x4437504845414404);
constexpr std::uint64_t kProjectionSchema = UINT64_C(0x443750524f4a0001);
constexpr std::uint64_t kNodeBase = UINT64_C(0x4437000000000000);
constexpr std::uint64_t kTransitionBase = UINT64_C(0x4437100000000000);

void hash_u8(std::uint64_t& hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}
void hash_u32(std::uint64_t& hash, std::uint32_t value) noexcept {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_u64(std::uint64_t& hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_bytes(std::uint64_t& hash, std::span<const std::byte> bytes) noexcept {
  for (const auto value : bytes)
    hash_u8(hash, static_cast<std::uint8_t>(value));
}
void hash_heads(std::uint64_t& hash, const migration::ContractHeads& value) noexcept {
  hash_u64(hash, value.universe_head); hash_u64(hash, value.topology_head);
  hash_u64(hash, value.law_head); hash_u64(hash, value.content_head);
}
void hash_receipt(std::uint64_t& hash, const migration::MigrationReceipt& value) noexcept {
  hash_u32(hash, value.tool_version); hash_u32(hash, value.policy_version);
  hash_u8(hash, value.predecessor_dimension); hash_u8(hash, value.successor_dimension);
  hash_u64(hash, value.predecessor_schema_digest); hash_u64(hash, value.successor_schema_digest);
  hash_heads(hash, value.predecessor_heads); hash_heads(hash, value.successor_heads);
  hash_u64(hash, value.policy_digest); hash_u64(hash, value.policy_evidence_head);
  hash_u64(hash, value.source_digest); hash_u64(hash, value.destination_digest);
}

[[nodiscard]] bool cancelled(const D7ProgressionRequestV1& request) noexcept {
  return request.cancel_requested != nullptr &&
         request.cancel_requested->load(std::memory_order_relaxed);
}

[[nodiscard]] bool same_session(
    const high_dimensions::HighDimensionSessionImage& left,
    const high_dimensions::HighDimensionSessionImage& right) noexcept {
  return left.version == right.version && left.active == right.active &&
         left.objective_complete == right.objective_complete &&
         left.dimension == right.dimension && left.policy_digest == right.policy_digest &&
         left.migration_destination_digest == right.migration_destination_digest &&
         left.external_authority_contract_id == right.external_authority_contract_id &&
         left.external_authority_head == right.external_authority_head &&
         left.external_attestation_digest == right.external_attestation_digest &&
         left.substrate_manifest_digest == right.substrate_manifest_digest &&
         left.substrate_chunk_digest == right.substrate_chunk_digest &&
         left.substrate_evidence_head == right.substrate_evidence_head &&
         left.tick == right.tick && left.canonical_head == right.canonical_head &&
         left.actor_identity == right.actor_identity &&
         left.predecessor_campaign_hash == right.predecessor_campaign_hash &&
         left.runtime_scope == right.runtime_scope &&
         left.inherited_energy == right.inherited_energy &&
         left.inherited_cooldown_until_tick == right.inherited_cooldown_until_tick &&
         left.threat_resolution_operational == right.threat_resolution_operational &&
         left.node_id == right.node_id && left.axes == right.axes &&
         left.used_axis_mask == right.used_axis_mask &&
         left.selected_route_id == right.selected_route_id &&
         left.next_route_step == right.next_route_step &&
         left.transit_pending == right.transit_pending &&
         left.pending_transition_id == right.pending_transition_id &&
         left.arrival_tick == right.arrival_tick && left.image_digest == right.image_digest;
}

[[nodiscard]] bool same_d6_state(
    const progression::d6::v1::D6CampaignPersistenceImage& left,
    const progression::d6::v1::D6CampaignPersistenceImage& right) noexcept {
  if (left.version != right.version ||
      left.predecessor_campaign_hash != right.predecessor_campaign_hash ||
      left.predecessor_d5_image_digest != right.predecessor_d5_image_digest ||
      left.proposal_digest != right.proposal_digest || left.migration != right.migration ||
      !same_session(left.session, right.session) ||
      left.transcript.version != right.transcript.version ||
      left.transcript.entry_count != right.transcript.entry_count ||
      left.transcript.final_canonical_hash != right.transcript.final_canonical_hash ||
      left.canonical_hash != right.canonical_hash) return false;
  for (std::size_t index = 0U; index < left.transcript.entries.size(); ++index) {
    const auto& a = left.transcript.entries[index];
    const auto& b = right.transcript.entries[index];
    if (a.intent.kind != b.intent.kind || a.intent.route_id != b.intent.route_id ||
        a.intent.transition_id != b.intent.transition_id ||
        a.intent.authority_head != b.intent.authority_head ||
        a.intent.target_tick != b.intent.target_tick ||
        a.canonical_hash != b.canonical_hash) return false;
  }
  return true;
}

[[nodiscard]] const high::HighDimensionNode* find_node(
    const high::HighDimensionPolicy& policy, std::uint64_t id) noexcept {
  for (std::size_t index = 0U; index < policy.node_count; ++index)
    if (policy.nodes[index].id == id) return &policy.nodes[index];
  return nullptr;
}

[[nodiscard]] universe::AxisSchema make_d7_schema(
    const universe::AxisSchema& d6, bool& valid) noexcept {
  auto ids = d6.axis_ids;
  auto bounds = d6.bounds;
  ids[6] = UINT64_C(0x4437415849530007);
  bounds[6] = {-11, 11};
  universe::SchemaStatus status{};
  const auto result = universe::make_axis_schema(
      7U, kUniverseId, kWorldId, d6.topology_epoch + 1U, d6.spatial_unit_id,
      d6.reference_frame_id, ids, bounds, status);
  valid = valid && status == universe::SchemaStatus::Valid;
  return result;
}

[[nodiscard]] universe::Coordinate coordinate(
    const universe::AxisSchema& schema,
    const std::array<std::int64_t, universe::kAxisCapacity>& axes,
    bool& valid) noexcept {
  universe::CoordinateStatus status{};
  const auto result = universe::make_coordinate(schema, axes, status);
  valid = valid && status == universe::CoordinateStatus::Valid;
  return result;
}

[[nodiscard]] high::HighDimensionPolicy make_d7_policy(
    const high::HighDimensionPolicy& d6, bool& valid) noexcept {
  high::HighDimensionPolicy policy{};
  policy.predecessor_schema = d6.successor_schema;
  policy.successor_schema = make_d7_schema(d6.successor_schema, valid);
  policy.heads = {.universe_head = kUniverseHead, .topology_head = kTopologyHead,
                  .law_head = kLawHead, .content_head = kContentHead};
  policy.mechanic = high::EscalationMechanic::ChangingAxialCutset;
  policy.added_axis = {
      .dimension = 7U, .axis_index = 6U,
      .axis_id = policy.successor_schema.axis_ids[6],
      .meaning = high::AxisGameplayMeaning::AxialCutsetBypassOffset,
      .spatial_unit_id = policy.successor_schema.spatial_unit_id,
      .reference_frame_id = policy.successor_schema.reference_frame_id,
      .bounds = policy.successor_schema.bounds[6], .spawn_coordinate = 0,
      .objective_coordinate = 1, .required_route_axis_mask = UINT16_C(1) << 6U,
      .active_coordinate_bytes_per_node = 7U * 8U,
      .reserved_coordinate_bytes_per_node = universe::kAxisCapacity * 8U};
  policy.start_node_id = kNodeBase + 1U;
  policy.objective_node_id = kNodeBase + 3U;
  policy.completion_event_identity = UINT64_C(0x4437000000000100);
  policy.completion_event_version = 1U;
  const auto* d6_objective = find_node(d6, d6.objective_node_id);
  if (d6_objective == nullptr) { valid = false; return policy; }
  auto start = d6_objective->coordinate.axes;
  start[6] = 0;
  auto midpoint = start;
  ++midpoint[0]; ++midpoint[6];
  auto objective = start;
  objective[6] = 1;
  policy.node_count = 3U;
  policy.nodes[0] = {policy.start_node_id,
                     coordinate(policy.successor_schema, start, valid)};
  policy.nodes[1] = {kNodeBase + 2U,
                     coordinate(policy.successor_schema, midpoint, valid)};
  policy.nodes[2] = {policy.objective_node_id,
                     coordinate(policy.successor_schema, objective, valid)};
  const std::array<std::uint8_t, 4U> cutsets{1U, 2U, 2U, 1U};
  for (std::size_t index = 0U; index < 4U; ++index) {
    const bool second = (index & 1U) != 0U;
    const bool safe = index >= 2U;
    policy.transitions[index] = {
        .id = kTransitionBase + index + 1U,
        .kind = high::HighTransitionKind::PlaneSeam,
        .from_node_id = second ? policy.nodes[1].id : policy.nodes[0].id,
        .to_node_id = second ? policy.nodes[2].id : policy.nodes[1].id,
        .plane_axis_a = 0U, .plane_axis_b = 6U,
        .cutset_id = cutsets[index],
        .occupancy_policy = universe::OccupancyPolicy::Reject,
        .ai_affordance = universe::AiAffordance::PreviewAndUse,
        .allowed_actor_mask = UINT64_C(0x3),
        .preview_schema_id = kProjectionSchema, .preview_lifetime_ticks = 8U,
        .energy_cost = safe ? 3U : 10U, .transit_ticks = safe ? 3U : 1U,
        .cooldown_ticks = safe ? 1U : 2U,
        .risk_basis_points = safe ? 1500U : 7000U};
  }
  policy.transition_count = 4U;
  policy.routes[0] = {
      .route_id = kTransitionBase + 0x100U, .step_count = 2U,
      .transition_ids = {policy.transitions[0].id, policy.transitions[1].id},
      .expected_metrics = {.energy_cost = 20U, .transit_ticks = 2U,
                           .cooldown_ticks = 4U,
                           .maximum_risk_basis_points = 7000U,
                           .fold_count = 2U, .added_axis_steps = 1U,
                           .touched_axis_mask = static_cast<std::uint16_t>(
                               UINT16_C(1) | (UINT16_C(1) << 6U)),
                           .distinct_cutset_count = 2U}};
  policy.routes[1] = {
      .route_id = kTransitionBase + 0x200U, .step_count = 2U,
      .transition_ids = {policy.transitions[2].id, policy.transitions[3].id},
      .expected_metrics = {.energy_cost = 6U, .transit_ticks = 6U,
                           .cooldown_ticks = 2U,
                           .maximum_risk_basis_points = 1500U,
                           .fold_count = 2U, .added_axis_steps = 1U,
                           .touched_axis_mask = static_cast<std::uint16_t>(
                               UINT16_C(1) | (UINT16_C(1) << 6U)),
                           .distinct_cutset_count = 2U}};
  policy.feasibility = {.deadline_transit_ticks = 2U,
                        .constrained_energy_budget = 6U,
                        .constrained_risk_budget_basis_points = 1500U};
  policy.projection = {
      .version = 1U, .schema_id = kProjectionSchema,
      .view_axes = {0U, 1U, 2U}, .view_signs = {1, 1, 1},
      .hidden_axis_mask = static_cast<std::uint16_t>(
          (UINT16_C(1) << 3U) | (UINT16_C(1) << 4U) |
          (UINT16_C(1) << 5U) | (UINT16_C(1) << 6U)),
      .required_route_previews = 2U, .maximum_simultaneous_choices = 2U,
      .counterplay = high::ProjectionCounterplay::ReplanAgainstCutset,
      .counterplay_window_ticks = 19U,
      .disclosure_flags = high::HighProjectionCoordinateLabels |
                          high::HighProjectionHiddenAxisContours |
                          high::HighProjectionRouteRibbons |
                          high::HighProjectionPlaneSequence |
                          high::HighProjectionCostTimeThreat |
                          high::HighProjectionCounterplayWindow |
                          high::HighProjectionLowFidelityTable};
  policy.storage = {
      .resident_coordinate_bytes = 3U * 7U * 8U,
      .reserved_coordinate_bytes = 3U * universe::kAxisCapacity * 8U,
      .resident_topology_bytes = 3U * 8U + 4U * 82U,
      .resident_route_bytes = 2U * 42U + 4U * 8U,
      .maximum_resident_bytes = high::kMaximumHighDimensionResidentBytes,
      .maximum_canonical_policy_bytes = high::kMaximumHighDimensionCanonicalBytes,
      .plane_count = 21U, .resident_node_count = 3U,
      .resident_transition_count = 4U};
  policy.policy_digest = high::compute_high_dimension_policy_digest(policy);
  return policy;
}

[[nodiscard]] substrate::ChunkRequestV1 make_chunk_request(
    const substrate::HighDimensionWorldManifestV1& manifest) noexcept {
  substrate::ChunkRequestV1 request{};
  request.key = {
      .universe_seed = UINT64_C(0x443743414d505231),
      .universe_identity = manifest.session_entry_schema.universe_id,
      .world_identity = manifest.session_entry_schema.world_id,
      .world_ordinal = 1U, .dimension = 7U,
      .axis_schema_digest = manifest.session_entry_schema.schema_digest,
      .topology_epoch = manifest.session_entry_schema.topology_epoch,
      .law_head = manifest.laws.law_head, .content_head = manifest.laws.content_head,
      .habitat_catalog_head = manifest.catalogs.habitat_catalog_head,
      .resource_catalog_head = manifest.catalogs.resource_catalog_head,
      .event_catalog_head = manifest.catalogs.event_catalog_head};
  for (std::uint8_t axis = 0U; axis < manifest.dimension; ++axis)
    request.key.chunk.minimum_cell[axis] = manifest.axes[axis].session_bounds.minimum;
  return request;
}

[[nodiscard]] bool zero_sha(const std::array<std::byte, 32U>& value) noexcept {
  return std::all_of(value.begin(), value.end(),
                     [](std::byte item) { return item == std::byte{0}; });
}

}  // namespace

std::uint64_t compute_d7_cutset_policy_digest_v1(
    const D7CutsetPolicyV1& policy) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u64(hash, kCutsetDomain); hash_u32(hash, policy.version);
  hash_u8(hash, policy.cutset_count); hash_u8(hash, policy.required_reroute_count);
  hash_u8(hash, policy.close_first_selected_cutset ? 1U : 0U);
  hash_u8(hash, policy.close_traversed_cutset_on_settle ? 1U : 0U);
  return hash == 0U ? 1U : hash;
}

std::uint64_t compute_d7_production_policy_digest_v1(
    const D7ProductionPolicyV1& value) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u64(hash, kProductionDomain); hash_u32(hash, value.version);
  hash_u64(hash, value.policy.policy_digest);
  hash_u64(hash, value.admission.evidence_head);
  hash_u64(hash, value.substrate.manifest_digest);
  hash_u64(hash, value.cutsets.policy_digest);
  return hash == 0U ? 1U : hash;
}

D7ProductionPolicyStatusV1 build_d7_production_policy_v1(
    D7ProductionPolicyV1& output) noexcept {
  const auto d6 = production::make_d6_production_policy_v1();
  if (production::admit_d6_production_policy_v1(d6) !=
      production::D6ProductionStatusV1::Valid)
    return D7ProductionPolicyStatusV1::InvalidD6Predecessor;
  bool valid = true;
  D7ProductionPolicyV1 candidate{};
  candidate.policy = make_d7_policy(d6.policy, valid);
  if (!valid || candidate.policy.policy_digest == 0U)
    return D7ProductionPolicyStatusV1::InvalidPolicy;
  if (high::admit_high_dimension_policy(candidate.policy, candidate.admission) !=
          high::HighDimensionStatus::Valid ||
      !high::high_dimension_admission_matches(candidate.admission, candidate.policy))
    return D7ProductionPolicyStatusV1::InvalidAdmission;
  if (substrate::admit_world_manifest(candidate.policy, candidate.admission,
                                      candidate.substrate) !=
          substrate::SubstrateStatusV1::Valid ||
      candidate.substrate.plane_count != 21U)
    return D7ProductionPolicyStatusV1::InvalidSubstrate;
  candidate.cutsets.policy_digest =
      compute_d7_cutset_policy_digest_v1(candidate.cutsets);
  if (candidate.cutsets.policy_digest == 0U ||
      candidate.cutsets.cutset_count != 2U ||
      candidate.cutsets.required_reroute_count != 1U)
    return D7ProductionPolicyStatusV1::InvalidCutsetPolicy;
  candidate.production_digest =
      compute_d7_production_policy_digest_v1(candidate);
  if (candidate.production_digest == 0U)
    return D7ProductionPolicyStatusV1::DigestMismatch;
  output = candidate;
  return D7ProductionPolicyStatusV1::Valid;
}

std::uint64_t compute_d7_progression_proposal_digest_v1(
    const D7ProgressionProposalV1& value) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u64(hash, kProposalDomain); hash_u32(hash, value.version);
  hash_u8(hash, value.predecessor_dimension); hash_u8(hash, value.successor_dimension);
  hash_u64(hash, value.actor_identity); hash_u64(hash, value.predecessor_d6_canonical_hash);
  hash_u64(hash, value.predecessor_d6_session_image_digest);
  hash_u64(hash, value.predecessor_d6_proposal_digest);
  hash_receipt(hash, value.predecessor_d6_migration);
  hash_bytes(hash, value.predecessor_d6_wire_sha256); hash_receipt(hash, value.migration);
  hash_u64(hash, value.successor_policy_digest); hash_u64(hash, value.successor_policy_evidence_head);
  hash_u64(hash, value.successor_schema_digest); hash_u64(hash, value.successor_start_node_id);
  hash_u64(hash, value.successor_objective_node_id); hash_u64(hash, value.cutsets.policy_digest);
  hash_u64(hash, value.substrate.manifest_digest); hash_u64(hash, value.substrate.chunk_digest);
  hash_u64(hash, value.substrate.chunk_evidence_head);
  hash_u64(hash, value.predecessor_attestation.attestation_digest);
  return hash == 0U ? 1U : hash;
}

bool admit_d7_predecessor_d6_wire_v1(
    std::span<const std::byte> wire, const D7ProgressionProposalV1& proposal,
    D7PredecessorD6IdentityV1& output) {
  d6_persistence::D6PersistencePackageV1 predecessor{};
  std::vector<std::byte> canonical{};
  if (wire.empty() || wire.size() > d6_persistence::kMaximumD6PersistenceWireBytes ||
      d6_persistence::decode_d6_persistence_package_v1(wire, predecessor) !=
          d6_persistence::D6PersistenceStatusV1::Decoded ||
      d6_persistence::encode_d6_persistence_package_v1(predecessor, canonical) !=
          d6_persistence::D6PersistenceStatusV1::Encoded ||
      canonical.size() != wire.size() ||
      !std::equal(canonical.begin(), canonical.end(), wire.begin(), wire.end()) ||
      d6_persistence::compute_d6_persistence_payload_sha256_v1(wire) !=
          proposal.predecessor_d6_wire_sha256 ||
      predecessor.state.canonical_hash != proposal.predecessor_d6_canonical_hash ||
      predecessor.state.session.image_digest !=
          proposal.predecessor_d6_session_image_digest ||
      predecessor.state.proposal_digest != proposal.predecessor_d6_proposal_digest ||
      predecessor.state.migration != proposal.predecessor_d6_migration ||
      predecessor.migration.receipt != proposal.predecessor_d6_migration ||
      !predecessor.state.session.active ||
      !predecessor.state.session.objective_complete ||
      predecessor.state.session.dimension != 6U ||
      predecessor.state.session.runtime_scope !=
          high_dimensions::HighDimensionRuntimeScope::TraversalConsequences ||
      predecessor.state.session.threat_resolution_operational ||
      predecessor.state.session.actor_identity != proposal.actor_identity)
    return false;
  const auto& session = predecessor.state.session;
  output = {.canonical_hash = predecessor.state.canonical_hash,
            .session_image_digest = session.image_digest,
            .proposal_digest = predecessor.state.proposal_digest,
            .migration = predecessor.state.migration,
            .tick = session.tick,
            .actor_identity = session.actor_identity,
            .node_id = session.node_id,
            .axes = session.axes,
            .session_head = session.canonical_head,
            .inherited_energy = session.inherited_energy,
            .inherited_cooldown_until_tick =
                session.inherited_cooldown_until_tick};
  return true;
}

bool D7ProgressionAdmissionV1::matches(
    const D7ProgressionProposalV1& proposal,
    std::span<const std::byte> predecessor_wire) const noexcept {
  return version_ == kD7ProgressionProposalVersionV1 &&
         proposal_digest_ != 0U && proposal_digest_ == proposal.proposal_digest &&
         predecessor_canonical_hash_ == proposal.predecessor_d6_canonical_hash &&
         predecessor_wire_sha256_ == proposal.predecessor_d6_wire_sha256 &&
         predecessor_wire_sha256_ ==
             d6_persistence::compute_d6_persistence_payload_sha256_v1(
                 predecessor_wire);
}

D7ProgressionStatusV1 seal_d6_to_d7_v1(
    const D7ProgressionRequestV1& request,
    D7ProgressionBundleV1& output) noexcept {
  if (request.d6_simulation == nullptr || request.predecessor_d6_wire.empty() ||
      request.predecessor_d6_wire.size() >
          d6_persistence::kMaximumD6PersistenceWireBytes)
    return D7ProgressionStatusV1::InvalidRequest;
  if (cancelled(request)) return D7ProgressionStatusV1::Cancelled;
  try {
    const auto snapshot = request.d6_simulation->d6_campaign_snapshot();
    progression::d6::v1::D6CampaignPersistenceImage live{};
    if (snapshot.phase != CampaignPhase::D6 || !snapshot.topology.active)
      return D7ProgressionStatusV1::D6NotActive;
    if (!snapshot.topology.objective_complete || snapshot.topology.dimension != 6U ||
        snapshot.topology.runtime_scope !=
            high_dimensions::HighDimensionRuntimeScope::TraversalConsequences ||
        snapshot.topology.threat_resolution_operational ||
        !request.d6_simulation->export_d6_campaign_state(live))
      return D7ProgressionStatusV1::D6ObjectiveIncomplete;
    if (cancelled(request)) return D7ProgressionStatusV1::Cancelled;

    d6_persistence::D6PersistencePackageV1 decoded{};
    if (d6_persistence::decode_d6_persistence_package_v1(
            request.predecessor_d6_wire, decoded) !=
        d6_persistence::D6PersistenceStatusV1::Decoded)
      return D7ProgressionStatusV1::InvalidD6Wire;
    std::vector<std::byte> reencoded{};
    if (d6_persistence::encode_d6_persistence_package_v1(decoded, reencoded) !=
            d6_persistence::D6PersistenceStatusV1::Encoded ||
        reencoded.size() != request.predecessor_d6_wire.size() ||
        !std::equal(reencoded.begin(), reencoded.end(),
                    request.predecessor_d6_wire.begin()) ||
        !same_d6_state(decoded.state, live) ||
        live.canonical_hash != snapshot.canonical_hash ||
        live.session.image_digest == 0U ||
        live.session.image_digest !=
            high_dimensions::compute_high_dimension_session_image_digest(
                live.session))
      return D7ProgressionStatusV1::D6WireStateMismatch;
    if (cancelled(request)) return D7ProgressionStatusV1::Cancelled;

    D7ProductionPolicyV1 d7{};
    if (build_d7_production_policy_v1(d7) !=
        D7ProductionPolicyStatusV1::Valid)
      return D7ProgressionStatusV1::InvalidProductionPolicy;
    const auto d6 = production::make_d6_production_policy_v1();
    if (live.session.policy_digest != d6.policy.policy_digest ||
        d7.policy.predecessor_schema != d6.policy.successor_schema)
      return D7ProgressionStatusV1::D6WireStateMismatch;

    migration::SessionDocument source{};
    if (migration::decode_document(decoded.migration.successor_bytes, source) !=
            migration::MigrationError::None ||
        migration::validate_document_against_policy(source, d6.policy,
                                                    d6.admission) !=
            migration::MigrationError::None)
      return D7ProgressionStatusV1::InvalidMigration;
    migration::SessionRecord* actor = nullptr;
    for (auto& record : source.records)
      if (record.kind == migration::SessionRecordKind::Actor &&
          record.identity == snapshot.topology.actor_identity) actor = &record;
    if (actor == nullptr || snapshot.topology.transit_pending)
      return D7ProgressionStatusV1::D6WireStateMismatch;
    actor->axes = snapshot.topology.axes;
    actor->edge_progress = {};
    actor->state_identity = snapshot.topology.node_id;
    actor->causal_head = snapshot.topology.canonical_head;
    actor->resource_quantity = snapshot.topology.inherited_energy;
    std::vector<std::byte> source_bytes{};
    source.receipt.destination_digest = 0U;
    std::vector<std::byte> provisional_source{};
    if (migration::encode_document(source, provisional_source) !=
        migration::MigrationError::None)
      return D7ProgressionStatusV1::InvalidMigration;
    source.receipt.destination_digest =
        migration::document_digest(provisional_source);
    if (migration::encode_document(source, source_bytes) !=
        migration::MigrationError::None)
      return D7ProgressionStatusV1::InvalidMigration;
    migration::MigrationResult migrated{};
    const migration::MigrationRequest migration_request{
        .expected_source = source.contract, .policy = &d7.policy,
        .admission = &d7.admission};
    if (migration::migrate_one_dimension(source_bytes, migration_request,
                                         migrated) !=
        migration::MigrationError::None)
      return D7ProgressionStatusV1::InvalidMigration;
    if (cancelled(request)) return D7ProgressionStatusV1::Cancelled;

    const auto chunk_request = make_chunk_request(d7.substrate);
    substrate::SparseChunkV1 chunk{};
    const substrate::GenerationControlV1 control{
        .cancel_requested = request.cancel_requested,
        .cancel_after_work_units = request.cancel_after_work_units,
        .worker_count_hint = request.worker_count_hint};
    auto generated = substrate::generate_chunk(d7.substrate, chunk_request,
                                               chunk, control);
    if (generated == substrate::SubstrateStatusV1::Cancelled)
      return D7ProgressionStatusV1::Cancelled;
    if (generated == substrate::SubstrateStatusV1::WorkBudgetExceeded)
      return D7ProgressionStatusV1::WorkBudgetExceeded;
    substrate::ChunkAdmissionV1 admitted{};
    if (generated != substrate::SubstrateStatusV1::Valid ||
        substrate::admit_chunk(d7.substrate, chunk, admitted, control) !=
            substrate::SubstrateStatusV1::Valid)
      return D7ProgressionStatusV1::InvalidSubstrate;

    D7ProgressionBundleV1 candidate{};
    candidate.predecessor_d6_wire.assign(request.predecessor_d6_wire.begin(),
                                         request.predecessor_d6_wire.end());
    candidate.migration = std::move(migrated);
    auto& proposal = candidate.proposal;
    proposal.actor_identity = snapshot.topology.actor_identity;
    proposal.predecessor_d6_canonical_hash = snapshot.canonical_hash;
    proposal.predecessor_d6_session_image_digest = live.session.image_digest;
    proposal.predecessor_d6_proposal_digest = live.proposal_digest;
    proposal.predecessor_d6_migration = live.migration;
    proposal.predecessor_d6_wire_sha256 =
        d6_persistence::compute_d6_persistence_payload_sha256_v1(
            request.predecessor_d6_wire);
    proposal.migration = candidate.migration.receipt;
    proposal.successor_policy_digest = d7.admission.policy_digest;
    proposal.successor_policy_evidence_head = d7.admission.evidence_head;
    proposal.successor_schema_digest = d7.policy.successor_schema.schema_digest;
    proposal.successor_start_node_id = d7.policy.start_node_id;
    proposal.successor_objective_node_id = d7.policy.objective_node_id;
    proposal.cutsets = d7.cutsets;
    proposal.substrate = {
        .dimension = 7U,
        .successor_schema_digest = d7.policy.successor_schema.schema_digest,
        .policy_digest = d7.admission.policy_digest,
        .policy_evidence_head = d7.admission.evidence_head,
        .manifest_digest = d7.substrate.manifest_digest,
        .generator_identity = d7.substrate.generator_identity,
        .generator_version = d7.substrate.generator_version,
        .generation_key_digest = chunk.key_digest,
        .chunk_digest = chunk.chunk_digest,
        .chunk_evidence_head = admitted.evidence_head,
        .reachable_node_count = admitted.reachable_node_count,
        .inverse_seam_pair_count = admitted.inverse_seam_pair_count,
        .logical_resident_bytes = admitted.logical_resident_bytes,
        .generation_work_units = chunk.generation_work_units};
    proposal.predecessor_attestation = {
        .predecessor_dimension = 6U,
        .predecessor_schema_digest = candidate.migration.receipt.predecessor_schema_digest,
        .predecessor_heads = candidate.migration.receipt.predecessor_heads,
        .source_document_digest = candidate.migration.receipt.source_digest,
        .prior_policy_digest = d6.admission.policy_digest,
        .prior_policy_evidence_head = d6.admission.evidence_head,
        .completion_event_identity = d6.policy.completion_event_identity,
        .completion_event_version = d6.policy.completion_event_version,
        .committed_tick = snapshot.topology.tick,
        .prior_session_head = snapshot.topology.canonical_head,
        .actor_identity = snapshot.topology.actor_identity,
        .actor_class = actor->reference_identity,
        .actor_node_id = actor->state_identity,
        .actor_state_head = actor->causal_head,
        .actor_energy = actor->resource_quantity,
        .actor_cooldown_until_tick =
            snapshot.topology.inherited_cooldown_until_tick};
    proposal.predecessor_attestation.attestation_digest =
        high_dimensions::compute_high_dimension_external_attestation_digest(
            proposal.predecessor_attestation);
    proposal.proposal_digest = compute_d7_progression_proposal_digest_v1(proposal);
    if (zero_sha(proposal.predecessor_d6_wire_sha256) ||
        proposal.proposal_digest == 0U)
      return D7ProgressionStatusV1::InvalidProductionPolicy;
    candidate.admission.version_ = kD7ProgressionProposalVersionV1;
    candidate.admission.proposal_digest_ = proposal.proposal_digest;
    candidate.admission.predecessor_canonical_hash_ =
        proposal.predecessor_d6_canonical_hash;
    candidate.admission.predecessor_wire_sha256_ =
        proposal.predecessor_d6_wire_sha256;
    output = std::move(candidate);
    return D7ProgressionStatusV1::Sealed;
  } catch (const std::bad_alloc&) {
    return D7ProgressionStatusV1::AllocationFailure;
  } catch (const std::length_error&) {
    return D7ProgressionStatusV1::AllocationFailure;
  } catch (...) {
    return D7ProgressionStatusV1::InvalidMigration;
  }
}

}  // namespace latticewake::sim::progression::d7::v1
