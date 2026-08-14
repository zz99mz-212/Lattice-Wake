# Acoustic law / medium transport v2

This directory is an **E1 proposal and focused CPU-reference fixture**, not a
canonical simulation authority, production audio runtime, calibrated physical
dataset, or release claim. It consumes copied metric, frame, proper-time,
medium, material-evolution, topology, source, and sparse-path receipts. It
publishes copied observations only. No function here advances a universe tick,
changes matter or isotope populations, emits an audio buffer, or owns a device.

## Reference model

V2 makes the narrow analytic model explicit so a later solver can replace it
behind parity tests:

- Path work is sparse and bounded: at most 16 paths, 256 total coordinate-axis
  ray-tube steps, 16 reviewed bands, 16 media, and 8 Möbius seams. Operational
  dimensions are D4-D12. Distance is a producer-resolved proper spatial length
  tied to a positive diagonal metric receipt; vectors are expressed in a
  receipt-bound signed-permutation frame.
- Active paths partition a single emission with positive parts-per-billion
  shares that sum exactly to one billion. Fixed-point allocation floors every
  non-final share and assigns the rounding residue to the final stable path;
  multiple propagation alternatives therefore cannot duplicate source energy.
- A stationary-medium step uses `delay = distance / sound_speed`. A uniform
  moving medium uses the convected characteristic speed
  `sound_speed + flow dot direction`. Source/observer motion uses the matching
  one-dimensional analytic Doppler ratio. Nonuniform flow, turbulence,
  refraction, nonlinear acoustics, and shock propagation are out of scope.
- Each band supplies reviewed absorption and dispersion coefficients. The E1
  absorption operator is deliberately a fixed-point piecewise-linear segment
  retention, not an implementation or reproduction of ISO 9613-1. Coefficients
  are inputs; this repository embeds no standards table. Per-band dispersion
  is a deterministic additional delay.
- A material interface derives the normal-incidence energy reflection ratio
  `((Z2-Z1)/(Z2+Z1))^2`; transmission is its exact residual. Boundary loss is
  removed first, then caller-reviewed scattering and diffraction shares split
  transmitted ray-tube energy. Every integer rounding residual remains in the
  continuing branch, so received + absorbed + reflected + scattered +
  diffracted energy equals emitted energy exactly.
- Material age and decay are external inputs. Receipt-bound density,
  impedance, and absorption scaling can affect the acoustic observation, but
  v2 never computes decay, changes material age, or treats acoustic damping as
  radioactive/material decay.
- Universe delay is converted to observer proper-time delay with a bounded
  rational rate receipt. All arithmetic and digests use explicit integer
  encodings; native object padding and floating-point state are excluded.

The admitted E1 Möbius seam is an orientation-reversing half twist with one
longitudinal and one reflected active axis. Scalar pressure energy is invariant,
the vector direction is acted on by the reflection Jacobian, and spectral phase
is conjugated. The validator requires order two, unit energy scale, scalar sign
`+1`, and the reflection sign `-1`. Two wraps therefore restore direction and
phase, while DC and Nyquist-invariant bands require zero phase. The public digest
is mutation evidence only: this directory does **not** provide a non-forgeable
production topology issuer.

## Determinism and resources

`transport_acoustics_v2` is allocation-free. The caller supplies at least one
scratch entry per admitted band. Work is O(total steps × bands), memory is
O(bands + paths × bands), and both are version-bounded. Cancellation is polled
in stable path/step order. Scratch is expendable; the observation output is
copy-committed only after the entire batch succeeds. Work-budget exhaustion,
cancellation, bad provenance, invalid topology, overflow, or undersized scratch
leave the caller's output byte-for-byte unchanged.

The E1 signed coordinate-axis tangent restriction avoids tolerance-dependent
normalization and square roots. It is intentionally narrower than a future
general geometric-acoustics path solver. GPU placement, SIMD, precomputed
propagation fields, UTD diffraction, HRTFs, convolution, audio-thread
scheduling, measured device performance, and C#/C ABI publication are not
implemented here.

## Research basis and data boundary

The contract shape was informed by primary/official source descriptions, not by
copying formulas, tables, code, or protected test data:

- [ISO 9613-1](https://www.iso.org/standard/17426.html) identifies atmospheric
  absorption as frequency-, temperature-, humidity-, and pressure-dependent.
  V2 therefore types those state variables and keeps the actual band
  coefficients external and provenance-bound.
- [NIST: Speed of Sound as a Thermodynamic Property of
  Fluids](https://www.nist.gov/publications/speed-sound-thermodynamic-property-fluids)
  supports treating sound speed as a medium thermodynamic property rather than
  a universal constant. No NIST tabulation is bundled.
- [NASA TM 85982](https://ntrs.nasa.gov/citations/19840022818) describes the
  uniform-mean-flow convected wave equation and impedance boundary conditions;
  V2 implements only the declared uniform, coordinate-axis analytic subset.
- [Steam Audio simulation architecture](https://valvesoftware.github.io/steam-audio/doc/capi/simulation.html)
  separates direct occlusion/transmission, reflections, and pathing and keeps
  heavy simulation away from the audio callback. V2 likewise remains an
  observation producer with no audio-thread or device ownership.
- [Microsoft Research Project
  Triton](https://www.microsoft.com/en-us/research/project/project-triton/)
  documents a precomputed wave-acoustics option. V2 contains no Triton data or
  implementation; the reference only motivates keeping future sparse/hybrid
  accelerators behind the same copied-observation boundary.

The synthetic values in the test are arithmetic fixtures, not named-material
records and not evidence of physical accuracy. A production lane still needs a
rights-reviewed dataset, model validation against measurements, uncertainty
propagation, general path physics, matched CPU/GPU parity, named consumer and
prosumer measurements, and integration through the canonical simulation and
audio observation boundaries.
