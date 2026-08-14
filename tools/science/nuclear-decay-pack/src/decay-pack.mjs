import {createHash} from 'node:crypto';

/**
 * Offline, deliberately small nuclear-data cooker.
 *
 * The line format accepted here is a test-authored lexical envelope, not a
 * claim to parse an entire upstream ENSDF or NUBASE distribution.  A future
 * source adapter may translate a pinned upstream file into this envelope.
 * Keeping that boundary explicit prevents a web response, a display name, or
 * an unreviewed database from becoming runtime authority.
 */

export const PACK_SCHEMA = 'latticewake/nuclear-decay-pack/v1';
export const FORMAT_NAME = 'NDECAY-LEXICAL-V1';
export const CONTRACT_VERSION = 1;
export const BRANCH_SCALE = 1_000_000_000n;
export const LN2_Q63 = 6_393_154_322_601_327_829n;
export const Q63_SCALE = 1n << 63n;

// 2022 CODATA hbar expressed in neV-attoseconds, pinned as an integer by the
// width receipt. The integer is deliberately accompanied by a unit receipt;
// it is not an unqualified claim about the full CODATA compilation.
export const PLANCK_HBAR_NEV_AS = 658_211_956_951n;
export const MAX_RECORDS = 256;
export const MAX_DAUGHTERS = 2;
export const MAX_EMISSIONS = 8;
export const MAX_SOURCE_LEXICAL = 64;

const EXCITATION_OPERATORS = new Set(['EXACT', 'LT', 'GT', 'LE', 'GE', 'AP', 'CA', 'SY', 'UNKNOWN']);
const APPROVED_LEGAL_DECISIONS = new Set(['approved-derived-only', 'approved-bundled']);
const SOURCE_KINDS = new Set(['ENSDF', 'NUBASE']);
// The WeakSet is deliberately private. No exported constructor or JSON field
// can mint the capability required for runtime admission. Until a trusted
// review bridge is added inside this module, every externally callable path is
// proposal-only by construction.
const TRUSTED_ADMISSION_CAPABILITIES = new WeakSet();

function isTrustedAdmissionCapability(value) {
  return value !== null
    && (typeof value === 'object' || typeof value === 'function')
    && TRUSTED_ADMISSION_CAPABILITIES.has(value);
}
const RECORD_FIELDS = new Set([
  'id', 'Z', 'A', 'STATE', 'META', 'EVIDENCE', 'STATUS', 'LIFETIME_SOURCE',
  'HALF_LIFE', 'HALF_LIFE_UNCERTAINTY', 'LIFETIME_OPERATOR', 'WIDTH',
  'WIDTH_UNCERTAINTY', 'WIDTH_UNIT_RECEIPT', 'WIDTH_DERIVATION_RECEIPT',
  'SPIN', 'PARITY', 'ION', 'EXCITATION', 'EXCITATION_UNCERTAINTY',
  'EXCITATION_OPERATOR', 'LEXICAL',
]);
const MODE_FIELDS = new Set([
  'record', 'id', 'kind', 'branch', 'branch_measure', 'normalization',
  'daughter', 'Q', 'residual', 'intensity',
]);
const EMISSION_FIELDS = new Set([
  'record', 'mode', 'kind', 'charge', 'nucleons', 'energy', 'intensity',
  'spectrum_id', 'spectrum_version', 'spectrum_sha256',
]);
const FORMAT_FIELDS = new Set(['name', 'version']);
const SOURCE_FIELDS = new Set(['kind', 'source_id', 'version', 'label']);
const CONFLICT_FIELDS = new Set(['record', 'field', 'source', 'value']);

const STABILITY = Object.freeze({
  STABLE: 'Stable',
  UNSTABLE: 'Unstable',
  METASTABLE: 'Metastable',
  UNKNOWN: 'Unknown',
});

const EVIDENCE = Object.freeze({
  EVALUATED: 'Evaluated',
  ESTIMATED: 'Estimated',
  BOUNDED: 'Bounded',
  UNKNOWN: 'Unknown',
});

const EXCITATION = Object.freeze({
  GROUND: 'Ground',
  METASTABLE: 'Metastable',
  EXCITED: 'Excited',
  UNKNOWN: 'Unknown',
});

const LIFETIME_OPERATOR = Object.freeze({
  EXACT: 'Exact',
  APPROXIMATE: 'Approximate',
  LOWER_BOUND: 'LowerBound',
  UPPER_BOUND: 'UpperBound',
  INTERVAL: 'Interval',
  UNKNOWN: 'Unknown',
});

const LIFETIME_SOURCE = Object.freeze({
  HALF_LIFE: 'HalfLife',
  WIDTH: 'WidthDerived',
  UNKNOWN: 'Unknown',
});

const BRANCH_MEASURE = Object.freeze({
  PROBABILITY: 'NormalizedProbability',
  RELATIVE: 'RelativeEmissionIntensity',
});

const MODE_KIND = Object.freeze({
  ALPHA: 'Alpha',
  BETA_MINUS: 'BetaMinus',
  BETA_PLUS: 'BetaPlus',
  ELECTRON_CAPTURE: 'ElectronCapture',
  ISOMERIC_TRANSITION: 'IsomericTransition',
  SPONTANEOUS_FISSION: 'SpontaneousFission',
  NEUTRON_EMISSION: 'NeutronEmission',
  PROTON_EMISSION: 'ProtonEmission',
  CLUSTER_EMISSION: 'ClusterEmission',
  UNKNOWN: 'Unknown',
});

const EMISSION_KIND = Object.freeze({
  PHOTON: 'Photon',
  ELECTRON: 'Electron',
  POSITRON: 'Positron',
  NEUTRINO: 'Neutrino',
  ANTINEUTRINO: 'Antineutrino',
  NEUTRON: 'Neutron',
  PROTON: 'Proton',
  ALPHA: 'Alpha',
  RECOIL: 'Recoil',
  UNKNOWN: 'Unknown',
});

const MODE_KIND_BY_TOKEN = Object.freeze({
  ALPHA: MODE_KIND.ALPHA,
  BETA_MINUS: MODE_KIND.BETA_MINUS,
  BETAMINUS: MODE_KIND.BETA_MINUS,
  BETA_PLUS: MODE_KIND.BETA_PLUS,
  BETAPLUS: MODE_KIND.BETA_PLUS,
  ELECTRON_CAPTURE: MODE_KIND.ELECTRON_CAPTURE,
  EC: MODE_KIND.ELECTRON_CAPTURE,
  ISOMERIC_TRANSITION: MODE_KIND.ISOMERIC_TRANSITION,
  IT: MODE_KIND.ISOMERIC_TRANSITION,
  SPONTANEOUS_FISSION: MODE_KIND.SPONTANEOUS_FISSION,
  SF: MODE_KIND.SPONTANEOUS_FISSION,
  NEUTRON_EMISSION: MODE_KIND.NEUTRON_EMISSION,
  NEUTRON: MODE_KIND.NEUTRON_EMISSION,
  PROTON_EMISSION: MODE_KIND.PROTON_EMISSION,
  PROTON: MODE_KIND.PROTON_EMISSION,
  CLUSTER_EMISSION: MODE_KIND.CLUSTER_EMISSION,
  UNKNOWN: MODE_KIND.UNKNOWN,
});

const EMISSION_KIND_BY_TOKEN = Object.freeze({
  PHOTON: EMISSION_KIND.PHOTON,
  GAMMA: EMISSION_KIND.PHOTON,
  ELECTRON: EMISSION_KIND.ELECTRON,
  POSITRON: EMISSION_KIND.POSITRON,
  NEUTRINO: EMISSION_KIND.NEUTRINO,
  ANTINEUTRINO: EMISSION_KIND.ANTINEUTRINO,
  NEUTRON: EMISSION_KIND.NEUTRON,
  PROTON: EMISSION_KIND.PROTON,
  ALPHA: EMISSION_KIND.ALPHA,
  RECOIL: EMISSION_KIND.RECOIL,
  UNKNOWN: EMISSION_KIND.UNKNOWN,
});

