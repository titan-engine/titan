#include "flight.h"

#include <math.h>
#include <string.h>

// Accelerations are per unit mass, time in seconds, angles in radians.
#define ENGINE_FORCE 13.5f
#define BRAKE_FORCE 34.0f
#define COAST_DRAG 0.12f
#define CRUISE_SPEED 9.0f
#define TURN_RATE 3.8f
#define TURN_ACCEL 38.0f
#define COUNTER_TORQUE 55.0f
#define FIRE_INTERVAL 0.15f

void flight_reset(Flight *f) {
  static const Body2D belt[ROCKS] = {
    {  0.0f,  5.3f,  0.28f, -0.2f,  1.15f},
    { -6.8f,  2.8f,  1.1f,  -0.7f,  1.55f},
    {  7.5f,  4.9f, -1.2f,  -0.4f,  0.91f},
    { 12.7f, -0.5f, -0.9f,   0.55f, 1.35f},
    { -4.5f, -5.7f, -0.6f,   0.7f,  0.93f},
    {-12.8f, -2.6f,  0.95f,  0.4f,  1.23f},
    {  7.4f, -4.9f,  0.65f,  0.9f,  1.68f},
    {-11.9f,  6.5f,  0.75f, -0.85f, 0.74f},
    {  3.9f,  1.1f,  0.45f, -0.95f, 0.70f},
  };
  memset(f, 0, sizeof(*f));
  f->ship = (Body2D){0, -1, 0, 0, 0.48f};
  f->heading = 1.57079633f;
  f->hull = HULL;
  f->seed = 2027;
  for (int i = 0; i < ROCKS; i++) {
    f->rocks[i].body = belt[i];
    f->rocks[i].hp = 1 + (int)(belt[i].radius * 2);
    f->rocks[i].spin = i * 47;
  }
}

static float random_unit(Flight *f) {
  f->seed = f->seed * 1664525u + 1013904223u;
  return (f->seed >> 8) / 16777216.0f;
}

static void burst(Flight *f, float x, float y, int count) {
  for (int i = 0; i < count; i++) {
    float a = random_unit(f) * 6.2831853f, v = 1 + 6 * random_unit(f);
    Particle *p = &f->sparks[f->next_spark];
    f->next_spark = (f->next_spark + 1) % SPARKS;
    *p = (Particle){x, y, v*cosf(a), v*sinf(a), 0.1f + 0.42f * random_unit(f)};
  }
}

static void move_particle(Particle *p, float dt) {
  p->x += p->vx * dt;
  p->y += p->vy * dt;
  p->life -= dt;
}

static void steer(Flight *f, int turn, float dt) {
  // The pilot asks for a turn rate. Opposite jets cut rotation on release
  // or reversal, without snapping the nose to a new heading.
  float target = turn * TURN_RATE;
  float torque = !turn || turn * f->yaw_rate < 0 ? COUNTER_TORQUE : TURN_ACCEL;
  float change = fminf(torque * dt, fmaxf(-torque * dt, target - f->yaw_rate));
  f->yaw_jet = dt > 0 ? change / (COUNTER_TORQUE * dt) : 0;
  f->heading += (f->yaw_rate + 0.5f * change) * dt;
  f->yaw_rate += change;
  f->bank += (f->yaw_rate / TURN_RATE - f->bank) * (1 - expf(-15 * dt));
}

static void propel(Flight *f, const GameInput *input, float x, float y, float dt) {
  Body2D *s = &f->ship;
  float forward = x*s->vx + y*s->vy;
  f->brake_forward = f->brake_right = 0;
  if (input->brake) {
    // Cut the main engine. Fire the maneuvering jets against actual travel,
    // even when sliding sideways or backwards. Never brake past zero.
    f->thrust = 0;
    float speed = sqrtf(s->vx*s->vx + s->vy*s->vy);
    if (speed > 0) {
      float impulse = BRAKE_FORCE * dt;
      float scale = 1 / fmaxf(speed, impulse);
      f->brake_forward = forward * scale;
      f->brake_right = (y*s->vx - x*s->vy) * scale;
      float remaining = fmaxf(0, 1 - impulse / speed);
      s->vx *= remaining;
      s->vy *= remaining;
    }
    return;
  }

  // Ease off the engine near cruise instead of clipping the velocity vector.
  // A turn still gives full thrust across or against the current drift.
  float headroom = fminf(1, fmaxf(0, (CRUISE_SPEED - forward) / 4));
  float target = input->thrust * headroom;
  float spool = target > f->thrust ? 0.045f : 0.032f;
  f->thrust += (target - f->thrust) * (1 - expf(-dt / spool));
  float coast = expf(-COAST_DRAG * dt);
  s->vx = s->vx * coast + x * ENGINE_FORCE * f->thrust * dt;
  s->vy = s->vy * coast + y * ENGINE_FORCE * f->thrust * dt;
}

