#ifndef TITAN_DUNGEON_ROOM_H
#define TITAN_DUNGEON_ROOM_H

#include "src/titan_math.h"
#include <stdint.h>

// World origin at room center, +Y north. The door spans +/- ROOM_DOOR_X
// on the north wall. All timers count down in simulation ticks.
#define ROOM_X 12.0f
#define ROOM_Y 7.0f
#define ROOM_DOOR_X 1.6f
#define ROOM_PILLAR_RADIUS 1.5f
#define ROOM_PLAYER_RADIUS 0.42f
#define ROOM_ENEMY_RADIUS 0.48f
#define ROOM_SHOT_RADIUS 0.12f

enum {
  ROOM_HZ = 120, ROOM_HEALTH = 4, ROOM_PILLARS = 2, ROOM_ENEMIES = 6, ROOM_SHOTS = 72,
  ROOM_FIRE_TICKS = 15, ROOM_INVULNERABLE_TICKS = 96, ROOM_WINDUP_TICKS = 48
};
extern const Vec2 room_pillars[ROOM_PILLARS];

typedef struct {
  Vec2 move; // World-space stick, length clamped to one.
  Vec2 aim;  // World-space direction, not a cursor position. Zero keeps previous aim.
  int fire, restart; // Held fire, one-step restart pulse.
  int reward; // One-step choice, 1..3. Zero means no selection.
} RoomInput;

enum RoomPhase { ROOM_FIGHT, ROOM_REWARD, ROOM_CLEAR, ROOM_WON, ROOM_LOST };
enum RoomReward { ROOM_NONE, ROOM_PIERCING, ROOM_MULTISHOT, ROOM_LIFESTEAL };
enum RoomKind { ROOM_HOUND, ROOM_SENTRY };

typedef struct {
  Vec2 pos, aim;
  enum RoomKind kind;
  int hp, flash; // Stable slots: hp == 0 means dead.
  int cooldown; // Sentries lock their aim for the last ROOM_WINDUP_TICKS.
} RoomEnemy;

typedef struct {
  Vec2 pos, velocity;
  int life, hostile; // life == 0 means free.
  unsigned hit_mask; // A piercing bolt hits each enemy slot at most once.
} RoomShot;

// Caller-owned, no pointers into the reloadable image.
typedef struct {
  uint32_t seed; // Zero preserves the classic single-room replay.
  int encounter;
  enum RoomReward reward;
  enum RoomPhase phase;
  unsigned tick;
  Vec2 player, aim;
  int hp, invulnerable, cooldown;
  RoomEnemy enemies[ROOM_ENEMIES];
  RoomShot shots[ROOM_SHOTS];
} Room;

typedef struct {
  unsigned hits, kills, volleys; // One bit per enemy slot.
  int fired, hurt, opened, won, lost, restarted;
  int offered, picked, advanced, healed;
} RoomEvents;

void room_start(Room *room, uint32_t seed);
RoomEvents room_step(Room *room, const RoomInput *input); // Exactly 1/ROOM_HZ second.

#endif