const UNIT_TO_ATTOSECONDS = Object.freeze({
  AS: 1n,
  FS: 1_000n,
  PS: 1_000_000n,
  NS: 1_000_000_000n,
  US: 1_000_000_000_000n,
  MS: 1_000_000_000_000_000n,
  S: 1_000_000_000_000_000_000n,
  M: 60n * 1_000_000_000_000_000_000n,
  H: 3_600n * 1_000_000_000_000_000_000n,
  D: 86_400n * 1_000_000_000_000_000_000n,
  Y: 31_556_926n * 1_000_000_000_000_000_000n,
});

const UNIT_TO_NEV = Object.freeze({
  EV: {numerator: 1_000_000_000n, denominator: 1n},
  KEV: {numerator: 1_000_000_000_000n, denominator: 1n},
  MEV: {numerator: 1_000_000_000_000_000n, denominator: 1n},
  NEV: {numerator: 1n, denominator: 1n},
});

export class PackError extends Error {
  constructor(code, message, details = undefined) {
    super(`${code}: ${message}`);
    this.name = 'PackError';
    this.code = code;
    this.details = details;
  }
}

function fail(code, message, details = undefined) {
  throw new PackError(code, message, details);
}

function ensure(condition, code, message, details = undefined) {
  if (!condition) fail(code, message, details);
}

function isPlainObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function canonicalize(value) {
  if (typeof value === 'bigint') return value.toString(10);
  if (value === null || typeof value === 'string' || typeof value === 'boolean') return value;
  if (typeof value === 'number') {
    ensure(Number.isFinite(value), 'NON_CANONICAL_VALUE', 'non-finite number cannot be canonicalized');
    return value;
  }
  if (Array.isArray(value)) return value.map(canonicalize);
  ensure(isPlainObject(value), 'NON_CANONICAL_VALUE', 'unsupported value in canonical JSON');
  return Object.fromEntries(Object.keys(value).sort().map((key) => [key, canonicalize(value[key])]));
}

export function canonicalJson(value) {
  return JSON.stringify(canonicalize(value));
}

export function sha256Hex(value) {
  const bytes = Buffer.isBuffer(value) ? value : Buffer.from(String(value), 'utf8');
  return createHash('sha256').update(bytes).digest('hex');
}

export function sha256Json(value) {
  return sha256Hex(canonicalJson(value));
}

function requireHex(value, where) {
  ensure(typeof value === 'string' && /^[0-9a-f]{64}$/u.test(value), 'INVALID_DIGEST', `${where} must be a SHA-256 hex digest`);
}

function requireId(value, where) {
  ensure(typeof value === 'string' && /^[a-z][a-z0-9]*(?:[._-][a-z0-9]+)*$/u.test(value), 'INVALID_ID', `${where} is not a bounded stable ID`);
}

function decimalRational(value, where) {
  ensure(typeof value === 'string' && /^\d+(?:\.\d+)?(?:[eE][+-]?\d+)?$/u.test(value), 'INVALID_NUMBER', `${where} is not a non-negative decimal`);
  const match = value.match(/^(\d+)(?:\.(\d+))?(?:[eE]([+-]?\d+))?$/u);
  const integer = match[1];
  const fraction = match[2] ?? '';
  const exponent = Number(match[3] ?? 0);
  ensure(Number.isSafeInteger(exponent) && Math.abs(exponent) <= 18, 'INVALID_NUMBER', `${where} exponent is outside the exact bounded range`);
  let numerator = BigInt(`${integer}${fraction}`);
  let denominator = 10n ** BigInt(fraction.length);
  if (exponent > 0) numerator *= 10n ** BigInt(exponent);
  if (exponent < 0) denominator *= 10n ** BigInt(-exponent);
  return reduceRational({numerator, denominator});
}

function reduceRational({numerator, denominator}) {
  ensure(denominator > 0n, 'INVALID_NUMBER', 'rational denominator must be positive');
  const gcd = (left, right) => {
    let a = left < 0n ? -left : left;
    let b = right < 0n ? -right : right;
    while (b !== 0n) [a, b] = [b, a % b];
    return a === 0n ? 1n : a;
  };
  const divisor = gcd(numerator, denominator);
  return {numerator: numerator / divisor, denominator: denominator / divisor};
}

function rationalEqual(left, right) {
  return left.numerator * right.denominator === right.numerator * left.denominator;
}

function rationalAdd(left, right) {
  return reduceRational({
    numerator: left.numerator * right.denominator + right.numerator * left.denominator,
    denominator: left.denominator * right.denominator,
  });
}

function rationalToInteger(rational, where) {
  ensure(rational.numerator % rational.denominator === 0n, 'INEXACT_UNIT_CONVERSION', `${where} cannot be represented exactly in the canonical unit`);
  return rational.numerator / rational.denominator;
}

function parseQuantity(value, units, where) {
  ensure(typeof value === 'string', 'INVALID_QUANTITY', `${where} is missing`);
  const match = value.match(/^(\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)([A-Za-z]+)$/u);
  ensure(match !== null, 'INVALID_QUANTITY', `${where} must be number+unit`);
  const unit = match[2].toUpperCase();
  ensure(Object.hasOwn(units, unit), 'UNKNOWN_UNIT', `${where} uses unsupported unit ${unit}`);
  const numeric = decimalRational(match[1], where);
  return {unit, numeric, raw: value};
}

function quantityToAttoseconds(value, where) {
  const quantity = parseQuantity(value, UNIT_TO_ATTOSECONDS, where);
  return rationalToInteger({
    numerator: quantity.numeric.numerator * UNIT_TO_ATTOSECONDS[quantity.unit],
    denominator: quantity.numeric.denominator,
  }, where);
}

function durationFromAttoseconds(attoseconds) {
  ensure(attoseconds >= 0n, 'INVALID_DURATION', 'duration must be non-negative');
  return {
    whole_seconds: (attoseconds / 1_000_000_000_000_000_000n).toString(10),
    attoseconds: (attoseconds % 1_000_000_000_000_000_000n).toString(10),
  };
}

function parseEnergy(value, where) {
  const parsed = parseQuantity(value, UNIT_TO_NEV, where);
  const conversion = UNIT_TO_NEV[parsed.unit];
  return rationalToInteger({
    numerator: parsed.numeric.numerator * conversion.numerator,
    denominator: parsed.numeric.denominator * conversion.denominator,
  }, where);
}

function parseUncertainty(value, converter, where) {
  ensure(typeof value === 'string' && value.length > 0, 'INVALID_UNCERTAINTY', `${where} is missing`);
  const asymmetric = value.match(/^\+?(\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)([A-Za-z]+)?-(\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)([A-Za-z]+)?$/u);
  if (asymmetric) {
    const sharedUnit = asymmetric[2] ?? asymmetric[4] ?? '';
    const upperRaw = `${asymmetric[1]}${asymmetric[2] ?? sharedUnit}`;
    const lowerRaw = `${asymmetric[3]}${asymmetric[4] ?? sharedUnit}`;
    const upper = converter(upperRaw, `${where}.upper`);
    const lower = converter(lowerRaw, `${where}.lower`);
    return {lower, upper, raw: value};
  }
  const symmetric = converter(value, where);
  return {lower: symmetric, upper: symmetric, raw: value};
}

function parseSpin(value, where) {
  ensure(typeof value === 'string', 'INVALID_SPIN', `${where} is missing`);
  if (value.toUpperCase() === 'UNKNOWN') return {twice: 0, known: false};
  const match = value.match(/^(\d+)(?:\/(\d+))?$/u);
  ensure(match !== null, 'INVALID_SPIN', `${where} is not an integer or half-integer`);
  if (!match[2]) return {twice: Number(match[1]), known: true};
  ensure(match[2] === '2', 'INVALID_SPIN', `${where} only supports denominator 2`);
  return {twice: Number(match[1]), known: true};
}

function parseInteger(value, where, {minimum = 0, maximum = Number.MAX_SAFE_INTEGER} = {}) {
  ensure(typeof value === 'string' && /^\d+$/u.test(value), 'INVALID_INTEGER', `${where} is not a bounded integer`);
  const parsed = Number(value);
  ensure(Number.isSafeInteger(parsed) && parsed >= minimum && parsed <= maximum, 'INVALID_INTEGER', `${where} is outside the bounded range`);
  return parsed;
}

