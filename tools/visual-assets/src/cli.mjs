#!/usr/bin/env node
import fs from 'node:fs';
import {generateVisualAssetCandidate} from './descriptors.mjs';

const [, , command, catalogPath] = process.argv;
if (command !== 'generate' || catalogPath === undefined || process.argv.length !== 4) {
  throw new Error('usage: cli.mjs generate CATALOG.json');
}
const bytes = fs.readFileSync(catalogPath);
if (bytes.length > 1024 * 1024) throw new Error('catalog exceeds 1 MiB proposal input cap');
process.stdout.write(`${JSON.stringify(generateVisualAssetCandidate(JSON.parse(bytes.toString('utf8'))), null, 2)}\n`);
