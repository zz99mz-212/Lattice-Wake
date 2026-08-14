# Spatial audio derived-consumer contract (AUD-001 slice)

## Status and authority

This is an E1 CPU reference slice, not the completed AUD-001 product card. The
canonical simulation and observation authorities copy disclosed facts into
`ListenerRecordV1` and `SourceRecordV1`. `SpatialAudioEngineV1` may turn those
records into samples and semantic cue equivalents; it has no reference back to
simulation state and cannot submit commands. Its hashes are presentation hashes,
never replay or gameplay hashes.

The current source-owned signal path contains no legacy audio, measured HRTF,
impulse-response, Quasar, or third-party dataset. The binaural profile is a
portable parametric reference using bounded interaural level and block-local time
differences. A licensed, provenance-recorded HRTF or convolution dataset can
replace it only behind perceptual, layout, accessibility, resource, and device
tests. The first-order ambisonic output is a portable W/X/Y/Z projection contract,
not a claim of production decoder quality.

## Dimensional and accessibility semantics

Only three declared, signed listener-basis axes feed speaker direction. D4-D12
coordinates remain literal copied coordinates. Disclosed hidden axes select a
stable per-axis tone and haptic cadence; they are not folded into arbitrary 3D
positions. Each semantic record also carries the visible octant, cue kind,
caption, visual cue, haptic pattern, portal destination signature, and whether its
audio voice was rendered or stolen. Accessibility-critical records are rejected
unless caption, visual, and haptic equivalents all exist, and critical voices
cannot be stolen. Mono retains the same cue records and distance treatment.

Occlusion and weather absorption attenuate only presentation. Portal wetness adds
a bounded block-local reflection, while causal-arrival delay offsets the source
inside the copied block. These fields must come from an admitted observation;
audio does not derive new topology, weather, portal, or causality facts.

## Resource and recovery envelope

- At most 48 copied source records enter one call; at most 32 voices render.
- Blocks contain 1-256 frames at 8-192 kHz and 1, 2, 4, or 6 channels.
- Work is `O(S * F)` with fixed-capacity ranking and sample buffers. The render
  call is `noexcept` and performs no dynamic allocation.
- Caller cancellation is polled every 32 frames per voice. Cancellation clears
  the whole block, preventing asynchronous completion order from leaking into
  output.
- Excess records return backpressure. Voice pressure steals the lowest-ranked
  noncritical voice using criticality, priority, event sequence, then source ID.
- Device loss or stale device generation produces silence while preserving
  captions/visual/haptic semantic records. Recovery requires an explicit nonzero
  generation. Neither path affects canonical state.
- A hard sample limiter keeps output in `[-1, 1]` and reports pre-limiter overload;
  this is safety containment, not production loudness evidence.

The SPIR-V receipt is metadata only. `kSpirvSpatialAudioImplemented` is false, so
even a forged all-green capability/parity/benefit receipt selects scalar CPU. A
future accelerator needs an executable implementation plus exact CPU parity and
matched end-to-end device measurements including warm-up, upload, synchronization,
readback, frame tails, peak memory, power/thermal behavior, cancellation, and loss
recovery before that gate may change.

## Integration and promotion gaps

Root must register the sources and focused test in the native build. E2 still
requires real observation/audio-event producers and a device callback without
changing replay hashes. E3 requires headphone, speaker, mono, captions, haptics,
hot-plug, underrun, and accessibility journeys. E4 requires named consumer and
prosumer measurements, including loudness, clipping, loop continuity, channel
mapping, callback tails, and any convolution or accelerator comparison. Original
production audio and any imported datasets additionally require provenance and
release review.
