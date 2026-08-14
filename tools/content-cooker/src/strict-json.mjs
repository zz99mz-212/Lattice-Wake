const DEFAULT_LIMITS = Object.freeze({
  maxBytes: 1024 * 1024,
  maxDepth: 64,
  maxNodes: 100_000,
  maxStringBytes: 256 * 1024,
});

// JSON.parse silently accepts duplicate object names. Authored content is an
// authority input, so the cooker uses this small bounded parser and rejects
// ambiguous spelling before semantic validation.
export function parseJsonStrict(bytes, suppliedLimits = {}) {
  const limits = {...DEFAULT_LIMITS, ...suppliedLimits};
  const source = Buffer.isBuffer(bytes) ? bytes : Buffer.from(bytes);
  if (source.length > limits.maxBytes) throw new Error(`JSON input exceeds ${limits.maxBytes} bytes`);
  let text;
  try {
    text = new TextDecoder('utf-8', {fatal: true}).decode(source);
  } catch {
    throw new Error('JSON input is not valid UTF-8');
  }

  let cursor = 0;
  let nodes = 0;
  const fail = (message) => { throw new Error(`${message} at byte-like character offset ${cursor}`); };
  const bump = () => {
    nodes += 1;
    if (nodes > limits.maxNodes) fail(`JSON node count exceeds ${limits.maxNodes}`);
  };
  const whitespace = () => {
    while (cursor < text.length && /[\u0009\u000a\u000d\u0020]/u.test(text[cursor])) cursor += 1;
  };
  const string = () => {
    if (text[cursor++] !== '"') fail('expected string');
    let result = '';
    while (cursor < text.length) {
      const character = text[cursor++];
      if (character === '"') {
        if (Buffer.byteLength(result, 'utf8') > limits.maxStringBytes) fail('JSON string exceeds byte limit');
        return result;
      }
      if (character === '\\') {
        if (cursor >= text.length) fail('unterminated escape');
        const escape = text[cursor++];
        const direct = {'"': '"', '\\': '\\', '/': '/', b: '\b', f: '\f', n: '\n', r: '\r', t: '\t'};
        if (Object.hasOwn(direct, escape)) result += direct[escape];
        else if (escape === 'u') {
          const hex = text.slice(cursor, cursor + 4);
          if (!/^[0-9a-fA-F]{4}$/u.test(hex)) fail('malformed Unicode escape');
          cursor += 4;
          const first = Number.parseInt(hex, 16);
          if (first >= 0xd800 && first <= 0xdbff) {
            if (text.slice(cursor, cursor + 2) !== '\\u') fail('unpaired high surrogate');
            cursor += 2;
            const lowHex = text.slice(cursor, cursor + 4);
            if (!/^[0-9a-fA-F]{4}$/u.test(lowHex)) fail('malformed low surrogate');
            cursor += 4;
            const low = Number.parseInt(lowHex, 16);
            if (low < 0xdc00 || low > 0xdfff) fail('unpaired high surrogate');
            result += String.fromCodePoint(0x10000 + ((first - 0xd800) << 10) + low - 0xdc00);
          } else {
            if (first >= 0xdc00 && first <= 0xdfff) fail('unpaired low surrogate');
            result += String.fromCodePoint(first);
          }
        } else fail('unknown string escape');
      } else {
        if (character.charCodeAt(0) < 0x20) fail('unescaped control character');
        result += character;
      }
    }
    fail('unterminated string');
  };
  const value = (depth) => {
    if (depth > limits.maxDepth) fail(`JSON nesting exceeds ${limits.maxDepth}`);
    whitespace();
    bump();
    const character = text[cursor];
    if (character === '"') return string();
    if (character === '{') {
      cursor += 1;
      const result = Object.create(null);
      const names = new Set();
      whitespace();
      if (text[cursor] === '}') { cursor += 1; return result; }
      for (;;) {
        whitespace();
        if (text[cursor] !== '"') fail('object name must be a string');
        const name = string();
        if (names.has(name)) fail(`duplicate object name ${JSON.stringify(name)}`);
        names.add(name);
        whitespace();
        if (text[cursor++] !== ':') fail('expected colon');
        result[name] = value(depth + 1);
        whitespace();
        const separator = text[cursor++];
        if (separator === '}') return result;
        if (separator !== ',') fail('expected comma or object end');
      }
    }
    if (character === '[') {
      cursor += 1;
      const result = [];
      whitespace();
      if (text[cursor] === ']') { cursor += 1; return result; }
      for (;;) {
        result.push(value(depth + 1));
        whitespace();
        const separator = text[cursor++];
        if (separator === ']') return result;
        if (separator !== ',') fail('expected comma or array end');
      }
    }
    for (const [token, result] of [['true', true], ['false', false], ['null', null]]) {
      if (text.startsWith(token, cursor)) { cursor += token.length; return result; }
    }
    const number = /^-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?/u.exec(text.slice(cursor))?.[0];
    if (number !== undefined) {
      cursor += number.length;
      const parsed = Number(number);
      if (!Number.isFinite(parsed)) fail('non-finite JSON number');
      return parsed;
    }
    fail('expected JSON value');
  };

  const result = value(0);
  whitespace();
  if (cursor !== text.length) fail('trailing JSON data');
  return result;
}

export function canonicalJson(value) {
  if (value === null || typeof value === 'boolean' || typeof value === 'string') return JSON.stringify(value);
  if (typeof value === 'number') {
    if (!Number.isFinite(value)) throw new Error('cannot canonicalize a non-finite number');
    return JSON.stringify(value);
  }
  if (Array.isArray(value)) return `[${value.map(canonicalJson).join(',')}]`;
  if (value && typeof value === 'object') {
    return `{${Object.keys(value).sort().map((key) => `${JSON.stringify(key)}:${canonicalJson(value[key])}`).join(',')}}`;
  }
  throw new Error(`cannot canonicalize ${typeof value}`);
}
