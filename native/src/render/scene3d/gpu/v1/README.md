# Scene3D GPU adapter v1

This is the narrow integration seam between the public immutable Scene3D
projection ABI and the persistent Vulkan `ScenePacketBackendV1`.  It does not
own simulation, projection, graph compilation, packet preparation, windowing,
swapchain presentation, or canonical state.

The caller prepares a `Scene3dFrameV1`, a matching immutable `ScenePacketV1`,
and an `ExecutableGraphV2` before the steady-state call.  The adapter validates
their full projection, packet-record, camera, and executable-graph digests,
submits the packet to the persistent GPU backend, and—once exact public
grammar parity is admitted—returns a leased opaque image plus a value-only
`PresentationCompletionTicketV1`.  The ticket carries source generation,
image identity, producer queue family, ownership mode, and completion mode,
but no backend pointer or release authority.  A successful GPU submission
performs no C++ allocation and no readback.  The caller releases the image
lease through `release_gpu_frame()`.

The adapter validates the backend workload receipt and admits only the
canonical one-pass/two-resource graph that is actually representable by the
current backend.  Other schedules, barriers, lifetimes, and byte plans are
rejected; `plan_hash` alone is never treated as execution evidence.

If the backend is absent, stale, cancelled, rejects the packet/graph, loses
the device, cannot publish an image, or exact public-grammar parity is not
admitted, the same immutable `Scene3dFrameV1` is rendered through
`CpuScene3dRenderer`.  CPU staging buffers remain the sole commit point for
that path; a failed validation or cancellation leaves caller-visible
color/depth unchanged.  GPU failure never copies partial output into CPU
buffers.  Fallback receipts distinguish device loss, deadlines, backpressure,
generic accelerator failure, and the current grammar-parity dependency.

The current procedural Vulkan shader is intentionally not admitted as
GPU-primary: it proves packet primitive coverage, but does not implement the
full public Scene3D grammar (background, depth, silhouettes, accents, patterns,
particles, and overlap telemetry).  `kPublicGrammarParityAdmittedV1` therefore
remains `false`; the adapter fails closed to CPU until an owned shader/renderer
lane supplies an independently verified exact fixture.  This is an explicit
dependency, not a graphics-runtime claim.

The adapter's `GpuPrimary` path is not runtime evidence until root wires this
target to the build, supplies exact public-grammar parity, and connects its
ticket to the Vulkan presentation/swapchain owner.  This source does not expose
Vulkan handles beyond the existing opaque `PublishedImageV1` values and the
value-only ticket, and does not claim a windowed player journey.

Rollback is removal of this directory and its matching tests.  Root owns the
build target and any future integration hunk.
