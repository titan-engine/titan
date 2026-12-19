#include "games/dungeon/room.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "dungeon:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static void steps(Room *r, RoomInput input, int count) {
  for (int i = 0; i < count; i++)
    room_step(r, &input);
}

static int shots(const Room *r, int hostile) {
  int count = 0;
  for (int i = 0; i < ROOM_SHOTS; i++)
    count += r->shots[i].life && r->shots[i].hostile == hostile;
  return count;
}

static int check_controls(void) {
  Room r;
  room_start(&r);
  Vec2 start = r.player;
  RoomInput input = {.move={1, 1}, .aim={-3, 0}, .fire=1};
  RoomEvents e = room_step(&r, &input);
  CHECK(e.fired && shots(&r, 0) == 1 && r.cooldown == ROOM_FIRE_TICKS);
  CHECK(r.player.x > 0 && r.player.y > start.y && r.aim.x == -1 && r.aim.y == 0);
  CHECK(r.shots[0].velocity.x < 0 && r.shots[0].velocity.y == 0);
  float stride = v2_len(v2_sub(r.player, start));
  start = r.player;
  input.move = v2(0, 0.5f);
  input.aim = v2(0, 0);
  e = room_step(&r, &input);
  CHECK(!e.fired && r.aim.x == -1 && fabsf(2 * (r.player.y - start.y) - stride) < 0.0001f);
  steps(&r, input, ROOM_FIRE_TICKS - 2);
  CHECK(shots(&r, 0) == 1);
  e = room_step(&r, &input);
  CHECK(e.fired && shots(&r, 0) == 2);
  return 0;
}

static int check_cover(void) {
  Room r;
  room_start(&r);
  memset(r.enemies, 0, sizeof(r.enemies));
  r.enemies[0] = (RoomEnemy){.pos={-9, 0}, .aim={1, 0}, .kind=ROOM_SENTRY, .hp=6, .cooldown=1};
  r.player = v2(0, 0);
  RoomInput left = {.move={-1, 0}, .aim={-1, 0}, .fire=1};
  RoomEvents e = room_step(&r, &left);
  CHECK(e.volleys == 1 && shots(&r, 1) == 3 && e.fired);
  left.fire = 0;
  steps(&r, left, ROOM_HZ);
  CHECK(!shots(&r, 1) && !shots(&r, 0) && r.enemies[0].hp == 6 && r.hp == ROOM_HEALTH);
  float reach = ROOM_PILLAR_RADIUS + ROOM_PLAYER_RADIUS;
  CHECK(fabsf(r.player.x - r.pillars[0].x - reach) < 0.0001f);
  steps(&r, (RoomInput){.move={-1, 1}}, 12);
  CHECK(r.player.y > 0 && v2_len(v2_sub(r.player, r.pillars[0])) >= reach - 0.0001f);

  // A head-on chase must go around, not through, the same cover.
  r.player = v2(0, 0);
  r.enemies[0].kind = ROOM_HOUND;
  for (int i = 0; i < 6 * ROOM_HZ && r.hp == ROOM_HEALTH; i++) {
    room_step(&r, &(RoomInput){0});
    CHECK(v2_len(v2_sub(r.enemies[0].pos, r.pillars[0])) >= ROOM_PILLAR_RADIUS + ROOM_ENEMY_RADIUS - 0.0001f);
  }
  CHECK(r.hp == ROOM_HEALTH - 1 && r.invulnerable == ROOM_INVULNERABLE_TICKS);
  steps(&r, (RoomInput){0}, ROOM_INVULNERABLE_TICKS - 1);
  CHECK(r.hp == ROOM_HEALTH - 1);
  e = room_step(&r, &(RoomInput){0});
  CHECK(e.hurt && r.hp == ROOM_HEALTH - 2);
  return 0;
}

