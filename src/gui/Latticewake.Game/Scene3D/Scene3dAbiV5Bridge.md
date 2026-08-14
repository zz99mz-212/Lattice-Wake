# Scene3D ABI v5 bridge ledger

Status: **design only**. `arena_simulation_abi_version()` currently exposes v4,
and the live managed product consumes only the 320x180 D4 Safe RGBA v3
contract. This document is the additive bridge required before C#/SDL can
consume native `render::scene3d::CpuScene3dRenderer`; it is not an assertion
that v5 exists or that a managed renderer is live.

## Authority and consumer

| Boundary | Authority | Consumer | Rule |
| --- | --- | --- | --- |
| Canonical universe | native deterministic simulation | native projection builder | no presentation write path |
| Disclosed projection | `ProjectionFrameV1` copied into `Scene3dFrameV1` | native CPU/validated-SPIR-V Scene3D renderer | projected overlap remains visual only |
| Scene pixels | native Scene3D output copy | C# reusable `Scene3dFrameUploadBuffer`, then SDL | never reconstructs actor/topology state |
| Camera/quality/accessibility | C# presentation request | native v5 validation/renderer | cannot emit a simulation command |

The selected native source remains `native/src/render/scene3d/scene3d_renderer.hpp`:
it has fixed-capacity projection records, comfort camera bounds, CPU fallback,
and atomic output via native staging/depth buffers. The v5 bridge may expose
only a final RGBA copy and a receipt—not the `Scene3dFrameV1` records, depth
buffer, native pointers, or a shader callback.

## Required additive simulation ABI v5

Add the following declarations to `native/include/arena/simulation.h` and
implement them under the simulation handle lock. All structs are `pack(8)` C
POD. `struct_size` and `abi_version` are mandatory and v5 is additive; v1-v4
remain byte-for-byte compatible.

```c
typedef struct arena_scene3d_capabilities_v5 {
  uint32_t struct_size;                    /* offset 0  */
  uint32_t abi_version;                    /* offset 4  */
  uint32_t maximum_abi_version;            /* offset 8  */
  uint32_t maximum_operational_dimension;  /* offset 12 */
  uint64_t feature_flags;                  /* offset 16 */
  uint32_t minimum_width;                  /* offset 24 */
  uint32_t minimum_height;                 /* offset 28 */
  uint32_t maximum_width;                  /* offset 32 */
  uint32_t maximum_height;                 /* offset 36 */
  uint64_t maximum_rgba_bytes;             /* offset 40 */
  uint32_t supported_detail_mask;          /* offset 48 */
  uint32_t supported_camera_mask;          /* offset 52 */
  uint32_t supported_accessibility_flags;  /* offset 56 */
  uint32_t maximum_frames_in_flight;       /* offset 60 */
  uint32_t preferred_width;                /* offset 64 */
  uint32_t preferred_height;               /* offset 68 */
} arena_scene3d_capabilities_v5;           /* sizeof 72 */

typedef struct arena_scene3d_render_request_v5 {
  uint32_t struct_size;                    /* offset 0  */
  uint32_t abi_version;                    /* offset 4  */
  uint32_t requested_width;                /* offset 8  */
  uint32_t requested_height;               /* offset 12 */
  uint32_t requested_row_stride_bytes;     /* offset 16 */
  uint32_t detail_preference;              /* offset 20 */
  uint32_t accessibility_flags;            /* offset 24 */
  uint32_t camera_projection;              /* offset 28 */
  uint32_t camera_view;                    /* offset 32 */
  uint16_t field_of_view_degrees;          /* offset 36 */
  uint16_t near_plane_units;               /* offset 38 */
  uint16_t far_plane_units;                /* offset 40 */
  uint16_t orthographic_span_units;        /* offset 42 */
  uint32_t cancellation_requested;         /* offset 44 */
  uint64_t camera_id;                      /* offset 48 */
  uint64_t camera_revision;                /* offset 56 */
  uint64_t presentation_revision;          /* offset 64 */
} arena_scene3d_render_request_v5;         /* sizeof 72 */

typedef struct arena_scene3d_render_receipt_v5 {
  uint32_t struct_size;                    /* offset 0  */
  uint32_t abi_version;                    /* offset 4  */
  uint64_t source_generation;              /* offset 8  */
  uint64_t simulation_tick;                /* offset 16 */
  uint64_t canonical_hash;                 /* offset 24 */
  uint64_t projection_hash;                /* offset 32 */
  uint64_t rgba_hash;                      /* offset 40 */
  uint32_t width;                          /* offset 48 */
  uint32_t height;                         /* offset 52 */
  uint32_t row_stride_bytes;               /* offset 56 */
  uint32_t rgba_bytes;                     /* offset 60 */
  uint32_t effective_detail;               /* offset 64 */
  uint32_t effective_accessibility_flags;  /* offset 68 */
  uint32_t segment_count;                  /* offset 72 */
  uint32_t actor_count;                    /* offset 76 */
  uint32_t cue_count;                      /* offset 80 */
  uint32_t portal_preview_count;           /* offset 84 */
  uint32_t reduced_fidelity;               /* offset 88; 0 or 1 */
  uint32_t spirv_dispatched;               /* offset 92; 0 or 1 */
} arena_scene3d_render_receipt_v5;         /* sizeof 96 */

arena_result arena_simulation_get_scene3d_capabilities_v5(
    arena_scene3d_capabilities_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required);
arena_result arena_simulation_render_scene3d_v5(
    arena_simulation_handle handle,
    const arena_scene3d_render_request_v5* request,
    uint8_t* rgba_buffer, uint32_t rgba_buffer_bytes,
    arena_scene3d_render_receipt_v5* receipt_buffer,
    uint32_t receipt_buffer_bytes,
    uint32_t* out_required_rgba_bytes,
    uint32_t* out_required_receipt_bytes);
```

