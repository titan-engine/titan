#ifndef TITAN_DUNGEON_GAME_H
#define TITAN_DUNGEON_GAME_H

#include "room.h"
#include "src/game/game.h"

#ifndef NDEBUG
enum { EDIT_PILLAR = 1 + ROOM_ENEMIES, EDIT_SLOTS = EDIT_PILLAR + ROOM_PILLARS };

typedef struct {
  enum { EDIT_OFF, EDIT_LAYOUT, EDIT_TEST } mode;
  Room suspended;
  int was_paused;
  RoomLayout draft;
  int selected, dragging;
  Vec2 offset;
  enum { EDIT_VALID, EDIT_RESET, EDIT_LOADED, EDIT_SAVED, EDIT_LOAD_FAILED, EDIT_SAVE_FAILED } status;
} RoomEditor;

int editor_update(Game *game, const TitanInput *input, AudioMixer *audio);
const char *editor_validate(const RoomLayout *layout, unsigned *invalid);
const char *editor_name(int slot);
Vec2 editor_position(const RoomLayout *layout, int slot);
#endif

// Private, instance-owned state. Bump Dungeon's state version in configure.py
// for incompatible changes here or in Room.
struct Game {
  Room room;
  uint64_t ticks; // Headless counter, independent of the playable room.
  int paused, wait_for_release;
#ifndef NDEBUG
  RoomEditor editor;
#endif
};

#endif
