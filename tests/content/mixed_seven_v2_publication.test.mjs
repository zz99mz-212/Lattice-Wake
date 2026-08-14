import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';

import {publishMixedSevenV2} from '../../tools/content/mixed-seven-v2-publish.mjs';

const root = path.resolve(import.meta.dirname, '../..');
const catalogBytes = fs.readFileSync(path.join(root, 'data/content/v2/slice_d4_mixed_seven/catalog.json'));
const localizationBytes = fs.readFileSync(path.join(root, 'data/content/v2/slice_d4_mixed_seven/localization/en-US.json'));

async function temporary() {
  return fs.promises.mkdtemp(path.join(os.tmpdir(), 'latticewake-mixed-seven-publication-'));
}

test('publishes an exact loader-safe content-addressed MSV2 object and receipt', async () => {
  const parent = await temporary();
  const output = path.join(parent, 'publication');
  const prior = process.umask(0o002);
  try {
    const first = await publishMixedSevenV2({catalogBytes, localizationBytes, outputDirectory: output});
    const repeated = await publishMixedSevenV2({catalogBytes, localizationBytes, outputDirectory: output});
    assert.deepEqual(first.receipt, repeated.receipt);
    assert.equal(first.receipt.bytes, 11997);
    assert.equal(first.receipt.sha256, '2ff9217af21b2db40f13f0542e034441cf478d0395cf7ed2a4e939deed93a29d');
    assert.equal(crypto.createHash('sha256').update(await fs.promises.readFile(first.objectPath)).digest('hex'),
      '92d17634c3748f25e3b7f09381bbed5fb41e687c679dc983f6d79eeab56db99e');
    assert.equal((await fs.promises.stat(output)).mode & 0o022, 0);
    assert.equal((await fs.promises.stat(path.join(output, 'objects'))).mode & 0o022, 0);
    assert.equal((await fs.promises.stat(first.objectPath)).nlink, 1);
    assert.deepEqual(JSON.parse(await fs.promises.readFile(first.receiptPath, 'utf8')), first.receipt);
  } finally {
    process.umask(prior);
    await fs.promises.rm(parent, {recursive: true, force: true});
  }
});

test('publication head is atomic and immutable collisions and insecure roots fail closed', async () => {
  const parent = await temporary();
  const output = path.join(parent, 'publication');
  try {
    await assert.rejects(publishMixedSevenV2({catalogBytes, localizationBytes, outputDirectory: output}, {
      afterObject: async () => { throw new Error('cancel before receipt'); },
    }), /cancel before receipt/u);
    assert.equal(fs.existsSync(path.join(output, 'mixed-seven.receipt.json')), false);
    const published = await publishMixedSevenV2({catalogBytes, localizationBytes, outputDirectory: output});
    await fs.promises.writeFile(published.objectPath, Buffer.from('collision'));
    await assert.rejects(
      publishMixedSevenV2({catalogBytes, localizationBytes, outputDirectory: output}),
      /immutable MixedSeven object collision/u);

    const insecure = path.join(parent, 'insecure');
    await fs.promises.mkdir(insecure, {mode: 0o775});
    await fs.promises.chmod(insecure, 0o775);
    await assert.rejects(
      publishMixedSevenV2({catalogBytes, localizationBytes, outputDirectory: insecure}),
      /directory is insecure/u);
  } finally {
    await fs.promises.rm(parent, {recursive: true, force: true});
  }
});
