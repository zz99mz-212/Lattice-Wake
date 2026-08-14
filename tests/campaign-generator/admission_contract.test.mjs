import assert from 'node:assert/strict';
import test from 'node:test';
import {generateCampaign, reviewForCatalogIntegration, validateCandidate} from '../../tools/campaign-generator/src/generator.mjs';
import {acceptedReview, requestFixture} from '../../tools/campaign-generator/test/fixture.mjs';

test('campaign proposal covers required motifs, actors, boss/quest/weather, kits, tells, and budgets', () => {
  const request = requestFixture();
  const candidate = generateCampaign(request);
  assert.deepEqual(new Set(candidate.graph.nodes.map((node) => node.kind)),
    new Set(['lore_motif', 'champion', 'ghost', 'boss', 'quest', 'weather_arc']));
  for (const actor of candidate.graph.nodes.filter((node) => ['champion', 'ghost', 'boss'].includes(node.kind))) {
    assert.deepEqual(Object.keys(actor.kit), ['Q', 'W', 'E', 'R', 'D', 'F']);
    assert.ok(actor.tells.every((tell) => tell.modalities.some((mode) => mode !== 'color')));
    assert.ok(actor.counters.length > 0);
    assert.equal(actor.legal_intents_only, true);
  }
  assert.equal(candidate.constraints.required_axis, 'x4');
  assert.ok(candidate.receipts.resources.output_bytes <= request.budgets.max_output_bytes);
  assert.equal(validateCandidate(candidate, request).valid, true);
});

test('review receipt remains non-authoritative and cannot directly enter simulation', () => {
  const request = requestFixture();
  const candidate = generateCampaign(request);
  const reviewed = reviewForCatalogIntegration(candidate, request, acceptedReview());
  assert.equal(reviewed.eligible, true);
  assert.equal(reviewed.authority_granted, false);
  assert.equal(candidate.authority.requires_content_cooker, true);
  assert.equal(Object.hasOwn(candidate, 'commands'), false);
  assert.equal(Object.hasOwn(candidate, 'simulation_state'), false);
});
