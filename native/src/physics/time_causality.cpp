#include "physics/time_causality.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <utility>

namespace latticewake::physics {
namespace {

constexpr std::size_t kNoIndex = std::numeric_limits<std::size_t>::max();

[[nodiscard]] std::uint64_t digest_mix(std::uint64_t state, std::uint64_t value) noexcept {
  return (state ^ value) * UINT64_C(1099511628211);
}

[[nodiscard]] std::uint64_t law_digest(const UniverseLaw& law) noexcept {
  std::uint64_t value = UINT64_C(1469598103934665603);
  for (const std::uint64_t field : {law.law_id, law.generation, law.universe_id,
                                    law.world_id, law.reference_frame_id,
                                    law.topology_generation,
                                    law.ruleset_generation_first,
                                    law.ruleset_generation_last, law.parent_law_id,
                                    law.law_head, static_cast<std::uint64_t>(law.schema_version),
                                    static_cast<std::uint64_t>(law.time_unit),
                                    law.proper_time_rate.numerator,
                                    law.proper_time_rate.denominator}) {
    value = digest_mix(value, field);
  }
  return value;
}

[[nodiscard]] std::uint64_t context_digest(const LawApplicationContext& context) noexcept {
  std::uint64_t value = UINT64_C(1469598103934665603);
  for (const std::uint64_t field : {context.universe_id, context.world_id,
                                    context.reference_frame_id, context.topology_generation,
                                    context.ruleset_generation,
                                    context.active_parent_law_id,
                                    context.active_law_head}) {
    value = digest_mix(value, field);
  }
  return value;
}

[[nodiscard]] std::uint64_t receipt_digest(const UniverseLaw& law,
                                           const LawApplicationContext& context) noexcept {
  return digest_mix(law_digest(law), context_digest(context));
}

[[nodiscard]] bool try_add(std::uint64_t left, std::uint64_t right,
                           std::uint64_t& result) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  result = left + right;
  return true;
}

[[nodiscard]] bool try_multiply(std::uint64_t left, std::uint64_t right,
                                std::uint64_t& result) noexcept {
  if (left != 0 && right > std::numeric_limits<std::uint64_t>::max() / left) return false;
  result = left * right;
  return true;
}

[[nodiscard]] bool admitted_rate(const RationalRate& rate) noexcept {
  return (rate.numerator == 1 && rate.denominator == 2) ||
         (rate.numerator == 1 && rate.denominator == 1) ||
         (rate.numerator == 2 && rate.denominator == 1);
}

[[nodiscard]] bool known_transit_kind(CausalEdge::TransitKind kind) noexcept {
  return kind == CausalEdge::TransitKind::Ordinary ||
         kind == CausalEdge::TransitKind::Seam ||
         kind == CausalEdge::TransitKind::Portal;
}

[[nodiscard]] const CausalEvent* find_event(const CausalEventLedger& ledger,
                                             std::uint64_t id) noexcept {
  for (std::size_t index = 0; index < ledger.count; ++index) {
    if (ledger.events[index].id == id) return &ledger.events[index];
  }
  return nullptr;
}

[[nodiscard]] std::size_t find_node_index(std::span<const CausalNode> nodes,
                                          std::uint64_t id) noexcept {
  std::size_t first = 0;
  std::size_t last = nodes.size();
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2U;
    if (nodes[middle].id < id) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < nodes.size() && nodes[first].id == id ? first : kNoIndex;
}

[[nodiscard]] bool heap_less(std::size_t left, std::size_t right,
                             const std::array<std::uint64_t, kMaximumCausalNodes>& distance,
                             std::span<const CausalNode> nodes) noexcept {
  return distance[left] != distance[right] ? distance[left] < distance[right]
                                            : nodes[left].id < nodes[right].id;
}

void sift_up(std::array<std::size_t, kMaximumCausalNodes>& heap,
             std::array<std::size_t, kMaximumCausalNodes>& heap_positions,
             std::size_t index,
             const std::array<std::uint64_t, kMaximumCausalNodes>& distance,
             std::span<const CausalNode> nodes) noexcept {
  while (index > 0) {
    const std::size_t parent = (index - 1U) / 2U;
    if (!heap_less(heap[index], heap[parent], distance, nodes)) return;
    std::swap(heap[index], heap[parent]);
    heap_positions[heap[index]] = index;
    heap_positions[heap[parent]] = parent;
    index = parent;
  }
}

void sift_down(std::array<std::size_t, kMaximumCausalNodes>& heap,
               std::array<std::size_t, kMaximumCausalNodes>& heap_positions,
               std::size_t size, std::size_t index,
               const std::array<std::uint64_t, kMaximumCausalNodes>& distance,
               std::span<const CausalNode> nodes) noexcept {
  for (;;) {
    const std::size_t left = index * 2U + 1U;
    if (left >= size) return;
    const std::size_t right = left + 1U;
    std::size_t smallest = left;
    if (right < size && heap_less(heap[right], heap[left], distance, nodes)) smallest = right;
    if (!heap_less(heap[smallest], heap[index], distance, nodes)) return;
    std::swap(heap[index], heap[smallest]);
    heap_positions[heap[index]] = index;
    heap_positions[heap[smallest]] = smallest;
    index = smallest;
  }
}

}  // namespace

