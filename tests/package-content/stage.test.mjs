import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import {spawnSync} from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {fileURLToPath} from 'node:url';

import {stageCookedPublication} from '../../tools/package-content/src/stage.mjs';

const hash = (bytes) => crypto.createHash('sha256').update(bytes).digest('hex');

function publication(root, {object = Buffer.from('canonical-ltc1'), parent} = {}) {
  const digest = hash(object);
  fs.mkdirSync(path.join(root, 'objects'), {recursive: true, mode: 0o700});
  fs.writeFileSync(path.join(root, 'objects', `${digest}.ltc`), object, {mode: 0o600});
  const receipt = {schema: 'latticewake/content-cooker-receipt/v1', content_generation: parent ? 2 : 1,
    parent: parent ?? {content_generation: 0, catalog_fnv1a64: '0000000000000000'},
    cooked: {bytes: object.length, sha256: digest, fnv1a64: '0000000000000000'}, object: `objects/${digest}.ltc`};
  const receiptBytes = Buffer.from(JSON.stringify(receipt));
  fs.writeFileSync(path.join(root, 'catalog.receipt.json'), receiptBytes, {mode: 0o600});
  return {digest, object, receiptBytes};
}

test('staging preserves exact cooker receipt/object bytes and ancestry', () => {
  const temporary = fs.mkdtempSync(path.join(os.tmpdir(), 'latticewake-stage-'));
  try {
    const source = path.join(temporary, 'source');
    const output = path.join(temporary, 'output');
    const input = publication(source, {parent: {content_generation: 1, catalog_fnv1a64: 'f1d4a3736acdf787'}});
    const result = stageCookedPublication(source, output);
    assert.equal(result.object, `objects/${input.digest}.ltc`);
    assert.deepEqual(fs.readFileSync(path.join(output, 'catalog.receipt.json')), input.receiptBytes);
    assert.deepEqual(fs.readFileSync(path.join(output, result.object)), input.object);
    assert.deepEqual(JSON.parse(fs.readFileSync(path.join(output, 'catalog.receipt.json'), 'utf8')).parent,
      {content_generation: 1, catalog_fnv1a64: 'f1d4a3736acdf787'});
  } finally { fs.rmSync(temporary, {recursive: true, force: true}); }
});

test('staging fails closed on replacement, symlink, hardlink, and corrupted object', () => {
  const temporary = fs.mkdtempSync(path.join(os.tmpdir(), 'latticewake-stage-hostile-'));
  try {
    const source = path.join(temporary, 'source');
    const output = path.join(temporary, 'output');
    const input = publication(source);
    fs.linkSync(path.join(source, 'objects', `${input.digest}.ltc`), path.join(source, 'objects', 'extra.ltc'));
    assert.throws(() => stageCookedPublication(source, output), /one link/u);
    fs.unlinkSync(path.join(source, 'objects', 'extra.ltc'));
    fs.writeFileSync(path.join(source, 'objects', `${input.digest}.ltc`), 'changed');
    assert.throws(() => stageCookedPublication(source, output), /size|SHA-256/u);
    fs.writeFileSync(path.join(source, 'objects', `${input.digest}.ltc`), input.object);
    fs.renameSync(path.join(source, 'catalog.receipt.json'), path.join(source, 'receipt.real'));
    fs.symlinkSync('receipt.real', path.join(source, 'catalog.receipt.json'));
    assert.throws(() => stageCookedPublication(source, output), /regular file/u);
  } finally { fs.rmSync(temporary, {recursive: true, force: true}); }
});

test('CLI exposes only bounded metadata and never overwrites a staged package', () => {
  const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
  const temporary = fs.mkdtempSync(path.join(os.tmpdir(), 'latticewake-stage-cli-'));
  try {
    const source = path.join(temporary, 'source'); const output = path.join(temporary, 'output');
    const input = publication(source);
    const command = path.join(root, 'tools/package-content/src/stage.mjs');
    const first = spawnSync(process.execPath, [command, '--source', source, '--output-dir', output], {encoding: 'utf8'});
    assert.equal(first.status, 0, first.stderr);
    assert.deepEqual(JSON.parse(first.stdout).object, `objects/${input.digest}.ltc`);
    const second = spawnSync(process.execPath, [command, '--source', source, '--output-dir', output], {encoding: 'utf8'});
    assert.equal(second.status, 1);
  } finally { fs.rmSync(temporary, {recursive: true, force: true}); }
});