### Required semantics

- Capabilities are device/path-specific at call time. The advertised maximum
  comes from the active hardware/memory budget, rather than a universal game
  resolution cap. The CPU fallback advertises a smaller valid envelope when a
  GPU/validated SPIR-V path is absent, so every supported consumer device can
  still run the full game.
- Native selects an effective extent no larger than the request/device
  envelope and returns it in the receipt. It must never silently change the
  caller's row stride. The byte count is exactly `(height - 1) * stride + 4 *
  width`; dimensions that overflow `uint32_t` reject before output.
- The output and required-size ranges obey v3's disjoint range rule. On
  `BUFFER_TOO_SMALL`, only required-size words change. On every other failure
  (including cancellation, invalid camera, unavailable projection or failed
  SPIR-V parity) all caller outputs stay untouched.
- Cancellation is a copied 0/1 bit sampled before rendering and between
  bounded batches. No callback, pointer, device object, or input/output range
  is retained after return. Native staging remains private; C# publishes only
  after a successful receipt.
- `spirv_dispatched` may be one only after the existing CPU↔SPIR-V parity gate
  has passed for that device/profile. Failed compilation, transfer, dispatch,
  synchronization, or readback falls back to the CPU renderer and truthfully
  sets the bit to zero.
- The receipt records only already-disclosed correlation facts and aggregate
  record counts. It has no actor names, command payload, topology storage,
  mutable pointer, RNG state, save data, or collision authority.

## Managed implementation obligations after the native v5 gate

1. Add exact `[StructLayout(Pack = 8)]` mirrors and offset/size assertions in
   `Interop/AbiV5Layout.cs`; add only after native compile-time asserts exist.
2. Add the two P/Invokes in `Interop/NativeMethods.cs`, then make
   `NativeArenaSession` negotiate capabilities and copy caller-owned pixels.
3. `Scene3dFrameUploadBuffer` is the one reusable C# staging slot. Allocate on
   a negotiated layout/device change, never per frame; a rejected/cancelled
   native call leaves its former published bytes intact.
4. SDL retains device/window ownership. It uploads the returned RGBA bytes,
   preserves aspect ratio, supports integer/downscaled presentation, and can
   return to the D4 Safe v3 route whenever v5 is unavailable.

## E1 evidence and negative controls

- Native scene renderer test proves a real CPU consumer consumes all three
  visible components, renders segments/actors/cues/portal previews,
  produces deterministic pixels, handles high-contrast patterns, rejects an
  unsafe FOV, and preserves visible targets on cancellation.
- The managed DTO/upload slot is compile-time and isolated unit evidence only;
  it does **not** prove a live v5 P/Invoke, SDL Scene3D upload, device render,
  or GPU performance. Those require the native bridge plus a real player
  journey.
- Required negative tests once v5 is implemented: unavailable-v5 → v3 Safe
  fallback; malformed layout/camera → no output change; cancellation → no
  buffer publication; failed SPIR-V parity/dispatch → CPU receipt; and a
  camera/quality/accessibility sequence → unchanged native snapshot hash.
