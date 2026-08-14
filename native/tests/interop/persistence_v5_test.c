#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "arena/persistence_v5.h"

static int failures = 0;

static void expect(int condition, const char* message) {
  if (!condition) {
    fprintf(stderr, "FAILED: %s\n", message);
    ++failures;
  }
}

int main(void) {
  arena_persistence_capabilities_v5 capabilities;
  uint32_t required = 0;
  memset(&capabilities, 0, sizeof(capabilities));
  expect(sizeof(arena_persistence_session_v5) == 8 &&
             sizeof(arena_persistence_result_v5) == 4,
         "v5 C scalar widths are frozen");
  expect(sizeof(capabilities) == ARENA_PERSISTENCE_CAPABILITIES_V5_SIZE &&
             _Alignof(arena_persistence_capabilities_v5) ==
                 ARENA_PERSISTENCE_CAPABILITIES_V5_ALIGN &&
             offsetof(arena_persistence_capabilities_v5, feature_flags) ==
                 ARENA_PERSISTENCE_CAPABILITIES_V5_OFFSET_FEATURE_FLAGS,
         "v5 C capability layout is frozen");
  expect(sizeof(arena_persistence_restore_receipt_v5) ==
                 ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_SIZE &&
             _Alignof(arena_persistence_restore_receipt_v5) ==
                 ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_ALIGN &&
             offsetof(arena_persistence_restore_receipt_v5, canonical_hash) ==
                 ARENA_PERSISTENCE_RESTORE_RECEIPT_V5_OFFSET_CANONICAL_HASH,
         "v5 C restore receipt layout is frozen");
  expect(arena_persistence_get_capabilities_v5(
             &capabilities, (uint32_t)sizeof(capabilities), &required) ==
                 ARENA_PERSISTENCE_RESULT_OK_V5 &&
             required == sizeof(capabilities) &&
             capabilities.abi_version == ARENA_PERSISTENCE_ABI_VERSION_V5 &&
             capabilities.maximum_artifact_bytes ==
                 ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5 &&
             (capabilities.feature_flags &
              ARENA_PERSISTENCE_FEATURE_NO_FILESYSTEM_V5) != 0,
         "v5 reports caller-buffer and no-filesystem capabilities");
  expect(arena_persistence_get_capabilities_v5(
             &capabilities, 0, &required) ==
                 ARENA_PERSISTENCE_RESULT_BUFFER_TOO_SMALL_V5 &&
             required == sizeof(capabilities),
         "v5 capability negotiation reports exact required bytes");
  expect(arena_persistence_destroy_v5(0) ==
                 ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5,
         "v5 C invalid handle fails closed");
  return failures == 0 ? 0 : 1;
}
