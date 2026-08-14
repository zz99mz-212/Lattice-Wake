# D4 doctrine proposal pack

Status: E1 standalone source and focused correctness only. This pack is not
linked from CMake, the AI runtime, simulation, content cooker, ABI, save, or
replay path. It makes no runtime-integration claim.

## Decision and authority boundary

This bounded lane addresses `AI-001` and `AI-002`, consumes the `CNT-001`
immutable D4 `BindingImage`, and follows the `CR-003` sealed-mechanics
independence boundary. The decision is to keep the pack as an exact scalar CPU
proposal evaluator. It reads one immutable, disclosed `ObservationPage` and a
caller-owned catalog of at most sixteen `LegalIntent` values, then returns one
catalog member. It has no simulation handle, callback, clock, persistence
handle, or mutable content view. Only the canonical simulation command boundary
may validate and commit a returned intent.

The binding check pins D4, runtime admission, content generation and digest,
the sealed mechanics digest, the required semantic role/capability, and an
accessible tell. `RoleBinding` does not disclose an individual content ID, so
this is deliberately a role-level proposal gate. Root must add exact catalog
and typed-closure identities before connecting any new proposal identity.

## Original bounded doctrines

| Doctrine | Finite tactic | Lawful counter and recovery | Deterministic fallback |
| --- | --- | --- | --- |
| Pathfinder, allied champion | Publishes one bounded Route-Song/axial-fold forecast with `InvokeRoutePulse`; the forecast never becomes traversal authority. | Age the forecast or take a disclosed covered route; Pathfinder waits at the last verified return if no pulse is legal. | `Wait` |
| Ora, enemy-champion proposal | Closes one already disclosed return seam with `DenyObservedSeam`; it cannot discover or erase a hidden route. | Publish an alternate return or force Ora away from the anchor; Ora retreats only over a disclosed return/defensible edge. | `RetreatObservedEdge`, then the lowest lawful candidate |
| Vesper, enemy champion | Guards one visible pending/active anchor objective rather than chasing an actor. | Draw Vesper from the anchor or end the defense's causal justification; a disclosed defensible return remains available. | `RetreatObservedEdge`, then the lowest lawful candidate |
| Trailseeker Echo | Tracks only an admitted edge carrying emitted harm evidence; evidence age is an explicit input. | Reconcile the wound, shelter, or publish a safer trail; loss of legal trail evidence causes a hold. | `Wait` |
| Mirrorwake Echo proposal | Enters only a published seam whose axis mask includes x4, matching a disclosed fold rather than an actor position. | Vary the route sheet or let the preview expire; it cannot infer another fold. | `RetreatObservedEdge`, then the lowest lawful candidate |
| Quiet-Bell Echo proposal | Answers only an observed hostile actor whose commitment tell is already visible. It has no proximity pursuit or vulnerability mode. | Break line or finish/cancel the telegraphed action before the answer window; without a visible tell it remains silent. | `Wait` |
| Anchor Colossus | Uses a six-node, forward-only Investigation → Telegraph → one-tick Guard → Commit → Recovery → Aftermath graph. | The named objective, accessibility-equivalent tell, and one-tick counter window are public; recovery always precedes aftermath. | Phase-specific `Wait`/guard/recovery candidate |

Every descriptor includes distinct text, shape, tone, and haptic tells plus a
named counter and recovery. None uses a color-only state, global pursuit mode,
temporary vulnerability transformation, raw player input, or hidden-axis
guessing. Mirrorwake, Quiet-Bell, and enemy Ora are new proposal identities:
they are not present in the current sealed D4 catalog and therefore cannot be
promoted or integrated without an owner-approved mechanics/content admission.
The sealed D4 mechanics currently defines Ora as allied; this pack does not
rewrite that fact.

## Anchor Colossus integration handoff

The proposal graph exposes the requested sequence without committing it:

1. `AnchorTelegraph` selects `TelegraphAnchorStrike` for one disclosed active or
   pending objective and proposes `GuardWindow` as the next phase.
2. `GuardWindow` lasts at most one canonical simulation tick and selects
   `Wait`; this prevents the boss policy from collapsing tell and impact into
   one decision.
3. During that tick the player may submit the existing Pathfinder
   `InvokeRoutePulse` semantic. The current D4 catalog names
   `ability.pathfinder.route-pulse` as an Anchor Colossus counter. The future
   command adapter must bind the pulse result to the telegraphed objective and
   exact objective/topology heads; the doctrine pack cannot treat a forecast
   as a guard by itself.
4. `CommittedStrike` may select `StrikeObservedActor` only after the simulation
   has canonically resolved that counter window. The runtime must bind the
   strike to the earlier objective head and reject stale/forged heads
   atomically. Successful Route Pulse/return resolution must route to the
   recovery opening; failure may resolve the disclosed strike and must still
   preserve the recovery path.

The exact next seam is therefore a root-owned, versioned simulation command
adapter for `TelegraphAnchorStrike`, the one-tick counter-window record,
Pathfinder `InvokeRoutePulse` as the cataloged boss guard/counter, and the
subsequent committed strike. The adapter must revalidate intent membership,
issuer sequence, objective/topology heads, timing, cost, and replay effects.
No edit to the existing policy/runtime/simulation vocabulary is made here.

## Bounds, cancellation, and reproducibility

- Observation: the existing fixed page maxima (32 edges, 4 actors, 1 weather,
  3 objectives) encode to at most 3,961 semantic bytes; the pack rejects above
  4,096 bytes.
- Legal catalog: 1–16 strictly ordered intents. One malformed or unobserved
  target rejects the entire request, and no partial winner is published.
- Work: at most 56 record units per decision. The caller declares an adequate
  budget and deterministic cancellation cadence; cancellation and deadline
  expiry return no intent.
- Time: deadlines and boss-phase durations use universe ticks, never wall
  time. Each doctrine has a commit cap of at most 64 ticks; the Colossus guard
  window is exactly one tick at this proposal layer.
- Memory/I/O: fixed arrays only, no hot-path allocation, file/network I/O,
  scheduler dispatch, codec, upload, synchronization, or readback.
- Replay: the receipt digest includes contract, doctrine, seed, authority
  heads, phase, and selected intent. It is advisory evidence, not a save or
  canonical replay record.

## Validation and negative controls

The focused test compiles the two new source files directly so no shared build
manifest is changed. It covers distinct same-facts actions for all seven
doctrines, role swapping, hidden observation, illegal/unobserved action,
missing tell/counter/fallback, stale head, cancellation without partial
publication, deadline expiry, work and intent caps, boss phase expiry and loop
rejection, deterministic fallback, no allocation, and no input mutation.

GCC 13.3.0 and Clang 22.1.7 both pass with C++20, strict warnings as errors,
ASan, and UBSan. This is focused E1 evidence, not a gameplay journey,
performance claim, or clean-export verdict.

## Rollback and unresolved risks

Rollback is deletion of the four standalone doctrine-pack files; no shared
schema, catalog, ABI, save, CMake, or runtime state changes are involved.

Before integration, root must resolve the absent sealed identities for
Mirrorwake and Quiet-Bell, the requested enemy-Ora role conflict, exact
content-ID binding instead of the current role-level gate, missing runtime
command vocabulary, player Route Pulse guard semantics, boss strike target
binding, persistence/replay phase records, and an accessible player journey.
