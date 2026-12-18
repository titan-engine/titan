#ifndef TITAN_GAME_H
#define TITAN_GAME_H

#include "titan.h"
#include "src/audio/audio.h"
#include "src/input.h"
#include <stdint.h>
#include <stdio.h>

#define GAME_HZ 120

#ifndef TITAN_GAME_STATE_VERSION
#define TITAN_GAME_STATE_VERSION 8
#endif

typedef struct Game Game;

typedef struct {
  int turn, thrust, brake, fire;
  int pause, restart, focus_lost, new_run, advance;
  int upgrade; // Number key pressed this step (1-4), zero otherwise.
} GameInput;

// Borrowed for one update. The engine owns both the stream and the clock.
typedef struct {
  FILE *file;
  uint64_t tick;
} GameTrace;

TITAN_API Game *game_create(const TitanAllocator *allocator, uint32_t seed);
TITAN_API void game_destroy(Game *game, const TitanAllocator *allocator);
TITAN_API uint64_t game_tick(Game *game, uint64_t step);
// Live play maps the borrowed snapshot to the same controls replay consumes.
// Both outputs are optional and borrowed for this step only.
TITAN_API void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace);
TITAN_API void game_update(Game *game, const GameInput *input, float dt, AudioMixer *audio, GameTrace *trace);
TITAN_API void game_draw(const Game *game, int width, int height);

#endif
