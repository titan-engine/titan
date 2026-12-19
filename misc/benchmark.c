// Native worker for python3 -m misc.benchmark. Bump the workload version
// when changing the scripts, initial conditions or measurement boundaries.
#define _POSIX_C_SOURCE 200809L
#include "games/drift/flight.h"
#include "games/dungeon/room.h"

#include <inttypes.h>
#include <stdlib.h>
#include <time.h>

#if defined(__TINYC__)
#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)
#define COMPILER "TinyCC " STRINGIFY(__TINYC__)
#elif defined(__clang__)
#define COMPILER __VERSION__
#else
#define COMPILER "GCC " __VERSION__
#endif

enum {
  WORKLOAD = 1, SEED = 86, SECTOR = 1, STEPS = 4 * GAME_HZ,
  EPISODES = 256, WARMUP = 2, TRIALS = 9
};
_Static_assert(GAME_HZ == ROOM_HZ, "one room step per engine tick");

static GameInput pilot[STEPS];
static RoomInput fighter[STEPS];

static void prepare(void) {
  for (int i = 0; i < STEPS; i++) {
    // Break the rich rock ahead, collect its core, turn, brake and accelerate again.
    pilot[i] = (GameInput){
      .fire = 1, .thrust = i < 240 || i >= 300, .brake = i >= 240 && i < 270,
      .turn = i >= 120 && i < 200 ? 1 : i >= 300 && i < 420 ? -1 : 0,
    };
    // Strafe around the east pillar under sentry fire, shooting into the pack.
    fighter[i] = (RoomInput){
      .fire = 1, .move = i < 120 ? v2(1, 0) : i < 240 ? v2(0, 1) : v2(-1, 0),
      .aim = i < 120 ? v2(2, 1) : i < 240 ? v2(-1, 1) : i < 360 ? v2(-1, 0) : v2(1, 1),
    };
  }
}

static uint64_t now_ns(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
    perror("clock_gettime");
    exit(1);
  }
  return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void samples(const uint64_t ns[TRIALS]) {
  putchar('[');
  for (int i = 0; i < TRIALS; i++)
    printf("%s%" PRIu64, i ? "," : "", ns[i]);
  putchar(']');
}

int main(void) {
  prepare();
  uint64_t drift[TRIALS], dungeon[TRIALS];
  Flight f;
  Room r;
  int enemy_hp = 0, kills = 0;
  for (int trial = -WARMUP; trial < TRIALS; trial++) {
    uint64_t flight_ns = 0, room_ns = 0;
    for (int episode = 0; episode < EPISODES; episode++) {
      flight_start(&f, SEED, SECTOR);
      uint64_t start = now_ns();
      for (int i = 0; i < STEPS; i++)
        flight_update(&f, &pilot[i], 1.0f / GAME_HZ);
      flight_ns += now_ns() - start;

      room_start(&r);
      start = now_ns();
      for (int i = 0; i < STEPS; i++)
        room_step(&r, &fighter[i]);
      room_ns += now_ns() - start;

      // Don't report a speedup for an idle, prematurely ended or empty fight.
      enemy_hp = kills = 0;
      for (int i = 0; i < ROOM_ENEMIES; i++) {
        enemy_hp += r.enemies[i].hp;
        kills += r.enemies[i].hp == 0;
      }
      if (f.phase != FLYING || !f.cargo || r.phase != ROOM_FIGHT || r.tick != STEPS || !kills) {
        fprintf(stderr, "Benchmark scripts no longer exercise active flight, salvage and combat\n");
        return 1;
      }
    }
    if (trial >= 0) {
      drift[trial] = flight_ns;
      dungeon[trial] = room_ns;
    }
  }

  // All output, including the final state summaries, follows the last timer.
  printf("{\"workload\":%d,\"hz\":%d,\"steps_per_episode\":%d,\"episodes_per_trial\":%d,"
         "\"warmup\":%d,\"trials\":%d,\"profile\":\"%s\",\"compiler\":\"%s\","
         "\"drift\":{\"seed\":%d,\"sector\":%d,\"cargo\":%d,\"hull\":%d,\"rock_slots\":%d},"
         "\"dungeon\":{\"hp\":%d,\"enemy_hp\":%d,\"kills\":%d},\"elapsed_ns\":{\"drift\":",
         WORKLOAD, GAME_HZ, STEPS, EPISODES, WARMUP, TRIALS, BENCH_PROFILE, COMPILER,
         SEED, SECTOR, f.cargo, f.hull, f.rock_count, r.hp, enemy_hp, kills);
  samples(drift);
  printf(",\"dungeon\":");
  samples(dungeon);
  puts("}}");
  return 0;
}
