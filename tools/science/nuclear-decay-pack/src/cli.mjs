#!/usr/bin/env node

import fs from 'node:fs';
import path from 'node:path';

import {canonicalJson, cookSubset, PackError} from './decay-pack.mjs';

function usage() {
  return [
    'Usage:',
    '  node cli.mjs --source FILE --kind ENSDF|NUBASE --legal FILE ...',
    '    --subset-id ID --coverage-scope TEXT --review FILE --parser FILE --output FILE',
    '',
    'Each --source must be followed by one --kind and --legal path before the next --source.',
    'The command is offline: FILE arguments are read locally and no source is fetched.',
  ].join('\n');
}

function fail(message) {
  process.stderr.write(`${message}\n${usage()}\n`);
  process.exitCode = 1;
}

function parseArgs(argv) {
  const sources = [];
  let current = null;
  let subsetId = null;
  let coverageScope = null;
  let reviewPath = null;
  let parserPath = null;
  let outputPath = null;
  for (let index = 0; index < argv.length; ++index) {
    const option = argv[index];
    const next = () => {
      if (index + 1 >= argv.length) throw new Error(`${option} needs a value`);
      return argv[++index];
    };
    if (option === '--source') {
      if (current !== null) sources.push(current);
      current = {path: next()};
    } else if (option === '--kind') {
      if (current === null) throw new Error('--kind needs a preceding --source');
      current.kind = next();
    } else if (option === '--legal') {
      if (current === null) throw new Error('--legal needs a preceding --source');
      current.legalPath = next();
    } else if (option === '--subset-id') subsetId = next();
    else if (option === '--coverage-scope') coverageScope = next();
    else if (option === '--review') reviewPath = next();
    else if (option === '--parser') parserPath = next();
    else if (option === '--output') outputPath = next();
    else throw new Error(`unknown option ${option}`);
  }
  if (current !== null) sources.push(current);
  if (sources.length === 0 || sources.some((source) => !source.kind || !source.legalPath) ||
      !subsetId || !coverageScope || !reviewPath || !parserPath || !outputPath)
    throw new Error('missing required option or incomplete source triplet');
  return {sources, subsetId, coverageScope, reviewPath, parserPath, outputPath};
}

function readJson(filePath) {
  const value = JSON.parse(fs.readFileSync(filePath, 'utf8'));
  if (value === null || typeof value !== 'object' || Array.isArray(value)) throw new Error(`${filePath} must contain an object`);
  return value;
}

try {
  const args = parseArgs(process.argv.slice(2));
  const sourceInputs = args.sources.map((source) => ({
    text: fs.readFileSync(source.path, 'utf8'),
    expectedKind: source.kind,
    legal: readJson(source.legalPath),
  }));
  const result = cookSubset({
    sources: sourceInputs,
    subsetId: args.subsetId,
    coverage: {complete: false, scope: args.coverageScope, excluded: ['fission', 'raw third-party bytes']},
    parserReceipt: readJson(args.parserPath),
    reviewReceipt: readJson(args.reviewPath),
  });
  const outputPath = path.resolve(args.outputPath);
  fs.mkdirSync(path.dirname(outputPath), {recursive: true});
  fs.writeFileSync(outputPath, result.bytes, {flag: 'wx'});
  const receiptPath = `${outputPath}.receipt.json`;
  fs.writeFileSync(receiptPath, Buffer.from(`${canonicalJson(result.receipt)}\n`, 'utf8'), {flag: 'wx'});
  process.stdout.write(`${JSON.stringify({pack_sha256: result.pack.pack_sha256, output_sha256: result.receipt.output_sha256, output: outputPath, receipt: receiptPath})}\n`);
} catch (error) {
  if (error instanceof PackError) fail(`${error.code}: ${error.message}`);
  else fail(error instanceof Error ? error.message : String(error));
}
