#ifndef TITAN_FLIGHT_H
#define TITAN_FLIGHT_H

#include "src/game/game.h"
#include "src/physics/physics.h"
#include "src/titan_math.h"

// Gameplay stays in XY. Only the renderer introduces depth.
#define FIELD_X 15.5f
#define FIELD_Y 8.4f
#define TRACTOR_RANGE 3.6f
#define DOCK_X (-11.45f)
#define DOCK_RADIUS 0.90f
#define DOCK_SPEED 2.0f
#define DOCK_ALIGN 0.65f
#define DOCK_LOCK 0.95f
#define DOCK_RESULTS 1.4f
// The carrier's shield keeps solid rocks out of the landing area.
#define CARRIER_FRONT_CM (-940)
#define CARRIER_FRONT (CARRIER_FRONT_CM / 100.0f)
#define CARRIER_HALF_HEIGHT 3.0f

// Stable slots for every original rock and up to three one-shot fragments
// per rock. Fragments never split, so no recycling or allocation is needed.
enum { SECTORS = 5, ROCKS = 14, ROCK_SLOTS = ROCKS * 4, SHOTS = 24, SPARKS = 192, QUOTA = 6, HULL = 4 };
enum RockKind { STONE, LARGE, RICH, FRAGMENT };
#define FRAGMENT_GRACE 0.35f
enum Phase { READY, FLYING, PAUSED, LOST, RECOVERED };
enum Weapon { STANDARD = 1, SCATTER, LASER, RAIL, WEAPON_COUNT };
#define RAIL_FLASH 0.22f
// Number keys and replay IDs. Installed equipment uses one bit per ID.
enum Upgrade { NONE, ARMOR, TRACTOR, CANNON, JETS, UPGRADE_COUNT };

typedef struct {
  int turn, thrust, brake, fire;
  int pause, restart, focus_lost, new_run, advance;
  int upgrade, weapon; // Separate edges: old upgrade inputs must never change weapons.
} GameInput;

typedef struct {
  Body2D body;
  int hp;
  enum RockKind kind;
  float spin, flash, grace;
} Rock;

typedef struct {
  float x, y, vx, vy, life;
  int pellet;
} Particle;

typedef struct {
  enum Phase phase;
  Body2D ship;
  float heading, yaw_rate, bank, thrust;
  // Signed exhaust in ship-local axes, plus the torque from the yaw jets.
  float brake_right, brake_forward, yaw_jet;
  float shield, time, pickup, mineral_flash, dock_time;
  enum Weapon weapon;
  float cooldown, reload, charge;
  float laser_length, rail_flash, rail_length;
  Vec2 rail_origin, rail_dir; // Keep the discharge fixed in space as the ship turns.
  int hull, cargo, rich_cargo, next_spark;
  uint32_t seed, effects_rng;
  int sector, rock_count;
  int previous_score; // Bank on sector entry, after purchases.
  unsigned upgrades;
  int selected; // Pending choice at the carrier. Enter commits it.
  Rock rocks[ROCK_SLOTS]; // hp > 0: solid, 0: exposed core, -1: gone
  Particle shots[SHOTS], sparks[SPARKS];
} Flight;

// One simulation step shared by audio and recording. Rock masks use one bit per slot.
typedef struct {
  int fired, ignited, walls;
  int switched, charging, charged;
  int bay_opened, too_fast, docked;
  int purchased, selection_changed;
  float approach_speed;
  uint64_t hits, destroyed, collisions, damage, pickups;
} FlightEvents;

enum { CORE_POINTS = 100, EXTRA_POINTS = 250, RICH_BONUS = 200 };

static inline int fragment_count(enum RockKind kind) {
  return kind == RICH ? 3 : kind == LARGE ? 2 : 0;
}

static inline int flight_haul(const Flight *f) {
  int base = f->cargo <= QUOTA ? f->cargo * CORE_POINTS
                               : QUOTA * CORE_POINTS + (f->cargo - QUOTA) * EXTRA_POINTS;
  return base + f->rich_cargo * RICH_BONUS;
}

static inline int flight_score(const Flight *f) {
  return f->previous_score + (f->phase == RECOVERED ? flight_haul(f) : 0);
}

static inline int upgrade_price(int id) {
  static const int prices[UPGRADE_COUNT] = {[ARMOR]=1000, [TRACTOR]=600, [CANNON]=850, [JETS]=600};
  return prices[id];
}

static inline int installed(const Flight *f, int id) {
  return (f->upgrades >> (id-1)) & 1u;
}

static inline int can_buy(const Flight *f, int id) {
  return id > NONE && id < UPGRADE_COUNT && !installed(f, id) && upgrade_price(id) <= flight_score(f);
}

static inline int hull_capacity(const Flight *f) {
  return HULL + installed(f, ARMOR);
}

static inline Vec2 body_pos(const Body2D *body) {
  return v2(body->x, body->y);
}

// Use the same field cutoff for the sight and the actual shot.
static inline float beam_range(Vec2 origin, Vec2 dir) {
  float length = 2*(FIELD_X + FIELD_Y);
  if (dir.x != 0)
    length = fminf(length, (copysignf(FIELD_X, dir.x) - origin.x) / dir.x);
  if (dir.y != 0)
    length = fminf(length, (copysignf(FIELD_Y, dir.y) - origin.y) / dir.y);
  return length;
}

static inline int tractor_reaches(const Flight *f, float distance_sq) {
  float range = installed(f, TRACTOR) ? 4.3f : TRACTOR_RANGE;
  return distance_sq < range*range;
}

GameInput flight_controls(const TitanInput *input, enum Phase phase);
// Seed zero preserves the original, hand-placed field for v1 recordings.
void flight_start(Flight *flight, uint32_t seed, int sector);
FlightEvents flight_update(Flight *flight, const GameInput *input, float dt);
void flight_sound(AudioMixer *mixer, const Flight *flight, FlightEvents events);
void flight_record(GameTrace *trace, const GameInput *input, const Flight *flight, FlightEvents events);
void flight_draw(const Flight *flight, int width, int height);

#endif
