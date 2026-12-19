#include "games/dungeon/game.h"
#include "src/engine/input_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "dungeon_game:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

// Let the Python round-trip test capture the actual live adapter's rows.
static GameTrace trace;

static void step(Game *game, TitanInput *input, AudioMixer *audio) {
  trace.tick++;
  game_update_live(game, input, 1.f / GAME_HZ, audio, &trace);
  input_consumed(input);
}

static void tap(TitanInput *input, enum TitanKey key) {
  input_key(input, key, key, 1);
  input_key(input, key, key, 0);
}

static int audible(AudioMixer *audio) {
  float samples[512 * AUDIO_CHANNELS];
  audio_mix(audio, samples, 512);
  for (int i = 0; i < 512 * AUDIO_CHANNELS; i++)
    if (samples[i] != 0)
      return 1;
  return 0;
}

// Use only live input from spawn, including held movement and fire at the fork.
static int play_path(Game *game, enum Route path) {
  TitanInput input = {0};
  Room *r = &game->room;
  int hp = 0;
  for (int tick = 0; tick < 30 * ROOM_HZ; tick++) {
    if (game->route == ROUTE_FORK) {
      CHECK(!hp && r->phase == ROOM_WON);
      hp = r->hp;
      tap(&input, TK_P);
      step(game, &input, NULL);
      tap(&input, TK_2);
      step(game, &input, NULL);
      CHECK(game->paused && game->route == ROUTE_FORK);
      tap(&input, TK_ESCAPE);
      step(game, &input, NULL);
      step(game, &input, NULL);
      CHECK(!game->paused && game->route == ROUTE_FORK);
      tap(&input, path == ROUTE_SPRING ? TK_1 : TK_KP_2);
      step(game, &input, NULL);
      CHECK(game->route == path && r->phase == ROOM_FIGHT && !r->tick);
      CHECK(r->hp == (path == ROUTE_SPRING ? ROOM_HEALTH : hp));
      input_key(&input, TK_W, TK_W, 0);
      step(game, &input, NULL);
      CHECK(!r->cooldown && !r->shots[0].life);
      input_button(&input.mouse[MOUSE_LEFT], 0);
      continue;
    }
    if (r->phase == ROOM_WON)
      break;
    CHECK(r->phase != ROOM_LOST);
    int north = r->phase == ROOM_CLEAR;
    for (int j = 0; j < ROOM_ENEMIES; j++) {
      const RoomEnemy *enemy = &r->enemies[j];
      if (!enemy->hp)
        continue;
      input_pointer(&input, 700 + (int)(50*enemy->pos.x), 450 - (int)(50*enemy->pos.y),
                    1400, 900, 1400, 900, 1);
      north = enemy->kind == ROOM_SENTRY && r->player.y < 4;
      break;
    }
    input_button(&input.mouse[MOUSE_LEFT], 1);
    input_key(&input, TK_W, TK_W, north);
    step(game, &input, NULL);
  }
  CHECK(hp && game->route == path && r->phase == ROOM_WON);
  step(game, &input, NULL);
  CHECK(game->route == path && r->phase == ROOM_WON);
  tap(&input, TK_R);
  step(game, &input, NULL);
  CHECK(game->route == ROUTE_VAULT && !r->tick && r->hp == ROOM_HEALTH);
  return 0;
}

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--record"))
    trace.file = stdout;
  const TitanAllocator allocator = {malloc, free};
  AudioMixer *audio = audio_create(&allocator);
  Game *game = game_create(&allocator, 42);
  CHECK(game && audio && !game->paused && !game->room.tick);
  uint32_t seed = 42;
  CHECK(game_trace_format(game, &seed) == 1009 && !seed);
  if (argc == 2 && (!strcmp(argv[1], "--spring") || !strcmp(argv[1], "--treasure"))) {
    trace.file = stdout;
    CHECK(!play_path(game, !strcmp(argv[1], "--spring") ? ROUTE_SPRING : ROUTE_TREASURE));
    game_destroy(game, &allocator);
    audio_destroy(audio, &allocator);
    return 0;
  }
  CHECK(!game_replay_step(game, "", 1.f / GAME_HZ, NULL));
  CHECK(!game_replay_step(game, "D9 1 1 1 1 0 0 0 0 NaN", 1.f / GAME_HZ, &trace));
  CHECK(!game_replay_step(game, "D9 1 1 1 1 0 0 3 0 0", 1.f / GAME_HZ, &trace));
  CHECK(!game->paused && !game->room.tick && !trace.tick);
  Room *r = &game->room;
  Vec2 spawn = r->player;
  TitanInput input = {0};
  TitanButton *left = &input.mouse[MOUSE_LEFT];
  // 2x drawable, 50 pixels per unit. (4,-5) lies due east of the player,
  // not of the world origin. Move northwest while tapping between ticks.
  input_pointer(&input, 550, 350, 900, 450, 1800, 900, 1);
  input_key(&input, TK_W, TK_Z, 1);
  input_key(&input, TK_A, TK_Q, 1);
  input_button(left, 1);
  input_button(left, 0);
  step(game, &input, audio);
  CHECK(r->tick == 1 && r->player.x < spawn.x && r->player.y > spawn.y);
  CHECK(r->shots[0].life && r->shots[0].velocity.x > 0 && fabsf(r->shots[0].velocity.y) < 0.001f);
  CHECK(audible(audio));
  input_key(&input, TK_W, TK_NONE, 0);
  input_key(&input, TK_A, TK_NONE, 0);
  for (int i = 0; i < ROOM_FIRE_TICKS; i++)
    step(game, &input, NULL);
  CHECK(!r->cooldown); // No tap repeated during catch-up.

  input_pointer(&input, 700, 300, 1400, 1200, 1400, 1200, 1);
  input_button(left, 1);
  step(game, &input, audio);
  CHECK(r->aim.y > 0.99f && r->cooldown == ROOM_FIRE_TICKS);
  for (int i = 0; i < ROOM_FIRE_TICKS; i++)
    step(game, &input, audio);
  CHECK(r->cooldown == ROOM_FIRE_TICKS && audible(audio));

  unsigned tick = r->tick;
  input_focus_lost(&input);
  tap(&input, TK_P);
  tap(&input, TK_R); // Focus loss wins over both shortcuts.
  input_button(left, 1); // Refocus click must not shoot, even after resume.
  step(game, &input, audio);
  CHECK(game->paused && r->tick == tick && !audible(audio));
  step(game, &input, audio);
  tap(&input, TK_ESCAPE);
  step(game, &input, audio);
  CHECK(!game->paused && r->tick == tick);
  for (int i = 0; i < ROOM_FIRE_TICKS; i++)
    step(game, &input, audio);
  CHECK(!r->cooldown && !audible(audio));
  input_button(left, 0);
  input_button(left, 1);
  step(game, &input, audio);
  CHECK(r->cooldown && audible(audio));
  tap(&input, TK_R);
  step(game, &input, audio);
  CHECK(!r->tick && !audible(audio));
  step(game, &input, audio);
  CHECK(r->tick == 1 && !r->cooldown);

  tap(&input, TK_P);
  step(game, &input, audio);
  CHECK(game->paused && !audible(audio));
  tap(&input, TK_R);
  step(game, &input, audio);
  CHECK(!game->paused && !r->tick && r->hp == ROOM_HEALTH && !r->shots[0].life);
  input_key(&input, TK_S, TK_S, 1);
  input_key(&input, TK_D, TK_D, 1);
  step(game, &input, NULL);
  CHECK(r->tick == 1 && !r->cooldown && r->player.x > spawn.x && r->player.y < spawn.y);
  Vec2 aim = r->aim;
  input_pointer(&input, 0, 0, 0, 0, 0, 0, 0);
  input_button(left, 0);
  input_button(left, 1);
  step(game, &input, NULL);
  CHECK(!r->cooldown && r->aim.x == aim.x && r->aim.y == aim.y);

  game_destroy(game, &allocator);
  audio_destroy(audio, &allocator);
  if (!trace.file)
    puts("dungeon adapter: ok");
  return 0;
}
