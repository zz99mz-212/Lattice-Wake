#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace latticewake::physics {

// This is a simulation-law contract, not a physical-relativity model.  The
// only admitted local/proper rates are exact {1/2, 1, 2} multiples of the
// fixed simulation tick; floating point and wall-clock time are excluded.
constexpr std::uint32_t kPhysicsLawSchemaVersion = 1;
constexpr std::uint64_t kProperTimeSubticksPerUniverseTick = 2;

enum class TimeUnit : std::uint8_t { SimulationTick = 1 };

struct RationalRate {
  std::uint64_t numerator = 0;
  std::uint64_t denominator = 0;

  friend constexpr bool operator==(const RationalRate&, const RationalRate&) = default;
};

struct UniverseLawSpec {
  std::uint64_t law_id = 0;
  std::uint64_t generation = 0;
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  // Mirrors the coordinate schema concept by stable ID without introducing a
  // dependency on universe headers.
  std::uint64_t reference_frame_id = 0;
  std::uint64_t topology_generation = 0;
  std::uint64_t ruleset_generation_first = 0;
  std::uint64_t ruleset_generation_last = 0;
  std::uint64_t parent_law_id = 0;
  std::uint64_t law_head = 0;
  std::uint32_t schema_version = kPhysicsLawSchemaVersion;
  TimeUnit time_unit = TimeUnit::SimulationTick;
  RationalRate proper_time_rate{};
};

struct LawBuild;

enum class LawStatus : std::uint8_t {
  Valid = 0,
  MissingIdentity,
  UnsupportedSchemaVersion,
  InvalidTimeUnit,
  InvalidRate,
  InvalidApplicability,
  ForeignUniverse,
  ForeignWorld,
  ForeignReferenceFrame,
  StaleTopology,
  UnsupportedRuleset,
  ParentLawMismatch,
  LawHeadMismatch,
  InvalidReceipt,
};

struct LawApplicationContext {
  std::uint64_t universe_id = 0;
  std::uint64_t world_id = 0;
  std::uint64_t reference_frame_id = 0;
  std::uint64_t topology_generation = 0;
  std::uint64_t ruleset_generation = 0;
  std::uint64_t active_parent_law_id = 0;
  std::uint64_t active_law_head = 0;
};

struct LawValidationReceipt {
  LawStatus status = LawStatus::InvalidReceipt;
  std::uint64_t law_id = 0;
  std::uint64_t law_generation = 0;
  std::uint64_t law_head = 0;
  std::uint64_t applicability_digest = 0;
  std::uint64_t receipt_digest = 0;

  friend constexpr bool operator==(const LawValidationReceipt&,
                                   const LawValidationReceipt&) = default;
};

// All fields are const: a generated law is an immutable input to a tick.  A
// changed law must carry a new generation and be admitted by the simulation.
class UniverseLaw final {
 public:
  const std::uint64_t law_id;
  const std::uint64_t generation;
  const std::uint64_t universe_id;
  const std::uint64_t world_id;
  const std::uint64_t reference_frame_id;
  const std::uint64_t topology_generation;
  const std::uint64_t ruleset_generation_first;
  const std::uint64_t ruleset_generation_last;
  const std::uint64_t parent_law_id;
  const std::uint64_t law_head;
  const std::uint32_t schema_version;
  const TimeUnit time_unit;
  const RationalRate proper_time_rate;

  UniverseLaw(const UniverseLaw&) = default;
  UniverseLaw(UniverseLaw&&) = default;
  UniverseLaw& operator=(const UniverseLaw&) = delete;
  UniverseLaw& operator=(UniverseLaw&&) = delete;

 private:
  explicit constexpr UniverseLaw(const UniverseLawSpec& spec) noexcept
      : law_id(spec.law_id),
        generation(spec.generation),
        universe_id(spec.universe_id),
        world_id(spec.world_id),
        reference_frame_id(spec.reference_frame_id),
        topology_generation(spec.topology_generation),
        ruleset_generation_first(spec.ruleset_generation_first),
        ruleset_generation_last(spec.ruleset_generation_last),
        parent_law_id(spec.parent_law_id),
        law_head(spec.law_head),
        schema_version(spec.schema_version),
        time_unit(spec.time_unit),
        proper_time_rate(spec.proper_time_rate) {}

  friend LawBuild make_universe_law(UniverseLawSpec spec) noexcept;
};

struct LawBuild {
  LawStatus status = LawStatus::InvalidRate;
  std::optional<UniverseLaw> law{};
  LawValidationReceipt receipt{};
};

// Reduces the input before admitting it, so 2/4 and 1/2 are identical
// canonical contracts.  All other rates reject rather than approximating.
[[nodiscard]] LawBuild make_universe_law(UniverseLawSpec spec) noexcept;
[[nodiscard]] LawValidationReceipt validate_universe_law(
    const UniverseLaw& law, const LawApplicationContext& context) noexcept;

struct TimeState {
  std::uint64_t universe_ticks = 0;
  // Half-tick quanta make every admitted rate integral: {1, 2, 4} quanta per
  // universe tick for {1/2, 1, 2}.  Consumers may retain this exact value.
  std::uint64_t proper_subticks = 0;

  friend constexpr bool operator==(const TimeState&, const TimeState&) = default;
};

enum class TimeAdvanceStatus : std::uint8_t { Advanced = 0, Overflow, Cancelled };

struct TimeAdvance {
  TimeAdvanceStatus status = TimeAdvanceStatus::Overflow;
  TimeState state{};
};

// Computes into a local candidate and publishes it only on success.  Callers
// pass cancellation at a deterministic admission boundary, never from a
// racing callback, preserving replay equivalence.
[[nodiscard]] TimeAdvance advance_time(const UniverseLaw& law, TimeState current,
                                       std::uint64_t universe_delta,
                                       bool cancellation_requested) noexcept;

