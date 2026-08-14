#include "universe/worldgen/world_generator.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::universe::worldgen {
namespace {

using content::catalog::AdmissionStatus;
using content::catalog::CanonicalBytes;
using content::catalog::Catalog;
using content::catalog::EntryCategory;
using content::catalog::FixedText;
namespace high = progression::high_dimensions;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kTopologyDomain = UINT64_C(0x57474e2d544f504f);
constexpr std::uint64_t kContentDomain = UINT64_C(0x57474e2d434f4e54);
constexpr std::uint64_t kNodeDomain = UINT64_C(0x57474e2d4e4f4445);
constexpr std::uint64_t kEdgeDomain = UINT64_C(0x57474e2d45444745);
constexpr std::uint64_t kEvidenceDomain = UINT64_C(0x57474e2d45564944);

[[nodiscard]] std::uint64_t mix(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

[[nodiscard]] std::uint64_t derive(std::uint64_t seed, std::uint64_t domain,
                                   std::uint64_t context) noexcept {
  const auto result = mix(seed ^ mix(domain) ^ mix(context));
  return result == 0U ? mix(domain + context + 1U) : result;
}

[[nodiscard]] bool is_cancelled(const GenerationControl &control) noexcept {
  return control.cancel_requested != nullptr &&
         control.cancel_requested->load(std::memory_order_relaxed);
}

[[nodiscard]] WorldgenStatus advance_work(const GenerationControl &control,
                                          std::uint64_t amount,
                                          std::uint64_t &work) noexcept {
  if (is_cancelled(control))
    return WorldgenStatus::Cancelled;
  if (amount > std::numeric_limits<std::uint64_t>::max() - work)
    return WorldgenStatus::DeadlineExceeded;
  work += amount;
  if (control.maximum_work_units != 0U && work > control.maximum_work_units) {
    return WorldgenStatus::DeadlineExceeded;
  }
  return WorldgenStatus::Valid;
}

[[nodiscard]] bool zeroed(const TopologyNode &value) noexcept {
  return value == TopologyNode{};
}

[[nodiscard]] bool zeroed(const OrdinaryEdge &value) noexcept {
  return value == OrdinaryEdge{};
}

[[nodiscard]] bool zeroed(const ContentPlacement &value) noexcept {
  return value == ContentPlacement{};
}

[[nodiscard]] std::uint16_t active_axis_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT16_C(1) << dimension) - 1U);
}

class ByteWriter final {
public:
  explicit ByteWriter(WorldCanonicalBytes &output) noexcept : output_(output) {}

