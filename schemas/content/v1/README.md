# Content catalog v1

`content-catalog.schema.json` is the portable structural envelope for an authored content pack. The normative D4 E1 checker is `tests/content/validate-d4-content.mjs`; it deliberately uses only Node built-ins so the catalog can be checked before an engine, C# tool, or content cooker exists.

The semantic catalog contains stable IDs, law-facing constraints, costs, timing, AI observation/fallback contracts, consequences, and resource declarations. `localization/en-US.json` contains player-facing words only. A consumer must resolve localization keys; it must not treat localized text, VFX, color, particles, or an AI policy as a source of canonical state.

This is an input contract for a future versioned C++ loader, bounded AI observation adapter, and C# view-model producer. It is not a save format, executable scripting language, or a replacement universe authority.

Run the focused E1 check:

```sh
node --test tests/content/content_catalog.test.mjs
```

The validator is intentionally linear in catalog entries plus declared references: it creates one ID index and checks each reference once. It rejects unknown fields only where they can create executable behavior; all effects are typed declarative requests for the eventual simulation resolver.