function parseSignedInteger(value, where, {minimum = -Number.MAX_SAFE_INTEGER, maximum = Number.MAX_SAFE_INTEGER} = {}) {
  ensure(typeof value === 'string' && /^-?\d+$/u.test(value), 'INVALID_INTEGER', `${where} is not a bounded signed integer`);
  const parsed = Number(value);
  ensure(Number.isSafeInteger(parsed) && parsed >= minimum && parsed <= maximum, 'INVALID_INTEGER', `${where} is outside the bounded range`);
  return parsed;
}

function parsePercent(value, where) {
  ensure(typeof value === 'string' && value.endsWith('%'), 'INVALID_PERCENT', `${where} must use an explicit percent sign`);
  const numeric = decimalRational(value.slice(0, -1), where);
  ensure(numeric.numerator >= 0n && numeric.numerator <= 100n * numeric.denominator, 'INVALID_PERCENT', `${where} is outside [0,100]`);
  return reduceRational({numerator: numeric.numerator, denominator: numeric.denominator * 100n});
}

function parseFields(line, lineNumber) {
  const parts = line.split('|');
  const tag = parts.shift();
  ensure(/^[A-Z][A-Z0-9_]*$/u.test(tag), 'INVALID_LEXICAL_TAG', `line ${lineNumber} has an invalid record tag`);
  const fields = {};
  for (const part of parts) {
    const separator = part.indexOf('=');
    ensure(separator > 0, 'INVALID_LEXICAL_FIELD', `line ${lineNumber} has a field without '='`);
    const key = part.slice(0, separator).toUpperCase();
    const value = part.slice(separator + 1);
    ensure(/^[A-Z][A-Z0-9_]*$/u.test(key), 'INVALID_LEXICAL_FIELD', `line ${lineNumber} has an invalid field name`);
    ensure(value.length > 0, 'INVALID_LEXICAL_FIELD', `line ${lineNumber} has an empty field value`);
    ensure(!Object.hasOwn(fields, key), 'DUPLICATE_LEXICAL_FIELD', `line ${lineNumber} repeats ${key}`);
    fields[key] = value;
    // The lexical envelope is case-insensitive for field names. Keep a
    // non-enumerable lower-case alias for the parser implementation while
    // retaining one canonical upper-case key for structural validation and
    // receipt hashing.
    const lowerKey = key.toLowerCase();
    if (lowerKey !== key) Object.defineProperty(fields, lowerKey, {value, enumerable: false});
  }
  return {tag, fields, raw: line};
}

function enforceFields(fields, allowed, required, where) {
  const canonicalAllowed = new Set([...allowed].map((key) => key.toUpperCase()));
  for (const key of Object.keys(fields)) ensure(canonicalAllowed.has(key), 'UNKNOWN_LEXICAL_FIELD', `${where} has unsupported field ${key}`);
  for (const key of required) ensure(Object.hasOwn(fields, key) || Object.hasOwn(fields, key.toUpperCase()), 'MISSING_LEXICAL_FIELD', `${where} lacks required field ${key}`);
}

function parseState(fields, where) {
  const token = fields.STATE.toUpperCase();
  ensure(Object.hasOwn(EXCITATION, token), 'INVALID_EXCITATION_KIND', `${where}.STATE is not recognized`);
  const state = EXCITATION[token];
  const meta = parseInteger(fields.META ?? '0', `${where}.META`, {maximum: 255});
  const excitation = parseEnergy(fields.EXCITATION ?? '0EV', `${where}.EXCITATION`);
  const excitationUncertainty = parseUncertainty(fields.EXCITATION_UNCERTAINTY ?? '0EV', parseEnergy, `${where}.EXCITATION_UNCERTAINTY`);
  ensure(excitationUncertainty.lower <= excitation, 'INVALID_UNCERTAINTY', `${where} excitation lower uncertainty exceeds nominal energy`);
  if (state === EXCITATION.GROUND) ensure(meta === 0 && excitation === 0n, 'INVALID_EXCITATION_KIND', `${where} ground state must have zero energy and ordinal`);
  if (state === EXCITATION.METASTABLE) ensure(meta > 0, 'INVALID_EXCITATION_KIND', `${where} metastable state needs a positive ordinal`);
  if (state === EXCITATION.EXCITED) ensure(excitation > 0n, 'INVALID_EXCITATION_KIND', `${where} excited state needs positive energy`);
  const parity = fields.PARITY.toUpperCase();
  ensure(parity === '+' || parity === '-' || parity === 'UNKNOWN', 'INVALID_PARITY', `${where}.PARITY is not recognized`);
  const spin = parseSpin(fields.SPIN, `${where}.SPIN`);
  const excitationOperator = (fields.EXCITATION_OPERATOR ?? 'EXACT').toUpperCase();
  ensure(EXCITATION_OPERATORS.has(excitationOperator), 'INVALID_EXCITATION_OPERATOR', `${where}.EXCITATION_OPERATOR is not recognized`);
  const lexical = fields.LEXICAL;
  ensure(Buffer.byteLength(lexical, 'ascii') <= MAX_SOURCE_LEXICAL && /^[\x20-\x7e]+$/u.test(lexical), 'INVALID_SOURCE_LEXICAL', `${where}.LEXICAL exceeds the canonical lexical bound`);
  return {
    excitation_kind: state,
    metastable_ordinal: meta,
    evidence: EVIDENCE[fields.EVIDENCE.toUpperCase()],
    spin_twice: spin.twice,
    spin_known: spin.known,
    parity: parity === 'UNKNOWN' ? 0 : parity === '+' ? 1 : -1,
    parity_known: parity !== 'UNKNOWN',
    ionization_charge: parseSignedInteger(fields.ION, `${where}.ION`, {minimum: -128, maximum: 127}),
    excitation_energy_nev: excitation.toString(10),
    excitation_lower_uncertainty_nev: excitationUncertainty.lower.toString(10),
    excitation_upper_uncertainty_nev: excitationUncertainty.upper.toString(10),
    excitation_operator: excitationOperator,
    source_lexical: lexical,
    source_lexical_digest: decimalFromHash(sha256Hex(lexical)),
    source_lexical_sha256: sha256Hex(lexical),
  };
}

