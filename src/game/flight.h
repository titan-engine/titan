#ifndef TITAN_FLIGHT_H
#define TITAN_FLIGHT_H

#include "game.h"
#include "src/physics/physics.h"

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

enum { SECTORS = 5, ROCKS = 14, SHOTS = 24, SPARKS = 192, QUOTA = 6, HULL = 4 };
enum Phase { READY, FLYING, PAUSED, LOST, RECOVERED };

typedef struct {
  Body2D body;
  int hp;
  float spin, flash;
} Rock;

typedef struct {
  float x, y, vx, vy, life;
} Particle;

typedef struct {
  enum Phase phase;
  Body2D ship;
  float heading, yaw_rate, bank, thrust;
  // Signed exhaust in ship-local axes, plus the torque from the yaw jets.
  float brake_right, brake_forward, yaw_jet;
  float cooldown, shield, time, pickup, dock_time;
  int hull, cargo, next_spark;
  uint32_t seed, effects_rng;
  int sector, rock_count;
  int previous_score; // Completed sectors only. Retrying never duplicates points.
  Rock rocks[ROCKS]; // hp > 0: rock, 0: exposed core, -1: collected
  Particle shots[SHOTS], sparks[SPARKS];
} Flight;

// One simulation step shared by audio and recording. Rock masks use one bit per slot.
typedef struct {
  int fired, ignited, walls;
  int bay_opened, too_fast, docked;
  float approach_speed;
  unsigned hits, destroyed, collisions, damage, pickups;
} FlightEvents;

enum { CORE_POINTS = 100, EXTRA_POINTS = 250 };

static inline int flight_haul(const Flight *f) {
  return f->cargo <= QUOTA ? f->cargo * CORE_POINTS
                           : QUOTA * CORE_POINTS + (f->cargo - QUOTA) * EXTRA_POINTS;
}

static inline int flight_score(const Flight *f) {
  return f->previous_score + (f->phase == RECOVERED ? flight_haul(f) : 0);
}

// Seed zero preserves the original, hand-placed field for v1 recordings.
void flight_start(Flight *flight, uint32_t seed, int sector);
FlightEvents flight_update(Flight *flight, const GameInput *input, float dt);
void flight_sound(AudioMixer *mixer, const Flight *flight, FlightEvents events);
void flight_record(GameTrace *trace, const GameInput *input, const Flight *flight, FlightEvents events);
void flight_draw(const Flight *flight, int width, int height);

#endif