  void u8(std::uint8_t value) noexcept {
    if (output_.size == output_.bytes.size()) {
      valid_ = false;
      return;
    }
    output_.bytes[output_.size++] = static_cast<std::byte>(value);
  }
  void u16(std::uint16_t value) noexcept {
    for (unsigned shift = 0U; shift < 16U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0U; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void i64(std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }
  void text(const FixedText &value) noexcept {
    u8(value.size);
    for (std::size_t index = 0; index < value.size; ++index)
      u8(static_cast<std::uint8_t>(value.bytes[index]));
  }
  [[nodiscard]] bool valid() const noexcept { return valid_; }

private:
  WorldCanonicalBytes &output_;
  bool valid_ = true;
};

void schema_bytes(ByteWriter &writer, const AxisSchema &schema) noexcept {
  writer.u8(schema.dimension);
  writer.u64(schema.universe_id);
  writer.u64(schema.world_id);
  writer.u64(schema.topology_epoch);
  writer.u64(schema.spatial_unit_id);
  writer.u64(schema.reference_frame_id);
  for (const auto value : schema.axis_ids)
    writer.u64(value);
  for (const auto bounds : schema.bounds) {
    writer.i64(bounds.minimum);
    writer.i64(bounds.maximum);
  }
  writer.u64(schema.schema_digest);
}

void coordinate_bytes(ByteWriter &writer, const Coordinate &value) noexcept {
  writer.u8(value.dimension);
  writer.u64(value.schema_digest);
  writer.u64(value.universe_id);
  writer.u64(value.world_id);
  writer.u64(value.topology_epoch);
  for (const auto axis : value.axes)
    writer.i64(axis);
  writer.u64(value.edge_progress.edge_id);
  writer.u64(value.edge_progress.units);
}

[[nodiscard]] std::uint64_t digest_bytes(const WorldCanonicalBytes &bytes,
                                         std::uint64_t domain = 0U) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (unsigned shift = 0U; shift < 64U; shift += 8U) {
    hash ^= static_cast<std::uint8_t>(domain >> shift);
    hash *= kFnvPrime;
  }
  for (std::size_t index = 0; index < bytes.size; ++index) {
    hash ^= std::to_integer<std::uint8_t>(bytes.bytes[index]);
    hash *= kFnvPrime;
  }
  return hash == 0U ? 1U : hash;
}

[[nodiscard]] WorldgenStatus content_head(const Catalog &catalog,
                                          std::uint64_t &head) noexcept {
  if (catalog.entry_count == 0U ||
      catalog.entry_count > content::catalog::kMaximumEntries)
    return WorldgenStatus::InvalidContentCatalog;
  CanonicalBytes canonical{};
  if (content::catalog::encode_canonical(catalog, canonical) !=
      AdmissionStatus::Valid)
    return WorldgenStatus::InvalidContentCatalog;
  head = content::catalog::canonical_digest(canonical);
  return head == 0U ? WorldgenStatus::InvalidContentCatalog
                    : WorldgenStatus::Valid;
}

[[nodiscard]] WorldgenStatus
validate_progression(const AxisSchema &schema, const ProgressionProof &proof,
                     std::uint64_t &policy_digest) noexcept {
  policy_digest = 0U;
  if (schema.dimension == 4U) {
    return proof.d5_policy == nullptr && proof.high_policy == nullptr
               ? WorldgenStatus::Valid
               : WorldgenStatus::UnexpectedProgressionProof;
  }
  if (schema.dimension == 5U) {
    if (proof.d5_policy == nullptr)
      return WorldgenStatus::MissingProgressionProof;
    if (proof.high_policy != nullptr)
      return WorldgenStatus::UnexpectedProgressionProof;
    progression::MandatoryAxisAdmission admission{};
    if (progression::admit_mandatory_axis_policy(*proof.d5_policy, admission) !=
        progression::MandatoryAxisStatus::Valid)
      return WorldgenStatus::ProgressionProofRejected;
    if (!axis_schema_compatible(schema, proof.d5_policy->successor_schema))
      return WorldgenStatus::ProgressionSchemaMismatch;
    policy_digest = admission.policy_digest;
    return WorldgenStatus::Valid;
  }
  if (proof.high_policy == nullptr)
    return WorldgenStatus::MissingProgressionProof;
  if (proof.d5_policy != nullptr)
    return WorldgenStatus::UnexpectedProgressionProof;
  high::HighDimensionAdmission admission{};
  if (high::admit_high_dimension_policy(*proof.high_policy, admission) !=
      high::HighDimensionStatus::Valid)
    return WorldgenStatus::ProgressionProofRejected;
  if (!axis_schema_compatible(schema, proof.high_policy->successor_schema))
    return WorldgenStatus::ProgressionSchemaMismatch;
  policy_digest = admission.policy_digest;
  return WorldgenStatus::Valid;
}

[[nodiscard]] WorldgenStatus
select_content(const Catalog &catalog, EntryCategory category,
               std::uint64_t selection, FixedText &identity,
               std::uint32_t &examined, std::uint64_t &work,
               const GenerationControl &control) noexcept {
  std::uint8_t count = 0U;
  for (std::size_t position = 0; position < catalog.entry_count; ++position) {
    const auto status = advance_work(control, 1U, work);
    if (status != WorldgenStatus::Valid)
      return status;
    ++examined;
    const auto entry_index = catalog.by_category_then_identity[position];
    if (entry_index >= catalog.entry_count)
      return WorldgenStatus::InvalidContentCatalog;
    if (catalog.entries[entry_index].category == category)
      ++count;
  }
  if (count == 0U)
    return WorldgenStatus::MissingContentIdentity;
  auto target = static_cast<std::uint8_t>(selection % count);
  for (std::size_t position = 0; position < catalog.entry_count; ++position) {
    const auto status = advance_work(control, 1U, work);
    if (status != WorldgenStatus::Valid)
      return status;
    ++examined;
    const auto entry_index = catalog.by_category_then_identity[position];
    if (entry_index >= catalog.entry_count)
      return WorldgenStatus::InvalidContentCatalog;
    const auto &entry = catalog.entries[entry_index];
    if (entry.category != category)
      continue;
    if (target-- == 0U) {
      identity = entry.id;
      return WorldgenStatus::Valid;
    }
  }
  return WorldgenStatus::MissingContentIdentity;
}

[[nodiscard]] WorldgenStatus
exact_content(const Catalog &catalog, EntryCategory category,
              std::string_view id, FixedText &identity, std::uint32_t &examined,
              std::uint64_t &work, const GenerationControl &control) noexcept {
  const auto status = advance_work(control, 1U, work);
  if (status != WorldgenStatus::Valid)
    return status;
  ++examined;
  const auto *entry = content::catalog::find(catalog, category, id);
  if (entry == nullptr)
    return WorldgenStatus::MissingContentIdentity;
  identity = entry->id;
  return WorldgenStatus::Valid;
}

[[nodiscard]] WorldgenStatus
build_placements(WorldCandidate &candidate, const Catalog &catalog,
                 const GenerationControl &control) noexcept {
  const auto node_at = [&candidate](std::size_t position) noexcept {
    return candidate
        .nodes[std::min<std::size_t>(position, candidate.node_count - 1U)]
        .id;
  };
  struct Spec final {
    PlacementKind kind;
    EntryCategory category;
    std::size_t node;
    std::string_view exact;
    std::uint64_t salt;
  };
  const std::array<Spec, kRequiredPlacementCount> specs{{
      {PlacementKind::Fountain, EntryCategory::Anchor, 0U, "anchor.garden-gate",
       1U},
      {PlacementKind::Shelter, EntryCategory::ClimateZone, 1U,
       "zone.fountain-ring", 2U},
      {PlacementKind::AlliedChampion, EntryCategory::Champion, 1U,
       "champion.pathfinder", 3U},
      {PlacementKind::GhostNest,
       EntryCategory::Ghost,
       candidate.node_count / 2U,
       {},
       4U},
      {PlacementKind::BossArena,
       EntryCategory::Boss,
       candidate.node_count - 2U,
       {},
       5U},
      {PlacementKind::QuestObjective,
       EntryCategory::Quest,
       candidate.node_count - 1U,
       {},
       6U},
      {PlacementKind::WeatherZone,
       EntryCategory::Weather,
       candidate.node_count / 2U,
       {},
       7U},
  }};
  candidate.placement_count = static_cast<std::uint8_t>(specs.size());
  for (std::size_t index = 0; index < specs.size(); ++index) {
    const auto &spec = specs[index];
    auto &placement = candidate.placements[index];
    placement.kind = spec.kind;
    placement.node_id = node_at(spec.node);
    placement.expected_category = spec.category;
    WorldgenStatus status{};
    if (!spec.exact.empty()) {
      status = exact_content(catalog, spec.category, spec.exact,
                             placement.content_id,
                             candidate.generation_work.content_records_examined,
                             candidate.generation_work.work_units, control);
    } else {
      status = select_content(
          catalog, spec.category,
          derive(candidate.content_domain_seed, spec.salt,
                 static_cast<std::uint64_t>(candidate.schema.dimension)),
          placement.content_id,
          candidate.generation_work.content_records_examined,
          candidate.generation_work.work_units, control);
    }
    if (status != WorldgenStatus::Valid)
      return status;
  }
  return WorldgenStatus::Valid;
}

[[nodiscard]] EntryCategory expected_category(PlacementKind kind) noexcept {
  switch (kind) {
  case PlacementKind::Fountain:
    return EntryCategory::Anchor;
  case PlacementKind::Shelter:
    return EntryCategory::ClimateZone;
  case PlacementKind::AlliedChampion:
    return EntryCategory::Champion;
  case PlacementKind::GhostNest:
    return EntryCategory::Ghost;
  case PlacementKind::BossArena:
    return EntryCategory::Boss;
  case PlacementKind::QuestObjective:
    return EntryCategory::Quest;
  case PlacementKind::WeatherZone:
    return EntryCategory::Weather;
  case PlacementKind::Unknown:
    break;
  }
  return EntryCategory::Unknown;
}

[[nodiscard]] WorldgenStatus
validate_placements(const WorldCandidate &candidate, const Catalog &catalog,
                    std::uint64_t &work,
                    const GenerationControl &control) noexcept {
  std::array<bool, kRequiredPlacementCount + 1U> seen{};
  for (std::size_t index = 0; index < candidate.placement_count; ++index) {
    const auto status = advance_work(control, 1U, work);
    if (status != WorldgenStatus::Valid)
      return status;
    const auto &placement = candidate.placements[index];
    const auto kind_index = static_cast<std::size_t>(placement.kind);
    if (kind_index == 0U || kind_index >= seen.size() || seen[kind_index] ||
        placement.expected_category != expected_category(placement.kind) ||
        content::catalog::find(catalog, placement.expected_category,
                               placement.content_id.view()) == nullptr) {
      return WorldgenStatus::InvalidPlacement;
    }
    seen[kind_index] = true;
    const auto node = std::lower_bound(
        candidate.nodes.begin(), candidate.nodes.begin() + candidate.node_count,
        placement.node_id, [](const TopologyNode &left, std::uint64_t id) {
          return left.id < id;
        });
    if (node == candidate.nodes.begin() + candidate.node_count ||
        node->id != placement.node_id)
      return WorldgenStatus::InvalidPlacement;
  }
  for (std::size_t index = 1U; index < seen.size(); ++index) {
    if (!seen[index])
      return WorldgenStatus::InvalidPlacement;
  }
  if (candidate.placements[0].kind != PlacementKind::Fountain ||
      candidate.placements[0].node_id != candidate.start_node_id ||
      candidate.placements[1].kind != PlacementKind::Shelter ||
      candidate.placements[5].kind != PlacementKind::QuestObjective ||
      candidate.placements[5].node_id != candidate.objective_node_id ||
      candidate.placements[4].kind != PlacementKind::BossArena ||
      candidate.placements[4].node_id == candidate.start_node_id)
    return WorldgenStatus::InvalidPlacement;
  return WorldgenStatus::Valid;
}

[[nodiscard]] WorldgenStatus
validate_candidate_shape(const WorldCandidate &candidate) noexcept {
  if (candidate.version != kWorldCandidateVersion)
    return WorldgenStatus::UnsupportedVersion;
  if (validate_axis_schema(candidate.schema) != SchemaStatus::Valid)
    return WorldgenStatus::InvalidSchema;
  if (candidate.world_seed == 0U)
    return WorldgenStatus::MissingSeed;
  const auto expected_nodes =
      static_cast<std::uint16_t>(candidate.schema.dimension + 1U);
  const auto expected_edges =
      static_cast<std::uint16_t>(candidate.schema.dimension);
  if (candidate.budget.maximum_nodes < expected_nodes ||
      candidate.budget.maximum_nodes > kMaximumCandidateNodes ||
      candidate.budget.maximum_edges < expected_edges ||
      candidate.budget.maximum_edges > kMaximumCandidateEdges ||
      candidate.budget.maximum_placements < kRequiredPlacementCount ||
      candidate.budget.maximum_placements > kMaximumPlacements ||
      candidate.node_count != expected_nodes ||
      candidate.edge_count != expected_edges ||
      candidate.placement_count != kRequiredPlacementCount)
    return WorldgenStatus::InvalidBudget;
  if (candidate.mandatory_axis_mask !=
      active_axis_mask(candidate.schema.dimension))
    return WorldgenStatus::MandatoryAxisAblationFailed;
  if (candidate.start_node_id == 0U || candidate.objective_node_id == 0U ||
      candidate.content_head == 0U || candidate.topology_domain_seed == 0U ||
      candidate.content_domain_seed == 0U)
    return WorldgenStatus::InvalidBudget;
  for (std::size_t index = candidate.node_count; index < candidate.nodes.size();
       ++index) {
    if (!zeroed(candidate.nodes[index]))
      return WorldgenStatus::DirtyInactiveRecord;
  }
  for (std::size_t index = candidate.edge_count; index < candidate.edges.size();
       ++index) {
    if (!zeroed(candidate.edges[index]))
      return WorldgenStatus::DirtyInactiveRecord;
  }
  for (std::size_t index = candidate.placement_count;
       index < candidate.placements.size(); ++index) {
    if (!zeroed(candidate.placements[index]))
      return WorldgenStatus::DirtyInactiveRecord;
  }
  for (std::size_t index = 1U; index < candidate.node_count; ++index) {
    if (candidate.nodes[index - 1U].id >= candidate.nodes[index].id)
      return WorldgenStatus::UnstableRecordOrder;
  }
  for (std::size_t index = 1U; index < candidate.edge_count; ++index) {
    if (candidate.edges[index - 1U].id >= candidate.edges[index].id)
      return WorldgenStatus::UnstableRecordOrder;
  }
  return WorldgenStatus::Valid;
}

[[nodiscard]] WorldgenStatus
validate_topology(const WorldCandidate &candidate, WorldAdmission &admission,
                  std::uint64_t &work,
                  const GenerationControl &control) noexcept {
  SparseTopology topology(candidate.schema);
  for (std::size_t index = 0; index < candidate.node_count; ++index) {
    auto status = advance_work(control, 1U, work);
    if (status != WorldgenStatus::Valid)
      return status;
    if (topology.add_node(candidate.nodes[index]) != TopologyStatus::Valid)
      return WorldgenStatus::TopologyRejected;
  }
  std::uint16_t observed_axis_mask = 0U;
  for (std::size_t index = 0; index < candidate.edge_count; ++index) {
    auto status = advance_work(control, 1U, work);
    if (status != WorldgenStatus::Valid)
      return status;
    const auto &edge = candidate.edges[index];
    // V1's canonical chain makes reachability and every edge's bridge status
    // directly auditable in O(N+E), without rebuilding D ablated graphs.
    if (edge.endpoint_a != candidate.nodes[index].id ||
        edge.endpoint_b != candidate.nodes[index + 1U].id)
      return WorldgenStatus::TopologyRejected;
    const auto *left = topology.find_node(edge.endpoint_a);
    const auto *right = topology.find_node(edge.endpoint_b);
    std::uint8_t axis = 0U;
    std::int8_t sign = 0;
    if (left == nullptr || right == nullptr ||
        validate_ordinary_adjacency(candidate.schema, left->coordinate,
                                    right->coordinate, axis,
                                    sign) != TopologyStatus::Valid ||
        sign != 1 || (observed_axis_mask & (UINT16_C(1) << axis)) != 0U)
      return WorldgenStatus::TopologyRejected;
    observed_axis_mask =
        static_cast<std::uint16_t>(observed_axis_mask | (UINT16_C(1) << axis));
  }
  if (candidate.start_node_id != candidate.nodes[0].id ||
      candidate.objective_node_id !=
          candidate.nodes[candidate.node_count - 1U].id)
    return WorldgenStatus::ObjectiveUnreachable;
  if (observed_axis_mask != candidate.mandatory_axis_mask)
    return WorldgenStatus::MandatoryAxisAblationFailed;
  // A connected chain has one unique bridge per edge. There are D edges and
  // every active axis occurs exactly once, so ablating any axis removes that
  // axis's bridge and makes the final node unreachable.
  admission.reachable_nodes = candidate.node_count;
  admission.examined_adjacencies =
      static_cast<std::uint32_t>(candidate.edge_count) * 2U;
  admission.axis_ablation_proofs = candidate.schema.dimension;
  const auto metric_work = static_cast<std::uint64_t>(candidate.node_count) +
                           admission.examined_adjacencies;
  const auto status = advance_work(control, metric_work, work);
  if (status != WorldgenStatus::Valid)
    return status;
  return WorldgenStatus::Valid;
}

} // namespace

