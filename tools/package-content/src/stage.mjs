#!/usr/bin/env node
// Reproducible staging for a cooker publication. This tool intentionally does
// not cook or alter receipts: authored JSON/cooker output remains authoritative.
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';

const RECEIPT = 'catalog.receipt.json';
const MAX_RECEIPT_BYTES = 64 * 1024;
const MAX_OBJECT_BYTES = 64 * 1024;

function requireCondition(condition, message) {
  if (!condition) throw new Error(message);
}

function regularSingleLink(file, maximum) {
  const status = fs.lstatSync(file, {throwIfNoEntry: false});
  requireCondition(status?.isFile() && !status.isSymbolicLink(), `${file} must be a regular file, not a link`);
  requireCondition(status.nlink === 1, `${file} must have one link`);
  requireCondition(status.size > 0 && status.size <= maximum, `${file} exceeds its bounded package size`);
  return status;
}

function parseReceipt(bytes) {
  let receipt;
  try { receipt = JSON.parse(bytes.toString('utf8')); } catch { throw new Error('receipt is not UTF-8 JSON'); }
  requireCondition(receipt && typeof receipt === 'object' && !Array.isArray(receipt), 'receipt root is invalid');
  requireCondition(receipt.schema === 'latticewake/content-cooker-receipt/v1', 'receipt schema is unknown');
  requireCondition(typeof receipt.object === 'string' && /^objects\/[0-9a-f]{64}\.ltc$/u.test(receipt.object),
    'receipt object is not canonical content-addressed path');
  requireCondition(Number.isSafeInteger(receipt.cooked?.bytes) && receipt.cooked.bytes > 0 &&
    receipt.cooked.bytes <= MAX_OBJECT_BYTES, 'receipt cooked byte count is invalid');
  requireCondition(typeof receipt.cooked?.sha256 === 'string' && /^[0-9a-f]{64}$/u.test(receipt.cooked.sha256),
    'receipt SHA-256 is invalid');
  requireCondition(receipt.object === `objects/${receipt.cooked.sha256}.ltc`, 'receipt object does not bind cooked SHA-256');
  return receipt;
}

function copyExact(source, target) {
  const bytes = fs.readFileSync(source);
  fs.writeFileSync(target, bytes, {mode: 0o644, flag: 'wx'});
  fs.chmodSync(target, 0o644);
  // Stable metadata supports reproducible archive construction; content and
  // receipt ancestry stay byte-for-byte identical to the cooker publication.
  fs.utimesSync(target, 0, 0);
  return bytes;
}

export function stageCookedPublication(sourceDirectory, outputDirectory) {
  const source = path.resolve(sourceDirectory);
  const output = path.resolve(outputDirectory);
  requireCondition(path.dirname(output) !== output, 'output directory may not be filesystem root');
  requireCondition(!fs.existsSync(output), 'output directory already exists; staging never overwrites a package');
  const receiptPath = path.join(source, RECEIPT);
  regularSingleLink(receiptPath, MAX_RECEIPT_BYTES);
  const receiptBytes = fs.readFileSync(receiptPath);
  const receipt = parseReceipt(receiptBytes);
  const objectPath = path.join(source, receipt.object);
  requireCondition(path.relative(source, objectPath) === receipt.object, 'receipt object escapes publication directory');
  regularSingleLink(objectPath, MAX_OBJECT_BYTES);
  const objectBytes = fs.readFileSync(objectPath);
  requireCondition(objectBytes.length === receipt.cooked.bytes, 'object size differs from receipt');
  requireCondition(crypto.createHash('sha256').update(objectBytes).digest('hex') === receipt.cooked.sha256,
    'object SHA-256 differs from receipt');

  const temporary = `${output}.staging-${process.pid}-${crypto.randomUUID()}`;
  try {
    fs.mkdirSync(path.join(temporary, 'objects'), {recursive: true, mode: 0o755});
    const stagedReceipt = copyExact(receiptPath, path.join(temporary, RECEIPT));
    const stagedObject = copyExact(objectPath, path.join(temporary, receipt.object));
    requireCondition(stagedReceipt.equals(receiptBytes) && stagedObject.equals(objectBytes), 'staged bytes changed');
    fs.renameSync(temporary, output);
  } catch (error) {
    fs.rmSync(temporary, {recursive: true, force: true});
    throw error;
  }
  return {receipt, object: receipt.object, bytes: objectBytes.length};
}

function argumentsFor(argv) {
  if (argv.length !== 4 || argv[0] !== '--source' || argv[2] !== '--output-dir') {
    throw new Error('usage: stage.mjs --source COOKER_PUBLICATION_DIR --output-dir EMPTY_NEW_STAGE_DIR');
  }
  return {source: argv[1], output: argv[3]};
}

if (import.meta.url === new URL(process.argv[1], 'file:').href) {
  try {
    const options = argumentsFor(process.argv.slice(2));
    const result = stageCookedPublication(options.source, options.output);
    process.stdout.write(`${JSON.stringify({schema: 'latticewake/package-content-stage/v1', object: result.object,
      bytes: result.bytes, content_generation: result.receipt.content_generation})}\n`);
  } catch (error) {
    process.stderr.write(`content package staging failed: ${error instanceof Error ? error.message : String(error)}\n`);
    process.exitCode = 1;
  }
}
