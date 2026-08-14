import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {fileURLToPath} from 'node:url';

import {
  PackError,
  cookSubset,
  parseLexicalSource,
  sha256Hex,
  sha256Json,
} from '../../../tools/science/nuclear-decay-pack/src/decay-pack.mjs';
import * as decayPack from '../../../tools/science/nuclear-decay-pack/src/decay-pack.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../..');
const fixturePath = path.join(root, 'tests/physics/nuclear/fixtures/ensdf_subset.lex');
const ensdfText = fs.readFileSync(fixturePath, 'utf8');

// Receipts are test-authored data, not authority constructors. Keeping these
// helpers in the fixture test ensures the production module exposes only
// verification and cooking operations; a caller cannot mint admission power
// by importing a receipt factory.
const legal = (sourceId, decision = 'proposal-only') => {
  const core = {
    schema: 'latticewake/nuclear-decay-pack/v1/legal-receipt/v1',
    source_id: sourceId,
    decision,
    terms_url: `urn:latticewake:test-terms:${sourceId}`,
    attribution: 'Test-authored lexical fixture; not an upstream nuclear-data file',
    reviewer: 'nuclear-pack-test',
  };
  return {...core, sha256: sha256Json(core)};
};

const parser = () => {
  const core = {
    schema: 'latticewake/nuclear-decay-pack/v1/parser-receipt/v1',
    parser_id: 'nuclear-pack-test-parser',
    parser_version: 'test-1',
    grammar: 'NDECAY-LEXICAL-V1',
    parser_sha256: sha256Hex('test-authored-parser'),
  };
  return {...core, receipt_sha256: sha256Json(core)};
};

const review = (conflictResolutions = [], decision = 'proposal') => {
  const core = {
    schema: 'latticewake/nuclear-decay-pack/v1/review-receipt/v1',
    reviewer: 'nuclear-pack-test',
    decision,
    coverage_complete: false,
    scope: 'partial-synthetic-fixture',
    conflict_resolutions: [...conflictResolutions].sort((left, right) =>
      JSON.stringify(left).localeCompare(JSON.stringify(right))),
  };
  return {...core, sha256: sha256Json(core)};
};

const options = (text = ensdfText, legalReceipt = legal('ensdf-synthetic'), reviewReceipt = review()) => ({
  sources: [{text, expectedKind: 'ENSDF', legal: legalReceipt}],
  subsetId: 'd4-decay-core-2026-r0',
  coverage: {
    complete: false,
    scope: 'test-authored D4 subset candidates',
    excluded: ['fission', 'unresolved source conflicts', 'raw third-party bytes'],
  },
  parserReceipt: parser(),
  reviewReceipt,
});

function expectCode(callback, code) {
  assert.throws(callback, (error) => error instanceof PackError && error.code === code);
}

test('synthetic ENSDF subset cooks deterministically with canonical SHA-256 receipts', () => {
  const first = cookSubset(options());
  const second = cookSubset(options());
  assert.equal(first.pack.coverage.complete, false);
  assert.equal(first.pack.admission.status, 'proposal-only');
  assert.equal(first.pack.admission.trusted_external_review, false);
  assert.equal(first.pack.admission.unresolved_conflicts, 0);
  assert.equal(first.pack.admission.reason, 'no private trusted external review capability was supplied');
  assert.equal(first.pack.records[0].provenance.rights_decision, 0);
  assert.equal(first.pack.records.length, 6);
  assert.equal(first.pack.conflicts.length, 0);
  assert.equal(first.pack.pack_sha256, second.pack.pack_sha256);
  assert.ok(first.bytes.equals(second.bytes), 'canonical output must not depend on process order');
  assert.equal(first.receipt.output_sha256, sha256Hex(first.bytes));
  assert.match(first.pack.sources[0].source_sha256, /^[0-9a-f]{64}$/u);
  assert.match(first.pack.parser_receipt.parser_sha256, /^[0-9a-f]{64}$/u);
  assert.match(first.pack.review_receipt.sha256, /^[0-9a-f]{64}$/u);
});

test('state identity and asymmetric lifetime uncertainty survive cooking', () => {
  const result = cookSubset(options());
  const c14 = result.pack.records.find((record) => record.id === 'c14.g');
  const tc99m = result.pack.records.find((record) => record.id === 'tc99m');
  assert.equal(c14.state_key.source_lexical, 'C14-GROUND-ENSDF');
  assert.equal(c14.state_key.excitation_kind, 'Ground');
  assert.notEqual(c14.half_life_uncertainty.whole_seconds, '0');
  assert.notEqual(c14.lifetime.lower_uncertainty.whole_seconds,
    c14.lifetime.upper_uncertainty.whole_seconds,
    'source asymmetry must not be silently symmetrized');
  assert.equal(tc99m.state_key.excitation_kind, 'Metastable');
  assert.equal(tc99m.state_key.metastable_ordinal, 1);
  assert.equal(tc99m.lifetime.source_kind, 'HalfLife');
});

