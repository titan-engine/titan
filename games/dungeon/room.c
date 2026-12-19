#include "room.h"

#include <string.h>

const Vec2 room_pillars[ROOM_PILLARS] = {{-4.5f, 0}, {4.5f, 0}};

static Vec2 unit_from_length(Vec2 v, float length) {
  return length > 0 ? v2_scale(v, 1 / length) : v2(1, 0);
}

static Vec2 unit(Vec2 v) {
  return unit_from_length(v, v2_len(v));
}

static void face_player(Room *r) {
  for (int i = 0; i < ROOM_ENEMIES; i++)
    r->enemies[i].aim = unit(v2_sub(r->player, r->enemies[i].pos));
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
  face_player(r);
}

void room_start_foundry(Room *r) {
  *r = (Room){
    .phase = ROOM_FIGHT, .player = {0, -5}, .aim = {0, 1}, .hp = ROOM_HEALTH, .foundry = 1,
    .enemies = {
      {.pos={ 0,  5}, .kind=ROOM_BRUTE, .hp=9, .cooldown=90},
      {.pos={-7, -4}, .kind=ROOM_CRAWLER, .hp=2},
      {.pos={10,  1}, .kind=ROOM_CRAWLER, .hp=2},
      {.pos={-3,  4}, .kind=ROOM_HOUND, .hp=3},
      {.pos={-9,  5}, .kind=ROOM_SENTRY, .hp=6, .cooldown=270},
      {.pos={ 3,  5}, .kind=ROOM_SNIPER, .hp=4, .cooldown=390},
    },
  };
  face_player(r);
}

static float radius(const RoomEnemy *enemy) {
  return enemy->kind == ROOM_BRUTE ? ROOM_BRUTE_RADIUS : ROOM_ENEMY_RADIUS;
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

static void chase(Room *r, RoomEnemy *enemy, float speed) {
  Vec2 to_player = v2_sub(r->player, enemy->pos);
  float size = radius(enemy);
  // Stop just inside bite range instead of oscillating on the player sprite.
  float bite = ROOM_PLAYER_RADIUS + size - 0.05f;
  float stride = clampf(v2_len(to_player) - bite, 0, speed / ROOM_HZ);
  Vec2 dir = unit(to_player);
  // When blocked, follow the nearer arc at full speed. Break a head-on
  // tie consistently so a hound never gets stuck pushing into cover.
  for (int i = 0; i < ROOM_PILLARS; i++) {
    Vec2 radial = v2_sub(enemy->pos, room_pillars[i]);
    if (v2_len(radial) <= ROOM_PILLAR_RADIUS + size + stride && v2_dot(radial, dir) < 0) {
      Vec2 tangent = unit(v2(-radial.y, radial.x));
      dir = v2_dot(tangent, dir) < 0 ? v2_scale(tangent, -1) : tangent;
    }
  }
  enemy->aim = dir;
  Vec2 pos = v2_add_scaled(enemy->pos, dir, stride);
  // Keep the pack from collapsing into a single target.
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    RoomEnemy *other = &r->enemies[i];
    if (other == enemy || !other->hp)
      continue;
    CircleContact c = v2_circle_contact(other->pos, pos, size + radius(other));
    if (c.overlap > 0)
      pos = v2_add_scaled(pos, unit_from_length(c.delta, c.distance), c.overlap * 0.5f);
  }
  enemy->pos = constrain(pos, size);
}