static int check_spacing(void) {
  Room r;
  room_start(&r);
  memset(r.enemies, 0, sizeof(r.enemies));
  // Already in bite range: only pack separation can move this hound.
  r.player = v2(0, 0);
  RoomEnemy *hound = &r.enemies[0], *sentry = &r.enemies[1];
  *hound = (RoomEnemy){.kind=ROOM_HOUND, .hp=3};
  *sentry = (RoomEnemy){.kind=ROOM_SENTRY, .hp=6, .cooldown=120};
  room_step(&r, &(RoomInput){0});
  CHECK(hound->pos.x == ROOM_ENEMY_RADIUS && hound->pos.y == 0);
  CHECK(sentry->pos.x == 0 && sentry->pos.y == 0);

  hound->pos = v2(0, 0);
  sentry->pos = v2(2 * ROOM_ENEMY_RADIUS, 0);
  room_step(&r, &(RoomInput){0});
  CHECK(hound->pos.x == 0 && hound->pos.y == 0);

  // Multiplication by the reciprocal rounds differently from division here.
  sentry->pos = v2(-0.625f, -0.5f);
  float distance = v2_len(sentry->pos);
  float shift = (2 * ROOM_ENEMY_RADIUS - distance) * 0.5f;
  room_step(&r, &(RoomInput){0});
  CHECK(hound->pos.x == (0.625f * (1 / distance)) * shift);

  // Unlike pack separation, touching the player counts at tangency.
  hound->hp = 0;
  sentry->pos = v2(ROOM_PLAYER_RADIUS + ROOM_ENEMY_RADIUS, 0);
  r.invulnerable = 0;
  CHECK(room_step(&r, &(RoomInput){0}).hurt);
  return 0;
}

static int check_sentry(void) {
  Room r;
  room_start(&r);
  memset(r.enemies, 0, sizeof(r.enemies));
  r.player = v2(0, -2);
  r.enemies[0] = (RoomEnemy){.pos={0, 5}, .kind=ROOM_SENTRY, .hp=6, .cooldown=ROOM_WINDUP_TICKS+1};
  room_step(&r, &(RoomInput){0});
  CHECK(r.enemies[0].aim.y == -1);
  steps(&r, (RoomInput){.move={1, 0}}, ROOM_WINDUP_TICKS);
  CHECK(r.player.x > 2 && shots(&r, 1) == 3 && r.shots[1].velocity.x == 0);
  steps(&r, (RoomInput){.move={1, 0}}, ROOM_HZ * 2 - 1);
  CHECK(r.hp == ROOM_HEALTH && r.player.x == ROOM_X - ROOM_PLAYER_RADIUS);
  // Stay at the wall for the next aimed volley.
  steps(&r, (RoomInput){0}, 3 * ROOM_HZ);
  CHECK(r.hp == ROOM_HEALTH - 1);
  return 0;
}

static int check_door(void) {
  Room r;
  room_start(&r);
  r.player = v2(0, ROOM_Y - ROOM_PLAYER_RADIUS);
  RoomInput up = {.move={0, 1}};
  steps(&r, up, 10);
  CHECK(r.phase == ROOM_FIGHT && r.player.y == ROOM_Y - ROOM_PLAYER_RADIUS);
  // A point-blank last kill beats both contact and an incoming bolt.
  memset(r.enemies, 0, sizeof(r.enemies));
  r.enemies[0] = (RoomEnemy){.pos=v2_add_scaled(r.player, v2(0, -1), 0.7f), .hp=1, .kind=ROOM_HOUND};
  r.hp = 1;
  r.shots[0] = (RoomShot){.pos=r.player, .hostile=1, .life=10};
  RoomEvents e = room_step(&r, &(RoomInput){.aim={0, -1}, .fire=1});
  CHECK(e.kills == 1 && e.opened && !e.hurt && !shots(&r, 1) && r.phase == ROOM_CLEAR);
  r.player.x = ROOM_DOOR_X;
  e = room_step(&r, &up);
  CHECK(!e.opened && !e.won && r.phase == ROOM_CLEAR);
  r.player.x = 0;
  e = room_step(&r, &up);
  CHECK(e.won && r.phase == ROOM_WON);
  Room won = r;
  e = room_step(&r, &up);
  CHECK(!e.won && !memcmp(&won, &r, sizeof(r)));
  return 0;
}

