#include "games/drift/flight.h"
#include "src/engine/input_state.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// Release builds run this too, so don't use assert under NDEBUG.
#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "flight:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static void steps(Flight *flight, GameInput input, int count) {
  for (int i = 0; i < count; i++)
    flight_update(flight, &input, 1.0f / 120);
}

static int check_math(void) {
  CHECK(clampf(-3, -2, 1) == -2 && clampf(2, -2, 1) == 1);
  CHECK(lerpf(2, 6, 0.25f) == 3 && lerpf(2, 6, 1.5f) == 8);
  CHECK(smooth01(-1) == 0 && smooth01(0.25f) == 0.15625f && smooth01(2) == 1);

  Vec2 a = v2(2, 1), b = v2(-1, 5), delta = v2_sub(b, a);
  CHECK(v2_len_sq(delta) == 25 && v2_len(delta) == 5);
  CHECK(v2_in_circle(b, a, 5) && !v2_in_circle(b, a, 4));
  CHECK(v2_dot(a, b) == 3 && v2_cross(a, b) == 11);
  Vec2 p = v2_add_scaled(a, v2_scale(v2_dir(0), 2), -3);
  CHECK(p.x == -4 && p.y == 1);

  // Triangle normals retain winding and area; GL handles normalization.
  Vec3 origin = {1,2,3};
  Vec3 u = v3_sub((Vec3){2,0,4}, origin), v = v3_sub((Vec3){3,3,3}, origin);
  Vec3 n = v3_cross(u, v);
  CHECK(n.x == -1 && n.y == 2 && n.z == 5);
  CHECK(v3_dot(u, n) == 0 && v3_dot(v, n) == 0);
  return 0;
}

static int check_boundaries(void) {
  // Coincident centers separate along +X. Tangency isn't a contact.
  Body2D a = {2,3,0,0,1}, b = a;
  CHECK(physics_contact(&a, &b));
  CHECK(a.x == 1 && b.x == 3 && a.y == 3 && b.y == 3);
  CHECK(!physics_contact(&a, &b));

  // Dividing the components rounds differently from scaling by 1/distance here.
  a = (Body2D){.radius=1};
  b = (Body2D){.x=1.25f, .y=1.25f, .radius=1};
  float distance = v2_len(v2(b.x, b.y));
  CHECK(physics_contact(&a, &b));
  CHECK(a.x == -(1.25f / distance) * (2 - distance) * 0.5f && a.y == a.x);

  Flight f;
  flight_start(&f, 42, 1);
  f.phase = FLYING;
  f.rock_count = 1;
  f.rocks[0] = (Rock){.body={TRACTOR_RANGE,-1,0,0,0.26f}};
  steps(&f, (GameInput){0}, 1);
  CHECK(f.rocks[0].body.vx == 0); // Tractor range is open.
  f.rocks[0].body.x = 0.8f;
  steps(&f, (GameInput){0}, 1);
  CHECK(!f.cargo && f.rocks[0].body.vx < 0); // Pulled but not yet collected.

  // Shots and docking both include the rim.
  f.rocks[0] = (Rock){.body={0,4,0,0,1}, .hp=1};
  f.shots[0] = (Particle){.x=1, .y=4, .life=1};
  steps(&f, (GameInput){0}, 1);
  CHECK(f.rocks[0].hp == 0 && !f.shots[0].life);
  f.rock_count = 0;
  f.cargo = QUOTA;
  f.ship.x = DOCK_X;
  f.ship.y = DOCK_RADIUS;
  steps(&f, (GameInput){0}, 1);
  CHECK(f.phase == RECOVERED);
  return 0;
}

