import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import test from 'node:test';
import {canonical, digest} from '../../tools/clean-export/plan.mjs';
import {createProvisionalLedger} from '../../tools/clean-export/bootstrap.mjs';
import {REVIEWER, reviewOwnerAuthored, validateReviewedOverlay} from '../../tools/clean-export/review-owner-authored.mjs';

const write = (root, relative, value) => { const target = path.join(root, relative); fs.mkdirSync(path.dirname(target), {recursive: true}); fs.writeFileSync(target, value); };
const run = (cwd, args) => { const result = spawnSync('git', args, {cwd, encoding: 'utf8'}); assert.equal(result.status, 0, result.stderr); };
const goal = () => `# Fixture\n\n### C.2 Current repository is a worksite, not the distributable\n\nThe repository owner declares the Latticewake implementation developed under\nthis goal—including the new \`native/**\` engine and its associated\n\`src/gui/Latticewake.Game/**\`, Latticewake data, schemas, tools, tests,\narchitecture, and evidence—to be owner-authored project work and the intended\nproduct source.\n\n### C.3 Fixture boundary\n`;

function fixture(files = {'native/core.txt': 'original lattice source\n'}) {
  const parent = fs.mkdtempSync(path.join(os.tmpdir(), 'lw-owner-review-')); const source = path.join(parent, 'worksite'); fs.mkdirSync(source);
  write(source, 'Goal.md', goal()); for (const [relative, value] of Object.entries(files)) write(source, relative, value);
  run(source, ['init', '-q']); run(source, ['add', '-A']);
  const ledger = path.join(source, 'docs/clean-room/ledger/private-ledger.provisional.json'); const bootstrapSummary = path.join(source, 'docs/clean-room/ledger/private-ledger.provisional.summary.json');
  createProvisionalLedger({sourceRoot: source, outputFile: ledger, summaryFile: bootstrapSummary});
  return {parent, source, ledger, overlay: path.join(source, 'docs/clean-room/ledger/private-ledger.reviewed-overlay.json'), summary: path.join(source, 'docs/clean-room/ledger/private-ledger.reviewed.summary.json'), cleanup: () => fs.rmSync(parent, {recursive: true, force: true})};
}

function review(work) { return reviewOwnerAuthored({sourceRoot: work.source, ledgerFile: work.ledger, outputFile: work.overlay, summaryFile: work.summary}); }
function currentLedger(work) { return JSON.parse(fs.readFileSync(work.ledger, 'utf8')); }

test('writes a complete deterministic owner-review overlay with domain-specific admission evidence', () => {
  const work = fixture({'native/core.txt': '// Copyright 2026 Michael B. Zimmerman\noriginal lattice source\n'});
  try {
    const result = review(work); assert.equal(result.summary.admitted_record_count, 1); assert.equal(result.summary.pending_record_count, 0); assert.equal(result.summary.rejected_record_count, 0);
    const overlay = JSON.parse(fs.readFileSync(work.overlay, 'utf8')); assert.equal(overlay.reviewer, REVIEWER); assert.equal(overlay.records.length, 1); assert.match(overlay.records[0].originality.implementation_delta, /Owner-authored native implementation/u);
    assert.equal(digest(Buffer.from(canonical(overlay))), result.summary.overlay_sha256); assert.ok(!fs.readFileSync(work.summary, 'utf8').includes('native/core.txt'));
  } finally { work.cleanup(); }
});

test('admits owned shader source while leaving explicitly non-candidate evidence pending', () => {
  const work = fixture({'shaders/scene.comp': 'void main() {}\n', 'evidence/private.json': '{"claim":"private"}\n'});
  try {
    // Evidence is not traversed by bootstrap; retain a synthetic pending record
    // only to prove an owner review cannot promote it.
    const ledger = currentLedger(work);
    ledger.records.push({...ledger.records[0], origin_id: 'lw-origin-evidence-private-v1', source_path: 'evidence/private.json', destination_path: 'evidence/private.json', source_digest: digest(Buffer.from('{"claim":"private"}\n'))});
    fs.writeFileSync(work.ledger, JSON.stringify(ledger));
    const result = review(work);
    assert.equal(result.summary.admitted_record_count, 1);
    assert.equal(result.summary.pending_record_count, 1);
    assert.match(result.overlay.records.find(record => record.source_path === 'evidence/private.json').review.reason, /declared non-candidate/u);
  } finally { work.cleanup(); }
});

