import {createHash} from 'node:crypto';
import {GENERATOR_ID, GENERATOR_VERSION, REQUEST_SCHEMA, VALIDATOR_VERSION, internalForTests} from '../src/generator.mjs';

const sha = (text) => createHash('sha256').update(text).digest('hex');

function actor(category, id, motif) {
  return {category, id, motif, tags: ['d4', 'route'], applicability: applicability(), kit: {
    Q: `${id}.q`, W: `${id}.w`, E: `${id}.e`, R: `${id}.r`, D: `${id}.d`, F: `${id}.f`,
  }, tells: [{id: `${id}.tell`, modalities: ['audio', 'shape'], timing_ticks: 30}], counters: [`${id}.counter`]};
}

function applicability() {
  return {minimum_dimension: 4, maximum_dimension: 12, world_ids: [], climate_ids: [], required_axes: []};
}

export function requestFixture() {
  return {
    schema: REQUEST_SCHEMA,
    generator: {id: GENERATOR_ID, version: GENERATOR_VERSION},
    seed: '1844674407370955',
    catalog: {id: 'catalog.test.d4', generation: 7, digest: sha('catalog-v7'), templates: [
      {category: 'lore_motif', id: 'motif.rescue-debt', motif: 'A rescue debt changes every safe return', tags: ['rescue'], applicability: applicability()},
      actor('champion', 'champion.fold-runner', 'A runner maps promises into visible routes'),
      actor('ghost', 'ghost.echo-keeper', 'An echo keeper tests every claimed refuge'),
      actor('boss', 'boss.weather-warden', 'A weather warden binds storms to old orders'),
      {category: 'quest', id: 'quest.open-return', motif: 'A chosen return opens after the warden falls', tags: ['causal'], applicability: applicability()},
      {category: 'weather_arc', id: 'weather.glass-front', motif: 'A forecast glass front moves across the route', tags: ['forecast'], applicability: applicability()},
    ]},
    constraints: {dimension: 4, required_axis: 'x4', axis_effect_material: true,
      world_ids: ['world.d4.beta', 'world.d4.alpha'], climate_ids: ['climate.glass', 'climate.echo']},
    counts: {lore_motif: 1, champion: 1, ghost: 1, boss: 1, quest: 1, weather_arc: 1},
    budgets: {max_nodes: 16, max_edges: 24, max_output_bytes: 65536, max_work_units: 1000,
      max_stream_chunk_nodes: 2, max_active_actors: 4, max_active_tells: 8, max_weather_events: 2},
    sources: [{id: 'source.original-design', license: 'repository-original', digest: sha('source-original'), protected_phrases: [
      'unrelated protected language remains outside the candidate',
    ]}],
  };
}

export function acceptedReview() {
  return {decision: 'accept', reviewer_id: 'designer.ada', review_digest: sha('signed-review-artifact'), validator_version: VALIDATOR_VERSION};
}

export function canonical(value) { return internalForTests.stableText(value); }
