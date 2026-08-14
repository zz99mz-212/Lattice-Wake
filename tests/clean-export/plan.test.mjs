import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import test from 'node:test';
import {canonical, createExportCandidatePlan, isExcludedCandidateDirectoryName, validateLedger} from '../../tools/clean-export/plan.mjs';

const hash = value => crypto.createHash('sha256').update(value).digest('hex');
const LICENSE_HASH = 'a'.repeat(64);
const write = (root, relative, value) => { const file = path.join(root, relative); fs.mkdirSync(path.dirname(file), {recursive: true}); fs.writeFileSync(file, value); return file; };
const run = (cwd, args) => { const result = spawnSync('git', args, {cwd, encoding: 'utf8'}); assert.equal(result.status, 0, result.stderr); };

test('classifies generated build directory names without broad substring matching', () => {
  for (const name of ['build', 'BUILD', 'build-', 'build.debug', 'build_sanitize',
    'BIN', 'OBJ', 'COVERAGE', 'DIST', 'OUT', '.GIT', 'NODE_MODULES',
    'cmake-build', 'cmake-build-debug', 'cmake-builder']) {
    assert.equal(isExcludedCandidateDirectoryName(name), true, name);
  }
  for (const name of ['builder', 'buildings', 'rebuild-debug', 'cmake']) {
    assert.equal(isExcludedCandidateDirectoryName(name), false, name);
  }
});

function record(relative, content, overrides = {}) {
  return {
    origin_id: `lw-origin-${relative.replace(/[^a-z0-9]+/giu, '-').toLowerCase().replace(/^-|-$/gu, '')}-v1`,
    source_path: relative, destination_path: relative, admission_class: 'independent-owner-authored', source_digest: hash(content),
    authorship_class: 'owner-authored', disposition: 'admit-to-candidate', author: 'Michael B. Zimmerman', copyright_owner: 'Michael B. Zimmerman', rights_basis: 'owner work record', creation_method: 'manual', earliest_independent_source_evidence: 'owner design record',
    license: {expression: 'AGPL-3.0-only', decision: 'owner-authored', evidence_sha256: LICENSE_HASH},
    originality: {sealed_spec_or_original_design: 'fixture design record', implementation_delta: 'independent fixture implementation', similarity_review: 'fixture similarity screen'}, consumer: 'clean-export E1 fixture', review: {reviewer: 'release-reviewer', reviewed_at: '2026-08-13', decision: 'admitted'}, removal_fallback: 'exclude this fixture',
    ...overrides
  };
}
function fixture({files = {'native/core.txt': 'original lattice text\n'}, records, denylist = {paths: [], sha256: []}} = {}) {
  const parent = fs.mkdtempSync(path.join(os.tmpdir(), 'lw-clean-export-')); const source = path.join(parent, 'worksite'); fs.mkdirSync(source);
  for (const [relative, content] of Object.entries(files)) write(source, relative, content);
  run(source, ['init', '-q']); run(source, ['add', '-A']);
  const chosenRecords = records ?? Object.entries(files).map(([relative, content]) => record(relative, content));
  const ledger = {schema: 'latticewake/clean-export-ledger/v1', requirements: ['CR-001', 'CR-002'], candidate_policy: {mode: 'allowlist-only', require_git_tracked: true, allow_opaque_binary: false, allow_archives: false, max_files: 100, max_file_bytes: 1024 * 1024, max_total_bytes: 4 * 1024 * 1024}, default_candidate_roots: ['native', 'src/gui/Latticewake.Game', 'data', 'schemas', 'tools', 'tests', 'docs/architecture', 'shaders'], owner_attestation: {authority: 'Goal.md C.2', source_path: 'Goal.md', source_sha256: LICENSE_HASH, statement_sha256: LICENSE_HASH, status: 'owner-declared-pending-human-review'}, forbidden_identity_policy: {policy_id: 'fixture-identity-v1', terms: ['examplefranchise']}, legacy_denylist: denylist, records: chosenRecords};
  const ledgerFile = path.join(parent, 'ledger.json'); fs.writeFileSync(ledgerFile, JSON.stringify(ledger));
  return {parent, source, ledger, ledgerFile, output: path.join(parent, 'candidate-plan.json'), cleanup: () => fs.rmSync(parent, {recursive: true, force: true})};
}
function rejects(work, pattern) { assert.throws(work, pattern); }

