#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
#include <utility>

#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"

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

namespace high = latticewake::universe::progression::high_dimensions;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

void resign(high::HighDimensionPolicy &policy) {
  policy.policy_digest = 0U;
  policy.policy_digest = high::compute_high_dimension_policy_digest(policy);
}

high::HighDimensionStatus status_for(const high::HighDimensionPolicy &policy) {
  high::HighDimensionAdmission ignored{};
  return high::admit_high_dimension_policy(policy, ignored);
}

void test_every_dimension_is_operational() {
  constexpr std::array<std::uint16_t, high::kHighDimensionPolicyCount>
      expected_planes{15U, 21U, 28U, 36U, 45U, 55U, 66U};
  constexpr std::array<std::uint32_t, high::kHighDimensionPolicyCount>
      expected_resident_bytes{1252U, 700U, 1380U, 1104U, 1508U, 1572U, 2606U};
  // These vectors freeze the version-1 little-endian policy format.
  constexpr std::array<std::uint64_t, high::kHighDimensionPolicyCount>
      expected_digests{
          UINT64_C(18248601276702860252), UINT64_C(18148428906777098077),
          UINT64_C(3545146815349350674),  UINT64_C(1181392881082525083),
          UINT64_C(688595414555561902),   UINT64_C(2257718687774133603),
          UINT64_C(3445301464175979375),
      };
  const auto fixtures = high::make_all_high_dimension_fixtures();
  for (std::size_t index = 0; index < fixtures.size(); ++index) {
    const auto dimension = static_cast<std::uint8_t>(index + 6U);
    const auto &policy = fixtures[index];
    high::HighDimensionAdmission admission{};
    const auto admission_status =
        high::admit_high_dimension_policy(policy, admission);
    expect(policy.policy_digest != 0U, "fixture has a canonical identity");
    expect(admission_status == high::HighDimensionStatus::Valid,
           "D6-D12 fixture admits");
    if (admission_status != high::HighDimensionStatus::Valid) {
      std::cerr << "D" << static_cast<unsigned>(dimension)
                << " status=" << static_cast<unsigned>(admission_status)
                << '\n';
    }
    expect(admission.dimension == dimension &&
               admission.policy_digest == policy.policy_digest &&
               admission.evidence_head != 0U &&
               high::high_dimension_admission_matches(admission, policy),
           "admission binds dimension, policy, and complete receipt");
    expect(policy.predecessor_schema.dimension + 1U == dimension &&
               policy.added_axis.axis_index == dimension - 1U &&
               policy.added_axis.axis_id ==
                   policy.successor_schema.axis_ids[dimension - 1U] &&
               policy.added_axis.spatial_unit_id ==
                   policy.successor_schema.spatial_unit_id &&
               policy.added_axis.reference_frame_id ==
                   policy.successor_schema.reference_frame_id &&
               !high::axis_gameplay_meaning(policy.added_axis.meaning).empty(),
           "added axis declares literal units, bounds, frame, and gameplay "
           "meaning");
    expect(policy.added_axis.spawn_coordinate == 0 &&
               policy.added_axis.objective_coordinate == 1 &&
               admission.objective_reachable &&
               admission.fixed_slice_unreachable &&
               admission.quotient_collision,
           "objective requires leaving the predecessor-coordinate slice");
    expect(
        admission.route_metrics[0].added_axis_steps > 0U &&
            admission.route_metrics[1].added_axis_steps > 0U &&
            admission.route_metrics[0].transit_ticks <
                admission.route_metrics[1].transit_ticks &&
            admission.route_metrics[0].energy_cost >
                admission.route_metrics[1].energy_cost &&
            admission.route_metrics[0].maximum_risk_basis_points >
                admission.route_metrics[1].maximum_risk_basis_points,
        "both routes use the added axis with fast-risky/safe-slow tradeoffs");
    expect(
        policy.storage.plane_count == expected_planes[index] &&
            policy.storage.resident_coordinate_bytes ==
                static_cast<std::uint32_t>(policy.node_count) * dimension *
                    8U &&
            policy.storage.reserved_coordinate_bytes ==
                static_cast<std::uint32_t>(policy.node_count) * 12U * 8U &&
            admission.resident_bytes == expected_resident_bytes[index] &&
            admission.canonical_policy.size == 5535U &&
            admission.resident_bytes <= policy.storage.maximum_resident_bytes &&
            admission.canonical_policy.size <=
                policy.storage.maximum_canonical_policy_bytes,
        "storage is linear in resident records and remains within fixed caps");
    expect(policy.projection.required_route_previews == 2U &&
               policy.projection.maximum_simultaneous_choices == 2U &&
               (policy.projection.hidden_axis_mask &
                (UINT16_C(1) << policy.added_axis.axis_index)) != 0U &&
               (policy.projection.disclosure_flags &
                high::HighProjectionLowFidelityTable) != 0U,
           "lossy 3D projection discloses both routes and a table fallback");
    expect(policy.transitions[0].preview_schema_id ==
                   policy.projection.schema_id &&
               policy.transitions[0].preview_lifetime_ticks <=
                   policy.projection.counterplay_window_ticks &&
               policy.transitions[0].ai_affordance ==
                   latticewake::universe::AiAffordance::PreviewAndUse &&
               policy.transitions[0].occupancy_policy ==
                   latticewake::universe::OccupancyPolicy::Reject,
           "seam route declares preview, AI affordance, and collision policy");
    expect(policy.policy_digest == expected_digests[index],
           "canonical digest vector remains frozen");
    if (policy.policy_digest != expected_digests[index]) {
      std::cerr << "D" << static_cast<unsigned>(dimension)
                << " digest=" << policy.policy_digest
                << " bytes=" << admission.canonical_policy.size << '\n';
    }

    auto ablated = policy;
    ablated.added_axis.objective_coordinate =
        ablated.added_axis.spawn_coordinate;
    resign(ablated);
    expect(status_for(ablated) ==
               high::HighDimensionStatus::InvalidAxisContract,
           "axis ablation cannot retain a valid objective contract");
  }
}

