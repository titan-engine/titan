// Headless build fixture: a distinct counter with no physics dependency.
#include "src/game/game.h"

struct Game {
  uint64_t ticks;
};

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

uint64_t game_tick(Game *game, uint64_t step) {
  game->ticks += 7 * step;
  return game->ticks;
}

void game_update(Game *game, const GameInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)game;
  (void)input;
  (void)dt;
  (void)trace;
  if (audio)
    audio_reset(audio);
}

// The headless fixture ignores controls with or without the live input API.
#ifdef TITAN_INPUT_H
void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)input;
  game_update(game, NULL, dt, audio, trace);
}
#endif

void game_draw(const Game *game, int width, int height) {
  (void)game;
  (void)width;
  (void)height;
}
