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

enum {
  VAULT_ROOMS = 3, ROOM_HZ = 120, ROOM_HEALTH = 4, ROOM_PILLARS = 2, ROOM_ENEMIES = 6, ROOM_SHOTS = 40,
  ROOM_FIRE_TICKS = 15, ROOM_INVULNERABLE_TICKS = 96, ROOM_WINDUP_TICKS = 48
};
enum VaultMode { VAULT_RUN, VAULT_CLASSIC }; // Classic: trace 1001, final room only.

typedef struct {
  Vec2 move; // World-space stick, length clamped to one.
  Vec2 aim;  // World-space direction, not a cursor position. Zero keeps previous aim.
  int fire, restart; // Held fire, one-step restart pulse.
} RoomInput;

enum RoomPhase { ROOM_FIGHT, ROOM_CLEAR, ROOM_WON, ROOM_LOST };
enum RoomKind { ROOM_HOUND, ROOM_SENTRY };

typedef struct {
  Vec2 pos, aim;
  enum RoomKind kind;
  int hp, flash; // Stable slots: hp == 0 means dead.
  int cooldown; // Sentries lock their aim for the last ROOM_WINDUP_TICKS.
} RoomEnemy;

typedef struct {
  char name[16];
  Vec2 pillars[ROOM_PILLARS];
  RoomEnemy enemies[ROOM_ENEMIES];
} RoomDefinition;

extern const RoomDefinition vault_rooms[VAULT_ROOMS];

typedef struct {
  Vec2 pos, velocity;
  int life, hostile; // life == 0 means free.
} RoomShot;

// Caller-owned, no pointers into the reloadable image.
typedef struct {
  enum VaultMode mode;
  int index; // Zero-based index into vault_rooms.
  enum RoomPhase phase;
  unsigned tick;
  Vec2 player, aim;
  int hp, invulnerable, cooldown;
  RoomEnemy enemies[ROOM_ENEMIES];
  RoomShot shots[ROOM_SHOTS];
} Room;

typedef struct {
  unsigned hits, kills, volleys; // One bit per enemy slot.
  int fired, hurt, opened, entered, won, lost, restarted;
} RoomEvents;

void room_start(Room *room, enum VaultMode mode);
int room_shot_blocked(const Room *room, Vec2 pos);
RoomEvents room_step(Room *room, const RoomInput *input); // Exactly 1/ROOM_HZ second.

#endif
