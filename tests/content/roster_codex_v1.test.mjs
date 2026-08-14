import assert from 'node:assert/strict';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import test from 'node:test';
import { defaultCodexPath, defaultSchemaPath, validateCodex, validatePaths } from '../../tools/content/roster-codex-v1-validator.mjs';

const load = () => JSON.parse(readFileSync(defaultCodexPath, 'utf8'));
const schema = () => JSON.parse(readFileSync(defaultSchemaPath, 'utf8'));
const clone = (value) => structuredClone(value);
const mustReject = (mutate, expected) => {
  const codex = clone(load());
  mutate(codex);
  const result = validateCodex(codex, schema());
  assert.equal(result.ok, false);
  assert.match(result.errors.join('\n'), expected);
};

test('roster codex v1 passes as fixed E1 authoring content', () => {
  const result = validatePaths();
  assert.deepEqual(result, { ok: true, errors: [] });
});

test('rejects external references, aliases, and localization indirections', () => {
  mustReject((codex) => { codex.$ref = 'https://invalid.example/roster.json'; }, /indirections|root field/);
  mustReject((codex) => { codex.champions[0].alias = 'borrowed_name'; }, /aliases/);
  mustReject((codex) => { codex.lore[0].localization = { en: 'not admitted' }; }, /localization/);
});

test('rejects wrong archetype role, dimension, tell, training, and lore truth', () => {
  mustReject((codex) => { codex.champions[0].role = 'pursuit_enemy'; }, /invalid role/);
  mustReject((codex) => { codex.dimensions[8].plane_count = 65; }, /wrong coordinate-plane count/);
  mustReject((codex) => { delete codex.echo_types[0].tells.text; }, /accessible tell required/);
  mustReject((codex) => { codex.training_contracts[0].fallback_policy = 'fallback.learned_only'; }, /exact training label and deterministic fallback/);
  mustReject((codex) => { codex.lore[0].truth_status = 'unverified'; }, /exact truth status/);
});

test('CLI rejects a hostile on-disk codex', () => {
  const directory = mkdtempSync(join(tmpdir(), 'latticewake-roster-codex-'));
  try {
    const path = resolve(directory, 'hostile.json');
    const codex = load();
    codex.runtime_authority = true;
    writeFileSync(path, JSON.stringify(codex));
    const result = validatePaths(path, defaultSchemaPath);
    assert.equal(result.ok, false);
    assert.match(result.errors.join('\n'), /runtime_authority/);
  } finally {
    rmSync(directory, { recursive: true, force: true });
  }
});
