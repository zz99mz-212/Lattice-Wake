# Lattice HPC scheduler E1 prototype

Requirements: `HPC-001`, source-local prerequisite proof for `HPC-003`.

This directory contains an independently written C++20 admission-scheduler
prototype. It is focused E1 evidence, not the production scheduler authority.
Production migration remains the `Goal.md` path under
`native/src/compute/scheduler/**` after HPC-002 parity and HPC-003 independent
contract/provenance review. It
does not contain or link New Horizons, Quasar, a GPU runtime, a shader, or an
external scheduler. Those sources remain study-only under the repository
provenance quarantine. This proof owns resource placement only; the native
simulation remains the sole gameplay authority.

## Contract boundary

- Jobs carry fixed workload kinds, reproducibility/input/output identities,
  bounded dependencies, work and batch units, cancellation polling cadence,
  deadlines, output-admission class, a typed resource vector, a scalar CPU
  fallback, and references to closed executor IDs. There is no callback,
  arbitrary function pointer, shell command, shader path, or plugin payload in
  the job contract.
- `describe -> admit -> prepare -> commit -> start -> settle -> release` is
  explicit. Cancellation adds `cancel -> acknowledge -> settle -> release`.
  Resources remain leased until release, including after cancellation.
- Child resources are subtracted from a prepared parent lease and do not reserve
  the host twice. A parent cannot release until all child leases release.
- A start token carries executor generation and recovery epoch. Restore fences
  old tokens and changes unreconciled running jobs to cancellation requests.
- Scheduler snapshots contain leases, queues, fences, and receipts only. They
  are not gameplay saves or replays, and settlement records an output identity
  without publishing or mutating canonical simulation state.
- A SPIR-V executor descriptor is capability/identity/evidence metadata only.
  Selection requires certification, a module digest, CPU parity, a measurement
  digest, and lower measured total-path p95. Scalar CPU wins ties and remains
  mandatory. No GPU execution claim is made by this proof.

## Bounds and complexity

All storage is inline and fixed: 48 active jobs/ready entries, four dependencies
per job, eight dependents per dependency, eight executors, three placement
candidates per job, 32 unread terminal receipts, and a 64 KiB local snapshot.
Capacity exhaustion returns backpressure.

The ready set is an indexed binary heap. Insert, next-start, cancellation removal,
and dependency activation are `O(log N)` per ready entry. Executor selection is
`O(E + C)` with fixed `E <= 8` and `C <= 3`. Job lookup and integrity restore are
`O(N)`; dependency notification is `O(D log N)` with fixed `D <= 8`. Checked
resource-vector arithmetic is `O(R)` with fixed `R = 14`. No operation performs
an all-pairs job scan, allocates dynamically, creates a worker, or blocks on I/O.

Weighted fair lanes use monotonically increasing virtual-finish tags within each
service class. Fixed per-class dispatch bounds and per-lane service-debt tickets
prevent an admitted lower class from starving behind a continuous stream of
non-deadline high-class jobs. Explicit deadlines remain protected; submission
sequence and job ID are deterministic final tie-breakers. This is resource queue
fairness, not a second simulation-event scheduler.

Snapshot restore builds a sorted job-ID index and validates duplicates, parent
lease accounting and cycles, dependency identities/counts/cycles/fanout,
executor registration identity, receipts, heap/index coherence, and host lease
totals before accepting state. Duplicate detection and edge lookup are
`O(N log N + D log N)` rather than all-pairs.

## Evidence limit and rollback

`native/tests/hpc/lattice_scheduler_test.cpp` is focused E1 evidence only. It
does not establish runtime integration, GPU execution, device recovery, or
performance on consumer/prosumer hardware. Rollback is removal of
`native/src/hpc/**` and `native/tests/hpc/**`; no manifest or simulation file is
changed, and future integration must retain the scalar path.
