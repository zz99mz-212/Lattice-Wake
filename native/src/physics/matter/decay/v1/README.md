# Isotope decay contract v1

This is an isolated, deterministic matter-law lane. It contains no isotope
database and does not infer facts from names, periodic-table tables, network
downloads, or historical game material. A content/research pipeline supplies
reviewed IsotopeRecordV1 values and their ProvenanceV1 source/review receipts.
The catalog digest and every record digest are pinned into the canonical
population state before a simulation may consume the result.

The record contract distinguishes Stable, Unstable, Metastable, and Unknown.
Unknown is intentionally not a synonym for stable: it has no admitted
half-life or modes and remains unresolved in a population. Every decay mode
declares branching, daughter isotope IDs, Q-value, residual energy, and
explicit emission products. The validator checks charge, nucleon, and energy
conservation from those declarations, as well as spectrum identity and source
provenance. NuclearStateKeyV1 keeps excitation/isomer identity, spin-parity,
ionization charge, evidence status, and the source's bounded lexical value as
canonical fields; it is not inferred from a display name.

Lifetime is a quantity, not just a floating-point half-life. It carries
asymmetric lower/upper uncertainty, an explicit operator (Exact, interval,
bound, or unknown), and a source kind. Width-derived values must include a
unit/derivation receipt. A decay width Gamma first defines the mean lifetime
tau = hbar/Gamma, while this solver consumes half-life H; therefore the
validated identity is H = hbar*ln(2)/Gamma. The receipt pins ln(2) as
kLnTwoQ63V1 and declares exact/floor/ceiling/nearest integer rounding. A record
that supplies the old tau = hbar/Gamma result as if it were H fails validation.
Reviewed provenance carries
independent source, legal, parser, and review SHA-256 receipts plus nonzero
subset/chunk identities. Completeness is explicitly required to be false:
this module never smuggles in an unreviewed complete isotope table.

Branch probabilities and relative emission intensities are separate measures.
Runtime selection consumes only the reviewed normalized branch_nano; a
relative-intensity mode additionally names one normalization receipt and can
never be interpreted as a probability by omission. Spontaneous fission names a
separate fission-yield distribution receipt with expected conservation sums.
Since this isolated contract has no fragment materializer, any validated
fission mode fails closed at advance_decay with
UnsupportedFissionDistribution rather than inventing two daughters.

Expectation uses a deterministic sparse fixed-point step solver over active
reachable isotopes. The same step path handles distinct and repeated decay
roots, avoiding a singular Bateman special case and avoiding host extended
floating point, libm, or compiler-dependent transcendental behavior. The
solver receipt reports repeated-root handling only when equal decay roots were
actually encountered in the reachable graph.
CoarseExpectation uses one declared step, reports a conservative
population-mass error bound and solver receipt, and requires the caller to
present the matching receipt digest before commit.
A too-small tolerance or missing/mismatched receipt is fail-closed. All
arithmetic and the canonical digest law use portable integer operations
(including Q63 survival and event waiting approximations). Quantities wider
than 64 bits use an internal pair of uint64 limbs with checked add, multiply,
shift, and restoring division; the contract does not depend on GNU __int128 or
an ABI-specific extended integer. GCC, Clang, and MSVC-family front ends can
therefore compile the same numeric law, and hardware can refine throughput
without changing results.

DeterministicSampled is a bounded continuous-time event queue. It requires
integral atom counts, caller-owned event storage, and an owned
{random_domain_id, random_sequence} identity. Event keys commit universe,
world, law generation, time receipt, catalog digest, isotope, lineage,
parent-event, and purpose identities. Every event is scheduled, ordered, and
exhausted deterministically; queue, sample, work, arithmetic,
unknown-reference, and cancellation failures have typed statuses. Results are
copied into a candidate and published only after all arithmetic, conservation,
capacity, energy-budget, time, solver-receipt, and cancellation checks pass.

Catalogs and population states are large fixed canonical records. Callers must
place them in heap/arena-owned storage (as the oracle does); the contract does
not allocate or silently place megabyte-scale scratch state on a thread stack.
Its internal traversal and queue storage are bounded and caller-owned.

