import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
import {adaptAuthoredCatalog, sha256} from '../../tools/campaign-generator/src/catalog-adapter.mjs';
import {
  CONTENT_PROPOSAL_SCHEMA,
  FOUNDRY_ID,
  FOUNDRY_REQUEST_SCHEMA,
  FOUNDRY_VALIDATOR_VERSION,
  FOUNDRY_VERSION,
  REVIEW_ARTIFACT_SCHEMA,
  buildQualityDiversityArchive,
  generateContentProposal,
  reviewContentProposal,
  validateContentProposal,
} from '../../tools/campaign-generator/src/content-factory.mjs';

const root = new URL('../../', import.meta.url);
const catalog = JSON.parse(fs.readFileSync(new URL('data/content/v1/slice_d4/catalog.json', root)));
const localization = JSON.parse(fs.readFileSync(new URL('data/content/v1/slice_d4/localization/en-US.json', root)));

function request(seed = '7') {
  return {
    schema: FOUNDRY_REQUEST_SCHEMA,
    generator: {id: FOUNDRY_ID, version: FOUNDRY_VERSION},
    seed,
    catalog: {catalog: structuredClone(catalog), localization: structuredClone(localization)},
    catalog_pin: {id: catalog.catalog.id, generation: catalog.catalog.generation, digest: sha256(catalog), localization_digest: sha256(localization)},
    constraints: {dimension: 4, world_ids: ['world.d4.lattice-garden'], climate_ids: ['climate.glass'], required_axis: 'x4', axis_effect_material: true},
    counts: {lore_motifs: 1, allied: 1, enemy: 1, ghost: 1, boss: 1, quest: 1, weather: 1, season_arc: 1},
    budgets: {max_nodes: 32, max_edges: 128, max_output_bytes: 512 * 1024, max_work_units: 100_000, max_stream_chunk_nodes: 8,
      max_active_actors: 4, max_active_tells: 8, max_weather_events: 1, max_archive_cells: 8, max_archive_candidates: 128, max_rejection_receipts: 4},
    sources: [{id: 'source.repository-original', origin_id: 'origin.repository-original', license: 'repository-owner-authored', digest: sha256(catalog.origins[0]), protected_phrases: []}],
  };
}

function codes(value) { return validateContentProposal(value, request()).reasons.map((reason) => reason.code); }

function acceptedReview(proposal) {
  const candidateDigest = proposal.receipts.reproducibility.candidate_digest;
  const artifact = {schema: REVIEW_ARTIFACT_SCHEMA, decision: 'accept', candidate_digest: candidateDigest, proposal_schema: CONTENT_PROPOSAL_SCHEMA,
    review_scope: 'content-proposal-v2', reviewer_id: 'human.ada', validator_version: FOUNDRY_VALIDATOR_VERSION};
  artifact.semantics_digest = sha256(artifact);
  return {decision: 'accept', reviewer_id: artifact.reviewer_id, validator_version: FOUNDRY_VALIDATOR_VERSION, artifact, review_digest: sha256(artifact)};
}

function resealCandidateDigest(candidate) {
  candidate.receipts.reproducibility.candidate_digest = sha256({identity: candidate.identity, pins: candidate.pins, constraints: candidate.constraints,
    graph: candidate.graph, features: candidate.features, provenance: candidate.receipts.provenance, novelty: candidate.receipts.novelty, source_overlap: candidate.receipts.source_overlap});
}

test('strict authored adapter pins real D4 catalog/localization and returns sorted immutable indexes', () => {
  const adapter = adaptAuthoredCatalog({catalog, localization});
  assert.equal(adapter.schema, 'latticewake/content-foundry-adapter/v2');
  assert.equal(adapter.source_counts.entries, 67);
  assert.equal(adapter.source_counts.localization_keys, 134);
  assert.deepEqual(adapter.indexes.actors.map((entry) => entry.id), [...adapter.indexes.actors].map((entry) => entry.id).sort());
  assert.equal(adapter.authority, 'authored-catalog-only');
  assert.notEqual(adapter.indexes.worlds[0], catalog.worlds[0]);
  assert.deepEqual(Object.getOwnPropertySymbols(adapter), [], 'adapter trust must not be reflectively stored');
  for (const forgedSerialized of [
    structuredClone(adapter),
    Object.assign({}, adapter),
    Object.defineProperty(structuredClone(adapter), Symbol('copied-sentinel'), {value: true, enumerable: true}),
  ]) {
    const forgedRequest = request();
    forgedRequest.catalog = forgedSerialized;
    assert.throws(() => generateContentProposal(forgedRequest), (error) => error.code === 'untrusted-adapter');
  }
});

