# Material-decay runtime binding v1

`material_decay_runtime_v1` is the smallest in-process binding between the
source-local matter registry proposal and the deterministic isotope-decay
oracle. It is not a pack loader, save format, Simulation integration, C ABI,
or a scientific-property evaluator.

## What it commits

The state pins an immutable registry `{id, generation, canonical digest}`, a
material record and source digest, its single source isotope, an admitted
material-property reference/model, the decay catalog digest, and a bounded
one-to-one mapping from every catalog isotope to a registry isotope identity.
The mapping cross-checks Z/A and refuses to treat a decay `Unknown` record as
a registry-stable isotope.

For a `ProposalOnly` request it validates the registry's structural
`ProposalOnly` result, the decay catalog and population, and all pins. It then
asks decay v1 to evolve the caller-supplied canonical proper-time interval.
Only after success does it copy the caller-owned candidate scratch to output.
The published state contains:

- an isotope-population composition ledger;
- energy, charge, and nucleon ledgers copied from the authoritative decay
  population;
- a product ledger with the exact per-step decayed population amount; and
- a material-property consequence witness. The witness names the admitted
  property/model and says recomputation is required when composition changed;
  it contains no invented property value or scientific claim.

The runtime receipt pins registry/material/catalog, universe/world/law,
proper-time and time receipt, composition deltas, energy/product deltas, and
the exact `DecaySolverReceiptV1`. Its energy, charge, and nucleon ledgers carry
both before/after cumulative endpoints as well as the step delta. A retained
state must match the receipt endpoints and derive each delta exactly; its
property witness must match the receipt's composition-before/after fields and
the required-recomputation bit. An optional replay expectation compares the
entire canonical runtime receipt exactly before publication.

## Trust and ownership

`RuntimeModeV1::Production` always returns
`TrustedDataPackAdmissionRequired`. There is deliberately no receipt, callback,
issuer, or caller field that can turn proposal metadata into trusted data-pack
admission. `data/science/nuclear_decay_pack/.../manifest.json` currently says
that admission is blocked; this module does not read it or use it as runtime
authority. A future verifier-owned pack-admission component must own the only
production call path and must provide a separately reviewed schema/save/replay
integration.

The caller owns `RuntimeScratchV1::candidate`, sized exactly to
`RuntimeStateV1`; it may not alias input or output. No allocation occurs here.
Decay v1 retains its own fixed, bounded internal scratch and cancellation
checks. Failed, cancelled, tampered, receipt-mismatched, stale-law, and
production requests leave output unchanged.

## Focused gates

These are source-local gates; the files are not yet registered in CMake by
this lane (shared CMake is root-owned):

```sh
g++ -O2 -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
  -I native/src \
  native/src/physics/matter/registry/v1/matter_registry_v1.cpp \
  native/src/physics/matter/decay/v1/isotope_decay_contract_v1.cpp \
  native/src/physics/matter/decay/runtime/v1/material_decay_runtime_v1.cpp \
  native/tests/physics/matter/decay/runtime/v1/material_decay_runtime_v1_test.cpp \
  -o /tmp/material_decay_runtime_v1_test
/tmp/material_decay_runtime_v1_test

clang++ -O2 -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
  -fsanitize=address,undefined -fno-omit-frame-pointer -I native/src \
  native/src/physics/matter/registry/v1/matter_registry_v1.cpp \
  native/src/physics/matter/decay/v1/isotope_decay_contract_v1.cpp \
  native/src/physics/matter/decay/runtime/v1/material_decay_runtime_v1.cpp \
  native/tests/physics/matter/decay/runtime/v1/material_decay_runtime_v1_test.cpp \
  -o /tmp/material_decay_runtime_v1_clang_asan
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 /tmp/material_decay_runtime_v1_clang_asan
```

The focused test exercises proposal evolution, immutable identity, ledgers,
property witness, exact replay comparison, production fail-closed behavior,
registry-pin tampering, `Unknown != Stable`, coherent re-sealed witness/ledger
tampering, cancellation atomicity, and scratch alias rejection. It uses
entirely synthetic fixtures; it is not a
reviewed isotope archive, trusted pack, save/replay proof, or gameplay proof.

## Root integration seam

Root may add this implementation and test as one exclusive CMake writer after
the verifier-owned data-pack admission and canonical Simulation/save/replay
owners define their contracts. The production composition should admit a pack
once, retain immutable registry/catalog objects in a content arena, construct
the initial `RuntimeStateV1` at deterministic command admission, call this
only at a fixed simulation boundary, persist/replay the root-owned canonical
state and exact receipt, and publish the property witness to a downstream
property consumer. Rendering, C#, audio, and property consumers remain
read-only consumers of that publication.
