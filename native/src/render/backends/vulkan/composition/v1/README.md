# Vulkan same-device composition gate v1

This directory is the smallest additive composition slice that can be landed
without changing the existing presentation or direct-recorder authorities.
It contains a proposal/evidence validator and an opt-in RX6600 headless
hardware probe. It does **not** claim a working swapchain renderer.

## What this slice owns

`composition_v1.cpp` owns only:

- immutable evidence-shape validation;
- capability-derived consumer/prosumer placement budgets;
- a conservative invariant that the complete triple-ring upload envelope fits
  inside the declared persistent host allocation;
- the required triple-ring, maximum ScenePacket upload envelope with an
  overflow-checked inventory for each of the three slots;
- warm-up parity/readback/allocation invariants as proposal fields;
- an observed steady-state sample count that must be nonzero while observed
  steady-state object creation and readback counters must both be exactly
  zero; and
- a stable binding used later by a private admission issuer.

It creates no Vulkan object and owns no presentation synchronization. The
existing `PresentationSessionV1` remains the only owner of acquire, command
buffer begin/end, submit, fences, semaphores, and present. The existing
`DirectWindowRecorderV1` remains the only owner of direct-recording lease
state. This directory intentionally does not duplicate either state machine.

`CompositionEvidenceV1` is public value data and is therefore not proof. Even
when all fields validate, `CompositionGateResultV1::admission_proved` remains
false. A future composition root must issue a private admission only after it
has independently observed the exact Vulkan instance/device/queue, shader and
pipeline, resource inventory, warm-up parity, and fence/queue behavior.

No `SourceTicketV1` is accepted or generated here. A source ticket is not a
same-device provenance proof: the current presentation registration checks
handle shape and generations but cannot independently establish image/view/
semaphore ownership. The missing direct acquire/record/present seam must be
added to presentation rather than forged through `register_source()`.

The memory fields are explicitly sourced. A sum of Vulkan heap sizes is
capacity, not current availability. The validator requires evidence sourced
from `VK_EXT_memory_budget`; a heap-capacity-only observation remains blocked.
The device probe reports both heap capacity and driver-reported budget, and
labels the source in its output.

## Current hardware evidence boundary

`composition_v1_device_test.cpp` takes the generated ScenePacket SPIR-V path,
creates a real Vulkan 1.3 instance and `VK_EXT_headless_surface`, selects an
`AMD Radeon RX 6600` graphics+present queue, creates a logical device with
`VK_KHR_swapchain`, enables the required Vulkan 1.3 features, derives an LPAL
receipt from the physical device, queries `VK_EXT_memory_budget` when
advertised, and hashes the actual SPIR-V file. It then intentionally stops at
the missing resource warm-up/private-seam boundary. Its output includes
`headless=true`, `sdl=false`, and `direct_recording=false`.

This is hardware/context evidence only. It does **not** prove:

- a same-device swapchain acquire/record/submit/present;
- a direct pipeline or descriptor allocation;
- GPU/CPU output parity;
- steady-state no-allocation/no-readback behavior;
- render-resource availability (heap capacity and driver budget are reported
  separately);
- an SDL physical-window journey; or
- promotion of the current CPU-fallback Scene3D path.

The test returns 77 when the named RX6600/headless/SPIR-V prerequisites are
not available. A successful run is still a blocked composition probe, not a
render-release gate.

## Exact future build integration hunk

Root owns the shared build manifest. The following is the smallest additive
hunk after the presentation host-test block (around the current CMake line
1269); it is intentionally not applied by this slice. The current graph is
isolated to LPAL because this composition code does not yet consume the direct
window or presentation APIs:

