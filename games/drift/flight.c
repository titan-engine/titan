#include "flight.h"
#include "src/random.h"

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

// Shuffle cells without replacement. Leaving room for the entire rock
// inside its cell prevents overlap without a placement retry loop. Use
// hundredths of a world unit so placement decisions are integer-only.
static void generate_belt(Flight *f) {
  enum { COLS = 6, ROWS = 4, WIDTH = 500, HEIGHT = 410 };
  _Static_assert(7 + SECTORS + 2 <= ROCKS, "Not enough rock slots");
  _Static_assert(ROCKS <= (COLS-2)*ROWS - 2, "Not enough cells outside spawn and carrier");
  int cells[COLS*ROWS];
  int remaining = COLS*ROWS;
  for (int i = 0; i < remaining; i++)
    cells[i] = i;

  // Never use the particle stream here: previous fights must not affect
  // retries or the next sector. Mix the sector into the run seed.
  uint32_t rng = f->seed ^ (0x9e3779b9u * f->sector);
  // Vary the starting density by run, then add one rock per sector.
  int count = 7 + f->sector + (int)(f->seed % 3);
  while (f->rock_count < count) {
    int pick = (int)random_below(&rng, remaining);
    int cell = cells[pick];
    cells[pick] = cells[--remaining];
    int radius = 65 + (int)random_below(&rng, 100);
    int inset = radius + 16;
    int x = (cell % COLS - COLS/2)*WIDTH + inset + (int)random_below(&rng, WIDTH-2*inset);
    int y = (cell / COLS - ROWS/2)*HEIGHT + inset + (int)random_below(&rng, HEIGHT-2*inset);
    // Reserve the two left-edge cells occupied by the carrier. Keep the
    // adjacent pair usable, even in a full 14-rock sector.
    if (cell / COLS == 1 || cell / COLS == 2) {
      if (cell % COLS == 0)
        continue;
      if (cell % COLS == 1 && x - inset < CARRIER_FRONT_CM)
        x = CARRIER_FRONT_CM + inset;
    }
    // Spawn at (0,-1). Only the middle two columns can fail this test.
    int clear = radius + 400;
    if (x*x + (y+100)*(y+100) < clear*clear)
      continue;
    float angle = random_unit(&rng) * TITAN_TAU;
    float speed = 0.4f + 0.19f*(f->sector-1) + 0.95f*random_unit(&rng);
    Vec2 drift = v2_scale(v2_dir(angle), speed);
    Rock *rock = &f->rocks[f->rock_count++];
    rock->body = (Body2D){x/100.0f, y/100.0f, drift.x, drift.y, radius/100.0f};
    rock->spin = random_unit(&rng) * 360;
    rock->kind = radius >= 130 ? LARGE : STONE;
  }
  // Promote the largest deposits without consuming more layout randomness.
  for (int n = 0; n < (f->sector >= 3 ? 2 : 1); n++) {
    Rock *largest = NULL;
    for (int i = 0; i < count; i++) {
      Rock *r = &f->rocks[i];
      if (r->kind != RICH && (!largest || r->body.radius > largest->body.radius))
        largest = r;
    }
    largest->kind = RICH;
  }
}