static int check_sectors(void) {
  Flight f;
  for (uint32_t seed = 1; seed <= 1000; seed++) {
    flight_start(&f, seed, 1);
    for (int sector = 1; sector <= SECTORS; sector++) {
      CHECK(f.phase == READY && f.seed == seed && f.sector == sector);
      CHECK(f.hull == HULL && f.cargo == 0);
      CHECK(f.scavenger.hp == (sector >= 3 ? 2 : 0));
      CHECK(flight_score(&f) == (sector-1)*QUOTA*CORE_POINTS);
      CHECK(f.rock_count >= QUOTA && f.rock_count <= ROCKS);
      int rich = 0;
      for (int i = 0; i < f.rock_count; i++) {
        Body2D a = f.rocks[i].body;
        CHECK(f.rocks[i].hp > 0 && a.radius > 0);
        if (f.rocks[i].kind == RICH)
          rich++;
        else
          CHECK(f.rocks[i].kind == (a.radius >= 1.30f ? LARGE : STONE));
        CHECK(fabsf(a.x) + a.radius < FIELD_X && fabsf(a.y) + a.radius < FIELD_Y);
        CHECK(hypotf(a.x-f.ship.x, a.y-f.ship.y) >= a.radius + 3.99f);
        CHECK(a.x-a.radius > CARRIER_FRONT || fabsf(a.y)-a.radius > CARRIER_HALF_HEIGHT);
        for (int j = 0; j < i; j++) {
          Body2D b = f.rocks[j].body;
          CHECK(hypotf(a.x-b.x, a.y-b.y) > a.radius + b.radius);
        }
      }
      CHECK(rich == (sector >= 3 ? 2 : 1));
      Flight initial = f;
      steps(&f, (GameInput){.advance=1}, 1);
      CHECK(f.phase == READY && f.sector == sector);
      steps(&f, (GameInput){.turn=1}, 1);
      steps(&f, (GameInput){0}, GAME_HZ);
      CHECK(f.hull == HULL);
      steps(&f, (GameInput){.restart=1}, 1);
      CHECK(f.rock_count == initial.rock_count && !memcmp(f.rocks, initial.rocks, sizeof(f.rocks)));
      CHECK(f.scavenger.pos.x == initial.scavenger.pos.x && f.scavenger.pos.y == initial.scavenger.pos.y);
      f.cargo = QUOTA;
      f.ship.x = DOCK_X;
      f.ship.y = 0;
      steps(&f, (GameInput){.fire=1}, 1);
      CHECK(f.phase == RECOVERED);
      steps(&f, (GameInput){.advance=1}, 1);
      if (sector < SECTORS)
        CHECK(f.rock_count == initial.rock_count + 1);
    }
    CHECK(f.phase == RECOVERED && f.sector == SECTORS);
    CHECK(flight_score(&f) == SECTORS*QUOTA*CORE_POINTS);
    steps(&f, (GameInput){.new_run=1}, 1);
    CHECK(f.seed && f.seed != seed && f.sector == 1 && f.phase == READY && !flight_score(&f));
  }
  return 0;
}

