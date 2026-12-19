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
  room_start(&r, 0);
  RoomPlayer *p = r.players;
  Vec2 start = p->pos;
  RoomInput input = {.players[0]={.move={1, 1}, .aim={-3, 0}, .fire=1}};
  RoomEvents e = room_step(&r, &input);
  CHECK(e.fired && shots(&r, 0) == 1 && p->cooldown == ROOM_FIRE_TICKS);
  CHECK(p->pos.x > 0 && p->pos.y > start.y && p->aim.x == -1 && p->aim.y == 0);
  CHECK(r.shots[0].velocity.x < 0 && r.shots[0].velocity.y == 0);
  float stride = v2_len(v2_sub(p->pos, start));
  start = p->pos;
  input.players[0].move = v2(0, 0.5f);
  input.players[0].aim = v2(0, 0);
  e = room_step(&r, &input);
  CHECK(!e.fired && p->aim.x == -1 && fabsf(2 * (p->pos.y - start.y) - stride) < 0.0001f);
  steps(&r, input, ROOM_FIRE_TICKS - 2);
  CHECK(shots(&r, 0) == 1);
  e = room_step(&r, &input);
  CHECK(e.fired && shots(&r, 0) == 2);
  return 0;
}

static int check_cover(void) {
  Room r;
  room_start(&r, 0);
  RoomPlayer *p = r.players;
  memset(r.enemies, 0, sizeof(r.enemies));
  r.enemies[0] = (RoomEnemy){.pos={-9, 0}, .aim={1, 0}, .kind=ROOM_SENTRY, .hp=6, .cooldown=1};
  p->pos = v2(0, 0);
  RoomInput left = {.players[0]={.move={-1, 0}, .aim={-1, 0}, .fire=1}};
  RoomEvents e = room_step(&r, &left);
  CHECK(e.volleys == 1 && shots(&r, 1) == 3 && e.fired);
  left.players[0].fire = 0;
  steps(&r, left, ROOM_HZ);
  CHECK(!shots(&r, 1) && !shots(&r, 0) && r.enemies[0].hp == 6 && p->hp == ROOM_HEALTH);
  float reach = ROOM_PILLAR_RADIUS + ROOM_PLAYER_RADIUS;
  CHECK(fabsf(p->pos.x - room_pillars[0].x - reach) < 0.0001f);
  steps(&r, (RoomInput){.players[0].move={-1, 1}}, 12);
  CHECK(p->pos.y > 0 && v2_len(v2_sub(p->pos, room_pillars[0])) >= reach - 0.0001f);

  // A head-on chase must go around, not through, the same cover.
  p->pos = v2(0, 0);
  r.enemies[0].kind = ROOM_HOUND;
  for (int i = 0; i < 6 * ROOM_HZ && p->hp == ROOM_HEALTH; i++) {
    room_step(&r, &(RoomInput){0});
    CHECK(v2_len(v2_sub(r.enemies[0].pos, room_pillars[0])) >= ROOM_PILLAR_RADIUS + ROOM_ENEMY_RADIUS - 0.0001f);
  }
  CHECK(p->hp == ROOM_HEALTH - 1 && p->invulnerable == ROOM_INVULNERABLE_TICKS);
  steps(&r, (RoomInput){0}, ROOM_INVULNERABLE_TICKS - 1);
  CHECK(p->hp == ROOM_HEALTH - 1);
  e = room_step(&r, &(RoomInput){0});
  CHECK(e.hurt && p->hp == ROOM_HEALTH - 2);
  return 0;
}

static int check_spacing(void) {
  Room r;
  room_start(&r, 0);
  memset(r.enemies, 0, sizeof(r.enemies));
  // Already in bite range: only pack separation can move this hound.
  r.players[0].pos = v2(0, 0);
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
  r.players[0].invulnerable = 0;
  CHECK(room_step(&r, &(RoomInput){0}).hurt);
  return 0;
}

