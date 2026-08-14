# Adaptive resource envelope v1

## Evidence boundary

This independently authored E1 contract addresses `HPC-001` and provides a
source-local prerequisite for `HPC-002`. It implements the non-authoritative
hardware/resource-negotiation boundary required by Goal O.2, sections
16.1–16.6, 28.11, and 43.11–43.12. It is not the production scheduler, an E4
measurement, GPU execution proof, device support claim, or performance claim.

Canonical Universe/simulation state, topology, laws, actor identity, RNG,
legal command admission, AI legality, replay, save data, and campaign outcomes
remain outside this contract. A capability or admission receipt is advisory
input to the future game-owned scheduler. It never becomes save/replay state
and cannot publish canonical output. Consumer CPU-only operation retains the
full campaign and all gameplay mechanics.

## Authority, consumer, and decision

Current authority is the canonical deterministic CPU simulation plus the
existing E1 Lattice HPC admission prototype. The intended consumers are the
future production scheduler and derived projection, rendering, streaming,
codec, inference, and refinement lanes. No consumer is wired in this change.

Decision `ARE-V1-001`: hardware can change only these derived controls:

- fidelity tier and projection sample count;
- derived chunk-view residency;
- refinement cadence;
- derived worker and asynchronous concurrency limits;
- presentation rate and host/staging/device residency budgets;
- scalar CPU versus certified-accelerator-*candidate* eligibility.

It cannot change laws, topology, physics fidelity that changes outcomes, AI
observations or legal intents, causal order, actor state, content availability,
campaign mechanics, or results. Asynchronous completion is kept behind a
two-phase derived-output transaction. Only a validated settled result can be
atomically published, and the transaction contains no gameplay publication
API. Cancellation clears the candidate before acknowledgement/settlement.

## Fixed envelopes and negotiation

All capability, request, admission, event, and transaction storage is inline,
fixed-size, pointer-free data. The implementation allocates no memory, creates
no threads or queues, performs no I/O, calls no driver, and accepts no callback,
path, shader, plugin, or executable payload. Negotiation is constant bounded
work over fixed fields and 32-byte digests.

| Derived limit | Consumer | Prosumer |
| --- | ---: | ---: |
| Workers | 4 | 12 |
| Async concurrency | 2 | 6 |
| Presentation Hz | 60 | 144 |
| Minimum refinement period | 4 ticks | 1 tick |
| Projection samples | 64 | 256 |
| Resident derived chunk views | 32 | 128 |
| Retained memory | 256 MiB | 768 MiB |
| Scratch memory | 64 MiB | 256 MiB |
| Staging memory | 32 MiB | 128 MiB |
| Optional device residency | 512 MiB | 4 GiB |

These per-task caps are smaller than Goal section 16's global retained and
scratch targets. The capability receipt's `host_available_bytes` is an
already-reserved budget after canonical simulation, input, audio, recovery, and
OS needs. Admission allocates it deterministically in retained, scratch, then
staging order. Derived workers reserve two physical CPU cores and clamp to the
profile maximum. Prosumer requires at least eight physical cores and 32 GiB
host memory; otherwise the exact same request deterministically uses Consumer.

The scalar CPU fallback must be packaged and carry nonzero executor generation,
implementation digest, and numerical-contract digest. A missing fallback
rejects before any placement. A claimed accelerator must supply authenticated
vendor, device, driver, API, generation, memory, queue, device, driver,
interface, and probe identities. Missing exact identity rejects as a fake
capability. A real device with incomplete certification, CPU-parity, or matched
total-path measurement digests falls back to CPU. Complete metadata admits
only an accelerator candidate; the production scheduler must independently
verify the evidence and decide each workload.

Resource sums use checked arithmetic before clamping. Overflow rejects. Profile,
hardware, and request selection uses fixed comparisons and stable tie behavior;
there is no timing, pointer, address, iteration-order, or asynchronous input.
The receipt repeats semantic/campaign digests and four invariant flags so
consumers can fail closed if a boundary changes.

## Device loss, cancellation, and output atomicity

A device-loss event binds the request, exact prior receipt, device generation,
and event digest. A stale/mismatched event rejects. A valid event produces a
new scalar receipt with no device allocation, one async lane, lower derived
samples/residency, and slower refinement while copying the semantic and
campaign digests unchanged.

The caller must also cancel each affected `DerivedOutputTransactionV1`:

```text
running -> cancel requested -> cancel acknowledged -> settled cancelled
running -> settled validated -> atomic derived-output commit
running -> settled rejected (no publication)
```

A completion arriving after cancellation is rejected. Accelerator completion
also requires the output validator and CPU-parity witness before commit.
`published_output_digest()` remains zero before commit and after cancellation
or rejection. Completion order therefore cannot select gameplay state or make
an artifact visible after its generation has been fenced.

## Focused evidence and negative controls

`native/tests/hpc/runtime/adaptive_resource_envelope_v1_test.cpp` covers:

- deterministic Consumer CPU-only and Prosumer candidate negotiation;
- identical semantic/campaign receipts across hardware choices;
- profile downgrade, fixed caps, host budget backpressure, and no device bytes
  on CPU;
- fake capability, hidden device fields, missing fallback, arithmetic overflow,
  incomplete parity evidence, and stale device-loss rejection/fallback;
- cancellation lifecycle, late completion fencing, accelerator parity failure,
  and publication only after atomic commit;
- trivial, standard-layout, fixed-size contract records.

This is focused correctness/source-presence evidence only. Consumer/prosumer
device journeys, thermal/energy behavior, compiler/driver matrix, memory peak,
compile/warm-up, upload, dispatch, synchronization, readback, verification,
frame-time tails, total-path benefit, full-campaign CPU-only behavior, and
device-loss runtime recovery remain root-owned integration/measurement work.

## Exact integration seam and rollback

Root can integrate without changing this contract by adding the implementation
to the existing HPC library and a focused test target:

```cmake
target_sources(latticewake_hpc PRIVATE
  src/hpc/runtime/adaptive_resource_envelope_v1.cpp)

latticewake_test(adaptive_resource_envelope_v1_test
  tests/hpc/runtime/adaptive_resource_envelope_v1_test.cpp)
target_link_libraries(adaptive_resource_envelope_v1_test PRIVATE latticewake_hpc)
```

Root remains integration owner. Rollback is removal of the header,
implementation, test, and this document; no shared manifest, simulation,
interop, persistence, renderer, or gameplay authority changes in this unit.
The next dependency is root review against `HPC-003`, followed by production
scheduler consumption and named-hardware E4 validation under `HPC-004`.
