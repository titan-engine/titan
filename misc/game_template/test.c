#include "games/@name@/game.h"

#include <stdlib.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "@name@:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

int main(void) {
  const TitanAllocator allocator = {malloc, free};
  Game *game = game_create(&allocator, 1);
  CHECK(game && game->score == 0);

  TitanInput input = {0};
  input.keys[TK_RIGHT].held = 1;
  for (int i = 0; i < GAME_HZ; i++)
    game_update_live(game, &input, 1.f / GAME_HZ, NULL, NULL);
  CHECK(game->player.x > 0 && game->score == 1);

  input = (TitanInput){0};
  input.keys[TK_R].pressed = 1;
  game_update_live(game, &input, 1.f / GAME_HZ, NULL, NULL);
  CHECK(game->player.x == 0 && game->score == 0);
  game_destroy(game, &allocator);
  return 0;
}
