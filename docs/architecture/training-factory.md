# Governed self-play training-data factory

Status: source presence plus focused CPU correctness (`E1`) for the factory
contract. This is not evidence of trained weights, model quality, accelerated
training, GPU execution, integrated simulation capture, or release promotion.

## Requirements and decision

This slice advances `GENAI-003` and the offline-training parts of Goal sections
11.4-11.6 and 42.3-42.7. It does not claim all of `GENAI-003` complete.

Decision `TF-ADR-001`: canonical `Simulation`, replay, command admission, and
observation production remain upstream authorities. The factory accepts only
immutable, content-addressed replay/observation/checkpoint receipts and legal
intent labels. It owns derived dataset selection, dedupe, splitting, bounded
sorting/chunking, and evaluation receipts. It has no `Simulation` include,
pointer, callback, mutation command, learned model, provider, or network
dependency. Dataset chunks never become game state.

Hypothesis `TF-HYP-001`: a scalar integer factory with stable identity and
episode pins can produce reproducible, leakage-resistant self-play datasets
without allowing input order or asynchronous completion to change promoted
bytes. The focused tests support that contract hypothesis for synthetic
fixtures only; capture from real replay and observation producers remains an
integration dependency.

## Authority and consumers

| Surface | Authority | Factory treatment | Intended consumer |
| --- | --- | --- | --- |
| Replay/checkpoint | Native deterministic simulation and persistence codec | Immutable schema/digest plus verification receipt; never reconstructed here | Dataset validation |
| Observation | Bounded AI observation producer | Maximum 4,096 canonical bytes and 40 observed records; admitted-local, no future/hidden/secret RNG/presentation receipts required | Offline learner or evaluator |
| Legal intents | Command admission/legal catalog | Strictly increasing bounded catalog (maximum 16), selected label must be one exact catalog index | Supervised/RL objective |
| Identity | Content and AI policy contracts | Content generation, content digest, policy-contract digest, and actor class pinned | Champion, ghost, rival, boss, and future content cohorts |
| Climate/dimension | Universe/content manifests | D4-D12 dimension count, active-axis mask, boundary, world law, climate manifest, kit, team, and difficulty pins | Curriculum stratification |
| Dataset | This derived factory | Deterministic split, dedupe, canonical ordering, transaction and receipts | Trainer/model-pack pipeline |

The four current policy identities are pinned exactly:
`champion.pathfinder`, `ghost.counterfold`,
`champion.enemy.prism-herald`, and `boss.counterfold.judge`. Historical
Trailseeker, Vesper, and Anchor aliases are decode/migration identities only
and reject as current capture authority. A known content digest with the wrong
generation, policy contract, actor class, runtime descriptor, catalog entry,
or encounter binding rejects. Future content requires an admitted signed
identity-registry generation; an arbitrary non-zero `IdentityPin` is not a
valid extension seam. Adding a catalog item does not require a new trajectory
ABI enum, but it does require a new reviewed identity-registry receipt.

## Schema and rejection rules

`TrajectoryRecord` schema version 1 includes episode/seed/tick order, identity,
dimension/climate/difficulty/adversarial curriculum, provenance, immutable
authority receipts, a bounded legal-intent catalog and selected index, reward
contract/value, and a semantic record digest. FNV-1a is used only for stable
corruption/dedupe receipts; it is not authentication or a signature.

The native gate rejects:

- unknown or mismatched current identities and malformed future pins;
- D1-D3, dimensions above D12, out-of-range axes, teams, difficulty, or unknown
  adversarial flags;
- unverified replay/checkpoint authority, oversize observations, and missing
  schema/digest pins;
- hidden, future, secret-RNG, non-admitted, or presentation observations;
- missing rights/license/build/verifier provenance, network sources, poison
  scan failures, or private player data without non-zero privacy-policy and
  consent-receipt digests;
- empty, oversize, unordered, duplicate, or out-of-range legal labels;
- duplicate records, episode seed/order changes, cross-split episodes, resource
  excess, deterministic cancellation, and failed dataset transactions.

The Node JSONL utility is a strict offline preflight. It rejects unknown fields
and unsafe JavaScript integer encodings; 64-bit identities use decimal strings
and digests use 16 lowercase hex characters. Its receipt deliberately reports
`native_digest_verified: false`. Native `compute_record_digest` and
`TrainingFactory::ingest` remain the promotion gate.

## Determinism, split, and holdout

The split key is `mix64(master_seed XOR episode_id XOR rotl(episode_seed, 29))`
mapped to 10,000 buckets. Default weights are 70% training, 15% validation, 10%
evaluation, and 5% holdout. Explicit holdout world/source pins override the
hash; configured pin arrays must be strictly increasing so their receipt is
canonical. Every later record in an episode must retain the exact seed, replay,
identity, world, split, and contiguous sequence. The fixed dedupe table rejects
a repeated semantic record digest.

Finalization sorts by split, episode, sequence, and record digest before any
write. Therefore independent episode arrival and worker completion order do not
affect dataset, split, provenance, or chunk ordering. A transactional sink must
begin, accept all chunks, and commit; any failure calls rollback. Cancellation
is polled in deterministic validation work units and occurs before emission, so
it publishes no partial dataset.

