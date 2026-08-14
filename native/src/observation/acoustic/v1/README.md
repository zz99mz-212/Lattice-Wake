# Dimensional acoustic observation v1

This directory is an isolated, deterministic CPU/reference observation lane.
`acoustic_observation_v1.hpp` defines copied value records for an observer,
Universe-law validation receipt, metric/spreading receipt, material/medium
receipts, causal propagation receipt, boundary/seam receipts, and sparse
emitter paths. `acoustic_observation_v1.cpp` validates the complete packet and
publishes a candidate output only after every path is ready.

## Contract behavior

- D4 through D12 are literal supported dimensions. Active metric coefficients,
  disclosed axes, path tangents, and output direction records are validated
  against the selected dimension; inactive axes must remain zero.
- Ordinary pressure, surface, and phonon paths require an admitted material
  medium. Vacuum cannot carry ordinary sound. A named field can be used only
  through an explicit field-conversion mode and energy identity.
- Arrival ticks are the maximum of the causal propagation lower bound and the
  finite route travel time (including boundary/portal transit). A future or
  unreachably causal path is rejected; the output never backdates an arrival.
- Spreading is read from the metric receipt's declared law and exponent. The
  implementation does not select a three-dimensional inverse-square rule.
  Metric distance, declared route length, per-band absorption, occlusion,
  boundary transmission, reverb, Doppler shift, and the law's exact proper-time
  rate are emitted as copied observations.
- Reflected seam/portal orientations toggle the spatial orientation and
  conjugate the band phase. Möbius metadata is validated with the existing
  codec contract and is copied into the output; codec object summaries are
  bounded to the codec's eight-object descriptor while all semantic objects
  and accessibility equivalents remain in the observation output.
- Every path emits a semantic object plus caption, visual, and haptic IDs.
  Critical paths cannot omit any equivalent. These IDs are identity links,
  not text/audio asset lookups.
- The hot path is bounded by active paths, their boundary hops, bands, and the
  fixed maximum of twelve axes. It uses fixed arrays, no allocation, a scalar
  CPU reference, and cancellation/deadline polling with copy-commit semantics.

## Integration map

The intended authority/consumer flow is:

```text
Simulation tick / universe-law authority
  -> copied law + metric + material + causal + boundary receipts
  -> observation builder acquires disclosed sparse emitter paths
  -> build_observation_v1 (this lane, no canonical mutation)
  -> semantic acoustic objects + caption/visual/haptic equivalents
       |-> spatial audio presentation / device fallback
       |-> spectral-spatial Möbius codec metadata
       |-> player accessibility UI and haptic adapter
       `-> bounded AI/player observation consumer
```

The future Simulation integration must acquire the packet at one canonical
tick, pin the source-state digest, and treat a rejected or cancelled build as
no observation. It must not pass canonical pointers, PCM buffers, renderer
handles, or codec storage through this API. Audio/device failure remains a
presentation failure and cannot affect simulation state. A future GPU/DSP
accelerator may consume this exact copied result only after parity, total-path,
memory, synchronization, and named consumer/prosumer measurements pass; the
scalar lane remains the correctness fallback.

## Evidence boundary

The focused test covers D4-D12 admission, exact law-receipt revalidation,
medium/vacuum rules, finite causal delay, metric spreading, Doppler and
proper-time transforms, absorption/occlusion/reverb, reflected Möbius seam
orientation, caption/visual/haptic equivalence, cancellation/deadline/work
budgets, atomic rejection, deterministic rebuild, and ordering negatives.
Strict GCC/Clang and ASan/UBSan builds pass for this isolated lane. This is
source plus focused correctness evidence (E1); it is not yet an integrated
Simulation/audio-device journey, a measured DSP/GPU promotion, or release
evidence.

