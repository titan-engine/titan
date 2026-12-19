#include "room.h"
#include "src/random.h"

#include <string.h>

static Vec2 unit_from_length(Vec2 v, float length) {
  return length > 0 ? v2_scale(v, 1 / length) : v2(1, 0);
}

static Vec2 unit(Vec2 v) {
  return unit_from_length(v, v2_len(v));
}

// Disjoint lanes guarantee clearance without rejection sampling or a fallback.
// Quarter tiles are exact, and each draw advances only this encounter's stream.
static int generate(Room *r, Vec2 *spawns) {
  uint32_t rng = r->seed;
  r->player.y = -5 - 0.25f * random_below(&rng, 3);
  r->player.x = -0.75f + 0.25f * random_below(&rng, 7);

  // One or two pillars per flank. Keep the entire door-width lane clear
  // and leave room for a hound to pass between any two pillars.
  for (int side = -1; side <= 1; side += 2) {
    int count = 1 + random_below(&rng, 2);
    for (int i = 0; i < count; i++) {
      float x = 3.25f + 0.25f * random_below(&rng, 17);
      float y = count == 1 ? -2.5f + 0.25f * random_below(&rng, 21)
                           : (i ? 1 : -1) * (2.25f + 0.25f * random_below(&rng, 4));
      r->pillars[r->pillar_count++] = v2(side * x, y);
    }
  }

  // Draw without replacement from the outer lanes and the north approach.
  // Even the closest site starts at least seven units from the player.
  Vec2 sites[] = {
    {-10, -4}, {-10, 0}, {-10, 4}, {10, -4}, {10, 0}, {10, 4},
    {-6, 5.5f}, {-3, 5.5f}, {3, 5.5f}, {6, 5.5f}, {0, 2},
  };
  int left = sizeof(sites) / sizeof(sites[0]);
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    int pick = random_below(&rng, left);
    spawns[i] = sites[pick];
    sites[pick] = sites[--left];
  }
  return 1 + random_below(&rng, 3); // Sentries; the rest are hounds.
}

void room_start_seeded(Room *r, uint32_t seed) {
  *r = (Room){.phase=ROOM_FIGHT, .seed=seed, .aim={0, 1}, .hp=ROOM_HEALTH};
  Vec2 spawns[ROOM_ENEMIES] = {{-9, -2}, {9, -2}, {-2, 5}, {2, 5}, {-9, 5}, {9, 5}};
  int sentries = 2;
  if (seed) {
    sentries = generate(r, spawns);
  } else {
    r->player = v2(0, -5);
    r->pillar_count = 2;
    r->pillars[0] = v2(-4.5f, 0);
    r->pillars[1] = v2(4.5f, 0);
  }
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    int sentry = i - (ROOM_ENEMIES - sentries);
    r->enemies[i] = (RoomEnemy){
      .pos = spawns[i], .aim = unit(v2_sub(r->player, spawns[i])),
      .kind = sentry < 0 ? ROOM_HOUND : ROOM_SENTRY, .hp = sentry < 0 ? 3 : 6,
      .cooldown = sentry < 0 ? 0 : ROOM_HZ + sentry * (sentries == 3 ? 80 : 90),
    };
  }
}

void room_start(Room *r) {
  room_start_seeded(r, 0);
}

// Slide along walls and round pillars rather than stopping both axes.
static Vec2 constrain(const Room *r, Vec2 pos, float radius) {
  pos.x = clampf(pos.x, radius - ROOM_X, ROOM_X - radius);
  pos.y = clampf(pos.y, radius - ROOM_Y, ROOM_Y - radius);
  for (int i = 0; i < r->pillar_count; i++) {
    Vec2 center = r->pillars[i];
    float reach = ROOM_PILLAR_RADIUS + radius;
    if (v2_in_circle(pos, center, reach))
      pos = v2_add_scaled(center, unit(v2_sub(pos, center)), reach);
  }
  return pos;
}

static void chase(Room *r, RoomEnemy *hound) {
  Vec2 to_player = v2_sub(r->player, hound->pos);
  // Stop just inside bite range instead of oscillating on the player sprite.
  float bite = ROOM_PLAYER_RADIUS + ROOM_ENEMY_RADIUS - 0.05f;
  float stride = clampf(v2_len(to_player) - bite, 0, 2.6f / ROOM_HZ);
  Vec2 dir = unit(to_player);
  // When blocked, follow the nearer arc at full speed. Break a head-on
  // tie consistently so a hound never gets stuck pushing into cover.
  for (int i = 0; i < r->pillar_count; i++) {
    Vec2 radial = v2_sub(hound->pos, r->pillars[i]);
    if (v2_len(radial) <= ROOM_PILLAR_RADIUS + ROOM_ENEMY_RADIUS + stride && v2_dot(radial, dir) < 0) {
      Vec2 tangent = unit(v2(-radial.y, radial.x));
      dir = v2_dot(tangent, dir) < 0 ? v2_scale(tangent, -1) : tangent;
    }
  }
  hound->aim = dir;
  Vec2 pos = v2_add_scaled(hound->pos, dir, stride);
  // Keep the pack from collapsing into a single target.
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    RoomEnemy *other = &r->enemies[i];
    if (other == hound || !other->hp)
      continue;
    CircleContact c = v2_circle_contact(other->pos, pos, 2 * ROOM_ENEMY_RADIUS);
    if (c.overlap > 0)
      pos = v2_add_scaled(pos, unit_from_length(c.delta, c.distance), c.overlap * 0.5f);
  }
  hound->pos = constrain(r, pos, ROOM_ENEMY_RADIUS);
}

