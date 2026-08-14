# Vulkan direct-window recording proposal v1

This directory is an additive, E1 host-contract proposal for recording the
owned procedural ScenePacket presentation recipe into a caller-acquired
swapchain image. It is not a live Vulkan renderer, an SDL integration, a
platform admission authority, or performance evidence. It does not create a
surface, swapchain, source descriptor, source ticket, command buffer, queue
submission, or present operation. The caller owns all of those lifetimes.

The bridge consumes only immutable `ScenePacketV1` and `ExecutableGraphV2`
presentation data. It reuses the existing Vulkan backend's authoritative
workload validation and exact CPU procedural predicate rather than defining a
second packet or rendering authority. Every record request binds the packet's
source generation, tick, canonical correlation hash, projection hash, packet
hash, graph hash, camera identity, frame sequence, device generation, surface
generation, acquired-image serial, extent, format, image index, and borrowed
command/image/view handles. None of those values can mutate Simulation.

## Admission is deliberately unavailable

`UnverifiedDirectDriverProposalV1` is caller-supplied consistency data. Its
hashes and counters do not prove shader admission, GPU execution, warm-up
parity, object ownership, allocation behavior, or absence of readback.
Production therefore has no issuer for `DirectDriverAdmissionV1`, and
`create_direct_window_recorder_v1()` returns `AdmissionUnavailable` after
validating the proposal. The opaque capability cannot be default-constructed.

Focused tests compile a separate implementation object with
`LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY=1`. That object exposes a test-only issuer
to exercise the downstream state machine. A production library must never
define that macro or link that object. Mutation after test admission and
coherently altered steady-state counters/memory/hash echoes are negative
controls. A future admission issuer must be owned by the platform/Vulkan
composition root and independently observe the exact device generation,
validated SPIR-V and pipeline identities, resource inventory, CPU/GPU warm-up
comparison, and driver counters. Moving public proposal hashes into another
public struct would not satisfy this gate.

## Recording, ownership, and bounded work

Once admitted by a future authority, a single-owner session uses a fixed
three-slot ring. Slot selection advances in submission order and never scans
for a slot freed by out-of-order completion, so asynchronous completion order
cannot change recording order. Three outstanding leases produce deterministic
backpressure. The caller retires a lease only after its corresponding fence is
complete. Stale or forged leases are rejected. Device loss is terminal;
surface loss and resize require a new surface/recorder generation.
Outstanding leases remain counted across those transitions and must be
retired before the caller releases the old recorder/driver lifetime; a resize
does not pretend in-flight GPU use disappeared.

`prepare_workload()` invokes the complete existing ScenePacket Vulkan
validator before swapchain acquisition and returns a session- and immutable
packet-bound `PreparedWorkloadV1`. The validator currently includes a
quadratic duplicate-identity check at the maximum record envelope; this
proposal does not duplicate or silently weaken that authority. The
`record_prepared()` critical path rechecks the session token, packet object,
complete immutable header, and admitted graph hash in constant work before it
touches the borrowed destination. A default, cross-session, different-packet,
or prior-surface prepared value fails before the driver callback. The
convenience `record()` overload still runs preflight and therefore is not the
runtime acquire-critical wiring.

The injected recorder must use resources created during warm-up and record all
of the following into the borrowed command buffer: the fixed ScenePacket
record binding/upload, acquired-image transition, admitted pipeline and
descriptor binding, packet/graph identity constants, exact 8x8x1 dispatch,
and final transition to the configured present layout. It echoes the complete
recipe and independently observed counters. Any callback failure or telemetry
mismatch after acquisition marks the surface generation for recreation because
the image may be partially recorded. Cancellation and absolute monotonic
deadlines are checked before and after recording.

No allocation or host readback is permitted on the successful steady-state
bridge path. The host contract instruments C++ allocation and requires driver
object-creation counters to remain at their sealed warm-up value, persistent
memory to remain unchanged, and readback bytes to remain zero. This proves the
host state machine under an injected test driver only; it does not prove that a
Vulkan implementation tells the truth.

On the 2026-08-14 host fixture, strict focused runs measured the current
704-record ScenePacket envelope at approximately 5.1-8.5 ms p95 when
repeatedly running full preflight plus recording, and approximately 1.5-3.8 us
p95 for the already-prepared acquired-image path. These numbers vary by run
and describe an injected no-op host driver—not Vulkan or a consumer/prosumer
device. They show why preflight must remain before acquisition; they do not
support an acceleration claim.

