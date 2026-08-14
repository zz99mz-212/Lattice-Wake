# CPU render core (REN-001A)

This directory is a source-local E1 reference and recovery path. It is not a
graphics-device backend and does not claim Vulkan, SPIR-V, HDR, player-journey,
or packaged-game evidence.

## Authority boundary

`FrameInput` is an immutable, copied consumer record. It deliberately contains
no simulation pointer, command callback, entity mutator, canonical hash field,
or universe coordinate authority. A future projection adapter may translate a
versioned `ProjectionFrame` into these records, but this core cannot alter that
frame or feed render completion back into gameplay. `TripleFrameQueue` owns its
copies for exactly this lifetime separation.

## Deterministic bounded contract

- Pass and resource ids are dense canonical indices. Dependencies and resource
  declarations are strictly increasing.
- The compiler adds a conservative per-resource access chain to the explicit
  DAG. Compilation is `O(P + E + U + R)` time and memory, where `U` is all
  declarations and commands. This is linear in the complete graph input (and
  therefore no worse than the requested resource-sort ceiling); it performs no
  pass-pair or resource-pair scan.
- Reads require initialization. Transients require an explicit release;
  external outputs require a write. Cross-pass write hazards emit barriers.
- The CPU raster path validates already canonical `(layer, stable_id)` records,
  culls them in one traversal, and rasterizes solid rectangles into private
  tightly packed RGBA8 scratch. Cost is `O(pixels + records + fragments)`;
  projection-record traversal/culling is `O(records)`. Fragment and memory
  budgets are explicit and hardware-configurable, not gameplay-world caps.
- The compiler, queue, and renderer are single-owner objects. They contain no
  worker pool or hidden asynchronous authority; a future scheduler may place
  independent work around them while serializing each instance.
- The fixed three-slot queue reports backpressure instead of overwriting work.
  Resize advances an epoch and invalidates every outstanding lease. Frame ids
  must increase within an epoch. Queue storage grows only with submitted data;
  it does not pre-reserve all three configured maxima.
- Validation failure, cancellation, overflow, or fragment-budget exhaustion
  leaves the caller's output untouched. The final row copies are the sole
  commit point.

The default limits are conservative safety defaults. A platform profile may
raise them based on measured memory and frame-time budgets; world content must
instead be projected, culled, streamed, or chunked before submission.

## Rollback and next consumer

Rollback is removal of `native/src/render/core` and `native/tests/render/core`;
no shared manifest, ABI, simulation, projection, or package file is changed.
Root must add a dedicated build target before this can become integrated E2
evidence. A later projection adapter and device backend should parity-check
RGBA/hash fixtures against this CPU implementation without making it a second
simulation authority.