test('normalized branch probability is separate from relative emission intensity', () => {
  const result = cookSubset(options());
  const c14 = result.pack.records.find((record) => record.id === 'c14.g');
  const mode = c14.modes[0];
  assert.equal(mode.branch_measure, 'NormalizedProbability');
  assert.equal(mode.branch_nano, 1_000_000_000);
  assert.equal(mode.relative_intensity_nano, 0);
  assert.equal(mode.emissions[0].relative_intensity_nano, 1_000_000_000);
  assert.notEqual(mode.branch_normalization_sha256, null);
});

test('relative mode branches require a normalization receipt and remain distinct', () => {
  const text = ensdfText
    .replace('|branch=100%|branch_measure=PROBABILITY|daughter=n14.g|Q=1000EV',
      '|branch=60%|branch_measure=PROBABILITY|daughter=n14.g|Q=1000EV')
    .replace(/\nEMISSION\|record=c14\.g\|mode=1/u, '\nMODE|record=c14.g|id=2|kind=BETA_MINUS|branch=40%|branch_measure=RELATIVE_INTENSITY|normalization=synthetic-branch-review|daughter=n14.g|Q=900EV|residual=0EV\nEMISSION|record=c14.g|mode=2|kind=ELECTRON|charge=-1|nucleons=0|energy=900EV|intensity=10%|spectrum_id=1004|spectrum_version=1|spectrum_sha256=dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd\nEMISSION|record=c14.g|mode=1');
  const result = cookSubset(options(text));
  const modes = result.pack.records.find((record) => record.id === 'c14.g').modes;
  assert.deepEqual(modes.map((mode) => mode.branch_nano), [600_000_000, 400_000_000]);
  assert.equal(modes[1].branch_measure, 'RelativeEmissionIntensity');
  assert.notEqual(modes[1].branch_normalization_receipt_id, null);
  assert.equal(modes[1].relative_intensity_nano, 0);
  assert.equal(modes[1].emissions[0].relative_intensity_nano, 100_000_000);
});

test('width-derived lifetime carries a pinned derivation receipt', () => {
  const widthRecord = [
    'RECORD|id=width.x|Z=43|A=99|STATE=EXCITED|META=0|EVIDENCE=EVALUATED|STATUS=UNSTABLE|LIFETIME_SOURCE=WIDTH|WIDTH=2EV|WIDTH_UNCERTAINTY=+0.1EV-0.1EV|WIDTH_UNIT_RECEIPT=codata-2022-hbar-nev-as|WIDTH_DERIVATION_RECEIPT=H=hbar*ln2/Gamma|LIFETIME_OPERATOR=APPROXIMATE|SPIN=1/2|PARITY=+|ION=0|EXCITATION=10KEV|EXCITATION_UNCERTAINTY=1KEV|LEXICAL=WIDTH-EXCITED-TEST',
    'MODE|record=width.x|id=1|kind=IT|branch=100%|branch_measure=PROBABILITY|daughter=tc99.g|Q=100EV|residual=0EV',
    'EMISSION|record=width.x|mode=1|kind=PHOTON|charge=0|nucleons=0|energy=100EV|intensity=100%|spectrum_id=1005|spectrum_version=1|spectrum_sha256=eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee',
  ].join('\n');
  const result = cookSubset(options(`${ensdfText.trim()}\n${widthRecord}\n`));
  const width = result.pack.records.find((record) => record.id === 'width.x');
  assert.equal(width.lifetime.source_kind, 'WidthDerived');
  assert.equal(width.lifetime.width_receipt.rounding_mode, 'Floor');
  assert.notEqual(width.lifetime.lower_uncertainty.attoseconds, '0');
  assert.notEqual(width.lifetime.upper_uncertainty.attoseconds, '0');
  assert.equal(width.lifetime.width_receipt.ln2_q63, '6393154322601327829');
  assert.match(width.lifetime.width_receipt.derivation_sha256, /^[0-9a-f]{64}$/u);
});