bool encode_world_candidate(const WorldCandidate &candidate,
                            WorldCanonicalBytes &output) noexcept {
  output = {};
  if (candidate.node_count > candidate.nodes.size() ||
      candidate.edge_count > candidate.edges.size() ||
      candidate.placement_count > candidate.placements.size())
    return false;
  ByteWriter writer(output);
  writer.u32(candidate.version);
  schema_bytes(writer, candidate.schema);
  writer.u64(candidate.world_seed);
  writer.u64(candidate.topology_domain_seed);
  writer.u64(candidate.content_domain_seed);
  writer.u64(candidate.content_head);
  writer.u64(candidate.progression_policy_digest);
  writer.u16(candidate.budget.maximum_nodes);
  writer.u16(candidate.budget.maximum_edges);
  writer.u8(candidate.budget.maximum_placements);
  writer.u64(candidate.budget.maximum_work_units);
  writer.u64(candidate.start_node_id);
  writer.u64(candidate.objective_node_id);
  writer.u16(candidate.mandatory_axis_mask);
  writer.u16(candidate.node_count);
  for (std::size_t index = 0; index < candidate.node_count; ++index) {
    writer.u64(candidate.nodes[index].id);
    coordinate_bytes(writer, candidate.nodes[index].coordinate);
  }
  writer.u16(candidate.edge_count);
  for (std::size_t index = 0; index < candidate.edge_count; ++index) {
    writer.u64(candidate.edges[index].id);
    writer.u64(candidate.edges[index].endpoint_a);
    writer.u64(candidate.edges[index].endpoint_b);
  }
  writer.u8(candidate.placement_count);
  for (std::size_t index = 0; index < candidate.placement_count; ++index) {
    writer.u8(static_cast<std::uint8_t>(candidate.placements[index].kind));
    writer.u64(candidate.placements[index].node_id);
    writer.u8(static_cast<std::uint8_t>(
        candidate.placements[index].expected_category));
    writer.text(candidate.placements[index].content_id);
  }
  writer.u64(candidate.generation_work.work_units);
  writer.u32(candidate.generation_work.random_draws);
  writer.u32(candidate.generation_work.content_records_examined);
  writer.u16(candidate.generation_work.node_candidates);
  writer.u16(candidate.generation_work.edge_candidates);
  writer.u16(candidate.generation_work.topology_operations);
  writer.u64(0U);
  if (!writer.valid()) {
    output = {};
    return false;
  }
  return true;
}

