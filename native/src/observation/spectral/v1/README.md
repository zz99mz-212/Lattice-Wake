# Relativistic spectral observation v1

This directory contains the bounded, derived observation adapter for
Universe-native light and sound-like wave receipts. It is deliberately not a
transport solver or a simulation subsystem: the caller supplies copied law,
metric, proper-time, basis, emitter, observer, material, portal, path, and
semantic receipts. The adapter validates that all heads and identities agree,
then derives observer-local arrivals.

The V1 calculation is fixed-point and sparse:

- at most 128 active paths, 64 spectral bands, and eight fixed interactions per
  path;
- work is linear in active paths times bands (the interaction count is a fixed
  contract constant), with no dense D-dimensional allocation;
- dimensional spreading uses the admitted `D - 1` transverse factors, so the
  adapter never copies a 3D inverse-square constant into D4-D12;
- relative motion produces a bounded rational Doppler ratio, while material
  absorption, scattering, occlusion, portal transmission, causal delay, and
  higher-axis projection remain visible in the receipt;
- acoustic paths require an admitted supporting medium. A named instrument
  conversion is a separate mode and still requires the Universe field head;
- critical semantic identities are copied alongside radiance. Caption, visual,
  pattern, audio, and haptic IDs are never reconstructed from color.

## Möbius codec hand-off

`MobiusBindingV1` is the presentation hand-off to the existing
`codec::mobius`/LSC contracts. An integration owner should map:

1. `SpectralBasisReceiptV1::band_count` and ordered band centers to
   `codec::mobius::SpectralBasisV1` channels. The procedural seed, generation,
   and digest remain in the observation receipt and in the codec provenance
   record.
2. `MobiusBindingV1::topology` to `codec::mobius::TopologyV1`. A planar
   observation maps to `Planar`; a Mobius observation maps to `Mobius` only
   when both spectral and spatial children carry the reflected seam and the
   enabled half-twist.
3. `SpectralArrivalV1::spectral_orientation` to the transform traversal's
   seam orientation. The codec may apply its existing conjugation/phase policy
   after this receipt; it must not invent a twist that the Universe receipt did
   not admit.
4. `SpectralArrivalV1::projected_direction_q30` and
   `spatial_orientation` to the spatial child stream. This is a copied observer
   projection, not a second coordinate authority.
5. `aggregate_band_energy_q30` to a linear spectral frame only after the
   caller has attached the observation receipt digest. Semantic cue records
   travel beside the frame and are not placed in lossy color channels.

For audio, the same hand-off maps to
`codec::mobius::AudioTimeFrequencyMetadataV1`: the spectral child is the
frequency-basis identity, the spatial child is the projected-direction basis,
and `SpectralArrivalV1::arrival_tick` remains the causal arrival boundary for
the audio block. The audio renderer may bend timbre, phase, and apparent
direction at the seam, but it must retain the copied cue IDs and must not fill
an absent acoustic medium with synthetic sound. Video and audio therefore
share one Mobius receipt while keeping separate codec buffers and quality
budgets.

The eventual adapter can construct a `codec::mobius::FrameLayoutRequestV1`
and invoke `lsc_spectral_transform_v1` on caller-owned scratch. That integration
belongs in the codec/render owner and should be guarded by exact orientation,
basis-digest, cancellation, and CPU parity tests. No codec frame, audio buffer,
or rendered pixel is allowed to become a canonical law or gameplay authority.

## Fidelity tiers

Consumer and prosumer callers use the same arrivals and semantic IDs. A higher
detail tier may refine the number of admitted bands, path interactions, or
downstream codec samples only when it remains within the receipt's fixed
limits and does not alter causal arrival, orientation, semantic identity, or
replay inputs. GPU/ SIMD work is an optional consumer of this copied output;
the scalar path remains complete and authoritative for the observation product.