function parseLifetime(fields, where) {
  const sourceToken = fields.LIFETIME_SOURCE.toUpperCase();
  ensure(sourceToken === 'HALF_LIFE' || sourceToken === 'WIDTH' || sourceToken === 'UNKNOWN', 'INVALID_LIFETIME_SOURCE', `${where}.LIFETIME_SOURCE is not recognized`);
  if (sourceToken === 'UNKNOWN') {
    return {
      source_kind: LIFETIME_SOURCE.UNKNOWN,
      operator: LIFETIME_OPERATOR.UNKNOWN,
      nominal: durationFromAttoseconds(0n),
      lower_uncertainty: durationFromAttoseconds(0n),
      upper_uncertainty: durationFromAttoseconds(0n),
    };
  }
  const operatorToken = (fields.LIFETIME_OPERATOR ?? 'EXACT').toUpperCase();
  const operator = {
    EXACT: LIFETIME_OPERATOR.EXACT,
    APPROXIMATE: LIFETIME_OPERATOR.APPROXIMATE,
    LOWER_BOUND: LIFETIME_OPERATOR.LOWER_BOUND,
    UPPER_BOUND: LIFETIME_OPERATOR.UPPER_BOUND,
    INTERVAL: LIFETIME_OPERATOR.INTERVAL,
    UNKNOWN: LIFETIME_OPERATOR.UNKNOWN,
  }[operatorToken];
  ensure(operator !== undefined, 'INVALID_LIFETIME_OPERATOR', `${where}.LIFETIME_OPERATOR is not recognized`);
  if (sourceToken === 'WIDTH') {
    enforceFields(fields, RECORD_FIELDS, ['WIDTH', 'WIDTH_UNIT_RECEIPT', 'WIDTH_DERIVATION_RECEIPT'], where);
    const widthNev = parseEnergy(fields.WIDTH, `${where}.WIDTH`);
    ensure(widthNev > 0n, 'INVALID_WIDTH', `${where}.WIDTH must be positive`);
    const widthUncertainty = fields.WIDTH_UNCERTAINTY === undefined
      ? {lower: 0n, upper: 0n}
      : parseUncertainty(fields.WIDTH_UNCERTAINTY, parseEnergy, `${where}.WIDTH_UNCERTAINTY`);
    ensure(widthUncertainty.lower < widthNev, 'UNSUPPORTED_WIDTH_BOUND', `${where}.WIDTH lower uncertainty reaches zero width`);
    if (operator === LIFETIME_OPERATOR.EXACT) ensure(widthUncertainty.lower === 0n && widthUncertainty.upper === 0n, 'INVALID_UNCERTAINTY', `${where} exact width cannot carry uncertainty`);
    const deriveWidthHalfLife = (width) => {
      const numerator = PLANCK_HBAR_NEV_AS * LN2_Q63;
      const denominator = width * Q63_SCALE;
      const result = numerator / denominator;
      ensure(result > 0n, 'INVALID_WIDTH', `${where}.WIDTH uncertainty rounds to a zero half-life`);
      return result;
    };
    const halfLifeAttoseconds = deriveWidthHalfLife(widthNev);
    const lowHalfLifeAttoseconds = deriveWidthHalfLife(widthNev + widthUncertainty.upper);
    const highHalfLifeAttoseconds = deriveWidthHalfLife(widthNev - widthUncertainty.lower);
    ensure(halfLifeAttoseconds > 0n, 'INVALID_WIDTH', `${where}.WIDTH rounds to a zero half-life`);
    const derived = durationFromAttoseconds(halfLifeAttoseconds);
    const lowerUncertainty = durationFromAttoseconds(halfLifeAttoseconds - lowHalfLifeAttoseconds);
    const upperUncertainty = durationFromAttoseconds(highHalfLifeAttoseconds - halfLifeAttoseconds);
    const derivationDigest = sha256Hex(canonicalJson({
      formula: 'H=hbar*ln2/Gamma',
      hbar_nev_attoseconds: PLANCK_HBAR_NEV_AS.toString(10),
      ln2_q63: LN2_Q63.toString(10),
      width_nev: widthNev.toString(10),
      width_lower_uncertainty_nev: widthUncertainty.lower.toString(10),
      width_upper_uncertainty_nev: widthUncertainty.upper.toString(10),
      rounding: 'Floor',
    }));
    const unitReceiptId = decimalFromHash(sha256Hex(fields.WIDTH_UNIT_RECEIPT));
    const derivationReceiptId = decimalFromHash(sha256Hex(fields.WIDTH_DERIVATION_RECEIPT));
    return {
      source_kind: LIFETIME_SOURCE.WIDTH,
      operator,
      nominal: derived,
      lower_uncertainty: lowerUncertainty,
      upper_uncertainty: upperUncertainty,
      width_receipt: {
        width_nev: widthNev.toString(10),
        width_lower_uncertainty_nev: widthUncertainty.lower.toString(10),
        width_upper_uncertainty_nev: widthUncertainty.upper.toString(10),
        planck_hbar_nev_attoseconds: PLANCK_HBAR_NEV_AS.toString(10),
        ln2_q63: LN2_Q63.toString(10),
        derived_half_life: derived,
        unit_receipt_id: unitReceiptId,
        derivation_receipt_id: derivationReceiptId,
        derivation_digest: decimalFromHash(derivationDigest),
        derivation_sha256: derivationDigest,
        rounding_mode: 'Floor',
      },
    };
  }
  const halfLife = fields.HALF_LIFE.toUpperCase() === 'STABLE'
    ? 0n
    : quantityToAttoseconds(fields.HALF_LIFE, `${where}.HALF_LIFE`);
  const uncertainty = fields.HALF_LIFE.toUpperCase() === 'STABLE'
    ? {lower: 0n, upper: 0n, raw: '0'}
    : parseUncertainty(fields.HALF_LIFE_UNCERTAINTY ?? '0S', quantityToAttoseconds, `${where}.HALF_LIFE_UNCERTAINTY`);
  if (operator === LIFETIME_OPERATOR.EXACT) ensure(uncertainty.lower === 0n && uncertainty.upper === 0n, 'INVALID_UNCERTAINTY', `${where} exact lifetime cannot carry uncertainty`);
  return {
    source_kind: LIFETIME_SOURCE.HALF_LIFE,
    operator,
    nominal: durationFromAttoseconds(halfLife),
    lower_uncertainty: durationFromAttoseconds(uncertainty.lower),
    upper_uncertainty: durationFromAttoseconds(uncertainty.upper),
  };
}

function decimalFromHash(digest) {
  requireHex(digest, 'hash');
  return BigInt(`0x${digest.slice(0, 16)}`).toString(10) || '1';
}

function fnv1a32(text) {
  let hash = 2_166_136_261n;
  for (const byte of Buffer.from(text, 'utf8')) {
    hash ^= BigInt(byte);
    hash = BigInt.asUintN(32, hash * 16_777_619n);
  }
  const value = Number(hash & 0x7fffffffn);
  return value === 0 ? 1 : value;
}

function parseMode(line, lineNumber) {
  enforceFields(line.fields, MODE_FIELDS, ['record', 'id', 'kind', 'branch', 'daughter', 'Q', 'residual'], `line ${lineNumber} MODE`);
  const id = parseInteger(line.fields.id, `line ${lineNumber} MODE.id`, {minimum: 1, maximum: 0xffffffff});
  requireId(line.fields.record, `line ${lineNumber} MODE.record`);
  const kindToken = line.fields.kind.toUpperCase();
  const kind = MODE_KIND_BY_TOKEN[kindToken];
  ensure(kind !== undefined, 'INVALID_MODE_KIND', `line ${lineNumber} MODE.kind is not recognized`);
  const branch = parsePercent(line.fields.branch, `line ${lineNumber} MODE.branch`);
  const measureToken = (line.fields.branch_measure ?? 'PROBABILITY').toUpperCase();
  const branchMeasure = measureToken === 'PROBABILITY'
    ? BRANCH_MEASURE.PROBABILITY
    : measureToken === 'RELATIVE_INTENSITY' ? BRANCH_MEASURE.RELATIVE : undefined;
  ensure(branchMeasure !== undefined, 'INVALID_BRANCH_MEASURE', `line ${lineNumber} MODE.branch_measure is not recognized`);
  const daughter = line.fields.daughter === '-' || line.fields.daughter === ''
    ? [] : line.fields.daughter.split(',').map((value) => value.trim());
  ensure(daughter.length <= MAX_DAUGHTERS, 'CAPACITY_EXCEEDED', `line ${lineNumber} MODE has too many daughters`);
  for (const idValue of daughter) requireId(idValue, `line ${lineNumber} MODE.daughter`);
  if (kind !== MODE_KIND.SPONTANEOUS_FISSION) ensure(daughter.length > 0, 'INVALID_DAUGHTER', `line ${lineNumber} MODE needs a daughter`);
  const intensity = line.fields.intensity === undefined ? null : parsePercent(line.fields.intensity, `line ${lineNumber} MODE.intensity`);
  if (branchMeasure === BRANCH_MEASURE.RELATIVE) ensure(line.fields.normalization !== undefined, 'INVALID_BRANCHING', `line ${lineNumber} relative branch lacks normalization receipt`);
  return {
    record: line.fields.record,
    mode_id: id,
    kind,
    branch_ratio: branch,
    branch_measure: branchMeasure,
    branch_observation_percent: line.fields.branch,
    relative_intensity_ratio: intensity,
    normalization_receipt: line.fields.normalization ?? null,
    daughter_ids: daughter,
    q_value_nev: parseEnergy(line.fields.Q, `line ${lineNumber} MODE.Q`),
    residual_energy_nev: parseEnergy(line.fields.residual, `line ${lineNumber} MODE.residual`),
    emissions: [],
    lexical: line.raw,
  };
}

