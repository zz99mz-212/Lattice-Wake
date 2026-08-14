# RGBA PNG writer v1

`RgbaPngWriterV1` is the bounded derived-media commit stage for the capture
pipeline. It consumes an already validated
`RgbaCaptureAnalysisReceiptV1`, the caller-owned source RGBA rows, and an
explicit source/render/camera/quality binding. It emits a deterministic PNG
in a caller-owned output span only after a complete staged encode succeeds.

The v1 format is deliberately small and auditable:

- RGBA8, non-interlaced PNG at no more than 1280×720;
- PNG filter byte zero for every row;
- zlib with deterministic stored DEFLATE blocks (at most 65,535 raw bytes per
  block), with checked LEN/NLEN and Adler-32;
- big-endian IHDR/IDAT/IEND lengths and CRC-32 checksums;
- no filesystem, heap allocation, global state, or dependency on a platform
  image library in the core writer.

The analysis receipt's active-row hash is recomputed before encoding. Padding
bytes in a strided source buffer are not written to the PNG, matching the
analysis contract. The receipt binds source generation/tick/hash, projection,
renderer, camera, quality, source stride/size, the analysis receipt digest,
encoded size, and encoded FNV digest. A stale or tampered analysis receipt,
source hash, or binding fails before the staging buffer is touched.

Atomicity is provided by two disjoint caller-owned buffers: `scratch` is the
staging area and `output` is the commit destination. Input, scratch, and output
overlap is rejected. All validation and encoding failures leave output and the
published writer receipt unchanged. Cancellation is sampled before work,
while hashing, at block boundaries, during each bounded block, and immediately
before commit. Once the final copy begins it is an indivisible commit phase;
the cancellation flag cannot retract a complete PNG.

The core has no semantic or visual authority. A valid PNG proves only that the
derived RGBA bytes were serialized losslessly and were bound to the supplied
analysis/runtime identities. It does not prove object identity, depth,
occlusion, temporal stability, visual similarity, marketing eligibility, or
that the capture came from a real device. Those claims remain separate
runtime/package gates.

The focused test includes an independent stored-block decoder and checks exact
row-for-row round-trip, deterministic bytes across repeated encodes, receipt
tampering, stale bindings, source-hash changes, capacity, cancellation,
overlap, bad signature, CRC, truncation, color type, stored-block length, and
Adler-32 corruption. Root integration should add
`rgba_png_writer_v1.cpp` to the capture library and register
`rgba_png_writer_v1_test.cpp` as a focused test; this lane intentionally does
not edit the shared CMake surface.