static int check_retry(void) {
  Room r;
  room_start(&r);
  Room start = r;
  int lost = 0, hurt = 0;
  for (int i = 0; i < 10 * ROOM_HZ; i++) {
    RoomEvents e = room_step(&r, &(RoomInput){0});
    lost += e.lost;
    hurt += e.hurt;
  }
  CHECK(lost == 1 && hurt == ROOM_HEALTH && r.phase == ROOM_LOST && !r.hp);
  Room dead = r;
  RoomInput input = {.move={1, 0}, .fire=1};
  steps(&r, input, 10);
  CHECK(!memcmp(&r, &dead, sizeof(r)));
  input.restart = 1;
  RoomEvents e = room_step(&r, &input);
  CHECK(e.restarted && !e.fired && !memcmp(&r, &start, sizeof(r)));
  return 0;
}

static int check_seeds(void) {
  Room r, classic;
  room_start(&classic);
  room_start_seeded(&r, 0);
  CHECK(!memcmp(&r, &classic, sizeof(r)) && !r.seed && r.pillar_count == 2);
  CHECK(r.pillars[0].x == -4.5f && r.pillars[1].x == 4.5f);

  // Pin a 1004 layout, including the slot order used by trace events.
  room_start_seeded(&r, 42);
  CHECK(r.player.x == -0.75f && r.player.y == -5 && r.pillar_count == 3);
  CHECK(r.pillars[0].x == -4 && r.pillars[0].y == -2.5f);
  CHECK(r.pillars[1].x == -3.25f && r.pillars[1].y == 2.5f);
  CHECK(r.pillars[2].x == 6.75f && r.pillars[2].y == 2.5f);
  CHECK(r.enemies[4].kind == ROOM_HOUND && r.enemies[4].pos.y == 2);
  CHECK(r.enemies[5].kind == ROOM_SENTRY && r.enemies[5].pos.x == -10);
  CHECK(room_shot_blocked(&r, r.pillars[2]) && !room_shot_blocked(&classic, r.pillars[2]));

  unsigned layouts = 0, mixes = 0;
  for (uint32_t i = 0; i < 8192; i++) {
    uint32_t seed = i ? i * 2654435761u : UINT32_MAX;
    room_start_seeded(&r, seed);
    CHECK(r.seed == seed && r.phase == ROOM_FIGHT && r.hp == ROOM_HEALTH);
    CHECK(fabsf(r.player.x) <= ROOM_DOOR_X - ROOM_PLAYER_RADIUS);
    CHECK(fabsf(r.player.y) <= ROOM_Y - ROOM_PLAYER_RADIUS);
    CHECK(r.pillar_count >= 2 && r.pillar_count <= ROOM_MAX_PILLARS);
    layouts |= 1u << r.pillar_count;
    float reach = ROOM_PILLAR_RADIUS + ROOM_ENEMY_RADIUS;
    for (int j = 0; j < r.pillar_count; j++) {
      Vec2 p = r.pillars[j];
      CHECK(fabsf(p.x) > ROOM_DOOR_X + ROOM_PILLAR_RADIUS);
      CHECK(fabsf(p.x) + reach < ROOM_X - ROOM_ENEMY_RADIUS);
      CHECK(fabsf(p.y) + reach < ROOM_Y - ROOM_ENEMY_RADIUS);
      for (int k = 0; k < j; k++)
        CHECK(v2_len(v2_sub(p, r.pillars[k])) > 2 * reach);
    }
    int sentries = 0;
    for (int j = 0; j < ROOM_ENEMIES; j++) {
      const RoomEnemy *e = &r.enemies[j];
      CHECK(e->hp == (e->kind == ROOM_SENTRY ? 6 : 3));
      if (e->kind == ROOM_SENTRY) {
        CHECK(e->cooldown >= ROOM_HZ);
        sentries++;
      }
      CHECK(fabsf(e->pos.x) < ROOM_X - ROOM_ENEMY_RADIUS);
      CHECK(fabsf(e->pos.y) < ROOM_Y - ROOM_ENEMY_RADIUS);
      CHECK(v2_len(v2_sub(e->pos, r.player)) >= 7);
      for (int k = 0; k < r.pillar_count; k++)
        CHECK(v2_len(v2_sub(e->pos, r.pillars[k])) > reach);
      for (int k = 0; k < j; k++)
        CHECK(v2_len(v2_sub(e->pos, r.enemies[k].pos)) > 2 * ROOM_ENEMY_RADIUS);
    }
    CHECK(sentries >= 1 && sentries <= 3);
    mixes |= 1u << sentries;
    Room start = r;
    if (i < 256) {
      steps(&r, (RoomInput){0}, ROOM_HZ);
      CHECK(r.hp == ROOM_HEALTH);
    }
    // Remove only the opposition; walk the real collision path to the exit.
    memset(r.enemies, 0, sizeof(r.enemies));
    CHECK(room_step(&r, &(RoomInput){0}).opened);
    steps(&r, (RoomInput){.move={0, 1}}, 3 * ROOM_HZ);
    CHECK(r.phase == ROOM_WON && r.player.x == start.player.x);
    CHECK(room_step(&r, &(RoomInput){.restart=1}).restarted);
    CHECK(!memcmp(&r, &start, sizeof(r)));
  }
  CHECK(layouts == ((1u << 2) | (1u << 3) | (1u << 4)));
  CHECK(mixes == ((1u << 1) | (1u << 2) | (1u << 3)));
  return 0;
}

