#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::universe::worldgen::high_dimensions::v1 {
namespace {

namespace policy_ns = universe::progression::high_dimensions;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kPlaneDomain = UINT64_C(0x4844572d504c4e31);
constexpr std::uint64_t kNodeDomain = UINT64_C(0x4844572d4e4f4431);
constexpr std::uint64_t kEdgeDomain = UINT64_C(0x4844572d45444731);
constexpr std::uint64_t kSeamDomain = UINT64_C(0x4844572d53454d31);
constexpr std::uint64_t kHabitatDomain = UINT64_C(0x4844572d48414231);
constexpr std::uint64_t kResourceDomain = UINT64_C(0x4844572d52455331);
constexpr std::uint64_t kEventDomain = UINT64_C(0x4844572d45565431);
constexpr std::uint64_t kBoundaryDomain = UINT64_C(0x4844572d424e4431);
constexpr std::uint64_t kEvidenceDomain = UINT64_C(0x4844572d45564931);
constexpr std::uint16_t kProjectionRequired =
    AxisProjectionCoordinateLabelV1 | AxisProjectionRouteRibbonV1 |
    AxisProjectionPortalPreviewV1 | AxisProjectionLowFidelityTableV1;

void hash_u8(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}
void hash_u16(std::uint64_t &hash, std::uint16_t value) noexcept {
  hash_u8(hash, static_cast<std::uint8_t>(value));
  hash_u8(hash, static_cast<std::uint8_t>(value >> 8U));
}
void hash_u32(std::uint64_t &hash, std::uint32_t value) noexcept {
  for (unsigned shift = 0; shift < 32U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_u64(std::uint64_t &hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_i64(std::uint64_t &hash, std::int64_t value) noexcept {
  hash_u64(hash, static_cast<std::uint64_t>(value));
}

[[nodiscard]] std::uint64_t mix(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

[[nodiscard]] std::uint64_t derive(std::uint64_t seed, std::uint64_t domain,
                                   std::uint64_t context) noexcept {
  auto result = mix(seed ^ mix(domain) ^ mix(context));
  return result == 0U ? mix(domain + context + 1U) : result;
}

[[nodiscard]] constexpr std::uint16_t active_axis_mask(
    std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT16_C(1) << dimension) - 1U);
}

[[nodiscard]] std::uint64_t plane_identity(std::uint64_t schema_digest,
                                           std::uint8_t axis_a,
                                           std::uint8_t axis_b) noexcept {
  const auto pair = static_cast<std::uint64_t>(axis_a) << 8U | axis_b;
  return derive(schema_digest, kPlaneDomain, pair);
}

void hash_schema(std::uint64_t &hash, const AxisSchema &schema) noexcept {
  hash_u8(hash, schema.dimension);
  hash_u64(hash, schema.universe_id);
  hash_u64(hash, schema.world_id);
  hash_u64(hash, schema.topology_epoch);
  hash_u64(hash, schema.spatial_unit_id);
  hash_u64(hash, schema.reference_frame_id);
  for (const auto id : schema.axis_ids) hash_u64(hash, id);
  for (const auto bounds : schema.bounds) {
    hash_i64(hash, bounds.minimum);
    hash_i64(hash, bounds.maximum);
  }
  hash_u64(hash, schema.schema_digest);
}

void hash_key(std::uint64_t &hash, const GenerationKeyV1 &key) noexcept {
  hash_u32(hash, key.version);
  hash_u64(hash, key.universe_seed);
  hash_u64(hash, key.universe_identity);
  hash_u64(hash, key.world_identity);
  hash_u64(hash, key.world_ordinal);
  hash_u64(hash, key.generator_identity);
  hash_u32(hash, key.generator_version);
  hash_u8(hash, key.dimension);
  hash_u64(hash, key.axis_schema_digest);
  hash_u64(hash, key.topology_epoch);
  for (const auto cell : key.chunk.minimum_cell) hash_i64(hash, cell);
  hash_u64(hash, key.law_head);
  hash_u64(hash, key.content_head);
  hash_u64(hash, key.habitat_catalog_head);
  hash_u64(hash, key.resource_catalog_head);
  hash_u64(hash, key.event_catalog_head);
  hash_u32(hash, key.accepted_candidate_index);
}

[[nodiscard]] bool checked_add(std::int64_t value, std::int64_t delta,
                               std::int64_t &output) noexcept {
  if ((delta > 0 && value > std::numeric_limits<std::int64_t>::max() - delta) ||
      (delta < 0 && value < std::numeric_limits<std::int64_t>::min() - delta))
    return false;
  output = value + delta;
  return true;
}

[[nodiscard]] bool checked_add_u64(std::uint64_t value, std::uint64_t delta,
                                   std::uint64_t &output) noexcept {
  if (value > std::numeric_limits<std::uint64_t>::max() - delta) return false;
  output = value + delta;
  return true;
}

[[nodiscard]] bool cancelled(const GenerationControlV1 &control,
                             std::uint64_t work) noexcept {
  return (control.cancel_requested != nullptr &&
          control.cancel_requested->load(std::memory_order_relaxed)) ||
         (control.cancel_after_work_units != 0U &&
          work >= control.cancel_after_work_units);
}

[[nodiscard]] SubstrateStatusV1 advance_work(
    const GenerationControlV1 &control, std::uint64_t maximum,
    std::uint64_t amount, std::uint64_t &work) noexcept {
  if (cancelled(control, work)) return SubstrateStatusV1::Cancelled;
  if (amount > std::numeric_limits<std::uint64_t>::max() - work)
    return SubstrateStatusV1::ArithmeticOverflow;
  work += amount;
  if (maximum != 0U && work > maximum)
    return SubstrateStatusV1::WorkBudgetExceeded;
  if (cancelled(control, work)) return SubstrateStatusV1::Cancelled;
  return SubstrateStatusV1::Valid;
}

template <typename T, std::size_t N>
[[nodiscard]] bool inactive_zero(const std::array<T, N> &records,
                                 std::size_t active) noexcept {
  for (std::size_t index = active; index < N; ++index) {
    if (!(records[index] == T{})) return false;
  }
  return true;
}

[[nodiscard]] const SparseNodeV1 *find_node(const SparseChunkV1 &chunk,
                                            std::uint64_t identity) noexcept {
  const auto begin = chunk.nodes.begin();
  const auto end = begin + chunk.node_count;
  const auto found = std::lower_bound(
      begin, end, identity,
      [](const SparseNodeV1 &node, std::uint64_t id) { return node.identity < id; });
  return found != end && found->identity == identity ? &*found : nullptr;
}

[[nodiscard]] const AxialEdgeV1 *find_edge(const SparseChunkV1 &chunk,
                                          std::uint64_t identity) noexcept {
  const auto begin = chunk.edges.begin();
  const auto end = begin + chunk.edge_count;
  const auto found = std::lower_bound(
      begin, end, identity,
      [](const AxialEdgeV1 &edge, std::uint64_t id) { return edge.identity < id; });
  return found != end && found->identity == identity ? &*found : nullptr;
}

[[nodiscard]] const PlaneSeamV1 *find_seam(const SparseChunkV1 &chunk,
                                           std::uint64_t identity) noexcept {
  const auto begin = chunk.seams.begin();
  const auto end = begin + chunk.seam_count;
  const auto found = std::lower_bound(
      begin, end, identity,
      [](const PlaneSeamV1 &seam, std::uint64_t id) { return seam.identity < id; });
  return found != end && found->identity == identity ? &*found : nullptr;
}

[[nodiscard]] bool key_matches_manifest(
    const HighDimensionWorldManifestV1 &manifest,
    const GenerationKeyV1 &key) noexcept {
  return key.version == 1U && key.universe_seed != 0U &&
         key.universe_identity == manifest.session_entry_schema.universe_id &&
         key.world_identity != 0U &&
         key.generator_identity == manifest.generator_identity &&
         key.generator_version == manifest.generator_version &&
         key.dimension == manifest.dimension &&
         key.axis_schema_digest == manifest.session_entry_schema.schema_digest &&
         key.topology_epoch == manifest.session_entry_schema.topology_epoch &&
         key.law_head == manifest.laws.law_head &&
         key.content_head == manifest.laws.content_head &&
         key.habitat_catalog_head == manifest.catalogs.habitat_catalog_head &&
         key.resource_catalog_head == manifest.catalogs.resource_catalog_head &&
         key.event_catalog_head == manifest.catalogs.event_catalog_head;
}

[[nodiscard]] SubstrateStatusV1 chunk_address_status(
    const HighDimensionWorldManifestV1 &manifest,
    const ChunkAddressV1 &address) noexcept {
  for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis) {
    const auto minimum = address.minimum_cell[axis];
    std::int64_t maximum = 0;
    if (!checked_add(minimum, kChunkCellSpanV1 - 1, maximum))
      return SubstrateStatusV1::ArithmeticOverflow;
    const auto bounds = manifest.axes[axis].session_bounds;
    if (minimum < bounds.minimum || maximum > bounds.maximum)
      return SubstrateStatusV1::InvalidChunkAddress;
    // Canonical chunk origins form one non-overlapping grid rooted at the
    // policy schema's lower bound. Overlapping shifted addresses are invalid.
    const auto offset = static_cast<std::uint64_t>(minimum) -
                        static_cast<std::uint64_t>(bounds.minimum);
    if (offset % static_cast<std::uint64_t>(kChunkCellSpanV1) != 0U)
      return SubstrateStatusV1::InvalidChunkAddress;
  }
  for (std::size_t axis = manifest.dimension; axis < kAxisCapacity; ++axis) {
    if (address.minimum_cell[axis] != 0)
      return SubstrateStatusV1::InvalidGenerationKey;
  }
  return SubstrateStatusV1::Valid;
}

[[nodiscard]] bool witness_address_for_index(
    const HighDimensionWorldManifestV1 &manifest, std::uint64_t index,
    std::array<std::int64_t, kAxisCapacity> &address) noexcept {
  address = {};
  auto remaining = index;
  for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis) {
    const auto bounds = manifest.axes[axis].session_bounds;
    const auto difference = static_cast<std::uint64_t>(bounds.maximum) -
                            static_cast<std::uint64_t>(bounds.minimum);
    if (difference == std::numeric_limits<std::uint64_t>::max()) return false;
    const auto count = (difference + 1U) /
                       static_cast<std::uint64_t>(kChunkCellSpanV1);
    if (count == 0U) return false;
    const auto digit = remaining % count;
    remaining /= count;
    if (digit > static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max() /
                    kChunkCellSpanV1))
      return false;
    const auto delta = static_cast<std::int64_t>(digit) * kChunkCellSpanV1;
    if (!checked_add(bounds.minimum, delta, address[axis])) return false;
  }
  return remaining == 0U;
}

