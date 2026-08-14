#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "arena/scene3d_v5.h"

static int failures = 0;

static void expect(int condition, const char* message) {
  if (!condition) {
    fprintf(stderr, "FAILED: %s\n", message);
    ++failures;
  }
}

int scene3d_v5_c_smoke(void) {
  arena_scene3d_capabilities_v5 capabilities;
  uint32_t required = 0;
  memset(&capabilities, 0xa5, sizeof(capabilities));
  expect(sizeof(capabilities) == 72 && _Alignof(arena_scene3d_capabilities_v5) == 8 &&
             offsetof(arena_scene3d_capabilities_v5, feature_flags) == 16,
         "v5 capability C layout is frozen");
  expect(sizeof(arena_scene3d_render_request_v5) == 72 &&
             offsetof(arena_scene3d_render_request_v5, cancellation_requested) == 44,
         "v5 request C layout is frozen");
  expect(sizeof(arena_scene3d_render_receipt_v5) == 96 &&
             offsetof(arena_scene3d_render_receipt_v5, spirv_dispatched) == 92,
         "v5 receipt C layout is frozen");
  expect(arena_scene3d_get_capabilities_v5(NULL, 0, &required) ==
             ARENA_RESULT_BUFFER_TOO_SMALL && required == sizeof(capabilities),
         "capability query negotiates exact caller-owned size");
  required = 0;
  expect(arena_scene3d_get_capabilities_v5(&capabilities, sizeof(capabilities), &required) ==
             ARENA_RESULT_OK && required == sizeof(capabilities) &&
             capabilities.abi_version == ARENA_SCENE3D_ABI_VERSION_V5 &&
             (capabilities.feature_flags & ARENA_SCENE3D_FEATURE_CPU_FALLBACK_V5) != 0 &&
             (capabilities.feature_flags & ARENA_SCENE3D_FEATURE_SPIRV_CERTIFIED_V5) == 0,
         "CPU capability is advertised without an unverified SPIR-V claim");
  return failures;
}