static int check_playback(uint32_t seed) {
  // Play a full room from spawn, then feed the same consumed controls to
  // an independent instance. No position, health or timer overrides.
  enum { LIMIT = 15 * ROOM_HZ };
  RoomInput tape[LIMIT];
  RoomEvents events[LIMIT];
  Room a;
  room_start_seeded(&a, seed);
  unsigned hits = 0, kills = 0, volleys = 0;
  int opened = 0, count = 0;
  while (count < LIMIT && a.phase != ROOM_WON) {
    RoomInput input = {0};
    for (int j = 0; j < ROOM_ENEMIES; j++) {
      RoomEnemy *enemy = &a.enemies[j];
      if (!enemy->hp)
        continue;
      input.aim = v2_sub(enemy->pos, a.player);
      input.fire = 1;
      if (enemy->kind == ROOM_SENTRY && a.player.y < 4)
        input.move.y = 1;
      break;
    }
    if (a.phase == ROOM_CLEAR)
      input.move.y = 1;
    tape[count] = input;
    RoomEvents e = room_step(&a, &input);
    events[count++] = e;
    CHECK(!(kills & e.kills));
    hits |= e.hits;
    kills |= e.kills;
    volleys |= e.volleys;
    opened += e.opened;
  }
  CHECK(hits == (1u << ROOM_ENEMIES) - 1 && hits == kills && volleys);
  CHECK(opened == 1 && a.phase == ROOM_WON && a.hp > 0);

  Room b;
  room_start_seeded(&b, seed);
  for (int i = 0; i < count; i++) {
    RoomEvents e = room_step(&b, &tape[i]);
    CHECK(!memcmp(&e, &events[i], sizeof(e)));
  }
  CHECK(!memcmp(&a, &b, sizeof(a)));
  return 0;
}

int main(void) {
  if (check_controls() || check_cover() || check_spacing() || check_sentry() ||
      check_door() || check_retry() || check_seeds() || check_playback(0) || check_playback(3))
    return 1;
  puts("dungeon: ok");
  return 0;
}
