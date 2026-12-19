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
#define RAIL_CHARGE 0.60f
#define LASER_RANGE 6.5f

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
  f->weapon = STANDARD;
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
    *p = (Particle){x, y, v.x, v.y, 0.1f + 0.42f * random_unit(&f->effects_rng), 0};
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
  float headroom = clampf((CRUISE_SPEED - forward) / 4, 0, 1);
  float target = input->thrust * headroom;
  float spool = target > f->thrust ? 0.045f : 0.032f;
  f->thrust = lerpf(f->thrust, target, 1 - expf(-dt / spool));
  float coast = expf(-COAST_DRAG * dt);
  s->vx = s->vx * coast + nose.x * ENGINE_FORCE * f->thrust * dt;
  s->vy = s->vy * coast + nose.y * ENGINE_FORCE * f->thrust * dt;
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
}

static void volley(Flight *f, Vec2 nose) {
  int spread = f->weapon == SCATTER ? 3 : 0;
  Vec2 muzzle = v2_add_scaled(body_pos(&f->ship), nose, 0.85f);
  Vec2 drift = v2(f->ship.vx, f->ship.vy);
  int n = -spread;
  for (int i = 0; i < SHOTS && n <= spread; i++) {
    if (f->shots[i].life > 0)
      continue;
    Vec2 dir = spread ? v2_dir(f->heading + n*0.12f) : nose;
    Vec2 v = v2_add_scaled(drift, dir, spread ? 23 : 26);
    f->shots[i] = (Particle){muzzle.x, muzzle.y, v.x, v.y, spread ? 0.31f : 1.1f, spread != 0};
    n++;
  }
}

// Cast against this step's solid circles, before any break apart. The laser
// stops at the nearest surface (not the nearest center); rail pierces them all.
static uint64_t beam(Flight *f, Vec2 dir) {
  Vec2 origin = body_pos(&f->ship);
  float length = beam_range(origin, dir);
  if (f->weapon == LASER)
    length = fminf(length, LASER_RANGE);
  uint64_t targets = 0;
  for (int i = 0; i < f->rock_count; i++) {
    const Rock *rock = &f->rocks[i];
    if (rock->hp <= 0)
      continue;
    Vec2 delta = v2_sub(body_pos(&rock->body), origin);
    float offset = v2_cross(delta, dir);
    float chord_sq = rock->body.radius*rock->body.radius - offset*offset;
    if (chord_sq < 0)
      continue;
    float along = v2_dot(delta, dir), half = sqrtf(chord_sq);
    if (along + half < 0 || along - half > length)
      continue;
    uint64_t bit = UINT64_C(1) << i;
    if (f->weapon == LASER) {
      length = fmaxf(0, along - half);
      targets = bit;
    } else {
      targets |= bit;
    }
  }
  if (f->weapon == LASER) {
    f->laser_length = length;
  } else {
    f->rail_flash = RAIL_FLASH;
    f->rail_origin = origin;
    f->rail_dir = dir;
    f->rail_length = length;
  }
  return targets;
}

