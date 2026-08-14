import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import test from 'node:test';
import {fileURLToPath} from 'node:url';
import {canonicalJson, validateCodex} from '../../tools/content/enemy-champion-codex-v1-validator.mjs';
import {cookEnemyChampionCodex} from '../../tools/content/enemy-champion-codex-v1-cooker.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const source = () => JSON.parse(fs.readFileSync(path.join(root, 'data/content/v3/enemy_champion_codex/catalog.json'), 'utf8'));
const localization = () => JSON.parse(fs.readFileSync(path.join(root, 'data/content/v3/enemy_champion_codex/localization/en-US.json'), 'utf8'));

test('proposal-only codex closes roster, references, and localization', () => {
  const result = validateCodex(source(), localization());
  assert.deepEqual(result, {actors: 19, champions: 13, echo_types: 3, bosses: 3, tells: 8, localization_keys: 52});
});

test('cooker is deterministic across JSON member and id-array ordering', () => {
  const first = cookEnemyChampionCodex({catalog: source(), localization: localization()});
  const secondSource = source();
  for (const key of ['factions', 'tells', 'champions', 'echo_types', 'bosses', 'lore_records']) secondSource[key].reverse();
  const second = cookEnemyChampionCodex({catalog: JSON.parse(canonicalJson(secondSource)), localization: localization()});
  assert.deepEqual(first.bytes, second.bytes);
  assert.deepEqual(first.receipt, second.receipt);
  assert.equal(first.receipt.runtime_authority, false);
  assert.equal(first.receipt.proposal_only, true);
});

test('cooker canonicalizes anonymous lore-perspective collection ordering', () => {
  const first = cookEnemyChampionCodex({catalog: source(), localization: localization()});
  const reordered = source(); reordered.lore_records[0].plural_perspectives.reverse();
  const second = cookEnemyChampionCodex({catalog: reordered, localization: localization()});
  assert.deepEqual(first.bytes, second.bytes);
  assert.deepEqual(first.receipt, second.receipt);
});

test('cooker CLI writes only proposal-only cooked output and receipt', () => {
  const temporary = fs.mkdtempSync(path.join(os.tmpdir(), 'latticewake-codex-'));
  const output = path.join(temporary, 'cooked.json'); const receipt = path.join(temporary, 'receipt.json');
  const result = spawnSync(process.execPath, [path.join(root, 'tools/content/enemy-champion-codex-v1-cooker.mjs'), path.join(root, 'data/content/v3/enemy_champion_codex/catalog.json'), path.join(root, 'data/content/v3/enemy_champion_codex/localization/en-US.json'), output, receipt], {encoding: 'utf8'});
  assert.equal(result.status, 0, result.stderr);
  assert.equal(JSON.parse(fs.readFileSync(output, 'utf8')).runtime_authority, false);
  assert.equal(JSON.parse(fs.readFileSync(receipt, 'utf8')).proposal_only, true);
});

test('hostile authoring mutations fail closed', async (context) => {
  const cases = [
    ['hostile moral essentialism', (value) => { value.factions[0].moral_independence = false; }, /moral essentialism/u],
    ['omniscient deception', (value) => { value.lore_records[0].deception_protocol.never_omniscient = false; }, /omniscient/u],
    ['catalog version drift', (value) => { value.catalog.version = 2; }, /catalog dimensional range/u],
    ['schema-incompatible nested field', (value) => { value.champions[0].observation.unaudited = true; }, /unknown or missing fields/u],
    ['missing counter', (value) => { value.champions[0].kit.Q.counter = ''; }, /counter/u],
    ['infinite boss phase', (value) => { value.bosses[0].phases[0].maximum_duration_ticks = 0; }, /duration/u],
    ['empty boss phase', (value) => { value.bosses[0].phases[0].active_component_ids = []; }, /no active components/u],
    ['duplicate kit', (value) => { value.champions[1].kit = structuredClone(value.champions[0].kit); }, /duplicate kit/u],
    ['near-clone kit', (value) => { for (const slot of ['Q', 'W', 'E', 'R', 'D']) value.champions[1].kit[slot] = structuredClone(value.champions[0].kit[slot]); }, /near-clone kit/u],
    ['hidden state observation', (value) => { value.champions[0].observation.bounded_inputs.push('hidden state'); }, /hidden observation/u],
    ['unbounded observation', (value) => { value.champions[0].observation.bounded_inputs.push('unbounded world facts'); }, /omniscient or hidden observation/u],
    ['omniscient observation', (value) => { value.champions[0].observation.bounded_inputs.push('all actor positions'); }, /omniscient or hidden observation/u],
    ['inaccessible tell', (value) => { value.tells[0].modalities = ['shape', 'motion', 'audio']; }, /lacks haptic/u],
    ['unresolved reference', (value) => { value.champions[0].faction_id = 'faction.missing'; }, /unresolved faction/u],
    ['unresolved component reference', (value) => { value.bosses[0].phases[0].active_component_ids.push('component.missing'); }, /unresolved component/u],
    ['unexpected localization', (value, localized) => { localized['stray.key'] = 'not admitted'; }, /unexpected localization/u],
    ['tell budget', (value) => { while (value.tells.length <= 64) value.tells.push(structuredClone(value.tells[0])); }, /tell budget exceeded/u],
    ['runtime authority claim', (value) => { value.runtime_authority = true; }, /proposal-only/u]
  ];
  for (const [name, mutate, message] of cases) await context.test(name, () => {
    const codex = source(); const localized = localization(); mutate(codex, localized); assert.throws(() => validateCodex(codex, localized), message);
  });
});
