#ifndef TITAN_DUNGEON_ROOM_H
#define TITAN_DUNGEON_ROOM_H

#include "src/titan_math.h"

// World origin at room center, +Y north. The door spans +/- ROOM_DOOR_X
// on the north wall. All timers count down in simulation ticks.
#define ROOM_X 12.0f
#define ROOM_Y 7.0f
#define ROOM_DOOR_X 1.6f
#define ROOM_PILLAR_RADIUS 1.5f
#define ROOM_PLAYER_RADIUS 0.42f
#define ROOM_ENEMY_RADIUS 0.48f
#define ROOM_SHOT_RADIUS 0.12f
#define CROWN_RADIUS 1.36f
#define BRAND_RADIUS 1.65f

enum {
  ROOM_HZ = 120, ROOM_HEALTH = 4, ROOM_PILLARS = 2, ROOM_ENEMIES = 6, ROOM_SHOTS = 40,
  ROOM_FIRE_TICKS = 15, ROOM_INVULNERABLE_TICKS = 96, ROOM_WINDUP_TICKS = 48,
  CROWN_HEALTH = 108, CROWN_BREAK_TICKS = 72, BRAND_BURST_TICKS = 28
};
extern const Vec2 room_pillars[ROOM_PILLARS];

typedef struct {
  Vec2 move; // World-space stick, length clamped to one.
  Vec2 aim;  // World-space direction, not a cursor position. Zero keeps previous aim.
  int fire, restart, toggle_boss; // Held fire; one-step restart / encounter switch.
} RoomInput;

enum RoomPhase { ROOM_FIGHT, ROOM_CLEAR, ROOM_WON, ROOM_LOST };
enum RoomKind { ROOM_HOUND, ROOM_SENTRY, ROOM_CROWN };

typedef struct {
  Vec2 pos, aim;
  enum RoomKind kind;
  int hp, flash; // Stable slots: hp == 0 means dead.
  int cooldown; // Sentries lock their aim for the last ROOM_WINDUP_TICKS.
} RoomEnemy;

typedef struct {
  Vec2 pos, velocity;
  int life, hostile; // life == 0 means free.
} RoomShot;

// Caller-owned, no pointers into the reloadable image.
typedef struct {
  enum RoomPhase phase;
  unsigned tick;
  Vec2 player, aim;
  int hp, invulnerable, cooldown;
  RoomEnemy enemies[ROOM_ENEMIES];
  RoomShot shots[ROOM_SHOTS];
  // In the boss encounter slot zero is the Crown, even after its defeat.
  Vec2 brand;
  int burst, shatter;
} Room;

typedef struct {
  unsigned hits, kills, volleys; // One bit per enemy slot.
  int fired, hurt, opened, won, lost, restarted;
  int locked, shattered;
} RoomEvents;

// One pattern definition for simulation, warning geometry and audio.
typedef struct {
  int phase, windup, recovery, bolts, brands;
} CrownPattern;

CrownPattern crown_pattern(int hp);
Vec2 crown_bolt(Vec2 aim, int index);
Vec2 crown_brand(Vec2 target, int index);

void room_start(Room *room);
RoomEvents room_step(Room *room, const RoomInput *input); // Exactly 1/ROOM_HZ second.

#endif