static int check_fractures(void) {
  const float dt = 1.0f / GAME_HZ;
  Flight f;
  flight_start(&f, 42, 1);
  f.phase = FLYING;
  f.rock_count = 1;
  f.rocks[0] = (Rock){.body={0,4,0,0,1.4f}, .hp=1, .kind=LARGE};
  f.shots[0] = (Particle){.y=4, .life=1};
  FlightEvents e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.destroyed == 1 && f.rock_count == 3 && !f.rocks[0].hp);
  for (int i = 1; i < 3; i++) {
    Rock *piece = &f.rocks[i];
    CHECK(piece->kind == FRAGMENT && piece->hp == 1 && piece->grace == FRAGMENT_GRACE);
    CHECK(piece->body.radius < f.ship.radius && hypotf(piece->body.vx, piece->body.vy) > 3);
  }
  CHECK(f.rocks[1].body.vx * f.rocks[2].body.vx < 0);
  f.rocks[1].body = (Body2D){0,-1,0,0,0.36f};
  steps(&f, (GameInput){0}, GAME_HZ/4);
  CHECK(f.hull == HULL && f.ship.x == 0);
  steps(&f, (GameInput){0}, GAME_HZ/4);
  CHECK(f.hull == HULL-1 && f.shield > 0);

  // Stress the upper mask bits: even simultaneous rich fractures fit, and
  // shooting a fragment removes it without a second split or a free core.
  flight_start(&f, 17, SECTORS);
  f.phase = FLYING;
  CHECK(f.rock_count == ROCKS);
  for (int i = 0; i < ROCKS; i++) {
    Rock *r = &f.rocks[i];
    r->kind = RICH;
    r->hp = 1;
    f.shots[i] = (Particle){.x=r->body.x, .y=r->body.y, .life=1};
  }
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(f.rock_count == ROCK_SLOTS && e.destroyed == (UINT64_C(1)<<ROCKS)-1);
  Rock *last = &f.rocks[ROCK_SLOTS-1];
  last->body = (Body2D){0,-1,0,0,0.36f};
  f.shots[0] = (Particle){.y=-1, .life=1};
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.destroyed == (UINT64_C(1) << (ROCK_SLOTS-1)) && last->hp < 0);
  CHECK(!f.cargo && f.rock_count == ROCK_SLOTS);
  f.rocks[0].body = f.ship;
  f.cargo = QUOTA;
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.pickups == 1 && f.cargo == 7 && f.rich_cargo == 1);
  CHECK(flight_haul(&f) == 1050 && !flight_score(&f));
  f.ship.x = DOCK_X;
  f.ship.y = 0;
  steps(&f, (GameInput){0}, 1);
  CHECK(f.phase == RECOVERED && flight_score(&f) == 1050);
  steps(&f, (GameInput){.restart=1}, 1);
  CHECK(!f.rich_cargo && !flight_haul(&f) && f.rock_count == ROCKS);
  return 0;
}

static int check_scavenger(void) {
  const float dt = 1.0f / GAME_HZ;
  Flight f;
  flight_start(&f, 67, 2);
  f.phase = RECOVERED;
  steps(&f, (GameInput){.advance=1, .solo=1}, 1);
  CHECK(f.sector == 3 && !f.scavenger.hp);
  steps(&f, (GameInput){.restart=1, .solo=1}, 1);
  CHECK(!f.scavenger.hp);

  // A real firing lane in sector three. Hold still after the first burst:
  // the skiff should cross the field, snare the rich core and flee with it.
  flight_start(&f, 67, 3);
  Scavenger *s = &f.scavenger;
  CHECK(s->hp == 2 && s->target == -1 && s->cargo == -1);
  float x = s->pos.x;
  steps(&f, (GameInput){0}, GAME_HZ);
  CHECK(s->pos.x == x);
  FlightEvents e = {0};
  for (int i = 0; i < 6*GAME_HZ && !e.snared; i++)
    e = flight_update(&f, &(GameInput){.fire=i<100 && s->target<0}, dt);
  int id = s->target;
  CHECK(id >= 0 && e.snared == (UINT64_C(1) << id));
  Rock *r = &f.rocks[id];
  CHECK(r->hp == 0 && r->kind == RICH);
  steps(&f, (GameInput){0}, GAME_HZ);
  CHECK(s->lock >= 0.99f && s->cargo < 0 && s->target == id);
  float lock = s->lock;
  steps(&f, (GameInput){.focus_lost=1}, GAME_HZ);
  CHECK(f.phase == PAUSED && s->lock == lock);

  // Even the last frame of a lock can be interrupted by the upgraded tractor.
  Flight save = f;
  f.upgrades = 1u << (TRACTOR-1);
  f.ship.x = r->body.x;
  f.ship.y = r->body.y-4;
  s->lock = SNARE_TIME-dt/2;
  e = flight_update(&f, &(GameInput){.pause=1}, dt);
  CHECK(!e.stolen && !s->lock && s->target != id && r->hp == 0);
  f = save;
  for (int i = 0; i < GAME_HZ && s->cargo < 0; i++)
    e = flight_update(&f, &(GameInput){.pause=i==0}, dt);
  CHECK(e.stolen == (UINT64_C(1) << id) && s->cargo == id && s->target < 0);
  CHECK(!f.cargo && r->hp < 0 && !flight_haul(&f));
  // Remove other hazards to isolate the pursuit. No timeout or despawn.
  for (int i = 0; i < f.rock_count; i++)
    f.rocks[i].hp = -1;
  steps(&f, (GameInput){0}, GAME_HZ*20);
  CHECK(s->cargo == id && s->pos.x > 11 && fabsf(s->pos.y) < FIELD_Y);
  f.shots[0] = (Particle){.x=s->pos.x, .y=s->pos.y, .life=1};
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.scavenger_hit && e.dropped == (UINT64_C(1) << id) && !f.shots[0].life);
  CHECK(s->hp == 1 && s->stun > 0 && s->cargo < 0 && !r->hp && !f.cargo);
  f.shots[0] = (Particle){.x=s->pos.x, .y=s->pos.y, .life=1};
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.scavenger_hit && !s->hp && !e.dropped);
  steps(&f, (GameInput){0}, GAME_HZ);
  CHECK(f.cargo == 0 && !flight_haul(&f));
  f.ship.x = r->body.x;
  f.ship.y = r->body.y;
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.pickups == (UINT64_C(1) << id) && f.cargo == 1 && f.rich_cargo == 1);
  CHECK(flight_haul(&f) == CORE_POINTS + RICH_BONUS);

  // Synthetic tight belt: even a fragment on top of a loose sixth core
  // cannot make that core surplus. An intact seventh rock can.
  flight_start(&f, 42, SECTORS);
  f.phase = FLYING;
  f.rock_count = 2;
  f.cargo = QUOTA-1;
  f.rocks[0] = (Rock){.body={s->pos.x-1, s->pos.y, 0, 0, 0.26f}};
  f.rocks[1] = (Rock){.body=f.rocks[0].body, .kind=FRAGMENT, .hp=1};
  steps(&f, (GameInput){0}, 1);
  CHECK(s->target < 0 && s->cargo < 0);
  f.rocks[1].kind = STONE;
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.snared == 1 && s->target == 0);
  f.shots[0] = (Particle){.x=s->pos.x, .y=s->pos.y, .life=1};
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.scavenger_hit && !e.stolen && s->target < 0 && !s->lock);
  steps(&f, (GameInput){0}, GAME_HZ*4);
  CHECK(s->lock > 0 && !s->stun);
  steps(&f, (GameInput){.new_run=1}, 1);
  CHECK(!s->hp && !f.cargo && f.sector == 1);
  return 0;
}