static void shoot(Room *r, Vec2 pos, Vec2 dir, int hostile) {
  // At most 16 player shots (two seconds) and three volleys per sentry
  // (five seconds) can coexist: 16 + 3 sentries * 3 volleys * 3 bolts.
  for (int i = 0; i < ROOM_SHOTS; i++) {
    if (r->shots[i].life)
      continue;
    r->shots[i] = (RoomShot){
      .pos = pos, .velocity = v2_scale(dir, hostile ? 6.5f : 20.0f),
      .life = (hostile ? 5 : 2) * ROOM_HZ, .hostile = hostile,
    };
    return;
  }
}

static void hurt(Room *r, RoomEvents *e) {
  if (!r->invulnerable) {
    r->hp--;
    r->invulnerable = ROOM_INVULNERABLE_TICKS;
    e->hurt = 1;
  }
}

int room_shot_blocked(const Room *r, Vec2 pos) {
  if (fabsf(pos.x) >= ROOM_X - ROOM_SHOT_RADIUS || fabsf(pos.y) >= ROOM_Y - ROOM_SHOT_RADIUS)
    return 1;
  for (int i = 0; i < r->pillar_count; i++)
    if (v2_in_circle(pos, r->pillars[i], ROOM_PILLAR_RADIUS + ROOM_SHOT_RADIUS))
      return 1;
  return 0;
}

static void advance_shots(Room *r, RoomEvents *e, int hostile) {
  for (int i = 0; i < ROOM_SHOTS; i++) {
    RoomShot *s = &r->shots[i];
    if (!s->life || s->hostile != hostile)
      continue;
    // Even the fastest bolt travels less than its diameter each tick.
    s->pos = v2_add_scaled(s->pos, s->velocity, 1.0f / ROOM_HZ);
    s->life--;
    if (room_shot_blocked(r, s->pos)) {
      s->life = 0;
    } else if (hostile) {
      if (v2_in_circle(s->pos, r->player, ROOM_PLAYER_RADIUS + ROOM_SHOT_RADIUS)) {
        hurt(r, e);
        s->life = 0;
      }
    } else {
      for (int j = 0; j < ROOM_ENEMIES; j++) {
        RoomEnemy *enemy = &r->enemies[j];
        if (!enemy->hp || !v2_in_circle(s->pos, enemy->pos, ROOM_ENEMY_RADIUS + ROOM_SHOT_RADIUS))
          continue;
        e->hits |= 1u << j;
        enemy->flash = 10;
        if (--enemy->hp == 0)
          e->kills |= 1u << j;
        s->life = 0;
        break;
      }
    }
  }
}

static int volley(Room *r, RoomEnemy *sentry) {
  if (sentry->cooldown > ROOM_WINDUP_TICKS)
    sentry->aim = unit(v2_sub(r->player, sentry->pos));
  if (--sentry->cooldown > 0)
    return 0;

  Vec2 side = v2(-sentry->aim.y, sentry->aim.x);
  for (int j = -1; j <= 1; j++)
    shoot(r, sentry->pos, unit(v2_add_scaled(sentry->aim, side, j * 0.24f)), 1);
  sentry->cooldown = 2 * ROOM_HZ;
  return 1;
}

static void attack(Room *r, RoomEvents *e) {
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    RoomEnemy *enemy = &r->enemies[i];
    if (!enemy->hp)
      continue;
    if (enemy->kind == ROOM_HOUND)
      chase(r, enemy);
    else if (volley(r, enemy))
      e->volleys |= 1u << i;
    if (v2_in_circle(r->player, enemy->pos, ROOM_PLAYER_RADIUS + ROOM_ENEMY_RADIUS))
      hurt(r, e);
  }
  advance_shots(r, e, 1);
}

RoomEvents room_step(Room *r, const RoomInput *input) {
  RoomEvents e = {0};
  if (input->restart) {
    room_start_seeded(r, r->seed);
    e.restarted = 1;
    return e;
  }
  if (r->phase == ROOM_WON || r->phase == ROOM_LOST)
    return e;

  r->tick++;
  if (r->invulnerable) r->invulnerable--;
  if (r->cooldown) r->cooldown--;
  Vec2 move = input->move;
  if (v2_len_sq(move) > 1)
    move = unit(move);
  r->player = constrain(r, v2_add_scaled(r->player, move, 6.0f / ROOM_HZ), ROOM_PLAYER_RADIUS);
  if (v2_len_sq(input->aim) > 0)
    r->aim = unit(input->aim);

  if (r->phase == ROOM_CLEAR) {
    if (move.y > 0 && r->player.y >= ROOM_Y - ROOM_PLAYER_RADIUS &&
        fabsf(r->player.x) <= ROOM_DOOR_X - ROOM_PLAYER_RADIUS) {
      r->phase = ROOM_WON;
      e.won = 1;
    }
    return e;
  }

  for (int i = 0; i < ROOM_ENEMIES; i++)
    if (r->enemies[i].flash) r->enemies[i].flash--;
  if (input->fire && !r->cooldown) {
    shoot(r, r->player, r->aim, 0);
    r->cooldown = ROOM_FIRE_TICKS;
    e.fired = 1;
  }
  // Give the player the tie: a killing blow cancels that enemy's attack,
  // and clearing the room dispels every bolt still in flight.
  advance_shots(r, &e, 0);
  int alive = 0;
  for (int i = 0; i < ROOM_ENEMIES; i++)
    alive += r->enemies[i].hp > 0;
  if (!alive) {
    memset(r->shots, 0, sizeof(r->shots));
    r->phase = ROOM_CLEAR;
    e.opened = 1;
  } else {
    attack(r, &e);
    if (!r->hp) {
      r->phase = ROOM_LOST;
      e.lost = 1;
    }
  }
  return e;
}