test('writes a deterministic atomic candidate plan with public origin IDs only', () => {
  const work = fixture();
  try {
    fs.writeFileSync(work.output, 'old receipt');
    const plan = createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output});
    assert.equal(plan.manifest.candidate_file_count, 1); assert.equal(plan.manifest.files[0].origin_id, 'lw-origin-native-core-txt-v1');
    assert.equal(plan.receipt.decision, 'validated'); assert.match(plan.receipt.schema_sha256, /^[a-f0-9]{64}$/u); assert.match(plan.receipt.output_plan_sha256, /^[a-f0-9]{64}$/u);
    const receipt = fs.readFileSync(work.output, 'utf8'); assert.ok(receipt.includes('lw-origin-native-core-txt-v1')); assert.ok(!receipt.includes(work.source)); assert.ok(!receipt.includes('old receipt'));
  } finally { work.cleanup(); }
});

test('rejects a renamed file with a legacy exact digest', () => {
  const bytes = 'legacy bytes remain legacy\n'; const work = fixture({files: {'native/renamed.txt': bytes}, denylist: {paths: [], sha256: [hash(bytes)]}});
  try { rejects(() => createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output}), /legacy denylisted digest/); } finally { work.cleanup(); }
});

test('rejects untracked and then listed-but-unledgered candidate files', () => {
  const work = fixture();
  try {
    write(work.source, 'native/untracked.txt', 'not in Git or ledger\n');
    rejects(() => createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output}), /untracked candidate/);
    run(work.source, ['add', 'native/untracked.txt']);
    rejects(() => createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output}), /unledgered candidate/);
  } finally { work.cleanup(); }
});

test('rejects symlinks, hardlinks, archive paths, and opaque binary blobs', () => {
  const cases = [
    {name: 'symlink', prepare: work => { fs.symlinkSync('core.txt', path.join(work.source, 'native/link.txt')); run(work.source, ['add', '-A']); }, error: /symlink/},
    {name: 'hardlink', prepare: work => { fs.linkSync(path.join(work.source, 'native/core.txt'), path.join(work.source, 'native/link.txt')); run(work.source, ['add', '-A']); }, error: /hardlinked/},
    {name: 'archive', prepare: work => { write(work.source, 'native/data.zip', 'not actually zip'); run(work.source, ['add', '-A']); }, error: /archive/},
    {name: 'opaque', prepare: work => { write(work.source, 'native/blob.txt', Buffer.from([0, 1, 2])); run(work.source, ['add', '-A']); }, error: /opaque binary/}
  ];
  for (const entry of cases) {
    const work = fixture();
    try { entry.prepare(work); rejects(() => createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output}), entry.error); } finally { work.cleanup(); }
  }
});

test('excludes generated build/cache products without admitting or manifesting them', () => {
  const work = fixture();
  try {
    write(work.source, 'native/build/generated.cpp', 'generated source-shaped output\n');
    write(work.source, 'native/build-ren001a-sanitize/Testing/Temporary/LastTest.log',
      'generated CTest log\n');
    write(work.source, 'src/gui/Latticewake.Game/bin/Debug/game', Buffer.from([0, 1, 2]));
    write(work.source, 'src/gui/Latticewake.Game/obj/project.assets.json', '{"generated":true}\n');
    write(work.source, 'tests/coverage/report.txt', 'generated coverage report\n');
    write(work.source, 'tools/cache.pyc', Buffer.from([0, 1, 2]));
    write(work.source, 'native/generated.so', Buffer.from([0, 1, 2]));
    run(work.source, ['add', '-A']);
    const plan = createExportCandidatePlan({
      sourceRoot: work.source,
      ledgerFile: work.ledgerFile,
      outputFile: work.output
    });
    assert.equal(plan.manifest.candidate_file_count, 1);
    assert.deepEqual(plan.manifest.files.map(item => item.destination_path),
      ['native/core.txt']);
  } finally { work.cleanup(); }
});