// Revalidates the receipt against the immutable law and current canonical
// context. A copied or stale receipt cannot authorize an override.
[[nodiscard]] TimeAdvance advance_time(const UniverseLaw& law,
                                       const LawApplicationContext& context,
                                       const LawValidationReceipt& receipt,
                                       TimeState current, std::uint64_t universe_delta,
                                       bool cancellation_requested) noexcept;

// Resident causal work is bounded independently of coordinate dimension.  A
// streamed/paged system must call this once per admitted active graph page;
// the API never allocates a dense D-dimensional lattice.
constexpr std::size_t kMaximumCausalNodes = 128;
constexpr std::size_t kMaximumCausalEdges = 512;
constexpr std::uint64_t kUnreachedCausalTick = UINT64_MAX;

struct CausalNode {
  std::uint64_t id = 0;

  friend constexpr bool operator==(const CausalNode&, const CausalNode&) = default;
};

// Directed causal edge.  A seam has a non-negative explicit transit delay in
// addition to any local traversal delay.  No claim about general relativity is
// implied by this gameplay causality lower bound.
struct CausalEdge {
  enum class TransitKind : std::uint8_t { Ordinary = 1, Seam, Portal };

  std::uint64_t id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  TransitKind transit_kind = TransitKind::Ordinary;
  std::int64_t traversal_delay_ticks = 0;
  std::int64_t transit_delay_ticks = 0;

  friend constexpr bool operator==(const CausalEdge&, const CausalEdge&) = default;
};

// Nodes and edges must be strictly ascending by stable ID.  This makes the
// graph's traversal and equal-cost tie breaks independent of input layout.
struct CausalGraphView {
  std::uint64_t topology_generation = 0;
  std::span<const CausalNode> nodes{};
  std::span<const CausalEdge> edges{};
};

struct CausalRequest {
  std::uint64_t topology_generation = 0;
  // An event source is explicit rather than inferred from actor/UI state.
  // Event admission verifies it against its immutable ledger before publish.
  std::uint64_t source_event_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t cause_tick = 0;
  bool cancellation_requested = false;
};

enum class CausalityStatus : std::uint8_t {
  Ready = 0,
  Cancelled,
  MissingTopologyGeneration,
  StaleTopology,
  NodeCapacityExceeded,
  EdgeCapacityExceeded,
  MissingNodeIdentity,
  NodesNotStrictlyOrdered,
  MissingEdgeIdentity,
  EdgesNotStrictlyOrdered,
  MissingEdgeEndpoint,
  NegativeEdgeDelay,
  InvalidTransitKind,
  OrdinaryEdgeHasTransitDelay,
  MissingSource,
  MissingSourceEvent,
  DelayOverflow,
  UnreachableEffect,
  EffectBeforeCause,
};

struct CausalArrival {
  std::uint64_t node_id = 0;
  std::uint64_t earliest_tick = kUnreachedCausalTick;

  friend constexpr bool operator==(const CausalArrival&, const CausalArrival&) = default;
};

struct CausalPropagation {
  CausalityStatus status = CausalityStatus::MissingTopologyGeneration;
  std::uint64_t source_event_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t source_tick = 0;
  std::size_t arrival_count = 0;
  std::array<CausalArrival, kMaximumCausalNodes> arrivals{};

  friend constexpr bool operator==(const CausalPropagation&,
                                   const CausalPropagation&) = default;
};

// Dijkstra over a fixed resident page: O((V + E) log V), O(V + E) fixed
// stack storage, and no heap allocation.  The output remains untouched by a
// rejected or cancelled request.
[[nodiscard]] CausalPropagation propagate_causality(const CausalGraphView& graph,
                                                     const CausalRequest& request) noexcept;

[[nodiscard]] CausalityStatus validate_effect_time(const CausalPropagation& propagation,
                                                    std::uint64_t effect_node_id,
                                                    std::uint64_t effect_tick) noexcept;

constexpr std::size_t kMaximumCausalEvents = 64;

struct CausalEvent {
  std::uint64_t id = 0;
  std::uint64_t predecessor_id = 0;
  std::uint64_t node_id = 0;
  std::uint64_t observation_tick = 0;

  friend constexpr bool operator==(const CausalEvent&, const CausalEvent&) = default;
};

struct CausalEventLedger {
  std::size_t count = 0;
  std::array<CausalEvent, kMaximumCausalEvents> events{};

  friend constexpr bool operator==(const CausalEventLedger&,
                                   const CausalEventLedger&) = default;
};

enum class EventAdmissionStatus : std::uint8_t {
  Admitted = 0,
  Cancelled,
  PropagationUnavailable,
  CapacityExceeded,
  MissingEventIdentity,
  EventsNotStrictlyOrdered,
  DuplicateEventIdentity,
  MissingPredecessor,
  PropagationSourceNotAdmitted,
  UnrelatedPredecessor,
  PredecessorAfterSuccessor,
  UnknownEffectNode,
  UnreachableEffect,
  EffectBeforeCause,
  FutureLeakage,
};

struct EventAdmissionReceipt {
  EventAdmissionStatus status = EventAdmissionStatus::PropagationUnavailable;
  std::size_t admitted = 0;
};

// Batch validation uses a local ledger copy and publishes it only as a whole.
[[nodiscard]] EventAdmissionReceipt admit_causal_events(
    const CausalPropagation& propagation, std::uint64_t admission_tick,
    std::span<const CausalEvent> batch, bool cancellation_requested,
    CausalEventLedger& ledger) noexcept;

}  // namespace latticewake::physics
