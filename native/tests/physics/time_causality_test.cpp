#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <type_traits>

#include "physics/time_causality.hpp"

namespace {

using namespace latticewake::physics;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

UniverseLaw law_for(RationalRate rate, std::uint64_t generation = 7) {
  const auto build = make_universe_law({.law_id = 42,
                                        .generation = generation,
                                        .universe_id = 101,
                                        .world_id = 202,
                                        .reference_frame_id = 303,
                                        .topology_generation = 8,
                                        .ruleset_generation_first = 3,
                                        .ruleset_generation_last = 5,
                                        .law_head = 900,
                                        .proper_time_rate = rate});
  expect(build.status == LawStatus::Valid && build.law.has_value(), "test law admits");
  return *build.law;
}

void test_law_identity_immutability_and_rate_reduction() {
  static_assert(!std::is_copy_assignable_v<UniverseLaw>);
  static_assert(!std::is_move_assignable_v<UniverseLaw>);
  const auto law = law_for({2, 4});
  expect(law.law_id == 42 && law.generation == 7 &&
             law.proper_time_rate == RationalRate{1, 2},
         "law identity persists and exact rational rate reduces canonically");
  expect(make_universe_law({.law_id = 0, .generation = 7,
                            .proper_time_rate = {1, 1}}).status == LawStatus::MissingIdentity,
         "law without stable identity rejects");
  expect(make_universe_law({.law_id = 42, .generation = 0,
                            .proper_time_rate = {1, 1}}).status == LawStatus::MissingIdentity,
         "law without generation rejects");
  auto unsupported_schema = UniverseLawSpec{.law_id = 42, .generation = 7,
      .universe_id = 101, .world_id = 202, .reference_frame_id = 303, .topology_generation = 8,
      .ruleset_generation_first = 3, .ruleset_generation_last = 5, .law_head = 900,
      .schema_version = 99, .proper_time_rate = {1, 1}};
  expect(make_universe_law(unsupported_schema).status ==
             LawStatus::UnsupportedSchemaVersion,
         "unknown law generation schema rejects");
  unsupported_schema.schema_version = kPhysicsLawSchemaVersion;
  unsupported_schema.time_unit = static_cast<TimeUnit>(9);
  expect(make_universe_law(unsupported_schema).status == LawStatus::InvalidTimeUnit,
         "unknown time unit rejects");
  unsupported_schema.time_unit = TimeUnit::SimulationTick;
  unsupported_schema.proper_time_rate = {3, 2};
  const auto bad_rate = make_universe_law(unsupported_schema);
  unsupported_schema.proper_time_rate = {1, 0};
  expect(bad_rate.status == LawStatus::InvalidRate &&
             make_universe_law(unsupported_schema).status == LawStatus::InvalidRate,
         "unsupported or zero-denominator rates reject without approximation");
}

void test_law_applicability_receipts_and_override_rejection() {
  const auto law = law_for({1, 1});
  const LawApplicationContext context{.universe_id = 101, .world_id = 202, .reference_frame_id = 303,
                                      .topology_generation = 8, .ruleset_generation = 4,
                                      .active_law_head = 900};
  const auto receipt = validate_universe_law(law, context);
  expect(receipt.status == LawStatus::Valid && receipt.receipt_digest != 0,
         "validation receipt pins immutable law and exact application context");
  expect(advance_time(law, context, receipt, {}, 1, false).status == TimeAdvanceStatus::Advanced,
         "valid receipt admits time accumulation");
  auto foreign = context;
  foreign.universe_id++;
  expect(validate_universe_law(law, foreign).status == LawStatus::ForeignUniverse,
         "foreign coordinate/frame universe rejects");
  foreign = context;
  foreign.world_id++;
  expect(validate_universe_law(law, foreign).status == LawStatus::ForeignWorld,
         "foreign world rejects");
  foreign = context;
  foreign.reference_frame_id++;
  expect(validate_universe_law(law, foreign).status == LawStatus::ForeignReferenceFrame,
         "foreign coordinate reference frame rejects");
  foreign = context;
  foreign.topology_generation++;
  expect(validate_universe_law(law, foreign).status == LawStatus::StaleTopology,
         "stale topology applicability rejects");
  foreign = context;
  foreign.ruleset_generation = 6;
  expect(validate_universe_law(law, foreign).status == LawStatus::UnsupportedRuleset,
         "outside ruleset applicability range rejects");
  foreign = context;
  foreign.active_law_head++;
  expect(validate_universe_law(law, foreign).status == LawStatus::LawHeadMismatch &&
             advance_time(law, foreign, receipt, {}, 1, false).status == TimeAdvanceStatus::Cancelled,
         "stale receipt or attempted law-head override publishes no time state");
  auto forged = receipt;
  ++forged.receipt_digest;
  expect(advance_time(law, context, forged, {}, 1, false).status == TimeAdvanceStatus::Cancelled,
         "invalid validation receipt cannot authorize an immutable law");
  auto child_spec = UniverseLawSpec{.law_id = 43, .generation = 8,
      .universe_id = 101, .world_id = 202, .reference_frame_id = 303, .topology_generation = 8,
      .ruleset_generation_first = 3, .ruleset_generation_last = 5,
      .parent_law_id = 42, .law_head = 901, .proper_time_rate = {1, 1}};
  const auto child_build = make_universe_law(child_spec);
  expect(child_build.law.has_value() &&
             validate_universe_law(*child_build.law,
                                   {.universe_id = 101, .world_id = 202, .reference_frame_id = 303,
                                    .topology_generation = 8, .ruleset_generation = 4,
                                    .active_parent_law_id = 41, .active_law_head = 901}).status ==
                 LawStatus::ParentLawMismatch,
         "inherited law requires its exact pinned parent rather than ambient override");
}

void test_checked_exact_time_accumulation() {
  const auto half = law_for({1, 2});
  const auto unity = law_for({1, 1});
  const auto twice = law_for({2, 1});
  const auto half_advanced = advance_time(half, {}, 4, false);
  const auto unity_advanced = advance_time(unity, {}, 4, false);
  const auto twice_advanced = advance_time(twice, {}, 4, false);
  expect(half_advanced.status == TimeAdvanceStatus::Advanced &&
             half_advanced.state == TimeState{4, 4} &&
             unity_advanced.state == TimeState{4, 8} &&
             twice_advanced.state == TimeState{4, 16},
         "universe and proper time diverge exactly for all admitted local rates");
  const TimeState before{.universe_ticks = 8, .proper_subticks = 12};
  expect(advance_time(unity, before, 1, true).status == TimeAdvanceStatus::Cancelled &&
             advance_time(unity, before, 1, true).state == before,
         "cancelled time admission publishes no partial accumulation");
  const TimeState near_overflow{.universe_ticks = std::numeric_limits<std::uint64_t>::max(),
                                .proper_subticks = 3};
  const auto overflow = advance_time(unity, near_overflow, 1, false);
  expect(overflow.status == TimeAdvanceStatus::Overflow && overflow.state == near_overflow,
         "time overflow fails closed without wrapping or partial publication");
}

void test_sparse_causal_lower_bounds_and_negative_controls() {
  const std::array<CausalNode, 3> nodes = {{{.id = 10}, {.id = 20}, {.id = 30}}};
  const std::array<CausalEdge, 3> edges = {{
      {.id = 1, .source_node_id = 10, .destination_node_id = 20,
       .transit_kind = CausalEdge::TransitKind::Seam,
       .traversal_delay_ticks = 1, .transit_delay_ticks = 3},
      {.id = 2, .source_node_id = 10, .destination_node_id = 30,
       .transit_kind = CausalEdge::TransitKind::Ordinary,
       .traversal_delay_ticks = 10, .transit_delay_ticks = 0},
      {.id = 3, .source_node_id = 20, .destination_node_id = 30,
       .transit_kind = CausalEdge::TransitKind::Portal,
       .traversal_delay_ticks = 2, .transit_delay_ticks = 0},
  }};
  const CausalGraphView graph{.topology_generation = 8, .nodes = nodes, .edges = edges};
  const CausalRequest request{.topology_generation = 8, .source_event_id = 1,
                              .source_node_id = 10, .cause_tick = 100};
  const auto first = propagate_causality(graph, request);
  const auto second = propagate_causality(graph, request);
  expect(first.status == CausalityStatus::Ready && first == second && first.arrival_count == 3 &&
             first.arrivals[0] == CausalArrival{10, 100} &&
             first.arrivals[1] == CausalArrival{20, 104} &&
             first.arrivals[2] == CausalArrival{30, 106},
         "nonnegative seam delay establishes a deterministic causal lower bound");
  expect(validate_effect_time(first, 30, 105) == CausalityStatus::EffectBeforeCause &&
             validate_effect_time(first, 30, 106) == CausalityStatus::Ready,
         "effect cannot publish before its cause reaches the seam destination");
  expect(propagate_causality(graph, {.topology_generation = 9, .source_event_id = 1,
                                     .source_node_id = 10}).status ==
             CausalityStatus::StaleTopology,
         "stale topology observation rejects before causal propagation");
  auto negative = edges;
  negative[0].transit_delay_ticks = -1;
  expect(propagate_causality({.topology_generation = 8, .nodes = nodes, .edges = negative}, request).status ==
             CausalityStatus::NegativeEdgeDelay,
         "negative seam delay rejects instead of allowing backward causation");
  negative = edges;
  negative[1].transit_delay_ticks = 1;
  expect(propagate_causality({.topology_generation = 8, .nodes = nodes, .edges = negative}, request).status ==
             CausalityStatus::OrdinaryEdgeHasTransitDelay,
         "ordinary edges cannot smuggle portal or seam transit delay");
  expect(propagate_causality(graph, {.topology_generation = 8, .source_event_id = 1,
                                     .source_node_id = 10,
                                     .cancellation_requested = true}).status ==
             CausalityStatus::Cancelled,
         "cancelled causal work returns no partial arrival publication");
}

void test_causal_event_admission_is_atomic() {
  const std::array<CausalNode, 3> nodes = {{{.id = 10}, {.id = 20}, {.id = 30}}};
  const std::array<CausalEdge, 2> edges = {{
      {.id = 1, .source_node_id = 10, .destination_node_id = 20,
       .transit_kind = CausalEdge::TransitKind::Seam,
       .traversal_delay_ticks = 1, .transit_delay_ticks = 3},
      {.id = 2, .source_node_id = 20, .destination_node_id = 30,
       .transit_kind = CausalEdge::TransitKind::Portal,
       .traversal_delay_ticks = 2, .transit_delay_ticks = 1},
  }};
  const auto propagation = propagate_causality({.topology_generation = 8, .nodes = nodes, .edges = edges},
                                               {.topology_generation = 8, .source_event_id = 1,
                                                .source_node_id = 10, .cause_tick = 100});
  CausalEventLedger ledger{.count = 1,
                            .events = {{{.id = 1, .node_id = 10, .observation_tick = 100}}}};
  const std::array<CausalEvent, 2> valid = {{{.id = 2, .predecessor_id = 1, .node_id = 20,
                                               .observation_tick = 104},
                                              {.id = 3, .predecessor_id = 1, .node_id = 30,
                                               .observation_tick = 107}}};
  expect(admit_causal_events(propagation, 107, valid, false, ledger).status ==
             EventAdmissionStatus::Admitted && ledger.count == 3,
         "seam and portal effects cross the actor/event boundary through the exact source event");
  const auto before = ledger;
  auto backdated = valid;
  backdated[0].id = 4;
  backdated[0].predecessor_id = 1;
  backdated[0].observation_tick = 103;
  expect(admit_causal_events(propagation, 107, std::span{backdated}.first(1), false, ledger).status ==
             EventAdmissionStatus::EffectBeforeCause && ledger == before,
         "backdated successor rejects atomically");
  auto future = valid;
  future[0].id = 4;
  future[0].predecessor_id = 3;
  future[0].observation_tick = 108;
  expect(admit_causal_events(propagation, 107, std::span{future}.first(1), false, ledger).status ==
             EventAdmissionStatus::FutureLeakage && ledger == before,
         "future event leakage rejects atomically");
  expect(admit_causal_events(propagation, 107, std::span{valid}.first(1), true, ledger).status ==
             EventAdmissionStatus::Cancelled && ledger == before,
         "cancelled event batch publishes no partial successor evidence");
  const std::array<CausalEvent, 1> missing_predecessor = {{{.id = 4, .predecessor_id = 99,
                                                             .node_id = 20,
                                                             .observation_tick = 104}}};
  expect(admit_causal_events(propagation, 107, missing_predecessor, false, ledger).status ==
             EventAdmissionStatus::MissingPredecessor && ledger == before,
         "actor/event boundary requires an admitted predecessor");
  const std::array<CausalEvent, 1> before_arrival = {{{.id = 4, .predecessor_id = 1,
                                                        .node_id = 20,
                                                        .observation_tick = 103}}};
  expect(admit_causal_events(propagation, 107, before_arrival, false, ledger).status ==
             EventAdmissionStatus::EffectBeforeCause && ledger == before,
         "event cannot be backdated before its causal seam arrival");
  const std::array<CausalEvent, 1> unrelated = {{{.id = 4, .predecessor_id = 2,
                                                   .node_id = 30,
                                                   .observation_tick = 107}}};
  expect(admit_causal_events(propagation, 107, unrelated, false, ledger).status ==
             EventAdmissionStatus::UnrelatedPredecessor && ledger == before,
         "reachable but unrelated predecessor cannot be attached to this propagation");
  CausalEventLedger missing_source{.count = 1,
                                    .events = {{{.id = 9, .node_id = 10, .observation_tick = 100}}}};
  expect(admit_causal_events(propagation, 107, std::span{valid}.first(1), false, missing_source).status ==
             EventAdmissionStatus::PropagationSourceNotAdmitted && missing_source.count == 1,
         "propagation source must name the exact already-admitted source event");
}

}  // namespace

int main() {
  test_law_identity_immutability_and_rate_reduction();
  test_law_applicability_receipts_and_override_rejection();
  test_checked_exact_time_accumulation();
  test_sparse_causal_lower_bounds_and_negative_controls();
  test_causal_event_admission_is_atomic();
  if (failures == 0) std::cout << "physics time/causality focused tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
