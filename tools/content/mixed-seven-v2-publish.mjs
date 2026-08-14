#!/usr/bin/env node
import fs from 'node:fs';
import path from 'node:path';
import {randomUUID} from 'node:crypto';
import {fileURLToPath, pathToFileURL} from 'node:url';

import {
  cookMixedSeven,
  decodeAndVerifyMixedSeven,
} from './mixed-seven-v2-cooker.mjs';

const fail = message => { throw new Error(message); };

async function requireSecureDirectory(directory) {
  const stat = await fs.promises.lstat(directory);
  if (!stat.isDirectory() || stat.isSymbolicLink() || (stat.mode & 0o022) !== 0) {
    fail(`MixedSeven publication directory is insecure: ${directory}`);
  }
}

async function writeImmutable(file, bytes) {
  const temporary = `${file}.tmp-${process.pid}-${randomUUID()}`;
  const handle = await fs.promises.open(temporary, 'wx', 0o644);
  try {
    await handle.writeFile(bytes);
    await handle.sync();
  } finally {
    await handle.close();
  }
  try {
    await fs.promises.link(temporary, file);
  } catch (error) {
    if (error?.code !== 'EEXIST') throw error;
    const existing = await fs.promises.readFile(file);
    if (!existing.equals(bytes)) fail(`immutable MixedSeven object collision: ${file}`);
  } finally {
    await fs.promises.unlink(temporary).catch(() => {});
  }
}

async function replaceReceipt(file, bytes) {
  const temporary = `${file}.tmp-${process.pid}-${randomUUID()}`;
  const handle = await fs.promises.open(temporary, 'wx', 0o644);
  try {
    await handle.writeFile(bytes);
    await handle.sync();
  } finally {
    await handle.close();
  }
  try {
    await fs.promises.rename(temporary, file);
  } finally {
    await fs.promises.unlink(temporary).catch(() => {});
  }
}

async function syncDirectory(directory) {
  const handle = await fs.promises.open(directory, 'r');
  try { await handle.sync(); } finally { await handle.close(); }
}

export async function publishMixedSevenV2({catalogBytes, localizationBytes, outputDirectory}, hooks = {}) {
  const cooked = cookMixedSeven({catalogBytes, localizationBytes});
  decodeAndVerifyMixedSeven(cooked.bytes);
  const root = path.resolve(outputDirectory);
  const objects = path.join(root, 'objects');
  await fs.promises.mkdir(root, {recursive: true, mode: 0o755});
  await requireSecureDirectory(root);
  await fs.promises.mkdir(objects, {recursive: true, mode: 0o755});
  await requireSecureDirectory(objects);

  const objectName = `${cooked.transport_sha256}.msv2`;
  const objectPath = path.join(objects, objectName);
  await writeImmutable(objectPath, cooked.bytes);
  await syncDirectory(objects);
  if (hooks.afterObject) await hooks.afterObject(objectPath);

  const receipt = {
    schema: 'latticewake/mixed-seven-publication/v1',
    format_version: 1,
    profile: 'd4-mixed-seven',
    object: `objects/${objectName}`,
    bytes: cooked.bytes.length,
    sha256: cooked.transport_sha256,
  };
  const receiptPath = path.join(root, 'mixed-seven.receipt.json');
  await replaceReceipt(receiptPath, Buffer.from(JSON.stringify(receipt), 'utf8'));
  await syncDirectory(root);
  return {root, objectPath, receiptPath, receipt};
}

function options(argv) {
  const result = new Map();
  for (let index = 0; index < argv.length; index += 2) {
    const name = argv[index];
    const value = argv[index + 1];
    if (!name?.startsWith('--') || value === undefined || value.startsWith('--') || result.has(name)) {
      fail('usage: mixed-seven-v2-publish.mjs --catalog FILE --localization FILE --output-dir DIR');
    }
    result.set(name, value);
  }
  for (const name of ['--catalog', '--localization', '--output-dir']) {
    if (!result.has(name)) fail(`missing required option ${name}`);
  }
  for (const name of result.keys()) {
    if (!['--catalog', '--localization', '--output-dir'].includes(name)) fail(`unknown option ${name}`);
  }
  return result;
}

async function main() {
  const values = options(process.argv.slice(2));
  const publication = await publishMixedSevenV2({
    catalogBytes: await fs.promises.readFile(values.get('--catalog')),
    localizationBytes: await fs.promises.readFile(values.get('--localization')),
    outputDirectory: values.get('--output-dir'),
  });
  process.stdout.write(`${JSON.stringify({
    schema: 'latticewake/mixed-seven-publication-cli-result/v1',
    profile: publication.receipt.profile,
    bytes: publication.receipt.bytes,
    sha256: publication.receipt.sha256,
    object: publication.receipt.object,
    receipt: path.basename(publication.receiptPath),
  })}\n`);
}

if (process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href) {
  main().catch(error => {
    process.stderr.write(`MixedSeven publication failed: ${error instanceof Error ? error.message : String(error)}\n`);
    process.exitCode = 1;
  });
}
