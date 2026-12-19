#ifndef TITAN_DUNGEON_GAME_H
#define TITAN_DUNGEON_GAME_H

#include "presentation.h"
#include "src/game/game.h"

// Private, instance-owned state. Bump Dungeon's state version in configure.py
// for incompatible changes here or in Room.
struct Game {
  Room room;
  uint64_t ticks; // Headless counter, independent of the playable room.
  int paused, wait_for_release;
  DungeonEffects effects;
  int shake;
};

#endif
