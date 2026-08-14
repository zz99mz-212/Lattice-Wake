#include "universe/worldgen/presentation/v1/procedural_palette_world_adapter_v1.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string_view>

#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"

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
void operator delete[](void *memory, std::size_t) noexcept {
  std::free(memory);
}

namespace {

namespace high = latticewake::universe::progression::high_dimensions;
namespace substrate = latticewake::universe::worldgen::high_dimensions::v1;
namespace presentation =
    latticewake::universe::worldgen::presentation::v1;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

struct Fixture final {
  high::HighDimensionPolicy policy{};
  high::HighDimensionAdmission admission{};
  substrate::HighDimensionWorldManifestV1 world{};
  substrate::GenerationKeyV1 key{};
  substrate::SparseChunkV1 chunk{};
  substrate::ChunkAdmissionV1 chunk_admission{};
  presentation::WorldReceiptV1 world_receipt{};
  presentation::ChunkReceiptV1 chunk_receipt{};
  presentation::LawReceiptV1 law_receipt{};
  presentation::PlaneReceiptV1 plane_receipt{};
};

Fixture make_fixture(std::uint64_t seed = UINT64_C(0x123456789abcdef0)) {
  Fixture fixture{};
  fixture.policy = high::make_high_dimension_fixture(12U);
  expect(high::admit_high_dimension_policy(fixture.policy,
                                           fixture.admission) ==
             high::HighDimensionStatus::Valid,
         "source policy admits");
  expect(substrate::admit_world_manifest(fixture.policy, fixture.admission,
                                         fixture.world) ==
             substrate::SubstrateStatusV1::Valid,
         "world manifest admits");
  fixture.key.universe_seed = seed;
  fixture.key.universe_identity = fixture.world.session_entry_schema.universe_id;
  fixture.key.world_identity = fixture.world.session_entry_schema.world_id;
  fixture.key.world_ordinal = 7U;
  fixture.key.dimension = fixture.world.dimension;
  fixture.key.axis_schema_digest = fixture.world.session_entry_schema.schema_digest;
  fixture.key.topology_epoch = fixture.world.session_entry_schema.topology_epoch;
  fixture.key.law_head = fixture.world.laws.law_head;
  fixture.key.content_head = fixture.world.laws.content_head;
  fixture.key.habitat_catalog_head = fixture.world.catalogs.habitat_catalog_head;
  fixture.key.resource_catalog_head = fixture.world.catalogs.resource_catalog_head;
  fixture.key.event_catalog_head = fixture.world.catalogs.event_catalog_head;
  fixture.key.accepted_candidate_index = 3U;
  for (std::uint8_t axis = 0U; axis < fixture.world.dimension; ++axis)
    fixture.key.chunk.minimum_cell[axis] =
        fixture.world.axes[axis].session_bounds.minimum;
  substrate::ChunkRequestV1 request{};
  request.key = fixture.key;
  expect(substrate::generate_chunk(fixture.world, request, fixture.chunk) ==
             substrate::SubstrateStatusV1::Valid,
         "sparse chunk generates");
  fixture.key = fixture.chunk.key;
  expect(substrate::admit_chunk(fixture.world, fixture.chunk,
                                fixture.chunk_admission) ==
             substrate::SubstrateStatusV1::Valid,
         "chunk admits");
  expect(presentation::make_world_receipt(fixture.world,
                                          fixture.world_receipt) ==
             presentation::StatusV1::Valid,
         "world receipt builds");
  expect(presentation::make_chunk_receipt(
             fixture.world, fixture.chunk, fixture.chunk_admission,
             fixture.chunk_receipt) == presentation::StatusV1::Valid,
         "chunk receipt builds");
  expect(presentation::make_law_receipt(fixture.world, fixture.law_receipt) ==
             presentation::StatusV1::Valid,
         "law receipt builds");
  expect(presentation::make_plane_receipt(fixture.world, fixture.chunk,
                                          fixture.plane_receipt) ==
             presentation::StatusV1::Valid,
         "plane receipt builds");
  return fixture;
}

presentation::PresentationRequestV1 request_for(const Fixture &fixture,
                                                bool ablation = false) {
  presentation::PresentationRequestV1 request{};
  request.world = &fixture.world;
  request.chunk = &fixture.chunk;
  request.world_receipt = &fixture.world_receipt;
  request.chunk_receipt = &fixture.chunk_receipt;
  request.law_receipt = &fixture.law_receipt;
  request.plane_receipt = &fixture.plane_receipt;
  request.generation_key.substrate_key = fixture.key;
  request.accessibility_color_ablation = ablation;
  return request;
}

void test_valid_deterministic_mobius_descriptor() {
  const auto fixture = make_fixture();
  auto request = request_for(fixture);
  presentation::PresentationDescriptorV1 first{};
  presentation::PresentationDescriptorV1 second{};
  expect(presentation::build_presentation_descriptor(request, first) ==
             presentation::StatusV1::Valid,
         "presentation descriptor builds");
  request.control.worker_count_hint = 32U;
  expect(presentation::build_presentation_descriptor(request, second) ==
             presentation::StatusV1::Valid && first == second,
         "worker hint cannot change procedural descriptor");
  expect(first.palette_count == presentation::kMaximumPaletteBandsV1 &&
             first.material_count == fixture.chunk.node_count &&
             first.lighting_count == fixture.chunk.node_count &&
             first.region_count == fixture.chunk.node_count + fixture.chunk.seam_count &&
             first.pattern_count > fixture.world.dimension,
         "descriptor emits bounded palette and sparse records");
  expect(first.spectral_topology == latticewake::codec::mobius::TopologyV1::Mobius &&
             first.spatial_topology == latticewake::codec::mobius::TopologyV1::Mobius &&
             first.spectral_seam.seam_pairs_checked != 0U &&
             first.spatial_seam.seam_pairs_checked != 0U,
         "spectral and spatial fields use the codec-owned Mobius seam");
  bool reflected = false;
  bool normal = false;
  for (std::size_t index = 0U; index < first.palette_count; ++index) {
    reflected = reflected ||
                first.palette[index].orientation ==
                    presentation::OrientationV1::Reflected;
    normal = normal || first.palette[index].orientation ==
                          presentation::OrientationV1::Normal;
  }
  expect(reflected && normal,
         "palette has both lifts of the single spatial reflection");
  expect(first.accessibility.non_color_pattern_count == first.pattern_count &&
             first.accessibility.required_non_color_channel_mask != 0U &&
             first.descriptor_digest != 0U && first.generation_work_units != 0U,
         "semantic accessibility and accounting receipts are present");
  presentation::PresentationDescriptorV1 no_heap{};
  allocation_control::fail = true;
  const auto no_heap_status =
      presentation::build_presentation_descriptor(request, no_heap);
  allocation_control::fail = false;
  expect(no_heap_status == presentation::StatusV1::Valid && no_heap == first,
         "procedural adapter uses no heap allocation on the admitted path");
}

void test_color_ablation_preserves_semantics() {
  const auto fixture = make_fixture();
  auto normal_request = request_for(fixture);
  auto ablated_request = request_for(fixture, true);
  presentation::PresentationDescriptorV1 normal{};
  presentation::PresentationDescriptorV1 ablated{};
  expect(presentation::build_presentation_descriptor(normal_request, normal) ==
             presentation::StatusV1::Valid &&
             presentation::build_presentation_descriptor(ablated_request,
                                                         ablated) ==
                 presentation::StatusV1::Valid,
         "normal and color-ablated descriptors build");
  bool same_patterns = normal.pattern_count == ablated.pattern_count;
  for (std::size_t index = 0U;
       same_patterns && index < normal.pattern_count; ++index)
    same_patterns = normal.patterns[index] == ablated.patterns[index];
  expect(ablated.accessibility.color_ablation && same_patterns,
         "color ablation preserves semantic pattern records");
  for (std::size_t index = 0U; index < ablated.palette_count; ++index) {
    expect(ablated.palette[index].chroma_q15 == 0U &&
               ablated.palette[index].semantic_pattern_mask ==
                   normal.palette[index].semantic_pattern_mask,
           "color ablation removes chroma but retains pattern mapping");
  }
}

void test_receipts_and_copy_commit_fail_closed() {
  const auto fixture = make_fixture();
  auto request = request_for(fixture);
  presentation::PresentationDescriptorV1 sentinel{};
  sentinel.descriptor_digest = UINT64_C(0xfeedface);
  const auto before = sentinel;
  auto tampered_world_receipt = fixture.world_receipt;
  tampered_world_receipt.receipt_digest ^= UINT64_C(1);
  request.world_receipt = &tampered_world_receipt;
  expect(presentation::build_presentation_descriptor(request, sentinel) ==
             presentation::StatusV1::InvalidWorldReceipt && sentinel == before,
         "tampered world receipt rejects atomically");

  request = request_for(fixture);
  auto tampered_plane_receipt = fixture.plane_receipt;
  tampered_plane_receipt.axis_a ^= 1U;
  tampered_plane_receipt.receipt_digest =
      presentation::compute_plane_receipt_digest(tampered_plane_receipt);
  request.plane_receipt = &tampered_plane_receipt;
  expect(presentation::build_presentation_descriptor(request, sentinel) ==
             presentation::StatusV1::InvalidPlaneReceipt && sentinel == before,
         "tampered plane receipt rejects atomically");

  request = request_for(fixture);
  request.control.maximum_work_units = 1U;
  expect(presentation::build_presentation_descriptor(request, sentinel) ==
             presentation::StatusV1::WorkBudgetExceeded && sentinel == before,
         "work budget rejects without partial publication");

  request = request_for(fixture);
  request.control.cancel_after_work_units = 1U;
  expect(presentation::build_presentation_descriptor(request, sentinel) ==
             presentation::StatusV1::Cancelled && sentinel == before,
         "deterministic cancellation rejects without partial publication");

  request = request_for(fixture);
  std::atomic_bool cancelled{true};
  request.control.cancel_requested = &cancelled;
  expect(presentation::build_presentation_descriptor(request, sentinel) ==
             presentation::StatusV1::Cancelled && sentinel == before,
         "pre-cancelled presentation publishes nothing");
}

void test_seed_domain_changes_output() {
  const auto left_fixture = make_fixture(UINT64_C(0x1111111111111111));
  const auto right_fixture = make_fixture(UINT64_C(0x2222222222222222));
  presentation::PresentationDescriptorV1 left{};
  presentation::PresentationDescriptorV1 right{};
  expect(presentation::build_presentation_descriptor(request_for(left_fixture),
                                                     left) ==
             presentation::StatusV1::Valid &&
             presentation::build_presentation_descriptor(
                 request_for(right_fixture), right) ==
                 presentation::StatusV1::Valid &&
             left.descriptor_digest != right.descriptor_digest,
         "domain-separated seed changes procedural presentation");
}

} // namespace

int main() {
  test_valid_deterministic_mobius_descriptor();
  test_color_ablation_preserves_semantics();
  test_receipts_and_copy_commit_fail_closed();
  test_seed_domain_changes_output();
  if (failures != 0) {
    std::cerr << failures << " procedural palette adapter test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "procedural palette/world adapter tests passed\n";
  return EXIT_SUCCESS;
}