static int check_extraction(void) {
  const float dt = 1.0f / GAME_HZ;
  Flight f;
  flight_start(&f, 42, 1);
  f.phase = FLYING;
  f.rock_count = 0;
  f.ship.x = DOCK_X;
  f.ship.y = 0;
  f.cargo = QUOTA - 1;
  steps(&f, (GameInput){0}, 1);
  CHECK(f.phase == FLYING && !flight_score(&f)); // locked even at rest

  f.ship.x = 0;
  f.rock_count = 1;
  f.rocks[0] = (Rock){.body = f.ship, .hp = 0};
  FlightEvents e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.bay_opened && !e.docked && f.phase == FLYING && f.cargo == QUOTA);
  f.rocks[0].hp = 0;
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(!e.bay_opened && e.pickups && f.cargo == QUOTA + 1);
  CHECK(flight_haul(&f) == 850 && !flight_score(&f));

  // A fast approach gives a single warning. Braking inside the ring docks.
  f.ship.x = DOCK_X + DOCK_RADIUS + 0.01f;
  f.ship.vx = -5;
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(e.too_fast && !e.docked && f.phase == FLYING && f.hull == HULL);
  for (int i = 0; i < 30 && f.phase == FLYING; i++) {
    e = flight_update(&f, &(GameInput){.brake=1}, dt);
    CHECK(!e.too_fast);
  }
  CHECK(e.docked && f.phase == RECOVERED && flight_score(&f) == 850);
  CHECK(f.dock_time == 0);
  float x = f.ship.x;
  steps(&f, (GameInput){.turn=1, .thrust=1}, GAME_HZ/2);
  CHECK(f.dock_time > 0 && f.dock_time < DOCK_ALIGN && f.ship.x == x);
  steps(&f, (GameInput){0}, GAME_HZ);
  e = flight_update(&f, &(GameInput){0}, dt);
  CHECK(!e.docked && flight_score(&f) == 850 && f.dock_time == DOCK_RESULTS);
  steps(&f, (GameInput){.advance=1}, 1);
  CHECK(f.sector == 2 && flight_score(&f) == 850 && f.cargo == 0 && !f.dock_time);
  f.hull = 0;
  f.cargo = QUOTA + 2;
  steps(&f, (GameInput){.turn=1}, 1);
  CHECK(f.phase == LOST && flight_score(&f) == 850);
  steps(&f, (GameInput){.restart=1}, 1);
  CHECK(f.sector == 2 && flight_score(&f) == 850 && !flight_haul(&f));

  // A retry replaces, rather than duplicates, a completed sector's payout.
  f.cargo = QUOTA;
  f.ship.x = DOCK_X;
  f.ship.y = 0;
  steps(&f, (GameInput){.turn=1}, 1);
  CHECK(f.phase == RECOVERED && flight_score(&f) == 1450);
  steps(&f, (GameInput){.restart=1}, 1);
  CHECK(f.sector == 2 && flight_score(&f) == 850);
  f.rock_count = 1;
  f.rocks[0].body = (Body2D){CARRIER_FRONT + 1, 0, -2, 0, 1};
  steps(&f, (GameInput){.turn=1}, 1);
  CHECK(f.rocks[0].body.vx > 0);
  return 0;
}

