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
#define ROOM_BRUTE_RADIUS 0.68f
#define ROOM_RUSH_STRIDE (15.0f / ROOM_HZ)
#define ROOM_BLAST_RADIUS 2.4f // Measured to the player's center.
#define ROOM_SNIPER_SPEED 22.0f

enum {
  ROOM_HZ = 120, ROOM_HEALTH = 4, ROOM_PILLARS = 2, ROOM_ENEMIES = 6, ROOM_SHOTS = 40,
  ROOM_FIRE_TICKS = 15, ROOM_INVULNERABLE_TICKS = 96, ROOM_WINDUP_TICKS = 48,
  ROOM_BRACE_TICKS = 90, ROOM_RUSH_TICKS = 96, ROOM_FUSE_TICKS = 108,
  ROOM_BLAST_TICKS = 30, ROOM_SCOPE_TICKS = 102
};
extern const Vec2 room_pillars[ROOM_PILLARS];

typedef struct {
  Vec2 move; // World-space stick, length clamped to one.
  Vec2 aim;  // World-space direction, not a cursor position. Zero keeps previous aim.
  int fire, restart; // Held fire, one-step restart pulse.
} RoomInput;

enum RoomPhase { ROOM_FIGHT, ROOM_CLEAR, ROOM_WON, ROOM_LOST };
enum RoomKind { ROOM_HOUND, ROOM_SENTRY, ROOM_BRUTE, ROOM_CRAWLER, ROOM_SNIPER };
enum RoomAction { ROOM_READY, ROOM_BRACED, ROOM_RUSHING, ROOM_STUNNED, ROOM_FUSED, ROOM_BLAST };

typedef struct {
  Vec2 pos, aim;
  enum RoomKind kind;
  int hp, flash; // Stable slots: hp == 0 means dead.
  int cooldown; // Ticks left in the current action, or until a ranged attack.
  enum RoomAction action;
} RoomEnemy;

enum RoomBolt { ROOM_PLAYER_BOLT, ROOM_SENTRY_BOLT, ROOM_SNIPER_BOLT };

typedef struct {
  Vec2 pos, velocity;
  int life; // life == 0 means free.
  enum RoomBolt kind;
} RoomShot;

// Caller-owned, no pointers into the reloadable image.
typedef struct {
  enum RoomPhase phase;
  unsigned tick;
  int foundry;
  Vec2 player, aim;
  int hp, invulnerable, cooldown;
  RoomEnemy enemies[ROOM_ENEMIES];
  RoomShot shots[ROOM_SHOTS];
} Room;

typedef struct {
  unsigned hits, kills, volleys, rushes, crashes, blasts, snipes; // One bit per enemy slot.
  int fired, hurt, opened, won, lost, restarted;
} RoomEvents;

void room_start(Room *room);
void room_start_foundry(Room *room);
// Shared with the floor telegraphs so they stop at the same cover as attacks.
int room_blocked(Vec2 pos, float radius);
int room_rush_ticks(const RoomEnemy *brute);
RoomEvents room_step(Room *room, const RoomInput *input); // Exactly 1/ROOM_HZ second.

#endif
