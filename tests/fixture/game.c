// Headless build fixture: a distinct counter with no physics dependency.
#include "src/game/game.h"

struct Game {
  uint64_t ticks;
};

const char *game_title(void) {
  return "Counter";
}

Game *game_create(const TitanAllocator *allocator, uint32_t seed) {
  (void)seed;
  Game *game = allocator->allocate(sizeof(*game));
  if (game)
    game->ticks = 0;
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
  allocator->release(game);
}

int game_load_bindings(Game *game, const char *path) {
  (void)game;
  (void)path;
  return 0;
}

int game_uses_position(const Game *game, int key) {
  (void)game;
  (void)key;
  return 0;
}

uint64_t game_tick(Game *game, uint64_t step) {
  game->ticks += 7 * step;
  return game->ticks;
}

void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)game;
  (void)input;
  (void)dt;
  (void)trace;
  if (audio)
    audio_reset(audio);
}

int game_trace_format(const Game *game, uint32_t *seed) {
  (void)game;
  (void)seed;
  return 0;
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  (void)game;
  (void)line;
  (void)dt;
  (void)trace;
  return 0;
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer) {
  (void)game;
  (void)width;
  (void)height;
  (void)pointer;
  return CURSOR_SYSTEM;
}