std::uint64_t
compute_world_candidate_digest(const WorldCandidate &candidate) noexcept {
  WorldCanonicalBytes bytes{};
  if (!encode_world_candidate(candidate, bytes))
    return 0U;
  return digest_bytes(bytes);
}

WorldgenStatus generate_world_candidate(
    const WorldGenerationRequest &request, const Catalog &catalog,
    const ProgressionProof &progression, WorldCandidate &output,
    const GenerationControl &control) noexcept {
  if (request.version != kWorldCandidateVersion)
    return WorldgenStatus::UnsupportedVersion;
  if (validate_axis_schema(request.schema) != SchemaStatus::Valid)
    return WorldgenStatus::InvalidSchema;
  if (request.world_seed == 0U)
    return WorldgenStatus::MissingSeed;
  const auto required_nodes =
      static_cast<std::uint16_t>(request.schema.dimension + 1U);
  const auto required_edges =
      static_cast<std::uint16_t>(request.schema.dimension);
  if (request.budget.maximum_nodes < required_nodes ||
      request.budget.maximum_nodes > kMaximumCandidateNodes ||
      request.budget.maximum_edges < required_edges ||
      request.budget.maximum_edges > kMaximumCandidateEdges ||
      request.budget.maximum_placements < kRequiredPlacementCount ||
      request.budget.maximum_placements > kMaximumPlacements)
    return WorldgenStatus::InvalidBudget;
  if (is_cancelled(control))
    return WorldgenStatus::Cancelled;

  WorldCandidate candidate{};
  candidate.schema = request.schema;
  candidate.world_seed = request.world_seed;
  candidate.budget = request.budget;
  auto status = content_head(catalog, candidate.content_head);
  if (status != WorldgenStatus::Valid)
    return status;
  status = validate_progression(request.schema, progression,
                                candidate.progression_policy_digest);
  if (status != WorldgenStatus::Valid)
    return status;
  candidate.topology_domain_seed =
      derive(request.world_seed, kTopologyDomain, request.schema.schema_digest);
  candidate.content_domain_seed =
      derive(request.world_seed, kContentDomain, candidate.content_head);

  std::array<std::uint8_t, kAxisCapacity> axis_order{};
  for (std::uint8_t axis = 0U; axis < request.schema.dimension; ++axis)
    axis_order[axis] = axis;
  auto random = candidate.topology_domain_seed;
  for (std::size_t count = request.schema.dimension; count > 1U; --count) {
    const auto work_status =
        advance_work(control, 1U, candidate.generation_work.work_units);
    if (work_status != WorldgenStatus::Valid)
      return work_status;
    random = mix(random + count);
    ++candidate.generation_work.random_draws;
    const auto selected = static_cast<std::size_t>(random % count);
    std::swap(axis_order[count - 1U], axis_order[selected]);
  }

  std::array<std::int64_t, kAxisCapacity> axes{};
  for (std::size_t axis = 0; axis < request.schema.dimension; ++axis) {
    const auto bounds = request.schema.bounds[axis];
    if (bounds.minimum == std::numeric_limits<std::int64_t>::max() ||
        bounds.maximum <= bounds.minimum)
      return WorldgenStatus::CoordinateRangeTooSmall;
    axes[axis] =
        bounds.minimum <= 0 && bounds.maximum >= 1 ? 0 : bounds.minimum;
  }
  const auto node_base =
      (derive(candidate.topology_domain_seed, kNodeDomain,
              request.schema.world_id) &
       UINT64_C(0x7fffffffffff0000)) |
      (static_cast<std::uint64_t>(request.schema.dimension) << 8U);
  const auto edge_base =
      (derive(candidate.topology_domain_seed, kEdgeDomain,
              request.schema.topology_epoch) &
       UINT64_C(0x7fffffffffff0000)) |
      (static_cast<std::uint64_t>(request.schema.dimension) << 8U);
  candidate.node_count = required_nodes;
  candidate.edge_count = required_edges;
  candidate.mandatory_axis_mask = active_axis_mask(request.schema.dimension);
  for (std::size_t index = 0; index < candidate.node_count; ++index) {
    auto work_status =
        advance_work(control, 1U, candidate.generation_work.work_units);
    if (work_status != WorldgenStatus::Valid)
      return work_status;
    CoordinateStatus coordinate_status{};
    candidate.nodes[index] = {
        node_base + index + 1U,
        make_coordinate(request.schema, axes, coordinate_status),
    };
    ++candidate.generation_work.node_candidates;
    if (coordinate_status != CoordinateStatus::Valid)
      return WorldgenStatus::TopologyRejected;
    if (index < request.schema.dimension) {
      const auto axis = axis_order[index];
      ++axes[axis];
    }
  }
  candidate.start_node_id = candidate.nodes[0].id;
  candidate.objective_node_id = candidate.nodes[candidate.node_count - 1U].id;
  for (std::size_t index = 0; index < candidate.edge_count; ++index) {
    auto work_status =
        advance_work(control, 1U, candidate.generation_work.work_units);
    if (work_status != WorldgenStatus::Valid)
      return work_status;
    candidate.edges[index] = {edge_base + index + 1U, candidate.nodes[index].id,
                              candidate.nodes[index + 1U].id};
    ++candidate.generation_work.edge_candidates;
  }
  status = build_placements(candidate, catalog, control);
  if (status != WorldgenStatus::Valid)
    return status;
  candidate.generation_work.topology_operations =
      static_cast<std::uint16_t>(candidate.node_count + candidate.edge_count);
  if (candidate.budget.maximum_work_units != 0U &&
      candidate.generation_work.work_units >
          candidate.budget.maximum_work_units)
    return WorldgenStatus::DeadlineExceeded;
  candidate.candidate_digest = compute_world_candidate_digest(candidate);
  if (candidate.candidate_digest == 0U)
    return WorldgenStatus::CanonicalEncodingOverflow;
  WorldAdmission admission{};
  status = admit_world_candidate(candidate, catalog, progression, admission,
                                 control);
  if (status != WorldgenStatus::Valid)
    return status;
  output = candidate;
  return WorldgenStatus::Valid;
}

