# Procedural visual-asset descriptors

`tools/visual-assets` deterministically proposes compact, content-addressed visual-material descriptors from the authored D4 catalog. It creates no mesh, texture, sound file, shader, cooked content, or simulation state. The proposal is repository-original and contains only parameters and procedural cue references; it is not a runtime authority.

Its input is the exact content catalog ID set for factions, champions, ghosts, bosses, weather, and traversal rules (the portal representation). The candidate has one descriptor per relevant catalog record, so unknown, duplicate, omitted, or wrong-kind source references are rejected. The tool also emits D4-D12 presentation tiers. Those tiers specify only projection/readability intentions: all added axes retain an explicit preview and shape, direction, text, audio, and haptic cue. They do not claim that the D5-D12 worlds or renderer are implemented.

Each descriptor supplies a multi-LOD geometry archetype, six fixed spectral primary wavelengths (405, 455, 520, 575, 610, and 660 nm), normalized PBR parameters, procedural VFX/audio references, a silhouette/pattern token, and estimated consumer/prosumer resource envelopes. The quality policy selects detail from available memory and frame time; it deliberately does not impose a gameplay feature cap. The CPU fallback is signal-complete (shape, text, audio, haptic) and never depends on particles or color alone.

The candidate is closed JSON. Its validator rejects unknown fields, bad provenance, unknown/duplicate references, color-only access, malformed or excessive LOD/material/particle budgets, material-signature collisions, unauthorized authority claims, and digest tampering. Candidate reproducibility is independent of relevant input-array ordering and is linear in relevant catalog entries plus descriptors.

Run the narrow test with:

```sh
node --test tests/visual-assets/procedural_descriptors.test.mjs
```

Generate an inspectable proposal with:

```sh
node tools/visual-assets/src/cli.mjs generate data/content/v1/slice_d4/catalog.json
```

Before any renderer or cooker consumes a proposal, a human must review it and author an explicit catalog/content-pipeline change. That later boundary owns asset licensing, measured device memory, accessibility user testing, rendering fallback behavior, and any final visual direction.
