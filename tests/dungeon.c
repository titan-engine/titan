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
    count += r->shots[i].life && (r->shots[i].kind != ROOM_PLAYER_BOLT) == hostile;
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
  CHECK(fabsf(r.player.x - room_pillars[0].x - reach) < 0.0001f);
  steps(&r, (RoomInput){.move={-1, 1}}, 12);
  CHECK(r.player.y > 0 && v2_len(v2_sub(r.player, room_pillars[0])) >= reach - 0.0001f);

  // A head-on chase must go around, not through, the same cover.
  r.player = v2(0, 0);
  r.enemies[0].kind = ROOM_HOUND;
  for (int i = 0; i < 6 * ROOM_HZ && r.hp == ROOM_HEALTH; i++) {
    room_step(&r, &(RoomInput){0});
    CHECK(v2_len(v2_sub(r.enemies[0].pos, room_pillars[0])) >= ROOM_PILLAR_RADIUS + ROOM_ENEMY_RADIUS - 0.0001f);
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

static int check_brute(void) {
  Room r = {.player={0, -4}, .hp=ROOM_HEALTH};
  RoomEnemy *b = &r.enemies[0];
  *b = (RoomEnemy){.pos={0, 4}, .kind=ROOM_BRUTE, .hp=9};
  RoomInput idle = {0};
  room_step(&r, &idle);
  CHECK(b->action == ROOM_BRACED && b->aim.y == -1);
  Room standing = r;
  Vec2 lock = b->pos;
  steps(&r, (RoomInput){.move={1, 0}}, ROOM_BRACE_TICKS-1);
  CHECK(b->pos.y == lock.y && b->aim.x == 0 && b->cooldown == 1);
  CHECK(room_step(&r, &idle).rushes == 1 && b->action == ROOM_RUSHING);
  steps(&r, idle, ROOM_RUSH_TICKS);
  CHECK(r.hp == ROOM_HEALTH && b->action == ROOM_STUNNED && b->pos.x == 0);
  CHECK(b->pos.y >= ROOM_BRUTE_RADIUS-ROOM_Y && b->pos.y < ROOM_BRUTE_RADIUS-ROOM_Y+ROOM_RUSH_STRIDE);
  r.player = b->pos;
  steps(&r, idle, b->cooldown);
  CHECK(b->action == ROOM_READY && r.hp == ROOM_HEALTH); // No passive contact damage.
  steps(&standing, idle, ROOM_BRACE_TICKS+ROOM_RUSH_TICKS);
  CHECK(standing.hp == ROOM_HEALTH-1);

  // A pillar truncates the advertised path and stops the rush without sliding.
  r.player = v2(0, 0);
  *b = (RoomEnemy){.pos={-9, 0}, .kind=ROOM_BRUTE, .hp=9};
  room_step(&r, &idle);
  int run = room_rush_ticks(b);
  CHECK(run > 1 && run < ROOM_RUSH_TICKS);
  steps(&r, idle, ROOM_BRACE_TICKS+run-2);
  CHECK(b->action == ROOM_RUSHING && b->cooldown == 1);
  CHECK(room_step(&r, &idle).crashes == 1 && b->action == ROOM_STUNNED);
  CHECK(b->pos.x < -4.5f-ROOM_PILLAR_RADIUS-ROOM_BRUTE_RADIUS && b->pos.y == 0 && r.hp == ROOM_HEALTH);
  return 0;
}

static int check_crawler(void) {
  Room r = {.hp=ROOM_HEALTH};
  RoomEnemy *c = &r.enemies[0];
  *c = (RoomEnemy){.pos={0, 1}, .kind=ROOM_CRAWLER, .hp=2};
  RoomInput idle = {0};
  room_step(&r, &idle);
  float origin = c->pos.y;
  CHECK(c->action == ROOM_FUSED && c->cooldown == ROOM_FUSE_TICKS);
  Room escape = r;
  steps(&escape, (RoomInput){.move={0, -1}}, ROOM_FUSE_TICKS);
  CHECK(escape.hp == ROOM_HEALTH && escape.phase == ROOM_CLEAR && escape.enemies[0].pos.y == origin);
  steps(&r, idle, ROOM_FUSE_TICKS-1);
  CHECK(c->pos.y == origin && r.hp == ROOM_HEALTH && c->cooldown == 1);
  Room lethal = r, defuse = r;
  r.player.y = origin-ROOM_BLAST_RADIUS;
  r.shots[0] = (RoomShot){.kind=ROOM_SENTRY_BOLT, .pos=r.player, .life=30};
  RoomEvents e = room_step(&r, &idle);
  CHECK(e.opened && e.hurt && e.blasts == 1 && !e.kills && !c->hp && !shots(&r, 1));
  CHECK(!room_step(&r, &idle).blasts && r.hp == ROOM_HEALTH-1);
  lethal.hp = 1;
  e = room_step(&lethal, &idle);
  CHECK(e.lost && !e.opened && lethal.phase == ROOM_LOST);
  // Even a final-tick hit can disarm the charge; it is not a death effect.
  defuse.enemies[0].hp = 1;
  defuse.shots[0] = (RoomShot){.pos=c->pos, .life=5};
  e = room_step(&defuse, &idle);
  CHECK(e.opened && e.kills == 1 && !e.blasts && !e.hurt);
  return 0;
}

static int check_sniper(void) {
  Room r = {.player={0, -4}, .hp=ROOM_HEALTH};
  RoomEnemy *s = &r.enemies[0];
  *s = (RoomEnemy){.pos={0, 4}, .kind=ROOM_SNIPER, .hp=4, .cooldown=ROOM_SCOPE_TICKS+1};
  RoomInput idle = {0};
  room_step(&r, &idle);
  Room standing = r;
  steps(&r, (RoomInput){.move={1, 0}}, ROOM_SCOPE_TICKS-1);
  CHECK(!shots(&r, 1) && s->aim.x == 0 && s->aim.y == -1);
  CHECK(room_step(&r, &idle).snipes == 1 && shots(&r, 1) == 1);
  CHECK(r.shots[0].velocity.y == -ROOM_SNIPER_SPEED);
  steps(&r, idle, ROOM_HZ);
  CHECK(r.hp == ROOM_HEALTH);
  steps(&standing, idle, ROOM_SCOPE_TICKS+ROOM_HZ);
  CHECK(standing.hp == ROOM_HEALTH-1);
  s->pos = v2(-9, 0);
  s->cooldown = ROOM_SCOPE_TICKS+1;
  r.player = v2(0, 0);
  steps(&r, idle, ROOM_SCOPE_TICKS+ROOM_HZ);
  CHECK(!shots(&r, 1) && r.hp == ROOM_HEALTH);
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
  r.shots[0] = (RoomShot){.pos=r.player, .kind=ROOM_SENTRY_BOLT, .life=10};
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

static int check_playback(void) {
  // Play a full room from spawn, then feed the same consumed controls to
  // an independent instance. No position, health or timer overrides.
  enum { LIMIT = 15 * ROOM_HZ };
  RoomInput tape[LIMIT];
  RoomEvents events[LIMIT];
  Room a;
  room_start(&a);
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
  room_start(&b);
  for (int i = 0; i < count; i++) {
    RoomEvents e = room_step(&b, &tape[i]);
    CHECK(!memcmp(&e, &events[i], sizeof(e)));
  }
  CHECK(!memcmp(&a, &b, sizeof(a)));
  return 0;
}

int main(void) {
  if (check_controls() || check_cover() || check_spacing() || check_sentry() ||
      check_brute() || check_crawler() || check_sniper() || check_door() || check_retry() || check_playback())
    return 1;
  puts("dungeon: ok");
  return 0;
}