[[nodiscard]] bool plane_index_for_address(
    const HighDimensionWorldManifestV1 &manifest,
    const ChunkAddressV1 &address, std::uint64_t &plane_index) noexcept {
  if (manifest.plane_count == 0U) return false;
  const auto modulus = static_cast<std::uint64_t>(manifest.plane_count);
  std::uint64_t result = 0U;
  std::uint64_t multiplier = 1U;
  for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis) {
    const auto bounds = manifest.axes[axis].session_bounds;
    const auto difference = static_cast<std::uint64_t>(bounds.maximum) -
                            static_cast<std::uint64_t>(bounds.minimum);
    if (difference == std::numeric_limits<std::uint64_t>::max()) return false;
    const auto count = (difference + 1U) /
                       static_cast<std::uint64_t>(kChunkCellSpanV1);
    if (count == 0U) return false;
    const auto offset = static_cast<std::uint64_t>(address.minimum_cell[axis]) -
                        static_cast<std::uint64_t>(bounds.minimum);
    const auto digit = offset /
                       static_cast<std::uint64_t>(kChunkCellSpanV1);
    result = (result + (digit % modulus) * multiplier) % modulus;
    multiplier = (multiplier * (count % modulus)) % modulus;
  }
  plane_index = result;
  return true;
}

[[nodiscard]] std::uint8_t seam_pair_count(std::uint8_t dimension) noexcept {
  switch (dimension) {
  case 6U:
  case 7U:
  case 8U:
    return 2U;
  case 9U:
    return 3U;
  case 10U:
  case 11U:
    return 4U;
  case 12U:
    return 6U;
  default:
    return 0U;
  }
}

struct SeamPairSpec final {
  std::uint8_t axis_a = 0;
  std::uint8_t axis_b = 0;
  std::uint8_t cutset = 0;
};

[[nodiscard]] SeamPairSpec seam_pair_spec(std::uint8_t dimension,
                                          std::uint8_t index) noexcept {
  if ((dimension == 6U || dimension == 7U) && index == 1U)
    return {1U, 2U, static_cast<std::uint8_t>(dimension == 7U ? 2U : 0U)};
  const auto axis_a = static_cast<std::uint8_t>(index * 2U);
  return {axis_a, static_cast<std::uint8_t>(axis_a + 1U),
          static_cast<std::uint8_t>(dimension == 11U ? index % 2U + 1U
                                      : dimension == 7U ? 1U
                                                       : 0U)};
}

[[nodiscard]] bool same_non_plane_coordinates(
    const SparseNodeV1 &source, const SparseNodeV1 &destination,
    std::uint8_t dimension, std::uint8_t axis_a,
    std::uint8_t axis_b) noexcept {
  for (std::uint8_t axis = 0; axis < dimension; ++axis) {
    if (axis != axis_a && axis != axis_b &&
        source.cell[axis] != destination.cell[axis])
      return false;
  }
  return true;
}

[[nodiscard]] bool seam_maps(const PlaneSeamV1 &seam,
                             const SparseNodeV1 &source,
                             const SparseNodeV1 &destination,
                             std::uint8_t dimension) noexcept {
  if (!same_non_plane_coordinates(source, destination, dimension, seam.axis_a,
                                  seam.axis_b))
    return false;
  std::int64_t mapped_a = 0;
  std::int64_t mapped_b = 0;
  if (seam.quarter_turn == 1) {
    if (source.cell[seam.axis_b] == std::numeric_limits<std::int64_t>::min())
      return false;
    if (!checked_add(-source.cell[seam.axis_b], seam.translation_a, mapped_a) ||
        !checked_add(source.cell[seam.axis_a], seam.translation_b, mapped_b))
      return false;
  } else if (seam.quarter_turn == -1) {
    if (source.cell[seam.axis_a] == std::numeric_limits<std::int64_t>::min())
      return false;
    if (!checked_add(source.cell[seam.axis_b], seam.translation_a, mapped_a) ||
        !checked_add(-source.cell[seam.axis_a], seam.translation_b, mapped_b))
      return false;
  } else {
    return false;
  }
  return mapped_a == destination.cell[seam.axis_a] &&
         mapped_b == destination.cell[seam.axis_b];
}

[[nodiscard]] bool node_reference_valid(const SparseChunkV1 &chunk,
                                        std::uint64_t id) noexcept {
  return find_node(chunk, id) != nullptr;
}

struct ReachabilityResult final {
  bool objective_reached = false;
  std::uint16_t visited = 0;
  std::uint32_t examined_transitions = 0;
};

[[nodiscard]] ReachabilityResult reachable_without_axis(
    const SparseChunkV1 &chunk, std::uint64_t start, std::uint64_t objective,
    std::uint8_t removed_axis) noexcept {
  ReachabilityResult result{};
  std::array<std::uint64_t, kMaximumChunkNodesV1> queue{};
  std::array<bool, kMaximumChunkNodesV1> seen{};
  const auto start_node = find_node(chunk, start);
  if (start_node == nullptr) return result;
  const auto start_index = static_cast<std::size_t>(start_node - chunk.nodes.data());
  seen[start_index] = true;
  std::size_t head = 0U;
  std::size_t tail = 0U;
  queue[tail++] = start;
  while (head < tail) {
    const auto current = queue[head++];
    ++result.visited;
    if (current == objective) {
      result.objective_reached = true;
      return result;
    }
    for (std::size_t index = 0; index < chunk.edge_count; ++index) {
      ++result.examined_transitions;
      const auto &edge = chunk.edges[index];
      if (removed_axis < chunk.key.dimension && edge.axis == removed_axis)
        continue;
      std::uint64_t next = 0U;
      if (edge.endpoint_a == current) next = edge.endpoint_b;
      if (edge.endpoint_b == current) next = edge.endpoint_a;
      if (next == 0U) continue;
      const auto node = find_node(chunk, next);
      if (node == nullptr) continue;
      const auto node_index = static_cast<std::size_t>(node - chunk.nodes.data());
      if (!seen[node_index]) {
        seen[node_index] = true;
        queue[tail++] = next;
      }
    }
    for (std::size_t index = 0; index < chunk.seam_count; ++index) {
      ++result.examined_transitions;
      const auto &seam = chunk.seams[index];
      if (removed_axis < chunk.key.dimension &&
          (seam.axis_a == removed_axis || seam.axis_b == removed_axis))
        continue;
      if (seam.source_node_identity != current) continue;
      const auto node = find_node(chunk, seam.destination_node_identity);
      if (node == nullptr) continue;
      const auto node_index = static_cast<std::size_t>(node - chunk.nodes.data());
      if (!seen[node_index]) {
        seen[node_index] = true;
        queue[tail++] = node->identity;
      }
    }
  }
  return result;
}

[[nodiscard]] bool sorted_unique_nodes(const SparseChunkV1 &chunk) noexcept {
  for (std::size_t index = 0; index < chunk.node_count; ++index) {
    if (chunk.nodes[index].identity == 0U ||
        (index > 0U && chunk.nodes[index - 1U].identity >=
                           chunk.nodes[index].identity))
      return false;
  }
  return true;
}
template <typename T, std::size_t N>
[[nodiscard]] bool sorted_unique_id(const std::array<T, N> &records,
                                    std::size_t count) noexcept {
  for (std::size_t index = 0; index < count; ++index) {
    if (records[index].identity == 0U ||
        (index > 0U && records[index - 1U].identity >= records[index].identity))
      return false;
  }
  return true;
}

[[nodiscard]] bool topology_identity_alias(const SparseChunkV1 &chunk) noexcept {
  for (std::size_t left = 0; left < chunk.node_count; ++left) {
    for (std::size_t right = left + 1U; right < chunk.node_count; ++right)
      if (chunk.nodes[left].identity == chunk.nodes[right].identity) return true;
    for (std::size_t right = 0; right < chunk.edge_count; ++right)
      if (chunk.nodes[left].identity == chunk.edges[right].identity) return true;
    for (std::size_t right = 0; right < chunk.seam_count; ++right)
      if (chunk.nodes[left].identity == chunk.seams[right].identity) return true;
  }
  for (std::size_t left = 0; left < chunk.edge_count; ++left) {
    for (std::size_t right = left + 1U; right < chunk.edge_count; ++right)
      if (chunk.edges[left].identity == chunk.edges[right].identity) return true;
    for (std::size_t right = 0; right < chunk.seam_count; ++right)
      if (chunk.edges[left].identity == chunk.seams[right].identity) return true;
  }
  for (std::size_t left = 0; left < chunk.seam_count; ++left)
    for (std::size_t right = left + 1U; right < chunk.seam_count; ++right)
      if (chunk.seams[left].identity == chunk.seams[right].identity) return true;
  return false;
}

} // namespace

