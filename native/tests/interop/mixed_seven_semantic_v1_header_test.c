#include "arena/mixed_seven_semantic_v1.h"

int main(void) {
  arena_mixed_seven_semantic_v1 semantic = {0};
  semantic.struct_size = ARENA_MIXED_SEVEN_SEMANTIC_V1_SIZE;
  semantic.abi_version = ARENA_MIXED_SEVEN_SEMANTIC_ABI_VERSION_V1;
  semantic.lanes[3].role = ARENA_MIXED_SEVEN_ROLE_ENEMY_CHAMPION_V1;
  semantic.lanes[3].content_semantic_id = ARENA_MIXED_SEVEN_CONTENT_PRISM_HERALD_V1;
  semantic.lanes[3].moral_tension_semantic_id = ARENA_MIXED_SEVEN_TENSION_WITHHELD_FORECAST_V1;
  semantic.lanes[5].team = ARENA_MIXED_SEVEN_TEAM_BOSS_V1;
  return semantic.struct_size == sizeof(semantic) ? 0 : 1;
}
