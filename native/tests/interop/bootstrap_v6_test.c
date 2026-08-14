#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "arena/bootstrap_v6.h"

_Static_assert(sizeof(arena_d4_bootstrap_handoff_v6) == 160,
               "v6 handoff layout is pinned");
_Static_assert(offsetof(arena_d4_bootstrap_handoff_v6, bootstrap_receipt_le) == 56,
               "v6 receipt offset is pinned");
_Static_assert(sizeof(arena_d4_bootstrap_request_v6) ==
                   ARENA_D4_BOOTSTRAP_REQUEST_BYTES_V6,
               "v6 request layout is pinned for C consumers");
_Static_assert(offsetof(arena_d4_bootstrap_request_v6, manifest) == 4152,
               "v6 manifest offset is pinned for C consumers");

static void expect(int condition, const char* message) {
  if (!condition) {
    (void)fprintf(stderr, "FAIL: %s\n", message);
    exit(EXIT_FAILURE);
  }
}

int main(void) {
  arena_d4_bootstrap_handoff_v6 handoff = {0};
  arena_d4_bootstrap_request_v6 request = {0};
  handoff.struct_size = (uint32_t)sizeof(handoff);
  handoff.abi_version = ARENA_D4_BOOTSTRAP_ABI_VERSION_V6;
  handoff.status = ARENA_D4_BOOTSTRAP_READY_V6;
  handoff.bootstrap_receipt_le[0] = UINT8_C(1);
  expect(handoff.struct_size == 160 &&
             handoff.abi_version == ARENA_D4_BOOTSTRAP_ABI_VERSION_V6 &&
             handoff.status == ARENA_D4_BOOTSTRAP_READY_V6 &&
             handoff.bootstrap_receipt_le[0] == UINT8_C(1),
         "C consumer can own a copied v6 handoff without native pointers");
  request.struct_size = (uint32_t)sizeof(request);
  request.abi_version = ARENA_D4_BOOTSTRAP_ABI_VERSION_V6;
  request.content_root_byte_count = 1;
  request.content_root_bytes[0] = (uint8_t)'/';
  expect(request.struct_size == ARENA_D4_BOOTSTRAP_REQUEST_BYTES_V6 &&
             request.manifest.forcing_count == 0 &&
             request.emitted_event_count == 0,
         "C consumer can own the fully bounded pointer-free request image");
  return EXIT_SUCCESS;
}
