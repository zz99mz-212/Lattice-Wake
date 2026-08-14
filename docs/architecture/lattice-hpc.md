# Lattice HPC Scheduler contract

Status: independently written `HPC-003` architecture contract; E1 only.

The current implementation evidence is the bounded prototype under
`native/src/hpc/**`. It is not integrated into gameplay and is not the final
production authority. The intended production consumer is the game-owned C++
compute scheduler and its registered CPU, SIMD, Fortran, storage, audio, LAN,
and Vulkan/SPIR-V executors. The deterministic simulation remains the only
gameplay authority.

## Authority boundary

The scheduler may admit resources, order ready work, bind registered executors,
request cancellation, fence stale execution, and produce receipts. It may not:

- advance a simulation tick or choose gameplay event order;
- mutate universe, actor, combat, save, replay, projection, or AI authority;
- accept arbitrary callbacks, function pointers, commands, paths, plugins,
  shader bytes, or MCP payloads from content;
- treat an asynchronous completion order as canonical order; or
- promote an output without the consuming subsystem's validator.

AI and physics work consumes immutable, bounded observations and returns a
candidate product. AI produces legal intents through the command boundary.
Physics acceleration returns a candidate checked by the deterministic numeric
contract. Render and codec work produces derived presentation only.

## Versioned records

Every external record declares `lattice-hpc-contract/v1` and integer schema
version `1`. Unknown versions, fields, enums, resource units, executor IDs, or
state transitions reject; they are never coerced. IDs are opaque bounded ASCII
tokens. Integer resource values are non-negative and limited to the exact
integer range of the chosen transport. Binary production formats must use
explicit-width integers and a canonical byte order.

A job descriptor binds:

- job, submission, workload, service-class, fair-lane, and parent identities;
- reproducibility key, immutable input digest, output-contract digest, and
  output admission class;
- work units, maximum batch, cancellation-poll cadence, expected duration, and
  deadline policy;
- a typed resource vector, bounded dependencies and candidates; and
- one registered scalar CPU fallback.

An executor descriptor binds a closed ID, generation, backend, implementation
and binary/module digests, supported work shapes, numerical contract, maximum
workers, cancellation cadence, validator identity, and evidence identities.
Retail registration is compiled/package-authorized. A content file cannot add
an executor.

## Typed resources and ownership

The V1 vector has exactly these independent units: CPU slots, native threads,
file descriptors, control/input/output/retained/scratch/pinned-host/device
bytes, logical I/O bytes and operations, GPU queues, and codec surfaces. A
production extension requires a schema version; aliases and unit conversion at
admission are forbidden.

Addition and subtraction are checked before mutation. A root prepared lease
reserves against the observed host budget. A child consumes the parent's
remaining vector and does not reserve the host twice. Cancellation does not
release resources: only terminal settlement followed by release does. Parent
release rejects while any child lease remains. Host-budget contraction rejects
when it would undercut live root leases.

Memory is owned by the executor named in the live start token until settlement.
Inputs are immutable; output staging is not visible to a consumer until its
digest and validator pass. No committed simulation tick blocks on I/O or waits
for an optional accelerator.

## Lifecycle

The only normal transitions are:

```text
describe -> admit -> prepare -> commit -> start -> settle -> release
                       |                    |
                       +-> reject           +-> cancel-request
                                                -> acknowledge -> settle -> release
restore -> fence-old-epoch -> reconcile -> resume-ready-or-cancel
```

Admission validates the whole descriptor atomically. Prepare owns a revocable
lease. Commit fixes a deterministic queue key. Start returns a token binding job,
executor generation, recovery epoch, start sequence, and worker count. Settle
requires that token for running work and records actual peak resources, output
digest, validation/parity result, terminal status, and timing evidence. Release
publishes exactly one terminal receipt and returns resources.

Snapshot restore is fail-closed. Integrity is necessary but insufficient:
restore also reconstructs and checks executor identities, unique jobs, heap and
index coherence, parent accounting and cycles, dependency identities/counts and
cycles, receipts, fences, and host totals. Unreconciled running work is fenced
and cancelled; an old token cannot settle into a new epoch. Scheduler snapshots
are neither gameplay saves nor replay authority.

## Determinism, fairness, and complexity

Ready ordering is a total order over explicit deadlines, bounded service debt,
service class, weighted virtual finish, submission sequence, and job ID.
Explicit input/simulation/audio recovery deadlines remain protected. Fixed
per-class dispatch bounds ensure a continuously supplied higher class cannot
starve already admitted lower-class work. Worker count is the nonzero minimum of
admitted CPU slots, admitted native threads, host equivalents, and executor cap.

Production queues and tables are fixed-capacity or explicitly budgeted. The
ready queue is an indexed heap: insert, remove, and pop are `O(log N)`. Resource
arithmetic is `O(R)` over a bounded vector. Candidate selection is `O(E + C)`
over bounded executor and candidate sets. Dependency activation is
`O(out-degree * log N)` with bounded fan-out. Snapshot validation is
`O((N + D) log N)`. No hot path may scan all job pairs, allocate without an
admitted byte count, create a private thread pool, or hide a queue.

## Placement and fallback

Scalar CPU is the correctness baseline and full-game fallback. Optional SIMD,
parallel CPU, Fortran, or SPIR-V placement requires all of:

1. exact implementation/module, toolchain, driver, device, and contract digests;
2. capability and policy certification;
3. identical-input CPU parity under the declared exact/tolerance contract;
4. bounded memory, cooperative cancellation, and recovery/device-loss behavior;
5. matched total-path measurements including compile, warm-up, upload, dispatch,
   synchronization, readback, validation, memory peak, I/O, and p50/p95/p99; and
6. a strict total-path benefit within the relevant consumer or prosumer profile.

Capability is not certification. Certification is not parity. Kernel time is
not total-path performance. Missing evidence, parity failure, device loss,
quarantine, excess memory, or a CPU tie selects CPU. SPIR-V modules never encode
canonical rules and never become required to start CPU-only mode.

## Threat model and failure policy

Treat descriptors, snapshots, receipts, measurement records, module identities,
and tool inputs as hostile. Reject overflow/underflow, unknown units or fields,
duplicate/cyclic identities, excessive counts, stale epochs/generations,
unregistered executors, forged evidence, invalid digests, impossible alignment,
resource overuse, missing cancellation, incomplete receipts, and partial output.
Snapshot corruption creates a fresh bounded scheduler and cancels unreconciled
work; it never guesses that a job completed.

The machine projection is
`schemas/hpc/lattice-hpc-contract-v1.schema.json`. The schema caps active jobs at
48, dependencies at four, dependents at eight, candidates at three, executors at
eight, receipts at 32, lanes at eight, and identifiers at 64 bytes for this E1
profile. These are prototype caps, not measured V1 production budgets.

## Evidence, migration, and rollback

The contract/schema tests are focused E1 evidence. They do not prove a runtime
consumer, real parallel execution, a GPU dispatch, performance, device recovery,
or release fitness. Production work migrates behind the `Goal.md` target path
`native/src/compute/scheduler/**` only after independent review and HPC-002
workload parity/measurement. Rollback removes this document, `schemas/hpc/**`,
and `tests/hpc/contracts/**`, leaving the scalar prototype and simulation intact.

Provenance and the retained/rejected concept map are recorded in
`docs/provenance/hpc-clean-room.md`.