function parseEmission(line, lineNumber) {
  enforceFields(line.fields, EMISSION_FIELDS, ['record', 'mode', 'kind', 'charge', 'nucleons', 'energy'], `line ${lineNumber} EMISSION`);
  requireId(line.fields.record, `line ${lineNumber} EMISSION.record`);
  const kind = EMISSION_KIND_BY_TOKEN[line.fields.kind.toUpperCase()];
  ensure(kind !== undefined, 'INVALID_EMISSION_KIND', `line ${lineNumber} EMISSION.kind is not recognized`);
  const spectrumFields = ['spectrum_id', 'spectrum_version', 'spectrum_sha256'];
  const presentSpectrum = spectrumFields.filter((field) => Object.hasOwn(line.fields, field)).length;
  ensure(presentSpectrum === 0 || presentSpectrum === spectrumFields.length, 'INVALID_SPECTRUM', `line ${lineNumber} EMISSION spectrum is incomplete`);
  const spectrum = presentSpectrum === 0 ? null : {
    spectrum_id: parseInteger(line.fields.spectrum_id, `line ${lineNumber} EMISSION.spectrum_id`, {minimum: 1, maximum: 0xffffffffffffffff}),
    spectrum_version: parseInteger(line.fields.spectrum_version, `line ${lineNumber} EMISSION.spectrum_version`, {minimum: 1, maximum: 0xffffffff}),
    spectrum_sha256: line.fields.spectrum_sha256,
    spectrum_digest: decimalFromHash(line.fields.spectrum_sha256),
  };
  if (spectrum) requireHex(spectrum.spectrum_sha256, `line ${lineNumber} EMISSION.spectrum_sha256`);
  return {
    record: line.fields.record,
    mode_id: parseInteger(line.fields.mode, `line ${lineNumber} EMISSION.mode`, {minimum: 1, maximum: 0xffffffff}),
    kind,
    charge_units: parseSignedInteger(line.fields.charge, `line ${lineNumber} EMISSION.charge`, {minimum: -32768, maximum: 32767}),
    nucleon_units: parseInteger(line.fields.nucleons, `line ${lineNumber} EMISSION.nucleons`, {maximum: 65535}),
    energy_nev: parseEnergy(line.fields.energy, `line ${lineNumber} EMISSION.energy`),
    relative_intensity_ratio: line.fields.intensity === undefined ? null : parsePercent(line.fields.intensity, `line ${lineNumber} EMISSION.intensity`),
    spectrum,
    lexical: line.raw,
  };
}

function parseRecord(line, lineNumber) {
  enforceFields(line.fields, RECORD_FIELDS, [
    'id', 'Z', 'A', 'STATE', 'EVIDENCE', 'STATUS', 'LIFETIME_SOURCE', 'SPIN',
    'PARITY', 'ION', 'LEXICAL',
  ], `line ${lineNumber} RECORD`);
  requireId(line.fields.id, `line ${lineNumber} RECORD.id`);
  const evidence = EVIDENCE[line.fields.EVIDENCE.toUpperCase()];
  ensure(evidence !== undefined, 'INVALID_EVIDENCE', `line ${lineNumber} RECORD.EVIDENCE is not recognized`);
  const stability = STABILITY[line.fields.STATUS.toUpperCase()];
  ensure(stability !== undefined, 'INVALID_STABILITY', `line ${lineNumber} RECORD.STATUS is not recognized`);
  const stateKey = parseState(line.fields, `line ${lineNumber} RECORD`);
  const lifetime = parseLifetime(line.fields, `line ${lineNumber} RECORD`);
  if (stability === STABILITY.STABLE) {
    ensure(line.fields.HALF_LIFE?.toUpperCase() === 'STABLE', 'INVALID_STABILITY', `line ${lineNumber} stable record must use STABLE`);
    ensure(lifetime.source_kind === LIFETIME_SOURCE.HALF_LIFE && lifetime.nominal.whole_seconds === '0' && lifetime.nominal.attoseconds === '0', 'INVALID_STABILITY', `line ${lineNumber} stable record cannot carry a finite lifetime`);
  }
  if (stability === STABILITY.UNSTABLE || stability === STABILITY.METASTABLE) {
    ensure(lifetime.source_kind !== LIFETIME_SOURCE.UNKNOWN && !(lifetime.nominal.whole_seconds === '0' && lifetime.nominal.attoseconds === '0'), 'INVALID_LIFETIME', `line ${lineNumber} decaying record needs a finite lifetime`);
  }
  return {
    isotope_id: fnv1a32(line.fields.id),
    id: line.fields.id,
    atomic_number: parseInteger(line.fields.Z, `line ${lineNumber} RECORD.Z`, {minimum: 1, maximum: 118}),
    nucleon_number: parseInteger(line.fields.A, `line ${lineNumber} RECORD.A`, {minimum: 1, maximum: 400}),
    stability,
    state_key: {...stateKey, evidence},
    lifetime,
    modes: [],
    lexical: line.raw,
    source_kind: null,
    source_id: null,
    source_version: null,
  };
}

function normalizeBranches(modes, where) {
  if (modes.length === 0) return {modes, receipt: null};
  let total = {numerator: 0n, denominator: 1n};
  for (const mode of modes) total = rationalAdd(total, mode.branch_ratio);
  ensure(rationalEqual(total, {numerator: 1n, denominator: 1n}), 'INVALID_BRANCHING', `${where} branches do not sum exactly to 100 percent`);
  const floors = modes.map((mode) => {
    const numerator = mode.branch_ratio.numerator * BRANCH_SCALE;
    const quotient = numerator / mode.branch_ratio.denominator;
    return {quotient, remainder: numerator % mode.branch_ratio.denominator, mode};
  });
  let assigned = floors.reduce((sum, item) => sum + item.quotient, 0n);
  const order = [...floors].sort((left, right) => {
    const remainder = right.remainder * left.mode.branch_ratio.denominator - left.remainder * right.mode.branch_ratio.denominator;
    if (remainder !== 0n) return remainder > 0n ? 1 : -1;
    return left.mode.mode_id - right.mode.mode_id;
  });
  let index = 0;
  while (assigned < BRANCH_SCALE) {
    order[index % order.length].quotient += 1n;
    assigned += 1n;
    index += 1;
  }
  ensure(assigned === BRANCH_SCALE, 'INVALID_BRANCHING', `${where} branch rounding did not reach canonical scale`);
  const roundingInput = modes.map((mode) => ({mode_id: mode.mode_id, source_percent: mode.branch_observation_percent}));
  const receiptCore = {
    schema: `${PACK_SCHEMA}/branch-normalization/v1`,
    algorithm: 'largest-remainder-v1',
    scale: BRANCH_SCALE.toString(10),
    input: roundingInput,
  };
  const receiptSha = sha256Json(receiptCore);
  const receipt = {...receiptCore, sha256: receiptSha, receipt_id: decimalFromHash(receiptSha)};
  return {
    modes: modes.map((mode, i) => ({...mode, branch_nano: Number(floors[i].quotient)})),
    receipt,
  };
}

function canonicalSemantic(record) {
  const state = {...record.state_key};
  delete state.source_lexical;
  delete state.source_lexical_sha256;
  return {
    atomic_number: record.atomic_number,
    nucleon_number: record.nucleon_number,
    stability: record.stability,
    state_key: state,
    lifetime: record.lifetime,
    modes: record.modes.map((mode) => ({
      mode_id: mode.mode_id,
      kind: mode.kind,
      branch_measure: mode.branch_measure,
      branch_observation_percent: mode.branch_observation_percent,
      relative_intensity_percent: mode.relative_intensity_percent,
      daughter_ids: [...mode.daughter_ids].sort(),
      q_value_nev: mode.q_value_nev.toString(10),
      residual_energy_nev: mode.residual_energy_nev.toString(10),
      emissions: mode.emissions.map((emission) => ({
        mode_id: emission.mode_id,
        kind: emission.kind,
        charge_units: emission.charge_units,
        nucleon_units: emission.nucleon_units,
        energy_nev: emission.energy_nev.toString(10),
        relative_intensity_percent: emission.relative_intensity_ratio,
      })),
    })),
  };
}