static void pilot(Flight *f, const GameInput *input, float dt, FlightEvents *events) {
  Body2D *s = &f->ship;
  steer(f, input->turn, dt);
  float x = cosf(f->heading), y = sinf(f->heading);
  float previous = f->thrust;
  propel(f, input, x, y, dt);
  events->ignited = previous < 0.03f && f->thrust >= 0.03f;
  events->walls = physics_move(s, dt, FIELD_X, FIELD_Y);
  f->shield = fmaxf(0, f->shield - dt);
  f->pickup = fmaxf(0, f->pickup - dt);
  f->cooldown -= dt;
  if (input->fire && f->cooldown <= 0) {
    for (int i = 0; i < SHOTS; i++) {
      if (f->shots[i].life > 0)
        continue;
      f->shots[i] = (Particle){s->x + x*0.85f, s->y + y*0.85f,
                               s->vx + x*26, s->vy + y*26, 1.1f};
      f->cooldown = FIRE_INTERVAL;
      events->fired = 1;
      break;
    }
  }
}

static void collect(Flight *f, Rock *rock, float dt) {
  Body2D *core = &rock->body;
  float x = f->ship.x - core->x, y = f->ship.y - core->y;
  float d2 = x*x + y*y;
  if (d2 < 0.8f * 0.8f) {
    rock->hp = -1;
    f->cargo++;
    f->pickup = 0.5f;
    burst(f, core->x, core->y, 20);
  } else if (d2 < TRACTOR_RANGE * TRACTOR_RANGE) {
    core->vx += (x * 42 - core->vx * 7) * dt;
    core->vy += (y * 42 - core->vy * 7) * dt;
  }
}

static void hit_rock(Flight *f, Rock *rock) {
  Body2D *b = &rock->body;
  for (int i = 0; i < SHOTS; i++) {
    Particle *p = &f->shots[i];
    if (p->life <= 0)
      continue;
    float dx = b->x - p->x, dy = b->y - p->y;
    if (dx*dx + dy*dy > b->radius * b->radius)
      continue;
    p->life = 0;
    rock->flash = 0.1f;
    if (--rock->hp == 0) {
      burst(f, b->x, b->y, 40);
      b->radius = 0.26f;
      b->vx *= 0.2f;
      b->vy *= 0.2f;
      break;
    }
    burst(f, p->x, p->y, 7);
  }
}

FlightEvents flight_update(Flight *f, const GameInput *input, float dt) {
  FlightEvents events = {0};
  if (input->restart) {
    flight_reset(f);
    return events;
  }
  if (input->focus_lost && f->phase == FLYING)
    f->phase = PAUSED;
  else if (input->pause && (f->phase == FLYING || f->phase == PAUSED))
    f->phase = f->phase == FLYING ? PAUSED : FLYING;
  if (f->phase == PAUSED)
    return events;
  f->time += dt;
  for (int i = 0; i < SPARKS; i++)
    if (f->sparks[i].life > 0)
      move_particle(&f->sparks[i], dt);
  if (f->phase == READY && (input->thrust || input->fire || input->turn))
    f->phase = FLYING;
  if (f->phase != FLYING)
    return events;

  pilot(f, input, dt, &events);
  for (int i = 0; i < SHOTS; i++) {
    Particle *p = &f->shots[i];
    if (p->life <= 0)
      continue;
    move_particle(p, dt);
    if (fabsf(p->x) > FIELD_X || fabsf(p->y) > FIELD_Y)
      p->life = 0;
  }
  for (int i = 0; i < ROCKS; i++) {
    Rock *rock = &f->rocks[i];
    if (rock->hp < 0)
      continue;
    rock->spin += (13 + i * 3) * dt;
    rock->flash = fmaxf(0, rock->flash - dt);
    physics_move(&rock->body, dt, FIELD_X, FIELD_Y);
    if (rock->hp == 0) {
      collect(f, rock, dt);
      if (rock->hp < 0)
        events.pickups |= 1u << i;
      continue;
    }
    int hp = rock->hp;
    hit_rock(f, rock);
    if (rock->hp == 0) {
      events.destroyed |= 1u << i;
      continue;
    }
    if (rock->hp < hp)
      events.hits |= 1u << i;
    for (int j = 0; j < i; j++)
      if (f->rocks[j].hp > 0)
        physics_contact(&rock->body, &f->rocks[j].body);
    if (!physics_contact(&f->ship, &rock->body))
      continue;
    events.collisions |= 1u << i;
    if (f->shield <= 0) {
      events.damage |= 1u << i;
      f->hull--;
      f->shield = 1.6f;
      burst(f, f->ship.x, f->ship.y, 26);
    }
  }
  if (f->hull == 0)
    f->phase = LOST;
  else if (f->cargo >= QUOTA)
    f->phase = RECOVERED;
  return events;
}
