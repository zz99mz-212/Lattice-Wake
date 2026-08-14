import assert from 'node:assert/strict';
import test from 'node:test';
import {GenerationError, generateCampaign, reviewForCatalogIntegration, streamCandidate, validateCandidate} from '../src/generator.mjs';
import {acceptedReview, canonical, requestFixture} from './fixture.mjs';

function rejectsCode(callback, code) {
  assert.throws(callback, (error) => error instanceof GenerationError && error.code === code);
}

test('same pins reproduce byte-identical candidates independent of input ordering', () => {
  const request = requestFixture();
  const reordered = structuredClone(request);
  reordered.catalog.templates.reverse();
  reordered.sources.reverse();
  reordered.constraints.world_ids.reverse();
  reordered.constraints.climate_ids.reverse();
  const first = generateCampaign(request);
  const second = generateCampaign(reordered);
  assert.equal(canonical(first), canonical(second));
  assert.equal(first.receipts.reproducibility.candidate_digest, second.receipts.reproducibility.candidate_digest);
  assert.equal(new Set(first.graph.nodes.map((node) => node.id)).size, first.graph.nodes.length);
  assert.equal(first.authority.canonical_state, false);
  assert.equal(first.authority.executable_code, false);
  assert.equal(first.authority.cooked_content, false);

  const newSeed = requestFixture();
  newSeed.seed = '1844674407370956';
  assert.notDeepEqual(generateCampaign(newSeed).graph.nodes.map((node) => node.id), first.graph.nodes.map((node) => node.id));
});

test('unsatisfiable template demand and hard resource caps reject before generation', () => {
  const missing = requestFixture();
  missing.catalog.templates = missing.catalog.templates.filter((template) => template.category !== 'quest');
  rejectsCode(() => generateCampaign(missing), 'unsatisfiable');

  const unlawfulWorld = requestFixture();
  unlawfulWorld.catalog.templates.find((template) => template.category === 'champion').applicability.world_ids = ['world.d4.unavailable'];
  rejectsCode(() => generateCampaign(unlawfulWorld), 'unsatisfiable');

  const overCap = requestFixture();
  overCap.budgets.max_nodes = 5;
  rejectsCode(() => generateCampaign(overCap), 'resource-cap');

  const outputCap = requestFixture();
  outputCap.budgets.max_output_bytes = 1000;
  rejectsCode(() => generateCampaign(outputCap), 'resource-cap');

  const tellCap = requestFixture();
  tellCap.budgets.max_active_tells = 4;
  rejectsCode(() => generateCampaign(tellCap), 'runtime-budget');
});

test('cancellation publishes no nodes and reports bounded work', () => {
  const request = requestFixture();
  request.budgets.cancel_after_work_units = 3;
  assert.throws(() => generateCampaign(request), (error) => error instanceof GenerationError && error.code === 'cancelled' &&
    error.receipt.published_nodes === 0 && error.receipt.work_units >= 3);
});

test('validator rejects hidden information and color-only accessibility', () => {
  const request = requestFixture();
  const candidate = generateCampaign(request);
  const actor = candidate.graph.nodes.find((node) => node.kind === 'champion');
  actor.hidden_information_required = true;
  actor.tells[0].modalities = ['color'];
  actor.tells[0].color_only = true;
  const codes = validateCandidate(candidate, request).reasons.map((reason) => reason.code);
  assert.ok(codes.includes('hidden-information'));
  assert.ok(codes.includes('color-only-tell'));
});

test('validator rejects impossible routes, broken boss causality, and decorative dimension use', () => {
  const request = requestFixture();
  const candidate = generateCampaign(request);
  candidate.graph.edges[0].to = 'candidate.missing';
  const quest = candidate.graph.nodes.find((node) => node.kind === 'quest');
  quest.causal_chain.predecessor_id = 'candidate.not-a-boss';
  quest.route.uses_required_axis = false;
  const codes = validateCandidate(candidate, request).reasons.map((reason) => reason.code);
  assert.ok(codes.includes('impossible-route'));
  assert.ok(codes.includes('boss-quest-causality'));
  assert.ok(codes.includes('dimension-ablation'));
});

test('protected five-word overlap rejects generated prose', () => {
  const request = requestFixture();
  request.sources[0].protected_phrases = ['A rescue debt changes every safe return'];
  rejectsCode(() => generateCampaign(request), 'source-overlap');
});

test('validator recomputes novelty receipts and rejects duplicate content', () => {
  const request = requestFixture();
  const candidate = generateCampaign(request);
  candidate.receipts.novelty.node_fingerprints[0] = '0'.repeat(64);
  assert.ok(validateCandidate(candidate, request).reasons.some((reason) => reason.code === 'novelty-receipt-mismatch'));

  const duplicated = generateCampaign(request);
  const clone = structuredClone(duplicated.graph.nodes.find((node) => node.kind === 'champion'));
  clone.id = `${clone.id}.duplicate`;
  duplicated.graph.nodes.push(clone);
  const codes = validateCandidate(duplicated, request).reasons.map((reason) => reason.code);
  assert.ok(codes.includes('duplicate-content'));
  assert.ok(codes.includes('category-count'));
});

test('human review grants integration eligibility but never authority', () => {
  const request = requestFixture();
  const candidate = generateCampaign(request);
  const missing = reviewForCatalogIntegration(candidate, request, {decision: 'accept'});
  assert.equal(missing.eligible, false);
  assert.equal(missing.authority_granted, false);
  const accepted = reviewForCatalogIntegration(candidate, request, acceptedReview());
  assert.equal(accepted.eligible, true);
  assert.equal(accepted.authority_granted, false);
  assert.equal(accepted.receipt.next_boundary, 'authored-catalog-change-and-content-cooker');

  candidate.graph.nodes[0].lore.candidate_text = 'tampered after review';
  assert.equal(reviewForCatalogIntegration(candidate, request, acceptedReview()).eligible, false);
});

test('streaming is bounded and completes with the validated digest', () => {
  const request = requestFixture();
  const candidate = generateCampaign(request);
  const chunks = [...streamCandidate(candidate, 2)];
  assert.ok(chunks.slice(0, -1).every((chunk) => chunk.nodes.length <= 2));
  assert.equal(chunks.at(-1).kind, 'candidate-completion');
  assert.equal(chunks.at(-1).candidate_digest, candidate.receipts.reproducibility.candidate_digest);
  rejectsCode(() => [...streamCandidate(candidate, 33)], 'invalid-stream-cap');
});
