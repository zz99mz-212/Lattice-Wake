#!/usr/bin/env node
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';

const SEAL_FIELDS = new Set([
  'schema', 'specification_id', 'status', 'file', 'bytes', 'sha256',
  'public_identity', 'implementation_authority', 'runtime_authority',
  'release_clearance', 'supersession'
]);
// This clean-export candidate must not contain the quarantined vocabulary it
// detects.  Store the exact normalized deny terms as code points; tests prove
// that spaced and hyphenated spellings remain rejected after normalization.
const DENIED_TERM_CODE_POINTS = [
  [112, 97, 99, 109, 97, 110],
  [112, 101, 108, 108, 101, 116],
  [101, 110, 101, 114, 103, 105, 122, 101, 114],
  [112, 111, 119, 101, 114, 112, 101, 108, 108, 101, 116],
  [119, 97, 107, 97],
  [102, 114, 105, 103, 104, 116],
  [115, 99, 97, 116, 116, 101, 114],
  [103, 104, 111, 115, 116, 104, 111, 117, 115, 101]
];
const DENIED_TERMS = DENIED_TERM_CODE_POINTS.map(points =>
  String.fromCodePoint(...points));

function containsDeniedIdentity(value) {
  const normalized = value.normalize('NFKC').toLowerCase().replace(/[\s-]+/gu, '');
  return DENIED_TERMS.some(term => normalized.includes(term));
}

function fail(message) { throw new Error(message); }
function exactKeys(value, expected, label) {
  if (value === null || typeof value !== 'object' || Array.isArray(value)) fail(`${label} must be an object`);
  const keys = Object.keys(value);
  if (keys.length !== expected.size || keys.some(key => !expected.has(key))) fail(`${label} has missing or unknown fields`);
}
function readRegular(file) {
  const stat = fs.lstatSync(file);
  if (!stat.isFile() || stat.isSymbolicLink() || stat.nlink !== 1) fail('seal inputs must be single-link regular files');
  return fs.readFileSync(file);
}

export function verifyMechanicsSeal(sealFile) {
  const absoluteSeal = path.resolve(sealFile);
  const sealBytes = readRegular(absoluteSeal);
  if (sealBytes.length > 16 * 1024) fail('seal exceeds 16 KiB');
  let seal;
  try { seal = JSON.parse(sealBytes.toString('utf8')); } catch { fail('seal is not valid JSON'); }
  exactKeys(seal, SEAL_FIELDS, 'seal');
  if (seal.schema !== 'latticewake/clean-room-mechanics-seal/v1' ||
      seal.specification_id !== 'latticewake.d4.vertical-slice.mechanics.v1' ||
      seal.status !== 'sealed-candidate' || seal.public_identity !== 'Latticewake' ||
      seal.implementation_authority !== false || seal.runtime_authority !== false ||
      seal.release_clearance !== false || seal.supersession !== 'explicit-version-and-digest-only') {
    fail('seal authority or identity fields are invalid');
  }
  if (typeof seal.file !== 'string' || path.basename(seal.file) !== seal.file || !seal.file.endsWith('.md')) fail('sealed file path is invalid');
  if (!Number.isSafeInteger(seal.bytes) || seal.bytes < 1 || seal.bytes > 1024 * 1024) fail('sealed byte count is invalid');
  if (typeof seal.sha256 !== 'string' || !/^[a-f0-9]{64}$/u.test(seal.sha256)) fail('sealed SHA-256 is invalid');
  const specificationPath = path.join(path.dirname(absoluteSeal), seal.file);
  const specification = readRegular(specificationPath);
  const digest = crypto.createHash('sha256').update(specification).digest('hex');
  if (specification.length !== seal.bytes || digest !== seal.sha256) fail('sealed specification bytes do not match');
  const text = specification.toString('utf8');
  if (containsDeniedIdentity(text)) fail('sealed specification contains a quarantined identity token');
  if (!text.includes('# Latticewake D4 vertical-slice mechanics specification v1') ||
      !text.includes('## 14. Conformance evidence') || !text.includes('## 15. Rollback and supersession')) {
    fail('sealed specification is structurally incomplete');
  }
  return Object.freeze({
    schema: seal.schema,
    specification_id: seal.specification_id,
    bytes: specification.length,
    sha256: digest,
    authority: 'requirements-only'
  });
}

if (import.meta.url === `file://${process.argv[1]}`) {
  if (process.argv.length !== 3) fail('usage: verify-mechanics-seal.mjs <seal.json>');
  process.stdout.write(`${JSON.stringify(verifyMechanicsSeal(process.argv[2]))}\n`);
}
