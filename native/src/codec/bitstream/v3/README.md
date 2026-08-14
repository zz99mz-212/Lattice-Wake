# LSM v3 Möbius spectral-spatial payload

This directory is an additive v3 contract.  It does not alter the LSC v1/v2
headers, chunk IDs, payload bytes, or decoder behavior.  The v3 stream joins a
lossless spectral/color coefficient plane and a lossless audio time-frequency
coefficient plane under one topology and one content identity.

The executable authority remains the existing
`codec/mobius/mobius_topology_v1` and
`codec/transform/lsc_spectral_transform_v1` contracts.  Each tile invokes the
v1 transform independently with a Mobius traversal shape.  A one-row edge
tile is explicitly zero-padded to two coded rows before transformation; the
tile header records both actual and coded extents, so padding is never exposed
as a sample.  The half-twist is therefore real metadata and executable
behavior, not a palette or shader convention.

## Fixed wire layout

All integers are unsigned/signed little-endian fields at the offsets below.
The stream is bounded before any payload allocation or transform call.

| region | size | rule |
| --- | ---: | --- |
| header | 320 | `LSM\x1a`, major 3, minor 0; offsets are contiguous |
| metadata | 160 | 64-byte exact color record + 96-byte audio record |
| basis | 16 + 32×color-channel-count | v1 spectral basis identities/supports |
| tiles | variable | 96-byte tile header followed by raw int32 LE coefficients |
| index | 32 + 64×tile-count | fixed-size sequence index, sorted and contiguous |

The header pins topology, seam orientation, independent color/audio phase
policies, color model/transfer/primaries/white point, luminance quantizers,
accessibility cue mask/counts, hidden-axis signature, spectral/spatial/object
basis identities, and all extents.  The metadata and basis bytes have a
semantic SHA-256.  The complete stream has a second SHA-256 computed with its
own digest and the header CRC zeroed.  Header, index, tile header, and tile
payload CRC32C values are checked before publication.

No compression-ratio claim is made.  v3 is deliberately lossless-first and
uses the v1 transform as the bounded coefficient predictor.  The format may
add a separately versioned compressed profile only after a matched error and
resource proof.

## Transaction and complexity contract

`encode_v3` writes only caller-provided staging until every tile, digest, CRC,
and final cancellation poll succeeds; it then copies the committed bytes to
the output span and commits the receipt.  `decode_v3` follows the same rule for
the color and audio output planes.  A failure, cancellation, deadline, hostile
header, bad CRC, bad SHA, or transform rejection leaves published outputs and
receipts unchanged.  The caller owns all spans and must provide three reusable
int32 work buffers (tile input, coefficients, transform scratch).

Tile traversal, transform, CRC, and identity work are O(N) in the number of
coefficients.  `seek_tile_v3` performs a fixed-size direct index lookup (O(1));
with `verify_tile=true` it additionally checks only the selected tile's header
and payload CRC.  Full SHA/index verification remains the responsibility of
`decode_v3`.

The default caps are 12,288×6,480 color, 4,096×4,096 audio bins, 64 channels,
4,096 tiles, 64 MiB stream, 128 MiB decoded coefficients, 16 MiB per tile, and
64 MiB reusable workspace.  Callers may lower these values but cannot raise
the contract maxima.

## Future CMake and consumer integration

The root integration owner should add the new source to the existing codec
target after this isolated test passes:

```cmake
target_sources(latticewake_spectral_codec PRIVATE
  src/codec/bitstream/v3/lsc_mobius_payload_v3.cpp)

latticewake_test(lsc_mobius_payload_v3_test
  tests/codec/bitstream/v3/lsc_mobius_payload_v3_test.cpp)
target_link_libraries(lsc_mobius_payload_v3_test
  PRIVATE latticewake_spectral_codec)
```

The consumer order is: validate a `PayloadPlanV3` against the device/session
resource envelope; allocate caller staging/workspace; encode or parse with
`decode_v3`; use `seek_tile_v3` only for an independently CRC-checked tile
window; then hand the resulting canonical planes to the projection/audio
consumers.  No render frame, audio view, or procedural color palette may
become a second universe authority.  Device code must retain the CPU v3 path
as the correctness fallback and report measured transfer, synchronization,
memory, and I/O costs before selecting a GPU codec accelerator.