Memory envelopes derive from the validated LPAL device receipt: consumer uses
at most 1/64 of device-local and 1/128 of host-visible budget; prosumer uses at
most 1/32 and 1/64. Scheduler caps may narrow either. The driver must provision
the complete existing `ScenePacketV1` maximum record capacity, so this seam
does not introduce a lower content ceiling. These are presentation placement
limits, not actor, world, faction, dimensional, lore, or simulation caps.

## Why there is no real-device result yet

The current audited ScenePacket Vulkan backend owns its instance, device,
queue, prewarmed buffers, descriptors, pipeline, and frame contexts privately.
It publishes an offscreen image only after synchronous submission and does not
export a record-only capability. The current presentation v1 session owns the
swapchain, but its recorder callback is reachable only through a legitimately
registered immutable source descriptor and source ticket. This proposal does
not forge that ticket. The current public window owner reports
`direct_recording_source_ticket_available = 0` and `CPU_UPLOAD_REQUIRED`.

Consequently, a fake headless/device test would prove neither the intended
resource sharing nor the SDL window journey. Real device evidence becomes
meaningful only after the Vulkan composition owner supplies a non-forgeable
admission and a record-only export over the same instance/device/queue, and
presentation offers the already-acquired destination without demanding a
fabricated offscreen source.

## Exact root CMake integration

The production target remains fail-closed:

```cmake
if(TARGET latticewake_scene_packet_vulkan_v1)
  add_library(latticewake_vulkan_window_direct_v1 STATIC
    src/render/backends/vulkan/window_direct/v1/window_direct_v1.cpp)
  target_include_directories(latticewake_vulkan_window_direct_v1 PUBLIC src)
  target_link_libraries(latticewake_vulkan_window_direct_v1
    PUBLIC latticewake_scene_packet_vulkan_v1 latticewake_lpal_v1)
  latticewake_warnings(latticewake_vulkan_window_direct_v1)

  add_library(latticewake_vulkan_window_direct_v1_test_impl OBJECT
    src/render/backends/vulkan/window_direct/v1/window_direct_v1.cpp)
  target_include_directories(latticewake_vulkan_window_direct_v1_test_impl
    PUBLIC src)
  target_compile_definitions(latticewake_vulkan_window_direct_v1_test_impl
    PRIVATE LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY=1)
  target_link_libraries(latticewake_vulkan_window_direct_v1_test_impl
    PUBLIC latticewake_scene_packet_vulkan_v1 latticewake_lpal_v1)
  latticewake_warnings(latticewake_vulkan_window_direct_v1_test_impl)

  latticewake_test(vulkan_window_direct_v1_test
    tests/render/backends/vulkan/window_direct/v1/window_direct_v1_test.cpp
    $<TARGET_OBJECTS:latticewake_vulkan_window_direct_v1_test_impl>)
  target_compile_definitions(vulkan_window_direct_v1_test
    PRIVATE LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY=1)
  target_link_libraries(vulkan_window_direct_v1_test
    PRIVATE latticewake_scene_packet_vulkan_v1 latticewake_lpal_v1)

  latticewake_test(vulkan_window_direct_v1_external_negative_test
    tests/render/backends/vulkan/window_direct/v1/window_direct_v1_external_negative_test.cpp)
  target_link_libraries(vulkan_window_direct_v1_external_negative_test
    PRIVATE latticewake_vulkan_window_direct_v1)
endif()
```

Do not link the production library into the main test alongside the test object;
that would provide duplicate implementations. The external negative test links
only production and proves there is no issuer.

## Future SDL/window wiring

1. The C# SDL window remains the native-window owner and produces its existing
   generation-fenced borrowed-window token.
2. The native Vulkan composition root creates the platform surface and exact
   swapchain through `presentation/v1`; no Vulkan handles enter the public C ABI.
3. A new internal presentation callback exposes its acquired image and command
   buffer directly to this bridge. It must not invent `SourceDescriptorV1` or
   `SourceTicketV1`.
4. The renderer's Vulkan owner supplies an independently admitted record-only
   driver over its persistent pipeline/descriptor/upload ring. Record completion
   is submitted and presented by the presentation owner on the same queue.
5. Fence completion retires the bridge lease. Resize, minimize, surface loss,
   device loss, cancellation, and deadlines flow back only as presentation
   lifecycle results. CPU selection remains the correctness fallback until
   named consumer and prosumer device journeys prove parity and frame-tail wins.

Rollback is deletion of this source directory and the matching test directory.
There is no shared CMake, shader, ABI, SDL, Simulation, or existing Vulkan edit.
