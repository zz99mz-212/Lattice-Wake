import assert from 'node:assert/strict';
import test from 'node:test';
import { loadSlice, validateCatalog } from './validate-d4-content.mjs';

function clone(value) {
  return JSON.parse(JSON.stringify(value));
}

test('D4 catalog validates semantic, localization, lawful access, and budget contracts', () => {
  const { catalog, localization } = loadSlice();
  assert.deepEqual(validateCatalog(catalog, localization), []);
});

test('validator rejects a missing localization key', () => {
  const { catalog, localization } = loadSlice();
  delete localization['champion.pathfinder.name'];
  assert.match(validateCatalog(catalog, localization).join('\n'), /missing localization key/);
});

test('validator rejects duplicate identities and generated replacement anchors', () => {
  const { catalog, localization } = loadSlice();
  const invalid = clone(catalog);
  invalid.anchors[0].id = invalid.anchors[1].id;
  invalid.anchors[0].authoring.replaceable_by_generator = true;
  const result = validateCatalog(invalid, localization).join('\n');
  assert.match(result, /duplicate stable id/);
  assert.match(result, /non-replaceable anchor/);
});

test('validator rejects color-only tells, mismatched active slots, and hidden-state AI', () => {
  const { catalog, localization } = loadSlice();
  const invalid = clone(catalog);
  invalid.tells[0].modalities = ['color'];
  invalid.tells[0].color_only = true;
  invalid.champions[0].kit.W = { state: 'active', content_id: 'ability.pathfinder.spectral-strike' };
  invalid.ghosts[0].ai.observation_contract = 'observation.hidden-everything';
  const result = validateCatalog(invalid, localization).join('\n');
  assert.match(result, /accessible multi-modal tell/);
  assert.match(result, /does not match declared slot/);
  assert.match(result, /bounded observable AI contract/);
});

test('validator rejects an unforecast lethal weather route and a noncausal quest', () => {
  const { catalog, localization } = loadSlice();
  const invalid = clone(catalog);
  invalid.weather[0].counterplay.never_blocks_required_route = false;
  invalid.weather[0].forecast.minimum_warning_ticks = 0;
  invalid.quests[0].causal_chain.no_retcon = false;
  const result = validateCatalog(invalid, localization).join('\n');
  assert.match(result, /unforecast, illegal, or hidden-state weather effects/);
  assert.match(result, /not a lawful causal quest/);
});

test('validator rejects hollow dimensional, traversal, seasonal, and performance declarations', () => {
  const { catalog, localization } = loadSlice();
  const invalid = clone(catalog);
  invalid.worlds[0].required_plane_ids = [];
  invalid.traversal_rules[0].tell_ids = [];
  invalid.weather[0].season_ids = [];
  invalid.anchors[0].performance_cost = {};
  const result = validateCatalog(invalid, localization).join('\n');
  assert.match(result, /illegal D4 access/);
  assert.match(result, /at least one traversal tell/);
  assert.match(result, /at least one season/);
  assert.match(result, /bounded performance cost declaration/);
});

test('validator fails closed on malformed weather observation metadata', () => {
  const { catalog, localization } = loadSlice();
  const invalid = clone(catalog);
  invalid.weather[0].consequences.ai_observation = null;
  assert.match(validateCatalog(invalid, localization).join('\n'), /hidden-state weather effects/);
});