function materializeMode(mode, branchReceipt) {
  const emissions = mode.emissions.map((emission) => ({
    kind: emission.kind,
    charge_units: emission.charge_units,
    nucleon_units: emission.nucleon_units,
    energy_nev: emission.energy_nev.toString(10),
    relative_intensity_nano: emission.relative_intensity_ratio === null
      ? 0 : ratioToScale(emission.relative_intensity_ratio, BRANCH_SCALE, 'emission intensity'),
    spectrum: emission.spectrum,
  }));
  return {
    mode_id: mode.mode_id,
    kind: mode.kind,
    daughter_ids: [...mode.daughter_ids].sort(),
    branch_measure: mode.branch_measure,
    branch_nano: mode.branch_nano,
    relative_intensity_nano: mode.relative_intensity_ratio === null
      ? 0 : ratioToScale(mode.relative_intensity_ratio, BRANCH_SCALE, 'mode relative intensity'),
    branch_normalization_receipt_id: mode.branch_measure === BRANCH_MEASURE.RELATIVE ? mode.normalization_receipt_id : null,
    branch_rounding_receipt_id: branchReceipt?.receipt_id ?? null,
    branch_normalization_sha256: branchReceipt?.sha256 ?? null,
    q_value_nev: mode.q_value_nev.toString(10),
    residual_energy_nev: mode.residual_energy_nev.toString(10),
    emissions,
    lexical: mode.lexical,
  };
}

function ratioToScale(ratio, scale, where) {
  const numerator = ratio.numerator * scale;
  ensure(numerator % ratio.denominator === 0n, 'INEXACT_BRANCH_SCALE', `${where} does not map exactly to the canonical nano scale`);
  const result = numerator / ratio.denominator;
  ensure(result <= scale, 'INVALID_PERCENT', `${where} exceeds the canonical scale`);
  return Number(result);
}

function validateConservation(record, mode, recordsById, where) {
  if (mode.kind === MODE_KIND.SPONTANEOUS_FISSION) fail('FISSION_DISTRIBUTION_NOT_ADMITTED', `${where} spontaneous fission requires a separate reviewed yield distribution`);
  let daughterZ = 0;
  let daughterA = 0;
  for (const daughterId of mode.daughter_ids) {
    const daughter = recordsById.get(daughterId);
    ensure(daughter !== undefined, 'UNKNOWN_DAUGHTER', `${where} references missing daughter ${daughterId}`);
    daughterZ += daughter.atomic_number;
    daughterA += daughter.nucleon_number;
  }
  let energy = mode.residual_energy_nev;
  for (const emission of mode.emissions) {
    ensure(emission.spectrum !== null, 'INVALID_SPECTRUM', `${where} emission lacks a reviewed spectrum reference`);
    energy += emission.energy_nev;
    daughterZ += emission.charge_units;
    daughterA += emission.nucleon_units;
  }
  ensure(daughterZ === record.atomic_number, 'CONSERVATION_VIOLATION', `${where} charge does not balance`);
  ensure(daughterA === record.nucleon_number, 'CONSERVATION_VIOLATION', `${where} nucleons do not balance`);
  ensure(energy === mode.q_value_nev, 'ENERGY_CONSERVATION_VIOLATION', `${where} Q does not equal emitted plus residual energy`);
}

function verifyLegalReceipt(receipt, sourceId, {allowApproved = false} = {}) {
  ensure(isPlainObject(receipt), 'LEGAL_RECEIPT_REQUIRED', `${sourceId} needs a legal receipt`);
  const {sha256, ...core} = receipt;
  requireHex(sha256, `${sourceId}.legal.sha256`);
  ensure(sha256Json(core) === sha256, 'FORGED_LEGAL_RECEIPT', `${sourceId} legal receipt digest does not match its content`);
  ensure(receipt.schema === `${PACK_SCHEMA}/legal-receipt/v1`, 'UNKNOWN_LEGAL_RECEIPT', `${sourceId} legal receipt schema is unknown`);
  ensure(typeof receipt.source_id === 'string' && receipt.source_id === sourceId, 'LEGAL_RECEIPT_MISMATCH', `${sourceId} legal receipt names another source`);
  ensure(receipt.decision === 'proposal-only' || APPROVED_LEGAL_DECISIONS.has(receipt.decision), 'LEGAL_DECISION_NOT_APPROVED', `${sourceId} legal decision is not recognized`);
  if (APPROVED_LEGAL_DECISIONS.has(receipt.decision)) {
    ensure(allowApproved, 'UNTRUSTED_LEGAL_RECEIPT', `${sourceId} approved legal receipt lacks a trusted external capability`);
  }
  ensure(typeof receipt.terms_url === 'string' && receipt.terms_url.length > 0, 'LEGAL_RECEIPT_REQUIRED', `${sourceId} legal receipt lacks terms URL`);
  ensure(typeof receipt.attribution === 'string' && receipt.attribution.length > 0, 'LEGAL_RECEIPT_REQUIRED', `${sourceId} legal receipt lacks attribution`);
  ensure(typeof receipt.reviewer === 'string' && receipt.reviewer.length > 0, 'LEGAL_RECEIPT_REQUIRED', `${sourceId} legal receipt lacks reviewer`);
}

function verifyParserReceipt(receipt) {
  ensure(isPlainObject(receipt), 'PARSER_RECEIPT_REQUIRED', 'parser receipt is required');
  const {receipt_sha256, ...core} = receipt;
  requireHex(receipt_sha256, 'parser receipt');
  ensure(sha256Json(core) === receipt_sha256, 'FORGED_PARSER_RECEIPT', 'parser receipt digest does not match its content');
  ensure(receipt.schema === `${PACK_SCHEMA}/parser-receipt/v1`, 'UNKNOWN_PARSER_RECEIPT', 'parser receipt schema is unknown');
  requireHex(receipt.parser_sha256, 'parser receipt parser_sha256');
}

function verifyReviewReceipt(receipt, {allowApproved = false} = {}) {
  ensure(isPlainObject(receipt), 'REVIEW_RECEIPT_REQUIRED', 'review receipt is required');
  const {sha256, ...core} = receipt;
  requireHex(sha256, 'review receipt');
  ensure(sha256Json(core) === sha256, 'FORGED_REVIEW_RECEIPT', 'review receipt digest does not match its content');
  ensure(receipt.schema === `${PACK_SCHEMA}/review-receipt/v1`, 'UNKNOWN_REVIEW_RECEIPT', 'review receipt schema is unknown');
  ensure(receipt.decision === 'proposal' || receipt.decision === 'approved', 'REVIEW_NOT_APPROVED', 'review receipt decision is not recognized');
  if (receipt.decision === 'approved') ensure(allowApproved, 'UNTRUSTED_REVIEW_RECEIPT', 'approved review receipt lacks a trusted external capability');
  ensure(receipt.coverage_complete === false, 'COMPLETE_COVERAGE_CLAIM', 'a reviewed subset cannot claim complete coverage');
}

function sourceReceipt({source, bytes, legal, allowApproved = false}) {
  verifyLegalReceipt(legal, source.source_id, {allowApproved});
  const sourceSha = sha256Hex(bytes);
  const core = {
    schema: `${PACK_SCHEMA}/source-receipt/v1`,
    source_id: source.source_id,
    kind: source.kind,
    version: source.version,
    label: source.label,
    bytes: bytes.length,
    source_sha256: sourceSha,
    legal_sha256: legal.sha256,
  };
  return {...core, receipt_sha256: sha256Json(core), legal};
}