test('daughter closure, conservation, and fission admission fail closed', () => {
  expectCode(() => cookSubset(options(ensdfText.replace('daughter=n14.g', 'daughter=missing.g'))), 'UNKNOWN_DAUGHTER');
  expectCode(() => cookSubset(options(ensdfText.replace('kind=BETA_MINUS|branch=100%', 'kind=SPONTANEOUS_FISSION|branch=100%').replace('daughter=n14.g', 'daughter=-'))), 'FISSION_DISTRIBUTION_NOT_ADMITTED');
  expectCode(() => cookSubset(options(ensdfText.replace('|energy=1000EV|intensity=100%', '|energy=999EV|intensity=100%'))), 'ENERGY_CONSERVATION_VIOLATION');
});

test('source conflicts are retained, never averaged, and block runtime admission until resolved', () => {
  const nubaseText = ensdfText
    .replace('kind=ENSDF|source_id=ensdf-synthetic|version=20260814|label=ENSDF-SYNTHETIC-2026-08-14',
      'kind=NUBASE|source_id=nubase-synthetic|version=2020|label=NUBASE2020-SYNTHETIC')
    .replace('HALF_LIFE=5730Y', 'HALF_LIFE=5700Y');
  const unresolved = options();
  unresolved.sources.push({text: nubaseText, expectedKind: 'NUBASE', legal: legal('nubase-synthetic')});
  const unresolvedResult = cookSubset(unresolved);
  assert.equal(unresolvedResult.pack.admission.status, 'proposal-only');
  assert.equal(unresolvedResult.pack.admission.unresolved_conflicts, 1);
  assert.equal(unresolvedResult.pack.conflicts.length, 1);
  assert.equal(unresolvedResult.pack.conflicts[0].resolution, null);
  assert.deepEqual(unresolvedResult.pack.conflicts[0].opinions.map((opinion) => opinion.source), ['ensdf-synthetic', 'nubase-synthetic']);
  assert.notEqual(unresolvedResult.pack.conflicts[0].values['ensdf-synthetic'], unresolvedResult.pack.conflicts[0].values['nubase-synthetic']);

  const resolved = options(ensdfText, legal('ensdf-synthetic'), review([
    {record_id: 'c14.g', field: 'lifetime', source_id: 'ensdf-synthetic'},
  ]));
  resolved.sources.push({text: nubaseText, expectedKind: 'NUBASE', legal: legal('nubase-synthetic')});
  const result = cookSubset(resolved);
  assert.equal(result.pack.conflicts.length, 1);
  assert.equal(result.pack.conflicts[0].record_id, 'c14.g');
  assert.equal(result.pack.conflicts[0].resolution, 'ensdf-synthetic');
  assert.deepEqual(result.pack.conflicts[0].opinions.map((opinion) => opinion.source), ['ensdf-synthetic', 'nubase-synthetic']);
  assert.equal(result.pack.admission.status, 'proposal-only');
  assert.equal(result.pack.admission.unresolved_conflicts, 0);
  assert.notEqual(result.pack.conflicts[0].values['ensdf-synthetic'], result.pack.conflicts[0].values['nubase-synthetic']);
  assert.equal(result.pack.records.find((record) => record.id === 'c14.g').half_life.whole_seconds, '180821185980');
});

test('source-authored conflict annotations remain in the cooked receipt', () => {
  const annotated = `${ensdfText.trim()}\nCONFLICT|record=c14.g|field=half_life|source=unverified|value=ambiguous\n`;
  const result = cookSubset(options(annotated));
  assert.equal(result.pack.conflicts.length, 1);
  assert.equal(result.pack.conflicts[0].record_id, 'c14.g');
  assert.equal(result.pack.conflicts[0].resolution, null);
  assert.equal(result.pack.conflicts[0].opinions[0].source, 'unverified');
  assert.equal(result.pack.conflicts[0].opinions[0].value, 'ambiguous');
  assert.match(result.pack.conflicts[0].opinions[0].lexical, /^CONFLICT\|/u);
  assert.equal(result.pack.conflicts[0].values['ensdf-synthetic'], 'ambiguous');
  assert.equal(result.pack.admission.status, 'proposal-only');
  assert.equal(result.pack.admission.unresolved_conflicts, 1);
});

test('approved receipts and forged capability objects cannot self-authorize admission', () => {
  assert.equal(typeof decayPack.makeLegalReceipt, 'undefined');
  assert.equal(typeof decayPack.makeParserReceipt, 'undefined');
  assert.equal(typeof decayPack.makeReviewReceipt, 'undefined');
  assert.equal(typeof decayPack.makeTestParserReceipt, 'undefined');

  const approvedLegal = legal('ensdf-synthetic', 'approved-bundled');
  const approvedReview = review([], 'approved');
  const fakeCapability = {trusted_external_review: true};
  expectCode(() => cookSubset({...options(ensdfText, approvedLegal, review()), trustedAdmission: fakeCapability}), 'UNTRUSTED_LEGAL_RECEIPT');
  expectCode(() => cookSubset({...options(ensdfText, legal('ensdf-synthetic'), approvedReview), trustedAdmission: fakeCapability}), 'UNTRUSTED_REVIEW_RECEIPT');

  const proposal = cookSubset(options());
  assert.equal(proposal.pack.admission.status, 'proposal-only');
  assert.equal(proposal.pack.proposal_only, undefined);
});

