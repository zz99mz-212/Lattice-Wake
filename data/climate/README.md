# Climate contract data, schema version 1

`native/src/universe/climate/climate_manifest.hpp` is the CLM-001 source
authority. This directory records the data-facing rules that future world
definitions and persistence adapters must obey; it is not a second climate
authority and it contains no weather evolution solver.

An admitted manifest has one stable manifest ID and generation and pins its
Universe, world, world head, Universe-law head, celestial solution, topology
head, material head, field head, weather grammar, forecast model, and scalar
CPU fallback. Changing any pinned value creates a different canonical digest.

A seasonal calendar is either:

- `Aseasonal`, with exact duration `0/1`, no season entries, and no forcing
  marked as a seasonal driver; or
- `Cyclic`, with a reduced positive rational cycle duration in canonical
  Universe ticks, chronologically ordered season IDs and phase numerators,
  and at least one lawful forcing marked as the seasonal driver.

Forcings, sparse topology zones, event types, effects, and accessibility cues
use sorted stable identities. Fixed-capacity inactive entries must be zero/default
so they cannot hide save or replay state. Zones refer to sparse topology-region
IDs and a subset of the twelve operational axes; no coordinate extent implies
a dense allocation.

Weather event records carry the manifest ID, generation, digest, world/law/
topology heads, exact season at their canonical start tick, a bounded start
forecast interval and confidence, finite duration/update cadence, and values
for every declared typed effect. Every mechanical effect is disclosed. Every
event type has a spatial cue, text cue, and audio or haptic equivalent in
addition to shelter, counterplay, and recovery rules. Color-only warnings and
presentation-only events are invalid.

The canonical encoding is field-order, little-endian, and excludes the cached
manifest digest. Counts are unsigned 64-bit values; enum and Boolean fields
are unsigned 8-bit values; signed values preserve their two's-complement bit
pattern. The focused golden fixture currently has:

- manifest encoding: 518 bytes, FNV-1a-64 digest
  `4767232197461309204`;
- weather event encoding: 206 bytes, FNV-1a-64 digest
  `2955057549221291766`.

FNV is only a deterministic corruption/indexing aid. Exact identity compares
the complete canonical byte streams after comparing digests.

Resident hard limits are metadata admission guards: 4,096 regions, 4,096
fronts, 8,192 boundaries, 4,096 sources, 1,024 observers, and 1,024 active
events. A manifest may set smaller limits. Runtime event validation is linear
in emitted events and their fixed-bounded effect lists and rejects an
over-budget batch before scanning it. CLM-002 owns sparse evolution, forecast
generation, parallel CPU execution, and any SPIR-V candidate.
