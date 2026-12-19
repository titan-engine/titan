#include "games/drift/flight.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "audio:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

// Render offline. No sound device, display or wall clock required.
enum { FRAMES = 512 };
static float samples[FRAMES * AUDIO_CHANNELS];

static float energy(AudioMixer *m) {
  audio_mix(m, samples, FRAMES);
  float total = 0;
  for (int i = 0; i < FRAMES * AUDIO_CHANNELS; i++) {
    if (!isfinite(samples[i]) || fabsf(samples[i]) > 1)
      return -1;
    total += samples[i] * samples[i];
  }
  return total;
}

static void start_playback(AudioMixer *m) {
  audio_reset(m);
  audio_drone(m, 100, 0.2f, 0.5f);
  // Fill the pool so even a silent or delayed replacement would be audible.
  for (int i = 0; i < 24; i++)
    audio_play(m, &(AudioTone){640 + i, 200, 1, .gain=0.02f});
  audio_mix(m, samples, FRAMES);
}

static int rejected_commands(AudioMixer *m) {
  audio_reset(m);
  audio_drone(m, NAN, 0.2f, 0);
  CHECK(energy(m) == 0);
  audio_drone(m, 100, 0.2f, 0);
  CHECK(energy(m) > 0); // recover without resetting the mixer

  float expected[FRAMES * AUDIO_CHANNELS];
  start_playback(m);
  audio_mix(m, expected, FRAMES);
  start_playback(m);
  const float invalid[] = {NAN, INFINITY, -INFINITY, -2, FLT_MAX};
  for (size_t i = 0; i < sizeof(invalid)/sizeof(invalid[0]); i++) {
    float x = invalid[i];
    audio_drone(m, x, 1, 0);
    audio_drone(m, 440, x, 0);
    audio_drone(m, 440, 1, x);
    audio_play(m, &(AudioTone){x, 200, 1, .gain=1});
    audio_play(m, &(AudioTone){440, x, 1, .gain=1});
    audio_play(m, &(AudioTone){440, 200, x, .gain=1});
    audio_play(m, &(AudioTone){440, 200, 1, .gain=x});
    audio_play(m, &(AudioTone){440, 200, 1, .gain=1, .noise=x});
    audio_play(m, &(AudioTone){440, 200, 1, .gain=1, .pan=x});
    audio_play(m, &(AudioTone){440, 200, 1, .gain=1, .delay=x});
  }
  audio_play(m, &(AudioTone){440, 200, 0, .gain=1});
  audio_play(m, &(AudioTone){440, 200, 0.5f/AUDIO_RATE, .gain=1});
  CHECK(energy(m) > 0);
  CHECK(!memcmp(samples, expected, sizeof(samples)));
  return 0;
}

static int music_bank(AudioMixer *m) {
  // Saturate music, then release it. Neither the effect pool nor the
  // sustained warning nor the effects' noise sequence should change.
  float expected[FRAMES * AUDIO_CHANNELS];
  for (int pass = 0; pass < 2; pass++) {
    start_playback(m);
    audio_play(m, &(AudioTone){200, 80, 1, .gain=0.25f, .noise=1});
    if (pass) {
      for (int i = 0; i < 32; i++)
        audio_play_music(m, &(AudioTone){200, 200, 1, .gain=0.01f, .noise=0.5f});
      audio_play_music(m, &(AudioTone){800, 800, 1, .gain=1, .delay=0.03f});
    }
    CHECK(energy(m) > 0);
    audio_stop_music(m);
    CHECK(energy(m) > 0);
    audio_mix(m, pass ? samples : expected, FRAMES);
  }
  CHECK(!memcmp(samples, expected, sizeof(samples)));
  audio_reset(m);
  audio_play_music(m, &(AudioTone){440, 440, 1, .gain=0.1f});
  audio_stop_music(m); // Cancelled during catch-up, before the next refill.
  CHECK(energy(m) == 0);
  audio_play_music(m, &(AudioTone){440, 440, 1, .gain=0.1f});
  CHECK(energy(m) > 0);
  audio_reset(m);
  CHECK(energy(m) == 0);
  return 0;
}

