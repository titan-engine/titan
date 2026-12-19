// Link the same test against each game's opaque API.
#include "src/game/game.h"
#include <stdlib.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "checkpoint (%s):%d: %s\n", game_title(), __LINE__, #condition); return 1; \
} } while (0)

static void step(Game *game, TitanInput input, GameTrace *trace) {
  game_update_live(game, &input, 1.f / GAME_HZ, NULL, trace);
}

static void shortcut(Game *game, enum TitanKey key) {
  step(game, (TitanInput){.symbols = {key}, .symbol_count = 1}, NULL);
}

static void run(Game *game, FILE *file) {
  GameTrace trace = {.file = file};
  TitanInput input = {.width = 1280, .height = 800, .mouse_inside = 1, .mouse_x = 850, .mouse_y = 150};
  input.keys[TK_W].held = input.keys[TK_SPACE].held = input.mouse[MOUSE_LEFT].held = 1;
  for (int i = 0; i < 180; i++) {
    input.keys[TK_A].held = i >= 60 && i < 90;
    input.symbols[0] = TK_P;
    input.symbol_count = i == 10 || i == 20;
    trace.tick++;
    step(game, input, &trace);
  }
}

int main(void) {
  const TitanAllocator allocator = {malloc, free};
  Game *game = game_create(&allocator, 86);
  Game *slot = game_create(&allocator, 0);
  CHECK(game && slot);
  // Overwrite a prior save with a moving game mid-shot.
  game_copy_state(slot, game);
  TitanInput input = {.width = 1280, .height = 800, .mouse_inside = 1, .mouse_x = 640, .mouse_y = 100};
  input.keys[TK_W].held = input.keys[TK_SPACE].held = input.mouse[MOUSE_LEFT].held = 1;
  for (int i = 0; i < 24; i++)
    step(game, input, NULL);
  CHECK(game_tick(game, 17) == 17);
  game_copy_state(slot, game);
  FILE *expected = tmpfile();
  CHECK(expected);
  run(game, expected);
  CHECK(ftell(expected) > 0);
  for (int attempt = 0; attempt < 2; attempt++) {
    shortcut(game, TK_R);
    shortcut(game, TK_N);
    CHECK(game_tick(game, 5) == 22 && game_tick(slot, 0) == 17);
    game_copy_state(game, slot);
    CHECK(game_tick(game, 0) == 17);
    FILE *actual = tmpfile();
    CHECK(actual);
    run(game, actual);
    // Compare every step's consumed controls, telemetry and events.
    rewind(expected);
    rewind(actual);
    int byte;
    while ((byte = fgetc(expected)) != EOF)
      CHECK(byte == fgetc(actual));
    CHECK(fgetc(actual) == EOF && !ferror(expected) && !ferror(actual));
    fclose(actual);
  }
  fclose(expected);
  game_destroy(slot, &allocator);
  CHECK(game_tick(game, 1) == 18);
  game_destroy(game, &allocator);
  return 0;
}
