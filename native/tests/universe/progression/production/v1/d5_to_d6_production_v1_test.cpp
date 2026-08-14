#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string_view>

#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"

namespace {

namespace high = latticewake::universe::progression::high_dimensions;
namespace progression = latticewake::universe::progression;
namespace production =
    latticewake::universe::progression::production::v1;

int failures = 0;

void expect(const bool condition, const std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

void test_exact_live_d5_predecessor_and_negative_control() {
  const auto d5 = progression::make_d5_live_product_fixture();
  progression::MandatoryAxisAdmission d5_admission{};
  expect(progression::admit_mandatory_axis_policy(d5, d5_admission) ==
             progression::MandatoryAxisStatus::Valid,
         "live D5 product fixture admits");

  const auto bridge = production::make_d5_to_d6_schema_bridge_v1();
  expect(bridge.predecessor_schema == d5.successor_schema,
         "production bridge predecessor is exactly live D5 successor schema");
  expect(bridge.predecessor_policy_digest == d5.policy_digest,
         "production bridge pins live D5 policy digest");
  expect(bridge.predecessor_heads == d5.heads,
         "production bridge pins live D5 authority heads");
  expect(bridge.predecessor_schema.dimension == 5U &&
             bridge.successor_schema.dimension == 6U,
         "bridge dimensions are D5 to D6");

  const auto stock_d6 = high::make_high_dimension_fixture(6U);
  high::HighDimensionAdmission stock_admission{};
  expect(high::admit_high_dimension_policy(stock_d6, stock_admission) ==
             high::HighDimensionStatus::Valid,
         "source-local stock D6 fixture remains independently valid");
  expect(stock_d6.predecessor_schema != d5.successor_schema,
         "source-local stock D6 still rejects live D5 by exact schema mismatch");
}

void test_deterministic_policy_and_world_pins() {
  const auto d5 = progression::make_d5_live_product_fixture();
  const auto first = production::make_d6_production_policy_v1();
  const auto second = production::make_d6_production_policy_v1();
  expect(production::admit_d6_production_policy_v1(first) ==
             production::D6ProductionStatusV1::Valid,
         "production D6 policy admits");
  expect(first == second, "production D6 policy is deterministic");
  expect(first.policy_digest != 0U && first.policy_digest == second.policy_digest,
         "production policy digest is deterministic and nonzero");
  expect(first.bridge.bridge_digest != 0U &&
             first.bridge.bridge_digest ==
                 production::compute_d5_to_d6_schema_bridge_v1_digest(
                     first.bridge),
         "bridge digest is canonical and self-consistent");
  expect(first.policy.successor_schema.dimension == 6U &&
             first.policy.successor_schema.axis_ids[5] == 1006U &&
             first.policy.added_axis.axis_index == 5U,
         "D6 policy adds a literal sixth axis");
  const latticewake::universe::TopologyNode *d5_objective = nullptr;
  const high::HighDimensionNode *d6_start = nullptr;
  for (std::size_t index = 0U; index < d5.node_count; ++index)
    if (d5.nodes[index].id == d5.objective_node_id)
      d5_objective = &d5.nodes[index];
  for (std::size_t index = 0U; index < first.policy.node_count; ++index)
    if (first.policy.nodes[index].id == first.policy.start_node_id)
      d6_start = &first.policy.nodes[index];
  expect(d5_objective != nullptr && d6_start != nullptr,
         "predecessor objective and successor start are explicit nodes");
  for (std::size_t axis = 0U; axis < 5U; ++axis) {
    expect(first.policy.predecessor_schema.axis_ids[axis] ==
               first.policy.successor_schema.axis_ids[axis] &&
               first.policy.predecessor_schema.bounds[axis] ==
                   first.policy.successor_schema.bounds[axis],
           "D5 prefix is preserved in the D6 successor");
    expect(d5_objective != nullptr && d6_start != nullptr &&
               d6_start->coordinate.axes[axis] ==
                   d5_objective->coordinate.axes[axis],
           "D6 start preserves the completed D5 x1-x5 coordinate prefix");
  }
  expect(d6_start != nullptr &&
             d6_start->coordinate.axes[5] ==
                 first.policy.added_axis.spawn_coordinate,
         "D6 start introduces only x6 at the admitted spawn coordinate");
  expect(first.substrate.dimension == 6U &&
             first.substrate.manifest_digest != 0U &&
             first.substrate_pins.manifest_digest ==
                 first.substrate.manifest_digest &&
             first.substrate_pins.generator_identity ==
                 first.substrate.generator_identity &&
             first.substrate_pins.policy_digest == first.admission.policy_digest,
         "world-substrate manifest and pins are bound");
  expect(first.policy.mechanic == high::EscalationMechanic::OrderedSeamComposition &&
             first.policy.projection.counterplay ==
                 high::ProjectionCounterplay::InspectThenCommit &&
             first.policy.projection.hidden_axis_mask == 0x38U,
         "mechanic and readable projection pins are explicit");

  production::D6ProductionCanonicalBytesV1 first_bytes{};
  production::D6ProductionCanonicalBytesV1 second_bytes{};
  expect(production::encode_d6_production_policy_v1(first, first_bytes) &&
             production::encode_d6_production_policy_v1(second, second_bytes) &&
             first_bytes == second_bytes,
         "policy canonical encoding is stable");
  expect(first_bytes.size > 8U &&
             static_cast<std::uint8_t>(first_bytes.bytes[0]) == 0x31U &&
             static_cast<std::uint8_t>(first_bytes.bytes[1]) == 0x56U &&
             static_cast<std::uint8_t>(first_bytes.bytes[2]) == 0x56U &&
             static_cast<std::uint8_t>(first_bytes.bytes[3]) == 0x52U,
         "canonical domain fields are little endian");
}

void test_failure_atomicity_and_digest_binding() {
  production::D6ProductionPolicyV1 sentinel{};
  sentinel.version = 91U;
  sentinel.policy_digest = 92U;
  sentinel.bridge.predecessor_policy_digest = 93U;
  const auto before = sentinel;

  std::atomic_bool cancelled{true};
  expect(production::build_d6_production_policy_v1(
             {.cancel_requested = &cancelled}, sentinel) ==
             production::D6ProductionStatusV1::Cancelled,
         "pre-cancelled build fails closed");
  expect(sentinel == before,
         "pre-cancelled build leaves output byte-for-byte unchanged");

  expect(production::build_d6_production_policy_v1(
             {.cancel_after_work_units = 1U}, sentinel) ==
             production::D6ProductionStatusV1::WorkBudgetExceeded,
         "bounded work request fails closed at deterministic boundary");
  expect(sentinel == before,
         "bounded work failure leaves output byte-for-byte unchanged");

  auto policy = production::make_d6_production_policy_v1();
  const auto digest = production::compute_d6_production_policy_v1_digest(policy);
  ++policy.policy.projection.counterplay_window_ticks;
  expect(production::compute_d6_production_policy_v1_digest(policy) != digest,
         "canonical digest binds projection policy fields");

  auto bridge = production::make_d5_to_d6_schema_bridge_v1();
  const auto bridge_digest =
      production::compute_d5_to_d6_schema_bridge_v1_digest(bridge);
  ++bridge.successor_schema.bounds[5].maximum;
  expect(production::compute_d5_to_d6_schema_bridge_v1_digest(bridge) !=
             bridge_digest,
         "bridge digest binds sixth-axis schema bounds");
}

void test_legacy_fixture_is_not_mutated() {
  const auto before = high::make_high_dimension_fixture(6U);
  const auto production_policy = production::make_d6_production_policy_v1();
  (void)production_policy;
  const auto after = high::make_high_dimension_fixture(6U);
  expect(high::high_dimension_policy_equal(before, after),
         "production construction does not mutate source-local D6 fixture");
}

} // namespace

int main() {
  test_exact_live_d5_predecessor_and_negative_control();
  test_deterministic_policy_and_world_pins();
  test_failure_atomicity_and_digest_binding();
  test_legacy_fixture_is_not_mutated();
  if (failures != 0) {
    std::cerr << failures << " D5 to D6 production bridge assertions failed\n";
    return 1;
  }
  std::cout << "D5 to D6 production bridge checks passed\n";
  return 0;
}
