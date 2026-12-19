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

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--record"))
    trace.file = stdout;
  const TitanAllocator allocator = {malloc, free};
  AudioMixer *audio = audio_create(&allocator);
  Game *game = game_create(&allocator, 42);
  CHECK(game && audio && !game->paused && !game->room.tick);
  uint32_t seed = 42;
  CHECK(game_trace_format(game, &seed) == 1011 && !seed);
  CHECK(!game_replay_step(game, "", 1.f / GAME_HZ, NULL));
  CHECK(!game_replay_step(game, "D1 1 1 1 1 0 0 0 NaN", 1.f / GAME_HZ, &trace));
  CHECK(!game->paused && !game->room.tick && !trace.tick);
  Room *r = &game->room;
  RoomPlayer *p = r->players;
  Vec2 spawn = p->pos;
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
  CHECK(r->tick == 1 && p->pos.x < spawn.x && p->pos.y > spawn.y);
  CHECK(r->shots[0].life && r->shots[0].velocity.x > 0 && fabsf(r->shots[0].velocity.y) < 0.001f);
  CHECK(audible(audio));
  input_key(&input, TK_W, TK_NONE, 0);
  input_key(&input, TK_A, TK_NONE, 0);
  for (int i = 0; i < ROOM_FIRE_TICKS; i++)
    step(game, &input, NULL);
  CHECK(!p->cooldown); // No tap repeated during catch-up.

  input_pointer(&input, 700, 300, 1400, 1200, 1400, 1200, 1);
  input_button(left, 1);
  step(game, &input, audio);
  CHECK(p->aim.y > 0.99f && p->cooldown == ROOM_FIRE_TICKS);
  for (int i = 0; i < ROOM_FIRE_TICKS; i++)
    step(game, &input, audio);
  CHECK(p->cooldown == ROOM_FIRE_TICKS && audible(audio));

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
  CHECK(!p->cooldown && !audible(audio));
  input_button(left, 0);
  input_button(left, 1);
  step(game, &input, audio);
  CHECK(p->cooldown && audible(audio));
  tap(&input, TK_R);
  step(game, &input, audio);
  CHECK(!r->tick && !audible(audio));
  step(game, &input, audio);
  CHECK(r->tick == 1 && !p->cooldown);

  tap(&input, TK_P);
  step(game, &input, audio);
  CHECK(game->paused && !audible(audio));
  tap(&input, TK_R);
  step(game, &input, audio);
  CHECK(!game->paused && !r->tick && p->hp == ROOM_HEALTH && !r->shots[0].life);
  input_key(&input, TK_S, TK_S, 1);
  input_key(&input, TK_D, TK_D, 1);
  step(game, &input, NULL);
  CHECK(r->tick == 1 && !p->cooldown && p->pos.x > spawn.x && p->pos.y < spawn.y);
  Vec2 aim = p->aim;
  input_pointer(&input, 0, 0, 0, 0, 0, 0, 0);
  input_button(left, 0);
  input_button(left, 1);
  step(game, &input, NULL);
  CHECK(!p->cooldown && p->aim.x == aim.x && p->aim.y == aim.y);

  input_key(&input, TK_SPACE, TK_SPACE, 1);
  input_key(&input, TK_I, TK_I, 1);
  input_key(&input, TK_UP, TK_UP, 1);
  input_key(&input, TK_LEFT, TK_LEFT, 1);
  step(game, &input, NULL);
  CHECK(r->player_count == 1 && !p[1].hp && !r->shots[0].life);
  tap(&input, TK_C);
  step(game, &input, audio);
  CHECK(r->player_count == 2 && !r->tick && p[1].hp == ROOM_HEALTH);
  step(game, &input, audio);
  CHECK(!p[0].cooldown && !p[1].cooldown); // Both held across mode change.
  CHECK(p[0].pos.y < -5 && p[1].pos.y > -5 && p[1].aim.x < -0.7f && p[1].aim.y > 0.7f);
  input_key(&input, TK_UP, TK_UP, 0);
  input_key(&input, TK_LEFT, TK_LEFT, 0);
  input_key(&input, TK_SPACE, TK_SPACE, 0);
  tap(&input, TK_SPACE);
  step(game, &input, audio);
  CHECK(!p[0].cooldown && p[1].cooldown && p[1].aim.x < -0.7f && audible(audio));
  input_pointer(&input, 700, 300, 1400, 1200, 1400, 1200, 1);
  input_button(left, 0);
  input_button(left, 1);
  input_key(&input, TK_SPACE, TK_SPACE, 1);
  for (int i = 0; i < ROOM_FIRE_TICKS; i++)
    step(game, &input, NULL);
  CHECK(p[0].cooldown == 1 && p[1].cooldown == ROOM_FIRE_TICKS);
  tap(&input, TK_P);
  step(game, &input, audio);
  CHECK(game->paused && !audible(audio));
  tap(&input, TK_P);
  step(game, &input, audio);
  for (int i = 0; i < ROOM_FIRE_TICKS; i++)
    step(game, &input, NULL);
  CHECK(!p[0].cooldown && !p[1].cooldown);
  tap(&input, TK_R);
  step(game, &input, audio);
  CHECK(r->player_count == 2 && !r->tick && !r->shots[0].life);
  step(game, &input, audio);
  CHECK(!p[0].cooldown && !p[1].cooldown);
  input_focus_lost(&input);
  tap(&input, TK_C);
  step(game, &input, audio);
  CHECK(game->paused && r->player_count == 2);
  tap(&input, TK_C);
  step(game, &input, audio);
  CHECK(!game->paused && r->player_count == 1 && p->pos.x == 0 && !p[1].hp);

  game_destroy(game, &allocator);
  audio_destroy(audio, &allocator);
  if (!trace.file)
    puts("dungeon adapter: ok");
  return 0;
}