static int check_upgrades(void) {
  Flight f;
  flight_start(&f, 42, 1);
  const float dt = 1.0f / GAME_HZ;
  f.phase = RECOVERED;
  f.cargo = QUOTA;
  steps(&f, (GameInput){.upgrade=TRACTOR}, 1);
  CHECK(!f.selected); // No hidden purchase during the capture animation.
  f.dock_time = DOCK_RESULTS;
  steps(&f, (GameInput){.upgrade=ARMOR}, 1);
  CHECK(!f.selected && !f.upgrades && flight_score(&f) == 600);
  steps(&f, (GameInput){.upgrade=TRACTOR}, 1);
  CHECK(f.selected == TRACTOR && !f.upgrades && flight_score(&f) == 600);
  steps(&f, (GameInput){.upgrade=JETS}, 1);
  CHECK(f.selected == JETS);
  steps(&f, (GameInput){.upgrade=JETS}, 1);
  CHECK(!f.selected);
  steps(&f, (GameInput){.upgrade=TRACTOR}, 1);
  FlightEvents e = flight_update(&f, &(GameInput){.advance=1}, dt);
  CHECK(e.purchased == TRACTOR && installed(&f, TRACTOR) && !f.selected && !flight_score(&f));
  CHECK(f.sector == 2 && f.phase == READY && !installed(&f, JETS));
  f.rock_count = 1;
  f.rocks[0] = (Rock){.body={4,-1,0,0,0.26f}};
  steps(&f, (GameInput){.turn=1}, 1);
  CHECK(f.rocks[0].body.vx < 0);
  steps(&f, (GameInput){.restart=1}, 1);
  CHECK(installed(&f, TRACTOR) && !flight_score(&f));

  // Even with enough points a fitted part cannot be bought twice.
  f.phase = RECOVERED;
  f.dock_time = DOCK_RESULTS;
  f.cargo = QUOTA + 2;
  steps(&f, (GameInput){.upgrade=TRACTOR}, 1);
  CHECK(!f.selected);
  steps(&f, (GameInput){.upgrade=ARMOR}, 1);
  steps(&f, (GameInput){.restart=1}, 1);
  CHECK(f.hull == HULL && !f.selected && !flight_score(&f) && installed(&f, TRACTOR));
  for (int id = ARMOR; id < UPGRADE_COUNT; id++) {
    if (id == TRACTOR)
      continue;
    f.phase = RECOVERED;
    f.dock_time = DOCK_RESULTS;
    f.cargo = QUOTA + 2;
    int before = flight_score(&f);
    steps(&f, (GameInput){.upgrade=id}, 1);
    e = flight_update(&f, &(GameInput){.advance=1}, dt);
    CHECK(e.purchased == id && installed(&f, id) && flight_score(&f) == before-upgrade_price(id));
    CHECK(f.hull == HULL+1);
    f.hull--;
    steps(&f, (GameInput){.restart=1}, 1);
    CHECK(f.hull == HULL+1 && flight_score(&f) == before-upgrade_price(id));
  }
  CHECK(f.sector == SECTORS && f.upgrades == 15);
  f.rock_count = 0;
  f.ship.vx = 5;
  steps(&f, (GameInput){.brake=1, .fire=1}, 15);
  CHECK(f.ship.vx == 0 && f.shots[0].life > 0);
  steps(&f, (GameInput){.fire=1}, 1);
  CHECK(f.shots[1].life > 0);
  f.phase = RECOVERED;
  f.dock_time = DOCK_RESULTS;
  steps(&f, (GameInput){.upgrade=ARMOR, .advance=1}, 1);
  CHECK(f.phase == RECOVERED && !f.selected);
  steps(&f, (GameInput){.new_run=1}, 1);
  CHECK(f.sector == 1 && !f.upgrades && !flight_score(&f) && f.hull == HULL);
  f.rock_count = 0;
  f.ship.vx = 5;
  steps(&f, (GameInput){.brake=1, .fire=1}, 16);
  CHECK(f.ship.vx > 0 && f.shots[1].life == 0);
  return 0;
}

