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
  room_start(&r, 42);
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
  room_start(&r, 42);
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
  room_start(&r, 42);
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
  room_start(&r, 42);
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
  room_start(&r, 0);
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
  room_start(&r, 42);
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

static int check_rewards(void) {
  Room r;
  room_start(&r, 19);
  Room start = r;
  memset(r.enemies, 0, sizeof(r.enemies));
  r.hp = 2;
  r.shots[0] = (RoomShot){.life=100, .hostile=1};
  RoomInput input = {.move={0, 1}, .fire=1, .reward=ROOM_MULTISHOT};
  RoomEvents e = room_step(&r, &input);
  CHECK(e.offered && !e.picked && !e.opened && !r.reward && r.phase == ROOM_REWARD);
  CHECK(!shots(&r, 0) && !shots(&r, 1));
  Room frozen = r;
  input.reward = 4;
  steps(&r, input, 10);
  CHECK(!memcmp(&r, &frozen, sizeof(r)));
  input.reward = ROOM_PIERCING;
  e = room_step(&r, &input);
  CHECK(e.picked && e.opened && !e.fired && r.phase == ROOM_CLEAR && r.reward == ROOM_PIERCING);
  CHECK(r.tick == frozen.tick && r.player.y == frozen.player.y);
  input.reward = ROOM_LIFESTEAL;
  r.player = v2(0, ROOM_Y - ROOM_PLAYER_RADIUS);
  e = room_step(&r, &input);
  CHECK(e.advanced && !e.won && !e.picked && !r.tick && !r.cooldown && r.hp == 2);
  CHECK(r.encounter == 2 && r.phase == ROOM_FIGHT && r.reward == ROOM_PIERCING);
  e = room_step(&r, &(RoomInput){.restart=1, .reward=ROOM_MULTISHOT});
  CHECK(e.restarted && !memcmp(&start, &r, sizeof(r)));

  // Two stationary targets, both wide enough to overlap a bolt for multiple ticks.
  memset(r.enemies, 0, sizeof(r.enemies));
  for (int i = 0; i < 2; i++)
    r.enemies[i] = (RoomEnemy){.pos={0, i*3}, .kind=ROOM_SENTRY, .hp=3, .cooldown=120};
  Room targets = r;
  RoomInput fire = {.fire=1};
  r.reward = ROOM_PIERCING;
  room_step(&r, &fire);
  steps(&r, (RoomInput){0}, 60);
  CHECK(r.enemies[0].hp == 2 && r.enemies[1].hp == 2 && r.shots[0].hit_mask == 3);
  steps(&r, (RoomInput){0}, 20);
  CHECK(!shots(&r, 0));
  room_step(&r, &fire);
  CHECK(!r.shots[0].hit_mask);

  r = targets;
  r.reward = ROOM_MULTISHOT;
  e = room_step(&r, &fire);
  CHECK(e.fired && shots(&r, 0) == 3 && !r.shots[0].velocity.x);
  CHECK(r.shots[1].velocity.x > 0 && r.shots[1].velocity.x == -r.shots[2].velocity.x);
  CHECK(!room_step(&r, &fire).fired && shots(&r, 0) == 3);

  r = targets;
  r.reward = ROOM_LIFESTEAL;
  r.hp--;
  r.enemies[0].hp = 2;
  r.enemies[1].hp = 1;
  int healed = 0;
  for (int i = 0; i < ROOM_HZ; i++) {
    e = room_step(&r, &fire);
    if (e.hits && !e.kills) CHECK(!e.healed && r.hp == ROOM_HEALTH - 1);
    healed += e.healed;
  }
  CHECK(healed == 1 && r.hp == ROOM_HEALTH && !r.enemies[1].hp);
  return 0;
}

static int check_playback(uint32_t seed, int reward) {
  // Play from spawn, then feed the same consumed controls to an independent
  // instance. No position, health or timer overrides.
  enum { LIMIT = 30 * ROOM_HZ };
  RoomInput tape[LIMIT];
  RoomEvents events[LIMIT];
  Room a;
  room_start(&a, seed);
  unsigned hits = 0, kills = 0, volleys = 0;
  int opened = 0, picked = 0, count = 0;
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
    if (a.phase == ROOM_REWARD)
      input.reward = reward;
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
    picked += e.picked;
    if (e.opened) {
      CHECK(hits == (1u << ROOM_ENEMIES) - 1 && hits == kills && volleys);
      hits = kills = volleys = 0;
    }
  }
  CHECK(picked == !!seed && opened == 1 + !!seed && a.phase == ROOM_WON && a.hp > 0);

  Room b;
  room_start(&b, seed);
  for (int i = 0; i < count; i++) {
    RoomEvents e = room_step(&b, &tape[i]);
    CHECK(!memcmp(&e, &events[i], sizeof(e)));
  }
  CHECK(!memcmp(&a, &b, sizeof(a)));
  return 0;
}

int main(void) {
  if (check_controls() || check_cover() || check_spacing() || check_sentry() ||
      check_door() || check_retry() || check_rewards() || check_playback(0, 0) ||
      check_playback(42, ROOM_PIERCING) || check_playback(19, ROOM_MULTISHOT) ||
      check_playback(42, ROOM_LIFESTEAL))
    return 1;
  puts("dungeon: ok");
  return 0;
}
