import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { FORMAT, canonicalSemanticJson, cookCodex, cookPaths, decodeTransport } from '../../tools/content/roster-codex-v1-cooker.mjs';
import { defaultCodexPath, defaultSchemaPath } from '../../tools/content/roster-codex-v1-validator.mjs';

const goldenBytes = 30853;
const goldenDigest = '06182e2328a37272b7a2c0257df601c2ae0f6dd08d80a6d3604b5effe2509bef';
const loadCodex = () => JSON.parse(readFileSync(defaultCodexPath, 'utf8'));
const loadSchema = () => JSON.parse(readFileSync(defaultSchemaPath, 'utf8'));
const clone = (value) => structuredClone(value);
const digest = (bytes) => createHash('sha256').update(bytes).digest('hex');
const expectReject = (action, expression) => assert.throws(action, expression);

test('cooks deterministic golden bytes and round-trips every authoring field', () => {
  const first = cookPaths();
  const second = cookPaths();
  assert.deepEqual(first, second);
  assert.equal(first.length, goldenBytes);
  assert.equal(digest(first), goldenDigest);
  assert.equal(new TextDecoder().decode(first.subarray(0, 8)), FORMAT.magic);
  const decoded = decodeTransport(first, loadSchema());
  assert.equal(canonicalSemanticJson(decoded), canonicalSemanticJson(loadCodex()));
  assert.equal(decoded.runtime_authority, false);
  assert.equal(decoded.dimensions.length, 9);
  assert.equal(decoded.champions[0].abilities.map((ability) => ability.slot).join(''), 'QWER');
  assert.equal(decoded.training_contracts.length, 34);
});

test('sorts unordered tables but preserves abilities and dimensional progression order', () => {
  const codex = loadCodex();
  const reorderedTable = clone(codex);
  reorderedTable.champions.reverse();
  assert.deepEqual(cookCodex(reorderedTable, loadSchema()), cookCodex(codex, loadSchema()));
  const reorderedAbility = clone(codex);
  [reorderedAbility.champions[0].abilities[0], reorderedAbility.champions[0].abilities[1]] = [reorderedAbility.champions[0].abilities[1], reorderedAbility.champions[0].abilities[0]];
  const orderedBytes = cookCodex(reorderedAbility, loadSchema());
  assert.notEqual(digest(orderedBytes), digest(cookCodex(codex, loadSchema())));
  assert.equal(decodeTransport(orderedBytes, loadSchema()).champions.find((champion) => champion.id === 'pathfinder').abilities.map((ability) => ability.slot).join(''), 'WQER');
  assert.equal(decodeTransport(cookCodex(codex, loadSchema()), loadSchema()).dimensions.map((dimension) => dimension.dimension).join(','), '4,5,6,7,8,9,10,11,12');
});

test('fails closed for tampering, truncation, trailing bytes, wrong version, counts, and localization', () => {
  const source = cookPaths();
  const tampered = Uint8Array.from(source); tampered[FORMAT.headerBytes + 20] ^= 0x01;
  expectReject(() => decodeTransport(tampered, loadSchema()), /digest mismatch/);
  expectReject(() => decodeTransport(source.subarray(0, source.length - 1), loadSchema()), /truncation or trailing/);
  const trailing = new Uint8Array(source.length + 1); trailing.set(source); trailing[trailing.length - 1] = 0xaa;
  expectReject(() => decodeTransport(trailing, loadSchema()), /truncation or trailing/);
  const wrongVersion = Uint8Array.from(source); new DataView(wrongVersion.buffer).setUint16(FORMAT.layout.version, 2, true);
  expectReject(() => decodeTransport(wrongVersion, loadSchema()), /wrong format version/);
  const wrongCount = Uint8Array.from(source); new DataView(wrongCount.buffer).setUint16(FORMAT.layout.counts + 8 * 2, 1, true);
  expectReject(() => decodeTransport(wrongCount, loadSchema()), /count mismatch for localizations/);
  const localization = Uint8Array.from(source); new DataView(localization.buffer).setUint32(FORMAT.layout.localizationBytes, 1, true);
  expectReject(() => decodeTransport(localization, loadSchema()), /payload segment lengths/);
});

test('fails closed for invalid authoring references and incorrect runtime authority', () => {
  const reference = clone(loadCodex()); reference.champions[0].$ref = 'file:///foreign-content.json';
  expectReject(() => cookCodex(reference, loadSchema()), /indirections/);
  const authority = clone(loadCodex()); authority.runtime_authority = true;
  expectReject(() => cookCodex(authority, loadSchema()), /runtime_authority/);
});

test('rejects duplicate JSON members and invalid UTF-8 before admission', () => {
  const directory = mkdtempSync(join(tmpdir(), 'latticewake-roster-cooker-'));
  try {
    const duplicatePath = join(directory, 'duplicate.json');
    const duplicate = readFileSync(defaultCodexPath, 'utf8').replace('"content_id": "latticewake-roster-codex-v1",', '"content_id": "latticewake-roster-codex-v1", "content_id": "tampered",');
    writeFileSync(duplicatePath, duplicate);
    expectReject(() => cookPaths(duplicatePath, defaultSchemaPath), /duplicate object member/);
    const utf8Path = join(directory, 'invalid-utf8.json');
    writeFileSync(utf8Path, Buffer.from([0x7b, 0x22, 0x78, 0x22, 0x3a, 0xc3, 0x28, 0x7d]));
    expectReject(() => cookPaths(utf8Path, defaultSchemaPath), /invalid UTF-8/);
  } finally {
    rmSync(directory, { recursive: true, force: true });
  }
});
