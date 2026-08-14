# ScenePacket Vulkan backend v1

This directory owns a narrow Vulkan 1.3 offscreen presentation candidate. It
dynamically opens the Vulkan loader and explicitly owns its instance, selected
physical device, logical device, compute queue, command pool/buffers, storage
buffers, images and memory, descriptors, fences, shader module and pipeline.
It consumes immutable `ScenePacketV1` and `ExecutableGraphV2` values. It has no
simulation, gameplay, CPU-fallback-selection, swapchain, window, save or replay
authority.

Creation derives memory limits from the selected memory heaps, narrowed by an
optional caller cap, and allocates a fixed LPAL triple frame ring. One warm-up
dispatch performs an exact CPU/GPU byte comparison through a persistent
readback buffer. Successful creation seals LPAL memory. Steady-state submits
create no explicit Vulkan objects or memory, allocate no C++ containers, and
perform no readback. A published opaque image remains leased until the caller
releases its LPAL token; three unreleased images return backpressure.

Resize is fail-closed (`ResizeRequired`) and requires construction of a fresh
backend generation. Invalid packet/graph hashes, resource pressure,
cancellation, deadlines, stale frame identities, device loss, and generation
mismatch never publish an image. A timeout or device loss invalidates the
generation. CPU fallback selection deliberately remains outside this contract.

The compute pass is a deliberately small procedural correctness proof, not a
fidelity claim. It draws deterministic primitive coverage and uses the packet
and graph hashes in the background color. Disc coverage rejects deltas outside
the admitted radius before squaring, keeping the remaining shader arithmetic
inside an exact signed-32-bit domain even for distant projected coordinates.
Build its ephemeral SPIR-V with:

```sh
tmp_dir=$(mktemp -d /tmp/latticewake-vulkan-v1.XXXXXX)
bash native/src/render/backends/vulkan/v1/build_spirv_v1.sh \
  "$tmp_dir/procedural_scene_v1.spv"
```

Generated SPIR-V is not committed. Rollback is removal of this `v1` directory
and its matching test directory; no shared authority or manifest changes.

`shader_identity_v1.manifest` is the source-controlled shader admission
contract. It pins the source and validated module SHA-256 digests, exact glslc
and spirv-val identities, Vulkan target, schema, entry point and workgroup.
The build recipe rejects any drift. Runtime creation independently SHA-256s
the supplied module and accepts only the same compiled contract before opening
the Vulkan loader; LPAL's FNV module field remains supplemental compatibility
metadata rather than identity evidence.
