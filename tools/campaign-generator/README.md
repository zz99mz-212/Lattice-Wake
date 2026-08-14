# Campaign candidate generator / Latticewake Content Foundry

This dependency-free Node tool is an offline design aid. It deterministically
combines versioned templates into a bounded campaign graph and records exact
generator, catalog, seed, provenance, novelty, overlap, and resource receipts.
It neither emits executable code nor writes canonical simulation state.

`reviewForCatalogIntegration` is a fail-closed boundary. Even a successful
review returns only eligibility for a human-authored catalog change. It never
grants authority; the existing semantic validator and content cooker remain
separate required boundaries.

```sh
node tools/campaign-generator/src/cli.mjs generate request.json
node tools/campaign-generator/src/cli.mjs generate request.json --ndjson
node tools/campaign-generator/src/cli.mjs review request.json candidate.json review.json
node --test tools/campaign-generator/test/*.test.mjs tests/campaign-generator/*.test.mjs
```

The NDJSON mode streams only after the complete candidate passes validation,
so cancellation or a failed constraint never exposes a partial publishable
candidate. Input size is bounded by hard limits, retained output is bounded by
the request, and chunks contain at most the requested number of nodes.

## Content Foundry v2

The v2 offline tranche consumes the real authored D4 catalog and `en-US`
localization through `src/catalog-adapter.mjs`, then emits a typed proposal
with fact, allied/enemy/ghost/boss actor, quest, weather, and season-arc nodes.
Actors carry authored Q/W/E/R/D/F references, legal-intent fallback pins,
multi-modal tells, counters, injury/departure grammar, and boss finite phase
graphs. Proposals remain non-authoritative and must pass the existing semantic
validator and cooker after human review.

```sh
node tools/campaign-generator/src/cli.mjs foundry-generate request.json
node tools/campaign-generator/src/cli.mjs foundry-generate request.json --ndjson
node tools/campaign-generator/src/cli.mjs foundry-review request.json proposal.json review.json
node tools/campaign-generator/src/cli.mjs foundry-archive request.json proposals.json
node --test tests/content/procedural_factory.test.mjs
```

`foundry-archive` performs hard validation before deterministic digest-order
cell insertion. It rejects more than 128 input proposals before accumulation,
meters one validation unit per candidate, and retains at most the configured
rejection receipts (64 by default). It is a bounded MAP-Elites-style design
archive, not learned content, runtime state, or a catalog promotion mechanism.
Foundry sources must bind to an adapted authored origin's exact license and
digest evidence. Accepted reviews require a canonical
`content-review-artifact/v1` bound to the proposal digest; a review digest is
the SHA-256 of that artifact. See
`docs/architecture/content-factory.md` for the authority, provenance,
complexity, cancellation, and rollback contract.

Adapter authority is process-local identity held in a private `WeakSet`; it is
not a symbol/property that reflection, cloning, spreading, or copied metadata
can forge. Public validation accepts a full request, not a caller-supplied
`{adapter: ...}` context.