std::uint64_t compute_manifest_digest(
    const HighDimensionWorldManifestV1 &manifest) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u32(hash, manifest.version);
  hash_u8(hash, manifest.dimension);
  hash_schema(hash, manifest.session_entry_schema);
  hash_u8(hash, static_cast<std::uint8_t>(manifest.mechanic));
  hash_u16(hash, manifest.required_objective_axis_mask);
  hash_u8(hash, manifest.axis_count);
  for (const auto &axis : manifest.axes) {
    hash_u8(hash, axis.index);
    hash_u64(hash, axis.identity);
    hash_u8(hash, static_cast<std::uint8_t>(axis.purpose));
    hash_i64(hash, axis.session_bounds.minimum);
    hash_i64(hash, axis.session_bounds.maximum);
    hash_i64(hash, axis.session_spawn_coordinate);
    hash_i64(hash, axis.minimum_strategic_delta_cells);
    hash_u16(hash, axis.projection_relevance);
    hash_u16(hash, axis.objective_dependency_bit);
    hash_u32(hash, axis.canonical_bytes_per_node);
    hash_u32(hash, axis.generation_work_units_per_node);
  }
  hash_u8(hash, manifest.plane_count);
  for (const auto &plane : manifest.planes) {
    hash_u64(hash, plane.identity);
    hash_u8(hash, plane.axis_a);
    hash_u8(hash, plane.axis_b);
    hash_u8(hash, plane.queryable ? 1U : 0U);
    hash_u8(hash, plane.traversal_eligible ? 1U : 0U);
    hash_u32(hash, plane.canonical_bytes);
    hash_u32(hash, plane.query_work_units);
    for (const auto cell : plane.witness_chunk_minimum_cell) hash_i64(hash, cell);
  }
  hash_u32(hash, manifest.laws.version);
  hash_u64(hash, manifest.laws.universe_head);
  hash_u64(hash, manifest.laws.topology_head);
  hash_u64(hash, manifest.laws.law_head);
  hash_u64(hash, manifest.laws.content_head);
  hash_u64(hash, manifest.laws.time_law_generation);
  hash_u64(hash, manifest.laws.causality_law_generation);
  hash_u64(hash, manifest.laws.boundary_law_generation);
  hash_u64(hash, manifest.laws.matter_law_generation);
  hash_u64(hash, manifest.laws.canonical_tick_unit_identity);
  hash_i64(hash, manifest.laws.ordinary_corridor_delta_cells);
  hash_u8(hash, static_cast<std::uint8_t>(
                    manifest.laws.seam_rotation_quarter_turns));
  hash_u32(hash, manifest.laws.maximum_risk_basis_points);
  hash_u64(hash, manifest.laws.minimum_transit_ticks);
  hash_u64(hash, manifest.laws.minimum_cooldown_ticks);
  hash_u8(hash, manifest.laws.axes_are_spatial_only ? 1U : 0U);
  hash_u8(hash, manifest.laws.seam_non_plane_coordinates_are_preserved ? 1U
                                                                       : 0U);
  hash_u8(hash, manifest.laws.causal_predecessor_must_not_be_later ? 1U : 0U);
  hash_u8(hash, manifest.laws.gpu_canonical_authority_forbidden ? 1U : 0U);
  hash_u32(hash, manifest.catalogs.version);
  hash_u64(hash, manifest.catalogs.habitat_catalog_head);
  hash_u64(hash, manifest.catalogs.resource_catalog_head);
  hash_u64(hash, manifest.catalogs.event_catalog_head);
  hash_u8(hash, manifest.catalogs.habitat_archetype_count);
  hash_u8(hash, manifest.catalogs.resource_archetype_count);
  hash_u8(hash, manifest.catalogs.event_archetype_count);
  for (const auto &habitat : manifest.catalogs.habitats) {
    hash_u64(hash, habitat.identity);
    hash_u8(hash, static_cast<std::uint8_t>(habitat.kind));
    hash_u16(hash, habitat.required_axis_mask);
    hash_u8(hash, habitat.safe_spawn_guarantee ? 1U : 0U);
    hash_u8(hash, habitat.survival_recovery_guarantee ? 1U : 0U);
    hash_u8(hash, habitat.projection_instrument_guarantee ? 1U : 0U);
    hash_u32(hash, habitat.canonical_bytes_per_placement);
    hash_u32(hash, habitat.generation_work_units);
  }
  for (const auto &resource : manifest.catalogs.resources) {
    hash_u64(hash, resource.identity);
    hash_u8(hash, static_cast<std::uint8_t>(resource.kind));
    hash_u64(hash, resource.unit_identity);
    hash_u32(hash, resource.minimum_yield);
    hash_u32(hash, resource.maximum_yield);
    hash_u64(hash, resource.minimum_renewal_ticks);
    hash_u64(hash, resource.maximum_renewal_ticks);
    hash_u8(hash, resource.reachable_from_spawn ? 1U : 0U);
    hash_u32(hash, resource.canonical_bytes_per_placement);
    hash_u32(hash, resource.generation_work_units);
  }
  for (const auto &event : manifest.catalogs.events) {
    hash_u64(hash, event.identity);
    hash_u8(hash, static_cast<std::uint8_t>(event.kind));
    hash_u8(hash, static_cast<std::uint8_t>(event.required_predecessor_kind));
    hash_u8(hash, event.predecessor_required ? 1U : 0U);
    hash_u8(hash, event.preview_required ? 1U : 0U);
    hash_u64(hash, event.minimum_tick_offset);
    hash_u64(hash, event.maximum_tick_offset);
    hash_u16(hash, event.affected_axis_mask);
    hash_u32(hash, event.canonical_bytes_per_anchor);
    hash_u32(hash, event.generation_work_units);
  }
  hash_i64(hash, manifest.streaming.chunk_cell_span);
  hash_u16(hash, manifest.streaming.maximum_nodes_per_transaction);
  hash_u16(hash, manifest.streaming.maximum_edges_per_transaction);
  hash_u16(hash, manifest.streaming.maximum_seams_per_transaction);
  hash_u32(hash, manifest.streaming.maximum_logical_resident_bytes);
  hash_u8(hash, manifest.streaming.publish_only_after_admission ? 1U : 0U);
  hash_u8(hash, manifest.streaming.cancellation_before_publish_is_atomic ? 1U : 0U);
  hash_u8(hash, manifest.streaming.cpu_reference_is_authoritative ? 1U : 0U);
  hash_u8(hash, manifest.streaming.lower_fidelity_projection_supported ? 1U : 0U);
  hash_u8(hash, manifest.streaming.addresses_are_generated_without_global_enumeration
                    ? 1U
                    : 0U);
  hash_u8(hash,
          manifest.streaming.generator_imposes_no_resident_chunk_collection_cap
              ? 1U
              : 0U);
  hash_u8(hash, manifest.streaming.fixed_width_address_overflow_is_rejected ? 1U
                                                                            : 0U);
  const auto &bridge = manifest.session_bridge;
  hash_u64(hash, bridge.predecessor_schema_digest);
  hash_u64(hash, bridge.successor_schema_digest);
  hash_u64(hash, bridge.policy_digest);
  hash_u64(hash, bridge.policy_evidence_head);
  hash_u64(hash, bridge.session_start_node_identity);
  hash_u64(hash, bridge.session_objective_node_identity);
  hash_u8(hash, bridge.added_axis_index);
  hash_u64(hash, bridge.added_axis_identity);
  hash_i64(hash, bridge.added_axis_spawn_coordinate);
  hash_i64(hash, bridge.added_axis_objective_coordinate);
  hash_u64(hash, manifest.generator_identity);
  hash_u32(hash, manifest.generator_version);
  return hash == 0U ? 1U : hash;
}

SubstrateStatusV1
validate_world_manifest(const HighDimensionWorldManifestV1 &manifest) noexcept {
  if (manifest.version != kManifestVersionV1)
    return SubstrateStatusV1::UnsupportedVersion;
  if (manifest.dimension < 6U || manifest.dimension > 12U)
    return SubstrateStatusV1::UnsupportedDimension;
  if (validate_axis_schema(manifest.session_entry_schema) != SchemaStatus::Valid ||
      manifest.session_entry_schema.dimension != manifest.dimension ||
      manifest.axis_count != manifest.dimension ||
      manifest.generator_identity != kGeneratorIdentityV1 ||
      manifest.generator_version != kGeneratorVersionV1)
    return SubstrateStatusV1::InvalidManifest;
  const auto active = active_axis_mask(manifest.dimension);
  if (manifest.required_objective_axis_mask != active)
    return SubstrateStatusV1::DecorativeAxis;
  for (std::uint8_t index = 0; index < manifest.dimension; ++index) {
    const auto &axis = manifest.axes[index];
    const auto expected_projection = static_cast<std::uint16_t>(
        kProjectionRequired |
        (index < 3U ? AxisProjectionDirectBasisV1 : AxisProjectionContourV1));
    if (axis.index != index ||
        axis.identity != manifest.session_entry_schema.axis_ids[index] ||
        axis.purpose != static_cast<AxisPurposeV1>(index + 1U) ||
        axis.session_bounds != manifest.session_entry_schema.bounds[index] ||
        axis.session_spawn_coordinate < axis.session_bounds.minimum ||
        axis.session_spawn_coordinate > axis.session_bounds.maximum ||
        axis.minimum_strategic_delta_cells != 1 ||
        axis.objective_dependency_bit != (UINT16_C(1) << index) ||
        (axis.projection_relevance & expected_projection) != expected_projection ||
        axis.canonical_bytes_per_node != 8U ||
        axis.generation_work_units_per_node == 0U ||
        axis_purpose_text(axis.purpose).empty())
      return SubstrateStatusV1::DecorativeAxis;
  }
  for (std::size_t index = manifest.dimension; index < manifest.axes.size();
       ++index) {
    if (!(manifest.axes[index] == AxisOperationalManifestV1{}))
      return SubstrateStatusV1::InvalidManifest;
  }
  const auto expected_planes = static_cast<std::uint8_t>(
      manifest.dimension * (manifest.dimension - 1U) / 2U);
  if (manifest.plane_count != expected_planes)
    return SubstrateStatusV1::InvalidPlaneCatalog;
  std::size_t plane_index = 0U;
  for (std::uint8_t a = 0; a < manifest.dimension; ++a) {
    for (std::uint8_t b = static_cast<std::uint8_t>(a + 1U);
         b < manifest.dimension; ++b, ++plane_index) {
      const auto &plane = manifest.planes[plane_index];
      std::array<std::int64_t, kAxisCapacity> expected_witness{};
      if (plane.identity != plane_identity(manifest.session_entry_schema.schema_digest,
                                           a, b) ||
          plane.axis_a != a || plane.axis_b != b || !plane.queryable ||
          !plane.traversal_eligible || plane.canonical_bytes != 116U ||
          plane.query_work_units == 0U ||
          !witness_address_for_index(manifest, plane_index, expected_witness) ||
          plane.witness_chunk_minimum_cell != expected_witness ||
          chunk_address_status(
              manifest, ChunkAddressV1{.minimum_cell = expected_witness}) !=
              SubstrateStatusV1::Valid)
        return SubstrateStatusV1::InvalidPlaneCatalog;
    }
  }
  if (!inactive_zero(manifest.planes, manifest.plane_count))
    return SubstrateStatusV1::InvalidPlaneCatalog;
  if (manifest.laws.version != 1U || manifest.laws.universe_head == 0U ||
      manifest.laws.topology_head == 0U || manifest.laws.law_head == 0U ||
      manifest.laws.content_head == 0U ||
      manifest.laws.time_law_generation == 0U ||
      manifest.laws.causality_law_generation == 0U ||
      manifest.laws.boundary_law_generation == 0U ||
      manifest.laws.matter_law_generation == 0U ||
      manifest.laws.canonical_tick_unit_identity == 0U ||
      manifest.laws.ordinary_corridor_delta_cells != 1 ||
      manifest.laws.seam_rotation_quarter_turns != 1 ||
      manifest.laws.maximum_risk_basis_points != 10000U ||
      manifest.laws.minimum_transit_ticks != 1U ||
      manifest.laws.minimum_cooldown_ticks != 1U ||
      !manifest.laws.axes_are_spatial_only ||
      !manifest.laws.seam_non_plane_coordinates_are_preserved ||
      !manifest.laws.causal_predecessor_must_not_be_later ||
      !manifest.laws.gpu_canonical_authority_forbidden ||
      manifest.catalogs.version != 1U ||
      manifest.catalogs.habitat_catalog_head == 0U ||
      manifest.catalogs.resource_catalog_head == 0U ||
      manifest.catalogs.event_catalog_head == 0U ||
      manifest.catalogs.habitat_archetype_count != 3U ||
      manifest.catalogs.resource_archetype_count != 3U ||
      manifest.catalogs.event_archetype_count != 4U)
    return SubstrateStatusV1::InvalidManifest;
  for (std::uint8_t index = 0; index < 3U; ++index) {
    const auto &habitat = manifest.catalogs.habitats[index];
    const auto &resource = manifest.catalogs.resources[index];
    if (habitat.identity != derive(manifest.catalogs.habitat_catalog_head,
                                   kHabitatDomain, index) ||
        habitat.kind != static_cast<HabitatKindV1>(index + 1U) ||
        habitat.required_axis_mask != active ||
        habitat.safe_spawn_guarantee != (index == 0U) ||
        habitat.survival_recovery_guarantee != (index == 1U) ||
        habitat.projection_instrument_guarantee != (index == 2U) ||
        habitat.canonical_bytes_per_placement != 24U ||
        habitat.generation_work_units == 0U ||
        resource.identity != derive(manifest.catalogs.resource_catalog_head,
                                    kResourceDomain, index) ||
        resource.kind != static_cast<ResourceKindV1>(index + 1U) ||
        resource.unit_identity !=
            derive(manifest.catalogs.resource_catalog_head, UINT64_C(0x554e4954),
                   index) ||
        resource.minimum_yield !=
            static_cast<std::uint32_t>(12U + index * 4U) ||
        resource.maximum_yield !=
            static_cast<std::uint32_t>(20U + index * 4U) ||
        resource.minimum_renewal_ticks !=
            static_cast<std::uint64_t>(32U + index * 8U) ||
        resource.maximum_renewal_ticks !=
            static_cast<std::uint64_t>(48U + index * 8U) ||
        !resource.reachable_from_spawn ||
        resource.canonical_bytes_per_placement != 32U ||
        resource.generation_work_units == 0U)
      return SubstrateStatusV1::InvalidManifest;
  }
  for (std::uint8_t index = 0; index < 4U; ++index) {
    const auto &event = manifest.catalogs.events[index];
    const auto predecessor_expected = index == 1U || index == 3U;
    const auto predecessor_kind =
        index == 1U ? EventKindV1::PreviewWindow
                    : index == 3U ? EventKindV1::RecoveryWindow
                                  : EventKindV1::PreviewWindow;
    const auto affected = index == 3U
                              ? active
                              : static_cast<std::uint16_t>(UINT16_C(1) << index);
    if (event.identity != derive(manifest.catalogs.event_catalog_head,
                                 kEventDomain, index) ||
        event.kind != static_cast<EventKindV1>(index + 1U) ||
        event.required_predecessor_kind != predecessor_kind ||
        event.predecessor_required != predecessor_expected ||
        !event.preview_required ||
        event.minimum_tick_offset != static_cast<std::uint64_t>(index) * 8U ||
        event.maximum_tick_offset != event.minimum_tick_offset + 7U ||
        event.affected_axis_mask != affected ||
        event.canonical_bytes_per_anchor != 40U ||
        event.generation_work_units == 0U)
      return SubstrateStatusV1::InvalidManifest;
  }
  if (!(manifest.streaming == StreamingContractV1{}))
    return SubstrateStatusV1::InvalidManifest;
  const auto &bridge = manifest.session_bridge;
  if (bridge.predecessor_schema_digest == 0U ||
      bridge.successor_schema_digest != manifest.session_entry_schema.schema_digest ||
      bridge.policy_digest == 0U || bridge.policy_evidence_head == 0U ||
      bridge.session_start_node_identity == 0U ||
      bridge.session_objective_node_identity == 0U ||
      bridge.added_axis_index != manifest.dimension - 1U ||
      bridge.added_axis_identity !=
          manifest.session_entry_schema.axis_ids[bridge.added_axis_index] ||
      bridge.added_axis_spawn_coordinate !=
          manifest.axes[bridge.added_axis_index].session_spawn_coordinate ||
      bridge.added_axis_objective_coordinate ==
          bridge.added_axis_spawn_coordinate)
    return SubstrateStatusV1::InvalidManifest;
  if (manifest.manifest_digest == 0U ||
      manifest.manifest_digest != compute_manifest_digest(manifest))
    return SubstrateStatusV1::DigestMismatch;
  return SubstrateStatusV1::Valid;
}