export function parseLexicalSource(text, {expectedKind = undefined} = {}) {
  ensure(typeof text === 'string' && text.length > 0, 'SOURCE_EMPTY', 'source text is empty');
  const lines = text.split(/\r?\n/u);
  let format = null;
  let source = null;
  const records = new Map();
  const modes = [];
  const emissions = [];
  const conflicts = [];
  for (let index = 0; index < lines.length; ++index) {
    const original = lines[index];
    const line = original.trim();
    if (line === '' || line.startsWith('#')) continue;
    const parsed = parseFields(line, index + 1);
    if (parsed.tag === 'FORMAT') {
      ensure(format === null, 'DUPLICATE_FORMAT', 'source has multiple FORMAT lines');
      enforceFields(parsed.fields, FORMAT_FIELDS, ['name', 'version'], `line ${index + 1} FORMAT`);
      ensure(parsed.fields.name === FORMAT_NAME && parsed.fields.version === '1', 'UNKNOWN_SOURCE_FORMAT', 'source lexical format is not v1');
      format = parsed.fields;
    } else if (parsed.tag === 'SOURCE') {
      ensure(source === null, 'DUPLICATE_SOURCE', 'source has multiple SOURCE lines');
      enforceFields(parsed.fields, SOURCE_FIELDS, ['kind', 'source_id', 'version', 'label'], `line ${index + 1} SOURCE`);
      ensure(SOURCE_KINDS.has(parsed.fields.kind), 'UNKNOWN_SOURCE_KIND', `line ${index + 1} SOURCE kind is unsupported`);
      if (expectedKind !== undefined) ensure(parsed.fields.kind === expectedKind, 'SOURCE_KIND_MISMATCH', `source kind ${parsed.fields.kind} is not ${expectedKind}`);
      requireId(parsed.fields.source_id, `line ${index + 1} SOURCE.source_id`);
      parseInteger(parsed.fields.version, `line ${index + 1} SOURCE.version`, {minimum: 1, maximum: 0xffffffff});
      source = {
        kind: parsed.fields.kind,
        source_id: parsed.fields.source_id,
        version: parsed.fields.version,
        label: parsed.fields.label,
      };
    } else if (parsed.tag === 'RECORD') {
      const record = parseRecord(parsed, index + 1);
      ensure(!records.has(record.id), 'DUPLICATE_RECORD', `source repeats record ${record.id}`);
      records.set(record.id, record);
    } else if (parsed.tag === 'MODE') {
      modes.push(parseMode(parsed, index + 1));
    } else if (parsed.tag === 'EMISSION') {
      emissions.push(parseEmission(parsed, index + 1));
    } else if (parsed.tag === 'CONFLICT') {
      enforceFields(parsed.fields, CONFLICT_FIELDS, ['record', 'field', 'source', 'value'], `line ${index + 1} CONFLICT`);
      requireId(parsed.fields.record, `line ${index + 1} CONFLICT.record`);
      conflicts.push({
        record: parsed.fields.record,
        field: parsed.fields.field,
        source: parsed.fields.source,
        value: parsed.fields.value,
        lexical: parsed.raw,
      });
    } else {
      fail('UNKNOWN_LEXICAL_TAG', `line ${index + 1} tag ${parsed.tag} is not supported`);
    }
  }
  ensure(format !== null, 'MISSING_FORMAT', 'source lacks a FORMAT line');
  ensure(source !== null, 'MISSING_SOURCE', 'source lacks a SOURCE line');
  ensure(records.size > 0 && records.size <= MAX_RECORDS, 'CAPACITY_EXCEEDED', `source has ${records.size} records`);
  for (const mode of modes) {
    const record = records.get(mode.record);
    ensure(record !== undefined, 'UNKNOWN_RECORD', `mode ${mode.mode_id} references missing record ${mode.record}`);
    ensure(!record.modes.some((candidate) => candidate.mode_id === mode.mode_id), 'DUPLICATE_MODE', `record ${mode.record} repeats mode ${mode.mode_id}`);
    record.modes.push(mode);
  }
  for (const emission of emissions) {
    const record = records.get(emission.record);
    ensure(record !== undefined, 'UNKNOWN_RECORD', `emission references missing record ${emission.record}`);
    const mode = record.modes.find((candidate) => candidate.mode_id === emission.mode_id);
    ensure(mode !== undefined, 'UNKNOWN_MODE', `emission references missing mode ${emission.mode_id}`);
    ensure(mode.emissions.length < MAX_EMISSIONS, 'CAPACITY_EXCEEDED', `record ${emission.record} has too many emissions`);
    mode.emissions.push(emission);
  }
  for (const record of records.values()) {
    const normalized = normalizeBranches(record.modes, record.id);
    record.modes = normalized.modes;
    record.branch_normalization_receipt = normalized.receipt;
    record.source_kind = source.kind;
    record.source_id = source.source_id;
    record.source_version = source.version;
    for (const mode of record.modes) {
      if (mode.branch_measure === BRANCH_MEASURE.RELATIVE) {
        mode.normalization_receipt_id = decimalFromHash(sha256Hex(mode.normalization_receipt ?? ''));
      }
      mode.relative_intensity_percent = mode.relative_intensity_ratio === null ? null : mode.relative_intensity_ratio;
    }
  }
  return {format, source, records: [...records.values()].sort((left, right) => left.id.localeCompare(right.id)), conflicts};
}

function compareSourceRecord(left, right) {
  const semanticLeft = canonicalSemantic(left);
  const semanticRight = canonicalSemantic(right);
  const fields = ['atomic_number', 'nucleon_number', 'stability', 'state_key', 'lifetime', 'modes'];
  return fields.filter((field) => canonicalJson(semanticLeft[field]) !== canonicalJson(semanticRight[field]));
}

function resolveRecords(parsedSources, review, {requireResolution = false} = {}) {
  const grouped = new Map();
  for (const parsed of parsedSources) {
    for (const record of parsed.records) {
      if (!grouped.has(record.id)) grouped.set(record.id, []);
      grouped.get(record.id).push(record);
    }
  }
  const resolutions = new Map();
  for (const entry of review.conflict_resolutions ?? []) {
    ensure(isPlainObject(entry) && typeof entry.record_id === 'string' && typeof entry.field === 'string' && typeof entry.source_id === 'string', 'INVALID_CONFLICT_RESOLUTION', 'review conflict resolution is malformed');
    const key = `${entry.record_id}.${entry.field}`;
    ensure(!resolutions.has(key), 'DUPLICATE_CONFLICT_RESOLUTION', `review repeats conflict resolution ${key}`);
    resolutions.set(key, entry.source_id);
  }
  const conflicts = [];
  for (const parsed of parsedSources) {
    for (const retained of parsed.conflicts ?? []) {
      conflicts.push({
        record_id: retained.record,
        field: retained.field,
        sources: [parsed.source.source_id],
        values: {[parsed.source.source_id]: retained.value},
        opinions: [{source: retained.source, value: retained.value, lexical: retained.lexical}],
        resolution: null,
      });
    }
  }
  const selected = [];
  for (const [recordId, candidates] of grouped) {
    const ordered = [...candidates].sort((left, right) => {
      const priority = {ENSDF: 0, NUBASE: 1};
      return (priority[left.source_kind] ?? 99) - (priority[right.source_kind] ?? 99) || left.source_id.localeCompare(right.source_id);
    });
    let winner = ordered[0];
    for (const candidate of ordered.slice(1)) {
      for (const field of compareSourceRecord(winner, candidate)) {
        const key = `${recordId}.${field}`;
        const resolution = resolutions.get(key);
        const values = Object.fromEntries([winner, candidate].map((entry) => [entry.source_id, canonicalSemantic(entry)[field]]));
        const opinions = Object.keys(values).sort().map((source) => ({source, value: values[source]}));
        const conflict = {record_id: recordId, field, sources: Object.keys(values).sort(), values, opinions, resolution: resolution ?? null};
        conflicts.push(conflict);
        if (requireResolution) ensure(resolution !== undefined, 'UNRESOLVED_SOURCE_CONFLICT', `${recordId}.${field} differs across sources and has no review resolution`, conflict);
        if (resolution !== undefined) {
          ensure(candidates.some((entry) => entry.source_id === resolution), 'INVALID_CONFLICT_RESOLUTION', `${recordId}.${field} resolves to an absent source`, conflict);
          winner = candidates.find((entry) => entry.source_id === resolution);
        }
      }
    }
    selected.push(winner);
  }
  return {records: selected.sort((left, right) => left.id.localeCompare(right.id)), conflicts: conflicts.sort((left, right) => canonicalJson(left).localeCompare(canonicalJson(right)))};
}