LawBuild make_universe_law(UniverseLawSpec spec) noexcept {
  LawBuild result;
  if (spec.law_id == 0 || spec.generation == 0 || spec.universe_id == 0 ||
      spec.world_id == 0 || spec.reference_frame_id == 0 ||
      spec.topology_generation == 0 || spec.law_head == 0) {
    result.status = LawStatus::MissingIdentity;
    return result;
  }
  if (spec.ruleset_generation_first == 0 || spec.ruleset_generation_last == 0 ||
      spec.ruleset_generation_first > spec.ruleset_generation_last) {
    result.status = LawStatus::InvalidApplicability;
    return result;
  }
  if (spec.schema_version != kPhysicsLawSchemaVersion) {
    result.status = LawStatus::UnsupportedSchemaVersion;
    return result;
  }
  if (spec.time_unit != TimeUnit::SimulationTick) {
    result.status = LawStatus::InvalidTimeUnit;
    return result;
  }
  if (spec.proper_time_rate.denominator == 0) {
    result.status = LawStatus::InvalidRate;
    return result;
  }
  const std::uint64_t divisor = std::gcd(spec.proper_time_rate.numerator,
                                         spec.proper_time_rate.denominator);
  spec.proper_time_rate.numerator /= divisor;
  spec.proper_time_rate.denominator /= divisor;
  if (!admitted_rate(spec.proper_time_rate)) {
    result.status = LawStatus::InvalidRate;
    return result;
  }
  result.status = LawStatus::Valid;
  UniverseLaw law(spec);
  result.law.emplace(std::move(law));
  result.receipt = {.status = LawStatus::Valid,
                    .law_id = result.law->law_id,
                    .law_generation = result.law->generation,
                    .law_head = result.law->law_head,
                    .applicability_digest = law_digest(*result.law),
                    .receipt_digest = law_digest(*result.law)};
  return result;
}

LawValidationReceipt validate_universe_law(
    const UniverseLaw& law, const LawApplicationContext& context) noexcept {
  LawValidationReceipt receipt{.law_id = law.law_id,
                               .law_generation = law.generation,
                               .law_head = law.law_head,
                               .applicability_digest = context_digest(context),
                               .receipt_digest = receipt_digest(law, context)};
  if (context.universe_id != law.universe_id) {
    receipt.status = LawStatus::ForeignUniverse;
  } else if (context.world_id != law.world_id) {
    receipt.status = LawStatus::ForeignWorld;
  } else if (context.reference_frame_id != law.reference_frame_id) {
    receipt.status = LawStatus::ForeignReferenceFrame;
  } else if (context.topology_generation != law.topology_generation) {
    receipt.status = LawStatus::StaleTopology;
  } else if (context.ruleset_generation < law.ruleset_generation_first ||
             context.ruleset_generation > law.ruleset_generation_last) {
    receipt.status = LawStatus::UnsupportedRuleset;
  } else if (context.active_parent_law_id != law.parent_law_id) {
    receipt.status = LawStatus::ParentLawMismatch;
  } else if (context.active_law_head != law.law_head) {
    receipt.status = LawStatus::LawHeadMismatch;
  } else {
    receipt.status = LawStatus::Valid;
  }
  return receipt;
}

