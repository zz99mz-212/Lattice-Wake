#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string_view>

#include "content/catalog/d4_fixture.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace allocation_control {
bool fail = false;
}

void *operator new(std::size_t size) {
  if (allocation_control::fail)
    throw std::bad_alloc();
  if (void *memory = std::malloc(size))
    return memory;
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

namespace catalog = latticewake::content::catalog;
namespace progression = latticewake::universe::progression;
namespace high = latticewake::universe::progression::high_dimensions;
namespace worldgen = latticewake::universe::worldgen;
using namespace latticewake::universe;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

catalog::Catalog admitted_catalog() {
  const auto cooked = catalog::make_d4_fixture();
  catalog::Catalog admitted{};
  expect(catalog::admit(cooked, admitted) == catalog::AdmissionStatus::Valid,
         "expanded D4 content fixture admits");
  return admitted;
}

AxisSchema d4_schema() {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < 4U; ++axis) {
    ids[axis] = 1001U + axis;
    bounds[axis] = {-4, 4};
  }
  SchemaStatus status{};
  const auto schema =
      make_axis_schema(4U, 7004U, 8004U, 4U, 1U, 2U, ids, bounds, status);
  expect(status == SchemaStatus::Valid, "D4 world-generation schema admits");
  return schema;
}

worldgen::WorldGenerationRequest request_for(const AxisSchema &schema,
                                             std::uint64_t seed) {
  return {
      .schema = schema,
      .world_seed = seed,
      .budget =
          {
              .maximum_nodes =
                  static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
              .maximum_edges =
                  static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
              .maximum_placements =
                  static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
              .maximum_work_units = 10000U,
          },
  };
}

worldgen::ProgressionProof
proof_for(std::uint8_t dimension, const progression::MandatoryAxisPolicy &d5,
          const high::HighDimensionPolicy *high_policy) {
  if (dimension == 4U)
    return {};
  if (dimension == 5U)
    return {.d5_policy = &d5};
  return {.high_policy = high_policy};
}

