# Physics-time proof boundary

`time_causality.*` is a CPU-scalar, fixed-budget proof for PHY-001/002/003.
It does not model general relativity, use a wall clock, or own simulation
state. The fixed-step simulation remains the authority; combat, seam preview,
save, and replay are intended consumers after root-level integration.

Every immutable law pins universe, world, reference-frame domain, topology
generation, inclusive ruleset applicability range, inherited parent law, and
the exact active law head. `validate_universe_law` returns a digest-bearing
receipt tied to that context; time admission repeats the validation, so a
foreign, stale, forged, or overridden receipt cannot publish a time advance.

- A resident causal page admits at most 128 nodes and 512 directed edges. Its
  storage is fixed stack scratch and scales with admitted `V + E`, never with
  spatial coordinate bounds or dimension count. Streaming must partition the
  active graph into separately admitted pages.
- Causal propagation is deterministic Dijkstra with stable node/edge IDs and
  takes `O((V + E) log V)` time and `O(V + E)` bounded scratch storage.
- Edges declare `Ordinary`, `Seam`, or `Portal` transit kind and separate
  non-negative traversal/transit delays. A bounded event ledger admits stable
  predecessor-linked effects atomically only after the propagation lower bound
  and no later than the resolving fixed tick. Each propagation names an exact,
  already-admitted source event/node/tick; successors must name that source,
  preventing unrelated causal chains from being attached. Cancellation
  produces no publish.
- Candidate HPC work is independent batches of already-admitted causal pages,
  plus edge validation/encoding prepasses. Any SIMD/SPIR-V path must retain
  the scalar result as authority, publish only at cancellation boundaries, and
  show matched CPU/GPU parity plus transfer, synchronization, compilation,
  memory, and device measurements before admission. No accelerator is claimed
  or wired here.
