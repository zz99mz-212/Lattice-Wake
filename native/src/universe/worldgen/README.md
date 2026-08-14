# Sparse world candidate generation

`world_generator` is a deterministic, allocation-free producer of resident
world-chunk proposals. It is not universe authority. A successful proposal is
usable only after `admit_world_candidate` revalidates its complete axis schema,
the applicable D5 or D6-D12 progression proof, every coordinate and ordinary
edge through `SparseTopology`, content identities through the admitted catalog,
objective reachability, and one negative reachability proof per active axis.

The v1 topology is deliberately small and legible: a seed-permuted axial path
leaves each axis's local spawn coordinate exactly once. The final objective is
therefore reachable in the full sparse graph and unreachable when any active
axis's transitions are removed. This makes D4-D12 axis use operational rather
than decorative. The 3D renderer may project the path, but neither projection
nor generated placement data can change canonical coordinates.

Topology and content use separate derived seed domains. Fountain and shelter
anchors are fixed recovery contracts; champion, ghost, boss, quest, and
weather archetypes are selected from category-sorted cooked identities. These
are placement proposals, not live actor spawns: simulation and content-law
admission remain responsible for dimensional access and encounter legality.

Storage and work are proportional to resident records. V1 emits `D+1` nodes,
`D` edges, and seven placements for `4 <= D <= 12`; it never visits the product
of axis bounds. Candidate capacities are per streamed chunk. Better hardware
can retain or generate more chunks without changing canonical generation. The
generation and validation receipts expose deterministic work counters and a
logical resident-byte count. Admission uses `SparseTopology` for coordinate and
identity indexing, `validate_ordinary_adjacency` for every edge, and a canonical
chain proof: a connected `D+1`-node/`D`-edge chain with each axis occurring once
has one mandatory bridge per axis. This proves all D ablations in O(N+E), rather
than rebuilding D graphs. Runtime insertion may still exercise the reference
topology's bounded duplicate scans; replacing that edge admission index is the
next dependency before increasing per-chunk edge counts.

Cancellation and deadlines are sampled at deterministic work boundaries.
Both generation and admission build local values and publish output only after
all checks succeed, so cancellation, deadline exhaustion, malformed content,
policy mismatch, and topology rejection are atomic failures.
