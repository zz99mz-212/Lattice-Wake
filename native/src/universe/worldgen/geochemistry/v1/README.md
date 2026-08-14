# Procedural geochemistry/material candidates v1

`GCH-V1` is an owner-authored, deterministic proposal seam for turning an
admitted sparse element/material/reaction registry plus a bounded celestial
history and local field sample into composition candidates. It is deliberately
not a chemistry database, a physics authority, a renderer, or `Simulation`
state. Every record carries an admission receipt and the packet carries the
registry, history, law, environment, seed/domain, and generator provenance
needed by the later authority gate.

The generator visits each admitted element, material, and reaction once. A
reaction references its already admitted reactant/product/catalyst identities;
the generator never creates a dense element-pair, material-pair, or reaction
matrix. Registry lookup is sorted/binary search, candidate retention is a
bounded ranked insertion, and packet work exposes `dense_reaction_pair`
evaluations as an explicit zero. Work is therefore `O(E + M + R + C)` for one
resident packet (`C <= 32`) with no product-of-dimensions enumeration.

Temperature, pressure, redox, solvent, radiation, energy, distance, gravity,
and the ordered celestial history affect phase selection, stability, resource
yield, hazards, industry tags, accessibility cues, and solvability scores.
The dimension law selects which phases are legal at D4-D12. The generator
uses integer/fixed-point fields only; it does not claim that a proposal is a
first-principles quantum or thermodynamic solution. A future numerical kernel
may replace a law-approved score while preserving this receipt and fallback
contract.

Mass, absolute charge, atom-count, and resource-yield budgets are checked
before publication. Shape/pattern/text cues are always present and audio or
haptic equivalents are added where useful, so color is never the sole signal.
At least one accessible, solvable, and (when the law requires it) resource
candidate must survive admission-shaped selection. On cancellation, deadline,
stale registry/history/law, malformed input, or budget rejection the output is
unchanged.

## Integration gate

The root integrator should add the source to `latticewake_universe` and add a
focused test target only after reviewing this source-local contract. The next
authority layer must:

1. revalidate registry receipts, dimensional law, world/chunk ownership, and
   resource accounting against the current universe head;
2. bind candidate identities to canonical material/resource catalogs without
   promoting generator output directly into `Simulation` state;
3. persist the packet digest and provenance in a versioned save/replay record;
4. feed phase/hazard/accessibility cues to projection, audio, and training
   consumers as bounded observations; and
5. retain the CPU reference path while any SIMD/GPU evaluator proves exact
   parity on named consumer/prosumer devices.

The focused validation used for this source-local unit is:

```text
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror ...
g++ -std=c++20 -fsanitize=address,undefined ...
```

Both compile/run paths cover deterministic replay, seed diversity, D4/D12
law selection, reaction products, mass/charge/stoichiometry budgets, stale
digests, accessibility/solvability, cancellation, and the one-candidate
resident budget boundary. These are source/focused-correctness evidence, not
integrated runtime or release evidence.