void test_d4_through_d12_generation_and_admission() {
  const auto content = admitted_catalog();
  const auto d5 = progression::make_d5_mandatory_axis_fixture();
  const auto high_policies = high::make_all_high_dimension_fixtures();
  constexpr std::array<std::uint64_t, 9U> expected_digests{
      UINT64_C(9374380112259939067),  UINT64_C(6525856834506651428),
      UINT64_C(7202004769192818657),  UINT64_C(12416819786051530782),
      UINT64_C(7221896994766388364),  UINT64_C(9688129628874121376),
      UINT64_C(13900525340706155947), UINT64_C(13455491372889758247),
      UINT64_C(1938899962479182765),
  };
  constexpr std::array<std::size_t, 9U> expected_sizes{
      1515U, 1700U, 1876U, 2056U, 2235U, 2402U, 2591U, 2753U, 2940U,
  };
  std::array<std::uint64_t, 9U> digests{};
  std::array<std::size_t, 9U> canonical_sizes{};

  for (std::uint8_t dimension = 4U; dimension <= 12U; ++dimension) {
    const auto &schema =
        dimension == 4U
            ? d4_schema()
            : (dimension == 5U
                   ? d5.successor_schema
                   : high_policies[static_cast<std::size_t>(dimension - 6U)]
                         .successor_schema);
    const auto proof =
        proof_for(dimension, d5,
                  dimension >= 6U
                      ? &high_policies[static_cast<std::size_t>(dimension - 6U)]
                      : nullptr);
    const auto request =
        request_for(schema, UINT64_C(0x1234000000000000) | dimension);
    worldgen::WorldCandidate candidate{};
    const auto status =
        worldgen::generate_world_candidate(request, content, proof, candidate);
    expect(status == worldgen::WorldgenStatus::Valid,
           "D4-D12 candidate generation succeeds");
    if (status != worldgen::WorldgenStatus::Valid) {
      std::cerr << "D" << static_cast<unsigned>(dimension)
                << " generation status=" << static_cast<unsigned>(status)
                << '\n';
      continue;
    }
    expect(candidate.node_count == dimension + 1U &&
               candidate.edge_count == dimension &&
               candidate.placement_count == worldgen::kRequiredPlacementCount,
           "candidate resident work scales with D, not bounds hypervolume");
    expect(candidate.mandatory_axis_mask ==
               static_cast<std::uint16_t>((UINT16_C(1) << dimension) - 1U),
           "every active axis is declared mandatory");
    SparseTopology full_topology(schema);
    bool full_topology_valid = true;
    for (std::size_t index = 0; index < candidate.node_count; ++index) {
      full_topology_valid = full_topology_valid &&
                            full_topology.add_node(candidate.nodes[index]) ==
                                TopologyStatus::Valid;
    }
    for (std::size_t index = 0; index < candidate.edge_count; ++index) {
      full_topology_valid =
          full_topology_valid &&
          full_topology.add_ordinary_edge(candidate.edges[index]) ==
              TopologyStatus::Valid;
    }
    expect(full_topology_valid &&
               full_topology.reachable(candidate.start_node_id,
                                       candidate.objective_node_id),
           "generated candidate admits through the full SparseTopology API");
    bool every_ablation_disconnects = true;
    for (std::uint8_t removed_axis = 0U; removed_axis < dimension;
         ++removed_axis) {
      SparseTopology ablated(schema);
      for (std::size_t index = 0; index < candidate.node_count; ++index) {
        every_ablation_disconnects =
            every_ablation_disconnects &&
            ablated.add_node(candidate.nodes[index]) == TopologyStatus::Valid;
      }
      for (std::size_t index = 0; index < candidate.edge_count; ++index) {
        const auto *left =
            full_topology.find_node(candidate.edges[index].endpoint_a);
        const auto *right =
            full_topology.find_node(candidate.edges[index].endpoint_b);
        std::uint8_t axis = 0U;
        std::int8_t sign = 0;
        every_ablation_disconnects =
            every_ablation_disconnects && left != nullptr && right != nullptr &&
            validate_ordinary_adjacency(schema, left->coordinate,
                                        right->coordinate, axis,
                                        sign) == TopologyStatus::Valid;
        if (axis != removed_axis) {
          every_ablation_disconnects =
              every_ablation_disconnects &&
              ablated.add_ordinary_edge(candidate.edges[index]) ==
                  TopologyStatus::Valid;
        }
      }
      every_ablation_disconnects =
          every_ablation_disconnects &&
          !ablated.reachable(candidate.start_node_id,
                             candidate.objective_node_id);
    }
    expect(every_ablation_disconnects,
           "explicit D4-D12 SparseTopology ablations disconnect the objective");
    expect(candidate.placements[0].kind == worldgen::PlacementKind::Fountain &&
               candidate.placements[0].node_id == candidate.start_node_id &&
               candidate.placements[1].kind ==
                   worldgen::PlacementKind::Shelter &&
               candidate.placements[4].kind ==
                   worldgen::PlacementKind::BossArena &&
               candidate.placements[5].kind ==
                   worldgen::PlacementKind::QuestObjective &&
               candidate.placements[5].node_id == candidate.objective_node_id &&
               candidate.placements[6].kind ==
                   worldgen::PlacementKind::WeatherZone,
           "recovery, boss, quest, and weather placements are explicit");
    worldgen::WorldAdmission admission{};
    expect(
        worldgen::admit_world_candidate(candidate, content, proof, admission) ==
                worldgen::WorldgenStatus::Valid &&
            admission.axis_ablation_proofs == dimension &&
            admission.reachable_nodes == candidate.node_count &&
            admission.evidence_head != 0U &&
            admission.logical_resident_bytes < 16U * 1024U &&
            worldgen::world_admission_matches(admission, candidate, content,
                                              proof),
        "admission proves reachability, each axis ablation, and receipt "
        "identity");
    worldgen::WorldCandidate repeated{};
    expect(
        worldgen::generate_world_candidate(request, content, proof, repeated) ==
                worldgen::WorldgenStatus::Valid &&
            repeated.candidate_digest == candidate.candidate_digest,
        "same request reproduces the same canonical identity");
    worldgen::WorldCanonicalBytes left{};
    worldgen::WorldCanonicalBytes right{};
    expect(worldgen::encode_world_candidate(candidate, left) &&
               worldgen::encode_world_candidate(repeated, right) &&
               left == right && left.size > 4U &&
               std::to_integer<std::uint8_t>(left.bytes[0]) == 1U &&
               std::to_integer<std::uint8_t>(left.bytes[1]) == 0U &&
               std::to_integer<std::uint8_t>(left.bytes[2]) == 0U &&
               std::to_integer<std::uint8_t>(left.bytes[3]) == 0U,
           "canonical receipt is deterministic versioned little endian");
    digests[dimension - 4U] = candidate.candidate_digest;
    canonical_sizes[dimension - 4U] = left.size;
    expect(candidate.generation_work.node_candidates == candidate.node_count &&
               candidate.generation_work.edge_candidates ==
                   candidate.edge_count &&
               candidate.generation_work.work_units < 1000U &&
               admission.validation_work_units < 1000U,
           "bounded work counters stay linear under the D4-D12 contract");
  }

  for (std::size_t index = 1; index < digests.size(); ++index) {
    expect(digests[index] != 0U && digests[index] != digests[index - 1U] &&
               canonical_sizes[index] > canonical_sizes[index - 1U],
           "dimension changes canonical topology and receipt size");
  }
  expect(digests == expected_digests && canonical_sizes == expected_sizes,
         "D4-D12 canonical little-endian receipt vectors remain frozen");
}

