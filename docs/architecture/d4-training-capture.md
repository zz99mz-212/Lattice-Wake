# Governed D4 training capture

Status: source presence plus focused scalar-CPU correctness (`E1`) for the D4
capture adapter. This is not evidence of a real training corpus, trained model,
model quality, GPU training/inference, a promoted model pack, or a packaged
runtime consumer.

## Requirement and decision

This slice advances the governed-capture dependency of `GENAI-003`, including
its bounded-observation, legal-intent, hidden-state-isolation, deterministic
fallback, replay, and held-out-data requirements. It does not complete
`GENAI-003`.

Decision `D4-TCAP-ADR-001`: `Simulation` remains the only canonical mutation
authority. Canonical base states and checkpoints, durable replay artifacts, the
D4 runtime bridge, scalar policy, command admission, and content catalog remain
upstream authorities. `D4TrainingCapture` is an immutable derived consumer. It
may publish only `TrainingFactory::TrajectoryRecord` values after independently
replaying or importing all authority receipts and proving that the selected
runtime command occurs exactly once in the verified replay tick. A dataset
record never becomes game state and has no import or command path.

The adapter does not accept `replay_verified`, `checkpoint_verified`,
`hidden_state_absent`, `future_state_absent`, `secret_rng_absent`,
`presentation_data_absent`, `admitted_local_only`, `rights_cleared`,
`network_source`, or `poison_scan_passed` from its caller. It derives the first
seven only after validation. The provenance flags are produced by the
source-local capture policy from required non-zero license, build, verifier,
privacy, consent, and poison-scan receipt pins. The current contract accepts no
network or private-player payload field.

## Authority and consumer chain

| Evidence | Current authority | Capture validation | Consumer field |
| --- | --- | --- | --- |
| Final universe | `Simulation` fixed-tick execution | Cold replay, checkpoint import, and canonical-base import must converge on exact tick and canonical hash | Episode replay receipt |
| Per-decision state | `Simulation::export_base_state` | Private `Simulation` candidate imports the full state digest; its tick/hash must occur in the replay checkpoint stream | `canonical_checkpoint_digest` |
| Observation | D4 runtime bridge plus scalar policy encoder | Caller-borrowed page must encode successfully, remain admitted-local and non-future, pin the base-state digest, and reproduce the runtime decision digest | Observation digest/bytes/count and isolation receipts |
| Legal catalog and choice | Scalar policy plus command admission | Scalar decision and command-admission receipts are replayed byte-for-byte; labels are strictly ordered and canonically encoded | Legal labels and selected index |
| Actual admission | Canonical replay transcript | Recomputed runtime candidate must occur exactly once in tick `observation_tick + 1` | Admitted-intent receipt |
| Content | Admitted immutable D4 catalog | Dimension/content generation is checked and canonical catalog bytes produce the ability-kit digest | Policy identity and curriculum pins |
| Dataset | `TrainingFactory` | Existing digest, dedupe, episode order, split isolation, and transactional sink gates remain unchanged | Offline trainer/model-pack pipeline |

The live runtime presently exposes one legal D4 Counterfold intent per decision,
although the capture and factory contracts remain bounded to 16 labels. The
adapter does not duplicate the runtime's observation producer: it validates the
borrowed canonical observation encoding against a freshly recomputed runtime
receipt. FNV-1a receipts are deterministic corruption/divergence witnesses, not
authentication or collision-resistant signatures.

## Work, memory, cancellation, and publication

One work unit is one replay command compared or one trajectory record captured.
The explicit capture loop is `O(records + commands)`; underlying canonical
imports and policy/admission validation remain bounded by their existing D4
contracts. Capacity is 4,096 records and 16 legal labels per record. The capture
object uses a fixed staging array and rejects configurations above 16 MiB or
below its fixed storage requirement.

On the current x86-64 GCC build, `sizeof(D4TrainingCapture)` is 2,261,040
bytes and `sizeof(TrajectoryRecord)` is 552 bytes. These are fixed-storage
observations, not a throughput or peak-process-memory benchmark.
The unsanitized focused executable observed 12,916 KiB maximum RSS and 0.05 s
elapsed under `/usr/bin/time`; this includes its real simulation, replay,
runtime, negative-control, and TrainingFactory fixtures.

Replay artifact bytes are transient validation storage owned by the call and
are not retained after return. Input states, pages, bindings, receipts, catalog,
checkpoint, and replay are borrowed synchronously. A failure, cancellation,
work-budget rejection, or short output span publishes no output prefix. The
only successful publication is the final bounded copy from staging to the
caller-owned output span.

Capture is scalar CPU only. The runtime request must name exactly one
generation-1 scalar CPU candidate and the same scalar fallback, and its logical
worker count must be one. The runtime bridge still verifies its own 1/2/4
logical-worker parity before capture accepts the receipt. There is no SPIR-V,
GPU, SIMD, Fortran, codec, background job, async completion, or device-memory
path in this adapter, so completion order cannot affect authoritative gameplay
or dataset order.

## Focused evidence and negative controls

The focused test drives a real `Simulation` through the D4 forward seam and
settled inverse Return Vow, then captures two successive real Counterfold
runtime observation/policy/admission decisions and commits both candidate
commands through normal simulation ticks. It exports a final checkpoint and
base state, constructs the durable replay from the actual committed commands
and hashes, captures two records, ingests them into `TrainingFactory`, and
commits a transactional sink.

Negative controls cover canonical-base hash, checkpoint receipt, replay hash,
runtime receipt, decision receipt, command-admission receipt, legal label,
hidden observation, future observation, deterministic cancellation, output
capacity, missing provenance/poison pin, unchanged output on rejection, and
TrainingFactory held-out split leakage.

Focused GCC command (strict warnings):

```text
g++ -std=c++20 -O0 -g -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror -I native/src <d4_training_capture_test.cpp, d4_training_capture.cpp, and direct simulation/persistence/runtime dependency sources> -o /tmp/d4_training_capture_test
/tmp/d4_training_capture_test
```

Observed result: `D4 governed training capture focused tests passed`.

## Rollback, unresolved risks, and next dependency

Rollback is deletion or build exclusion of the isolated capture paths. Runtime
simulation, deterministic D4 AI, save/replay, and the training factory remain
unchanged and playable without capture or a model.

Unresolved risks:

- the root build owner has not yet added this isolated source/test to CMake;
- provenance pins are local governance receipts, not signatures or a durable
  provenance schema, and capture intentionally accepts no external corpus;
- no production episode coordinator yet retains the immutable per-tick
  observation pages beside runtime receipts;
- D5-D12 need new versioned adapters after their runtime observation and legal
  admission authorities exist; this D4 contract must not infer their fields;
- no reward-quality, reward-degeneracy, contamination, memorization,
  diversity, held-out-world quality, trainer, checkpointed training job,
  frozen policy, or model-pack promotion evidence exists;
- no matched CPU/GPU training or inference benchmark exists, and this slice
  makes no acceleration claim.

The next dependency is a root-owned integration of the capture target plus a
governed offline trainer/model-pack producer that consumes committed
`TrainingFactory` chunks, preserves episode splits and provenance, emits signed
immutable model-pack receipts, and retains the deterministic runtime policy as
the mandatory fallback.