SubstrateStatusV1 admit_world_manifest(
    const policy_ns::HighDimensionPolicy &policy,
    const policy_ns::HighDimensionAdmission &admission,
    HighDimensionWorldManifestV1 &output) noexcept {
  policy_ns::HighDimensionAdmission checked{};
  if (policy_ns::admit_high_dimension_policy(policy, checked) !=
      policy_ns::HighDimensionStatus::Valid)
    return SubstrateStatusV1::InvalidPolicy;
  if (!policy_ns::high_dimension_admission_matches(admission, policy) ||
      admission != checked)
    return SubstrateStatusV1::InvalidAdmission;
  HighDimensionWorldManifestV1 candidate{};
  candidate.dimension = policy.successor_schema.dimension;
  candidate.session_entry_schema = policy.successor_schema;
  candidate.mechanic = policy.mechanic;
  candidate.required_objective_axis_mask = active_axis_mask(candidate.dimension);
  candidate.axis_count = candidate.dimension;
  const auto start = std::lower_bound(
      policy.nodes.begin(), policy.nodes.begin() + policy.node_count,
      policy.start_node_id, [](const policy_ns::HighDimensionNode &node,
                               std::uint64_t id) { return node.id < id; });
  if (start == policy.nodes.begin() + policy.node_count ||
      start->id != policy.start_node_id)
    return SubstrateStatusV1::InvalidPolicy;
  for (std::uint8_t index = 0; index < candidate.dimension; ++index) {
    candidate.axes[index] = {
        .index = index,
        .identity = policy.successor_schema.axis_ids[index],
        .purpose = static_cast<AxisPurposeV1>(index + 1U),
        .session_bounds = policy.successor_schema.bounds[index],
        .session_spawn_coordinate = start->coordinate.axes[index],
        .minimum_strategic_delta_cells = 1,
        .projection_relevance = static_cast<std::uint16_t>(
            kProjectionRequired |
            (index < 3U ? AxisProjectionDirectBasisV1
                        : AxisProjectionContourV1)),
        .objective_dependency_bit = static_cast<std::uint16_t>(UINT16_C(1) << index),
        .canonical_bytes_per_node = 8U,
        .generation_work_units_per_node = 1U,
    };
  }
  std::size_t plane_index = 0U;
  for (std::uint8_t a = 0; a < candidate.dimension; ++a) {
    for (std::uint8_t b = static_cast<std::uint8_t>(a + 1U);
         b < candidate.dimension; ++b) {
      candidate.planes[plane_index++] = {
          .identity = plane_identity(policy.successor_schema.schema_digest, a, b),
          .axis_a = a,
          .axis_b = b,
          .queryable = true,
          .traversal_eligible = true,
      };
      if (!witness_address_for_index(candidate, plane_index - 1U,
                                     candidate.planes[plane_index - 1U]
                                         .witness_chunk_minimum_cell))
        return SubstrateStatusV1::InvalidPlaneCatalog;
    }
  }
  candidate.plane_count = static_cast<std::uint8_t>(plane_index);
  candidate.laws = {
      .universe_head = policy.heads.universe_head,
      .topology_head = policy.heads.topology_head,
      .law_head = policy.heads.law_head,
      .content_head = policy.heads.content_head,
      .time_law_generation = derive(policy.heads.law_head, 1U, candidate.dimension),
      .causality_law_generation = derive(policy.heads.law_head, 2U, candidate.dimension),
      .boundary_law_generation = derive(policy.heads.law_head, 3U, candidate.dimension),
      .matter_law_generation = derive(policy.heads.law_head, 4U, candidate.dimension),
      .canonical_tick_unit_identity =
          derive(policy.heads.law_head, UINT64_C(0x5449434b),
                 candidate.dimension),
  };
  candidate.catalogs = {
      .habitat_catalog_head = derive(policy.heads.content_head, kHabitatDomain,
                                     candidate.dimension),
      .resource_catalog_head = derive(policy.heads.content_head, kResourceDomain,
                                      candidate.dimension),
      .event_catalog_head = derive(policy.heads.content_head, kEventDomain,
                                   candidate.dimension),
  };
  for (std::uint8_t index = 0; index < 3U; ++index) {
    candidate.catalogs.habitats[index] = {
        .identity = derive(candidate.catalogs.habitat_catalog_head,
                           kHabitatDomain, index),
        .kind = static_cast<HabitatKindV1>(index + 1U),
        .required_axis_mask = candidate.required_objective_axis_mask,
        .safe_spawn_guarantee = index == 0U,
        .survival_recovery_guarantee = index == 1U,
        .projection_instrument_guarantee = index == 2U,
    };
    candidate.catalogs.resources[index] = {
        .identity = derive(candidate.catalogs.resource_catalog_head,
                           kResourceDomain, index),
        .kind = static_cast<ResourceKindV1>(index + 1U),
        .unit_identity = derive(candidate.catalogs.resource_catalog_head,
                                UINT64_C(0x554e4954), index),
        .minimum_yield = static_cast<std::uint32_t>(12U + index * 4U),
        .maximum_yield = static_cast<std::uint32_t>(20U + index * 4U),
        .minimum_renewal_ticks = static_cast<std::uint64_t>(32U + index * 8U),
        .maximum_renewal_ticks = static_cast<std::uint64_t>(48U + index * 8U),
        .reachable_from_spawn = true,
    };
  }
  for (std::uint8_t index = 0; index < 4U; ++index) {
    candidate.catalogs.events[index] = {
        .identity = derive(candidate.catalogs.event_catalog_head, kEventDomain,
                           index),
        .kind = static_cast<EventKindV1>(index + 1U),
        .required_predecessor_kind =
            index == 1U ? EventKindV1::PreviewWindow
                        : index == 3U ? EventKindV1::RecoveryWindow
                                      : EventKindV1::PreviewWindow,
        .predecessor_required = index == 1U || index == 3U,
        .preview_required = true,
        .minimum_tick_offset = static_cast<std::uint64_t>(index) * 8U,
        .maximum_tick_offset = static_cast<std::uint64_t>(index) * 8U + 7U,
        .affected_axis_mask =
            index == 3U
                ? candidate.required_objective_axis_mask
                : static_cast<std::uint16_t>(UINT16_C(1) << index),
    };
  }
  candidate.session_bridge = {
      .predecessor_schema_digest = policy.predecessor_schema.schema_digest,
      .successor_schema_digest = policy.successor_schema.schema_digest,
      .policy_digest = admission.policy_digest,
      .policy_evidence_head = admission.evidence_head,
      .session_start_node_identity = policy.start_node_id,
      .session_objective_node_identity = policy.objective_node_id,
      .added_axis_index = policy.added_axis.axis_index,
      .added_axis_identity = policy.added_axis.axis_id,
      .added_axis_spawn_coordinate = policy.added_axis.spawn_coordinate,
      .added_axis_objective_coordinate = policy.added_axis.objective_coordinate,
  };
  candidate.manifest_digest = compute_manifest_digest(candidate);
  const auto status = validate_world_manifest(candidate);
  if (status != SubstrateStatusV1::Valid) return status;
  output = candidate;
  return SubstrateStatusV1::Valid;
}