void test_mechanic_specific_proofs() {
  const auto d6 = high::make_high_dimension_fixture(6U);
  expect(d6.routes[0].step_count == 4U && d6.routes[1].step_count == 4U,
         "D6 fixture composes reversed seam-plane orders");

  const auto d8 = high::make_high_dimension_fixture(8U);
  expect(d8.routes[0].expected_metrics.fold_count >= 4U &&
             d8.routes[1].expected_metrics.fold_count >= 4U,
         "D8 fixture coordinates two disjoint plane pairs per route");

  const auto d9 = high::make_high_dimension_fixture(9U);
  expect(d9.routes[0].expected_metrics.fold_count == 3U &&
             d9.routes[1].expected_metrics.fold_count == 3U,
         "D9 fixture pins a three-fold route");

  const auto d10 = high::make_high_dimension_fixture(10U);
  expect(d10.routes[0].expected_metrics.fold_count == 4U &&
             d10.routes[1].expected_metrics.fold_count == 4U,
         "D10 fixture requires four transitions");

  const auto d11 = high::make_high_dimension_fixture(11U);
  expect(d11.routes[0].expected_metrics.distinct_cutset_count == 2U &&
             d11.routes[1].expected_metrics.distinct_cutset_count == 2U,
         "D11 fixture exposes two hostile cutsets and a counter-route");

  const auto d12 = high::make_high_dimension_fixture(12U);
  const auto all_axes = static_cast<std::uint16_t>((UINT16_C(1) << 12U) - 1U);
  expect((d12.routes[0].expected_metrics.touched_axis_mask |
          d12.routes[1].expected_metrics.touched_axis_mask) == all_axes &&
             d12.added_axis.required_route_axis_mask == all_axes,
         "D12 final route family exercises every literal axis");

  auto decorative = d12;
  decorative.added_axis.required_route_axis_mask =
      static_cast<std::uint16_t>(all_axes & ~(UINT16_C(1) << 10U));
  decorative.transitions[8].plane_axis_a = 9U;
  decorative.transitions[8].plane_axis_b = 11U;
  resign(decorative);
  expect(status_for(decorative) != high::HighDimensionStatus::Valid,
         "D12 axis omitted from final route evidence blocks admission");
}

