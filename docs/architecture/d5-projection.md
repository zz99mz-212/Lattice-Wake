# D5 semantic projection contract

`D5-PROJ-001` gives a presentation layer a bounded, copied explanation of the
live D5 campaign. It does not render a five-dimensional volume, own a camera,
or issue an intent. The native `Simulation` remains the sole campaign and
topology authority.

## Why D5 needs its own disclosure

The fifth operational axis (`x5`) is the Counterfold pursuit-phase: moving
through it selects an adjacent causally distinct pursuit phase while `x1`–`x4`
remain spatial coordinates. It is gameplay state, not a shader effect or a
decorative fourth colour channel. A D5 view must therefore disclose all five
coordinates even if only three can be placed on the screen at once.

`D5CampaignProjectionSnapshotV1` copies, rather than points at:

| Material | Source read | Consumer use |
| --- | --- | --- |
| D5 phase, tick, canonical head, selected route, step and transit phase | `Simulation::campaign_snapshot()` | invalidate an old player view before intent submission |
| Five coordinate values and `x5` phase role | `campaign_snapshot().d5` | coordinate labels and hidden-axis explanation |
| Route identities, costs, risk, ordinary steps and timing | `Simulation::d5_route_previews()` | route comparison without a second route solver |
| Selected, presently legal seam arrival | `Simulation::preview_d5_seam(route_id)` | arrival/timing/energy warning before commit |
| D4 predecessor digests, policy digest and worldgen evidence head | `campaign_snapshot()` | provenance and diagnostic correlation only |

The contract uses only these public value-returning reads. It does not inspect
the D5 policy, seam registry, D4 anchor, actor storage, or canonical pointers.
There is no dense `5D` allocation: the image has exactly five axes and the
native maximum route-preview count. Its size is statically capped at 8 KiB.

## Authority and freshness

The caller supplies both the expected campaign hash and expected D5 authority
head. A mismatch fails before publishing. The builder reads a starting snapshot,
constructs a local value image, then takes a second snapshot and compares every
disclosed authority/session field. If anything changed, it returns
`SourceChanged` and leaves the caller's old output unchanged. The simulation
owner serializes campaign reads with intents, as it does other native read
surfaces; the final check protects future callers that add concurrent routing.

The output records the source tick and a noncanonical `tick + 1` generation
stamp. That stamp is only a consumer invalidation token, never a new simulation
clock or input to canonical hashing.

## Accessibility contract

Every semantic event carries four stable, asset-free identities:

- text: localized explanation such as “Counterfold pursuit phase”;
- shape: a non-colour route/axis/seam symbol;
- tone: an audio-event identity;
- haptic: a controller-event identity.

A presenter may omit a channel a platform cannot provide, but it must retain
the other identities and cannot replace the underlying facts. The view exposes
five axis labels, the x5 hidden-axis cue, two distinct route cues, selected
route/step state, a seam-arrival cue, and an in-transit cue. Tone and haptic
values are identifiers, not audio samples or device commands.

## Failure and negative controls

The builder is atomic: only `Published` assigns the caller-owned output.
`Cancelled`, `NotInD5`, stale campaign/head, x5-mask ablation, insufficient
route capacity, missing mandatory disclosures, and source change all preserve
the prior image. A seam arrival is only disclosed when the native session has
a ready uncommitted seam preview. During committed transit, the contract states
the phase but does not synthesize an arrival from policy internals.

The focused contract test covers D4 rejection, D4-to-D5 cutover, five-axis and
counterfold disclosure, distinct route cost/timing, canonical nonmutation,
atomic cancellation, x5 ablation, route-capacity/disclosure ablation, stale
route-head rejection after selection, and a ready seam-arrival disclosure.

## Integration boundary

The native build seam is a new static library:

```cmake
add_library(latticewake_d5_campaign_projection STATIC
  src/projection/d5_campaign_projection.cpp)
target_include_directories(latticewake_d5_campaign_projection PUBLIC src)
target_link_libraries(latticewake_d5_campaign_projection PUBLIC latticewake_sim)
latticewake_warnings(latticewake_d5_campaign_projection)

latticewake_test(d5_campaign_projection_test
  tests/projection/d5_campaign_projection_test.cpp)
target_link_libraries(d5_campaign_projection_test PRIVATE
  latticewake_d5_campaign_projection latticewake_content_catalog)
```

The future Scene3D/interop/C# integration must consume this published copy. It
must not introduce a public ABI field or replicate D5 state until it defines a
versioned ABI and lifetime contract. Gameplay still travels only as legal
`Simulation::submit_d5_intent` calls with a current authority head.