TimeAdvance advance_time(const UniverseLaw& law, TimeState current,
                         std::uint64_t universe_delta,
                         bool cancellation_requested) noexcept {
  TimeAdvance result;
  result.state = current;
  if (cancellation_requested) {
    result.status = TimeAdvanceStatus::Cancelled;
    return result;
  }
  const std::uint64_t subticks_per_tick =
      law.proper_time_rate.numerator *
      (kProperTimeSubticksPerUniverseTick / law.proper_time_rate.denominator);
  std::uint64_t proper_delta = 0;
  std::uint64_t next_universe = 0;
  std::uint64_t next_proper = 0;
  if (!try_multiply(universe_delta, subticks_per_tick, proper_delta) ||
      !try_add(current.universe_ticks, universe_delta, next_universe) ||
      !try_add(current.proper_subticks, proper_delta, next_proper)) {
    result.status = TimeAdvanceStatus::Overflow;
    return result;
  }
  result.status = TimeAdvanceStatus::Advanced;
  result.state = {.universe_ticks = next_universe, .proper_subticks = next_proper};
  return result;
}

TimeAdvance advance_time(const UniverseLaw& law, const LawApplicationContext& context,
                         const LawValidationReceipt& receipt, TimeState current,
                         std::uint64_t universe_delta,
                         bool cancellation_requested) noexcept {
  const LawValidationReceipt expected = validate_universe_law(law, context);
  if (receipt != expected || receipt.status != LawStatus::Valid) {
    return {.status = TimeAdvanceStatus::Cancelled, .state = current};
  }
  return advance_time(law, current, universe_delta, cancellation_requested);
}