std::uint64_t
compute_generation_key_digest(const GenerationKeyV1 &key) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_key(hash, key);
  return hash == 0U ? 1U : hash;
}

SubstrateStatusV1 plane_witness_address(
    const HighDimensionWorldManifestV1 &manifest,
    std::uint64_t requested_plane_identity, ChunkAddressV1 &output) noexcept {
  const auto status = validate_world_manifest(manifest);
  if (status != SubstrateStatusV1::Valid) return status;
  for (std::size_t index = 0; index < manifest.plane_count; ++index) {
    const auto &plane = manifest.planes[index];
    if (plane.identity != requested_plane_identity) continue;
    if (!plane.traversal_eligible)
      return SubstrateStatusV1::InvalidPlaneCatalog;
    output.minimum_cell = plane.witness_chunk_minimum_cell;
    return SubstrateStatusV1::Valid;
  }
  return SubstrateStatusV1::InvalidPlaneCatalog;
}

SubstrateStatusV1 required_plane_for_address(
    const HighDimensionWorldManifestV1 &manifest,
    const ChunkAddressV1 &address, std::uint64_t &plane_identity_output) noexcept {
  const auto status = validate_world_manifest(manifest);
  if (status != SubstrateStatusV1::Valid) return status;
  const auto address_status = chunk_address_status(manifest, address);
  if (address_status != SubstrateStatusV1::Valid) return address_status;
  std::uint64_t index = 0U;
  if (!plane_index_for_address(manifest, address, index) ||
      index >= manifest.plane_count)
    return SubstrateStatusV1::InvalidPlaneCatalog;
  plane_identity_output = manifest.planes[index].identity;
  return SubstrateStatusV1::Valid;
}

std::uint64_t compute_chunk_digest(const SparseChunkV1 &chunk) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u32(hash, chunk.version);
  hash_u64(hash, chunk.manifest_digest);
  hash_key(hash, chunk.key);
  hash_u64(hash, chunk.key_digest);
  hash_u16(hash, chunk.node_count);
  for (const auto &node : chunk.nodes) {
    hash_u64(hash, node.identity);
    for (const auto cell : node.cell) hash_i64(hash, cell);
    hash_u16(hash, node.axial_adjacency_mask);
  }
  hash_u16(hash, chunk.edge_count);
  for (const auto &edge : chunk.edges) {
    hash_u64(hash, edge.identity);
    hash_u64(hash, edge.endpoint_a);
    hash_u64(hash, edge.endpoint_b);
    hash_u8(hash, edge.axis);
    hash_u8(hash, static_cast<std::uint8_t>(edge.sign_from_a));
    hash_u32(hash, edge.traversal_cost);
  }
  hash_u16(hash, chunk.seam_count);
  for (const auto &seam : chunk.seams) {
    hash_u64(hash, seam.identity);
    hash_u64(hash, seam.inverse_identity);
    hash_u64(hash, seam.source_node_identity);
    hash_u64(hash, seam.destination_node_identity);
    hash_u64(hash, seam.plane_identity);
    hash_u8(hash, seam.axis_a);
    hash_u8(hash, seam.axis_b);
    hash_u8(hash, static_cast<std::uint8_t>(seam.quarter_turn));
    hash_i64(hash, seam.translation_a);
    hash_i64(hash, seam.translation_b);
    hash_u64(hash, seam.energy_cost);
    hash_u64(hash, seam.transit_ticks);
    hash_u64(hash, seam.cooldown_ticks);
    hash_u32(hash, seam.risk_basis_points);
    hash_u64(hash, seam.allowed_actor_mask);
    hash_u8(hash, static_cast<std::uint8_t>(seam.occupancy_policy));
    hash_u8(hash, static_cast<std::uint8_t>(seam.ai_affordance));
    hash_u64(hash, seam.preview_schema_id);
    hash_u64(hash, seam.preview_lifetime_ticks);
    hash_u8(hash, seam.cutset_id);
  }
  hash_u8(hash, chunk.habitat_count);
  for (const auto &placement : chunk.habitats) {
    hash_u64(hash, placement.identity);
    hash_u8(hash, static_cast<std::uint8_t>(placement.kind));
    hash_u64(hash, placement.node_identity);
    hash_u16(hash, placement.supported_axis_mask);
    hash_u32(hash, placement.resident_bytes);
  }
  hash_u8(hash, chunk.resource_count);
  for (const auto &placement : chunk.resources) {
    hash_u64(hash, placement.identity);
    hash_u8(hash, static_cast<std::uint8_t>(placement.kind));
    hash_u64(hash, placement.node_identity);
    hash_u32(hash, placement.bounded_yield);
    hash_u64(hash, placement.renewal_ticks);
    hash_u32(hash, placement.resident_bytes);
  }
  hash_u8(hash, chunk.event_count);
  for (const auto &event : chunk.events) {
    hash_u64(hash, event.identity);
    hash_u8(hash, static_cast<std::uint8_t>(event.kind));
    hash_u64(hash, event.node_identity);
    hash_u64(hash, event.earliest_tick_offset);
    hash_u64(hash, event.predecessor_identity);
    hash_u16(hash, event.affected_axis_mask);
    hash_u32(hash, event.resident_bytes);
  }
  hash_u64(hash, chunk.solvability.spawn_node_identity);
  hash_u64(hash, chunk.solvability.objective_node_identity);
  hash_u8(hash, chunk.solvability.step_count);
  for (const auto id : chunk.solvability.edge_identities) hash_u64(hash, id);
  hash_u16(hash, chunk.solvability.touched_axis_mask);
  hash_u16(hash, chunk.solvability.objective_dependency_mask);
  hash_u64(hash, chunk.solvability.total_traversal_cost);
  hash_u64(hash, chunk.plane_realization.plane_identity);
  hash_u64(hash, chunk.plane_realization.forward_seam_identity);
  hash_u64(hash, chunk.plane_realization.inverse_seam_identity);
  for (const auto cell : chunk.plane_realization.chunk_minimum_cell)
    hash_i64(hash, cell);
  hash_u64(hash, chunk.chunk_ownership_digest);
  hash_u64(hash, chunk.generation_work_units);
  hash_u32(hash, chunk.logical_resident_bytes);
  return hash == 0U ? 1U : hash;
}

