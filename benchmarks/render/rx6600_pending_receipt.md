# RX6600 Vulkan offscreen receipt

Status: pending root-owned device execution; no acceleration claim.

Environment discovery on 2026-08-13 identified:

- Vulkan loader/headers: 1.4.313
- Device: AMD Radeon RX 6600 (RADV NAVI23), vendor `0x1002`, device `0x73ff`
- Device API: 1.4.318
- Driver: Mesa RADV 25.2.8 (`25.2.8-0ubuntu0.24.04.2`)
- Shader compiler: shaderc/glslc 2023.8 build dated 2025-04-29
- Validator: SPIRV-Tools 2026.2 build dated 2026-04-29
- Workload: 320x180 RGBA8, 64 deterministic rectangles, 20 warm-up and 200
  measured frames, synchronous single queue, host-visible coherent buffers

These are capability/settings facts, not runtime proof. Root must attach the
unaltered JSON emitted by `vulkan_offscreen_benchmark` before this receipt can
admit GPU placement. If the command is skipped, fails parity, or reports a GPU
p95 greater than or equal to CPU p95, the result remains CPU-only.
