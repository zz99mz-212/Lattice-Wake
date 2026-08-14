# Lattice HPC schemas

`lattice-hpc-contract-v1.schema.json` is the bounded JSON projection of the
independent E1 architecture contract. JSON Schema provides structural limits;
`tests/hpc/contracts/validate-contracts.mjs` adds cross-record invariants such as
closed executor registration, mandatory usable scalar fallback, accelerator
parity evidence, acyclic parent/dependency graphs, lease accounting, exact
resource arithmetic, and batch/cancellation relationships.

`new-horizons-study-record-v1.json` pins the external dirty study observation.
It is evidence metadata, not imported source and not a production-admission
entry. Any source revision, worktree state, or byte change intentionally fails
the focused provenance test until independently reviewed and repinned.

The hostile fixtures describe mutations of `valid-contract.json`; none is a
runtime input format. The validator applies each mutation and requires a
specific rejection. All arrays, identifiers, counts, resource values, and graph
degrees are bounded. No dependency installation or code generation is required.