void test_seed_domains_and_topology_change() {
  const auto content = admitted_catalog();
  const auto schema = d4_schema();
  worldgen::WorldCandidate left{};
  worldgen::WorldCandidate right{};
  expect(worldgen::generate_world_candidate(request_for(schema, 11U), content,
                                            {}, left) ==
                 worldgen::WorldgenStatus::Valid &&
             worldgen::generate_world_candidate(request_for(schema, 12U),
                                                content, {}, right) ==
                 worldgen::WorldgenStatus::Valid,
         "two seed domains generate");
  expect(left.topology_domain_seed != left.content_domain_seed &&
             right.topology_domain_seed != right.content_domain_seed &&
             left.candidate_digest != right.candidate_digest,
         "topology and content streams are domain separated");
  bool coordinate_changed = false;
  for (std::size_t index = 1U; index + 1U < left.node_count; ++index) {
    coordinate_changed =
        coordinate_changed ||
        left.nodes[index].coordinate.axes != right.nodes[index].coordinate.axes;
  }
  expect(coordinate_changed,
         "different topology seeds change the axial route permutation");
}

void test_product_d5_worldgen_receipt_link() {
  const auto content = admitted_catalog();
  const auto policy = progression::make_d5_live_product_fixture();
  const auto contract = progression::d5_live_product_contract();
  progression::MandatoryAxisAdmission policy_admission{};
  expect(progression::admit_mandatory_axis_policy(policy, policy_admission) ==
             progression::MandatoryAxisStatus::Valid,
         "product D5 policy admits before world generation");
  const auto request =
      request_for(policy.successor_schema, contract.world_seed);
  worldgen::WorldCandidate candidate{};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(
      worldgen::generate_world_candidate(request, content, proof, candidate) ==
          worldgen::WorldgenStatus::Valid,
      "product D5 seed generates a deterministic streamed-world proposal");
  worldgen::WorldAdmission admission{};
  expect(
      worldgen::admit_world_candidate(candidate, content, proof, admission) ==
              worldgen::WorldgenStatus::Valid &&
          worldgen::world_admission_matches(admission, candidate, content,
                                            proof),
      "product D5 world proposal receives a reproducible admission");
  expect(policy.policy_digest == UINT64_C(7823915943748405833) &&
             candidate.candidate_digest == contract.world_candidate_digest &&
             admission.evidence_head ==
                 contract.world_admission_evidence_head &&
             candidate.content_head == contract.content_head &&
             admission.axis_ablation_proofs == 5U,
         "product policy, content, world candidate, admission, and all-axis "
         "ablation vectors are frozen");

  progression::D5ProductWorldgenLink link{};
  expect(progression::bind_verified_d5_product_worldgen(
             policy, policy_admission, candidate, admission, content, link) ==
                 progression::D5ProductWorldgenLinkStatus::Bound &&
             link.topology_authority ==
                 progression::D5CutoverTopologyAuthority::MandatoryAxisPolicy &&
             link.policy_topology_head == policy.heads.topology_head &&
             link.world_candidate_digest == candidate.candidate_digest &&
             link.world_admission_evidence_head == admission.evidence_head &&
             candidate.start_node_id != policy.start_node_id,
         "worldgen is receipt-linked while policy nodes remain the sole "
         "cutover topology");

  auto altered_candidate = candidate;
  altered_candidate.mandatory_axis_mask &=
      static_cast<std::uint16_t>(~(UINT16_C(1) << 4U));
  auto sentinel = link;
  ++sentinel.world_seed;
  const auto sentinel_before = sentinel;
  expect(
      progression::bind_d5_product_worldgen_receipt(
          policy, policy_admission, altered_candidate, admission, sentinel) ==
              progression::D5ProductWorldgenLinkStatus::ForeignWorldCandidate &&
          sentinel == sentinel_before,
      "x5 ablation rejects product linkage without publishing output");

  auto altered_admission = admission;
  ++altered_admission.evidence_head;
  expect(
      progression::bind_verified_d5_product_worldgen(
          policy, policy_admission, candidate, altered_admission, content,
          sentinel) ==
              progression::D5ProductWorldgenLinkStatus::ForeignWorldAdmission &&
          sentinel == sentinel_before,
      "foreign world-admission evidence rejects atomically");

  altered_admission = admission;
  altered_admission.canonical_candidate.bytes[0] ^= std::byte{1};
  expect(
      progression::bind_verified_d5_product_worldgen(
          policy, policy_admission, candidate, altered_admission, content,
          sentinel) ==
              progression::D5ProductWorldgenLinkStatus::ForeignWorldAdmission &&
          sentinel == sentinel_before,
      "worldgen canonical-byte tampering rejects before receipt linkage");
}

