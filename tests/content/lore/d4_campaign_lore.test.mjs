import assert from 'node:assert/strict';
import test from 'node:test';
import { loadSlice, validateCatalog } from '../validate-d4-content.mjs';

const NEW_IDS = {
  lore: ['lore.foldwardens-vow', 'lore.prism-court-decree'],
  factions: ['faction.foldwardens', 'faction.prism-court'],
  abilities: ['ability.pathfinder.spectral-strike', 'ability.foldwarden.counterfold', 'ability.prism-herald.route-shear', 'ability.choir-breaker.echo-lure'],
  consumables: ['consumable.foldwarden.kinetic-salve', 'consumable.prism-court.salt'],
  champions: ['champion.foldwarden.ora', 'champion.enemy.prism-herald', 'champion.enemy.choir-breaker'],
  ghosts: ['ghost.counterfold', 'ghost.choir-echo'],
  bosses: ['boss.counterfold.judge'],
  quests: ['quest.foldwarden-oath', 'quest.prism-court-reckoning'],
  weather: ['weather.counterfold-hail'],
};

function clone(value) {
  return JSON.parse(JSON.stringify(value));
}

function entriesById(catalog) {
  const entries = new Map([[catalog.catalog.id, catalog.catalog]]);
  for (const [category, values] of Object.entries(catalog)) {
    if (Array.isArray(values)) for (const value of values) entries.set(value.id, { ...value, category });
  }
  return entries;
}

test('Counterfold campaign tier stays provenance-complete and inside the authored budget', () => {
  const { catalog, localization } = loadSlice();
  assert.deepEqual(validateCatalog(catalog, localization), []);

  const entryCount = Object.values(catalog)
    .filter(Array.isArray)
    .reduce((count, values) => count + values.length, 1);
  assert.equal(entryCount, 67);
  assert.equal(catalog.catalog.resource_budget.max_entries, 96);

  const entries = entriesById(catalog);
  const origin = entries.get('origin.repository-original');
  assert.equal(origin.license, 'repository-owner-authored');
  assert.match(origin.adaptation, /original D4 slice content/);
  for (const ids of Object.values(NEW_IDS)) {
    for (const id of ids) {
      const entry = entries.get(id);
      assert.ok(entry, `missing authored entry ${id}`);
      assert.equal(entry.origin_id, 'origin.repository-original');
      assert.equal(typeof entry.presentation?.name_key, 'string');
      assert.equal(typeof localization[entry.presentation.name_key], 'string');
      assert.equal(typeof localization[entry.presentation.summary_key], 'string');
    }
  }
});

test('new faction lore records, actors, and seasonal claims cross-reference one another', () => {
  const { catalog, localization } = loadSlice();
  const entries = entriesById(catalog);
  const factionLorePairs = [
    ['faction.foldwardens', 'lore.foldwardens-vow'],
    ['faction.prism-court', 'lore.prism-court-decree'],
  ];
  for (const [factionId, loreId] of factionLorePairs) {
    const faction = entries.get(factionId);
    const lore = entries.get(loreId);
    assert.equal(faction.lore_record_id, loreId);
    assert.equal(lore.faction_id, factionId);
    assert.notEqual(lore.doctrine, lore.contradiction);
  }

  const world = entries.get('world.d4.lattice-garden');
  assert.deepEqual(
    world.faction_ids.filter((id) => NEW_IDS.factions.includes(id)),
    NEW_IDS.factions,
  );
  assert.ok(world.climate.weather_grammar.includes('weather.counterfold-hail'));
  assert.ok(world.climate.accessibility_tell_ids.includes('tell.weather.counterfold-hail'));
  const hail = entries.get('weather.counterfold-hail');
  assert.deepEqual(hail.season_ids, ['season.glare', 'season.drift', 'season.quiet']);
  assert.equal(hail.counterplay.never_blocks_required_route, true);
  assert.equal(hail.consequences.portal, 'preview-remains-available');
  assert.match(hail.consequences.ai_observation, /same-visible-route-law/);

  for (const id of [...NEW_IDS.champions, ...NEW_IDS.ghosts, ...NEW_IDS.bosses]) {
    const actor = entries.get(id);
    assert.equal(typeof actor.lore_record_id, 'string');
    assert.equal(typeof actor.lore?.origin_fact, 'string');
    assert.equal(typeof actor.lore?.doctrine, 'string');
    assert.equal(typeof actor.lore?.contradiction, 'string');
    assert.equal(actor.ai.legal_intents_only, true);
    assert.ok(!actor.ai.observation_contract.includes('hidden'));
    if (Array.isArray(actor.counters)) assert.ok(actor.counters.length > 0);
  }
});

test('champion kits expose all Q/W/E/R/D/F declarations with Pathfinder Q/W and legal D mechanics', () => {
  const { catalog, localization } = loadSlice();
  const entries = entriesById(catalog);
  const pathfinder = entries.get('champion.pathfinder');
  assert.equal(pathfinder.kit.Q.content_id, 'ability.pathfinder.spectral-strike');
  assert.equal(pathfinder.kit.W.content_id, 'ability.pathfinder.route-pulse');
  assert.equal(pathfinder.kit.D.content_id, 'consumable.causal-bandage');
  const slots = ['Q', 'W', 'E', 'R', 'D', 'F'];
  const activeQ = new Set();
  const activeD = new Set();
  const roles = new Set();
  for (const id of NEW_IDS.champions) {
    const champion = entries.get(id);
    assert.deepEqual(Object.keys(champion.kit).sort(), [...slots].sort());
    assert.equal(champion.kit.Q.state, 'active');
    assert.equal(champion.kit.D.state, 'active');
    for (const slot of ['W', 'E', 'R', 'F']) assert.equal(champion.kit[slot].state, 'reserved');
    activeQ.add(champion.kit.Q.content_id);
    activeD.add(champion.kit.D.content_id);
    roles.add(champion.role);
    assert.equal(typeof localization[champion.presentation.name_key], 'string');
  }
  assert.equal(activeQ.size, NEW_IDS.champions.length);
  assert.equal(activeD.size, 2);
  assert.equal(roles.size, NEW_IDS.champions.length);

  const abilityIntents = NEW_IDS.abilities.map((id) => entries.get(id).legal_intents.join('|'));
  assert.equal(new Set(abilityIntents).size, NEW_IDS.abilities.length);
  for (const id of [...NEW_IDS.abilities, ...NEW_IDS.consumables]) {
    const action = entries.get(id);
    assert.ok(action.counterplay_refs.length > 0);
    assert.ok(action.tell_ids.length > 0);
    assert.equal(action.ai.legal_intents_only, true);
    assert.equal(action.cost.time_basis, 'proper');
    assert.ok(action.performance_cost.cpu_reference);
  }
});

test('lore and AI cross-reference checks fail closed for broken authoring', () => {
  const { catalog, localization } = loadSlice();
  const brokenLore = clone(catalog);
  brokenLore.factions.find((entry) => entry.id === 'faction.foldwardens').lore_record_id = 'lore.missing-vow';
  assert.match(validateCatalog(brokenLore, localization).join('\n'), /missing identity: lore\.missing-vow/);

  const hiddenAi = clone(catalog);
  hiddenAi.ghosts.find((entry) => entry.id === 'ghost.counterfold').ai.observation_contract = 'observation.hidden-weather';
  assert.match(validateCatalog(hiddenAi, localization).join('\n'), /bounded observable AI contract/);
});
