# Vulkan 1.3 offscreen candidate (REN-001)

This directory is a bounded device-backend proof, not the renderer authority or
a production graphics claim. The deterministic simulation remains authoritative.
The backend consumes only immutable `render::core::FrameInput` records and
produces a private 320x180 RGBA8 presentation candidate. It has no simulation,
projection, command, replay, save, swapchain, window, or C# access.
The implementation was written independently for this repository from the
local render contract and public Vulkan/SPIR-V interfaces; no New Horizons or
other external implementation source was copied.

## Correctness and placement

`CpuReferenceRenderer` is the correctness and recovery baseline. Rectangle
records must already be in canonical `(layer, stable_id)` order. Vulkan assigns
the record index as an ordering key, rasterizes coverage with `atomicMax`, then
resolves pixels in a second dispatch. The result is independent of workgroup
completion order. Work is `O(records + fragments + pixels)`, with fixed caps of
4096 records, 16,777,216 fragments, 16 MiB device allocation and one second per
submission by default. The proof owns one queue and executes synchronously; it
does not create threads or a second scheduling authority.

The backend allocates three host-visible coherent buffers per candidate frame:
packed immutable records, one 32-bit winner key per pixel, and one 32-bit RGBA
word per pixel. The caller target is unchanged until validation, dispatch,
synchronization, readback and the final cancellation check all succeed. Vulkan
errors, timeouts, cancellation and injected device loss discard the candidate.
`render_with_fallback` then repeats the same immutable frame through CPU.
Admission charges the driver's actual aligned memory requirements before each
allocation and reports both candidate-owned host bytes and device allocation
peak; logical buffer lengths cannot hide alignment overhead.

Capability never enables Vulkan. `PlacementEvidence` must bind the exact
vendor/device/driver/API tuple, source-built module hash, and canonical hash of
the 320x180 frame's every draw field; contain at least 100 samples and exact
RGBA parity; account for
compile/warm-up/upload/synchronization/readback; and show GPU total-path p95
strictly below CPU p95. Missing/stale evidence or a tie selects CPU.

Cancellation is checked before resource work, before submission, after the
bounded fence wait, and before commit. Vulkan has no portable mid-dispatch
preemption contract; cancellation after submit waits for the bounded unit and
discards it. A real `VK_ERROR_DEVICE_LOST` and both deterministic injection
points map to the same discard/fallback path.

## Shader and reproducibility

Human-readable `shaders/render/rect_raster.comp` is authoritative. Generated
SPIR-V is not committed. Build and validate an ephemeral module with:

```sh
tmp_dir=$(mktemp -d /tmp/lattice-render-vk.XXXXXX)
bash shaders/render/build_spirv.sh "$tmp_dir/rect_raster.spv"
```

The recipe fixes Vulkan 1.3, optimization, compute stage and locale, validates
the result, and prints source/module SHA-256 plus compiler/validator versions.
The runtime additionally receipts an FNV-1a module identity.

The current proof cleanly links the system Vulkan loader. CPU-only integration
must place this object in an optional backend library and avoid loading it in
Safe/headless mode. Root owns that CMake boundary. A later production backend
should dynamically load Vulkan if packaging cannot guarantee that separation.

## Evidence boundary and rollback

Host policy tests are E1. A named-device parity run is E2 for this isolated
backend only. The benchmark can provide E4 for exactly one fixed record shape;
it cannot generalize placement to other scenes, resolutions, devices, thermal
states or builds. Swapchain, resize, validation-layer, true device-loss,
cross-vendor, memory-pressure, player-journey and package evidence remain open.

Rollback removes this directory, `native/tests/render/vulkan`,
`shaders/render`, and `benchmarks/render`; no shared authority or manifest is
changed.
