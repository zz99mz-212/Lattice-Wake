# AI-001 bounded D4 policy contract

This directory is a source-local E1 contract. `decide_scalar` is the only
implemented policy evaluator. It consumes a caller-produced, immutable local
observation page and returns one exact member of a caller-produced legal-intent
catalog. It has no simulation, roster, combat, topology, renderer, UI, model,
training, or persistence handle and therefore cannot mutate authoritative game
state. A later simulation command adapter must validate the returned candidate
again before canonical application.

The current policies deliberately express four different D4 identities:

- `champion.pathfinder` is a Route-Song rescue warden. It treats disclosed
  bleeding and hazardous-route forecasting as more urgent than damage.
- `ghost.trailseeker` is an Echo Debt hunter. It follows only emitted trail
  evidence and gains no access to player input, unemitted bleeding, or hidden
  coordinates.
- `champion.rival.vesper` is an Unmoored Court anchor rival. It denies observed
  seams, guards defensible objectives, and retreats through an observed
  defensible return route when badly wounded.
- `boss.anchor-colossus` is the Garden Heart's inherited sentinel. Its
  universe-time phase order prefers a visible telegraph, anchor guard, then
  strike; the policy cannot create an untold attack.

IDs and all collection order are canonical. Edges, weather events, objectives,
and legal intents use strictly increasing stable IDs; actors use strictly
increasing `(universe_generation, spawn_serial)`. Every observed record carries
its instrument, source/delivery ticks, reference frame, horizon, precision,
uncertainty, exact age, occlusion result, disclosure permission, and source-state
digest. It must be tagged `AdmittedLocal`, cannot originate or arrive in the
current head's future, and cannot misstate its age. Stale authority heads,
future leakage, hidden/presentation-only records, unknown policies or observers,
malformed targets, unsorted inputs, and illegal intent vocabulary fail closed.

The hot path performs no heap allocation. A fixed 128-slot target table makes
validation and scoring `O(edges + actors + weather + objectives + legal
intents)` with a bounded probe constant. The D4 page limits (32 edges, 4 actors,
1 weather event, 3 objectives, and 16 legal candidates) are per-decision
perception budgets, not world or campaign caps. Logical worker receipts 1/2/4
produce the same scalar result; asynchronous completion is not an input.

Canonical observation, selected-intent, and decision-receipt encoders emit
packed little-endian semantic fields into caller-owned buffers. They never copy
native struct padding. Deadline, work, cancellation cadence, and deterministic
cancellation checkpoints are universe/work-unit values rather than wall time.

`make_policy_job_plan` describes bounded work for the shared scheduler with a
mandatory scalar CPU fallback and `DerivedConsumer` output admission. The
SPIR-V API validates metadata only: exact interface/device/driver receipts,
integer/bounds behavior, observation and legal-output confinement, worker
parity, device-loss fallback, full compile/upload/dispatch/sync/readback cost,
peak device memory, and a measured end-to-end win are required. There is no
shader, GPU dispatch, learned model, training pipeline, or inference claim in
AI-001.

## Known integration dependency

The current simulation command vocabulary contains only positive/negative x1
movement and `CombatProbe`. It cannot yet represent an observed-edge move,
Route Pulse, Causal Bandage, trail tracking, seam denial, objective guard, or
boss telegraph. AI-001 therefore stops at a derived legal-intent candidate. The
simulation owner must add a versioned command adapter/vocabulary before any of
these decisions can enter the authoritative tick.