test('rejects an invalid ledger, missing ownership, generated provenance gaps, and stale bytes', () => {
  const invalid = fixture();
  try {
    invalid.ledger.records[0].unexpected = true; rejects(() => validateLedger(invalid.ledger), /unknown field/);
    delete invalid.ledger.records[0].unexpected; invalid.ledger.records[0].author = ''; rejects(() => validateLedger(invalid.ledger), /author must be/);
    invalid.ledger.records[0].author = 'Michael B. Zimmerman'; invalid.ledger.records[0].copyright_owner = ''; rejects(() => validateLedger(invalid.ledger), /copyright_owner must be/);
  } finally { invalid.cleanup(); }
  const generated = fixture();
  try { generated.ledger.records[0].creation_method = 'generated'; generated.ledger.records[0].admission_class = 'procedurally-generated-admitted'; generated.ledger.records[0].authorship_class = 'generated-output'; rejects(() => validateLedger(generated.ledger), /generator/); } finally { generated.cleanup(); }
  const stale = fixture();
  try { fs.writeFileSync(path.join(stale.source, 'native/core.txt'), 'changed after review\n'); rejects(() => createExportCandidatePlan({sourceRoot: stale.source, ledgerFile: stale.ledgerFile, outputFile: stale.output}), /stale digest/); } finally { stale.cleanup(); }
});

test('requires compatible dependency notices to be admitted and scans confusable identities', () => {
  const dependency = fixture();
  try {
    dependency.ledger.records[0] = record('native/core.txt', 'original lattice text\n', {admission_class: 'counsel-approved-compatible-dependency', authorship_class: 'third-party-dependency', creation_method: 'third-party-dependency', license: {expression: 'MIT', decision: 'compatible-approved', evidence_sha256: LICENSE_HASH}, required_notices: ['native/NOTICE.txt']});
    fs.writeFileSync(dependency.ledgerFile, JSON.stringify(dependency.ledger));
    rejects(() => createExportCandidatePlan({sourceRoot: dependency.source, ledgerFile: dependency.ledgerFile, outputFile: dependency.output}), /required notice missing/);
  } finally { dependency.cleanup(); }
  const confusable = fixture({files: {'native/core.txt': 'ExampleFr\u0430nchise terminology\n'}});
  try { rejects(() => createExportCandidatePlan({sourceRoot: confusable.source, ledgerFile: confusable.ledgerFile, outputFile: confusable.output}), /forbidden identity/); } finally { confusable.cleanup(); }
});

test('binds receipt inputs and permits a classified quarantined record only outside the candidate', () => {
  const work = fixture();
  try {
    work.ledger.records.push(record('evidence/private.txt', 'private reference\n', {admission_class: 'quarantined-reference', authorship_class: 'unknown-or-disputed', disposition: 'retain-private-quarantine', license: {expression: 'NOASSERTION', decision: 'unresolved', evidence_sha256: LICENSE_HASH}, review: {reviewer: 'release-reviewer', reviewed_at: '2026-08-13', decision: 'quarantined', reason: 'unresolved provenance'}}));
    fs.writeFileSync(work.ledgerFile, JSON.stringify(work.ledger));
    const plan = createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output});
    assert.match(plan.receipt.complete_manifest_sha256, /^[a-f0-9]{64}$/u);
    assert.match(plan.receipt.validator_source_sha256, /^[a-f0-9]{64}$/u);
    assert.match(plan.receipt.forbidden_identity_policy_sha256, /^[a-f0-9]{64}$/u);
    assert.match(plan.receipt.deny_hash_set_sha256, /^[a-f0-9]{64}$/u);
  } finally { work.cleanup(); }
});

