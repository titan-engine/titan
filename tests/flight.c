#define _POSIX_C_SOURCE 200809L
#include "games/drift/flight.h"
#include "src/engine/input_state.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
      f.cargo = QUOTA;
      f.ship.x = DOCK_X;
      f.ship.y = 0;
      steps(&f, (GameInput){.fire=1}, 1);
      CHECK(f.phase == RECOVERED);
      CHECK(f.stats.ticks == (unsigned)sector && f.stats.shots == f.stats.ticks);
      CHECK(f.stats.secured == (unsigned)sector*QUOTA);
      CHECK(f.stats.available == initial.stats.available);
      steps(&f, (GameInput){.advance=1}, 1);
      if (sector < SECTORS)
        CHECK(f.rock_count == initial.rock_count + 1);
    }
    CHECK(f.phase == RECOVERED && f.sector == SECTORS);
    CHECK(flight_score(&f) == SECTORS*QUOTA*CORE_POINTS);
    CHECK(f.stats.available == (unsigned)(f.rock_count*SECTORS - SECTORS*(SECTORS-1)/2));
    steps(&f, (GameInput){.new_run=1}, 1);
    CHECK(!f.stats.shots && !f.stats.ticks && !f.stats.secured && f.stats.available == (unsigned)f.rock_count);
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

static int check_stats(void) {
  Flight f;
  flight_start(&f, 42, 1);
  unsigned available = f.rock_count;
  steps(&f, (GameInput){0}, 120);
  CHECK(!f.stats.ticks && !flight_result(&f).accuracy);
  steps(&f, (GameInput){.fire=1}, 2);
  steps(&f, (GameInput){.focus_lost=1}, 1);
  steps(&f, (GameInput){.fire=1}, 120);
  CHECK(f.stats.ticks == 2 && f.stats.shots == 1);
  steps(&f, (GameInput){.pause=1}, 1);
  CHECK(f.stats.ticks == 3);

  // Two hits in one slot, including the killing shot. Fragments can also
  // be hit, but spawning them must not inflate the salvage denominator.
  f.rocks[0] = (Rock){.body={0,4,0,0,1.4f}, .hp=2, .kind=LARGE};
  f.shots[0] = f.shots[1] = (Particle){.y=4, .life=1};
  f.stats.shots = 3;
  steps(&f, (GameInput){0}, 1);
  CHECK(f.stats.hits == 2 && flight_result(&f).accuracy == 667);
  CHECK(f.stats.available == available && f.rock_count == (int)available+2);
  Rock *piece = &f.rocks[f.rock_count-1];
  f.shots[2] = (Particle){.x=piece->body.x, .y=piece->body.y, .life=1};
  steps(&f, (GameInput){0}, 1);
  CHECK(piece->hp < 0 && f.stats.hits == 3);
  f.ship.x = DOCK_X;
  f.ship.y = 0;
  f.cargo = QUOTA;
  steps(&f, (GameInput){0}, 200);
  RunResult r = flight_result(&f);
  CHECK(r.ticks == 6 && r.accuracy == 1000 && r.salvage == 750 && r.score == 600);
  steps(&f, (GameInput){.upgrade=TRACTOR, .advance=1}, 1);
  CHECK(!flight_result(&f).score && f.stats.ticks == 6 && f.stats.secured == QUOTA);
  available += f.rock_count;
  f.hull = 1;
  f.rocks[0].body = f.ship;
  f.cargo = QUOTA;
  steps(&f, (GameInput){.turn=1}, 60);
  CHECK(f.phase == LOST && f.stats.ticks == 7 && f.stats.damage == 1);
  CHECK(f.stats.secured == QUOTA && f.stats.available == available);
  for (int i = 0; i < 2; i++) {
    steps(&f, (GameInput){.restart=1}, 1);
    CHECK(f.stats.ticks == 6 && !f.stats.damage && f.stats.hits == 3 && f.stats.shots == 3);
    CHECK(f.stats.secured == QUOTA && f.stats.available == available);
    f.ship.x = DOCK_X;
    f.ship.y = 0;
    f.cargo = QUOTA;
    steps(&f, (GameInput){.fire=1}, 1);
    CHECK(f.phase == RECOVERED && f.stats.secured == 2*QUOTA && f.stats.shots == 4);
  }
  return 0;
}

static int check_records(void) {
  char root[] = "/tmp/titan-drift-XXXXXX";
  CHECK(mkdtemp(root) && !setenv("HOME", root, 1) && !setenv("XDG_STATE_HOME", root, 1));
  char dir[128], path[160];
  snprintf(dir, sizeof(dir), "%s/titan", root);
  snprintf(path, sizeof(path), "%s/drift-v1.txt", dir);
  Flight f;
  flight_start(&f, 42, SECTORS);
  f.stats = (RunStats){.ticks=1200, .shots=100, .hits=65, .damage=3, .secured=30, .available=50};
  f.phase = LOST;
  Records records = {0};
  flight_records(&records, &f);
  CHECK(!records.best.ticks && access(dir, F_OK) != 0);
  f.phase = RECOVERED;
  f.previous_score = 3000;
  flight_records(&records, &f);
  CHECK(!records.unsaved && records.improved && records.best.score == 3000);
  struct stat st;
  CHECK(!stat(path, &st) && !(st.st_mode & 077));

  // A fresh instance must merge only strictly better columns with disk.
  records = (Records){0};
  f.stats.ticks++;
  f.stats.hits++;
  f.stats.damage--;
  f.stats.secured--;
  flight_records(&records, &f);
  CHECK(!records.unsaved && records.improved == (BEST_ACCURACY | BEST_DAMAGE));
  CHECK(records.best.accuracy == 660 && records.best.damage == 2);
  CHECK(records.best.salvage == 600 && records.best.ticks == 1200 && records.best.score == 3000);
  f.stats.ticks = 1199;
  f.stats.secured = 31;
  f.previous_score++;
  flight_records(&records, &f);
  CHECK(records.improved == (BEST_TIME | BEST_SALVAGE | BEST_SCORE));
  records = (Records){0};
  f.phase = LOST;
  f.stats.ticks = 1;
  flight_records(&records, &f);
  CHECK(!records.improved && records.best.ticks == 1199 && records.best.score == 3001);

  // Malformed data and non-regular files are left untouched.
  FILE *bad = fopen(path, "w");
  CHECK(bad && fputs("900 0 1 800 9999\ntrailing", bad) >= 0 && !fclose(bad));
  records = (Records){0};
  f.phase = RECOVERED;
  flight_records(&records, &f);
  CHECK(records.unsaved && records.best.score == 3001);
  CHECK(!stat(path, &st) && st.st_size == (off_t)strlen("900 0 1 800 9999\ntrailing"));
  CHECK(!unlink(path) && !mkdir(path, 0700));
  flight_records(&records, &f);
  CHECK(records.unsaved && !rmdir(path) && !rmdir(dir) && !rmdir(root));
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
      check_extraction() || check_fractures() || check_upgrades() || check_stats() || check_records())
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
  CHECK(events.collisions == 1 && !events.damage && f.hull == HULL && !f.stats.damage);
  return 0;
}
