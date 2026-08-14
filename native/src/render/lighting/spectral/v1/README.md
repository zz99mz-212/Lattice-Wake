# Spectral Möbius PBR transport v1

This directory contains an isolated consumer contract for high-fidelity
spectral lighting. It is intentionally not a renderer, a simulation system,
or a second Universe authority.

The request accepts copied, already-admitted records:

- `SpectralBasisV1` is the procedural spectral child and carries bounded
  wavelength quadrature, XYZ coefficients, generation, and seed identities.
- `UniverseSpectralObservationV1` is a copy of a universe-native observation
  at the authority boundary. It carries law/basis/Möbius identities and
  accessibility semantic-cue bits.
- `SpectralMaterialV1` combines the existing versioned PBR source with bounded
  per-band albedo, absorption, scattering, and emission.
- `LightPathReceiptV1` carries the admitted high-dimensional direction,
  throughput/transmittance, distance, and explicit Doppler/redshift inputs.
- `MobiusColorFieldDescriptorV1` is a physical one-half-twist strip
  parameterisation. At `u=1` the seam maps to `u=0`, reverses `v`, and changes
  orientation. Sampling is O(1), so the strip is not expanded into a dense
  world grid.

The CPU reference validates every receipt before work begins, evaluates a
bounded GGX-style BRDF plus BTDF and medium absorption/scattering/emission,
and converts the selected spectral bands to HDR XYZ and linear RGB. It uses a
sparse nested loop over active lights and visible material samples. Adaptive
quality only removes non-semantic spectral bands; every semantic band and
every visible material remains present. If the semantic set cannot fit the
declared work budget, the call fails closed.

`transport_v1` uses a private candidate and one final move-commit. Cancellation,
deadline expiry, validation failures, energy violations, or allocation errors
leave the caller's output untouched. The `cpu_reference` and
`sparse_linear_in_lights_materials` receipt fields are evidence labels, not a
claim that a GPU path exists.

## GPU integration outline (not implemented here)

The eventual Vulkan/SPIR-V consumer should be a separate adapter owned by the
render backend integration. It must:

1. validate the same request on CPU and pin the basis/Möbius/path digests;
2. upload immutable structure-of-arrays buffers for selected bands, materials,
   paths, and direction bases;
3. dispatch one work item per `(visible material, active light, selected band)`
   with checked 64-bit work-count arithmetic;
4. use deterministic fused-operation policy documented in the GPU receipt and
   compare a sampled frame against this CPU reference within a declared error
   envelope;
5. preserve all semantic bands/material outputs and fall back to this CPU
   path on missing features, device loss, transfer/synchronisation failure, or
   receipt mismatch; and
6. publish only after a copy-commit of the complete output and matched
   noncanonical presentation receipt.

No GPU upload, shader, device timing, hyper-realism, or consumer-device
performance claim is made by this isolated contract.
