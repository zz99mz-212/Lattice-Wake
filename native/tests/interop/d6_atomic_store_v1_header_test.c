#include "arena/d6_atomic_store_v1.h"

#include <stddef.h>

_Static_assert(ARENA_D6_ATOMIC_STORE_MAX_ARTIFACT_BYTES_V1 ==
                   UINT32_C(14745856),
               "LWD6 bound drift");
_Static_assert(offsetof(arena_d6_atomic_store_open_request_v1,
                        absolute_path_utf8) == 8U,
               "pointer offset drift");
_Static_assert(offsetof(arena_d6_atomic_store_load_receipt_v1,
                        d6_canonical_hash) == 8U,
               "canonical identity offset drift");

int main(void) {
  return sizeof(arena_d6_atomic_store_commit_receipt_v1) == 48U ? 0 : 1;
}
