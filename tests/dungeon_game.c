#define _POSIX_C_SOURCE 200809L
#include "games/dungeon/game.h"
#include "src/engine/input_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

#ifndef NDEBUG
static void shortcut(Game *game, TitanInput *input, enum TitanKey key) {
  input_key(input, TK_NONE, key, 1);
  step(game, input, NULL);
}

static void drag(Game *game, TitanInput *input, int x, int y, int to_x, int to_y) {
  // 2x drawable, 25 window pixels per unit.
  input_pointer(input, 450 + x*25, 225 - y*25, 900, 450, 1800, 900, 1);
  input_button(&input->mouse[MOUSE_LEFT], 1);
  step(game, input, NULL);
  input_pointer(input, 450 + to_x*25, 225 - to_y*25, 900, 450, 1800, 900, 1);
  input_button(&input->mouse[MOUSE_LEFT], 0);
  step(game, input, NULL);
}

static int check_editor(Game *game) {
  TitanInput input = {0};
  RoomEditor *e = &game->editor;
  Room *r = &game->room;
  Room suspended = *r;
  shortcut(game, &input, TK_P);
  shortcut(game, &input, TK_SYMBOL_F3);
  CHECK(e->mode == EDIT_LAYOUT && !game->paused && !r->tick);
  unsigned invalid;
  CHECK(!editor_validate(&e->draft, &invalid) && !invalid);
  RoomLayout bad = room_default;
  bad.pillars[0] = v2(0, 4);
  CHECK(editor_validate(&bad, &invalid));
  bad.pillars[0] = v2(1, 0);
  CHECK(editor_validate(&bad, &invalid));
  bad = room_default;
  bad.enemies[2].x = ROOM_X;
  CHECK(editor_validate(&bad, &invalid));
  bad.enemies[2].x = NAN;
  CHECK(editor_validate(&bad, &invalid));

  // Never touch the developer's layout, even when running this test by hand.
  char dir[] = "/tmp/titan-editor-XXXXXX";
  CHECK(mkdtemp(dir) && !chdir(dir));
  drag(game, &input, 0, -5, -4, -4);
  drag(game, &input, -9, -2, -4, -4);
  CHECK(editor_validate(&e->draft, &invalid) && invalid == 3);
  shortcut(game, &input, TK_ENTER);
  shortcut(game, &input, TK_S);
  CHECK(e->mode == EDIT_LAYOUT && access("ember-vault.room", F_OK) != 0);
  drag(game, &input, -4, -4, 0, -2);
  drag(game, &input, -9, 5, -6, 3);
  shortcut(game, &input, TK_TAB);
  shortcut(game, &input, TK_TAB);
  shortcut(game, &input, TK_UP);
  CHECK(r->player.x == -4 && r->enemies[0].pos.x == 0 && r->enemies[4].pos.y == 3);
  CHECK(!r->tick && r->layout.pillars[0].y == 0.5f);
  RoomLayout saved = e->draft;
  shortcut(game, &input, TK_S);
  CHECK(e->status == EDIT_SAVED);
  shortcut(game, &input, TK_R);
  CHECK(!memcmp(&e->draft, &room_default, sizeof(saved)));
  shortcut(game, &input, TK_L);
  CHECK(e->status == EDIT_LOADED && !memcmp(&saved, &e->draft, sizeof(saved)));

  input_button(&input.mouse[MOUSE_LEFT], 1);
  shortcut(game, &input, TK_ENTER);
  CHECK(e->mode == EDIT_TEST && !r->tick);
  input_key(&input, TK_D, TK_D, 1);
  step(game, &input, NULL);
  CHECK(r->tick == 1 && r->player.x > -4 && !r->cooldown);
  shortcut(game, &input, TK_R);
  CHECK(!r->tick && r->player.x == -4 && r->enemies[0].pos.x == 0 && r->layout.pillars[0].y == 0.5f);
  input_focus_lost(&input);
  step(game, &input, NULL);
  CHECK(game->paused);
  shortcut(game, &input, TK_SYMBOL_F3);
  CHECK(e->mode == EDIT_LAYOUT && !memcmp(&saved, &e->draft, sizeof(saved)));

  FILE *file = fopen("ember-vault.room", "a");
  CHECK(file && fputs("extra\n", file) >= 0 && !fclose(file));
  shortcut(game, &input, TK_R);
  shortcut(game, &input, TK_L);
  CHECK(e->status == EDIT_LOAD_FAILED && !memcmp(&room_default, &e->draft, sizeof(saved)));
  CHECK(!remove("ember-vault.room") && !chdir("..") && !rmdir(dir));
  shortcut(game, &input, TK_ESCAPE);
  CHECK(e->mode == EDIT_OFF && game->paused && !memcmp(&suspended, r, sizeof(*r)));
  return 0;
}
#endif

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--record"))
    trace.file = stdout;
  const TitanAllocator allocator = {malloc, free};
  AudioMixer *audio = audio_create(&allocator);
  Game *game = game_create(&allocator, 42);
  CHECK(game && audio && !game->paused && !game->room.tick);
  uint32_t seed = 42;
  CHECK(game_trace_format(game, &seed) == 1001 && !seed);
  CHECK(!game_replay_step(game, "", 1.f / GAME_HZ, NULL));
  CHECK(!game_replay_step(game, "D1 1 1 1 1 0 0 0 NaN", 1.f / GAME_HZ, &trace));
  CHECK(!game->paused && !game->room.tick && !trace.tick);
  Room *r = &game->room;
  Vec2 spawn = r->player;
  TitanInput input = {0};
  TitanButton *left = &input.mouse[MOUSE_LEFT];
  // 2x drawable, 50 pixels per unit. (4,-5) lies due east of the player,
  // not of the world origin. Move northwest while tapping between ticks.
  input_pointer(&input, 550, 350, 900, 450, 1800, 900, 1);
  // Recording and release builds must ignore F3 and still consume gameplay.
#ifndef NDEBUG
  if (trace.file)
#endif
    input_key(&input, TK_NONE, TK_SYMBOL_F3, 1);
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

#ifndef NDEBUG
  if (!trace.file) CHECK(!check_editor(game));
#endif
  game_destroy(game, &allocator);
  audio_destroy(audio, &allocator);
  if (!trace.file)
    puts("dungeon adapter: ok");
  return 0;
}