static int check_input(void) {
  TitanInput input = {0};
  input_pointer(&input, 3, 21, 800, 600, 1600, 900, 1);
  CHECK(input.width == 1600 && input.height == 900 && input.mouse_inside);
  CHECK(input.mouse_x == 6 && input.mouse_y == 31.5f);
  input_pointer(&input, -3, 21, 800, 600, 1600, 900, 1);
  CHECK(input.mouse_x == -6 && !input.mouse_inside);
  input_pointer(&input, 7, 4, 0, 0, 0, 0, 1);
  CHECK(!input.width && !input.height && !input.mouse_x && !input.mouse_y && !input.mouse_inside);

  // Physical positions drive movement. Shortcuts follow the keyboard layout.
  input_key(&input, TK_W, TK_Z, 1);
  input_key(&input, TK_LEFT, TK_LEFT, 1);
  input_key(&input, TK_E, TK_P, 1);
  input_key(&input, TK_SPACE, TK_SPACE, 1);
  input_key(&input, TK_SPACE, TK_SPACE, 0);
  TitanButton *left = &input.mouse[MOUSE_LEFT];
  input_button(left, 1);
  input_button(left, 0);
  CHECK(left->pressed && left->released && !left->held);
  CHECK(input.keys[TK_SPACE].pressed && input.keys[TK_SPACE].released && !input.keys[TK_SPACE].held);
  GameInput c = flight_controls(&input);
  CHECK(c.thrust && c.turn == 1 && c.pause && c.fire);
  input_consumed(&input);
  input_key(&input, TK_E, TK_P, 1); // No second press without a release.
  c = flight_controls(&input);
  CHECK(c.thrust && c.turn == 1 && !c.pause && !c.fire);
  CHECK(!input.keys[TK_W].pressed && !input.keys[TK_SPACE].released && !left->pressed && !left->released);

  input_key(&input, TK_D, TK_D, 1);
  input_key(&input, TK_DOWN, TK_DOWN, 1);
  input_key(&input, TK_R, TK_R, 1);
  input_key(&input, TK_N, TK_N, 1);
  input_key(&input, TK_KP_ENTER, TK_KP_ENTER, 1);
  input_key(&input, TK_KP_2, TK_KP_2, 1);
  input_key(&input, TK_KP_2, TK_KP_2, 0);
  input_key(&input, TK_4, TK_4, 1);
  CHECK(flight_controls(&input).upgrade == 4);
  input_key(&input, TK_KP_2, TK_KP_2, 1);
  c = flight_controls(&input);
  CHECK(!c.turn && c.brake && c.restart && c.new_run && c.advance && c.upgrade == 2);

  input_button(left, 1);
  input_key(&input, TK_SPACE, TK_SPACE, 1);
  input_focus_lost(&input);
  c = flight_controls(&input);
  CHECK(c.focus_lost && !c.thrust && !c.fire && !c.restart && !c.new_run && !c.advance && !c.upgrade);
  CHECK(!left->held && !left->pressed && left->released && input.keys[TK_W].released);
  input_consumed(&input);
  CHECK(!input.focus_lost && !left->released && !input.keys[TK_W].released);
  return 0;
}

