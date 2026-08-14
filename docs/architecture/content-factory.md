# Latticewake Content Foundry v2

Status: bounded offline design tool; source presence plus focused CPU
correctness (`E1`). This tranche does not claim trained models, runtime
content authority, GPU execution, or shipped generated content.

## Decision

The Content Foundry reduces campaign design search time with a deterministic,
typed grammar over the real authored D4 catalog. It is deliberately a proposal
consumer, not a second catalog or simulation authority:

```text
authored catalog + en-US localization + source/license pins
                         |
                         v
       strict adapter (references, provenance, seasons, tells)
                         |
                         v
 deterministic fact / actor / event graph proposal (seeded)
                         |
                 hard validation + receipts
                         |
              human review (still non-authoritative)
                         |
              authored catalog edit + existing cooker
```

The adapter copies the catalog and localization into deterministic indexes;
the generator never returns a mutable authored object. No generated node,
prose field, review receipt, quality-diversity archive, or stream chunk can
enter canonical simulation state. The existing semantic validator and content
cooker remain mandatory boundaries after a human-authored catalog change.

The v2 proposal schema preserves the earlier campaign-generator v1 API and
adds typed content for:

- fact nodes with origin fact, doctrine, contradiction, motivation, and
  faction/world relationships;
- actor nodes explicitly classified as allied, enemy, ghost, or boss, with
  authored Q/W/E/R/D/F references, bounded observation/fallback policy, legal
  intents, accessible tells, counters, injury/bleeding recovery, and
  persistence/departure grammar;
- boss finite phase graphs where every non-terminal phase has a warning,
  counter, recovery route, and legal next phases;
- quest and weather events causally connected to actors and facts; weather is
  universe-time forecasted, non-lethal by default, and retains a shelter or
  inverse route;
- season arcs linking universe-time season, weather, quest consequence, actor
  consequence, required-axis material effect, and recovery route.

## Pins and provenance

Requests pin the foundry ID/version, unsigned decimal seed, catalog ID,
generation, canonical SHA-256, localization SHA-256, D4 world/climate/axis
envelope, counts, budgets, and source IDs/licenses/digests. Each request source
must also name an adapted authored `origin_id`; its license and digest must
exactly match the adapter's origin evidence. For the repository-original D4
slice this is the canonical digest of the authored origin record and the
catalog's repository-owner-authored license—not an invented external-license
claim. Protected source phrases are checked using deterministic normalized
five-word fingerprints. This is a contamination tripwire, not a plagiarism
oracle; owner permission and a human license review remain necessary. Missing
localization, stale catalog generation/digest, unbound source evidence, source
overlap, missing origin, role confusion, or missing review data fails closed.

The adapter validates every reference against the actual D4 catalog and
requires the catalog's seasonal universe clock, multi-modal non-color tells,
legal-intent AI boundary, authored anchors, weather recovery, and lawful D4
access. It rejects missing or cross-category references before grammar runs.
Adapter trust is a module-private `WeakSet` of the exact in-process adapter
object; reflection, structured cloning, copied symbols, and object spreading
cannot recreate authored authority. Exported proposal validation similarly
accepts only a normalized context created inside this module or a full public
request, never an arbitrary `{adapter: ...}` object.

## Determinism, complexity, and cancellation

Unordered inputs are copied and sorted by stable identity. Selection is a
SHA-256-derived rotation over sorted authored entries. IDs bind generator,
catalog digest, seed, category, source identity, and index. Candidate graph,
edge, receipt, and stream ordering are canonical. The intended work bound is

`O(N log N + E log E)`

for `N` admitted entries/nodes and `E` graph edges; the source adapter's
semantic reference pass is linear in entries plus references. Hard caps bound
catalog bytes, localization bytes, sources, protected phrases, nodes, edges,
output bytes, active actors/tells/weather, work units, stream chunks, and
quality-diversity cells.

Cancellation is polled at deterministic work units and occurs before proposal
publication. The generator has no filesystem writer, network, learned model,
GPU dispatch, runtime callback, or background worker. A future scheduler can
run independent seeds, but candidate acceptance remains CPU-validation-first.
The QD archive meters one validation unit per input candidate and rejects an
input larger than the configured 128-candidate cap before retaining candidates.

## Quality-diversity archive

`buildQualityDiversityArchive` is a bounded MAP-Elites-style archive, not a
training authority. It validates every proposal first, permits candidates with
different explicitly pinned seeds while retaining the same catalog/constraints,
sorts valid candidates by digest, and inserts the first digest into each
feature cell. Actor class/source signatures, lore source, boss phase count,
weather count, season count, and required axis are the current deterministic
features. Invalid candidates are retained only in a bounded rejection receipt
(64 entries by default); the full rejection count and truncation flag remain
available without retaining an unbounded error list. Input or worker
completion order therefore cannot alter the archive. A 129-proposal input is
rejected before candidate validation or cell accumulation.

Review is also cryptographically bound. An accepted review must carry a
`latticewake/content-review-artifact/v1` artifact whose canonical semantics
include the exact proposal digest, proposal schema, reviewer, scope, and
validator version. The artifact carries its own semantics digest, and the
outer review digest must be the SHA-256 of that exact artifact. A resealed or
otherwise changed candidate, artifact, or review digest is not integration
eligible.

## Validation and next boundary

The focused test `tests/content/procedural_factory.test.mjs` exercises real
D4 adapter acceptance, seed/order parity, stale pins, adapted-origin
localization/license/digest provenance, role confusion, missing actor tells,
counters and fallbacks, unresolved fact/event relationships, color-only tells,
incomplete bosses, lethal weather without recovery, axis ablation, orphan
causal graphs, budgets, cancellation, resealed-digest review attacks,
non-authoritative review, 129-candidate archive rejection, bounded rejection
retention, and deterministic quality-diversity insertion. Run it with:

```sh
node --test tests/content/procedural_factory.test.mjs
```

The CLI keeps v1 commands and adds `foundry-generate`, `foundry-review`, and
`foundry-archive`. These commands emit JSON/NDJSON only and never write the
authoritative catalog. Root should run the complete content, campaign,
training, and visual Node suites after integration. A future integration must
be an explicit authored catalog edit, re-run the existing validator and cooker,
and retain the proposal/review receipts; no direct generator-to-runtime import
is permitted.
