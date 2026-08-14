# Vulkan presentation and swapchain v1

This directory owns a narrow Vulkan 1.3 presentation foundation for a future
windowed renderer. It consumes an immutable, derived GPU frame identity and a
caller-owned command recorder. It has no simulation, projection, gameplay,
save, replay, window, C# orchestration, or fallback-selection authority.

The dynamic adapter attaches to the exact Vulkan instance, physical device,
logical device, graphics-capable queue family, queue, device generation, and
validated LPAL capability receipt already owned by the renderer. It opens
`libvulkan.so.1` itself, requires the loader version to equal the LPAL receipt,
resolves every surface/swapchain/device entry point, invokes a platform
surface factory, and then owns destruction of that `VkSurfaceKHR`. The
platform factory owns the native connection/window lifetime only. The session
owns its swapchain, image views, command pool/buffers, two binary semaphores
and one initially signaled fence for each of three persistent frame slots.
Every copied dispatch table carries a lifetime guard that keeps the dynamic
driver implementation alive until all sessions using it are destroyed.

The consumer policy requires three frames in flight, an SRGB nonlinear
BGRA/RGBA format, and FIFO presentation. The prosumer policy prefers MAILBOX
and otherwise uses FIFO. Extents are fixed by the surface or clamped to its
reported bounds. Invalid bounds, missing present support, fewer than three
admissible swapchain images, unsupported usage, and unknown formats fail
closed. These choices affect presentation latency and fidelity only.

Presentation memory is estimated as
`width * height * estimated_bytes_per_pixel * image_count`. The consumer
envelope is at most 1/32 of the LPAL device-local receipt; the prosumer envelope
is at most 1/16. A scheduler cap may narrow either envelope. Thus an 8 GiB
device receipt yields at most 256 MiB for the consumer swapchain or 512 MiB for
the prosumer swapchain, while a smaller integrated-device receipt scales down.
These are placement budgets, not gameplay hard caps. Image layout/format
conversion and any extra render-graph resources remain separately budgeted by
their owners.

Before presenting, the renderer registers an immutable source descriptor and
receives an opaque session ticket. `present_frame()` requires that ticket and
matches the complete descriptor, including a strictly newer source generation
when the publication changes. This rejects stale image/view/semaphore tuples
without exposing a mutable simulation or renderer authority. It then accepts
strictly increasing frame IDs from one owner, waits the selected slot's fence
with a bounded timeout, acquires one image, records into a preallocated command
buffer, submits with the acquire semaphore and optional immutable-source
readiness semaphore, signals the present semaphore, and queues present. No
vector, string, Vulkan object, descriptor, or memory allocation occurs on that
steady-state path. Queue order plus increasing frame IDs prevents asynchronous
completion order from becoming a second presentation order, and no result has
a route back into canonical state.

Zero-sized resize suspends presentation. A nonzero resize, `OUT_OF_DATE`, or
`SUBOPTIMAL` result requires recreation. Recreation waits for the device,
creates a replacement with `oldSwapchain`, then replaces views and the fixed
sync ring. The actual image count returned by Vulkan is re-budgeted before the
swapchain is admitted; a driver returning more images than requested cannot
escape the governed memory envelope. Surface loss destroys and recreates the
surface before rebuilding the swapchain. Device loss makes the generation
terminal; the integration owner must select LPAL's CPU/reduced fallback or
create a fresh device generation. Cancellation is honored before image
acquisition. A recorder failure after acquisition deliberately forces
recreation so an acquired image is never silently reused. Destruction after
device loss skips `vkDeviceWaitIdle` but still releases owned objects.

The recorder is responsible for legal barriers, copies/draws, queue-family
ownership, source/destination layout transitions, and ending in
`PRESENT_SRC_KHR`. V1 assumes the renderer-provided queue can both execute the
recorded commands and present. Split graphics/present queues and ownership
transfers are a future contract, not an implicit claim.

## Integration lines

On POSIX hosts, root may add the following target inside the existing
`if(Vulkan_FOUND AND UNIX)` block; this lane intentionally does not edit the
shared build manifest. The current dynamic loader source is Linux/POSIX-only
because it uses `dlfcn.h` and `libvulkan.so.1`; Windows support requires a
platform loader implementation before enabling the target there.

```cmake
add_library(latticewake_vulkan_presentation_v1 STATIC
  src/render/backends/vulkan/presentation/v1/presentation_v1.cpp)
target_include_directories(latticewake_vulkan_presentation_v1 PUBLIC src)
target_link_libraries(latticewake_vulkan_presentation_v1
  PUBLIC latticewake_lpal_v1 PRIVATE ${CMAKE_DL_LIBS})
latticewake_warnings(latticewake_vulkan_presentation_v1)
```

The host test needs only that target. The opt-in real-device test also uses
`Vulkan::Vulkan` for its fixture setup and returns 77 when no headless surface
and present queue are supported:

```cmake
latticewake_test(vulkan_presentation_v1_test
  tests/render/backends/vulkan/presentation/v1/presentation_v1_test.cpp)
target_link_libraries(vulkan_presentation_v1_test
  PRIVATE latticewake_vulkan_presentation_v1)

if(LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS)
  latticewake_test(vulkan_presentation_v1_device_test
    tests/render/backends/vulkan/presentation/v1/presentation_v1_device_test.cpp)
  target_link_libraries(vulkan_presentation_v1_device_test
    PRIVATE latticewake_vulkan_presentation_v1 Vulkan::Vulkan)
  set_tests_properties(vulkan_presentation_v1_device_test
    PROPERTIES SKIP_RETURN_CODE 77)
endif()
```

Future runtime wiring must expose the existing Vulkan backend's exact device
context without adding Vulkan objects to the public ABI, enable
`VK_KHR_surface`, one platform surface extension, and `VK_KHR_swapchain` before
device creation, provide a platform `VkSurfaceKHR` factory from the C#-owned
window, and record the offscreen `PublishedImageV1` into the acquired image.
The offscreen backend currently exposes neither its instance/device/queue nor
a GPU completion semaphore, so this source is not yet a reachable windowed
consumer and must not be described as one.

Rollback is deletion of this directory and the matching test directory. No
shared manifest, public ABI, simulation, GUI, or existing Vulkan v1 source is
changed.