int main(void) {
  const TitanAllocator allocator = {malloc, free};
  AudioMixer *m = audio_create(&allocator);
  CHECK(m && energy(m) == 0);
  AudioTone tone = {640, 200, 0.02f, 0.5f, 0, -1, 0.015f};
  audio_play(m, &tone);
  tone.gain = 0; // the mixer must have copied the description
  CHECK(energy(m) == 0);
  CHECK(energy(m) > 0);
  for (int i = 1; i < FRAMES * AUDIO_CHANNELS; i += 2)
    CHECK(samples[i] == 0);
  CHECK(energy(m) > 0);
  CHECK(energy(m) > 0);
  CHECK(energy(m) == 0);

  // Rendering across an arbitrary queue boundary must not reset phase or noise.
  float split[FRAMES * AUDIO_CHANNELS];
  audio_reset(m);
  audio_drone(m, 100, 0.2f, 0.5f);
  CHECK(energy(m) > 0);
  audio_reset(m);
  audio_drone(m, 100, 0.2f, 0.5f);
  audio_mix(m, split, 123);
  audio_mix(m, split + 123 * AUDIO_CHANNELS, FRAMES - 123);
  CHECK(!memcmp(samples, split, sizeof(samples)));

  CHECK(rejected_commands(m) == 0);
  CHECK(music_bank(m) == 0);

  Flight f;
  flight_start(&f, 0, 1);
  int starts = 0, shots = 0, hits = 0, destroyed = 0, pickups = 0;
  for (int tick = 0; tick < 120; tick++) {
    GameInput input = {.fire = 1, .thrust = 1};
    FlightEvents events = flight_update(&f, &input, 1.0f/120);
    starts += events.ignited;
    shots += events.fired;
    hits += !!events.hits;
    destroyed += !!events.destroyed;
    pickups += !!events.pickups;
    audio_reset(m);
    flight_sound(m, &f, events);
    CHECK(energy(m) > 0);
  }
  CHECK(starts == 1 && shots > 1 && shots < 10 && hits == 2 && destroyed == 1 && pickups == 1);
  // Holding thrust must not retrigger ignition. A fresh burn after coasting should.
  for (int i = 0; i < 30; i++)
    flight_update(&f, &(GameInput){0}, 1.0f/120);
  FlightEvents burn = flight_update(&f, &(GameInput){.thrust=1}, 1.0f/120);
  CHECK(burn.ignited);
  audio_reset(m);
  flight_sound(m, &f, burn);
  CHECK(energy(m) > 0);
  audio_reset(m);
  f.thrust = 0;
  f.yaw_jet = 1;
  flight_sound(m, &f, (FlightEvents){0});
  CHECK(energy(m) > 0);

  Game *game = game_create(&allocator, 42);
  CHECK(game);
  const float dt = 1.0f/GAME_HZ;
  TitanInput restart = {.symbols = {TK_R}, .symbol_count = 1};
  game_update_live(game, &restart, dt, m, NULL);
  CHECK(energy(m) == 0);

  // Recording and audio consume the same shot. Replay without a mixer must
  // produce the same events and telemetry, not a second simulation step.
  GameTrace trace = {.file = tmpfile(), .tick = 1};
  CHECK(trace.file);
  TitanInput fire = {0};
  fire.keys[TK_SPACE].pressed = 1;
  game_update_live(game, &fire, dt, m, &trace);
  CHECK(energy(m) > 0 && trace.tick == 1);
  TitanInput pause = {.symbols = {TK_P}, .symbol_count = 1};
  game_update_live(game, &pause, dt, m, NULL);
  CHECK(energy(m) == 0);
  game_update_live(game, &restart, dt, NULL, NULL);
  CHECK(!game_replay_step(game, "0 1 0 1 0 0 0 0 0 5", dt, &trace));
  CHECK(game_replay_step(game, "0 0 0 1 0 0 0 0 0 0", dt, &trace));
  rewind(trace.file);
  char live[4096], replay[4096];
  CHECK(fgets(live, sizeof(live), trace.file) && fgets(replay, sizeof(replay), trace.file));
  CHECK(strstr(live, "\"kind\":\"fire\"") && !strcmp(live, replay));
  fclose(trace.file);
  game_destroy(game, &allocator);
  audio_destroy(m, &allocator);
  return 0;
}