void test_failures_are_closed_and_atomic() {
  const auto content = admitted_catalog();
  const auto schema = d4_schema();
  const auto request = request_for(schema, 77U);
  worldgen::WorldCandidate candidate{};
  expect(worldgen::generate_world_candidate(request, content, {}, candidate) ==
             worldgen::WorldgenStatus::Valid,
         "baseline candidate for negative controls generates");

  std::atomic_bool cancelled{true};
  worldgen::WorldCandidate untouched{};
  untouched.world_seed = 999U;
  const auto untouched_before = untouched;
  expect(worldgen::generate_world_candidate(request, content, {}, untouched,
                                            {.cancel_requested = &cancelled}) ==
                 worldgen::WorldgenStatus::Cancelled &&
             untouched.world_seed == untouched_before.world_seed,
         "cancelled generation does not publish a partial candidate");

  worldgen::WorldCandidate deadline_output{};
  deadline_output.world_seed = 998U;
  expect(worldgen::generate_world_candidate(request, content, {},
                                            deadline_output,
                                            {.maximum_work_units = 1U}) ==
                 worldgen::WorldgenStatus::DeadlineExceeded &&
             deadline_output.world_seed == 998U,
         "work deadline does not publish a partial candidate");

  auto corrupted = candidate;
  corrupted.nodes[corrupted.node_count].id = 42U;
  worldgen::WorldAdmission admission{};
  admission.evidence_head = 777U;
  expect(worldgen::admit_world_candidate(corrupted, content, {}, admission) ==
                 worldgen::WorldgenStatus::DirtyInactiveRecord &&
             admission.evidence_head == 777U,
         "inactive record smuggling rejects atomically");

  corrupted = candidate;
  corrupted.mandatory_axis_mask &= static_cast<std::uint16_t>(~UINT16_C(1));
  expect(worldgen::admit_world_candidate(corrupted, content, {}, admission) ==
                 worldgen::WorldgenStatus::MandatoryAxisAblationFailed &&
             admission.evidence_head == 777U,
         "decorative-axis declaration cannot pass admission");

  corrupted = candidate;
  corrupted.candidate_digest ^= 1U;
  expect(worldgen::admit_world_candidate(corrupted, content, {}, admission) ==
                 worldgen::WorldgenStatus::CandidateDigestMismatch &&
             admission.evidence_head == 777U,
         "candidate mutation invalidates the canonical receipt atomically");

  worldgen::WorldAdmission deadline_admission{};
  deadline_admission.evidence_head = 776U;
  expect(worldgen::admit_world_candidate(candidate, content, {},
                                         deadline_admission,
                                         {.maximum_work_units = 1U}) ==
                 worldgen::WorldgenStatus::DeadlineExceeded &&
             deadline_admission.evidence_head == 776U,
         "admission deadline preserves the prior receipt atomically");
  worldgen::WorldAdmission cancelled_admission{};
  cancelled_admission.evidence_head = 775U;
  expect(worldgen::admit_world_candidate(candidate, content, {},
                                         cancelled_admission,
                                         {.cancel_requested = &cancelled}) ==
                 worldgen::WorldgenStatus::Cancelled &&
             cancelled_admission.evidence_head == 775U,
         "cancelled admission preserves the prior receipt atomically");

  auto empty_content = content;
  empty_content.entry_count = 0U;
  expect(worldgen::generate_world_candidate(request, empty_content, {},
                                            untouched) ==
             worldgen::WorldgenStatus::InvalidContentCatalog,
         "missing content authority rejects before topology publication");

  const auto high_policy = high::make_high_dimension_fixture(6U);
  auto high_request = request_for(high_policy.successor_schema, 88U);
  expect(worldgen::generate_world_candidate(high_request, content, {},
                                            untouched) ==
             worldgen::WorldgenStatus::MissingProgressionProof,
         "D6 cannot generate without its admitted progression proof");
}

