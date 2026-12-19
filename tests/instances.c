#include "src/game/game.h"
#include <stdlib.h>

// Track ownership without peeking into either opaque object.
static int remaining;
static int outstanding;

static void *allocate(size_t size) {
  if (!remaining)
    return NULL;
  --remaining;
  void *ptr = malloc(size);
  if (ptr)
    ++outstanding;
  return ptr;
}

static void release(void *ptr) {
  --outstanding;
  free(ptr);
}

int main(void) {
  const TitanAllocator allocator = {allocate, release};
  // The game allocation succeeds but creating its world fails.
  remaining = 1;
  if (game_create(&allocator, (GameStart){.seed=1}) || outstanding)
    return 1;

  remaining = 4;
  Game *a = game_create(&allocator, (GameStart){.seed=1});
  Game *b = game_create(&allocator, (GameStart){.seed=2});
  if (!a || !b || a == b || outstanding != 4)
    return 2;
  if (game_tick(a, 1) != 1 || game_tick(b, 5) != 5 || game_tick(a, 2) != 3)
    return 3;
  game_destroy(a, &allocator);
  if (outstanding != 2 || game_tick(b, 2) != 7)
    return 4;
  game_destroy(b, &allocator);
  return outstanding != 0;
}