WorldgenStatus
admit_world_candidate(const WorldCandidate &candidate, const Catalog &catalog,
                      const ProgressionProof &progression,
                      WorldAdmission &output,
                      const GenerationControl &control) noexcept {
  auto status = validate_candidate_shape(candidate);
  if (status != WorldgenStatus::Valid)
    return status;
  if (is_cancelled(control))
    return WorldgenStatus::Cancelled;
  WorldAdmission admission{};
  admission.version = kWorldAdmissionVersion;
  // Enforce the stricter of the serialized candidate budget and this call's
  // local deadline. A caller may stop earlier, but cannot weaken the receipt.
  GenerationControl effective_control = control;
  if (candidate.budget.maximum_work_units != 0U &&
      (effective_control.maximum_work_units == 0U ||
       candidate.budget.maximum_work_units <
           effective_control.maximum_work_units)) {
    effective_control.maximum_work_units = candidate.budget.maximum_work_units;
  }
  std::uint64_t content_digest = 0U;
  status = content_head(catalog, content_digest);
  if (status != WorldgenStatus::Valid ||
      content_digest != candidate.content_head)
    return WorldgenStatus::InvalidContentCatalog;
  std::uint64_t policy_digest = 0U;
  status = validate_progression(candidate.schema, progression, policy_digest);
  if (status != WorldgenStatus::Valid)
    return status;
  if (policy_digest != candidate.progression_policy_digest)
    return WorldgenStatus::ProgressionProofRejected;
  status = validate_placements(
      candidate, catalog, admission.validation_work_units, effective_control);
  if (status != WorldgenStatus::Valid)
    return status;
  status = validate_topology(
      candidate, admission, admission.validation_work_units, effective_control);
  if (status != WorldgenStatus::Valid)
    return status;
  if (candidate.budget.maximum_work_units != 0U &&
      admission.validation_work_units > candidate.budget.maximum_work_units)
    return WorldgenStatus::DeadlineExceeded;
  if (!encode_world_candidate(candidate, admission.canonical_candidate))
    return WorldgenStatus::CanonicalEncodingOverflow;
  const auto digest = digest_bytes(admission.canonical_candidate);
  if (digest == 0U || digest != candidate.candidate_digest)
    return WorldgenStatus::CandidateDigestMismatch;
  admission.candidate_digest = digest;
  admission.content_head = candidate.content_head;
  admission.progression_policy_digest = candidate.progression_policy_digest;
  admission.mandatory_axis_mask = candidate.mandatory_axis_mask;
  admission.node_count = candidate.node_count;
  admission.edge_count = candidate.edge_count;
  admission.logical_resident_bytes = static_cast<std::uint32_t>(
      candidate.node_count *
          (sizeof(std::uint64_t) +
           sizeof(std::int64_t) * candidate.schema.dimension) +
      candidate.edge_count * sizeof(OrdinaryEdge) +
      candidate.placement_count *
          (sizeof(PlacementKind) + sizeof(std::uint64_t) +
           sizeof(EntryCategory) + sizeof(FixedText)));
  admission.evidence_head =
      digest_bytes(admission.canonical_candidate, kEvidenceDomain);
  output = admission;
  return WorldgenStatus::Valid;
}

bool world_admission_matches(const WorldAdmission &admission,
                             const WorldCandidate &candidate,
                             const Catalog &catalog,
                             const ProgressionProof &progression) noexcept {
  WorldAdmission recomputed{};
  return admit_world_candidate(candidate, catalog, progression, recomputed) ==
             WorldgenStatus::Valid &&
         recomputed == admission;
}

} // namespace latticewake::universe::worldgen