test('exported validation cannot trust an arbitrary adapter context object', () => {
  const proposal = generateContentProposal(request());
  const genuineAdapter = adaptAuthoredCatalog({catalog, localization});
  const forgedContext = {adapter: genuineAdapter};
  const result = validateContentProposal(proposal, forgedContext);
  assert.equal(result.valid, false);
  assert.equal(result.reasons[0].code, 'unsupported-request');
});

test('same seed and pins produce byte-identical typed fact/event proposal independent of order', () => {
  const first = generateContentProposal(request());
  const reordered = request();
  reordered.constraints.world_ids.reverse();
  reordered.sources.reverse();
  const second = generateContentProposal(reordered);
  assert.equal(JSON.stringify(first), JSON.stringify(second));
  assert.equal(first.schema, CONTENT_PROPOSAL_SCHEMA);
  assert.ok(first.graph.nodes.some((node) => node.type === 'fact'));
  assert.ok(first.graph.nodes.some((node) => node.type === 'event' && node.kind === 'season_arc'));
  assert.equal(first.authority.canonical_state, false);
  assert.equal(first.authority.runtime_dependency, false);
  assert.notEqual(first.receipts.reproducibility.candidate_digest, generateContentProposal(request('8')).receipts.reproducibility.candidate_digest);
});

test('proposal carries actor roles, lore grammar, complete kit refs, tells, counters, and finite boss phases', () => {
  const proposal = generateContentProposal(request());
  const actors = proposal.graph.nodes.filter((node) => node.type === 'actor');
  assert.deepEqual(actors.map((actor) => actor.actor_class).sort(), ['allied', 'boss', 'enemy', 'ghost']);
  for (const actor of actors) {
    assert.equal(actor.ai.legal_intents_only, true);
    assert.equal(actor.ai.hidden_information_required, false);
    assert.deepEqual(Object.keys(actor.kit_refs ?? {}).sort(), ['D', 'E', 'F', 'Q', 'R', 'W'].sort());
    assert.ok(actor.tells.length > 0 && actor.tells.every((tell) => tell.color_only === false && tell.modalities.includes('audio')));
    assert.ok(actor.counter_refs.length > 0);
    assert.equal(actor.persistence.grammar.injury.lethal, false);
    if (actor.actor_class === 'boss') {
      assert.equal(actor.boss_phase_graph.finite, true);
      assert.ok(actor.boss_phase_graph.phases.every((phase) => phase.warning_tell_refs.length && phase.counter_refs.length && phase.recovery_refs.length));
    }
  }
});

test('stale generation/digest and missing localization/provenance fail closed', () => {
  const stale = request();
  stale.catalog_pin.generation = 99;
  assert.throws(() => generateContentProposal(stale), (error) => error.code === 'stale-catalog-pin');
  const staleDigest = request();
  staleDigest.catalog_pin.digest = '0'.repeat(64);
  assert.throws(() => generateContentProposal(staleDigest), (error) => error.code === 'stale-catalog-pin');
  const missingLocalization = structuredClone(catalog);
  const missing = structuredClone(localization);
  delete missing['champion.pathfinder.name'];
  assert.throws(() => adaptAuthoredCatalog({catalog: missingLocalization, localization: missing}), (error) => error.code === 'missing-localization');
  const missingSource = request();
  missingSource.sources = [];
  assert.throws(() => generateContentProposal(missingSource), (error) => error.code === 'missing-provenance');
  const missingReference = structuredClone(catalog);
  missingReference.weather[0].counterplay.recovery_route_id = 'traversal.missing';
  assert.throws(() => adaptAuthoredCatalog({catalog: missingReference, localization}), (error) => error.code === 'missing-reference');
});