CausalPropagation propagate_causality(const CausalGraphView& graph,
                                      const CausalRequest& request) noexcept {
  CausalPropagation rejected;
  if (request.cancellation_requested) {
    rejected.status = CausalityStatus::Cancelled;
    return rejected;
  }
  if (request.source_event_id == 0) {
    rejected.status = CausalityStatus::MissingSourceEvent;
    return rejected;
  }
  if (graph.topology_generation == 0) {
    rejected.status = CausalityStatus::MissingTopologyGeneration;
    return rejected;
  }
  if (request.topology_generation != graph.topology_generation) {
    rejected.status = CausalityStatus::StaleTopology;
    return rejected;
  }
  if (graph.nodes.size() > kMaximumCausalNodes) {
    rejected.status = CausalityStatus::NodeCapacityExceeded;
    return rejected;
  }
  if (graph.edges.size() > kMaximumCausalEdges) {
    rejected.status = CausalityStatus::EdgeCapacityExceeded;
    return rejected;
  }
  for (std::size_t index = 0; index < graph.nodes.size(); ++index) {
    if (graph.nodes[index].id == 0) {
      rejected.status = CausalityStatus::MissingNodeIdentity;
      return rejected;
    }
    if (index > 0 && graph.nodes[index - 1U].id >= graph.nodes[index].id) {
      rejected.status = CausalityStatus::NodesNotStrictlyOrdered;
      return rejected;
    }
  }
  const std::size_t source = find_node_index(graph.nodes, request.source_node_id);
  if (source == kNoIndex) {
    rejected.status = CausalityStatus::MissingSource;
    return rejected;
  }

  std::array<std::size_t, kMaximumCausalNodes> edge_heads{};
  std::array<std::size_t, kMaximumCausalEdges> edge_next{};
  edge_heads.fill(kNoIndex);
  for (std::size_t index = 0; index < graph.edges.size(); ++index) {
    const CausalEdge& edge = graph.edges[index];
    if (edge.id == 0) {
      rejected.status = CausalityStatus::MissingEdgeIdentity;
      return rejected;
    }
    if (index > 0 && graph.edges[index - 1U].id >= edge.id) {
      rejected.status = CausalityStatus::EdgesNotStrictlyOrdered;
      return rejected;
    }
    if (!known_transit_kind(edge.transit_kind)) {
      rejected.status = CausalityStatus::InvalidTransitKind;
      return rejected;
    }
    if (edge.traversal_delay_ticks < 0 || edge.transit_delay_ticks < 0) {
      rejected.status = CausalityStatus::NegativeEdgeDelay;
      return rejected;
    }
    if (edge.transit_kind == CausalEdge::TransitKind::Ordinary &&
        edge.transit_delay_ticks != 0) {
      rejected.status = CausalityStatus::OrdinaryEdgeHasTransitDelay;
      return rejected;
    }
    const std::size_t edge_source = find_node_index(graph.nodes, edge.source_node_id);
    if (edge_source == kNoIndex || find_node_index(graph.nodes, edge.destination_node_id) == kNoIndex) {
      rejected.status = CausalityStatus::MissingEdgeEndpoint;
      return rejected;
    }
    const std::uint64_t traversal = static_cast<std::uint64_t>(edge.traversal_delay_ticks);
    const std::uint64_t seam = static_cast<std::uint64_t>(edge.transit_delay_ticks);
    std::uint64_t ignored = 0;
    if (!try_add(traversal, seam, ignored)) {
      rejected.status = CausalityStatus::DelayOverflow;
      return rejected;
    }
    edge_next[index] = edge_heads[edge_source];
    edge_heads[edge_source] = index;
  }

  std::array<std::uint64_t, kMaximumCausalNodes> distance{};
  std::array<std::size_t, kMaximumCausalNodes> heap{};
  std::array<std::size_t, kMaximumCausalNodes> heap_positions{};
  distance.fill(kUnreachedCausalTick);
  heap_positions.fill(kNoIndex);
  distance[source] = request.cause_tick;
  heap[0] = source;
  heap_positions[source] = 0;
  std::size_t heap_size = 1;

  while (heap_size > 0) {
    const std::size_t current = heap[0];
    --heap_size;
    heap_positions[current] = kNoIndex;
    if (heap_size > 0) {
      heap[0] = heap[heap_size];
      heap_positions[heap[0]] = 0;
      sift_down(heap, heap_positions, heap_size, 0, distance, graph.nodes);
    }
    for (std::size_t edge_index = edge_heads[current]; edge_index != kNoIndex;
         edge_index = edge_next[edge_index]) {
      const CausalEdge& edge = graph.edges[edge_index];
      const auto destination = find_node_index(graph.nodes, edge.destination_node_id);
      const std::uint64_t traversal = static_cast<std::uint64_t>(edge.traversal_delay_ticks);
      const std::uint64_t seam = static_cast<std::uint64_t>(edge.transit_delay_ticks);
      std::uint64_t edge_delay = 0;
      std::uint64_t candidate = 0;
      if (!try_add(traversal, seam, edge_delay) ||
          !try_add(distance[current], edge_delay, candidate)) {
        rejected.status = CausalityStatus::DelayOverflow;
        return rejected;
      }
      if (candidate >= distance[destination]) continue;
      distance[destination] = candidate;
      if (heap_positions[destination] == kNoIndex) {
        heap[heap_size] = destination;
        heap_positions[destination] = heap_size;
        ++heap_size;
        sift_up(heap, heap_positions, heap_size - 1U, distance, graph.nodes);
      } else {
        sift_up(heap, heap_positions, heap_positions[destination], distance, graph.nodes);
      }
    }
  }

  CausalPropagation result;
  result.status = CausalityStatus::Ready;
  result.source_event_id = request.source_event_id;
  result.source_node_id = request.source_node_id;
  result.source_tick = request.cause_tick;
  result.arrival_count = graph.nodes.size();
  for (std::size_t index = 0; index < graph.nodes.size(); ++index) {
    result.arrivals[index] = {.node_id = graph.nodes[index].id,
                              .earliest_tick = distance[index]};
  }
  return result;
}

CausalityStatus validate_effect_time(const CausalPropagation& propagation,
                                     std::uint64_t effect_node_id,
                                     std::uint64_t effect_tick) noexcept {
  if (propagation.status != CausalityStatus::Ready) return propagation.status;
  for (std::size_t index = 0; index < propagation.arrival_count; ++index) {
    const CausalArrival& arrival = propagation.arrivals[index];
    if (arrival.node_id != effect_node_id) continue;
    if (arrival.earliest_tick == kUnreachedCausalTick) {
      return CausalityStatus::UnreachableEffect;
    }
    return effect_tick < arrival.earliest_tick ? CausalityStatus::EffectBeforeCause
                                                : CausalityStatus::Ready;
  }
  return CausalityStatus::MissingEdgeEndpoint;
}