static void shoot(Room *r, Vec2 pos, Vec2 dir, enum RoomBolt kind) {
  float speed = kind == ROOM_PLAYER_BOLT ? 20 : kind == ROOM_SNIPER_BOLT ? ROOM_SNIPER_SPEED : 6.5f;
  // At most 16 player shots (two seconds) and three volleys per sentry
  // (five seconds) can coexist, even before accounting for wall impacts.
  for (int i = 0; i < ROOM_SHOTS; i++) {
    if (r->shots[i].life)
      continue;
    r->shots[i] = (RoomShot){
      .pos = pos, .velocity = v2_scale(dir, speed),
      .life = (kind == ROOM_PLAYER_BOLT ? 2 : 5) * ROOM_HZ, .kind = kind,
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

int room_blocked(Vec2 pos, float radius) {
  if (fabsf(pos.x) >= ROOM_X - radius || fabsf(pos.y) >= ROOM_Y - radius)
    return 1;
  for (int i = 0; i < ROOM_PILLARS; i++)
    if (v2_in_circle(pos, room_pillars[i], ROOM_PILLAR_RADIUS + radius))
      return 1;
  return 0;
}

static void advance_shots(Room *r, RoomEvents *e, int hostile) {
  for (int i = 0; i < ROOM_SHOTS; i++) {
    RoomShot *s = &r->shots[i];
    if (!s->life || (s->kind != ROOM_PLAYER_BOLT) != hostile)
      continue;
    // Even the fastest bolt travels less than its diameter each tick.
    s->pos = v2_add_scaled(s->pos, s->velocity, 1.0f / ROOM_HZ);
    s->life--;
    if (room_blocked(s->pos, ROOM_SHOT_RADIUS)) {
      s->life = 0;
    } else if (hostile) {
      if (v2_in_circle(s->pos, r->player, ROOM_PLAYER_RADIUS + ROOM_SHOT_RADIUS)) {
        hurt(r, e);
        s->life = 0;
      }
    } else {
      for (int j = 0; j < ROOM_ENEMIES; j++) {
        RoomEnemy *enemy = &r->enemies[j];
        if (!enemy->hp || !v2_in_circle(s->pos, enemy->pos, radius(enemy) + ROOM_SHOT_RADIUS))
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
    shoot(r, sentry->pos, unit(v2_add_scaled(sentry->aim, side, j * 0.24f)), ROOM_SENTRY_BOLT);
  sentry->cooldown = 2 * ROOM_HZ;
  return 1;
}

// Count the exact fixed steps a rush will take, including glancing approaches
// to pillars. The brute cannot turn, slide along cover or push past the wall.
int room_rush_ticks(const RoomEnemy *brute) {
  Vec2 p = brute->pos;
  for (int i = 0; i < ROOM_RUSH_TICKS; i++) {
    p = v2_add_scaled(p, brute->aim, ROOM_RUSH_STRIDE);
    if (room_blocked(p, ROOM_BRUTE_RADIUS))
      return i;
  }
  return ROOM_RUSH_TICKS;
}

static void brute_attack(Room *r, RoomEnemy *b, RoomEvents *e, unsigned bit) {
  if (b->action == ROOM_STUNNED) {
    if (!--b->cooldown) {
      b->action = ROOM_READY;
      b->cooldown = 90;
    }
    return;
  }
  if (b->action == ROOM_READY) {
    chase(r, b, 1.8f);
    if (b->cooldown) b->cooldown--;
    if (!b->cooldown && v2_in_circle(b->pos, r->player, 11)) {
      b->aim = unit(v2_sub(r->player, b->pos));
      b->action = ROOM_BRACED;
      b->cooldown = ROOM_BRACE_TICKS;
    }
    return;
  }
  if (b->action == ROOM_BRACED) {
    if (--b->cooldown) return;
    b->action = ROOM_RUSHING;
    b->cooldown = room_rush_ticks(b);
    if (b->cooldown) e->rushes |= bit;
  }
  if (b->cooldown) {
    b->pos = v2_add_scaled(b->pos, b->aim, ROOM_RUSH_STRIDE);
    if (v2_in_circle(r->player, b->pos, ROOM_PLAYER_RADIUS + ROOM_BRUTE_RADIUS))
      hurt(r, e);
    b->cooldown--;
  }
  if (!b->cooldown) {
    b->action = ROOM_STUNNED;
    b->cooldown = 180;
    e->crashes |= bit;
  }
}

static void crawl(Room *r, RoomEnemy *c, RoomEvents *e, unsigned bit) {
  if (c->action == ROOM_READY) {
    chase(r, c, 3.4f);
    if (v2_in_circle(c->pos, r->player, 1.65f)) {
      c->action = ROOM_FUSED;
      c->cooldown = ROOM_FUSE_TICKS;
    }
  } else if (!--c->cooldown) {
    c->hp = 0;
    c->action = ROOM_BLAST;
    c->cooldown = ROOM_BLAST_TICKS;
    e->blasts |= bit;
    if (v2_in_circle(r->player, c->pos, ROOM_BLAST_RADIUS))
      hurt(r, e);
  }
}

static void attack(Room *r, RoomEvents *e) {
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    RoomEnemy *enemy = &r->enemies[i];
    if (!enemy->hp)
      continue;
    unsigned bit = 1u << i;
    switch (enemy->kind) {
    case ROOM_BRUTE:
      brute_attack(r, enemy, e, bit);
      break;
    case ROOM_CRAWLER:
      crawl(r, enemy, e, bit);
      break;
    case ROOM_SNIPER:
      if (enemy->cooldown > ROOM_SCOPE_TICKS)
        enemy->aim = unit(v2_sub(r->player, enemy->pos));
      if (!--enemy->cooldown) {
        shoot(r, enemy->pos, enemy->aim, ROOM_SNIPER_BOLT);
        enemy->cooldown = 3 * ROOM_HZ;
        e->snipes |= bit;
      }
      break;
    case ROOM_HOUND:
    case ROOM_SENTRY:
      if (enemy->kind == ROOM_HOUND)
        chase(r, enemy, 2.6f);
      else if (volley(r, enemy))
        e->volleys |= bit;
      if (v2_in_circle(r->player, enemy->pos, ROOM_PLAYER_RADIUS + ROOM_ENEMY_RADIUS))
        hurt(r, e);
      break;
    }
  }
}

RoomEvents room_step(Room *r, const RoomInput *input) {
  RoomEvents e = {0};
  if (input->restart) {
    if (r->foundry)
      room_start_foundry(r);
    else
      room_start(r);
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
  r->player = constrain(v2_add_scaled(r->player, move, 6.0f / ROOM_HZ), ROOM_PLAYER_RADIUS);
  if (v2_len_sq(input->aim) > 0)
    r->aim = unit(input->aim);

  for (int i = 0; i < ROOM_ENEMIES; i++) {
    RoomEnemy *enemy = &r->enemies[i];
    if (enemy->action == ROOM_BLAST && enemy->cooldown) enemy->cooldown--;
    if (r->phase == ROOM_FIGHT && enemy->flash) enemy->flash--;
  }
  if (r->phase == ROOM_CLEAR) {
    if (move.y > 0 && r->player.y >= ROOM_Y - ROOM_PLAYER_RADIUS &&
        fabsf(r->player.x) <= ROOM_DOOR_X - ROOM_PLAYER_RADIUS) {
      r->phase = ROOM_WON;
      e.won = 1;
    }
    return e;
  }

  if (input->fire && !r->cooldown) {
    shoot(r, r->player, r->aim, ROOM_PLAYER_BOLT);
    r->cooldown = ROOM_FIRE_TICKS;
    e.fired = 1;
  }
  // Give the player the tie: a killing blow cancels that enemy's attack,
  // and clearing the room dispels every bolt still in flight.
  advance_shots(r, &e, 0);
  attack(r, &e);
  int alive = 0;
  for (int i = 0; i < ROOM_ENEMIES; i++)
    alive += r->enemies[i].hp > 0;
  if (alive)
    advance_shots(r, &e, 1);
  // The last crawler can consume itself. A lethal blast wins over opening.
  if (!r->hp) {
    r->phase = ROOM_LOST;
    e.lost = 1;
  } else if (!alive) {
    memset(r->shots, 0, sizeof(r->shots));
    r->phase = ROOM_CLEAR;
    e.opened = 1;
  }
  return e;
}
