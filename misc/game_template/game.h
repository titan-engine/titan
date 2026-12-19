#ifndef TITAN_@NAME@_GAME_H
#define TITAN_@NAME@_GAME_H

#include "src/game/game.h"

// Bump TITAN_GAME_STATE_VERSION in configure.py for incompatible changes.
enum { SPARKS = 5 };
struct Game {
  uint64_t ticks;
  Vec2 player;
  int collected[SPARKS];
  int score;
};

#endif