static int check_controls(void) {
  Flight f;
  flight_start(&f, 42, 1);
  f.rock_count = 0;

  // Rotation spools up, then counter-thrust arrests it without reversing.
  steps(&f, (GameInput){.turn=1}, 1);
  float first_rate = f.yaw_rate;
  CHECK(first_rate > 0 && f.yaw_jet > 0);
  steps(&f, (GameInput){.turn=1}, 18);
  CHECK(f.yaw_rate > first_rate && f.yaw_jet == 0);
  float heading = f.heading;
  steps(&f, (GameInput){0}, 1);
  CHECK(f.yaw_rate > 0 && f.yaw_jet < 0 && f.heading > heading);
  steps(&f, (GameInput){0}, 15);
  CHECK(f.yaw_rate == 0 && f.heading - heading < 0.18f);
  heading = f.heading;
  steps(&f, (GameInput){0}, 30);
  CHECK(f.heading == heading);

  // A short burn builds force, tails off and leaves a long, gentle coast.
  f.heading = 0;
  steps(&f, (GameInput){.thrust=1}, 1);
  float first_thrust = f.thrust;
  CHECK(first_thrust > 0 && first_thrust < 0.5f);
  steps(&f, (GameInput){.thrust=1}, 24);
  float thrust = f.thrust, speed = f.ship.vx;
  CHECK(thrust > 0.9f && speed > 0);
  steps(&f, (GameInput){0}, 1);
  CHECK(f.thrust > 0 && f.thrust < thrust && f.ship.vx > speed);
  steps(&f, (GameInput){0}, 25);
  speed = f.ship.vx;
  steps(&f, (GameInput){0}, 120);
  CHECK(f.ship.vx > 0.8f * speed && f.ship.vx < speed);

  // S overrides W, braking along the drift, not the nose. A final small
  // impulse should stop the ship completely rather than make it oscillate.
  f.ship.vx = 3;
  f.ship.vy = 4;
  steps(&f, (GameInput){.brake=1, .thrust=1}, 1);
  CHECK(f.thrust == 0 && f.brake_forward > 0 && f.brake_right < 0);
  CHECK(fabsf(f.ship.vx * 4 - f.ship.vy * 3) < 0.001f);
  steps(&f, (GameInput){.brake=1}, 24);
  CHECK(f.ship.vx == 0 && f.ship.vy == 0);
  CHECK(f.brake_forward == 0 && f.brake_right == 0);

  // A one-second burn in a clear lane should leave 300 ms to react,
  // then enough room to brake without bouncing off the upper wall.
  flight_start(&f, 42, 1);
  f.rock_count = 0;
  steps(&f, (GameInput){.thrust=1}, 120);
  steps(&f, (GameInput){0}, 36);
  CHECK(f.ship.vy > 0);
  for (int i = 0; i < 60 && f.ship.vy > 0; i++)
    steps(&f, (GameInput){.brake=1}, 1);
  CHECK(f.ship.vy == 0 && f.ship.y < FIELD_Y - f.ship.radius);
  return 0;
}

