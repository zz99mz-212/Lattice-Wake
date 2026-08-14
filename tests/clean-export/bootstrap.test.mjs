import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import test from 'node:test';
import {createExportCandidatePlan, canonical, digest} from '../../tools/clean-export/plan.mjs';
import {createProvisionalLedger, verifyOwnerAttestation} from '../../tools/clean-export/bootstrap.mjs';

const hash = value => crypto.createHash('sha256').update(value).digest('hex');
const write = (root, relative, value) => { const target = path.join(root, relative); fs.mkdirSync(path.dirname(target), {recursive: true}); fs.writeFileSync(target, value); };
const run = (cwd, args) => { const result = spawnSync('git', args, {cwd, encoding: 'utf8'}); assert.equal(result.status, 0, result.stderr); };
const goal = () => `# Fixture\n\n### C.2 Current repository is a worksite, not the distributable\n\nThe repository owner declares the Latticewake implementation developed under\nthis goal—including the new \`native/**\` engine and its associated\n\`src/gui/Latticewake.Game/**\`, Latticewake data, schemas, tools, tests,\narchitecture, and evidence—to be owner-authored project work and the intended\nproduct source.\n\n### C.3 Fixture boundary\n`;

function fixture() {
  const parent = fs.mkdtempSync(path.join(os.tmpdir(), 'lw-bootstrap-')); const source = path.join(parent, 'worksite'); fs.mkdirSync(source);
  write(source, 'Goal.md', goal()); write(source, 'native/core.txt', 'owner source\n'); write(source, 'shaders/scene.comp', 'void main() {}\n'); write(source, 'evidence/private-receipt.json', '{"private":true}\n'); write(source, 'docs/marketing/private-drafts/concept.txt', 'private concept\n'); write(source, 'src/gui/Latticewake.Game/bin/game.dll', 'generated binary'); write(source, 'src/gui/Latticewake.Game/obj/state.txt', 'generated cache'); write(source, 'native/build/generated.txt', 'generated build'); write(source, 'docs/clean-room/quarantine/legacy.txt', 'quarantined');
  run(source, ['init', '-q']); run(source, ['add', '-A']);
  return {parent, source, ledger: path.join(source, 'docs/clean-room/ledger/private-ledger.provisional.json'), summary: path.join(source, 'docs/clean-room/ledger/private-ledger.provisional.summary.json'), cleanup: () => fs.rmSync(parent, {recursive: true, force: true})};
}

test('creates a bounded pending private ledger, excludes artifacts, and is not export-admitted', () => {
  const work = fixture();
  try {
    const result = createProvisionalLedger({sourceRoot: work.source, outputFile: work.ledger, summaryFile: work.summary});
    assert.equal(result.summary.decision, 'provisional-not-admitted'); assert.equal(result.summary.candidate_file_count, 2); assert.equal(result.summary.pending_record_count, 2); assert.equal(result.summary.admitted_record_count, 0);
    assert.deepEqual(result.ledger.records.map(record => record.source_path), ['native/core.txt', 'shaders/scene.comp']); assert.ok(result.ledger.records.every(record => record.disposition === 'pending-human-review' && record.review.decision === 'pending'));
    assert.ok(!JSON.stringify(result.ledger).includes('game.dll')); assert.ok(fs.existsSync(work.summary)); assert.ok(!fs.readFileSync(work.summary, 'utf8').includes('native/core.txt'));
    fs.rmSync(path.join(work.source, 'native/build'), {recursive: true}); fs.rmSync(path.join(work.source, 'src/gui/Latticewake.Game'), {recursive: true});
    assert.throws(() => createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledger, outputFile: path.join(work.parent, 'validation.json')}), /non-admitted candidate/);
  } finally { work.cleanup(); }
});

test('rejects an untracked intended source unless explicitly marked pending', () => {
  const work = fixture();
  try {
    write(work.source, 'tools/new-tool.mjs', 'untracked source\n');
    assert.throws(() => createProvisionalLedger({sourceRoot: work.source, outputFile: work.ledger, summaryFile: work.summary}), /untracked intended Latticewake source/);
    const result = createProvisionalLedger({sourceRoot: work.source, outputFile: work.ledger, summaryFile: work.summary, includeUntracked: true});
    assert.equal(result.summary.untracked_record_count, 1); assert.equal(result.summary.pending_record_count, 3);
  } finally { work.cleanup(); }
});

test('rejects stale C.2 owner attestation and only accepts a bound reviewed overlay', () => {
  const work = fixture();
  try {
    const provisional = createProvisionalLedger({sourceRoot: work.source, outputFile: work.ledger, summaryFile: work.summary});
    write(work.source, 'Goal.md', `${goal()}\nchanged`);
    assert.throws(() => verifyOwnerAttestation(work.source, provisional.ledger.owner_attestation), /stale owner-attestation/);
    write(work.source, 'Goal.md', goal());
    const records = provisional.ledger.records.map(record => ({...record, disposition: 'admit-to-candidate', originality: {sealed_spec_or_original_design: 'fixture original design', implementation_delta: 'fixture owner-authored native implementation', similarity_review: 'fixture structural review'}, review: {reviewer: 'Michael B. Zimmerman owner declaration; Codex structural review', reviewed_at: '2026-08-13', decision: 'admitted'}}));
    const overlay = {schema: 'latticewake/clean-export-reviewed-overlay/v1', requirements: ['CR-001', 'CR-002'], base_ledger_sha256: digest(Buffer.from(canonical(provisional.ledger))), owner_attestation_sha256: digest(Buffer.from(canonical(provisional.ledger.owner_attestation)),), reviewer: 'Michael B. Zimmerman owner declaration; Codex structural review', reviewed_at: '2026-08-13', records};
    const overlayFile = path.join(work.parent, 'reviewed-overlay.json'); fs.writeFileSync(overlayFile, JSON.stringify(overlay));
    const promoted = createProvisionalLedger({sourceRoot: work.source, outputFile: work.ledger, summaryFile: work.summary, overlayFile});
    assert.equal(promoted.summary.admitted_record_count, 2); assert.equal(promoted.summary.pending_record_count, 0);
  } finally { work.cleanup(); }
});
