import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {fileURLToPath} from 'node:url';
import {MIXED_SEVEN_FORMAT, MIXED_SEVEN_LIMITS, cookMixedSeven, decodeAndVerifyMixedSeven, writeMixedSevenAtomically} from '../../tools/content/mixed-seven-v2-cooker.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const catalogPath = path.join(root, 'data/content/v2/slice_d4_mixed_seven/catalog.json');
const localizationPath = path.join(root, 'data/content/v2/slice_d4_mixed_seven/localization/en-US.json');
const catalogBytes = fs.readFileSync(catalogPath);
const localizationBytes = fs.readFileSync(localizationPath);
const clone = (value) => JSON.parse(JSON.stringify(value));
const cook = (catalog = catalogBytes, localization = localizationBytes) => cookMixedSeven({catalogBytes: catalog, localizationBytes: localization});
const bytes = (value) => Buffer.from(JSON.stringify(value));

function reverseObjectMembers(value) {
  if (Array.isArray(value)) return value.map(reverseObjectMembers);
  if (value && typeof value === 'object') return Object.fromEntries(Object.entries(value).reverse().map(([key, child]) => [key, reverseObjectMembers(child)]));
  return value;
}

test('MixedSeven cooker writes a deterministic little-endian, self-describing bounded envelope', () => {
  const cooked = cook();
  assert.equal(cooked.bytes.readUInt32LE(0), MIXED_SEVEN_FORMAT.magic);
  assert.equal(cooked.bytes.readUInt16LE(4), 1);
  assert.equal(cooked.bytes.readUInt16LE(6), 2);
  assert.equal(cooked.bytes.readUInt32LE(8), 2);
  assert.equal(cooked.bytes.readUInt32LE(12), cooked.bytes.length - MIXED_SEVEN_FORMAT.header_bytes);
  assert.equal(cooked.bytes.readUInt8(20), 8);
  assert.equal(cooked.bytes.readUInt8(21), 7);
  assert.equal(cooked.bytes.readUInt8(22), 1);
  assert.equal(cooked.bytes.readUInt8(23), 4);
  assert.equal(cooked.transport_sha256, crypto.createHash('sha256').update(Buffer.concat([cooked.bytes.subarray(0, 88), cooked.bytes.subarray(120)])).digest('hex'));
  assert.equal(cooked.bytes.length, 11997);
  assert.equal(crypto.createHash('sha256').update(cooked.bytes).digest('hex'), '92d17634c3748f25e3b7f09381bbed5fb41e687c679dc983f6d79eeab56db99e');
});

test('decoder/verifier round-trips source digests, exact lanes, per-entry heads, training, boss, and lore fields', () => {
  const cooked = cook();
  const decoded = decodeAndVerifyMixedSeven(cooked.bytes);
  assert.equal(decoded.runtime_authority, false);
  assert.equal(decoded.source_catalog_sha256, cooked.source_catalog_sha256);
  assert.equal(decoded.source_localization_sha256, cooked.source_localization_sha256);
  const get = (id) => decoded.records.find((record) => record.id === id);
  assert.equal(get('actor.pathfinder').fields['heads.content'], 'head.content.pathfinder');
  assert.equal(get('actor.pathfinder').fields['training_contract.legal_intents_only'], 'true');
  assert.equal(get('boss.counterfold.judge').fields['components.1.phase'], 'return-verdict');
  assert.match(get('lore.prism-court.forecast-toll').fields.claim, /Forecast literacy/);
  assert.equal(get('encounter.d4.counterfold-judge').fields['.0.role'], 'Wayfarer');
  assert.equal(get('encounter.d4.counterfold-judge').fields['.7.state'], 'reserved');
  assert.ok(decoded.references.some((reference) => reference.join('|') === 'actor.pathfinder|action|ability.pathfinder.route-pulse'));
});

test('unordered entry collections and JSON member order do not alter cooked bytes', () => {
  const catalog = clone(JSON.parse(catalogBytes));
  for (const collection of ['factions', 'abilities', 'tells', 'actors', 'bosses', 'lore_records']) catalog[collection].reverse();
  const localization = reverseObjectMembers(JSON.parse(localizationBytes));
  const first = cook();
  const second = cook(bytes(reverseObjectMembers(catalog)), bytes(localization));
  assert.deepEqual(second.bytes, first.bytes);
  assert.equal(second.source_catalog_sha256, first.source_catalog_sha256);
});

test('ordered boss phases are transport-sensitive and ordered roster lanes reject reordering', () => {
  const changed = clone(JSON.parse(catalogBytes));
  changed.bosses[0].components.reverse();
  assert.notDeepEqual(cook(bytes(changed)).bytes, cook().bytes);
  const reordered = clone(JSON.parse(catalogBytes));
  [reordered.encounter_roster[0], reordered.encounter_roster[1]] = [reordered.encounter_roster[1], reordered.encounter_roster[0]];
  assert.throws(() => cook(bytes(reordered)), /seven active lanes 0-6/);
});

test('cooker fails closed for truncation, oversize, duplicate names, broken references, invalid UTF-8, v1, and transport tampering', () => {
  const cooked = cook();
  assert.throws(() => decodeAndVerifyMixedSeven(cooked.bytes.subarray(0, 119)), /truncated|payload length/);
  const tampered = Buffer.from(cooked.bytes); tampered[tampered.length - 1] ^= 1;
  assert.throws(() => decodeAndVerifyMixedSeven(tampered), /transport digest/);
  assert.throws(() => cook(Buffer.alloc(MIXED_SEVEN_LIMITS.catalog_bytes + 1), localizationBytes), /bounded input limit/);
  assert.throws(() => cook(Buffer.from('{"schema":"latticewake/d4-mixed-seven/v2","schema":"x"}'), localizationBytes), /duplicate object name/);
  assert.throws(() => cook(Buffer.from([0x7b, 0x22, 0xff, 0x22, 0x3a, 0x31, 0x7d]), localizationBytes), /UTF-8/);
  const broken = clone(JSON.parse(catalogBytes)); broken.actors[0].legal_actions = ['action.missing'];
  assert.throws(() => cook(bytes(broken)), /references missing abilities/);
  assert.throws(() => cook(fs.readFileSync(path.join(root, 'data/content/v1/slice_d4/catalog.json')), localizationBytes), /catalog\.schema/);
});

test('atomic output cleans cancellation artifacts and leaves no generated repository file', async () => {
  const directory = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'mixed-seven-cooker-'));
  const output = path.join(directory, 'mixed-seven.msv');
  try {
    const cooked = cook();
    await assert.rejects(writeMixedSevenAtomically(output, cooked, {beforeCommit: async () => { throw new Error('cancelled'); }}), /cancelled/);
    assert.equal(fs.existsSync(output), false);
    assert.deepEqual((await fs.promises.readdir(directory)).filter((name) => name.includes('.tmp-')), []);
    const published = await writeMixedSevenAtomically(output, cooked);
    assert.equal(published.bytes, cooked.bytes.length);
    assert.deepEqual(await fs.promises.readFile(output), cooked.bytes);
  } finally {
    await fs.promises.rm(directory, {recursive: true, force: true});
  }
  assert.equal(fs.existsSync(path.join(root, 'data/content/v2/slice_d4_mixed_seven/mixed-seven.msv')), false);
});