test('legal, parser, digest, and completeness gates are fail-closed', () => {
  const pending = legal('ensdf-synthetic', 'pending');
  expectCode(() => cookSubset(options(ensdfText, pending)), 'LEGAL_DECISION_NOT_APPROVED');

  const forgedLegal = {...legal('ensdf-synthetic'), sha256: '0'.repeat(64)};
  expectCode(() => cookSubset(options(ensdfText, forgedLegal)), 'FORGED_LEGAL_RECEIPT');

  const forgedParser = parser();
  forgedParser.parser_sha256 = 'f'.repeat(64);
  expectCode(() => cookSubset({...options(), parserReceipt: forgedParser}), 'FORGED_PARSER_RECEIPT');

  expectCode(() => cookSubset({...options(), coverage: {complete: true, scope: 'false claim', excluded: []}}), 'INCOMPLETE_COVERAGE_REQUIRED');
  expectCode(() => cookSubset({...options(), sources: [{text: ensdfText, legal: legal('ensdf-synthetic'), declaredSha256: '0'.repeat(64)}]}), 'SOURCE_DIGEST_MISMATCH');
  expectCode(() => cookSubset(options(ensdfText.replace('EVIDENCE=EVALUATED', 'EVIDENCE=ESTIMATED'))), 'NON_EVALUATED_RUNTIME_RECORD');
});

test('lexical parser rejects unknown fields and unsupported source kinds', () => {
  expectCode(() => parseLexicalSource(ensdfText.replace('LEXICAL=C14-GROUND-ENSDF', 'FUTURE_FIELD=ignored|LEXICAL=C14-GROUND-ENSDF')), 'UNKNOWN_LEXICAL_FIELD');
  expectCode(() => parseLexicalSource(ensdfText.replace('kind=ENSDF', 'kind=ENDF'), {expectedKind: 'ENSDF'}), 'UNKNOWN_SOURCE_KIND');
});

test('offline CLI emits an immutable pack and receipt without network inputs', async () => {
  const directory = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'latticewake-nuclear-pack-'));
  try {
    const legalReceipt = legal('ensdf-synthetic');
    const reviewReceipt = review();
    const parserReceipt = parser();
    const sourcePath = path.join(directory, 'synthetic.lex');
    const legalPath = path.join(directory, 'legal.json');
    const reviewPath = path.join(directory, 'review.json');
    const parserPath = path.join(directory, 'parser.json');
    const outputPath = path.join(directory, 'pack.json');
    await fs.promises.writeFile(sourcePath, ensdfText);
    await fs.promises.writeFile(legalPath, JSON.stringify(legalReceipt));
    await fs.promises.writeFile(reviewPath, JSON.stringify(reviewReceipt));
    await fs.promises.writeFile(parserPath, JSON.stringify(parserReceipt));
    const cliPath = path.join(root, 'tools/science/nuclear-decay-pack/src/cli.mjs');
    const result = spawnSync(process.execPath, [cliPath, '--source', sourcePath, '--kind', 'ENSDF', '--legal', legalPath,
      '--subset-id', 'd4-decay-core-2026-r0', '--coverage-scope', 'synthetic fixture', '--review', reviewPath,
      '--parser', parserPath, '--output', outputPath], {cwd: root, encoding: 'utf8'});
    assert.equal(result.status, 0, result.stderr);
    const summary = JSON.parse(result.stdout);
    assert.equal(summary.output, outputPath);
    assert.match(summary.pack_sha256, /^[0-9a-f]{64}$/u);
    assert.ok(fs.existsSync(outputPath));
    assert.ok(fs.existsSync(`${outputPath}.receipt.json`));
    const repeat = spawnSync(process.execPath, [cliPath, '--source', sourcePath, '--kind', 'ENSDF', '--legal', legalPath,
      '--subset-id', 'd4-decay-core-2026-r0', '--coverage-scope', 'synthetic fixture', '--review', reviewPath,
      '--parser', parserPath, '--output', outputPath], {cwd: root, encoding: 'utf8'});
    assert.equal(repeat.status, 1);
    assert.match(repeat.stderr, /EEXIST|already exists/u);
  } finally {
    await fs.promises.rm(directory, {recursive: true, force: true});
  }
});
