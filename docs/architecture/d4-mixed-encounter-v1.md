# D4 mixed encounter startup plan v1

`POP-D4-005B` defines a source-local, deterministic startup proposal for a
mixed D4 encounter. It is not an `ActorRoster`, combat, persistence, replay,
public ABI, content catalog, or bootstrap authority. Root integration must
explicitly decide whether and how to import an admitted proposal.

The proposal has a capacity of eight slots and requires exactly seven fixed
roles: Wayfarer, allied champion, ordinary hostile, enemy champion, Echo, boss
component A, and boss component B. A selected actor's stable roster slot is
its issuer lane. Slots, lanes, identities, and roles are unique.

## Admission boundary

Each candidate contains an existing sealed `EmbodimentManifestV1` and a
versioned head tuple: content, law, habitat, faction, and doctrine. D4 body
admission requires exactly x1--x4 (`0x000f`) supported axes; any x5 or higher
body is rejected. It also checks the support-medium bit against the habitat's
declared mask and verifies the embodiment law, habitat, and faction receipts
against that same head tuple.

Candidate search is input-order deterministic and capped at 64 attempts for
each role. It produces no output until every role, diversity rule, and boss
graph has passed. Cancellation, an exhausted role search, malformed candidate,
invalid boss graph, and resource-limit input leave the caller's output
untouched.

The immutable, pointer-free plan is constrained to 2 KiB; the full request
staging image is constrained to 1 MiB. It contains only identities, sealed
digest witnesses, roles, lanes, heads, readable tell and counter classes, and
boss action witnesses. It excludes position, vitality, statuses, inventory,
cooldowns, observations, mutable boss state, and combat resolution. Those
remain the sole responsibility of `ActorRoster` and the canonical simulation.

## Diversity and boss constraints

The plan requires at least three mechanical signatures, three doctrine/team
roles, two sensory profiles, and three player counter classes. The allied and
enemy champions must differ in at least four domains, including two gameplay
domains and a new counter class; fewer than three domains is a near-clone
rejection.

The boss graph is an existing sealed `MultiBodyBossGraphV1` restricted to two
components whose stable identities match the two boss entries and whose parent
is the encounter identity. It must retain connected energy and command links.
Retired components cannot pass the action-admission helper.

## Integration seam

Root should add a dedicated static target containing the three new source
files, linked against `latticewake_embodiment`; no existing CMake, bootstrap,
ActorRoster, persistence, ABI, or content contract is modified by this slice.
The test executable additionally compiles the embodiment generator fixture and
links that target. Before canonical import, add a fixed-step command-admission
consumer and versioned save/replay encoding owned by the canonical simulation
lane.