test('governs shader source and explicitly excludes evidence/private marketing roots', () => {
  const work = fixture({files: {
    'native/core.txt': 'original lattice text\n',
    'shaders/scene.comp': 'void main() {}\n'
  }});
  try {
    write(work.source, 'evidence/unledgered-receipt.json', '{"claim":"private"}\n');
    write(work.source, 'docs/marketing/private-drafts/unledgered-concept.txt', 'private concept\n');
    fs.writeFileSync(work.ledgerFile, JSON.stringify(work.ledger));
    const plan = createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output});
    assert.deepEqual(plan.manifest.files.map(item => item.destination_path), ['native/core.txt', 'shaders/scene.comp']);

    const evidenceRoot = structuredClone(work.ledger);
    evidenceRoot.default_candidate_roots = [...evidenceRoot.default_candidate_roots.filter(root => root !== 'shaders'), 'evidence'];
    rejects(() => validateLedger(evidenceRoot), /owner-declared default candidate root is missing|declared non-candidate root/);

    const privateRoot = structuredClone(work.ledger);
    privateRoot.default_candidate_roots.push('docs/marketing/private-drafts');
    rejects(() => validateLedger(privateRoot), /declared non-candidate root/);

    const admittedEvidence = structuredClone(work.ledger);
    admittedEvidence.records.push(record('evidence/should-not-admit.txt', 'not source\n'));
    rejects(() => validateLedger(admittedEvidence), /admitted record is within declared non-candidate root/);

    const evidenceDestination = structuredClone(work.ledger);
    evidenceDestination.records[0].destination_path = 'evidence/redirected-source.txt';
    rejects(() => validateLedger(evidenceDestination), /admitted record is within declared non-candidate root/);

    const privateDestination = structuredClone(work.ledger);
    privateDestination.records[0].destination_path = 'docs/marketing/private-drafts/redirected-source.txt';
    rejects(() => validateLedger(privateDestination), /admitted record is within declared non-candidate root/);
  } finally { work.cleanup(); }
});

test('rejects contradictory review disposition and an unadmitted generated input', () => {
  const contradiction = fixture();
  try { contradiction.ledger.records[0].disposition = 'exclude-not-shipped'; rejects(() => validateLedger(contradiction.ledger), /contradicts disposition/); } finally { contradiction.cleanup(); }
  const generated = fixture();
  try {
    generated.ledger.records[0] = record('native/core.txt', 'original lattice text\n', {admission_class: 'procedurally-generated-admitted', authorship_class: 'generated-output', creation_method: 'generated', generator: {source_origin_id: 'lw-origin-generator-v1', source_digest: LICENSE_HASH, training_and_reference_inputs: [{input_id: 'unknown', digest: LICENSE_HASH, rights_basis: 'unreviewed', disposition: 'quarantined'}], prompt_or_conditioning: 'bounded fixture', seed_or_nondeterminism: 'seed=1', tool_versions: ['fixture/1'], reproduction: 'fixture procedure', similarity_rejection: 'fixture review', human_promotion: {reviewer: 'release-reviewer', modified_or_approved: 'human-approved', reviewed_at: '2026-08-13'}}});
    rejects(() => validateLedger(generated.ledger), /unadmitted training/);
  } finally { generated.cleanup(); }
});

test('v2 requires a digest-bound direct closure and rejects hostile dependency bindings', () => {
  const work = fixture({files: {'native/core.txt': '#include "dep.txt"\n', 'native/dep.txt': 'owned dependency\n'}});
  try {
    work.ledger.schema = 'latticewake/clean-export-ledger/v2';
    const closure = [{path: 'native/dep.txt', digest: hash('owned dependency\n')}];
    work.ledger.records.find(item => item.source_path === 'native/core.txt').dependency_closure = {entries: closure, digest: hash(canonical(closure))};
    work.ledger.records.find(item => item.source_path === 'native/dep.txt').dependency_closure = {entries: [], digest: hash('[]')};
    fs.writeFileSync(work.ledgerFile, JSON.stringify(work.ledger));
    createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output});
    const duplicate = structuredClone(work.ledger); duplicate.records[0].dependency_closure.entries.push({...closure[0]}); rejects(() => validateLedger(duplicate), /sorted, unique/);
    const tampered = structuredClone(work.ledger); tampered.records[0].dependency_closure.digest = '0'.repeat(64); rejects(() => validateLedger(tampered), /digest mismatch/);
    const swapped = structuredClone(work.ledger); swapped.records[0].dependency_closure.entries[0].path = 'native/core.txt'; swapped.records[0].dependency_closure.digest = hash(canonical(swapped.records[0].dependency_closure.entries)); rejects(() => validateLedger(swapped), /non-self/);
    const outside = structuredClone(work.ledger); outside.records[0].dependency_closure.entries[0].path = 'outside.txt'; outside.records[0].dependency_closure.digest = hash(canonical(outside.records[0].dependency_closure.entries)); fs.writeFileSync(work.ledgerFile, JSON.stringify(outside)); rejects(() => createExportCandidatePlan({sourceRoot: work.source, ledgerFile: work.ledgerFile, outputFile: work.output}), /dependency outside allowed root/);
  } finally { work.cleanup(); }
});
