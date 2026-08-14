# Sparse climate evolution proof boundary

`climate_evolution.*` is the source-local CLM-002 CPU correctness proof. It
does not own a Universe tick, mutate a world, commit weather, or replace the
immutable CLM-001 manifest. Its only publishable outputs are proposed sparse
region candidates and `WeatherEvent` batches that have passed the CLM-001
validator against current world/law/topology heads.

The resident inputs are ordered active regions, signed front endpoints,
boundary fluxes, and local/engineered sources. Each stable front is validated
as exactly two distinct-region endpoints whose signed sum is zero; a global
zero sum cannot hide mismatched or unpaired front identities. Exact work is
`O(R + F log F + B + S + E*(T + K))`: `T` is the bounded event-type grammar
scan and `K` is the bounded effects copied per emitted event. V2 adds only a
constant-time zone predicate inside the existing `T` scan. Storage is
caller-owned and fixed before work. The solver rejects manifest budget excess,
insufficient or aliased scratch/output spans, arithmetic overflow,
nonconserving fronts, unexpected boundary residuals, hazard-budget excess,
overlapping coarse/detailed authority, and missing weather grammar. It never
allocates from coordinate bounds or a dimensional hypervolume.

Seasonal forcing is an exact integer function of the admitted calendar and
canonical Universe tick. Event selection is keyed by the manifest/grammar,
current heads, seed, region, and Universe tick. There is no wall-clock,
frame-rate, quality-tier, or device input. Engineered failures must reproduce
their manifest-pinned controller, energy source, and failure mode.

Candidates remain in distinct scratch spans until conservation, cancellation,
forecast warning, and CLM-001 batch checks all pass. Cancellation is latched at
declared work-unit checkpoints and returns a digest-bearing receipt with zero
publication. Logical 1/2/4-worker partition receipts have exact hash parity;
this source proof does not yet claim a concurrent worker executor or speedup.
V2 proposals copy the admitted manifest schema discriminator, select only a
weather type bound to the candidate's sparse zone, and copy effect values from
that exact type. Operational target, combination, and topology-safety meaning
remains pinned by the immutable manifest digest rather than duplicated into a
second solver-owned authority. V1 selection and canonical event bytes remain
unchanged.

The common `LatticeScheduler` plan declares work units, batch/cancellation
cadence, deadline, input/output/scratch bytes, worker ceiling, validated output
admission, and a mandatory scalar fallback before scheduler admission.

`SpirvClimateModuleMetadata` is an evidence gate only. There is no shader,
device execution, or performance claim in this directory. A future module must
provide exact interface/module identity, scalar parity, compile/warm-up,
upload/synchronization/readback, total-path p95, device memory, bounds, and
device-loss fallback evidence before even its metadata is admissible; the
scheduler and root-owned device validation remain additional gates.