test('season arcs use the real universe-time clock and link weather, quest, actor, and recovery consequences', () => {
  const proposal = generateContentProposal(request());
  const arc = proposal.graph.nodes.find((node) => node.kind === 'season_arc');
  assert.equal(arc.event.time_basis, 'universe');
  assert.equal(arc.event.clock_source, 'universe-time-and-world-forcing');
  assert.ok(arc.event.weather_refs.length > 0);
  assert.ok(arc.event.quest_refs.length > 0);
  assert.ok(arc.event.actor_consequences.length > 0);
  assert.ok(arc.event.recovery_route_refs.length > 0);
});

test('negative controls reject role confusion, hidden AI/color-only tells, orphan graph, and axis ablation', () => {
  const proposal = generateContentProposal(request());
  const role = structuredClone(proposal);
  role.graph.nodes.find((node) => node.type === 'actor').actor_class = 'ghost';
  assert.ok(codes(role).includes('role-confusion'));
  const hidden = structuredClone(proposal);
  const actor = hidden.graph.nodes.find((node) => node.type === 'actor');
  actor.ai.hidden_information_required = true;
  actor.tells[0].modalities = ['color'];
  actor.tells[0].color_only = true;
  assert.ok(codes(hidden).includes('hidden-ai-contract'));
  assert.ok(codes(hidden).includes('color-only-tell'));
  const axis = structuredClone(proposal);
  axis.graph.nodes[0].axis_dependency.material_effect = false;
  assert.ok(codes(axis).includes('dimension-ablation'));
  const orphan = structuredClone(proposal);
  orphan.graph.edges = orphan.graph.edges.filter((edge) => edge.to !== orphan.graph.nodes.find((node) => node.kind === 'season_arc').id);
  assert.ok(codes(orphan).includes('orphan-causal-graph'));
});

test('hostile removal of actor tells, counters, fallback, or boss phase refs fails after any candidate reseal', () => {
  const baseline = generateContentProposal(request());
  const missingTells = structuredClone(baseline);
  const actor = missingTells.graph.nodes.find((node) => node.type === 'actor');
  actor.tells = [];
  resealCandidateDigest(missingTells);
  assert.ok(codes(missingTells).includes('actor-tells-incomplete'));
  const missingCounters = structuredClone(baseline);
  missingCounters.graph.nodes.find((node) => node.type === 'actor').counter_refs = [];
  resealCandidateDigest(missingCounters);
  assert.ok(codes(missingCounters).includes('missing-counter'));
  const missingFallback = structuredClone(baseline);
  const fallbackActor = missingFallback.graph.nodes.find((node) => node.type === 'actor');
  fallbackActor.fallback_ref = undefined;
  fallbackActor.ai.fallback_ref = undefined;
  resealCandidateDigest(missingFallback);
  assert.ok(codes(missingFallback).includes('fallback-reference'));
  const missingPhaseRef = structuredClone(baseline);
  const boss = missingPhaseRef.graph.nodes.find((node) => node.actor_class === 'boss');
  boss.boss_phase_graph.phases[0].warning_tell_refs = ['tell.missing'];
  resealCandidateDigest(missingPhaseRef);
  assert.ok(codes(missingPhaseRef).includes('missing-reference'));
});

test('all fact/event relationship source_ids must resolve to authored identities or candidate nodes', () => {
  const proposal = generateContentProposal(request());
  const fact = structuredClone(proposal);
  fact.graph.nodes.find((node) => node.type === 'fact').fact.relationships[0].source_id = 'catalog.missing';
  resealCandidateDigest(fact);
  assert.ok(codes(fact).includes('relationship-reference'));
  const event = structuredClone(proposal);
  event.graph.nodes.find((node) => node.type === 'event').relationships[0].source_id = 'proposal.missing';
  resealCandidateDigest(event);
  assert.ok(codes(event).includes('relationship-reference'));
});

