import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {
  materializeCleanExport,
  verifyMaterializedCleanExport
} from '../../tools/clean-export/materialize.mjs';
import {canonical} from '../../tools/clean-export/plan.mjs';

const hash = value => crypto.createHash('sha256').update(value).digest('hex');
const write = (root, relative, value, mode = 0o644) => {
  const file = path.join(root, relative);
  fs.mkdirSync(path.dirname(file), {recursive: true});
  fs.writeFileSync(file, value, {mode});
  fs.chmodSync(file, mode);
  return file;
};
function fixture() {
  const parent = fs.mkdtempSync(path.join(os.tmpdir(), 'lw-materialize-'));
  const source = path.join(parent, 'source');
  fs.mkdirSync(source);
  const files = [
    ['native/core.txt', 'canonical source\n', 0o644],
    ['tools/run.mjs', '#!/usr/bin/env node\n', 0o755]
  ];
  for (const [relative, content, mode] of files)
    write(source, relative, content, mode);
  const entries = files.map(([relative, content]) => ({
    origin_id: `lw-origin-${relative.replace(/[^a-z0-9]+/giu, '-').toLowerCase()}`,
    destination_path: relative,
    source_digest: hash(content),
    admission_class: 'independent-owner-authored',
    authorship_class: 'owner-authored',
    bytes: Buffer.byteLength(content),
    required_notices: []
  })).sort((left, right) => left.destination_path.localeCompare(right.destination_path));
  const manifest = {
    schema: 'latticewake/clean-export-candidate-plan/v1',
    requirements: ['CR-001', 'CR-002'],
    candidate_file_count: entries.length,
    candidate_bytes: entries.reduce((sum, entry) => sum + entry.bytes, 0),
    resource_caps: {max_files: 100, max_file_bytes: 1024 * 1024,
      max_total_bytes: 4 * 1024 * 1024},
    files: entries
  };
  const receipt = {
    schema: 'latticewake/clean-export-validation-receipt/v1',
    requirements: ['CR-001', 'CR-002'],
    decision: 'validated',
    schema_sha256: '1'.repeat(64),
    complete_manifest_sha256: '2'.repeat(64),
    validator_source_sha256: '3'.repeat(64),
    forbidden_identity_policy_sha256: '4'.repeat(64),
    deny_hash_set_sha256: '5'.repeat(64),
    output_plan_sha256: hash(canonical(manifest))
  };
  const plan = {schema: 'latticewake/clean-export-validation-output/v1',
    manifest, receipt};
  const planFile = path.join(parent, 'plan.json');
  fs.writeFileSync(planFile, `${canonical(plan)}\n`);
  return {parent, source, plan, planFile, target: path.join(parent, 'export'),
    cleanup: () => fs.rmSync(parent, {recursive: true, force: true})};
}

test('materializes and independently verifies an exact normalized source tree', () => {
  const work = fixture();
  try {
    const receipt = materializeCleanExport({sourceRoot: work.source,
      planFile: work.planFile, targetDirectory: work.target});
    assert.equal(receipt.decision, 'materialized-source-candidate-not-release');
    assert.equal(receipt.materialized_file_count, 2);
    assert.equal(fs.readFileSync(path.join(work.target, 'native/core.txt'), 'utf8'),
      'canonical source\n');
    assert.equal(fs.statSync(path.join(work.target, 'native/core.txt')).mode & 0o777,
      0o644);
    assert.equal(fs.statSync(path.join(work.target, 'tools/run.mjs')).mode & 0o777,
      0o755);
    assert.deepEqual(verifyMaterializedCleanExport({targetDirectory: work.target}),
      receipt);
  } finally { work.cleanup(); }
});

test('rejects stale sources, tampered plans, existing targets, and source nesting atomically', () => {
  for (const variant of ['stale', 'plan', 'existing', 'nested']) {
    const work = fixture();
    try {
      let target = work.target;
      if (variant === 'stale') fs.writeFileSync(path.join(work.source, 'native/core.txt'), 'changed\n');
      if (variant === 'plan') {
        work.plan.manifest.files[0].bytes += 1;
        fs.writeFileSync(work.planFile, `${canonical(work.plan)}\n`);
      }
      if (variant === 'existing') {
        fs.mkdirSync(target);
        fs.writeFileSync(path.join(target, 'sentinel'), 'preserve');
      }
      if (variant === 'nested') target = path.join(work.source, 'export');
      assert.throws(() => materializeCleanExport({sourceRoot: work.source,
        planFile: work.planFile, targetDirectory: target}),
      /changed|bind|does not match|already exists|outside and separate/u);
      if (variant === 'existing')
        assert.equal(fs.readFileSync(path.join(target, 'sentinel'), 'utf8'), 'preserve');
      else assert.equal(fs.existsSync(target), false);
    } finally { work.cleanup(); }
  }
});

test('verification rejects byte, mode, extra-file, symlink, and hardlink changes', () => {
  const mutations = [
    target => fs.writeFileSync(path.join(target, 'native/core.txt'), 'tampered\n'),
    target => fs.chmodSync(path.join(target, 'native/core.txt'), 0o755),
    target => fs.writeFileSync(path.join(target, 'extra.txt'), 'extra\n'),
    target => {
      fs.unlinkSync(path.join(target, 'native/core.txt'));
      fs.symlinkSync('../tools/run.mjs', path.join(target, 'native/core.txt'));
    },
    target => {
      fs.unlinkSync(path.join(target, 'native/core.txt'));
      fs.linkSync(path.join(target, 'tools/run.mjs'),
        path.join(target, 'native/core.txt'));
    }
  ];
  for (const mutate of mutations) {
    const work = fixture();
    try {
      materializeCleanExport({sourceRoot: work.source, planFile: work.planFile,
        targetDirectory: work.target});
      mutate(work.target);
      assert.throws(() => verifyMaterializedCleanExport({targetDirectory: work.target}),
        /mismatch|missing or extra|extra file|symlink|hardlinked/u);
    } finally { work.cleanup(); }
  }
});

test('rejects unsafe or non-candidate destinations before creating output', () => {
  for (const destination of ['../escape.txt', 'evidence/private.txt',
    'CLEAN_EXPORT_RECEIPT.json']) {
    const work = fixture();
    try {
      work.plan.manifest.files[0].destination_path = destination;
      work.plan.manifest.files.sort((left, right) =>
        left.destination_path.localeCompare(right.destination_path));
      work.plan.receipt.output_plan_sha256 = hash(canonical(work.plan.manifest));
      fs.writeFileSync(work.planFile, `${canonical(work.plan)}\n`);
      assert.throws(() => materializeCleanExport({sourceRoot: work.source,
        planFile: work.planFile, targetDirectory: work.target}),
        /safe|outside the source allowlist/u);
      assert.equal(fs.existsSync(work.target), false);
    } finally { work.cleanup(); }
  }
});
