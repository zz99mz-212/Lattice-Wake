import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { verifyMechanicsSeal } from '../../tools/clean-room/verify-mechanics-seal.mjs';

const repository = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const sourceDirectory = path.join(repository, 'docs/clean-room/mechanics');

function temporaryFixture() {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'latticewake-mechanics-seal-'));
  for (const name of ['seal-v1.json', 'latticewake-d4-vertical-slice-v1.md']) {
    fs.copyFileSync(path.join(sourceDirectory, name), path.join(root, name));
  }
  return root;
}

test('verifies the repository D4 mechanics seal', () => {
  const receipt = verifyMechanicsSeal(path.join(sourceDirectory, 'seal-v1.json'));
  assert.deepEqual(receipt, {
    schema: 'latticewake/clean-room-mechanics-seal/v1',
    specification_id: 'latticewake.d4.vertical-slice.mechanics.v1',
    bytes: 18461,
    sha256: '206ef6f2576257b3cd53d9909b469617abcb6671265ef1c2d46f07eb8be7e075',
    authority: 'requirements-only'
  });
});

test('rejects changed specification bytes without publication', () => {
  const root = temporaryFixture();
  try {
    fs.appendFileSync(path.join(root, 'latticewake-d4-vertical-slice-v1.md'), '\nchanged\n');
    assert.throws(() => verifyMechanicsSeal(path.join(root, 'seal-v1.json')), /do not match/);
  } finally { fs.rmSync(root, {recursive: true, force: true}); }
});

test('rejects authority escalation and quarantined identity tokens', () => {
  const root = temporaryFixture();
  try {
    const sealPath = path.join(root, 'seal-v1.json');
    const seal = JSON.parse(fs.readFileSync(sealPath, 'utf8'));
    seal.runtime_authority = true;
    fs.writeFileSync(sealPath, JSON.stringify(seal));
    assert.throws(() => verifyMechanicsSeal(sealPath), /authority or identity/);

    fs.copyFileSync(path.join(sourceDirectory, 'seal-v1.json'), sealPath);
    const identitySeal = JSON.parse(fs.readFileSync(sealPath, 'utf8'));
    const specPath = path.join(root, 'latticewake-d4-vertical-slice-v1.md');
    const quarantinedIdentity = String.fromCodePoint(
      0x50, 0x41, 0x43, 0x2d, 0x4d, 0x41, 0x4e);
    fs.writeFileSync(specPath,
      fs.readFileSync(specPath, 'utf8').replace('Latticewake', quarantinedIdentity));
    identitySeal.bytes = fs.statSync(specPath).size;
    identitySeal.sha256 = crypto.createHash('sha256').update(fs.readFileSync(specPath)).digest('hex');
    fs.writeFileSync(sealPath, JSON.stringify(identitySeal));
    assert.throws(() => verifyMechanicsSeal(sealPath), /quarantined identity/);
  } finally { fs.rmSync(root, {recursive: true, force: true}); }
});
