# D4 projection-to-render adapter

This source-local Safe-tier adapter is the first bounded native integration
from the deterministic D4 simulation through `ProjectionFrameV1` to the CPU
offscreen renderer. It is not a device backend, public ABI, C# pixel bridge,
or graphics-quality claim.

The simulation remains the sole authority. The adapter consumes only public
copied snapshots, canonical base-state images, and the pure transition preview.
Its owner must serialize a call with simulation ticks and imports. It rebuilds
the fixed D4 environment to validate compatibility; the rebuilt environment is
never published as a second mutable universe.

All source records and the one-shot projection are private candidates. The CPU
renderer writes a private 320x180 RGBA image. The adapter rechecks the native
tick and canonical hash after rendering and only then copies rows into the
caller-owned target. Validation, projection, cancellation, resource failure,
or a changed source therefore leaves the caller's bytes unchanged.

Stable topology edge IDs, stable actor spawn identities, and the seam ID cross
the projection boundary. Presentation generations, projection hashes, and
pixel hashes are correlation/divergence witnesses only. Projected actor overlap
is explicitly `CollisionBasisV1::None` and never becomes gameplay collision.

Extraction and conversion are linear in the admitted local topology, actors,
cues, and previews. Raster cost is `O(pixels + records + fragments)`. The
fixture admits two ordinary edges, two actors, and at most one portal preview;
it never scans a dense four-dimensional volume. GPU and C# consumption remain
later consumers behind separately versioned contracts.
