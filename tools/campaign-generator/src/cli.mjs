#!/usr/bin/env node
import fs from 'node:fs';
import {parseJsonStrict} from '../../content-cooker/src/strict-json.mjs';
import {generateCampaign, reviewForCatalogIntegration, streamCandidate} from './generator.mjs';
import {buildQualityDiversityArchive, generateContentProposal, reviewContentProposal, streamContentProposal} from './content-factory.mjs';

const MAX_INPUT_BYTES = 1024 * 1024;

function readJson(path) {
  const bytes = fs.readFileSync(path);
  if (bytes.length > MAX_INPUT_BYTES) throw new Error(`input ${path} exceeds ${MAX_INPUT_BYTES} bytes`);
  return parseJsonStrict(bytes, {maxBytes: MAX_INPUT_BYTES});
}

function usage() {
  throw new Error('usage: cli.mjs generate REQUEST.json [--ndjson] | review REQUEST.json CANDIDATE.json REVIEW.json | foundry-generate REQUEST.json [--ndjson] | foundry-review REQUEST.json PROPOSAL.json REVIEW.json | foundry-archive REQUEST.json PROPOSALS.json');
}

const [, , command, ...args] = process.argv;
if (command === 'generate') {
  if (args.length < 1 || args.length > 2) usage();
  const request = readJson(args[0]);
  const candidate = generateCampaign(request);
  if (args[1] === '--ndjson') {
    for (const chunk of streamCandidate(candidate, request.budgets.max_stream_chunk_nodes)) process.stdout.write(`${JSON.stringify(chunk)}\n`);
  } else if (args[1] === undefined) {
    process.stdout.write(`${JSON.stringify(candidate, null, 2)}\n`);
  } else usage();
} else if (command === 'review') {
  if (args.length !== 3) usage();
  const [request, candidate, review] = args.map(readJson);
  const result = reviewForCatalogIntegration(candidate, request, review);
  process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
  if (!result.eligible) process.exitCode = 2;
} else if (command === 'foundry-generate') {
  if (args.length < 1 || args.length > 2) usage();
  const request = readJson(args[0]);
  const proposal = generateContentProposal(request);
  if (args[1] === '--ndjson') {
    for (const chunk of streamContentProposal(proposal, request.budgets?.max_stream_chunk_nodes ?? 8)) process.stdout.write(`${JSON.stringify(chunk)}\n`);
  } else if (args[1] === undefined) {
    process.stdout.write(`${JSON.stringify(proposal, null, 2)}\n`);
  } else usage();
} else if (command === 'foundry-review') {
  if (args.length !== 3) usage();
  const [request, proposal, review] = args.map(readJson);
  const result = reviewContentProposal(proposal, request, review);
  process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
  if (!result.eligible) process.exitCode = 2;
} else if (command === 'foundry-archive') {
  if (args.length !== 2) usage();
  const [request, proposals] = args.map(readJson);
  if (!Array.isArray(proposals)) throw new Error('PROPOSALS.json must contain an array');
  process.stdout.write(`${JSON.stringify(buildQualityDiversityArchive(proposals, request), null, 2)}\n`);
} else usage();
