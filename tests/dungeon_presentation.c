// Offline: link with games/dungeon/{room,sound}.c, src/audio/audio.c and -lm.
#include "games/dungeon/presentation.h"
#include "src/viewport.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "dungeon presentation:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static int viewport(void) {
  float w = DUNGEON_VIEW_WIDTH, h = DUNGEON_VIEW_HEIGHT;
  CHECK(viewport_scale(1920, 900, w, h) == 50);
  CHECK(viewport_scale(700, 900, w, h) == 25);
  CHECK(viewport_scale(1280, 800, 32, 20) == 40);

  // Extra space goes on the unconstrained axis, not into stretching the scene.
  Vec2 half = viewport_half_extents(1920, 900, w, h);
  CHECK(half.x == 19.2f && half.y == 9);
  half = viewport_half_extents(700, 900, w, h);
  CHECK(half.x == 14 && half.y == 18);
  half = viewport_half_extents(1280, 800, 32, 20);
  CHECK(half.x == 16 && half.y == 10);

  Vec2 p = viewport_world(1920, 900, w, h, v2(360, 100));
  CHECK(p.x == -ROOM_X && p.y == ROOM_Y);
  p = viewport_world(700, 900, w, h, v2(350, 575));
  CHECK(p.x == 0 && p.y == -5);
  p = viewport_world(701, 501, w, h, v2(350.5f, 250.5f));
  CHECK(p.x == 0 && p.y == 0);

  // Project an aim point back to its pixel on an odd-sized drawable and at 2x DPI.
  Vec2 aim = viewport_world(701, 501, w, h, v2(123, 345));
  for (int dpi = 1; dpi <= 2; dpi++) {
    int width = 701*dpi, height = 501*dpi;
    half = viewport_half_extents(width, height, w, h);
    Vec2 pixel = v2(123*dpi, 345*dpi);
    p = viewport_world(width, height, w, h, pixel);
    CHECK(p.x == aim.x && p.y == aim.y);
    CHECK(fabsf((1 + p.x/half.x)*width*0.5f - pixel.x) < 0.001f);
    CHECK(fabsf((1 - p.y/half.y)*height*0.5f - pixel.y) < 0.001f);
  }

  CHECK(!viewport_scale(-1, 900, w, h) && !viewport_scale(700, 900, w, 0));
  half = viewport_half_extents(0, 900, w, h);
  CHECK(half.x == 0 && half.y == 0);
  p = viewport_world(700, 0, w, h, v2(1, 2));
  CHECK(p.x == 0 && p.y == 0);
  return 0;
}

enum { FRAMES = AUDIO_RATE / ROOM_HZ };

static Vec2 energy(AudioMixer *audio) {
  float samples[FRAMES * AUDIO_CHANNELS];
  audio_mix(audio, samples, FRAMES);
  Vec2 sum = {0};
  for (int i = 0; i < FRAMES; i++) {
    sum.x += samples[2*i] * samples[2*i];
    sum.y += samples[2*i+1] * samples[2*i+1];
  }
  return sum;
}

// Mix the full phrase at each threat level without any sound effects.
static int score(AudioMixer *audio) {
  Room room;
  room_start(&room);
  float last = 0;
  for (int level = 0; level < 3; level++) {
    audio_reset(audio);
    room.cooldown = level == 1;
    room.shots[0] = (RoomShot){.life=level == 2, .hostile=1, .pos=room.player};
    float total = 0;
    for (room.tick = 1; room.tick <= 8 * 8 * 36; room.tick++) {
      dungeon_music(audio, &room, (RoomEvents){0});
      Vec2 e = energy(audio);
      CHECK(isfinite(e.x + e.y));
      total += e.x + e.y;
    }
    CHECK(total > last);
    last = total;
  }

  // End states can freeze on a downbeat. Neither the delayed echo nor a
  // repeated call at that tick should resurrect the backing track.
  const struct { enum RoomPhase phase; RoomEvents events; } exits[] = {
    {ROOM_CLEAR, {.opened=1}}, {ROOM_WON, {.won=1}}, {ROOM_LOST, {.lost=1}},
  };
  for (int i = 0; i < 3; i++) {
    audio_reset(audio);
    room.tick = 1;
    room.phase = ROOM_FIGHT;
    dungeon_music(audio, &room, (RoomEvents){0});
    CHECK(energy(audio).x > 0);
    room.phase = exits[i].phase;
    dungeon_music(audio, &room, exits[i].events);
    energy(audio);
    energy(audio);
    for (int t = 0; t < ROOM_HZ; t++) {
      dungeon_music(audio, &room, (RoomEvents){0});
      CHECK(v2_len_sq(energy(audio)) == 0);
    }
  }
  return 0;
}

int main(void) {
  CHECK(!viewport());
  const TitanAllocator allocator = {malloc, free};
  AudioMixer *audio = audio_create(&allocator);
  CHECK(audio);
  Room room;
  room_start(&room);
  dungeon_sound(audio, &room, (RoomEvents){0});
  CHECK(v2_len_sq(energy(audio)) == 0);
  const RoomEvents cues[] = {
    {.fired=1}, {.hurt=1}, {.opened=1}, {.won=1}, {.lost=1},
    {.hits=1u}, {.kills=1u}, {.volleys=1u << 5},
  };
  for (size_t i = 0; i < sizeof(cues)/sizeof(*cues); i++) {
    audio_reset(audio);
    dungeon_sound(audio, &room, cues[i]);
    Vec2 e = energy(audio);
    CHECK(e.x > 0 && e.y > 0 && isfinite(e.x+e.y));
    if (cues[i].hits) CHECK(e.x > e.y);
    if (cues[i].volleys) CHECK(e.y > e.x);
  }

  // A killed sentry's charge should fade without waiting for a volley.
  audio_reset(audio);
  room.enemies[4].cooldown = 1;
  dungeon_sound(audio, &room, (RoomEvents){0});
  CHECK(energy(audio).x > 0);
  room.enemies[4].hp = 0;
  dungeon_sound(audio, &room, (RoomEvents){0});
  for (int i = 0; i < 20; i++)
    energy(audio);
  CHECK(energy(audio).x < 1e-10f);
  CHECK(!score(audio));
  audio_destroy(audio, &allocator);
  return 0;
}
