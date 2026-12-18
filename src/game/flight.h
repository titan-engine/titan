#ifndef TITAN_FLIGHT_H
#define TITAN_FLIGHT_H

#include "game.h"
#include "src/physics/physics.h"

// Gameplay stays in XY. Only the renderer introduces depth.
#define FIELD_X 15.5f
#define FIELD_Y 8.4f
#define TRACTOR_RANGE 3.6f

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
  float cooldown, shield, time, pickup;
  int hull, cargo, next_spark;
  uint32_t seed, effects_rng;
  int sector, rock_count;
  Rock rocks[ROCKS]; // hp > 0: rock, 0: exposed core, -1: collected
  Particle shots[SHOTS], sparks[SPARKS];
} Flight;

// One simulation step shared by audio and recording. Rock masks use one bit per slot.
typedef struct {
  int fired, ignited, walls;
  unsigned hits, destroyed, collisions, damage, pickups;
} FlightEvents;

// Seed zero preserves the original, hand-placed field for v1 recordings.
void flight_start(Flight *flight, uint32_t seed, int sector);
FlightEvents flight_update(Flight *flight, const GameInput *input, float dt);
void flight_sound(AudioMixer *mixer, const Flight *flight, FlightEvents events);
void flight_record(GameTrace *trace, const GameInput *input, const Flight *flight, FlightEvents events);
void flight_draw(const Flight *flight, int width, int height);

#endif
