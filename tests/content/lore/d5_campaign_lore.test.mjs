import assert from 'node:assert/strict';
import test from 'node:test';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const here = new URL('.', import.meta.url);
const catalogPath = fileURLToPath(new URL('../../../data/content/v1/slice_d5/catalog.json', here));
const localizationPath = fileURLToPath(new URL('../../../data/content/v1/slice_d5/localization/en-US.json', here));

function load() {
  return { catalog: JSON.parse(readFileSync(catalogPath, 'utf8')), localization: JSON.parse(readFileSync(localizationPath, 'utf8')) };
}
function clone(value) { return JSON.parse(JSON.stringify(value)); }
function allEntries(catalog) {
  const values = [catalog.catalog];
  for (const value of Object.values(catalog)) if (Array.isArray(value)) values.push(...value);
  return values.filter((value) => value && typeof value === 'object' && typeof value.id === 'string');
}
function index(catalog) { return new Map(allEntries(catalog).map((entry) => [entry.id, entry])); }
function canonical(value) {
  if (Array.isArray(value)) return `[${value.map(canonical).join(',')}]`;
  if (value && typeof value === 'object') return `{${Object.keys(value).sort().map((key) => `${JSON.stringify(key)}:${canonical(value[key])}`).join(',')}}`;
  return JSON.stringify(value);
}
function expectValid(catalog, localization) {
  const entries = index(catalog);
  const require = (condition, message) => assert.ok(condition, message);
  require(catalog.catalog.authoring_status === 'E1-candidate-not-runtime-admitted', 'must not claim runtime admission');
  require(JSON.stringify(catalog.authority_binding.required_route_ids) === '[1000,2000]', 'D5 route constants must stay exact and ordered');
  require(catalog.authority_binding.topology_authority.endsWith('MandatoryAxisPolicy'), 'mandatory-axis policy must remain topology authority');
  require(catalog.worlds.length === 1 && catalog.worlds[0].dimension === 5, 'exactly one D5 world is required');
  const world = catalog.worlds[0];
  require(JSON.stringify(world.route_ids) === '[1000,2000]', 'world must expose exactly the two admitted route IDs');
  require(world.access.mode === 'migration-receipt-and-mandatory-axis-admission-only', 'x5 needs a migration/admission gate');
  require(world.access.rejects.includes('render-only-toggle') && world.access.rejects.includes('free-axis-edit'), 'x5 cannot be decorative or freely edited');
  require(catalog.catalog.dimensions.x5_gameplay_meaning === 'CounterfoldPursuitPhase', 'x5 must have the native gameplay meaning');
  require(catalog.catalog.dimensions.x5_ingress_coordinate === 0 && catalog.catalog.dimensions.x5_first_objective_coordinate === 1 && catalog.catalog.dimensions.x5_maximum_legal_step === 1, 'x5 constants must match the product contract');
  require(catalog.seasons.length === 4 && catalog.seasons.every((season, ordinal) => season.ordinal === ordinal && season.time_basis === 'universe'), 'four ordered universe-time seasons required');
  require(catalog.weather.length <= 2 && catalog.weather.length > 0, 'weather budget is one or two entries');
  for (const entry of allEntries(catalog)) {
    if (entry.presentation) {
      require(typeof localization[entry.presentation.name_key] === 'string', `missing localized name for ${entry.id}`);
      require(typeof localization[entry.presentation.summary_key] === 'string', `missing localized summary for ${entry.id}`);
    }
    if (entry.origin_id) require(entries.has(entry.origin_id), `missing origin ${entry.origin_id}`);
  }
  const factIds = new Set(catalog.canonical_source_facts.map((fact) => fact.id));
  for (const actor of [...catalog.champions, ...catalog.ghosts, ...catalog.bosses]) {
    require(!actor.observation_contract || !/hidden/i.test(actor.observation_contract), `${actor.id} must not read hidden state`);
    for (const id of actor.inherited_identity.source_fact_ids) require(factIds.has(id), `${actor.id} has an unbound inherited identity`);
    require(/exactly/.test(actor.inherited_identity.rule), `${actor.id} must preserve identity exactly`);
  }
  for (const route of catalog.routes) {
    require(route.metrics.added_axis_steps === 1 && route.x5_consequence.from === 0 && route.x5_consequence.to === 1 && route.x5_consequence.disclosed_before_commit, `${route.id} must operationalize x5 before commit`);
    require(entries.has(route.recovery), `${route.id} recovery route missing`);
  }
  for (const tell of catalog.tells) require(tell.color_only === false && tell.modalities.length >= 3, `${tell.id} is color-only or inaccessible`);
  const kit = catalog.champions[0].kit;
  require(JSON.stringify(Object.keys(kit).sort()) === JSON.stringify(['D', 'E', 'F', 'Q', 'R', 'W']), 'Q/W/E/R/D/F slots must be fully declared');
  for (const [slot, declaration] of Object.entries(kit)) require(declaration.state === 'reserved' ? !('content_id' in declaration) : declaration.state === 'active' && entries.get(declaration.content_id)?.implemented === true, `${slot} is unimplemented or falsely active`);
  require(catalog.aftermath_choices.length === 2, 'exactly two aftermath choices are required');
  for (const choice of catalog.aftermath_choices) {
    require(choice.explicit_player_choice === true && choice.inference_allowed === false, `${choice.id} must never be inferred`);
    for (const fact of choice.precondition_fact_ids) require(factIds.has(fact), `${choice.id} lacks causal precondition`);
    require(new Set(choice.consequences.map((item) => item.kind)).size === 3, `${choice.id} must bind faction, roster, and scar consequences`);
    for (const item of choice.consequences) require(factIds.has(item.source_fact_id), `${choice.id} has an unbound consequence`);
  }
  const phases = catalog.bosses[0].phases;
  require(phases.length === 2 && JSON.stringify(phases.map((phase) => phase.ordinal)) === '[0,1]', 'boss must have two finite ordered phases');
  require(new Set(phases.map((phase) => phase.pressures_tactic)).size === 2, 'boss phases must pressure both tactics');
  for (const phase of phases) require(entries.has(phase.tell_id) && entries.has(phase.counter) && entries.has(phase.recovery), `${phase.id} needs tell, counter, and recovery`);
  const lore = catalog.lore_records[0];
  require(lore.doctrine !== lore.contradiction && lore.doctrine.length > 0 && lore.contradiction.length > 0, 'lore must state a causal doctrine and contradiction');
}

