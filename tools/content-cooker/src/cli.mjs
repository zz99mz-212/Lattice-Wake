#!/usr/bin/env node
import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
import {cookCatalog, LIMITS, publishCooked, readStrictJsonFile} from './cooker.mjs';

function argumentsFor(argv) {
  const options = new Map();
  for (let index = 0; index < argv.length; index += 2) {
    const name = argv[index];
    const value = argv[index + 1];
    if (!name?.startsWith('--') || value === undefined || value.startsWith('--') || options.has(name)) {
      throw new Error('usage: cli.mjs --catalog FILE --localization FILE --validator FILE --output-dir DIR [--parent-receipt FILE]');
    }
    options.set(name, value);
  }
  for (const required of ['--catalog', '--localization', '--validator', '--output-dir']) {
    if (!options.has(required)) throw new Error(`missing required option ${required}`);
  }
  for (const name of options.keys()) {
    if (!['--catalog', '--localization', '--validator', '--output-dir', '--parent-receipt'].includes(name)) {
      throw new Error(`unknown option ${name}`);
    }
  }
  return options;
}

try {
  const options = argumentsFor(process.argv.slice(2));
  const readBounded = (file, maximum) => {
    const stat = fs.statSync(file);
    if (!stat.isFile() || stat.size <= 0 || stat.size > maximum) throw new Error(`${file} is not a bounded regular file`);
    return fs.readFileSync(file);
  };
  const catalogBytes = readBounded(options.get('--catalog'), LIMITS.sourceBytes);
  const localizationBytes = readBounded(options.get('--localization'), LIMITS.localizationBytes);
  const validatorPath = path.resolve(options.get('--validator'));
  const validatorBytes = readBounded(validatorPath, LIMITS.sourceBytes);
  const validator = await import(pathToFileURL(validatorPath).href);
  if (typeof validator.validateCatalog !== 'function') throw new Error('validator does not export validateCatalog');
  let parentReceipt;
  let parentBytes;
  if (options.has('--parent-receipt')) {
    const parentReceiptPath = path.resolve(options.get('--parent-receipt'));
    parentReceipt = readStrictJsonFile(parentReceiptPath, LIMITS.sourceBytes).value;
    if (typeof parentReceipt.object !== 'string' ||
        parentReceipt.object !== `objects/${parentReceipt.cooked?.sha256}.ltc`) {
      throw new Error('parent receipt object path is not its canonical content-addressed name');
    }
    parentBytes = readBounded(path.join(path.dirname(parentReceiptPath), parentReceipt.object), LIMITS.cookedBytes);
  }
  const cooked = await cookCatalog({catalogBytes, localizationBytes, validatorBytes,
    validateCatalog: validator.validateCatalog, parentReceipt, parentBytes});
  const publication = await publishCooked(options.get('--output-dir'), cooked);
  process.stdout.write(`${JSON.stringify({schema: 'latticewake/content-cooker-cli-result/v1',
    catalog_id: publication.receipt.catalog_id, generation: publication.receipt.content_generation,
    entries: publication.receipt.counts.entries, bytes: publication.receipt.cooked.bytes,
    sha256: publication.receipt.cooked.sha256, fnv1a64: publication.receipt.cooked.fnv1a64,
    object: path.relative(path.resolve(options.get('--output-dir')), publication.objectPath),
    receipt: path.basename(publication.receiptPath)})}\n`);
} catch (error) {
  process.stderr.write(`content cooker failed: ${error instanceof Error ? error.message : String(error)}\n`);
  process.exitCode = 1;
}
