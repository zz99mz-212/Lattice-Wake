# Universe climate manifest contract

`ClimateManifest` schema v1 remains byte compatible for current CLM-001 and
CLM-002 fixtures. Schema v2 is an explicit operational extension: a v1
producer cannot set, encode, or acquire v2 gameplay bindings implicitly.

Every v2 effect has a closed unit, target scope and identity, combination law,
per-event range, aggregate range, and player-disclosure requirement. The
closed semantic families cover route cost, traversal, visibility, audio,
material, resources, combat, AI observations, portals, trail lifetime,
fountain demand, boss warning lead, faction routes, quest timing, survival,
population migration, and presentation density. `combine_effect_value` uses
exact checked integers and publishes its output only on success.

Each v2 event type names one sparse zone and explicit required-route, shelter,
and recovery bindings. Sorted bindings map topology nodes, edges, seams, and
resource identities to that zone. Topology identities pin the manifest's
topology head; resources pin its material head. Safety identities must be
declared preserved during weather: a future gameplay reducer may alter their
cost or risk, but it may not remove the route, shelter, or recovery topology.

V2 manifest admission is
`O(F + Z + B*log(Z) + T*K*log(B))` for forcings, zones, sorted sparse
bindings, event types, and their fixed-bounded effect count `K`; the three
safety lookups per event type are absorbed by the latter term. Binding lookup
is `O(log B)` and effect combination is `O(1)`. `B` is independently capped
at 256 entries and by the manifest's smaller resident budget. The manifest
uses at most 64 KiB of canonical scratch, performs no heap allocation, creates
no threads, and never enumerates a coordinate volume.

The focused little-endian v2 vectors are:

- manifest: 800 bytes, FNV-1a-64 `1478011299419020605`;
- event: 210 bytes, FNV-1a-64 `8281333302579158468`.

FNV is a deterministic indexing/corruption aid only. Complete canonical bytes
remain the equality authority. This directory defines and validates climate
metadata; it does not evolve weather or integrate climate into simulation.
