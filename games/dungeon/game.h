#ifndef TITAN_DUNGEON_GAME_H
#define TITAN_DUNGEON_GAME_H

#include "room.h"
#include "src/game/game.h"
#include "src/game/bindings.h"

enum DungeonAction { MOVE_UP, MOVE_LEFT, MOVE_DOWN, MOVE_RIGHT, FIRE, PAUSE, RETRY, DUNGEON_ACTIONS };

// Private, instance-owned state. Bump Dungeon's state version in configure.py
// for incompatible changes here or in Room.
struct Game {
  Room room;
  uint64_t ticks; // Headless counter, independent of the playable room.
  int paused, wait_for_release;
  Binding bindings[DUNGEON_ACTIONS];
};

#endif