function checkGraph(records) {
  const byId = new Map(records.map((record) => [record.id, record]));
  for (const record of records) {
    if (record.stability === STABILITY.STABLE || record.stability === STABILITY.UNKNOWN) ensure(record.modes.length === 0, 'INVALID_STABILITY', `${record.id} stable/unknown record carries decay modes`);
    if (record.stability === STABILITY.METASTABLE || record.stability === STABILITY.UNSTABLE) ensure(record.modes.length > 0, 'INVALID_MODE', `${record.id} decaying record lacks modes`);
    for (const mode of record.modes) {
      if (mode.kind === MODE_KIND.SPONTANEOUS_FISSION) fail('FISSION_DISTRIBUTION_NOT_ADMITTED', `${record.id} contains fission without a reviewed distribution`);
      validateConservation(record, mode, byId, `${record.id}.mode${mode.mode_id}`);
    }
  }
  const colours = new Map();
  const visit = (id) => {
    const colour = colours.get(id) ?? 0;
    if (colour === 1) fail('DECAY_GRAPH_CYCLE', `decay graph contains a cycle at ${id}`);
    if (colour === 2) return;
    colours.set(id, 1);
    const record = byId.get(id);
    for (const mode of record.modes) for (const daughter of mode.daughter_ids) {
      ensure(byId.has(daughter), 'UNKNOWN_DAUGHTER', `${record.id} references missing daughter ${daughter}`);
      visit(daughter);
    }
    colours.set(id, 2);
  };
  for (const record of records) visit(record.id);
}

function materializeRecord(record, sourceReceipt, reviewReceipt, subsetId, branchReceipt) {
  const recordCore = {
    isotope_id: record.isotope_id,
    id: record.id,
    atomic_number: record.atomic_number,
    nucleon_number: record.nucleon_number,
    stability: record.stability,
    state_key: record.state_key,
    half_life: record.lifetime.nominal,
    half_life_uncertainty: record.lifetime.lower_uncertainty,
    lifetime: record.lifetime,
    provenance: {
      source_receipt_id: decimalFromHash(sourceReceipt.receipt_sha256),
      source_version: Number(record.source_version),
      source_digest: decimalFromHash(sourceReceipt.source_sha256),
      review_receipt_id: decimalFromHash(reviewReceipt.sha256),
      review_version: 1,
      source_sha256: sourceReceipt.source_sha256,
      legal_sha256: sourceReceipt.legal_sha256,
      parser_sha256: null,
      review_sha256: reviewReceipt.sha256,
      subset_id: decimalFromHash(sha256Hex(subsetId)),
      chunk_id: decimalFromHash(sha256Hex(`${subsetId}:${record.id}`)),
      completeness: 0,
      rights_decision: sourceReceipt.legal.decision === 'approved-bundled'
        ? 2
        : sourceReceipt.legal.decision === 'approved-derived-only' ? 1 : 0,
    },
    modes: record.modes.map((mode) => materializeMode(mode, branchReceipt)).sort((left, right) => left.mode_id - right.mode_id),
  };
  return {...recordCore, record_sha256: sha256Json(recordCore)};
}

export function cookSubset({sources, subsetId, coverage, parserReceipt, reviewReceipt, contractVersion = CONTRACT_VERSION, trustedAdmission = undefined} = {}) {
  ensure(Array.isArray(sources) && sources.length > 0, 'SOURCE_REQUIRED', 'at least one source is required');
  requireId(subsetId, 'subset_id');
  ensure(isPlainObject(coverage) && coverage.complete === false && typeof coverage.scope === 'string' && coverage.scope.length > 0, 'INCOMPLETE_COVERAGE_REQUIRED', 'subset must explicitly declare incomplete coverage');
  const runtimeAdmission = isTrustedAdmissionCapability(trustedAdmission);
  verifyParserReceipt(parserReceipt);
  verifyReviewReceipt(reviewReceipt, {allowApproved: runtimeAdmission});
  ensure(contractVersion === CONTRACT_VERSION, 'UNSUPPORTED_CONTRACT_VERSION', `only contract version ${CONTRACT_VERSION} is supported`);
  const parsedSources = [];
  for (const input of sources) {
    ensure(isPlainObject(input) && typeof input.text === 'string', 'SOURCE_REQUIRED', 'source input needs lexical text');
    const parsed = parseLexicalSource(input.text, {expectedKind: input.expectedKind});
    const bytes = Buffer.from(input.text, 'utf8');
    const receipt = sourceReceipt({source: parsed.source, bytes, legal: input.legal, allowApproved: runtimeAdmission});
    if (input.declaredSha256 !== undefined) {
      requireHex(input.declaredSha256, `${parsed.source.source_id}.declaredSha256`);
      ensure(input.declaredSha256 === receipt.source_sha256, 'SOURCE_DIGEST_MISMATCH', `${parsed.source.source_id} declared digest does not match bytes`);
    }
    for (const record of parsed.records) record.source_receipt = receipt;
    parsedSources.push({parsed, receipt});
  }
  const resolved = resolveRecords(parsedSources.flatMap((entry) => [{...entry.parsed}]), reviewReceipt, {requireResolution: runtimeAdmission});
  for (const record of resolved.records) {
    ensure(record.state_key.evidence === EVIDENCE.EVALUATED, 'NON_EVALUATED_RUNTIME_RECORD', `${record.id} is not an evaluated runtime record`);
  }
  checkGraph(resolved.records);
  const sourceById = new Map(parsedSources.map((entry) => [entry.parsed.source.source_id, entry.receipt]));
  const records = resolved.records.map((record) => {
    const receipt = sourceById.get(record.source_id);
    ensure(receipt !== undefined, 'SOURCE_RECEIPT_REQUIRED', `${record.id} has no source receipt`);
    return materializeRecord(record, receipt, reviewReceipt, subsetId, record.branch_normalization_receipt);
  });
  const isotopeIds = new Set();
  for (const record of records) {
    ensure(!isotopeIds.has(record.isotope_id), 'ISOTOPE_ID_COLLISION', `records ${record.id} and another state share isotope_id ${record.isotope_id}`);
    isotopeIds.add(record.isotope_id);
  }
  const parserBound = {...parserReceipt};
  const recordsWithParser = records.map((record) => ({
    ...record,
    provenance: {...record.provenance, parser_sha256: parserBound.parser_sha256},
  })).map((record) => {
    const {record_sha256: ignored, ...recordCore} = record;
    return {...recordCore, record_sha256: sha256Json(recordCore)};
  });
  const unresolvedConflictCount = resolved.conflicts.filter((conflict) => conflict.resolution === null).length;
  const admission = {
    status: runtimeAdmission && unresolvedConflictCount === 0 ? 'runtime-admitted' : 'proposal-only',
    trusted_external_review: runtimeAdmission,
    unresolved_conflicts: unresolvedConflictCount,
    reason: !runtimeAdmission
      ? 'no private trusted external review capability was supplied'
      : unresolvedConflictCount > 0
        ? 'trusted capability supplied but unresolved conflicts remain'
        : 'private trusted external capability verified',
  };
  const packCore = {
    schema: PACK_SCHEMA,
    pack_version: 1,
    contract_version: contractVersion,
    subset_id: subsetId,
    admission,
    coverage: {...coverage, complete: false},
    sources: parsedSources.map((entry) => entry.receipt).sort((left, right) => left.source_id.localeCompare(right.source_id)),
    parser_receipt: parserReceipt,
    review_receipt: reviewReceipt,
    conflicts: resolved.conflicts,
    records: recordsWithParser.sort((left, right) => left.isotope_id - right.isotope_id),
  };
  const packSha = sha256Json(packCore);
  const pack = {...packCore, pack_sha256: packSha};
  const bytes = Buffer.from(canonicalJson(pack), 'utf8');
  const cookReceiptCore = {
    schema: `${PACK_SCHEMA}/cook-receipt/v1`,
    subset_id: subsetId,
    contract_version: contractVersion,
    source_sha256s: pack.sources.map((source) => source.source_sha256).sort(),
    legal_sha256s: pack.sources.map((source) => source.legal_sha256).sort(),
    parser_sha256: parserReceipt.parser_sha256,
    review_sha256: reviewReceipt.sha256,
    records: recordsWithParser.length,
    conflicts: resolved.conflicts.length,
    coverage_complete: false,
    admission,
    output_sha256: sha256Hex(bytes),
    pack_sha256: packSha,
  };
  return {pack, bytes, receipt: {...cookReceiptCore, sha256: sha256Json(cookReceiptCore)}};
}