static int check_sentry(void) {
  Room r;
  room_start(&r, 0);
  RoomPlayer *p = r.players;
  memset(r.enemies, 0, sizeof(r.enemies));
  p->pos = v2(0, -2);
  r.enemies[0] = (RoomEnemy){.pos={0, 5}, .kind=ROOM_SENTRY, .hp=6, .cooldown=ROOM_WINDUP_TICKS+1};
  room_step(&r, &(RoomInput){0});
  CHECK(r.enemies[0].aim.y == -1);
  steps(&r, (RoomInput){.players[0].move={1, 0}}, ROOM_WINDUP_TICKS);
  CHECK(p->pos.x > 2 && shots(&r, 1) == 3 && r.shots[1].velocity.x == 0);
  steps(&r, (RoomInput){.players[0].move={1, 0}}, ROOM_HZ * 2 - 1);
  CHECK(p->hp == ROOM_HEALTH && p->pos.x == ROOM_X - ROOM_PLAYER_RADIUS);
  // Stay at the wall for the next aimed volley.
  steps(&r, (RoomInput){0}, 3 * ROOM_HZ);
  CHECK(p->hp == ROOM_HEALTH - 1);
  return 0;
}

static int check_door(void) {
  Room r;
  room_start(&r, 0);
  RoomPlayer *p = r.players;
  p->pos = v2(0, ROOM_Y - ROOM_PLAYER_RADIUS);
  RoomInput up = {.players[0].move={0, 1}};
  steps(&r, up, 10);
  CHECK(r.phase == ROOM_FIGHT && p->pos.y == ROOM_Y - ROOM_PLAYER_RADIUS);
  // A point-blank last kill beats both contact and an incoming bolt.
  memset(r.enemies, 0, sizeof(r.enemies));
  r.enemies[0] = (RoomEnemy){.pos=v2_add_scaled(p->pos, v2(0, -1), 0.7f), .hp=1, .kind=ROOM_HOUND};
  p->hp = 1;
  r.shots[0] = (RoomShot){.pos=p->pos, .hostile=1, .life=10};
  RoomEvents e = room_step(&r, &(RoomInput){.players[0]={.aim={0, -1}, .fire=1}});
  CHECK(e.kills == 1 && e.opened && !e.hurt && !shots(&r, 1) && r.phase == ROOM_CLEAR);
  p->pos.x = ROOM_DOOR_X;
  e = room_step(&r, &up);
  CHECK(!e.opened && !e.won && r.phase == ROOM_CLEAR);
  p->pos.x = 0;
  e = room_step(&r, &up);
  CHECK(e.won && r.phase == ROOM_WON);
  Room won = r;
  e = room_step(&r, &up);
  CHECK(!e.won && !memcmp(&won, &r, sizeof(r)));
  return 0;
}

static int check_retry(void) {
  Room r;
  room_start(&r, 0);
  Room start = r;
  int lost = 0, hurt = 0;
  for (int i = 0; i < 10 * ROOM_HZ; i++) {
    RoomEvents e = room_step(&r, &(RoomInput){0});
    lost += e.lost;
    hurt += e.hurt;
  }
  CHECK(lost == 1 && hurt == ROOM_HEALTH && r.phase == ROOM_LOST && !r.players[0].hp);
  Room dead = r;
  RoomInput input = {.players[0]={.move={1, 0}, .fire=1}};
  steps(&r, input, 10);
  CHECK(!memcmp(&r, &dead, sizeof(r)));
  input.restart = 1;
  RoomEvents e = room_step(&r, &input);
  CHECK(e.restarted && !e.fired && !memcmp(&r, &start, sizeof(r)));
  return 0;
}

