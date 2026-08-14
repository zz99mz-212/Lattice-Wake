# D4 mixed-encounter scheduler v1

`D4MixedEncounterSchedulerV1` is the POP-D4-005D proposal boundary between
the startup-only `D4MixedRuntimeAdmissionV1` witness and a future canonical
simulation command adapter. It makes no changes to `Simulation`, `ActorRoster`,
transit state, combat state, replay, save data, AI policy, or rendering. It is
therefore **not** runtime proof that a seven-actor encounter is playable.

## Fixed contract

The contract accepts only a validated `D4MixedRuntimeAdmissionResultV1` and
exactly seven source lanes. They permanently correspond to Wayfarer, allied
champion, ordinary hostile, enemy champion, Echo, boss component A, and boss
component B. Slot/lane 7 is all-zero and reserved. Scheduling can reorder
work, but never changes a witness lane, actor ID, stable identity, transit
head, or issuer head.

Each source carries an opaque digest of its bounded observation rather than
the observation or mutable actor facts. Its actor and identity must match the
witness; both observed heads must still equal the witness heads. A mismatch is
stale and produces no output. The contract rejects retired boss-component
sources, nonzero reserved bytes, malformed eligibility masks, and output that
has been tampered with.

Every source has at most 16 observation work units and a schedule has at most
112. At least four distinct nonzero doctrine IDs are required across the seven
fixed roles. The scheduler stores no pointers in its result, allocates no heap
memory, and performs no I/O. The result is under 4 KiB.

## Intent eligibility and fallback

The scalar intent vocabulary is deliberately opaque: `ScalarHold`,
`ScalarAdvance`, `ScalarGuard`, `ScalarSupport`, `ScalarProbe`, `ScalarBreak`,
and `ScalarRecover` only describe bounded eligibility for a later adapter;
they do not cause gameplay. Every eligible mask must include `ScalarHold`.
The emitted fallback is always `ScalarHold`, so a missing, cancelled, stale,
or rejected policy cannot create a new action.

The seven accepted entries are ordered by a deterministic scalar key derived
from the admission digest, scheduling tick, stable identity, witness lane, and
doctrine ID. Stable identity and lane break a key collision. A fixed-cap
insertion sort establishes that order, after which each entry receives its
schedule ordinal. This is deterministic proposal ordering, not a scheduling
or AI-performance claim.

## Failure and ownership rules

Validation happens before a local candidate is copied to the output. Thus a
cancellation, stale head, lane violation, retired boss component, exhausted
work budget, invalid eligibility, weak doctrine diversity, or invalid
admission leaves caller output unchanged. The contract does not retain input
pointers after the call.

The future canonical-v8 integration must:

1. expand canonical actor/transit/issuer capacity to eight with lane 7
   reserved and encode those facts in the authoritative base state;
2. capture live bounded observations and heads at one fixed simulation tick,
   then call this contract outside state mutation;
3. independently translate eligible scalar values into legal canonical
   commands, validate them against current state, and record accepted/rejected
   results in save/replay/rollback traces; and
4. expose the result only as a consumer-facing proposal until replay,
   cancellation, stale-head, retired-component, and parity controls pass.

The focused test covers a positive deterministic proposal plus digest tamper,
cancellation atomicity, stale issuer head, reserved lane use, retired boss,
insufficient doctrine diversity, per-role work overage, and missing fallback
eligibility. It does not demonstrate canonical combat, AI, persistence,
interop, GPU execution, or device performance.