void test_allocation_free_hot_path_and_resource_envelope() {
  const auto content = admitted_catalog();
  const auto schema = d4_schema();
  const auto request = request_for(schema, 101U);
  worldgen::WorldCandidate candidate{};
  bool threw = false;
  allocation_control::fail = true;
  try {
    const auto generated =
        worldgen::generate_world_candidate(request, content, {}, candidate);
    worldgen::WorldAdmission admission{};
    const auto admitted =
        generated == worldgen::WorldgenStatus::Valid
            ? worldgen::admit_world_candidate(candidate, content, {}, admission)
            : generated;
    expect(generated == worldgen::WorldgenStatus::Valid &&
               admitted == worldgen::WorldgenStatus::Valid,
           "generation and admission succeed while heap allocation is denied");
  } catch (const std::bad_alloc &) {
    threw = true;
  }
  allocation_control::fail = false;
  expect(!threw, "world-generation hot path performs no dynamic allocation");
  expect(sizeof(worldgen::WorldCandidate) < 32U * 1024U &&
             sizeof(worldgen::WorldAdmission) < 48U * 1024U &&
             sizeof(SparseTopology) < 32U * 1024U,
         "resident fixed-capacity objects fit the declared stack envelope");
  std::cout << "worldgen resources: candidate="
            << sizeof(worldgen::WorldCandidate)
            << " admission=" << sizeof(worldgen::WorldAdmission)
            << " sparse_topology=" << sizeof(SparseTopology)
            << " generated_work=" << candidate.generation_work.work_units
            << '\n';
}

} // namespace

int main() {
  test_d4_through_d12_generation_and_admission();
  test_seed_domains_and_topology_change();
  test_product_d5_worldgen_receipt_link();
  test_failures_are_closed_and_atomic();
  test_allocation_free_hot_path_and_resource_envelope();
  if (failures != 0) {
    std::cerr << failures << " sparse world-generation test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "D4-D12 sparse world-generation tests passed\n";
  return EXIT_SUCCESS;
}
