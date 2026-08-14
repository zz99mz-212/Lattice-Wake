#include <stddef.h>

#include "arena/d6_v1.h"

_Static_assert(sizeof(arena_d6_semantic_v1) == ARENA_D6_SEMANTIC_V1_SIZE,
               "D6 packet layout must be available to strict C17 consumers");
_Static_assert(offsetof(arena_d6_semantic_v1, transition_preview) == 632,
               "D6 transition-preview offset must be stable for C consumers");

int main(void) {
  arena_d6_semantic_v1 packet = {0};
  return packet.struct_size != 0U;
}
