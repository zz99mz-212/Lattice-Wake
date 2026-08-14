#include <stddef.h>

#include "arena/d6_intents_v1.h"

_Static_assert(sizeof(arena_d6_intent_v1) == ARENA_D6_INTENT_V1_SIZE,
               "D6 intent must be visible to strict C17 consumers");
_Static_assert(offsetof(arena_d6_intent_v1, authority_head) == 32,
               "D6 authority head offset is a frozen C ABI fact");
_Static_assert(sizeof(arena_d6_intent_receipt_v1) == ARENA_D6_INTENT_RECEIPT_V1_SIZE,
               "D6 receipt must be visible to strict C17 consumers");

int main(void) {
  arena_d6_intent_v1 intent = {0};
  arena_d6_intent_receipt_v1 receipt = {0};
  return (intent.struct_size != 0U) || (receipt.struct_size != 0U);
}
