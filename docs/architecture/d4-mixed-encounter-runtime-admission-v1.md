# D4 mixed encounter runtime admission v1

`POP-D4-005C` is a source-local startup witness between the sealed
`D4MixedEncounterPlanV1` proposal and the current native `ActorRoster`.  It
does not change Simulation authority: the witness is neither an actor creator,
tick executor, command admission path, combat owner, save/replay format,
public ABI, nor C# contract.

## Contract

The request synchronously reads one validated seven-role plan and one current
`ActorRoster`.  It binds roles in their fixed order—Wayfarer, allied champion,
ordinary hostile, enemy champion, Echo, boss component A, and boss component
B—to seven live `ActorId` values and `StableActorIdentity` values.  For each
binding, roster slot, transit lane, and issuer lane must equal its fixed index
from 0 through 6.  Slot/lane 7 is required to be an all-zero reserved tail.

Each binding preserves only source-plan identity/digest, encounter identity,
the immutable transit and issuer heads, the actor handle/identity, role, tell
mask, and counter class.  It intentionally does not retain an `ActorView` or
duplicate vitality, inventory, status, position, cooldown, mutable boss state,
or combat resolution.  `ActorRoster` and Simulation remain the authorities for
those facts.

The admission revalidates the candidate plan's D4 body witnesses, exact role
layout, active plan count, content head against the roster generation, readable
tells/counters, seven unique handles/identities, and two live boss witnesses.
The plan's boss components must still identify roles 5 and 6, parent the same
encounter, and pass the sealed action-witness rule; retired components reject.

## Resource and failure rules

All forms are fixed arrays, trivially copyable, pointer-free after admission,
and the result is statically bounded to 8 KiB.  It reserves eight resident
lanes, admits exactly seven, and accepts at most eight distinct tell bits.  It
allocates no heap storage and declares zero scratch bytes in its receipt.

Cancellation and every malformed, stale, duplicate, rebound, x5-body, retired
boss, nonzero-reserved-tail, or resource-limit failure leave caller output
unchanged.  The result and each binding carry deterministic FNV-1a divergence
witnesses over every retained field; these digests are not authentication.

## Composition seam

Root may add `latticewake_d4_mixed_runtime_admission` with
`src/sim/encounter/runtime/d4_mixed_encounter_admission_v1.cpp`, publicly
linking `latticewake_d4_mixed_encounter` and privately linking
`latticewake_sim` for `ActorRoster`.  Add
`d4_mixed_encounter_admission_v1_test` from its matching test source and link
it to that target plus `latticewake_embodiment` for the existing generator
fixture.  Canonical Simulation must separately choose any fixed-step consumer
and versioned save/replay representation; this witness deliberately supplies
neither.
