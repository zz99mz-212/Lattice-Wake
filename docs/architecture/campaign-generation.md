# Governed campaign generation

Status: proposed prototype decision; source presence and focused correctness
only. This document does not claim integrated runtime or shipped-content
evidence.

## Decision and requirements

This lane implements the offline deterministic-grammar fallback for O.11,
O.15, O.19, GEN-002, CNT-001, and GENAI-002. It reduces content-design search
time without promoting generated prose, code, graph nodes, or receipts into
game state.

The original v1 candidate API remains supported. The bounded v2 Latticewake
Content Foundry tranche is implemented beside it in
`tools/campaign-generator/src/catalog-adapter.mjs` and
`src/content-factory.mjs`; its typed fact/actor/event and quality-diversity
contracts are specified in `docs/architecture/content-factory.md`. v2 uses
the actual authored D4 catalog and localization through a strict adapter, so
it does not weaken the authority boundary described below.

The current content authority is the versioned authored catalog accepted by its
semantic validator and content cooker. The campaign generator is only a
consumer of pinned catalog templates and declared world, dimension, climate,
accessibility, causality, and resource constraints. Its output is a proposal.
The native simulation is not linked, imported, or called by this tool.

```text
authored template catalog + pinned constraints + seed
                       |
                       v
        deterministic CPU grammar/constraint pass
                       |
              bounded candidate + receipts
                       |
          structural/adversarial validation
                       |
            explicit human review receipt
                       |
       eligible for authored catalog integration
                       |
      existing semantic validator + content cooker
                       |
        cooked content (authority boundary elsewhere)
```

No arrow before the final existing cooker boundary grants content authority.
`reviewForCatalogIntegration` deliberately returns
`authority_granted: false`, even after acceptance.

## Contract

An input pins:

- request, generator, and catalog versions plus catalog SHA-256;
- a canonical unsigned decimal seed;
- allowed worlds and climates, operational D4-D12 dimension, required axis,
  and a declaration that removing that axis changes the route;
- exact bounded counts for lore motifs, champions, ghosts, bosses, quests, and
  weather arcs;
- maximum nodes, edges, output bytes, work units, stream-chunk nodes, active
  actors, tells, and weather events;
- source identity, license, digest, and protected text phrases;
- declarative actor templates with complete Q/W/E/R/D/F slots, legal-intent
  boundary, tells in multiple modalities, and counterplay.

The candidate carries stable content-addressed IDs; a campaign graph; causal
boss-to-quest and recoverable route relations; accessible tells; resource
declarations; and provenance, novelty, source-overlap, resource, and
reproducibility receipts. It contains no commands, callbacks, executable
expressions, or simulation handles.

Stable IDs bind generator ID/version, catalog ID/generation/digest, seed,
category, template ID, and candidate index. Selection sorts unordered inputs
before applying a SHA-256-derived rotation. Request order and asynchronous
completion order therefore cannot affect the proposal. There is currently one
CPU implementation and no accelerator request surface; CPU is both correctness
baseline and fallback.

## Work, memory, streaming, and cancellation

One work unit is one bounded comparison, phrase scan, node-retention sample, or
edge emission; node construction is charged two units. This is a design-tool
budget rather than simulation time. The implementation polls cancellation at
each charged step. An `AbortSignal`, caller predicate, or deterministic
`cancel_after_work_units` can cancel. A cancelled run throws a receipt with
`published_nodes: 0`.

Hard limits cap templates, sources, protected phrases, identifier/text bytes,
nodes, edges, output bytes, work, and chunk size. The resource receipt records
work, graph counts, final canonical JSON bytes, and the largest serialized
candidate prefix sampled while constructing the graph. The latter is labeled
an estimate rather than a process-RSS measurement. A successful candidate can
be streamed as bounded node chunks followed by one completion receipt. Chunks
are exposed only after whole-candidate validation, so cancellation and
rejection never publish a partial proposal.

The generator has no thread pool, scheduler, filesystem writer, network path,
GPU path, or background task. Deadline integration is intentionally absent;
work-unit cancellation is the deterministic local substitute until a design
tool scheduler supplies a non-authoritative request envelope.

## Admission and negative controls

Validation is fail-closed. It checks request pins and candidate digest;
identity uniqueness; graph references; boss/quest predecessor order; recovery
routes; required-axis use; complete kits and counterplay; legal-intent-only AI;
hidden-information and color-only failures; source overlap; within-candidate
deduplication; node/edge/output/runtime budgets; and false authority flags.

Source-overlap rejection compares normalized five-word SHA-256 fingerprints
against the protected phrases supplied with each provenance record. This is a
deterministic contamination tripwire, not a general plagiarism oracle. Human
review and source/license review remain mandatory. An accepted review pins the
candidate digest, reviewer identity, review-artifact digest, and validator
version, then names the next boundary: an authored catalog change and the
existing content cooker.

Tests include deterministic reproduction and request-order independence;
unsatisfiable template sets; cancellation; hidden information; color-only
tells; impossible graph routes; broken boss/quest causality; dimension
ablation; source overlap; resource caps; bounded streaming; and human-review
failure/success without authority promotion.

## Integration and rollback

Root integration may later add an explicit catalog-template export owned by the
content lane. Until then, requests are standalone versioned inputs and no
existing authored catalog or public schema is changed. A future UI may consume
candidate chunks for comparison, but must display candidate/rejected/reviewed
status and may not call simulation mutation APIs.

Rollback is removal or disabling of `tools/campaign-generator/**`; cooked
content and simulation behavior are unaffected because there is no runtime
dependency. If a generator version changes, old receipts retain their pinned
version and must not be silently regenerated by the new implementation.