test('boss incompleteness and lethal weather without tell/recovery are rejected', () => {
  const proposal = generateContentProposal(request());
  const boss = structuredClone(proposal);
  const bossNode = boss.graph.nodes.find((node) => node.actor_class === 'boss');
  bossNode.boss_phase_graph.phases[1].recovery_refs = [];
  assert.ok(codes(boss).includes('boss-phase-incomplete'));
  const weather = structuredClone(proposal);
  const weatherNode = weather.graph.nodes.find((node) => node.kind === 'weather');
  weatherNode.event.lethal = true;
  weatherNode.event.warning_tell_refs = [];
  weatherNode.event.recovery = {};
  const weatherCodes = codes(weather);
  assert.ok(weatherCodes.includes('weather-tell'));
  assert.ok(weatherCodes.includes('weather-recovery'));
  assert.ok(weatherCodes.includes('lethal-weather-uncountered'));
});

test('cancellation is atomic and resource caps are enforced', () => {
  const cancelled = request();
  cancelled.budgets.cancel_after_work_units = 1;
  assert.throws(() => generateContentProposal(cancelled), (error) => error.code === 'cancelled' && error.receipt.published_nodes === 0);
  const capped = request();
  capped.budgets.max_nodes = 7;
  assert.throws(() => generateContentProposal(capped), (error) => error.code === 'budget-cap');
});

test('review can establish eligibility only and cannot grant runtime/canonical authority', () => {
  const proposal = generateContentProposal(request());
  const review = reviewContentProposal(proposal, request(), acceptedReview(proposal));
  assert.equal(review.eligible, true);
  assert.equal(review.authority_granted, false);
  assert.equal(proposal.authority.cooked_content, false);
  assert.equal(review.receipt.next_boundary, 'authored-catalog-change-and-content-cooker');
  const resealed = structuredClone(proposal);
  resealed.features.required_axis = 'x3';
  resealCandidateDigest(resealed);
  const staleReview = reviewContentProposal(resealed, request(), acceptedReview(proposal));
  assert.equal(staleReview.eligible, false);
  assert.ok(staleReview.reasons.some((reason) => reason.code === 'review-artifact-unbound'));
  const tamperedArtifact = acceptedReview(proposal);
  tamperedArtifact.artifact.review_scope = 'runtime-authority';
  const rejected = reviewContentProposal(proposal, request(), tamperedArtifact);
  assert.equal(rejected.eligible, false);
  assert.ok(rejected.reasons.some((reason) => reason.code === 'review-artifact-unbound'));
});

test('QD archive inserts only hard-valid proposals in digest order with deterministic cells', () => {
  const a = generateContentProposal(request('7'));
  const b = generateContentProposal(request('8'));
  const invalid = structuredClone(a);
  invalid.graph.nodes[0].axis_dependency.material_effect = false;
  const first = buildQualityDiversityArchive([b, invalid, a], request());
  const second = buildQualityDiversityArchive([a, b, invalid], request());
  assert.deepEqual(first, second);
  assert.equal(first.schema, 'latticewake/content-quality-diversity-archive/v1');
  assert.equal(first.receipts.valid_candidate_count, 2);
  assert.equal(first.receipts.rejected_candidate_count, 1);
  assert.deepEqual(first.cells.map((cell) => cell.candidate_digest), [...first.cells].map((cell) => cell.candidate_digest).sort());
  assert.equal(first.authority.canonical_state, false);
  const tooMany = Array.from({length: 129}, () => structuredClone(a));
  assert.throws(() => buildQualityDiversityArchive(tooMany, request()), (error) => error.code === 'archive-input-cap' && error.receipt.candidate_count === 129 && error.receipt.published_cells === 0);
  const invalids = Array.from({length: 5}, () => {
    const invalidCandidate = structuredClone(a);
    invalidCandidate.graph.nodes[0].axis_dependency.material_effect = false;
    resealCandidateDigest(invalidCandidate);
    return invalidCandidate;
  });
  const boundedRejects = buildQualityDiversityArchive(invalids, request());
  assert.equal(boundedRejects.receipts.rejected_candidate_count, 5);
  assert.equal(boundedRejects.receipts.rejected_retained_count, 4);
  assert.equal(boundedRejects.receipts.rejected_receipts_truncated, true);
  assert.equal(boundedRejects.receipts.work_units, 5);
  const cancelled = request();
  cancelled.budgets.cancel_after_work_units = 1;
  assert.throws(() => buildQualityDiversityArchive([a], cancelled), (error) => error.code === 'cancelled' && error.receipt.work_units === 1 && error.receipt.published_cells === 0);
});
