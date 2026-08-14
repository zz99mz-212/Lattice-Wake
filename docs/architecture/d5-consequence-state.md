# D5 consequence state

`D5ConsequenceState` is the compact, pointer-free D5 campaign delta. It is
not a second simulation state, a content overlay, or a replacement for the
full D4 history.

## Authority and retention

The immutable D4 canonical anchor remains the complete history. A
`D5ContinuityState` is re-derived from that anchor and its D4 completion
attestation whenever this delta is derived or imported. The delta binds that
continuity digest, the parent anchor digest, a catalog/worldgen owner's already
admitted overlay digest, and the authoritative D5 head. It contains no raw
overlay pointer, no mutable actor resources, and no duplicated D4 combat or
causal ledger.

The maximum image is 8 KiB. It retains at most 16 stable actor identities, 8
faction deltas, and the final 8 source causal events as world-scar
predecessors. Every retained causal record is copied in its source order; its
meaning is then narrowly annotated by an aftermath choice.

## Explicit aftermath

Derivation always returns `Unresolved`: no relationship, route, recovery, or
world scar is inferred from a boss completion. While unresolved, the route is
locked. `choose_d5_aftermath` accepts only one exact, head-pinned choice:

| Choice | Roster consequence | Faction consequence | Scar | Route |
| --- | --- | --- | --- | --- |
| Bind Witness | First admitted identity becomes witness-bound | First admitted faction gains Concord | Concord marker | Concord route |
| Seal Wake | Last admitted identity becomes wake-sealed | Last admitted faction gains Censure | Seal marker | Veil route |

Both choices explicitly retain a recovery route. These are deterministic
consequence records; a later simulation/campaign owner decides how their
lawful effects are consumed.

## Integration contract

The future campaign owner supplies a `D5ConsequenceAdmission` only after
catalog/worldgen admission has produced an immutable overlay digest. It must
pin the freshly derived continuity digest, the D4 anchor digest, dimension 5,
and the current D5 canonical head. The campaign authority should retain only
the selected `D5ConsequenceState` beside the existing D4 anchor and revalidate
it through `import_d5_consequence_state` on save/replay recovery.

No ABI, persistence format, simulation session, catalog, or C# view consumes
this module yet. That integration must not expose a route as unlocked until an
explicit selected state validates at the exact D5 head.
