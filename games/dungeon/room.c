#include "room.h"

#include <string.h>

const Vec2 room_pillars[ROOM_PILLARS] = {{-4.5f, 0}, {4.5f, 0}};

static Vec2 unit_from_length(Vec2 v, float length) {
  return length > 0 ? v2_scale(v, 1 / length) : v2(1, 0);
}

static Vec2 unit(Vec2 v) {
  return unit_from_length(v, v2_len(v));
}

void room_start(Room *r) {
  *r = (Room){
    .phase = ROOM_FIGHT, .player = {0, -5}, .aim = {0, 1}, .hp = ROOM_HEALTH,
    .enemies = {
      {.pos={-9, -2}, .kind=ROOM_HOUND, .hp=3},
      {.pos={ 9, -2}, .kind=ROOM_HOUND, .hp=3},
      {.pos={-2,  5}, .kind=ROOM_HOUND, .hp=3},
      {.pos={ 2,  5}, .kind=ROOM_HOUND, .hp=3},
      {.pos={-9,  5}, .kind=ROOM_SENTRY, .hp=6, .cooldown=120},
      {.pos={ 9,  5}, .kind=ROOM_SENTRY, .hp=6, .cooldown=210},
    },
  };
  for (int i = 0; i < ROOM_ENEMIES; i++)
    r->enemies[i].aim = unit(v2_sub(r->player, r->enemies[i].pos));
}

CrownPattern crown_pattern(int hp) {
  if (hp > 2 * CROWN_HEALTH / 3)
    return (CrownPattern){.phase=1, .windup=108, .recovery=114, .bolts=5};
  if (hp > CROWN_HEALTH / 3)
    return (CrownPattern){.phase=2, .windup=96, .recovery=72, .brands=3};
  return (CrownPattern){.phase=3, .windup=90, .recovery=66, .bolts=7, .brands=1};
}

// Center first, then pairs on opposite sides of the lock.
static int offset(int index) {
  return index % 2 ? -(index+1)/2 : index/2;
}

Vec2 crown_bolt(Vec2 aim, int index) {
  Vec2 angle = v2_dir(offset(index) * 0.19f);
  return v2(aim.x*angle.x - aim.y*angle.y, aim.y*angle.x + aim.x*angle.y);
}

Vec2 crown_brand(Vec2 target, int index) {
  return v2(target.x + offset(index)*3.5f, target.y);
}

static void start_crown(Room *r) {
  *r = (Room){
    .phase = ROOM_FIGHT, .player = {0, -5}, .aim = {0, 1}, .hp = ROOM_HEALTH,
    .enemies = {{.pos={0, 3.8f}, .aim={0, -1}, .kind=ROOM_CROWN, .hp=CROWN_HEALTH,
                 .cooldown=CROWN_BREAK_TICKS + crown_pattern(CROWN_HEALTH).windup}},
  };
}