EventAdmissionReceipt admit_causal_events(
    const CausalPropagation& propagation, std::uint64_t admission_tick,
    std::span<const CausalEvent> batch, bool cancellation_requested,
    CausalEventLedger& ledger) noexcept {
  EventAdmissionReceipt receipt;
  if (cancellation_requested) {
    receipt.status = EventAdmissionStatus::Cancelled;
    return receipt;
  }
  if (propagation.status != CausalityStatus::Ready) {
    receipt.status = EventAdmissionStatus::PropagationUnavailable;
    return receipt;
  }
  if (ledger.count > kMaximumCausalEvents ||
      batch.size() > kMaximumCausalEvents - ledger.count) {
    receipt.status = EventAdmissionStatus::CapacityExceeded;
    return receipt;
  }
  CausalEventLedger candidate = ledger;
  for (std::size_t index = 0; index < candidate.count; ++index) {
    if (candidate.events[index].id == 0) {
      receipt.status = EventAdmissionStatus::MissingEventIdentity;
      return receipt;
    }
    if (index > 0 && candidate.events[index - 1U].id >= candidate.events[index].id) {
      receipt.status = EventAdmissionStatus::EventsNotStrictlyOrdered;
      return receipt;
    }
  }
  const CausalEvent* source_event = find_event(candidate, propagation.source_event_id);
  if (source_event == nullptr || source_event->node_id != propagation.source_node_id ||
      source_event->observation_tick != propagation.source_tick) {
    receipt.status = EventAdmissionStatus::PropagationSourceNotAdmitted;
    return receipt;
  }
  for (const CausalEvent& event : batch) {
    if (event.id == 0) {
      receipt.status = EventAdmissionStatus::MissingEventIdentity;
      return receipt;
    }
    if (candidate.count > 0 && candidate.events[candidate.count - 1U].id >= event.id) {
      receipt.status = find_event(candidate, event.id) != nullptr
                           ? EventAdmissionStatus::DuplicateEventIdentity
                           : EventAdmissionStatus::EventsNotStrictlyOrdered;
      return receipt;
    }
    if (event.observation_tick > admission_tick) {
      receipt.status = EventAdmissionStatus::FutureLeakage;
      return receipt;
    }
    const CausalEvent* predecessor = find_event(candidate, event.predecessor_id);
    if (event.predecessor_id == 0 || predecessor == nullptr) {
      receipt.status = EventAdmissionStatus::MissingPredecessor;
      return receipt;
    }
    if (event.predecessor_id != propagation.source_event_id) {
      receipt.status = EventAdmissionStatus::UnrelatedPredecessor;
      return receipt;
    }
    if (predecessor->observation_tick > event.observation_tick) {
      receipt.status = EventAdmissionStatus::PredecessorAfterSuccessor;
      return receipt;
    }
    const CausalityStatus timing =
        validate_effect_time(propagation, event.node_id, event.observation_tick);
    if (timing == CausalityStatus::MissingEdgeEndpoint) {
      receipt.status = EventAdmissionStatus::UnknownEffectNode;
      return receipt;
    }
    if (timing == CausalityStatus::UnreachableEffect) {
      receipt.status = EventAdmissionStatus::UnreachableEffect;
      return receipt;
    }
    if (timing == CausalityStatus::EffectBeforeCause) {
      receipt.status = EventAdmissionStatus::EffectBeforeCause;
      return receipt;
    }
    if (timing != CausalityStatus::Ready) {
      receipt.status = EventAdmissionStatus::PropagationUnavailable;
      return receipt;
    }
    candidate.events[candidate.count] = event;
    ++candidate.count;
  }
  ledger = candidate;
  receipt.status = EventAdmissionStatus::Admitted;
  receipt.admitted = batch.size();
  return receipt;
}

}  // namespace latticewake::physics
