#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>

#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

namespace allocation_control {
bool fail = false;
}

void *operator new(std::size_t size) {
  if (allocation_control::fail) throw std::bad_alloc();
  if (void *memory = std::malloc(size)) return memory;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }

namespace {

namespace high = latticewake::universe::progression::high_dimensions;
namespace substrate =
    latticewake::universe::worldgen::high_dimensions::v1;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

struct Fixture final {
  high::HighDimensionPolicy policy{};
  high::HighDimensionAdmission policy_admission{};
  substrate::HighDimensionWorldManifestV1 manifest{};
};

Fixture fixture_for(std::uint8_t dimension) {
  Fixture fixture{};
  fixture.policy = high::make_high_dimension_fixture(dimension);
  expect(high::admit_high_dimension_policy(fixture.policy,
                                           fixture.policy_admission) ==
             high::HighDimensionStatus::Valid,
         "source high-dimension policy admits");
  expect(substrate::admit_world_manifest(fixture.policy,
                                         fixture.policy_admission,
                                         fixture.manifest) ==
             substrate::SubstrateStatusV1::Valid,
         "world substrate manifest admits from current session policy");
  return fixture;
}

substrate::GenerationKeyV1 key_for(
    const substrate::HighDimensionWorldManifestV1 &manifest,
    std::uint64_t seed = UINT64_C(0x123456789abcdef0)) {
  substrate::GenerationKeyV1 key{
      .universe_seed = seed,
      .universe_identity = manifest.session_entry_schema.universe_id,
      .world_identity = UINT64_C(0x574f524c44000000) | manifest.dimension,
      .world_ordinal = 7U,
      .dimension = manifest.dimension,
      .axis_schema_digest = manifest.session_entry_schema.schema_digest,
      .topology_epoch = manifest.session_entry_schema.topology_epoch,
      .law_head = manifest.laws.law_head,
      .content_head = manifest.laws.content_head,
      .habitat_catalog_head = manifest.catalogs.habitat_catalog_head,
      .resource_catalog_head = manifest.catalogs.resource_catalog_head,
      .event_catalog_head = manifest.catalogs.event_catalog_head,
      .accepted_candidate_index = 3U,
  };
  for (std::uint8_t axis = 0; axis < manifest.dimension; ++axis)
    key.chunk.minimum_cell[axis] = manifest.axes[axis].session_bounds.minimum;
  return key;
}

substrate::ChunkRequestV1 request_for(
    const substrate::HighDimensionWorldManifestV1 &manifest,
    std::uint64_t seed = UINT64_C(0x123456789abcdef0)) {
  substrate::ChunkRequestV1 request{};
  request.key = key_for(manifest, seed);
  return request;
}

substrate::SparseChunkV1 generate_valid(
    const substrate::HighDimensionWorldManifestV1 &manifest,
    std::uint64_t seed = UINT64_C(0x123456789abcdef0)) {
  substrate::SparseChunkV1 chunk{};
  const auto status = substrate::generate_chunk(manifest, request_for(manifest, seed),
                                                chunk);
  if (status != substrate::SubstrateStatusV1::Valid)
    std::cerr << "generation status=" << static_cast<unsigned>(status)
              << " for D" << static_cast<unsigned>(manifest.dimension) << '\n';
  expect(status == substrate::SubstrateStatusV1::Valid,
         "sparse high-dimension chunk generates");
  return chunk;
}

void resign(substrate::HighDimensionWorldManifestV1 &manifest) {
  manifest.manifest_digest = substrate::compute_manifest_digest(manifest);
}
void resign(substrate::SparseChunkV1 &chunk) {
  chunk.chunk_digest = substrate::compute_chunk_digest(chunk);
}

substrate::SubstrateStatusV1 status_for(
    const substrate::HighDimensionWorldManifestV1 &manifest,
    const substrate::SparseChunkV1 &chunk) {
  substrate::ChunkAdmissionV1 admission{};
  return substrate::admit_chunk(manifest, chunk, admission);
}

void test_d6_d12_operational_manifests_and_chunks() {
  constexpr std::array<std::uint64_t, 7U> expected_generation_work{
      28U, 30U, 32U, 36U, 40U, 42U, 48U};
  constexpr std::array<std::uint32_t, 7U> expected_logical_bytes{
      1877U, 2029U, 2197U, 2609U, 3037U, 3253U, 3941U};
  for (std::uint8_t dimension = 6U; dimension <= 12U; ++dimension) {
    const auto fixture = fixture_for(dimension);
    const auto &manifest = fixture.manifest;
    expect(manifest.dimension == dimension && manifest.axis_count == dimension &&
               manifest.plane_count == dimension * (dimension - 1U) / 2U &&
               manifest.required_objective_axis_mask ==
                   static_cast<std::uint16_t>((UINT16_C(1) << dimension) - 1U),
           "manifest has exact axes, complete plane catalog, and all-axis objective");
    for (std::uint8_t axis = 0; axis < dimension; ++axis) {
      expect(!substrate::axis_purpose_text(manifest.axes[axis].purpose).empty() &&
                 manifest.axes[axis].identity ==
                     manifest.session_entry_schema.axis_ids[axis] &&
                 manifest.axes[axis].canonical_bytes_per_node == 8U &&
                 manifest.axes[axis].objective_dependency_bit ==
                     (UINT16_C(1) << axis),
             "every axis has literal meaning, stable identity, storage, and effect");
    }
    expect(manifest.session_bridge.policy_digest ==
                   fixture.policy_admission.policy_digest &&
               manifest.session_bridge.policy_evidence_head ==
                   fixture.policy_admission.evidence_head &&
               manifest.session_bridge.successor_schema_digest ==
                   fixture.policy.successor_schema.schema_digest &&
               manifest.session_bridge.added_axis_identity ==
                   fixture.policy.added_axis.axis_id,
           "current session policy/admission is pinned as migration bridge");
    expect(manifest.streaming.addresses_are_generated_without_global_enumeration &&
               manifest.streaming.generator_imposes_no_resident_chunk_collection_cap &&
               manifest.streaming.fixed_width_address_overflow_is_rejected &&
               manifest.streaming.cpu_reference_is_authoritative &&
               manifest.streaming.lower_fidelity_projection_supported,
           "streaming has no configured total/resident gameplay cap and states its fixed-width boundary");
    expect(manifest.laws.canonical_tick_unit_identity != 0U &&
               manifest.laws.ordinary_corridor_delta_cells == 1 &&
               manifest.laws.seam_rotation_quarter_turns == 1 &&
               manifest.laws.maximum_risk_basis_points == 10000U &&
               manifest.laws.axes_are_spatial_only &&
               manifest.laws.seam_non_plane_coordinates_are_preserved &&
               manifest.laws.causal_predecessor_must_not_be_later &&
               manifest.laws.gpu_canonical_authority_forbidden,
           "law manifest pins topology, time, causality, boundary, and CPU-authority invariants");
    for (std::uint8_t index = 0; index < 3U; ++index) {
      expect(manifest.catalogs.habitats[index].identity != 0U &&
                 manifest.catalogs.habitats[index].required_axis_mask ==
                     manifest.required_objective_axis_mask &&
                 manifest.catalogs.resources[index].unit_identity != 0U &&
                 manifest.catalogs.resources[index].minimum_yield <=
                     manifest.catalogs.resources[index].maximum_yield &&
                 manifest.catalogs.resources[index].minimum_renewal_ticks <=
                     manifest.catalogs.resources[index].maximum_renewal_ticks,
             "habitat and resource archetypes declare guarantees, units, ranges, storage, and work");
    }
    for (const auto &event : manifest.catalogs.events) {
      expect(event.identity != 0U && event.preview_required &&
                 event.minimum_tick_offset <= event.maximum_tick_offset &&
                 event.affected_axis_mask != 0U &&
                 event.canonical_bytes_per_anchor == 40U &&
                 event.generation_work_units != 0U,
             "event archetypes declare time range, causal preview, axis scope, storage, and work");
    }

    const auto chunk = generate_valid(manifest,
                                      UINT64_C(0x9900000000000000) | dimension);
    substrate::ChunkAdmissionV1 admitted{};
    expect(substrate::admit_chunk(manifest, chunk, admitted) ==
                   substrate::SubstrateStatusV1::Valid &&
               chunk.node_count == dimension + 1U &&
               chunk.edge_count == dimension &&
               admitted.axis_ablation_proof_count == dimension &&
               admitted.inverse_seam_pair_count == chunk.seam_count / 2U &&
               chunk.solvability.touched_axis_mask ==
                   manifest.required_objective_axis_mask &&
               chunk.logical_resident_bytes < substrate::kMaximumLogicalChunkBytesV1,
           "bounded chunk proves solvability, inverse seams, and all-axis use");
    expect(chunk.habitat_count == 3U && chunk.resource_count == 3U &&
               chunk.event_count == 4U &&
               chunk.generation_work_units ==
                   expected_generation_work[dimension - 6U] &&
               chunk.logical_resident_bytes ==
                   expected_logical_bytes[dimension - 6U] &&
               admitted.validation_work_units < 10000U,
           "lawful habitat/resource/event records have exact generation/storage costs and bounded validation");
  }

  const auto d12 = fixture_for(12U);
  expect(d12.manifest.plane_count == 66U &&
             d12.manifest.planes[65].axis_a == 10U &&
             d12.manifest.planes[65].axis_b == 11U &&
             d12.manifest.planes[65].queryable,
         "D12 canonically exposes all 66 queryable coordinate planes");
}

void test_every_d12_plane_has_a_bounded_sparse_realization() {
  const auto fixture = fixture_for(12U);
  std::array<substrate::ChunkAddressV1, 66U> addresses{};
  for (std::size_t index = 0; index < fixture.manifest.plane_count; ++index) {
    const auto &plane = fixture.manifest.planes[index];
    expect(substrate::plane_witness_address(fixture.manifest, plane.identity,
                                            addresses[index]) ==
               substrate::SubstrateStatusV1::Valid,
           "every D12 plane resolves to a bounded witness address");
    bool unique = true;
    for (std::size_t prior = 0; prior < index; ++prior)
      unique = unique && !(addresses[prior] == addresses[index]);
    expect(unique, "D12 plane witnesses use distinct canonical addresses");
    std::uint64_t required_plane = 0U;
    expect(substrate::required_plane_for_address(
               fixture.manifest, addresses[index], required_plane) ==
                   substrate::SubstrateStatusV1::Valid &&
               required_plane == plane.identity,
           "witness address maps back to its exact required plane");
    auto request = request_for(fixture.manifest,
                               UINT64_C(0x6600000000000000) + index);
    request.key.chunk = addresses[index];
    substrate::SparseChunkV1 chunk{};
    substrate::ChunkAdmissionV1 admission{};
    expect(substrate::generate_chunk(fixture.manifest, request, chunk) ==
                   substrate::SubstrateStatusV1::Valid &&
               chunk.plane_realization.plane_identity == plane.identity &&
               chunk.plane_realization.chunk_minimum_cell ==
                   addresses[index].minimum_cell &&
               substrate::admit_chunk(fixture.manifest, chunk, admission) ==
                   substrate::SubstrateStatusV1::Valid,
           "each of 66 D12 planes becomes seam-backed in its bounded sparse chunk");
  }

  auto request = request_for(fixture.manifest);
  request.key.chunk = addresses.back();
  auto unbacked = substrate::SparseChunkV1{};
  expect(substrate::generate_chunk(fixture.manifest, request, unbacked) ==
             substrate::SubstrateStatusV1::Valid,
         "last D12 plane realization prepares negative control");
  unbacked.plane_realization.forward_seam_identity = 0U;
  resign(unbacked);
  expect(status_for(fixture.manifest, unbacked) ==
             substrate::SubstrateStatusV1::InvalidSeam,
         "eligible plane without its required seam backing rejects");

  auto aliased_witness = fixture.manifest;
  aliased_witness.planes[65].witness_chunk_minimum_cell =
      aliased_witness.planes[0].witness_chunk_minimum_cell;
  resign(aliased_witness);
  expect(substrate::validate_world_manifest(aliased_witness) ==
             substrate::SubstrateStatusV1::InvalidPlaneCatalog,
         "resigned catalog cannot alias or detach a plane witness address");
}

void test_seed_materially_changes_lawful_content() {
  const auto fixture = fixture_for(12U);
  const auto left = generate_valid(fixture.manifest, UINT64_C(0x1111111111111111));
  const auto right = generate_valid(fixture.manifest, UINT64_C(0x2222222222222222));
  std::array<std::uint8_t, 12U> left_axes{};
  std::array<std::uint8_t, 12U> right_axes{};
  std::uint64_t left_edge_cost = 0U;
  std::uint64_t right_edge_cost = 0U;
  for (std::size_t step = 0; step < 12U; ++step) {
    for (std::size_t edge = 0; edge < left.edge_count; ++edge) {
      if (left.edges[edge].identity == left.solvability.edge_identities[step]) {
        left_axes[step] = left.edges[edge].axis;
        left_edge_cost += left.edges[edge].traversal_cost;
      }
      if (right.edges[edge].identity == right.solvability.edge_identities[step]) {
        right_axes[step] = right.edges[edge].axis;
        right_edge_cost += right.edges[edge].traversal_cost;
      }
    }
  }
  std::uint64_t left_seam_cost = 0U;
  std::uint64_t right_seam_cost = 0U;
  for (std::size_t index = 0; index < left.seam_count; ++index) {
    left_seam_cost += left.seams[index].energy_cost +
                      left.seams[index].transit_ticks +
                      left.seams[index].cooldown_ticks;
    right_seam_cost += right.seams[index].energy_cost +
                       right.seams[index].transit_ticks +
                       right.seams[index].cooldown_ticks;
  }
  std::uint64_t left_resources = 0U;
  std::uint64_t right_resources = 0U;
  for (std::size_t index = 0; index < left.resource_count; ++index) {
    left_resources += left.resources[index].bounded_yield +
                      left.resources[index].renewal_ticks;
    right_resources += right.resources[index].bounded_yield +
                       right.resources[index].renewal_ticks;
  }
  std::uint64_t left_events = 0U;
  std::uint64_t right_events = 0U;
  for (std::size_t index = 0; index < left.event_count; ++index) {
    left_events += left.events[index].earliest_tick_offset;
    right_events += right.events[index].earliest_tick_offset;
  }
  std::array<std::int64_t, 12U> left_waystation_cell{};
  std::array<std::int64_t, 12U> right_waystation_cell{};
  for (const auto &habitat : left.habitats) {
    if (habitat.kind != substrate::HabitatKindV1::FoldWaystation) continue;
    for (const auto &node : left.nodes)
      if (node.identity == habitat.node_identity) left_waystation_cell = node.cell;
  }
  for (const auto &habitat : right.habitats) {
    if (habitat.kind != substrate::HabitatKindV1::FoldWaystation) continue;
    for (const auto &node : right.nodes)
      if (node.identity == habitat.node_identity) right_waystation_cell = node.cell;
  }
  expect(left.plane_realization.plane_identity ==
                 right.plane_realization.plane_identity &&
             left_axes != right_axes && left_edge_cost != right_edge_cost &&
             left_seam_cost != right_seam_cost &&
             left_waystation_cell != right_waystation_cell &&
             left_resources != right_resources && left_events != right_events,
         "seed changes lawful topology order, placements, costs, resources, and events without changing required plane");
}

void test_determinism_addressing_boundaries_and_no_heap() {
  const auto fixture = fixture_for(12U);
  const auto request = request_for(fixture.manifest);
  substrate::SparseChunkV1 one{};
  substrate::SparseChunkV1 many{};
  expect(substrate::generate_chunk(
             fixture.manifest, request, one,
             {.worker_count_hint = 1U}) == substrate::SubstrateStatusV1::Valid &&
             substrate::generate_chunk(
                 fixture.manifest, request, many,
                 {.worker_count_hint = 64U}) == substrate::SubstrateStatusV1::Valid &&
             one == many,
         "worker-count hints cannot change canonical chunk bytes");

  auto next_request = request;
  next_request.key.chunk.minimum_cell[0] += substrate::kChunkCellSpanV1;
  substrate::SparseChunkV1 next_first{};
  substrate::SparseChunkV1 first_after{};
  substrate::SparseChunkV1 first_before{};
  substrate::SparseChunkV1 next_after{};
  expect(substrate::generate_chunk(fixture.manifest, next_request, next_first) ==
                 substrate::SubstrateStatusV1::Valid &&
             substrate::generate_chunk(fixture.manifest, request, first_after) ==
                 substrate::SubstrateStatusV1::Valid &&
             substrate::generate_chunk(fixture.manifest, request, first_before) ==
                 substrate::SubstrateStatusV1::Valid &&
             substrate::generate_chunk(fixture.manifest, next_request, next_after) ==
                 substrate::SubstrateStatusV1::Valid &&
             first_after == first_before && next_first == next_after &&
             first_before.chunk_digest != next_after.chunk_digest &&
             first_before.nodes[0].identity != next_after.nodes[0].identity,
         "request order is irrelevant and distinct chunk addresses do not alias");

  std::uint64_t forward_boundary = 0U;
  std::uint64_t reverse_boundary = 0U;
  expect(substrate::shared_boundary_digest(request.key, next_request.key, 0U,
                                           forward_boundary) ==
                 substrate::SubstrateStatusV1::Valid &&
             substrate::shared_boundary_digest(next_request.key, request.key, 0U,
                                               reverse_boundary) ==
                 substrate::SubstrateStatusV1::Valid &&
             forward_boundary != 0U && forward_boundary == reverse_boundary,
         "lexically lower address owns a symmetric shared-boundary digest");
  auto nonadjacent = next_request.key;
  nonadjacent.chunk.minimum_cell[0] += substrate::kChunkCellSpanV1;
  const auto boundary_sentinel = forward_boundary;
  expect(substrate::shared_boundary_digest(request.key, nonadjacent, 0U,
                                           forward_boundary) ==
                 substrate::SubstrateStatusV1::InvalidChunkAddress &&
             forward_boundary == boundary_sentinel,
         "nonadjacent boundary requests fail without publication");

  substrate::SparseChunkV1 heap_denied{};
  substrate::ChunkAdmissionV1 heap_admission{};
  allocation_control::fail = true;
  const auto generation_status =
      substrate::generate_chunk(fixture.manifest, request, heap_denied);
  const auto admission_status =
      substrate::admit_chunk(fixture.manifest, heap_denied, heap_admission);
  allocation_control::fail = false;
  expect(generation_status == substrate::SubstrateStatusV1::Valid &&
             admission_status == substrate::SubstrateStatusV1::Valid &&
             heap_denied == one,
         "CPU generation and admission require no heap allocation");
}

void test_negative_controls_fail_closed() {
  const auto fixture = fixture_for(12U);
  const auto request = request_for(fixture.manifest);
  const auto valid = generate_valid(fixture.manifest);

  auto decorative = fixture.manifest;
  decorative.required_objective_axis_mask &=
      static_cast<std::uint16_t>(~(UINT16_C(1) << 11U));
  resign(decorative);
  expect(substrate::validate_world_manifest(decorative) ==
             substrate::SubstrateStatusV1::DecorativeAxis,
         "an unused/decorative D12 axis rejects even with a resigned manifest");

  auto missing_plane = fixture.manifest;
  --missing_plane.plane_count;
  resign(missing_plane);
  expect(substrate::validate_world_manifest(missing_plane) ==
             substrate::SubstrateStatusV1::InvalidPlaneCatalog,
         "missing D12 plane rejects");

  auto stale_law = request;
  ++stale_law.key.law_head;
  substrate::SparseChunkV1 untouched = valid;
  const auto before = untouched;
  expect(substrate::generate_chunk(fixture.manifest, stale_law, untouched) ==
                 substrate::SubstrateStatusV1::StaleLawOrCatalog &&
             untouched == before,
         "stale law head rejects without partial publication");
  auto stale_catalog = request;
  ++stale_catalog.key.resource_catalog_head;
  expect(substrate::generate_chunk(fixture.manifest, stale_catalog, untouched) ==
                 substrate::SubstrateStatusV1::StaleLawOrCatalog &&
             untouched == before,
         "stale content catalog rejects without partial publication");

  auto overflow = request;
  overflow.key.chunk.minimum_cell[0] =
      std::numeric_limits<std::int64_t>::max();
  expect(substrate::generate_chunk(fixture.manifest, overflow, untouched) ==
                 substrate::SubstrateStatusV1::ArithmeticOverflow &&
             untouched == before,
         "chunk address overflow is checked before generation");

  auto low_budget = request;
  low_budget.budget.maximum_nodes = 12U;
  expect(substrate::generate_chunk(fixture.manifest, low_budget, untouched) ==
                 substrate::SubstrateStatusV1::InvalidBudget &&
             untouched == before,
         "caller budget below full-mechanics transaction fails atomically");
  auto low_work_budget = request;
  low_work_budget.budget.maximum_work_units = 47U;
  expect(substrate::generate_chunk(fixture.manifest, low_work_budget,
                                   untouched) ==
                 substrate::SubstrateStatusV1::WorkBudgetExceeded &&
             untouched == before,
         "D12 exact 48-unit generation transaction rejects a 47-unit deadline atomically");
  auto overlapping_address = request;
  ++overlapping_address.key.chunk.minimum_cell[0];
  expect(substrate::generate_chunk(fixture.manifest, overlapping_address,
                                   untouched) ==
                 substrate::SubstrateStatusV1::InvalidChunkAddress &&
             untouched == before,
         "shifted overlapping chunk origins reject outside the canonical grid");

  auto stale_archetype = fixture.manifest;
  ++stale_archetype.catalogs.resources[0].maximum_yield;
  resign(stale_archetype);
  expect(substrate::validate_world_manifest(stale_archetype) ==
             substrate::SubstrateStatusV1::InvalidManifest,
         "resigned but stale resource-law archetype rejects");

  std::atomic_bool cancel{true};
  expect(substrate::generate_chunk(fixture.manifest, request, untouched,
                                   {.cancel_requested = &cancel}) ==
                 substrate::SubstrateStatusV1::Cancelled &&
             untouched == before,
         "pre-cancelled generation publishes nothing");
  cancel = false;
  expect(substrate::generate_chunk(
             fixture.manifest, request, untouched,
             {.cancel_requested = &cancel, .cancel_after_work_units = 8U}) ==
                 substrate::SubstrateStatusV1::Cancelled &&
             untouched == before,
         "mid-transaction deterministic cancellation publishes nothing");

  substrate::ChunkAdmissionV1 admission_sentinel{
      .version = 99U, .chunk_digest = 77U};
  const auto admission_before = admission_sentinel;
  expect(substrate::admit_chunk(
             fixture.manifest, valid, admission_sentinel,
             {.cancel_after_work_units = 2U}) ==
                 substrate::SubstrateStatusV1::Cancelled &&
             admission_sentinel == admission_before,
         "cancelled admission publishes no partial receipt");

  auto aliased = valid;
  aliased.nodes[1].identity = aliased.nodes[0].identity;
  resign(aliased);
  expect(status_for(fixture.manifest, aliased) ==
             substrate::SubstrateStatusV1::IdentityAlias,
         "topology identity alias rejects");

  auto reordered = valid;
  std::swap(reordered.nodes[0], reordered.nodes[1]);
  resign(reordered);
  expect(status_for(fixture.manifest, reordered) ==
             substrate::SubstrateStatusV1::UnstableRecordOrder,
         "record-order mutation rejects");

  auto invalid_seam = valid;
  ++invalid_seam.seams[0].translation_a;
  resign(invalid_seam);
  expect(status_for(fixture.manifest, invalid_seam) ==
             substrate::SubstrateStatusV1::InvalidSeam,
         "invalid coordinate-plane transform rejects");

  auto disconnected = valid;
  disconnected.solvability.edge_identities[11] = 0U;
  resign(disconnected);
  expect(status_for(fixture.manifest, disconnected) ==
             substrate::SubstrateStatusV1::ObjectiveDisconnected,
         "disconnected objective witness rejects");

  auto bad_event = valid;
  bad_event.events[0].predecessor_identity = UINT64_C(0xdeadbeef);
  resign(bad_event);
  expect(status_for(fixture.manifest, bad_event) ==
             substrate::SubstrateStatusV1::InvalidContentPlacement,
         "event with a foreign causal predecessor rejects");
}

} // namespace

int main() {
  test_d6_d12_operational_manifests_and_chunks();
  test_every_d12_plane_has_a_bounded_sparse_realization();
  test_seed_materially_changes_lawful_content();
  test_determinism_addressing_boundaries_and_no_heap();
  test_negative_controls_fail_closed();
  if (failures != 0) {
    std::cerr << failures << " high-dimension world substrate test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "D6-D12 high-dimension sparse world substrate tests passed\n";
  return EXIT_SUCCESS;
}