void flight_start(Flight *f, uint32_t seed, int sector) {
  static const Body2D classic[] = {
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
  f->seed = seed;
  f->sector = sector;
  f->effects_rng = 2027;
  if (seed) {
    generate_belt(f);
  } else {
    f->rock_count = sizeof(classic)/sizeof(classic[0]);
    for (int i = 0; i < f->rock_count; i++) {
      f->rocks[i].body = classic[i];
      f->rocks[i].spin = i * 47;
    }
  }
  for (int i = 0; i < f->rock_count; i++)
    f->rocks[i].hp = 1 + (int)(f->rocks[i].body.radius * 2);
}

static void burst(Flight *f, float x, float y, int count) {
  for (int i = 0; i < count; i++) {
    float a = random_unit(&f->effects_rng) * TITAN_TAU;
    Vec2 v = v2_scale(v2_dir(a), 1 + 6 * random_unit(&f->effects_rng));
    Particle *p = &f->sparks[f->next_spark];
    f->next_spark = (f->next_spark + 1) % SPARKS;
    *p = (Particle){x, y, v.x, v.y, 0.1f + 0.42f * random_unit(&f->effects_rng)};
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
  float change = clampf(target - f->yaw_rate, -torque * dt, torque * dt);
  f->yaw_jet = dt > 0 ? change / (COUNTER_TORQUE * dt) : 0;
  f->heading += (f->yaw_rate + 0.5f * change) * dt;
  f->yaw_rate += change;
  f->bank = lerpf(f->bank, f->yaw_rate / TURN_RATE, 1 - expf(-15 * dt));
}

static int boost_requested(const Flight *f, const GameInput *input) {
  return input->boost && !input->brake && installed(f, AFTERBURNER) && !f->boost_cd;
}

static void equipment_step(Flight *f, const GameInput *input, FlightEvents *events) {
  if (f->shield_cd) f->shield_cd--;
  if (f->pulse_cd) f->pulse_cd--;
  if (f->boost_cd) f->boost_cd--;
  if (f->boost_ticks) f->boost_ticks--;
  if (input->pulse && installed(f, PULSE) && !f->pulse_cd) {
    f->pulse_cd = PULSE_RECHARGE;
    events->pulsed = 1;
  }
  if (input->brake)
    f->boost_ticks = 0;
  else if (boost_requested(f, input)) {
    f->boost_cd = BOOST_RECHARGE;
    f->boost_ticks = BOOST_DURATION;
    events->boosted = 1;
  }
}

static void propel(Flight *f, const GameInput *input, Vec2 nose, float dt) {
  Body2D *s = &f->ship;
  Vec2 velocity = v2(s->vx, s->vy);
  float forward = v2_dot(nose, velocity);
  f->brake_forward = f->brake_right = 0;
  if (input->brake) {
    // Cut the main engine. Fire the maneuvering jets against actual travel,
    // even when sliding sideways or backwards. Never brake past zero.
    f->thrust = 0;
    float speed = v2_len(velocity);
    if (speed > 0) {
      float impulse = BRAKE_FORCE * (installed(f, JETS) ? 1.2f : 1) * dt;
      float scale = 1 / fmaxf(speed, impulse);
      f->brake_forward = forward * scale;
      f->brake_right = v2_cross(velocity, nose) * scale;
      float remaining = fmaxf(0, 1 - impulse / speed);
      s->vx *= remaining;
      s->vy *= remaining;
    }
    return;
  }

  // Ease off the engine near cruise instead of clipping the velocity vector.
  // A turn still gives full thrust across or against the current drift.
  float cruise = f->boost_ticks ? 14.0f : CRUISE_SPEED;
  float force = f->boost_ticks ? 2.4f * ENGINE_FORCE : ENGINE_FORCE;
  float headroom = clampf((cruise - forward) / 4, 0, 1);
  float target = (input->thrust || f->boost_ticks) * headroom;
  float spool = target > f->thrust ? 0.045f : 0.032f;
  f->thrust = lerpf(f->thrust, target, 1 - expf(-dt / spool));
  float coast = expf(-COAST_DRAG * dt);
  s->vx = s->vx * coast + nose.x * force * f->thrust * dt;
  s->vy = s->vy * coast + nose.y * force * f->thrust * dt;
}

static void pilot(Flight *f, const GameInput *input, float dt, FlightEvents *events) {
  Body2D *s = &f->ship;
  steer(f, input->turn, dt);
  Vec2 nose = v2_dir(f->heading);
  float previous = f->thrust;
  propel(f, input, nose, dt);
  events->ignited = previous < 0.03f && f->thrust >= 0.03f;
  events->walls = physics_move(s, dt, FIELD_X, FIELD_Y);
  f->shield = fmaxf(0, f->shield - dt);
  f->pickup = fmaxf(0, f->pickup - dt);
  f->mineral_flash = fmaxf(0, f->mineral_flash - dt);
  f->cooldown -= dt;
  if (input->fire && f->cooldown <= 0) {
    for (int i = 0; i < SHOTS; i++) {
      if (f->shots[i].life > 0)
        continue;
      Vec2 muzzle = v2_add_scaled(body_pos(s), nose, 0.85f);
      Vec2 velocity = v2_add_scaled(v2(s->vx, s->vy), nose, 26);
      f->shots[i] = (Particle){muzzle.x, muzzle.y, velocity.x, velocity.y, 1.1f};
      f->cooldown = FIRE_INTERVAL * (installed(f, CANNON) ? 0.8f : 1);
      events->fired = 1;
      break;
    }
  }
}

static void collect(Flight *f, Rock *rock, float dt) {
  Body2D *core = &rock->body;
  Vec2 pull = v2_sub(body_pos(&f->ship), body_pos(core));
  float d2 = v2_len_sq(pull);
  if (d2 < 0.8f * 0.8f) {
    rock->hp = -1;
    f->cargo++;
    if (rock->kind == RICH) {
      f->rich_cargo++;
      f->mineral_flash = 1;
    }
    f->pickup = 0.5f;
    burst(f, core->x, core->y, 20);
  } else if (tractor_reaches(f, d2)) {
    core->vx += (pull.x * 42 - core->vx * 7) * dt;
    core->vy += (pull.y * 42 - core->vy * 7) * dt;
  }
}

static void fracture(Flight *f, const Rock *rock) {
  const Body2D *b = &rock->body;
  // Eject sideways and away from the pilot, not straight back down the
  // firing lane. Even a wall reflection gives the pilot time to react.
  float angle = atan2f(b->y - f->ship.y, b->x - f->ship.x);
  int count = fragment_count(rock->kind);
  for (int i = 0; i < count; i++) {
    float a = angle + (i == 0 ? -1.32f : i == 1 ? 1.32f : 0);
    Vec2 dir = v2_dir(a);
    Vec2 pos = v2_add_scaled(body_pos(b), dir, b->radius * 0.6f);
    Vec2 velocity = v2_scale(dir, 3.2f + 0.4f*i);
    Rock *piece = &f->rocks[f->rock_count++];
    *piece = (Rock){.kind=FRAGMENT, .hp=1, .grace=FRAGMENT_GRACE, .spin=rock->spin + 120*i,
                    .body={pos.x, pos.y, velocity.x, velocity.y, 0.36f}};
  }
}

static void hit_rock(Flight *f, Rock *rock) {
  Body2D *b = &rock->body;
  for (int i = 0; i < SHOTS; i++) {
    Particle *p = &f->shots[i];
    if (p->life <= 0)
      continue;
    if (!v2_in_circle(v2(p->x, p->y), body_pos(b), b->radius))
      continue;
    p->life = 0;
    rock->flash = 0.1f;
    if (--rock->hp == 0) {
      if (rock->kind == FRAGMENT) {
        rock->hp = -1;
        burst(f, b->x, b->y, 8);
        break;
      }
      if (fragment_count(rock->kind))
        fracture(f, rock);
      burst(f, b->x, b->y, 40);
      b->radius = 0.26f;
      b->vx *= 0.2f;
      b->vy *= 0.2f;
      break;
    }
    burst(f, p->x, p->y, 7);
  }
}

// The ship flies above the deck. Deflect asteroids at the shield's nearest
// edge so they can't park on the pad or knock a slow pilot out of the bay.
static void protect_bay(Body2D *b) {
  float dx = CARRIER_FRONT + b->radius - b->x;
  float dy = CARRIER_HALF_HEIGHT + b->radius - fabsf(b->y);
  if (dx <= 0 || dy <= 0)
    return;
  if (dx < dy) {
    b->x = CARRIER_FRONT + b->radius;
    b->vx = fabsf(b->vx);
  } else {
    b->y = copysignf(CARRIER_HALF_HEIGHT + b->radius, b->y);
    b->vy = copysignf(fabsf(b->vy), b->y);
  }
}

static int on_pad(const Body2D *ship) {
  return v2_in_circle(body_pos(ship), v2(DOCK_X, 0), DOCK_RADIUS);
}

FlightEvents flight_update(Flight *f, const GameInput *input, float dt) {
  FlightEvents events = {0};
  if (input->new_run) {
    uint32_t seed = f->seed;
    // Zero is reserved for classic replays.
    if (!random_u32(&seed))
      random_u32(&seed);
    flight_start(f, seed, 1);
    return events;
  }
  int between = f->phase == RECOVERED && f->sector < SECTORS;
  if (between && !input->restart && f->dock_time >= DOCK_RESULTS && can_buy(f, input->upgrade)) {
    // The part is only paid for on launch, so changing your mind is free.
    f->selected = input->upgrade == f->selected ? NONE : input->upgrade;
    events.selection_changed = 1;
  }
  int advance = between && input->advance && !input->restart;
  if (input->restart || advance) {
    int bank = advance ? flight_score(f) : f->previous_score;
    unsigned upgrades = f->upgrades;
    if (advance && can_buy(f, f->selected)) {
      events.purchased = f->selected;
      bank -= upgrade_price(f->selected);
      upgrades |= 1u << (f->selected-1);
    }
    flight_start(f, f->seed, f->sector + advance);
    f->previous_score = bank;
    f->upgrades = upgrades;
    f->hull = hull_capacity(f);
    return events;
  }
  if (input->focus_lost && f->phase == FLYING)
    f->phase = PAUSED;
  else if (input->pause && (f->phase == FLYING || f->phase == PAUSED))
    f->phase = f->phase == FLYING ? PAUSED : FLYING;
  if (f->phase == PAUSED)
    return events;
  f->time += dt;
  // Extraction is already secured. Only the presentation advances; Enter
  // can still start the next sector immediately, even during capture.
  if (f->phase == RECOVERED && f->seed)
    f->dock_time = fminf(DOCK_RESULTS, f->dock_time + dt);
  for (int i = 0; i < SPARKS; i++)
    if (f->sparks[i].life > 0)
      move_particle(&f->sparks[i], dt);
  if (f->phase == READY && (input->thrust || input->fire || input->turn || boost_requested(f, input)))
    f->phase = FLYING;
  if (f->phase != FLYING)
    return events;

  int was_on_pad = on_pad(&f->ship);
  int had_quota = f->cargo >= QUOTA;
  equipment_step(f, input, &events);
  pilot(f, input, dt, &events);
  for (int i = 0; i < SHOTS; i++) {
    Particle *p = &f->shots[i];
    if (p->life <= 0)
      continue;
    move_particle(p, dt);
    if (fabsf(p->x) > FIELD_X || fabsf(p->y) > FIELD_Y)
      p->life = 0;
  }
  // Appended fragments start moving on the next step, regardless of slot.
  int count = f->rock_count;
  for (int i = 0; i < count; i++) {
    Rock *rock = &f->rocks[i];
    if (rock->hp < 0)
      continue;
    uint64_t bit = UINT64_C(1) << i;
    rock->spin += (13 + i * 3) * dt;
    rock->grace = fmaxf(0, rock->grace - dt);
    rock->flash = fmaxf(0, rock->flash - dt);
    physics_move(&rock->body, dt, FIELD_X, FIELD_Y);
    if (rock->hp == 0) {
      collect(f, rock, dt);
      if (rock->hp < 0)
        events.pickups |= bit;
      continue;
    }
    int hp = rock->hp;
    if (f->seed)
      protect_bay(&rock->body);
    hit_rock(f, rock);
    if (rock->hp <= 0) {
      events.destroyed |= bit;
      continue;
    }
    if (rock->hp < hp)
      events.hits |= bit;
    for (int j = 0; j < i; j++)
      if (f->rocks[j].hp > 0)
        physics_contact(&rock->body, &f->rocks[j].body);
    if (rock->grace > 0 || !physics_contact(&f->ship, &rock->body))
      continue;
    events.collisions |= bit;
    if (f->shield <= 0) {
      // The usual contact grace also prevents a cluster from consuming
      // the shield and damaging the hull in the same step.
      f->shield = HIT_GRACE;
      if (installed(f, SHIELDS) && !f->shield_cd) {
        f->shield_cd = SHIELD_RECHARGE;
        events.blocked |= bit;
      } else {
        events.damage |= bit;
        f->hull--;
        burst(f, f->ship.x, f->ship.y, 26);
      }
    }
  }
  if (f->hull == 0) {
    f->phase = LOST;
  } else if (!f->seed) {
    // Original recordings ended at quota, before extraction existed.
    if (f->cargo >= QUOTA)
      f->phase = RECOVERED;
  } else if (f->cargo >= QUOTA) {
    events.bay_opened = !had_quota;
    if (on_pad(&f->ship)) {
      events.approach_speed = hypotf(f->ship.vx, f->ship.vy);
      if (events.approach_speed <= DOCK_SPEED) {
        f->phase = RECOVERED;
        f->ship.vx = f->ship.vy = 0;
        f->yaw_rate = f->bank = 0;
        f->thrust = f->yaw_jet = f->brake_forward = f->brake_right = 0;
        events.docked = 1;
      } else {
        events.too_fast = !was_on_pad || events.bay_opened;
      }
    }
  }
  return events;
}