test('fails stale owner attestations and rejects a stale source digest without admission', () => {
  const attestation = fixture();
  try { fs.appendFileSync(path.join(attestation.source, 'Goal.md'), 'changed\n'); assert.throws(() => review(attestation), /stale owner-attestation/u); } finally { attestation.cleanup(); }
  const digestWork = fixture();
  try { fs.writeFileSync(path.join(digestWork.source, 'native/core.txt'), 'changed after provisional ledger\n'); const result = review(digestWork); assert.equal(result.summary.rejected_record_count, 1); assert.match(result.overlay.records[0].review.reason, /stale source digest/u); } finally { digestWork.cleanup(); }
});

test('rejects unknown domains, forbidden identities, external headers, generated paths, archives, and opaque source', () => {
  const cases = [
    {name: 'unknown domain', files: {'native/core.txt': 'ok\n'}, alter: work => { const ledger = currentLedger(work); ledger.records[0].source_path = 'unknown/core.txt'; ledger.records[0].destination_path = 'unknown/core.txt'; write(work.source, 'unknown/core.txt', 'ok\n'); ledger.records[0].source_digest = digest(Buffer.from('ok\n')); fs.writeFileSync(work.ledger, JSON.stringify(ledger)); }, expected: /unknown owner-review domain/u},
    {name: 'forbidden identity', files: {'native/core.txt': 'P\u0430cman expression\n'}, expected: /forbidden or confusable identity/u},
    {name: 'external copyright', files: {'native/core.txt': '// Copyright Example Studio\nsource\n'}, expected: /suspicious external copyright/u},
    {name: 'generated marker', files: {'native/core.txt': '// <auto-generated>\nsource\n'}, expected: /generated-source marker/u},
    {name: 'generated path', files: {'native/core.txt': 'source\n'}, alter: work => { const ledger = currentLedger(work); ledger.records[0].source_path = 'native/obj/core.txt'; ledger.records[0].destination_path = 'native/obj/core.txt'; write(work.source, 'native/obj/core.txt', 'source\n'); fs.writeFileSync(work.ledger, JSON.stringify(ledger)); }, expected: /generated binary or cache path/u},
    {name: 'generated named build path', files: {'native/core.txt': 'source\n'}, alter: work => { const ledger = currentLedger(work); ledger.records[0].source_path = 'native/build-ren001a-sanitize/Testing/Temporary/LastTest.log'; ledger.records[0].destination_path = ledger.records[0].source_path; write(work.source, ledger.records[0].source_path, 'generated CTest log\n'); fs.writeFileSync(work.ledger, JSON.stringify(ledger)); }, expected: /generated binary or cache path/u},
    {name: 'archive', files: {'native/core.zip': 'not a real archive\n'}, expected: /archive source/u},
    {name: 'opaque', files: {'native/core.txt': Buffer.from([0, 1, 2])}, expected: /opaque source/u}
  ];
  for (const entry of cases) {
    const work = fixture(entry.files);
    try { entry.alter?.(work); const result = review(work); assert.equal(result.summary.rejected_record_count, 1, entry.name); assert.match(result.overlay.records[0].review.reason, entry.expected, entry.name); } finally { work.cleanup(); }
  }
});

test('rejects stale/partial overlays, missing implementation deltas, and path swaps', () => {
  const work = fixture();
  try {
    const {overlay} = review(work); const ledger = currentLedger(work);
    const stale = structuredClone(overlay); stale.base_ledger_sha256 = '0'.repeat(64); assert.throws(() => validateReviewedOverlay(stale, ledger), /completely bind/u);
    const partial = structuredClone(overlay); partial.records = []; assert.throws(() => validateReviewedOverlay(partial, ledger), /completely bind|partial/u);
    const missingDelta = structuredClone(overlay); missingDelta.records[0].originality.implementation_delta = ''; assert.throws(() => validateReviewedOverlay(missingDelta, ledger), /implementation delta/u);
    const swapped = structuredClone(overlay); swapped.records[0].destination_path = 'native/swapped.txt'; assert.throws(() => validateReviewedOverlay(swapped, ledger), /path swap|unbound/u);
  } finally { work.cleanup(); }
});