void test_malformed_contracts_fail_closed() {
  auto policy = high::make_high_dimension_fixture(7U);
  policy.heads.topology_head = 0U;
  resign(policy);
  expect(status_for(policy) == high::HighDimensionStatus::InvalidAuthorityHeads,
         "missing authority head rejects");

  policy = high::make_high_dimension_fixture(7U);
  ++policy.predecessor_schema.world_id;
  resign(policy);
  expect(status_for(policy) ==
             high::HighDimensionStatus::InvalidPredecessorSchema,
         "schema payload with stale digest rejects");

  policy = high::make_high_dimension_fixture(7U);
  std::swap(policy.nodes[0], policy.nodes[1]);
  resign(policy);
  expect(status_for(policy) == high::HighDimensionStatus::UnstableRecordOrder,
         "noncanonical node order rejects");

  policy = high::make_high_dimension_fixture(7U);
  std::swap(policy.transitions[0], policy.transitions[1]);
  resign(policy);
  expect(status_for(policy) == high::HighDimensionStatus::UnstableRecordOrder,
         "noncanonical transition order rejects");

  policy = high::make_high_dimension_fixture(7U);
  policy.node_count = std::numeric_limits<std::uint8_t>::max();
  expect(status_for(policy) == high::HighDimensionStatus::CapacityExceeded,
         "oversized resident record count rejects before indexing");

  policy = high::make_high_dimension_fixture(7U);
  policy.nodes.back().id = UINT64_C(1);
  resign(policy);
  expect(status_for(policy) == high::HighDimensionStatus::DirtyInactiveRecord,
         "inactive node payload cannot smuggle canonical state");

  policy = high::make_high_dimension_fixture(7U);
  policy.routes[0].expected_metrics.energy_cost++;
  resign(policy);
  expect(status_for(policy) == high::HighDimensionStatus::RouteMetricsMismatch,
         "authored route totals cannot replace recomputation");

  policy = high::make_high_dimension_fixture(7U);
  policy.transitions[0].ai_affordance =
      latticewake::universe::AiAffordance::Forbidden;
  resign(policy);
  expect(status_for(policy) == high::HighDimensionStatus::InvalidTransition,
         "seam withheld from AI legal-intent preview rejects");

  policy = high::make_high_dimension_fixture(7U);
  policy.projection.hidden_axis_mask = UINT16_C(0x0008);
  resign(policy);
  expect(status_for(policy) ==
             high::HighDimensionStatus::InvalidProjectionContract,
         "projection hiding mandatory cues rejects");

  policy = high::make_high_dimension_fixture(7U);
  --policy.storage.resident_coordinate_bytes;
  resign(policy);
  expect(status_for(policy) ==
             high::HighDimensionStatus::InvalidStorageContract,
         "false sparse-storage accounting rejects");

  policy = high::make_high_dimension_fixture(7U);
  policy.transitions[0].energy_cost = std::numeric_limits<std::uint64_t>::max();
  policy.routes[0].expected_metrics.energy_cost =
      std::numeric_limits<std::uint64_t>::max();
  resign(policy);
  expect(status_for(policy) == high::HighDimensionStatus::ArithmeticOverflow,
         "route accumulation overflow rejects without wrapping");
}

void test_canonical_identity_atomicity_and_no_heap() {
  const auto policy = high::make_high_dimension_fixture(12U);
  const auto repeated = high::make_high_dimension_fixture(12U);
  high::HighDimensionCanonicalBytes first_bytes{};
  high::HighDimensionCanonicalBytes repeated_bytes{};
  expect(high::encode_high_dimension_policy(policy, first_bytes) &&
             high::encode_high_dimension_policy(repeated, repeated_bytes) &&
             first_bytes == repeated_bytes &&
             high::high_dimension_policy_equal(policy, repeated),
         "canonical little-endian bytes are deterministic");

  auto unequal = policy;
  ++unequal.completion_event_identity;
  unequal.policy_digest = policy.policy_digest;
  expect(!high::high_dimension_policy_equal(policy, unequal) &&
             status_for(unequal) ==
                 high::HighDimensionStatus::PolicyDigestMismatch,
         "equal cached digest cannot substitute for full canonical equality");

  high::HighDimensionAdmission admitted{};
  expect(high::admit_high_dimension_policy(policy, admitted) ==
             high::HighDimensionStatus::Valid,
         "valid policy admits before atomic failure control");
  auto invalid = policy;
  ++invalid.policy_digest;
  auto sentinel = admitted;
  const auto before = sentinel;
  expect(high::admit_high_dimension_policy(invalid, sentinel) ==
                 high::HighDimensionStatus::PolicyDigestMismatch &&
             sentinel == before,
         "failed admission publishes no partial receipt");

  high::HighDimensionAdmission no_heap{};
  allocation_control::fail = true;
  const auto status = high::admit_high_dimension_policy(policy, no_heap);
  allocation_control::fail = false;
  expect(status == high::HighDimensionStatus::Valid && no_heap == admitted,
         "fixed-capacity admission succeeds when heap allocation is denied");
}

} // namespace

int main() {
  test_every_dimension_is_operational();
  test_mechanic_specific_proofs();
  test_malformed_contracts_fail_closed();
  test_canonical_identity_atomicity_and_no_heap();
  if (failures != 0) {
    std::cerr << failures << " high-dimension policy test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "D6-D12 operational progression policy tests passed\n";
  return EXIT_SUCCESS;
}