// Slide along walls and round pillars rather than stopping both axes.
static Vec2 constrain(Vec2 pos, float radius) {
  pos.x = clampf(pos.x, radius - ROOM_X, ROOM_X - radius);
  pos.y = clampf(pos.y, radius - ROOM_Y, ROOM_Y - radius);
  for (int i = 0; i < ROOM_PILLARS; i++) {
    Vec2 center = room_pillars[i];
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
  for (int i = 0; i < ROOM_PILLARS; i++) {
    Vec2 radial = v2_sub(hound->pos, room_pillars[i]);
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
  hound->pos = constrain(pos, ROOM_ENEMY_RADIUS);
}

static void shoot(Room *r, Vec2 pos, Vec2 dir, int hostile) {
  // At most 16 player shots (two seconds) and three volleys per sentry
  // (five seconds) can coexist, even before accounting for wall impacts.
  // Crown bolts hit a wall within 17 units (< 314 ticks); at most three
  // seven-bolt fans fit alongside the player's shots.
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

static int blocked(Vec2 pos) {
  if (fabsf(pos.x) >= ROOM_X - ROOM_SHOT_RADIUS || fabsf(pos.y) >= ROOM_Y - ROOM_SHOT_RADIUS)
    return 1;
  for (int i = 0; i < ROOM_PILLARS; i++)
    if (v2_in_circle(pos, room_pillars[i], ROOM_PILLAR_RADIUS + ROOM_SHOT_RADIUS))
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
    if (blocked(s->pos)) {
      s->life = 0;
    } else if (hostile) {
      if (v2_in_circle(s->pos, r->player, ROOM_PLAYER_RADIUS + ROOM_SHOT_RADIUS)) {
        hurt(r, e);
        s->life = 0;
      }
    } else {
      for (int j = 0; j < ROOM_ENEMIES; j++) {
        RoomEnemy *enemy = &r->enemies[j];
        float radius = enemy->kind == ROOM_CROWN ? CROWN_RADIUS : ROOM_ENEMY_RADIUS;
        if (!enemy->hp || !v2_in_circle(s->pos, enemy->pos, radius + ROOM_SHOT_RADIUS))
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

static void crown_attack(Room *r, RoomEvents *e) {
  RoomEnemy *boss = &r->enemies[0];
  CrownPattern p = crown_pattern(boss->hp);
  if (--boss->cooldown == p.windup) {
    boss->aim = unit(v2_sub(r->player, boss->pos));
    r->brand = r->player;
    e->locked = 1;
  } else if (!boss->cooldown) {
    for (int i = 0; i < p.bolts; i++)
      shoot(r, boss->pos, crown_bolt(boss->aim, i), 1);
    for (int i = 0; i < p.brands; i++) {
      if (v2_in_circle(r->player, crown_brand(r->brand, i), BRAND_RADIUS + ROOM_PLAYER_RADIUS))
        hurt(r, e);
    }
    if (p.brands) r->burst = BRAND_BURST_TICKS;
    boss->cooldown = p.windup + p.recovery;
    e->volleys |= 1u;
  }
  if (v2_in_circle(r->player, boss->pos, ROOM_PLAYER_RADIUS + CROWN_RADIUS))
    hurt(r, e);
}

static void attack(Room *r, RoomEvents *e) {
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    RoomEnemy *enemy = &r->enemies[i];
    if (!enemy->hp)
      continue;
    if (enemy->kind == ROOM_CROWN) {
      crown_attack(r, e);
      continue;
    }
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
  RoomEnemy *boss = &r->enemies[0];
  int crown = boss->kind == ROOM_CROWN;
  if (input->restart || input->toggle_boss) {
    if (crown != input->toggle_boss)
      start_crown(r);
    else
      room_start(r);
    e.restarted = 1;
    return e;
  }
  if (r->phase == ROOM_WON || r->phase == ROOM_LOST)
    return e;

  r->tick++;
  if (r->shatter) r->shatter--;
  if (r->burst) r->burst--;
  if (r->invulnerable) r->invulnerable--;
  if (r->cooldown) r->cooldown--;
  Vec2 move = input->move;
  if (v2_len_sq(move) > 1)
    move = unit(move);
  r->player = constrain(v2_add_scaled(r->player, move, 6.0f / ROOM_HZ), ROOM_PLAYER_RADIUS);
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
  int before = boss->hp;
  advance_shots(r, &e, 0);
  // Breaking a crown dispels the outgoing pattern, including a release
  // due this step. The new phase always starts with a full warning.
  if (crown && (!boss->hp || crown_pattern(before).phase != crown_pattern(boss->hp).phase)) {
    r->shatter = CROWN_BREAK_TICKS;
    r->burst = 0;
    e.shattered = 1;
    boss->cooldown = boss->hp ? CROWN_BREAK_TICKS + crown_pattern(boss->hp).windup : 0;
    for (int i = 0; i < ROOM_SHOTS; i++)
      if (r->shots[i].hostile) r->shots[i].life = 0;
  }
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
