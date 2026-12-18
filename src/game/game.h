#ifndef TITAN_GAME_H
#define TITAN_GAME_H

#include "titan.h"
#include <stdint.h>

#ifndef TITAN_GAME_STATE_VERSION
#define TITAN_GAME_STATE_VERSION 1
#endif

typedef struct Game Game;

TITAN_API Game *game_create(const TitanAllocator *allocator);
TITAN_API void game_destroy(Game *game, const TitanAllocator *allocator);
TITAN_API uint64_t game_tick(Game *game, uint64_t step);

#endif
