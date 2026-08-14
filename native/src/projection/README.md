# Native projection frame v1

`ProjectionFrameV1` is a bounded, source-local consumer contract for a future
renderer. The deterministic native simulation and its `AxisSchema` remain the
only authorities. A projection frame cannot issue movement, resolve collision,
change knowledge, or alter the canonical hash.

The selected view is an ordered signed three-axis basis over an operational
D4-D12 schema. Every output point retains an axis-knowledge mask, disclosed
axis values, hidden-axis masks/signature, and exact Q32.32 edge progress. This
lets a renderer distinguish lossy visual overlap from a simulation-confirmed
collision and present hidden-dimensional information without enumerating a
dense `k^D` space or leaking undisclosed axes.

IDs are nonzero and unique within their record category; the native producer
owns their stable issuance. Hidden signatures and the FNV projection hash are
deterministic visual/indexing aids, never identity, equality, collision, or
security authorities. Topology segments and portal previews additionally need
explicit topology knowledge, and previews need destination knowledge.

The source batch and output use fixed capacities. Work is linear in admitted
records plus a fixed tail-integrity scan; stable IDs use bounded open-addressed
validation. There is no heap allocation; validation uses bounded fixed-capacity
stack tables and scans fixed tails to enforce canonical unused storage in the
build path. A validation pass completes before the frame is filled once behind
a reserved atomic stamp and becomes immutable at its release publication. A
consumer acquires only the exact expected generation. Three complete frames fit
within the provisional 8 MiB CPU budget; this is a source-size hypothesis, not
a renderer, device, throughput, or frame-time claim.

Failed builds leave an unpublished output reusable. A successfully published
object is deliberately one-shot; ownership/lifetime and reusable slot recycling
belong to the future renderer integration and must not mutate a frame still
reachable by a reader.
