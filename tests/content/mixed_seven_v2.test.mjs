import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import test from 'node:test';
import {fileURLToPath} from 'node:url';
import {loadMixedSeven, validateMixedSeven} from '../../tools/content/mixed-seven-v2-validator.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const clone = (value) => JSON.parse(JSON.stringify(value));
const errors = (catalog, localization) => validateMixedSeven(catalog, localization).join('\n');

test('MixedSeven v2 schema and complete localization describe a closed, additive D4 profile', () => {
  const schema = JSON.parse(fs.readFileSync(path.join(root, 'schemas/content/v2/d4-mixed-seven.schema.json')));
  const {catalog, localization} = loadMixedSeven(root);
  assert.equal(schema.$id, 'latticewake/d4-mixed-seven/v2');
  assert.deepEqual(validateMixedSeven(catalog, localization), []);
  for (const entries of [catalog.factions, catalog.abilities, catalog.tells, catalog.actors, catalog.bosses, catalog.lore_records]) {
    for (const entry of entries) {
      assert.equal(typeof localization[entry.presentation.name_key], 'string');
      assert.equal(typeof localization[entry.presentation.summary_key], 'string');
    }
  }
});

test('closed references and duplicates fail closed', () => {
  const {catalog, localization} = loadMixedSeven(root);
  const missing = clone(catalog);
  missing.actors[0].legal_actions = ['action.missing'];
  assert.match(errors(missing, localization), /references missing abilities/);
  const duplicate = clone(catalog);
  duplicate.tells[0].id = duplicate.abilities[0].id;
  assert.match(errors(duplicate, localization), /duplicate stable id/);
});

test('MixedSeven lanes are truthful, leave one capacity slot reserved, and retain one ordinary hostile', () => {
  const {catalog, localization} = loadMixedSeven(root);
  assert.equal(catalog.actors.length, 7, 'authored roster options are not encounter authorities');
  assert.equal(catalog.profile.active_actor_capacity - catalog.profile.active_actor_count, 1);
  assert.equal(catalog.profile.encounter_lane_count, 7);
  assert.deepEqual(catalog.encounter_roster.map((lane) => lane.role), [
    'Wayfarer', 'AlliedChampion', 'OrdinaryHostile', 'EnemyChampion', 'Echo', 'BossComponentA', 'BossComponentB', 'Reserved',
  ]);
  assert.equal(catalog.actors.filter((actor) => actor.family === 'ordinary-hostile').length, 1);
  const invalid = clone(catalog);
  invalid.profile.hardware_tiers[0].gameplay_contract = 'remove hostile on fallback';
  assert.match(errors(invalid, localization), /hardware tier must never remove gameplay/);
  const nineAuthorities = clone(catalog);
  nineAuthorities.encounter_roster[7] = {lane: 7, state: 'active', role: 'Echo', actor_id: 'actor.trailseeker'};
  nineAuthorities.profile.active_actor_count = 9;
  assert.match(errors(nineAuthorities, localization), /seven active lanes 0-6 and reserved lane 7/);
  const wrongRoleAuthority = clone(catalog);
  wrongRoleAuthority.encounter_roster[4].actor_id = 'actor.trailseeker';
  assert.match(errors(wrongRoleAuthority, localization), /wrong authored role authority/);
});

test('faction generation, actions, tells, boss phases, and bounded training stay linked', () => {
  const {catalog, localization} = loadMixedSeven(root);
  const actor = catalog.actors.find((entry) => entry.id === 'actor.counterfold');
  actor.faction_catalog_generation = 1;
  actor.training_contract.forbids = ['hidden-state-read'];
  catalog.bosses[0].components.pop();
  catalog.tells[0].modalities = ['text', 'color'];
  const result = errors(catalog, localization);
  assert.match(result, /faction generation/);
  assert.match(result, /bounded legal training contract/);
  assert.match(result, /two operational phases/);
  assert.match(result, /accessible multi-modal tell/);
});

test('lore includes fact, claim, perspective, unreliable evidence, and faction contradiction', () => {
  const {catalog, localization} = loadMixedSeven(root);
  const invalid = clone(catalog);
  invalid.lore_records[0].unreliable_evidence = '';
  invalid.factions[0].contradiction = invalid.factions[0].doctrine;
  const result = errors(invalid, localization);
  assert.match(result, /deep original lore unreliable_evidence/);
  assert.match(result, /doctrine, or contradiction/);
});

test('LegacyPair migration preserves sealed Pathfinder Q/W and only maps authored public Echoes', () => {
  const {catalog, localization} = loadMixedSeven(root);
  assert.deepEqual(catalog.migration.preserved_legacy_pair, [
    'ability.pathfinder.spectral-strike', 'ability.pathfinder.route-pulse',
  ]);
  assert.deepEqual(catalog.migration.echo_aliases.map((entry) => entry.legacy_alias), ['ghost.counterfold', 'ghost.trailseeker']);
  const invalid = clone(catalog);
  invalid.actors.push({...invalid.actors[0], id: 'actor.mirrorwake', role: 'unauthored'});
  invalid.profile.active_actor_count = 8;
  assert.match(errors(invalid, localization), /exact authored seven/);
  const changed = clone(catalog);
  changed.abilities.find((entry) => entry.id === 'ability.pathfinder.route-pulse').slot = 'Q';
  assert.match(errors(changed, localization), /Pathfinder W sealed ability/);
});

test('v1 LegacyPair source remains an independent unchanged rollback target', () => {
  const v1Catalog = fs.readFileSync(path.join(root, 'data/content/v1/slice_d4/catalog.json'));
  const v1 = JSON.parse(v1Catalog);
  assert.equal(v1.schema, 'latticewake/content-catalog/v1');
  assert.equal(v1.catalog.generation, 1);
  assert.equal(crypto.createHash('sha256').update(v1Catalog).digest('hex'), 'f55b8233833b0aa27be7aa1a12fc52d2c6aa3fbeb8b75705c83dc9bb73aafd40');
  const ids = new Set(v1.abilities.map((entry) => entry.id));
  assert.ok(ids.has('ability.pathfinder.spectral-strike'));
  assert.ok(ids.has('ability.pathfinder.route-pulse'));
});
