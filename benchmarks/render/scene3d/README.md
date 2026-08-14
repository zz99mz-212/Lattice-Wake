# Scene3D Vulkan candidate

This benchmark compares the authoritative CPU Scene3D renderer with the
optional Vulkan 1.3 compute candidate on the exact same immutable projection
frame, camera, tier, RGBA target and depth target.

The receipt includes pipeline initialization/compile, warm-up, projection
packing/upload, dispatch/synchronization, readback/verification, total path
tails and host/device memory. Promotion is fail-closed and exact-workload only:
RGBA and depth must match for at least 100 samples and the compile-amortized GPU
p95 must be lower than CPU p95. CPU wins ties. The GPU shaded-fragment counter
is explicitly excluded because parallel atomics do not reproduce the CPU
renderer's ordered telemetry counter; that exclusion does not weaken RGBA or
depth parity.

Run `bash benchmarks/render/scene3d/run_rx6600_scene3d_receipt.sh` on the named
RX6600 profile. Absence of float64, int64, 64-bit buffer atomics, Vulkan 1.3,
shader tools, or the named device is an expected CPU-fallback result rather
than evidence of acceleration.

## Current placement decision

The 2026-08-14 RX6600 run proved exact RGBA and depth parity for the bounded
960x540 workload, including perspective and isometric/orthographic negative
controls, every current visual-grammar silhouette and accessibility pattern,
cancellation, invalid capacity, missing-loader CPU fallback, and injected
device loss. It did not prove useful acceleration: CPU p95 was 6.26 ms while
compile-amortized Vulkan p95 was 112.46 ms. Readback/verification alone
averaged 96.04 ms. Therefore the
candidate is not admitted on that exact device/module/workload receipt and the
CPU renderer remains selected. See `rx6600_scene3d_negative_receipt.json`.

This result does not establish that every future Scene3D workload or device is
CPU-faster. It establishes the fail-closed policy: a future device-specific
receipt must repeat exact parity and beat CPU after compile amortization,
packing/upload, dispatch/synchronization, readback, and verification. A
zero-copy presentation path may be a useful future experiment, but it cannot
replace the caller-owned RGBA/depth contract without separate integration and
player-visible evidence.