```cmake
if(TARGET latticewake_lpal_v1)
  add_library(latticewake_vulkan_composition_v1 STATIC
    src/render/backends/vulkan/composition/v1/composition_v1.cpp)
  target_include_directories(latticewake_vulkan_composition_v1 PUBLIC src)
  target_link_libraries(latticewake_vulkan_composition_v1
    PUBLIC latticewake_lpal_v1)
  latticewake_warnings(latticewake_vulkan_composition_v1)

  latticewake_test(vulkan_composition_v1_test
    tests/render/backends/vulkan/composition/v1/composition_v1_test.cpp)
  target_link_libraries(vulkan_composition_v1_test
    PRIVATE latticewake_vulkan_composition_v1)

  if(LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS AND
     TARGET latticewake_scene_packet_vulkan_v1_spirv)
    add_executable(vulkan_composition_v1_device_test
      tests/render/backends/vulkan/composition/v1/composition_v1_device_test.cpp)
    latticewake_warnings(vulkan_composition_v1_device_test)
    target_link_libraries(vulkan_composition_v1_device_test
      PRIVATE latticewake_vulkan_composition_v1 Vulkan::Vulkan)
    add_dependencies(vulkan_composition_v1_device_test
      latticewake_scene_packet_vulkan_v1_spirv)
    add_test(NAME vulkan_composition_v1_device_test
      COMMAND vulkan_composition_v1_device_test
      "${LATTICEWAKE_SCENE_PACKET_V1_SPV}")
    set_tests_properties(vulkan_composition_v1_device_test
      PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()
```

The target must not be linked into `arena_scene3d_v5_c`, the SDL bridge,
`latticewake_window_present_owner_v1`, or Simulation. When a future adapter
actually consumes the acquired-image seam, root may add private direct and
presentation links at that point; until then, adding those links would create
an authority/dependency claim that the source does not use. The composition
target remains a noncanonical render consumer.

## Exact shared seam proposal (not implemented here)

The current APIs leave two unavoidable gaps:

1. `PresentationSessionV1` needs an additive internal method, for example
   `present_direct_frame_v1(frame_id, DirectCommandRecorderV1, cancellation)`,
   which reuses its existing wait/acquire/begin/end/submit/present state
   machine but passes a borrowed command buffer/image/view/index/format/extent,
   acquire serial, device generation, and surface generation directly to the
   recorder. It must return the presentation frame-slot completion identity.
   It must not take `SourceDescriptorV1` or `SourceTicketV1`.

2. `DirectDriverAdmissionV1` needs one private production issuer friend owned
   by the composition root. The issuer must accept an internal authority object
   tied to the exact Vulkan device/pipeline/resource lifetime, not a public
   `UnverifiedDirectDriverProposalV1`. The existing test-only issuer remains
   test-only.

After those seams exist, a composition adapter can pass the acquired image to
`DirectWindowRecorderV1::record_prepared()`. Presentation submits and presents
the borrowed command buffer. The direct lease is retired only after the
presentation slot fence is observed complete. Resize/surface loss/device loss
must notify both owners. A new adapter must also explicitly solve the current
`VK_FORMAT_R8G8B8A8_UINT` procedural storage output versus the presentation
SRGB/BGRA color-attachment swapchain; `format_path_admitted` must remain false
until a real conversion or compatible-storage path is warm-up verified.

Until both seams are implemented, enabling a production direct issuer,
registering a fabricated source ticket, or reimplementing presentation in this
directory would invalidate the evidence boundary.

## Focused checks

Standalone strict host check:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror \
  -I native/src \
  native/src/platform/lpal/capability_v1.cpp \
  native/src/render/backends/vulkan/composition/v1/composition_v1.cpp \
  native/tests/render/backends/vulkan/composition/v1/composition_v1_test.cpp \
  -o /tmp/latticewake_composition_v1_test
/tmp/latticewake_composition_v1_test
```

The optional device probe is built with `-lvulkan` and the generated
`procedural_scene_v1.spv` path. Its receipt is suitable for an evidence log,
not for a marketing claim of a completed window renderer.

Rollback is deleting this directory and the matching test directory. No
existing presentation, direct-recorder, CMake, public ABI, SDL, or Simulation
file is changed by this slice. Root integration owns the future CMake hunk and
the two shared seam changes; this directory is not allowed to become a second
presentation or admission authority.