SubstrateStatusV1 generate_chunk(
    const HighDimensionWorldManifestV1 &manifest,
    const ChunkRequestV1 &request, SparseChunkV1 &output,
    const GenerationControlV1 &control) noexcept {
  const auto manifest_status = validate_world_manifest(manifest);
  if (manifest_status != SubstrateStatusV1::Valid) return manifest_status;
  if (request.version != kChunkVersionV1)
    return SubstrateStatusV1::UnsupportedVersion;
  if (!key_matches_manifest(manifest, request.key))
    return SubstrateStatusV1::StaleLawOrCatalog;
  const auto address_status = chunk_address_status(manifest, request.key.chunk);
  if (address_status != SubstrateStatusV1::Valid) return address_status;
  const auto pairs = seam_pair_count(manifest.dimension);
  const auto required_nodes = static_cast<std::uint16_t>(manifest.dimension + 1U);
  const auto required_edges = static_cast<std::uint16_t>(manifest.dimension);
  const auto required_seams = static_cast<std::uint16_t>(pairs * 2U);
  if (request.budget.maximum_nodes > kMaximumChunkNodesV1 ||
      request.budget.maximum_edges > kMaximumChunkEdgesV1 ||
      request.budget.maximum_seams > kMaximumChunkSeamsV1 ||
      request.budget.maximum_habitats > kMaximumHabitatPlacementsV1 ||
      request.budget.maximum_resources > kMaximumResourcePlacementsV1 ||
      request.budget.maximum_events > kMaximumEventAnchorsV1)
    return SubstrateStatusV1::CapacityExceeded;
  if (request.budget.maximum_nodes < required_nodes ||
      request.budget.maximum_edges < required_edges ||
      request.budget.maximum_seams < required_seams ||
      request.budget.maximum_habitats < kMaximumHabitatPlacementsV1 ||
      request.budget.maximum_resources < kMaximumResourcePlacementsV1 ||
      request.budget.maximum_events < kMaximumEventAnchorsV1 ||
      request.budget.maximum_work_units == 0U)
    return SubstrateStatusV1::InvalidBudget;

  SparseChunkV1 candidate{};
  candidate.manifest_digest = manifest.manifest_digest;
  candidate.key = request.key;
  candidate.key_digest = compute_generation_key_digest(request.key);
  std::uint64_t required_plane_index = 0U;
  if (!plane_index_for_address(manifest, request.key.chunk,
                               required_plane_index) ||
      required_plane_index >= manifest.plane_count)
    return SubstrateStatusV1::InvalidPlaneCatalog;
  const auto &required_plane = manifest.planes[required_plane_index];
  std::array<std::uint8_t, kAxisCapacity> axis_order{};
  axis_order[0] = required_plane.axis_a;
  axis_order[1] = required_plane.axis_b;
  if ((derive(candidate.key_digest, kNodeDomain, UINT64_C(0x41584953)) & 1U) !=
      0U)
    std::swap(axis_order[0], axis_order[1]);
  std::uint8_t order_count = 2U;
  for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis) {
    if (axis != required_plane.axis_a && axis != required_plane.axis_b)
      axis_order[order_count++] = axis;
  }
  for (std::uint8_t position = 2U; position + 1U < manifest.dimension;
       ++position) {
    const auto remaining = static_cast<std::uint8_t>(manifest.dimension - position);
    const auto selected = static_cast<std::uint8_t>(
        position + derive(candidate.key_digest, kNodeDomain,
                          UINT64_C(0x5045524d) + position) % remaining);
    std::swap(axis_order[position], axis_order[selected]);
  }
  std::array<std::uint64_t, kMaximumChunkNodesV1> stage_nodes{};
  std::array<std::uint64_t, kMaximumChunkEdgesV1> stage_edges{};
  std::array<std::uint32_t, kMaximumChunkEdgesV1> stage_costs{};
  std::uint64_t work = 0U;
  auto status = advance_work(control, request.budget.maximum_work_units, 1U, work);
  if (status != SubstrateStatusV1::Valid) return status;

  candidate.node_count = required_nodes;
  candidate.edge_count = required_edges;
  std::array<std::int64_t, kAxisCapacity> cell = request.key.chunk.minimum_cell;
  for (std::uint8_t stage = 0; stage <= manifest.dimension; ++stage) {
    status = advance_work(control, request.budget.maximum_work_units, 1U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto id = derive(candidate.key_digest, kNodeDomain, stage);
    stage_nodes[stage] = id;
    candidate.nodes[stage] = {.identity = id, .cell = cell};
    if (stage < manifest.dimension) {
      std::int64_t next = 0;
      const auto axis = axis_order[stage];
      if (!checked_add(cell[axis], 1, next))
        return SubstrateStatusV1::ArithmeticOverflow;
      cell[axis] = next;
    }
  }
  for (std::uint8_t stage = 0; stage < manifest.dimension; ++stage) {
    status = advance_work(control, request.budget.maximum_work_units, 1U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto axis = axis_order[stage];
    const auto id = derive(candidate.key_digest, kEdgeDomain, stage);
    const auto cost = static_cast<std::uint32_t>(
        1U + axis + derive(candidate.key_digest, kEdgeDomain,
                           UINT64_C(0x434f5354) + stage) % 5U);
    stage_edges[stage] = id;
    stage_costs[stage] = cost;
    candidate.edges[stage] = {
        .identity = id,
        .endpoint_a = stage_nodes[stage],
        .endpoint_b = stage_nodes[stage + 1U],
        .axis = axis,
        .sign_from_a = 1,
        .traversal_cost = cost,
    };
    candidate.nodes[stage].axial_adjacency_mask = static_cast<std::uint16_t>(
        candidate.nodes[stage].axial_adjacency_mask | (UINT16_C(1) << axis));
    candidate.nodes[stage + 1U].axial_adjacency_mask = static_cast<std::uint16_t>(
        candidate.nodes[stage + 1U].axial_adjacency_mask |
        (UINT16_C(1) << axis));
  }

  candidate.seam_count = required_seams;
  for (std::uint8_t pair = 0; pair < pairs; ++pair) {
    status = advance_work(control, request.budget.maximum_work_units, 2U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto spec = seam_pair_spec(manifest.dimension, pair);
    const auto *source = &candidate.nodes[spec.axis_a];
    const auto *destination = &candidate.nodes[spec.axis_b + 1U];
    const auto first_axis = axis_order[spec.axis_a];
    const auto second_axis = axis_order[spec.axis_b];
    const auto plane_axis_a = std::min(first_axis, second_axis);
    const auto plane_axis_b = std::max(first_axis, second_axis);
    const auto forward_id = derive(candidate.key_digest, kSeamDomain,
                                   static_cast<std::uint64_t>(pair) * 2U);
    const auto inverse_id = derive(candidate.key_digest, kSeamDomain,
                                   static_cast<std::uint64_t>(pair) * 2U + 1U);
    std::int64_t forward_ta = 0;
    std::int64_t forward_tb = 0;
    std::int64_t inverse_ta = 0;
    std::int64_t inverse_tb = 0;
    if (source->cell[plane_axis_a] == std::numeric_limits<std::int64_t>::min() ||
        source->cell[plane_axis_b] == std::numeric_limits<std::int64_t>::min() ||
        destination->cell[plane_axis_a] == std::numeric_limits<std::int64_t>::min() ||
        destination->cell[plane_axis_b] == std::numeric_limits<std::int64_t>::min() ||
        !checked_add(destination->cell[plane_axis_a], source->cell[plane_axis_b],
                     forward_ta) ||
        !checked_add(destination->cell[plane_axis_b], -source->cell[plane_axis_a],
                     forward_tb) ||
        !checked_add(source->cell[plane_axis_a], -destination->cell[plane_axis_b],
                     inverse_ta) ||
        !checked_add(source->cell[plane_axis_b], destination->cell[plane_axis_a],
                     inverse_tb))
      return SubstrateStatusV1::ArithmeticOverflow;
    const auto base_energy = static_cast<std::uint64_t>(
        4U + pair + derive(candidate.key_digest, kSeamDomain,
                           UINT64_C(0x454e4552) + pair) % 5U);
    const auto base_transit = static_cast<std::uint64_t>(
        2U + pair + derive(candidate.key_digest, kSeamDomain,
                           UINT64_C(0x54494d45) + pair) % 3U);
    const auto base_cooldown = static_cast<std::uint64_t>(
        3U + pair + derive(candidate.key_digest, kSeamDomain,
                           UINT64_C(0x434f4f4c) + pair) % 3U);
    const auto risk = static_cast<std::uint32_t>(
        800U + pair * 250U +
        derive(candidate.key_digest, kSeamDomain,
               UINT64_C(0x5249534b) + pair) % 500U);
    candidate.seams[pair * 2U] = {
        .identity = forward_id,
        .inverse_identity = inverse_id,
        .source_node_identity = source->identity,
        .destination_node_identity = destination->identity,
        .plane_identity = plane_identity(manifest.session_entry_schema.schema_digest,
                                         plane_axis_a, plane_axis_b),
        .axis_a = plane_axis_a,
        .axis_b = plane_axis_b,
        .quarter_turn = 1,
        .translation_a = forward_ta,
        .translation_b = forward_tb,
        .energy_cost = base_energy,
        .transit_ticks = base_transit,
        .cooldown_ticks = base_cooldown,
        .risk_basis_points = risk,
        .allowed_actor_mask = UINT64_C(0x3),
        .occupancy_policy = OccupancyPolicy::Reject,
        .ai_affordance = AiAffordance::PreviewAndUse,
        .preview_schema_id = manifest.session_entry_schema.schema_digest,
        .preview_lifetime_ticks = 8U + manifest.dimension,
        .cutset_id = spec.cutset,
    };
    candidate.seams[pair * 2U + 1U] = {
        .identity = inverse_id,
        .inverse_identity = forward_id,
        .source_node_identity = destination->identity,
        .destination_node_identity = source->identity,
        .plane_identity = plane_identity(manifest.session_entry_schema.schema_digest,
                                         plane_axis_a, plane_axis_b),
        .axis_a = plane_axis_a,
        .axis_b = plane_axis_b,
        .quarter_turn = -1,
        .translation_a = inverse_ta,
        .translation_b = inverse_tb,
        .energy_cost = base_energy,
        .transit_ticks = base_transit,
        .cooldown_ticks = base_cooldown,
        .risk_basis_points = risk,
        .allowed_actor_mask = UINT64_C(0x3),
        .occupancy_policy = OccupancyPolicy::Reject,
        .ai_affordance = AiAffordance::PreviewAndUse,
        .preview_schema_id = manifest.session_entry_schema.schema_digest,
        .preview_lifetime_ticks = 8U + manifest.dimension,
        .cutset_id = spec.cutset,
    };
    if (pair == 0U) {
      candidate.plane_realization = {
          .plane_identity = required_plane.identity,
          .forward_seam_identity = forward_id,
          .inverse_seam_identity = inverse_id,
          .chunk_minimum_cell = request.key.chunk.minimum_cell,
      };
    }
  }

  candidate.habitat_count = kMaximumHabitatPlacementsV1;
  candidate.resource_count = kMaximumResourcePlacementsV1;
  candidate.event_count = kMaximumEventAnchorsV1;
  for (std::uint8_t index = 0; index < kMaximumHabitatPlacementsV1; ++index) {
    // One declared unit each for the habitat and resource archetype.
    status = advance_work(control, request.budget.maximum_work_units, 2U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto interior_stage = static_cast<std::uint8_t>(
        1U + derive(candidate.key_digest, kHabitatDomain,
                    UINT64_C(0x53544147) + index) %
                 static_cast<std::uint64_t>(manifest.dimension - 1U));
    const std::array<std::uint8_t, 3U> stages{0U, interior_stage,
                                             manifest.dimension};
    candidate.habitats[index] = {
        .identity = derive(candidate.key_digest, kHabitatDomain, index),
        .kind = static_cast<HabitatKindV1>(index + 1U),
        .node_identity = stage_nodes[stages[index]],
        .supported_axis_mask = active_axis_mask(manifest.dimension),
    };
    candidate.resources[index] = {
        .identity = derive(candidate.key_digest, kResourceDomain, index),
        .kind = static_cast<ResourceKindV1>(index + 1U),
        .node_identity = stage_nodes[stages[index]],
        .bounded_yield = static_cast<std::uint32_t>(
            manifest.catalogs.resources[index].minimum_yield +
            derive(candidate.key_digest, kResourceDomain,
                   UINT64_C(0x5949454c) + index) %
                (static_cast<std::uint64_t>(
                     manifest.catalogs.resources[index].maximum_yield -
                     manifest.catalogs.resources[index].minimum_yield) +
                 1U)),
        .renewal_ticks =
            manifest.catalogs.resources[index].minimum_renewal_ticks +
            derive(candidate.key_digest, kResourceDomain,
                   UINT64_C(0x52454e45) + index) %
                (manifest.catalogs.resources[index].maximum_renewal_ticks -
                     manifest.catalogs.resources[index].minimum_renewal_ticks +
                 1U),
    };
  }
  std::array<std::uint64_t, kMaximumEventAnchorsV1> event_ids{};
  for (std::uint8_t index = 0; index < kMaximumEventAnchorsV1; ++index)
    event_ids[index] = derive(candidate.key_digest, kEventDomain, index);
  for (std::uint8_t index = 0; index < kMaximumEventAnchorsV1; ++index) {
    status = advance_work(control, request.budget.maximum_work_units, 1U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto event_stage =
        index == 0U
            ? 0U
            : index == 3U
                  ? manifest.dimension
                  : static_cast<std::uint8_t>(
                        1U + derive(candidate.key_digest, kEventDomain,
                                    UINT64_C(0x53544147) + index) %
                                 static_cast<std::uint64_t>(
                                     manifest.dimension - 1U));
    const auto &event_archetype = manifest.catalogs.events[index];
    candidate.events[index] = {
        .identity = event_ids[index],
        .kind = static_cast<EventKindV1>(index + 1U),
        .node_identity = stage_nodes[event_stage],
        .earliest_tick_offset =
            event_archetype.minimum_tick_offset +
            derive(candidate.key_digest, kEventDomain,
                   UINT64_C(0x5449434b) + index) %
                (event_archetype.maximum_tick_offset -
                     event_archetype.minimum_tick_offset +
                 1U),
        .predecessor_identity = index == 0U || index == 2U ? 0U
                                                          : event_ids[index - 1U],
        .affected_axis_mask =
            index == 3U ? active_axis_mask(manifest.dimension)
                        : static_cast<std::uint16_t>(UINT16_C(1)
                                                     << (index % manifest.dimension)),
    };
  }
  candidate.solvability.spawn_node_identity = stage_nodes[0];
  candidate.solvability.objective_node_identity = stage_nodes[manifest.dimension];
  candidate.solvability.step_count = manifest.dimension;
  candidate.solvability.touched_axis_mask = active_axis_mask(manifest.dimension);
  candidate.solvability.objective_dependency_mask =
      manifest.required_objective_axis_mask;
  for (std::uint8_t step = 0; step < manifest.dimension; ++step) {
    candidate.solvability.edge_identities[step] = stage_edges[step];
    std::uint64_t total = 0U;
    if (!checked_add_u64(candidate.solvability.total_traversal_cost,
                         stage_costs[step], total))
      return SubstrateStatusV1::ArithmeticOverflow;
    candidate.solvability.total_traversal_cost = total;
  }
  candidate.chunk_ownership_digest =
      derive(candidate.key_digest, kBoundaryDomain, manifest.dimension);

  std::sort(candidate.nodes.begin(), candidate.nodes.begin() + candidate.node_count,
            [](const SparseNodeV1 &left, const SparseNodeV1 &right) {
              return left.identity < right.identity;
            });
  std::sort(candidate.edges.begin(), candidate.edges.begin() + candidate.edge_count,
            [](const AxialEdgeV1 &left, const AxialEdgeV1 &right) {
              return left.identity < right.identity;
            });
  std::sort(candidate.seams.begin(), candidate.seams.begin() + candidate.seam_count,
            [](const PlaneSeamV1 &left, const PlaneSeamV1 &right) {
              return left.identity < right.identity;
            });
  std::sort(candidate.habitats.begin(),
            candidate.habitats.begin() + candidate.habitat_count,
            [](const HabitatPlacementV1 &left, const HabitatPlacementV1 &right) {
              return left.identity < right.identity;
            });
  std::sort(candidate.resources.begin(),
            candidate.resources.begin() + candidate.resource_count,
            [](const ResourcePlacementV1 &left, const ResourcePlacementV1 &right) {
              return left.identity < right.identity;
            });
  std::sort(candidate.events.begin(), candidate.events.begin() + candidate.event_count,
            [](const EventAnchorV1 &left, const EventAnchorV1 &right) {
              return left.identity < right.identity;
            });
  candidate.generation_work_units = work;
  candidate.logical_resident_bytes = static_cast<std::uint32_t>(
      candidate.node_count * (8U + manifest.dimension * 8U + 2U) +
      candidate.edge_count * 30U + candidate.seam_count * 114U +
      candidate.habitat_count * 24U + candidate.resource_count * 32U +
      candidate.event_count * 40U + 507U);
  if (candidate.logical_resident_bytes > kMaximumLogicalChunkBytesV1)
    return SubstrateStatusV1::CapacityExceeded;
  candidate.chunk_digest = compute_chunk_digest(candidate);
  ChunkAdmissionV1 admission{};
  status = admit_chunk(manifest, candidate, admission, control);
  if (status != SubstrateStatusV1::Valid) return status;
  output = candidate;
  return SubstrateStatusV1::Valid;
}

SubstrateStatusV1 admit_chunk(
    const HighDimensionWorldManifestV1 &manifest, const SparseChunkV1 &chunk,
    ChunkAdmissionV1 &output, const GenerationControlV1 &control) noexcept {
  const auto manifest_status = validate_world_manifest(manifest);
  if (manifest_status != SubstrateStatusV1::Valid) return manifest_status;
  if (chunk.version != kChunkVersionV1 ||
      chunk.manifest_digest != manifest.manifest_digest ||
      !key_matches_manifest(manifest, chunk.key) ||
      chunk.key_digest != compute_generation_key_digest(chunk.key))
    return SubstrateStatusV1::InvalidGenerationKey;
  const auto address_status = chunk_address_status(manifest, chunk.key.chunk);
  if (address_status != SubstrateStatusV1::Valid) return address_status;
  if (chunk.chunk_digest == 0U ||
      chunk.chunk_digest != compute_chunk_digest(chunk))
    return SubstrateStatusV1::DigestMismatch;
  const auto expected_pairs = seam_pair_count(manifest.dimension);
  if (chunk.node_count != manifest.dimension + 1U ||
      chunk.edge_count != manifest.dimension ||
      chunk.seam_count != expected_pairs * 2U ||
      chunk.habitat_count != kMaximumHabitatPlacementsV1 ||
      chunk.resource_count != kMaximumResourcePlacementsV1 ||
      chunk.event_count != kMaximumEventAnchorsV1 ||
      chunk.logical_resident_bytes > manifest.streaming.maximum_logical_resident_bytes)
    return SubstrateStatusV1::CapacityExceeded;
  if (!inactive_zero(chunk.nodes, chunk.node_count) ||
      !inactive_zero(chunk.edges, chunk.edge_count) ||
      !inactive_zero(chunk.seams, chunk.seam_count) ||
      !inactive_zero(chunk.habitats, chunk.habitat_count) ||
      !inactive_zero(chunk.resources, chunk.resource_count) ||
      !inactive_zero(chunk.events, chunk.event_count))
    return SubstrateStatusV1::InvalidTopology;
  if (topology_identity_alias(chunk)) return SubstrateStatusV1::IdentityAlias;
  if (!sorted_unique_nodes(chunk) ||
      !sorted_unique_id(chunk.edges, chunk.edge_count) ||
      !sorted_unique_id(chunk.seams, chunk.seam_count) ||
      !sorted_unique_id(chunk.habitats, chunk.habitat_count) ||
      !sorted_unique_id(chunk.resources, chunk.resource_count) ||
      !sorted_unique_id(chunk.events, chunk.event_count))
    return SubstrateStatusV1::UnstableRecordOrder;
  std::uint64_t work = 0U;
  for (std::size_t index = 0; index < chunk.node_count; ++index) {
    auto status = advance_work(control, 0U, 1U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto &node = chunk.nodes[index];
    for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis) {
      const auto minimum = chunk.key.chunk.minimum_cell[axis];
      std::int64_t maximum = 0;
      if (!checked_add(minimum, kChunkCellSpanV1 - 1, maximum))
        return SubstrateStatusV1::ArithmeticOverflow;
      if (node.cell[axis] < minimum || node.cell[axis] > maximum)
        return SubstrateStatusV1::InvalidTopology;
    }
    for (std::size_t axis = manifest.dimension; axis < kAxisCapacity; ++axis) {
      if (node.cell[axis] != 0) return SubstrateStatusV1::InvalidTopology;
    }
  }
  for (std::size_t index = 0; index < chunk.edge_count; ++index) {
    auto status = advance_work(control, 0U, 1U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto &edge = chunk.edges[index];
    const auto *left = find_node(chunk, edge.endpoint_a);
    const auto *right = find_node(chunk, edge.endpoint_b);
    if (left == nullptr || right == nullptr || left == right ||
        edge.axis >= manifest.dimension || edge.sign_from_a != 1 ||
        edge.traversal_cost == 0U)
      return SubstrateStatusV1::InvalidTopology;
    for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis) {
      const auto expected = axis == edge.axis ? 1 : 0;
      if (right->cell[axis] - left->cell[axis] !=
          expected * manifest.laws.ordinary_corridor_delta_cells)
        return SubstrateStatusV1::InvalidTopology;
    }
  }
  std::uint8_t inverse_pairs = 0U;
  for (std::size_t index = 0; index < chunk.seam_count; ++index) {
    auto status = advance_work(control, 0U, 1U, work);
    if (status != SubstrateStatusV1::Valid) return status;
    const auto &seam = chunk.seams[index];
    const auto *source = find_node(chunk, seam.source_node_identity);
    const auto *destination = find_node(chunk, seam.destination_node_identity);
    const auto *inverse = find_seam(chunk, seam.inverse_identity);
    if (source == nullptr || destination == nullptr || inverse == nullptr ||
        seam.axis_a >= seam.axis_b || seam.axis_b >= manifest.dimension ||
        seam.plane_identity != plane_identity(
            manifest.session_entry_schema.schema_digest, seam.axis_a, seam.axis_b) ||
        seam.energy_cost == 0U ||
        seam.transit_ticks < manifest.laws.minimum_transit_ticks ||
        seam.cooldown_ticks < manifest.laws.minimum_cooldown_ticks ||
        seam.risk_basis_points > manifest.laws.maximum_risk_basis_points ||
        seam.allowed_actor_mask == 0U ||
        seam.occupancy_policy != OccupancyPolicy::Reject ||
        seam.ai_affordance != AiAffordance::PreviewAndUse ||
        seam.preview_schema_id != manifest.session_entry_schema.schema_digest ||
        seam.preview_lifetime_ticks == 0U || !seam_maps(seam, *source, *destination,
                                                        manifest.dimension) ||
        inverse->inverse_identity != seam.identity ||
        inverse->source_node_identity != seam.destination_node_identity ||
        inverse->destination_node_identity != seam.source_node_identity ||
        inverse->plane_identity != seam.plane_identity ||
        inverse->axis_a != seam.axis_a || inverse->axis_b != seam.axis_b ||
        inverse->quarter_turn != -seam.quarter_turn)
      return SubstrateStatusV1::InvalidSeam;
    if (seam.identity < seam.inverse_identity) ++inverse_pairs;
  }
  std::uint64_t required_plane_index = 0U;
  if (!plane_index_for_address(manifest, chunk.key.chunk,
                               required_plane_index) ||
      required_plane_index >= manifest.plane_count)
    return SubstrateStatusV1::InvalidPlaneCatalog;
  const auto required_plane_identity =
      manifest.planes[required_plane_index].identity;
  const auto *realized_forward =
      find_seam(chunk, chunk.plane_realization.forward_seam_identity);
  const auto *realized_inverse =
      find_seam(chunk, chunk.plane_realization.inverse_seam_identity);
  if (chunk.plane_realization.plane_identity != required_plane_identity ||
      chunk.plane_realization.chunk_minimum_cell !=
          chunk.key.chunk.minimum_cell ||
      realized_forward == nullptr || realized_inverse == nullptr ||
      realized_forward->plane_identity != required_plane_identity ||
      realized_inverse->plane_identity != required_plane_identity ||
      realized_forward->inverse_identity != realized_inverse->identity ||
      realized_inverse->inverse_identity != realized_forward->identity)
    return SubstrateStatusV1::InvalidSeam;
  std::array<bool, 4U> habitat_kind{};
  std::array<bool, 4U> resource_kind{};
  std::array<bool, 5U> event_kind{};
  for (std::size_t index = 0; index < chunk.habitat_count; ++index) {
    auto work_status = advance_work(control, 0U, 1U, work);
    if (work_status != SubstrateStatusV1::Valid) return work_status;
    const auto kind = static_cast<std::size_t>(chunk.habitats[index].kind);
    const auto *archetype =
        kind > 0U && kind <= manifest.catalogs.habitats.size()
            ? &manifest.catalogs.habitats[kind - 1U]
            : nullptr;
    if (kind == 0U || kind >= habitat_kind.size() || habitat_kind[kind] ||
        archetype == nullptr ||
        !node_reference_valid(chunk, chunk.habitats[index].node_identity) ||
        chunk.habitats[index].supported_axis_mask !=
            archetype->required_axis_mask ||
        chunk.habitats[index].resident_bytes !=
            archetype->canonical_bytes_per_placement)
      return SubstrateStatusV1::InvalidContentPlacement;
    habitat_kind[kind] = true;
  }
  for (std::size_t index = 0; index < chunk.resource_count; ++index) {
    auto work_status = advance_work(control, 0U, 1U, work);
    if (work_status != SubstrateStatusV1::Valid) return work_status;
    const auto kind = static_cast<std::size_t>(chunk.resources[index].kind);
    const auto *archetype =
        kind > 0U && kind <= manifest.catalogs.resources.size()
            ? &manifest.catalogs.resources[kind - 1U]
            : nullptr;
    if (kind == 0U || kind >= resource_kind.size() || resource_kind[kind] ||
        archetype == nullptr ||
        !node_reference_valid(chunk, chunk.resources[index].node_identity) ||
        chunk.resources[index].bounded_yield < archetype->minimum_yield ||
        chunk.resources[index].bounded_yield > archetype->maximum_yield ||
        chunk.resources[index].renewal_ticks <
            archetype->minimum_renewal_ticks ||
        chunk.resources[index].renewal_ticks >
            archetype->maximum_renewal_ticks ||
        chunk.resources[index].resident_bytes !=
            archetype->canonical_bytes_per_placement)
      return SubstrateStatusV1::InvalidContentPlacement;
    resource_kind[kind] = true;
  }
  for (std::size_t index = 0; index < chunk.event_count; ++index) {
    auto work_status = advance_work(control, 0U, 1U, work);
    if (work_status != SubstrateStatusV1::Valid) return work_status;
    const auto kind = static_cast<std::size_t>(chunk.events[index].kind);
    const auto *archetype =
        kind > 0U && kind <= manifest.catalogs.events.size()
            ? &manifest.catalogs.events[kind - 1U]
            : nullptr;
    if (kind == 0U || kind >= event_kind.size() || event_kind[kind] ||
        archetype == nullptr ||
        !node_reference_valid(chunk, chunk.events[index].node_identity) ||
        chunk.events[index].earliest_tick_offset <
            archetype->minimum_tick_offset ||
        chunk.events[index].earliest_tick_offset >
            archetype->maximum_tick_offset ||
        chunk.events[index].affected_axis_mask != archetype->affected_axis_mask ||
        chunk.events[index].resident_bytes != archetype->canonical_bytes_per_anchor)
      return SubstrateStatusV1::InvalidContentPlacement;
    const EventAnchorV1 *predecessor = nullptr;
    if (chunk.events[index].predecessor_identity != 0U) {
      for (std::size_t other = 0; other < chunk.event_count; ++other) {
        if (chunk.events[other].identity ==
            chunk.events[index].predecessor_identity)
          predecessor = &chunk.events[other];
      }
    }
    if (archetype->predecessor_required &&
        (predecessor == nullptr ||
         predecessor->kind != archetype->required_predecessor_kind ||
         predecessor->earliest_tick_offset >
             chunk.events[index].earliest_tick_offset))
      return SubstrateStatusV1::InvalidContentPlacement;
    if (chunk.events[index].predecessor_identity != 0U && predecessor == nullptr)
      return SubstrateStatusV1::InvalidContentPlacement;
    if (!archetype->predecessor_required && predecessor != nullptr)
      return SubstrateStatusV1::InvalidContentPlacement;
    event_kind[kind] = true;
  }
  const auto &witness = chunk.solvability;
  if (witness.step_count != manifest.dimension ||
      witness.touched_axis_mask != manifest.required_objective_axis_mask ||
      witness.objective_dependency_mask != manifest.required_objective_axis_mask ||
      !node_reference_valid(chunk, witness.spawn_node_identity) ||
      !node_reference_valid(chunk, witness.objective_node_identity))
    return SubstrateStatusV1::ObjectiveDisconnected;
  std::uint64_t current = witness.spawn_node_identity;
  std::uint16_t touched = 0U;
  std::uint64_t total_cost = 0U;
  for (std::uint8_t step = 0; step < witness.step_count; ++step) {
    auto work_status = advance_work(control, 0U, 1U, work);
    if (work_status != SubstrateStatusV1::Valid) return work_status;
    const auto *edge = find_edge(chunk, witness.edge_identities[step]);
    if (edge == nullptr || edge->endpoint_a != current ||
        !checked_add_u64(total_cost, edge->traversal_cost, total_cost))
      return edge == nullptr || edge->endpoint_a != current
                 ? SubstrateStatusV1::ObjectiveDisconnected
                 : SubstrateStatusV1::ArithmeticOverflow;
    current = edge->endpoint_b;
    touched = static_cast<std::uint16_t>(touched | (UINT16_C(1) << edge->axis));
  }
  for (std::size_t step = witness.step_count;
       step < witness.edge_identities.size(); ++step) {
    if (witness.edge_identities[step] != 0U)
      return SubstrateStatusV1::ObjectiveDisconnected;
  }
  if (current != witness.objective_node_identity ||
      touched != witness.touched_axis_mask ||
      total_cost != witness.total_traversal_cost)
    return SubstrateStatusV1::ObjectiveDisconnected;
  const auto full = reachable_without_axis(chunk, witness.spawn_node_identity,
                                           witness.objective_node_identity, 0xffU);
  auto reachability_work = static_cast<std::uint64_t>(full.visited) +
                           full.examined_transitions;
  auto work_status = advance_work(control, 0U, reachability_work, work);
  if (work_status != SubstrateStatusV1::Valid) return work_status;
  if (!full.objective_reached)
    return SubstrateStatusV1::ObjectiveDisconnected;
  for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis) {
    const auto ablated = reachable_without_axis(
        chunk, witness.spawn_node_identity, witness.objective_node_identity, axis);
    reachability_work = static_cast<std::uint64_t>(ablated.visited) +
                        ablated.examined_transitions;
    work_status = advance_work(control, 0U, reachability_work, work);
    if (work_status != SubstrateStatusV1::Valid) return work_status;
    if (ablated.objective_reached) return SubstrateStatusV1::AxisAblationFailed;
  }
  ChunkAdmissionV1 candidate{
      .manifest_digest = manifest.manifest_digest,
      .key_digest = chunk.key_digest,
      .chunk_digest = chunk.chunk_digest,
      .evidence_head = derive(chunk.chunk_digest, kEvidenceDomain, work),
      .reachable_node_count = full.visited,
      .axis_ablation_proof_count = manifest.dimension,
      .inverse_seam_pair_count = inverse_pairs,
      .logical_resident_bytes = chunk.logical_resident_bytes,
      .validation_work_units = work,
  };
  if (cancelled(control, work)) return SubstrateStatusV1::Cancelled;
  output = candidate;
  return SubstrateStatusV1::Valid;
}

SubstrateStatusV1 shared_boundary_digest(
    const GenerationKeyV1 &left, const GenerationKeyV1 &right,
    std::uint8_t axis, std::uint64_t &output) noexcept {
  if (left.version != 1U || right.version != 1U || left.dimension < 6U ||
      left.dimension > 12U || axis >= left.dimension ||
      left.dimension != right.dimension ||
      left.universe_seed != right.universe_seed ||
      left.universe_identity != right.universe_identity ||
      left.world_identity != right.world_identity ||
      left.world_ordinal != right.world_ordinal ||
      left.generator_identity != right.generator_identity ||
      left.generator_version != right.generator_version ||
      left.axis_schema_digest != right.axis_schema_digest ||
      left.topology_epoch != right.topology_epoch ||
      left.law_head != right.law_head || left.content_head != right.content_head ||
      left.habitat_catalog_head != right.habitat_catalog_head ||
      left.resource_catalog_head != right.resource_catalog_head ||
      left.event_catalog_head != right.event_catalog_head ||
      left.accepted_candidate_index != right.accepted_candidate_index)
    return SubstrateStatusV1::InvalidGenerationKey;
  for (std::uint8_t other = 0; other < left.dimension; ++other) {
    if (other != axis &&
        left.chunk.minimum_cell[other] != right.chunk.minimum_cell[other])
      return SubstrateStatusV1::InvalidChunkAddress;
  }
  for (std::size_t other = left.dimension; other < kAxisCapacity; ++other) {
    if (left.chunk.minimum_cell[other] != 0 ||
        right.chunk.minimum_cell[other] != 0)
      return SubstrateStatusV1::InvalidGenerationKey;
  }
  const auto left_cell = left.chunk.minimum_cell[axis];
  const auto right_cell = right.chunk.minimum_cell[axis];
  std::int64_t expected = 0;
  const GenerationKeyV1 *lower = nullptr;
  if (checked_add(left_cell, kChunkCellSpanV1, expected) &&
      expected == right_cell) {
    lower = &left;
  } else if (checked_add(right_cell, kChunkCellSpanV1, expected) &&
             expected == left_cell) {
    lower = &right;
  } else {
    return (left_cell > std::numeric_limits<std::int64_t>::max() -
                                 kChunkCellSpanV1 ||
            right_cell > std::numeric_limits<std::int64_t>::max() -
                                  kChunkCellSpanV1)
               ? SubstrateStatusV1::ArithmeticOverflow
               : SubstrateStatusV1::InvalidChunkAddress;
  }
  output = derive(compute_generation_key_digest(*lower), kBoundaryDomain, axis);
  return SubstrateStatusV1::Valid;
}

} // namespace latticewake::universe::worldgen::high_dimensions::v1