static uint64_t weapons(Flight *f, int fire, float dt, FlightEvents *events) {
  static const float interval[WEAPON_COUNT] = {0, 0.15f, 0.65f, 0.115f, 0.4f};
  Vec2 nose = v2_dir(f->heading);
  f->cooldown = fmaxf(0, f->cooldown - dt);
  // Track the surface even between damage pulses. Switching weapons never
  // skips the previous reload or draws a beam before the first pulse.
  int sustain = f->laser_length > 0;
  f->laser_length = 0;
  if (f->cooldown > 0) {
    if (fire && sustain)
      beam(f, nose);
    return 0;
  }
  if (f->weapon == RAIL) {
    float previous = f->charge;
    if (fire) {
      f->charge = fminf(1, previous + dt / RAIL_CHARGE);
      events->charging = previous == 0 || (int)(previous*6) != (int)(f->charge*6);
      events->charged = previous < 1 && f->charge == 1;
      return 0;
    }
    f->charge = 0;
    if (previous < 1)
      return 0;
  } else if (!fire) {
    return 0;
  }
  events->fired = 1;
  f->cooldown = f->reload = interval[f->weapon] * (installed(f, CANNON) ? 0.8f : 1);
  if (f->weapon == LASER || f->weapon == RAIL)
    return beam(f, nose);
  volley(f, nose);
  return 0;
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

static void damage_rock(Flight *f, Rock *rock, int damage, Vec2 impact) {
  Body2D *b = &rock->body;
  rock->flash = 0.1f;
  rock->hp -= damage;
  if (rock->hp > 0) {
    burst(f, impact.x, impact.y, 7);
  } else if (rock->kind == FRAGMENT) {
    rock->hp = -1;
    burst(f, b->x, b->y, 8);
  } else {
    rock->hp = 0;
    if (fragment_count(rock->kind))
      fracture(f, rock);
    burst(f, b->x, b->y, 40);
    b->radius = 0.26f;
    b->vx *= 0.2f;
    b->vy *= 0.2f;
  }
}

static void hit_rock(Flight *f, Rock *rock, int beam_hit) {
  Body2D *b = &rock->body;
  if (beam_hit) {
    Vec2 impact = v2_add_scaled(body_pos(&f->ship), v2_dir(f->heading), f->laser_length);
    damage_rock(f, rock, f->weapon == RAIL ? 4 : 1, impact);
    if (rock->hp <= 0)
      return;
  }
  for (int i = 0; i < SHOTS; i++) {
    Particle *p = &f->shots[i];
    if (p->life <= 0)
      continue;
    if (!v2_in_circle(v2(p->x, p->y), body_pos(b), b->radius))
      continue;
    p->life = 0;
    damage_rock(f, rock, 1, v2(p->x, p->y));
    if (rock->hp <= 0)
      break;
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
    enum Weapon weapon = f->weapon;
    if (advance && can_buy(f, f->selected)) {
      events.purchased = f->selected;
      bank -= upgrade_price(f->selected);
      upgrades |= 1u << (f->selected-1);
    }
    flight_start(f, f->seed, f->sector + advance);
    f->previous_score = bank;
    f->upgrades = upgrades;
    f->weapon = weapon;
    f->hull = hull_capacity(f);
    return events;
  }
  if (input->focus_lost && f->phase == FLYING)
    f->phase = PAUSED;
  else if (input->pause && (f->phase == FLYING || f->phase == PAUSED))
    f->phase = f->phase == FLYING ? PAUSED : FLYING;
  if (f->phase == PAUSED) {
    // Focus loss releases Space. Never interpret that as a rail discharge.
    f->charge = f->laser_length = 0;
    return events;
  }
  if ((f->phase == READY || f->phase == FLYING) && input->weapon >= STANDARD &&
      input->weapon < WEAPON_COUNT && input->weapon != (int)f->weapon) {
    f->weapon = input->weapon;
    f->charge = f->laser_length = 0;
    events.switched = 1;
  }
  f->time += dt;
  f->rail_flash = fmaxf(0, f->rail_flash - dt);
  // Extraction is already secured. Only the presentation advances; Enter
  // can still start the next sector immediately, even during capture.
  if (f->phase == RECOVERED && f->seed)
    f->dock_time = fminf(DOCK_RESULTS, f->dock_time + dt);
  for (int i = 0; i < SPARKS; i++)
    if (f->sparks[i].life > 0)
      move_particle(&f->sparks[i], dt);
  if (f->phase == READY && (input->thrust || input->fire || input->turn))
    f->phase = FLYING;
  if (f->phase != FLYING)
    return events;

  int was_on_pad = on_pad(&f->ship);
  int had_quota = f->cargo >= QUOTA;
  pilot(f, input, dt, &events);
  // Advance all targets to the same instant before tracing either beam.
  for (int i = 0; i < f->rock_count; i++) {
    Rock *rock = &f->rocks[i];
    if (rock->hp < 0)
      continue;
    rock->spin += (13 + i * 3) * dt;
    rock->grace = fmaxf(0, rock->grace - dt);
    rock->flash = fmaxf(0, rock->flash - dt);
    physics_move(&rock->body, dt, FIELD_X, FIELD_Y);
    if (rock->hp && f->seed)
      protect_bay(&rock->body);
  }
  uint64_t targets = weapons(f, input->fire, dt, &events);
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
    if (rock->hp == 0) {
      collect(f, rock, dt);
      if (rock->hp < 0)
        events.pickups |= bit;
      continue;
    }
    int hp = rock->hp;
    hit_rock(f, rock, (targets & bit) != 0);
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
      events.damage |= bit;
      f->hull--;
      f->shield = 1.6f;
      burst(f, f->ship.x, f->ship.y, 26);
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
  if (f->phase != FLYING)
    f->charge = f->laser_length = 0;
  return events;
}