static int check_playback(void) {
  // Play a full room from spawn, then feed the same consumed controls to
  // an independent instance. No position, health or timer overrides.
  enum { LIMIT = 15 * ROOM_HZ };
  RoomInput tape[LIMIT];
  RoomEvents events[LIMIT];
  Room a;
  room_start(&a, 0);
  unsigned hits = 0, kills = 0, volleys = 0;
  int opened = 0, count = 0;
  while (count < LIMIT && a.phase != ROOM_WON) {
    RoomInput input = {0};
    for (int j = 0; j < ROOM_ENEMIES; j++) {
      RoomEnemy *enemy = &a.enemies[j];
      if (!enemy->hp)
        continue;
      input.players[0].aim = v2_sub(enemy->pos, a.players[0].pos);
      input.players[0].fire = 1;
      if (enemy->kind == ROOM_SENTRY && a.players[0].pos.y < 4)
        input.players[0].move.y = 1;
      break;
    }
    if (a.phase == ROOM_CLEAR)
      input.players[0].move.y = 1;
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
  CHECK(opened == 1 && a.phase == ROOM_WON && a.players[0].hp > 0);

  Room b;
  room_start(&b, 0);
  for (int i = 0; i < count; i++) {
    RoomEvents e = room_step(&b, &tape[i]);
    CHECK(!memcmp(&e, &events[i], sizeof(e)));
  }
  CHECK(!memcmp(&a, &b, sizeof(a)));
  return 0;
}

static int check_coop(void) {
  Room r;
  room_start(&r, 1);
  Room start = r;
  RoomPlayer *p = r.players;
  RoomInput both = {.players={{.aim={1, 0}, .fire=1}, {.aim={-1, 0}, .fire=1}}};
  RoomEvents e = room_step(&r, &both);
  CHECK(e.fired == 3 && shots(&r, 0) == 2 && !r.shots[0].caster && r.shots[1].caster == 1);
  CHECK(r.enemies[2].aim.x == 0 && r.enemies[3].aim.x == 0); // Each chases its nearer player.
  steps(&r, (RoomInput){0}, 26); // Friendly bolts pass through each other and both players.
  CHECK(p[0].hp == ROOM_HEALTH && p[1].hp == ROOM_HEALTH && shots(&r, 0) == 2);

  // A downed player can't act, block a bolt or distract a hound. A sentry
  // already locked on that player still honors its warning.
  RoomEnemy *sentry = &r.enemies[5];
  sentry->cooldown = ROOM_WINDUP_TICKS + 1;
  p[1].hp = 1;
  r.shots[2] = (RoomShot){.pos=p[1].pos, .hostile=1, .life=10};
  r.shots[3] = r.shots[2];
  e = room_step(&r, &(RoomInput){0});
  CHECK(e.hurt == 2 && !e.lost && !p[1].hp && r.shots[3].life);
  Vec2 lock = sentry->aim;
  RoomPlayer down = p[1];
  both.players[1].move.y = 1;
  e = room_step(&r, &both);
  CHECK(e.fired == 1 && !memcmp(&p[1], &down, sizeof(down)));
  CHECK(r.enemies[3].aim.x < 0 && sentry->aim.x == lock.x && sentry->aim.y == lock.y);
  p[0].hp = 1;
  r.shots[4] = (RoomShot){.pos=p[0].pos, .hostile=1, .life=10};
  e = room_step(&r, &(RoomInput){0});
  CHECK(e.hurt == 1 && e.lost && r.phase == ROOM_LOST);
  CHECK(!room_step(&r, &both).lost);
  CHECK(room_step(&r, &(RoomInput){.restart=1}).restarted && !memcmp(&r, &start, sizeof(r)));

  // Evenly spaced targets split the pack. Contact and invulnerability
  // belong to each player, even when both occupy the same spot.
  memset(r.enemies, 0, sizeof(r.enemies));
  r.enemies[0] = (RoomEnemy){.pos={0, -3}, .hp=3};
  r.enemies[1] = (RoomEnemy){.pos={0, 3}, .hp=3};
  room_step(&r, &(RoomInput){0});
  CHECK(r.enemies[0].aim.x < 0 && r.enemies[1].aim.x > 0);
  p[0].pos = p[1].pos = r.enemies[0].pos;
  CHECK(room_step(&r, &(RoomInput){0}).hurt == 3);
  p[1].invulnerable = 0;
  CHECK(room_step(&r, &(RoomInput){0}).hurt == 2);
  CHECK(p[0].hp == ROOM_HEALTH - 1 && p[1].hp == ROOM_HEALTH - 2);

  // A point-blank last kill by P2 beats an incoming shot, even with P1 out.
  room_start(&r, 1);
  p[0].hp = 0;
  p[1].pos = v2(0, ROOM_Y - ROOM_PLAYER_RADIUS);
  memset(r.enemies, 0, sizeof(r.enemies));
  r.enemies[0] = (RoomEnemy){.pos={-0.7f, p[1].pos.y}, .kind=ROOM_HOUND, .hp=1};
  r.shots[0] = (RoomShot){.pos=p[1].pos, .hostile=1, .life=10};
  e = room_step(&r, &both);
  CHECK(e.fired == 2 && e.opened && !e.hurt && !shots(&r, 1));
  CHECK(room_step(&r, &both).won && r.phase == ROOM_WON);
  CHECK(room_step(&r, &(RoomInput){.restart=1}).restarted && !memcmp(&r, &start, sizeof(r)));
  return 0;
}

int main(void) {
  if (check_controls() || check_cover() || check_spacing() || check_sentry() ||
      check_door() || check_retry() || check_playback() || check_coop())
    return 1;
  puts("dungeon: ok");
  return 0;
}