Holdout and evaluation receipts pin the master seed, dataset contract, per-split
counts/digests, provenance aggregate, holdout guard, rejects/duplicates, work,
storage, chunks, CPU baseline, isolation, and commit state. They are inputs to a
future model-pack promotion decision, not promotion by themselves. Hidden
retries, tuning based on holdout outcomes, reward-degeneracy analysis, and
statistical model evaluation still belong to that promotion layer.

## Work, memory, streaming, and scheduling

One validation work unit is a bounded semantic field or legal-intent label.
Capacity is 4,096 records, 16 legal labels per record, 64 records per output
chunk, 8,192 fixed dedupe slots, and 8,192 fixed episode slots. Validation and
hash-table admission are expected `O(records)` with bounded probes;
canonicalization is `O(records log records)`. Output is chunked and
transactional. No record is re-read from canonical simulation.

The native implementation has fixed backing storage. On the current x86-64
GCC build, `sizeof(TrainingFactory)` is 2,786,480 bytes and
`sizeof(TrajectoryRecord)` is 552 bytes. Configuration rejects when the
declared retained-byte cap cannot cover fixed record/index storage, and the
evaluation receipt reports that storage. The focused executable observed a
16,800 KiB process maximum RSS and 0.01 s elapsed through `/usr/bin/time`; this
is a test-process observation, not a training throughput benchmark.

`make_training_job_plan` describes an offline, derived-consumer scheduler job
with explicit input/output/retained/I/O bytes, records as work units, chunks as
batch and cancellation units, a Universe-tick deadline, reproducibility key,
and mandatory scalar CPU fallback. Expected duration must be supplied by the
caller as a scheduling estimate; this slice does not invent a performance
claim. The scheduler remains the owner of dependencies, backpressure,
cancellation acknowledgement, executor loss, and terminal receipts.

`SpirvTrainingMetadata` is future metadata only. Admission requires exact
factory/scheduler/SPIR-V versions, module/interface/device/driver receipts,
integer/bounds/canonical-order guarantees, CPU parity, worker-count parity,
cancellation and device-loss fallback evidence, compile/warm-up, upload,
dispatch, synchronization, readback, peak device memory, and an end-to-end p95
benefit. There is no shader or dispatch here, and metadata admissibility is not
GPU evidence.

## Validation and negative controls

Focused commands executed for this slice:

```sh
c++ -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror \
  -I native/src native/src/training/selfplay/training_factory.cpp \
  native/tests/training/selfplay/training_factory_test.cpp \
  -o /tmp/latticewake-selfplay-check/training_factory_test
/tmp/latticewake-selfplay-check/training_factory_test
node --test tests/training/selfplay-validator.test.mjs
c++ -std=c++20 -O1 -g -fsanitize=address,undefined \
  -fno-omit-frame-pointer -Wall -Wextra -Wpedantic -Wconversion \
  -Wsign-conversion -Werror -I native/src \
  native/src/training/selfplay/training_factory.cpp \
  native/tests/training/selfplay/training_factory_test.cpp \
  -o /tmp/latticewake-selfplay-check/training_factory_san
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  /tmp/latticewake-selfplay-check/training_factory_san
```

The strict C++ test, five Node subtests, and focused ASan/UBSan run passed.

Covered positive/negative controls include all four current identities, future
identity pins, input-order reproducibility, exact dedupe, forced holdout,
cross-split episodes, sequence gaps, hidden/future authority, poison, privacy,
unknown adversarial flags, illegal labels, record/work/memory limits,
deterministic cancellation without output, sink rollback, missing CPU fallback,
and non-canonical SPIR-V completion ordering.

## Rollback, unresolved risks, and next dependency

Rollback is deletion/disablement of these isolated training paths; runtime
simulation and the deterministic policy stack are unchanged and remain the
complete fallback. No model or dataset is required to play.

Unresolved risks:

- upstream replay capture does not yet produce this trajectory receipt;
- legal catalog membership is receipt-based until root wires the immutable
  observation and command-admission encoders end to end;
- FNV receipts are not adversarial integrity; model-pack signing/content
  addressing must protect promoted artifacts;
- the fixed factory object is appropriate for bounded offline jobs but should
  be heap-owned, not placed on a small worker stack;
- no real corpus, reward-degeneracy, contamination, memorization, tactical
  diversity, held-out-world quality, CPU training, or matched GPU experiment
  exists in this slice;
- privacy consent policy, license ledger linkage, dataset removal, and immutable
  model-pack promotion remain external contracts.

Next dependency: root integration should connect immutable persistence replay,
AI observation encoding, and command-admission receipts to this factory, then
add it as a native target. After that, `GENAI-001` model-pack governance and a
real held-out self-play experiment can consume its committed dataset receipts.

Root validation requests:

```sh
cmake -S native -B native/build
cmake --build native/build --parallel 1
ctest --test-dir native/build --output-on-failure
node --test tests/training/selfplay-validator.test.mjs
```

Root must add the source/test to `native/CMakeLists.txt`; that shared manifest is
outside this lane's ownership.