int main(void) {
  if (check_math() || check_boundaries() || check_input() || check_controls() || check_sectors() ||
      check_extraction() || check_fractures() || check_upgrades() || check_scavenger())
    return 1;
  Flight f;
  flight_start(&f, 0, 1);
  steps(&f, (GameInput){0}, 120);
  CHECK(f.phase == READY && f.hull == HULL && f.cargo == 0);

  // The starting shot has a clear path to the first rock. Keep flying
  // straight to pick up the exposed core without taking damage.
  steps(&f, (GameInput){.thrust=1, .fire=1}, 120);
  CHECK(f.phase == FLYING && f.hull == HULL && f.cargo == 1);
  CHECK(f.ship.y > 0 && fabsf(f.ship.x) < 0.001f);
  float speed = f.ship.vy;
  steps(&f, (GameInput){.brake=1}, 30);
  CHECK(f.ship.vy < speed * 0.4f);
  steps(&f, (GameInput){.turn=1}, 20);
  CHECK(f.heading > 2 && f.bank > 0);
  steps(&f, (GameInput){.focus_lost=1}, 1);
  float y = f.ship.y;
  steps(&f, (GameInput){.thrust=1}, 100);
  CHECK(f.phase == PAUSED && f.ship.y == y);
  steps(&f, (GameInput){.pause=1}, 1);
  CHECK(f.phase == FLYING);

  steps(&f, (GameInput){.restart=1}, 1);
  CHECK(f.phase == READY && !f.cargo);
  steps(&f, (GameInput){.thrust=1}, 120);
  CHECK(f.hull == HULL - 1 && f.shield > 0);
  f.shield = 0;
  f.hull = 1;
  f.rocks[0].body.x = f.ship.x;
  f.rocks[0].body.y = f.ship.y;
  steps(&f, (GameInput){0}, 1);
  CHECK(f.phase == LOST && f.hull == 0);

  flight_start(&f, 0, 1);
  f.cargo = QUOTA - 1;
  steps(&f, (GameInput){.thrust=1, .fire=1}, 120);
  CHECK(f.phase == RECOVERED && f.cargo == QUOTA);

  Body2D a = {0,0,1,0,1}, b = {1,0,-1,0,1};
  CHECK(physics_contact(&a, &b));
  CHECK(a.vx < 0 && b.vx > 0 && b.x-a.x >= 2);
  CHECK(!physics_contact(&a, &b));
  physics_move(&a, 2, 2, 2);
  CHECK(a.x == -1 && a.vx > 0);
  Body2D corner = {0,0,2,2,1};
  CHECK(physics_move(&corner, 1, 2, 2) == (WALL_TOP | WALL_RIGHT));

  // Correct penetration on either side without bouncing an inward or resting body.
  for (int side = -1; side <= 1; side += 2) {
    Body2D inward = {.x=side*1.6f, .vx=-side, .radius=0.5f};
    CHECK(physics_move(&inward, 1.0f / GAME_HZ, 2, 2) == 0);
    CHECK(inward.x == side*1.5f && inward.vx == -side);
    Body2D resting = {.y=side*1.6f, .radius=0.5f};
    CHECK(physics_move(&resting, 1.0f / GAME_HZ, 2, 2) == 0);
    CHECK(resting.y == side*1.5f && resting.vy == 0);
  }

  // At a corner only the outward component reflects and reports a wall.
  Body2D mixed = {-1.6f,1.6f,-1,-1,0.5f};
  CHECK(physics_move(&mixed, 1.0f / GAME_HZ, 2, 2) == WALL_LEFT);
  CHECK(mixed.x == -1.5f && mixed.y == 1.5f && mixed.vx == 0.85f && mixed.vy == -1);
  mixed = (Body2D){1.6f,1.6f,-1,1,0.5f};
  CHECK(physics_move(&mixed, 1.0f / GAME_HZ, 2, 2) == WALL_TOP);
  CHECK(mixed.x == 1.5f && mixed.y == 1.5f && mixed.vx == -1 && mixed.vy == -0.85f);

  // A contact under shield is still a collision, but not a hull loss.
  flight_start(&f, 0, 1);
  f.shield = 1;
  f.rocks[0].body = f.ship;
  FlightEvents events = flight_update(&f, &(GameInput){.thrust=1}, 1.0f / GAME_HZ);
  CHECK(events.collisions == 1 && !events.damage && f.hull == HULL);
  return 0;
}
