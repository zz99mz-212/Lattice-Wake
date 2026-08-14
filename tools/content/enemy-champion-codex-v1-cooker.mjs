import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {canonicalJson, sha256, validateCodex} from './enemy-champion-codex-v1-validator.mjs';

export function cookEnemyChampionCodex({catalog, localization}) {
  const counts = validateCodex(catalog, localization);
  const canonicalCatalog = canonicalJson(catalog);
  const canonicalLocalization = canonicalJson(localization);
  const output = JSON.stringify({format: 'latticewake/enemy-champion-codex-cooked/v1', runtime_authority: false, catalog: JSON.parse(canonicalCatalog), localization: JSON.parse(canonicalLocalization)});
  return {bytes: Buffer.from(output, 'utf8'), receipt: {format: 'latticewake/enemy-champion-codex-receipt/v1', runtime_authority: false, proposal_only: true, counts, canonical_catalog_sha256: sha256(canonicalCatalog), canonical_localization_sha256: sha256(canonicalLocalization), cooked_sha256: sha256(output)}};
}

function main(argv) {
  if (argv.length !== 5) throw new Error('usage: node enemy-champion-codex-v1-cooker.mjs <catalog.json> <localization.json> <output.json> <receipt.json>');
  const [catalogPath, localizationPath, outputPath, receiptPath] = argv.slice(1);
  const catalog = JSON.parse(fs.readFileSync(catalogPath, 'utf8')); const localization = JSON.parse(fs.readFileSync(localizationPath, 'utf8'));
  const result = cookEnemyChampionCodex({catalog, localization});
  fs.mkdirSync(path.dirname(outputPath), {recursive: true}); fs.writeFileSync(outputPath, result.bytes); fs.writeFileSync(receiptPath, `${canonicalJson(result.receipt)}\n`);
}

if (process.argv[1] === fileURLToPath(import.meta.url)) main(process.argv.slice(1));