test('D5 authored slice binds the real route constants and canonical consumer facts', () => {
  const { catalog, localization } = load();
  expectValid(catalog, localization);
});

test('strict negative controls reject broken refs, causal aftermath, hidden state, color-only tells, decorative x5, and unimplemented slots', () => {
  const { catalog, localization } = load();
  const cases = [
    ['missing recovery ref', (value) => { value.routes[0].recovery = 'route.d5.missing'; }],
    ['unbound aftermath fact', (value) => { value.aftermath_choices[0].consequences[0].source_fact_id = 'fact.forged'; }],
    ['hidden ghost observation', (value) => { value.ghosts[0].observation_contract = 'observation.hidden-axis'; }],
    ['color-only tell', (value) => { value.tells[0].color_only = true; }],
    ['decorative x5', (value) => { value.routes[0].metrics.added_axis_steps = 0; }],
    ['unimplemented active slot', (value) => { value.champions[0].kit.W = { state: 'active', content_id: 'ability.missing' }; }]
  ];
  for (const [name, mutate] of cases) {
    const broken = clone(catalog); mutate(broken);
    assert.throws(() => expectValid(broken, localization), undefined, name);
  }
});

test('authored order is deterministic and order-sensitive route, season, phase, and choice collections stay canonical', () => {
  const { catalog } = load();
  const first = canonical(catalog);
  const reparsed = JSON.parse(first);
  assert.equal(canonical(reparsed), first);
  assert.deepEqual(catalog.routes.map((route) => route.canonical_route_id), [1000, 2000]);
  assert.deepEqual(catalog.seasons.map((season) => season.ordinal), [0, 1, 2, 3]);
  assert.deepEqual(catalog.bosses[0].phases.map((phase) => phase.ordinal), [0, 1]);
  assert.deepEqual(catalog.aftermath_choices.map((choice) => choice.id), ['aftermath.d5.keep-watch', 'aftermath.d5.open-ledger']);
});