## Oracle and focused gates

native/tests/physics/matter/decay/v1/isotope_decay_contract_v1_test.cpp is a
source-local oracle fixture, not a production isotope dataset. It covers a
half-life reference, an analytic two-step chain, a repeated-root chain, an
unresolved terminal record, portable sampled event exhaustion and replay,
fractional/sample and queue failures, stiff/long intervals, width-derived
lifetime receipts, lexical and full-SHA provenance negative controls,
relative-intensity separation, fission-yield fail-closed behavior, coarse
error/reconciliation receipts, malformed conservation, energy-budget
rejection, cancellation atomicity, and copy-commit invariants. Its sampled
competing-mode negative deliberately reverses raw relative-intensity ordering
and proves that runtime selection still follows normalized branch weights.
The matrix is
an adversarial contract check, not evidence that an external isotope dataset
has been admitted.

The standalone strict gates are:

    g++ -O2 -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
      -I native/src \
      native/src/physics/matter/decay/v1/isotope_decay_contract_v1.cpp \
      native/tests/physics/matter/decay/v1/isotope_decay_contract_v1_test.cpp \
      -o /tmp/isotope_decay_contract_v1_test
    /tmp/isotope_decay_contract_v1_test

    g++ -O2 -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
      -fsanitize=address,undefined -fno-omit-frame-pointer -I native/src \
      native/src/physics/matter/decay/v1/isotope_decay_contract_v1.cpp \
      native/tests/physics/matter/decay/v1/isotope_decay_contract_v1_test.cpp \
      -o /tmp/isotope_decay_contract_v1_test_gasan
    ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 /tmp/isotope_decay_contract_v1_test_gasan

    clang++ -O2 -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
      -fsanitize=address,undefined -fno-omit-frame-pointer -I native/src \
      native/src/physics/matter/decay/v1/isotope_decay_contract_v1.cpp \
      native/tests/physics/matter/decay/v1/isotope_decay_contract_v1_test.cpp \
      -o /tmp/isotope_decay_contract_v1_test_asan
    ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 /tmp/isotope_decay_contract_v1_test_asan

When a MinGW cross toolchain is present, the same oracle is also a strict
Windows-target gate (Wine is only the local runner, not part of the runtime):

    x86_64-w64-mingw32-g++ -O2 -std=c++20 -Wall -Wextra -Wpedantic \
      -Wconversion -Wshadow -Werror -static -static-libgcc -static-libstdc++ \
      -I native/src \
      native/src/physics/matter/decay/v1/isotope_decay_contract_v1.cpp \
      native/tests/physics/matter/decay/v1/isotope_decay_contract_v1_test.cpp \
      -o /tmp/isotope_decay_contract_v1_test.exe
    WINEDEBUG=-all wine /tmp/isotope_decay_contract_v1_test.exe

## Integration plan

1. A reviewed-data tool emits canonical records and a catalog receipt. It must
   record the upstream source, version, digest, review decision, units,
   uncertainty bounds, and rollback identity. It must not add a bundled
   default isotope table to the runtime.
2. The universe-law owner supplies a CanonicalTimeIntervalV1 whose law and
   time receipt match the active universe/world. The simulation owns command
   admission and replay; this module only returns a candidate population.
3. A future matter component stores the catalog digest and population state in
   the canonical save/replay schema. It calls validate_population at load and
   uses advance_decay at a deterministic tick boundary. Failed, cancelled,
   stale-law, over-budget, or energy-budget operations leave canonical state
   untouched.
4. GPU/SIMD/vector implementations may refine numerical throughput only after
   they match the scalar digest and oracle tolerances on named consumer and
   prosumer profiles. Hardware selection is never allowed to select a new
   random identity, law, catalog, or physical result.
5. Before gameplay release, add matched-device evidence for catalog loading,
   long-lived material decay, replay round trips, save migration, cancellation,
   and population/work-budget telemetry. Until then this contract is source
   presence plus focused correctness evidence, not a release claim.
