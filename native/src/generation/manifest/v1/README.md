# Procedural generation manifest v1

This directory owns the fixed, deterministic foundry-input contract. It does
not generate topology, actors, materials, audio, or video frames and it does
not own simulation state. It derives one domain-separated seed and receipt for
each of the nine world dimensions (D4 through D12), topology, habitats,
resources, climate, materials, the Möbius color field, audio timbre,
actors/embodiments, factions, lore events, bosses, loot, accessibility
variants, celestial systems, terrain, hydrology/atmosphere, ecology,
settlements/cultures, quests, route networks, portals/fountains, abilities,
encounters, relationships, scars, dialogue facts, music/acoustics, animation
variants, training curricula, observation, and time/causality.

Every request supplies catalog bytes and the expected catalog identity for
proposal binding. This is structural validation, not catalog admission. The
manifest is proposal-only (`canonical_state == 0`), and no generated result can
be promoted through this API. E1 exposes nonconstructible validator and
execution-verifier capability types, but deliberately has no issuer or trusted
registry: both authority entry points always return `MissingValidation`, even
for non-null pointer-shaped forgeries. A validator-owned later integration must
implement the trusted registry before any consumer may treat a proposal as
catalog/legal/gameplay admitted. Foundry workers must still submit candidates
to catalog, law, gameplay, accessibility, provenance, and originality gates.

The domain declaration carries *unverified declared telemetry*: active/visited
sparse-item counts, emitted item/relation counts, maximum observed fanout, and
work units. Proposal building checks internal relationships and fixed bounds,
but does not claim those declarations describe the executed generator or prove
linear/sublinear complexity. `validate_procedural_manifest_execution_v1` is a
reserved fail-closed seam for the future external execution verifier. Until it
is implemented, the no-dense-Cartesian requirement has no execution evidence.
No field describes a D-dimensional volume. Cancellation is sampled before and
between domain derivations; output is copy-committed after structural checks.

`MobiusCodecBindingV1` is an explicit one-half-twist, orientation-reversing
seam contract. It binds the spectral and spatial child generations and seeds to
the color-field domain, binds the audio-timbre child to the same topology
generation, and provides separate deterministic video-spectral,
video-spatial, audio-spectral, audio-spatial, and audio-timbre seeds for
video/audio codec consumers. It is a presentation/codec child and cannot
become canonical gameplay state.

Hardware scaling is deliberately outside `ProceduralGenerationManifestV1`.
`derive_hardware_presentation_variant_v1` can change density and LOD only and
retains the source proposal digest. The contract therefore prevents hardware
selection from rewriting declared world identity, topology, actors, or replay
inputs; this is not runtime device or solvability evidence.

## Integration map (one writer)

The root CMake owner should add exactly:

```text
library: latticewake_procedural_generation_manifest_v1
  native/src/generation/manifest/v1/procedural_generation_manifest_v1.cpp
  PUBLIC include directory: native/src
  PUBLIC link: latticewake_content_catalog
  warnings: latticewake_warnings

test: procedural_generation_manifest_v1_test
  native/tests/generation/manifest/v1/procedural_generation_manifest_v1_test.cpp
  PRIVATE link: latticewake_procedural_generation_manifest_v1
```

The focused test requires the current catalog fixture only as test data. It
must be run in strict warning mode and under AddressSanitizer/UndefinedBehaviorSanitizer.
No `Simulation`, renderer, codec implementation, CMake fragment, or existing
generator source belongs in this directory. Root integration remains the only
writer of `native/CMakeLists.txt`.

Assignment boundary: the owned files are the v1 header, implementation,
focused test, and this integration map. There is no admission authority in E1;
the catalog is structurally checked for proposal identity and both external
validator seams fail closed. Intended consumers are offline proposal foundries
and presentation/codec child generators. The fixed declaration budget is
4,096 active/visited/emitted sparse items,
8,192 sparse relations, fanout 64, and 16,384 declared work units per domain.
Exit evidence is strict GCC/Clang warning-clean
execution plus AddressSanitizer/UndefinedBehaviorSanitizer execution. A
failed build or validation leaves the previous output untouched. Rollback is
to the prior versioned manifest namespace; v1 is not silently migrated. The
root integration owner is responsible for the sole CMake change and broad
serial gates.

The canonical proposal transport is an explicit little-endian byte stream from
`encode_procedural_manifest_canonical_v1`; tests compare those bytes and the
digest, never `memcmp` over C++ object padding. No validation witness appears
in the bytes because E1 cannot issue one. Passing
`validate_procedural_manifest_authority_v1` remains an unavailable integration
gate, not a release claim.
