#include "game.h"
#include "presentation.h"
#include "src/viewport.h"

#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(GAME_HZ == ROOM_HZ, "one room step per engine tick");

const char *game_title(void) {
  return "Ember Vault";
}

Game *game_create(const TitanAllocator *allocator, uint32_t seed) {
  (void)seed;
  Game *game = allocator->allocate(sizeof(*game));
  if (!game)
    return NULL;
  *game = (Game){0};
  room_start(&game->room);
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
  allocator->release(game);
}

uint64_t game_tick(Game *game, uint64_t step) {
  game->ticks += step;
  return game->ticks;
}

typedef struct {
  RoomInput room;
  int pause, focus_lost;
} DungeonInput;

static void record(GameTrace *trace, const DungeonInput *input, const Game *game, int was_paused, RoomEvents e) {
  static const char phases[][sizeof("fight")] = {"fight", "clear", "won", "lost"};
  FILE *out = trace->file;
  const RoomInput *c = &input->room;
  const Room *r = &game->room;
  // Nine significant digits round-trip both movement and unnormalized aim.
  fprintf(out, "{\"tick\":%" PRIu64 ",\"input\":{\"move_x\":%.9g,\"move_y\":%.9g,\"fire\":%d,\"pause\":%d,"
               "\"restart\":%d,\"focus_lost\":%d,\"aim_x\":%.8e,\"aim_y\":%.8e},",
          trace->tick, c->move.x, c->move.y, c->fire, input->pause, c->restart, input->focus_lost,
          c->aim.x, c->aim.y);
  fprintf(out, "\"phase\":\"%s\",\"room_tick\":%u,\"hp\":%d,\"x\":%.9g,\"y\":%.9g,\"aim\":[%.9g,%.9g],\"events\":[",
          game->paused ? "paused" : phases[r->phase], r->tick, r->hp, r->player.x, r->player.y, r->aim.x, r->aim.y);
  const char *sep = "";
  if (game->paused != was_paused && !e.restarted) {
    fprintf(out, "{\"kind\":\"%s\"}", game->paused ? "pause" : "resume");
    sep = ",";
  }
  if (e.fired) {
    fprintf(out, "%s{\"kind\":\"fire\"}", sep);
    sep = ",";
  }
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    unsigned bit = 1u << i;
    if (e.hits & bit) {
      fprintf(out, "%s{\"kind\":\"%s\",\"enemy\":%d}", sep, e.kills & bit ? "kill" : "hit", i);
      sep = ",";
    }
    if (e.volleys & bit) {
      fprintf(out, "%s{\"kind\":\"volley\",\"enemy\":%d}", sep, i);
      sep = ",";
    }
  }
  const struct { int occurred; const char *kind; } events[] = {
    {e.hurt, "hurt"}, {e.opened, "opened"}, {e.won, "won"}, {e.lost, "lost"}, {e.restarted, "restart"},
  };
  for (size_t i = 0; i < sizeof(events)/sizeof(events[0]); i++) {
    if (events[i].occurred) {
      fprintf(out, "%s{\"kind\":\"%s\"}", sep, events[i].kind);
      sep = ",";
    }
  }
  fputs("]}\n", out);
}

static void update(Game *game, const DungeonInput *input, AudioMixer *audio, GameTrace *trace) {
  int was_paused = game->paused;
  RoomEvents events = {0};
  // Focus loss wins even if a click or shortcut arrived on refocus in this tick.
  if (input->focus_lost || (input->pause && !input->room.restart)) {
    game->paused = input->focus_lost || !game->paused;
    if (game->paused && audio)
      audio_reset(audio);
  } else if (!game->paused || input->room.restart) {
    game->paused = 0;
    events = room_step(&game->room, &input->room);
    if (audio) {
      if (events.restarted)
        audio_reset(audio);
      dungeon_sound(audio, &game->room, events);
    }
  }
  if (trace && trace->file)
    record(trace, input, game, was_paused, events);
}

void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)dt;
  const TitanGamepad *pad = &input->pad;
  DungeonInput controls = {.focus_lost = input->focus_lost, .pause = pad->buttons[PAD_START].pressed};
  controls.room.restart = pad->buttons[PAD_X].pressed;
  for (int i = 0; i < input->symbol_count; i++) {
    switch (input->symbols[i]) {
    case TK_ESCAPE: case TK_P: controls.pause = 1; break;
    case TK_R: controls.room.restart = 1; break;
    }
  }

  // Release gating belongs to the live device. Record the resulting fire control.
  const TitanButton *fire = &input->mouse[MOUSE_LEFT];
  const TitanButton *trigger = &pad->buttons[PAD_RT];
  if (!fire->held || fire->released)
    game->wait_for_release = 0;
  if (!trigger->held || trigger->released)
    game->wait_for_trigger = 0;
  // Centering the stick means keep facing that way, not snap back to an
  // idle pointer. Mouse motion or a click explicitly takes aim back.
  if (!pad->connected || input->mouse_moved || fire->pressed)
    game->pad_aim = 0;
  if (pad->right_x || pad->right_y || trigger->pressed)
    game->pad_aim = 1;
  if (controls.focus_lost || controls.pause || controls.room.restart) {
    game->wait_for_release = fire->held;
    game->wait_for_trigger = trigger->held;
  } else if (!game->paused) {
    const TitanButton *keys = input->keys;
    controls.room.move = v2(keys[TK_D].held - keys[TK_A].held, keys[TK_W].held - keys[TK_S].held);
    if (!controls.room.move.x && !controls.room.move.y)
      controls.room.move = v2(pad->left_x, pad->left_y);
    if (game->pad_aim) {
      controls.room.aim = v2(pad->right_x, pad->right_y);
    } else if (input->mouse_inside) {
      Vec2 pixel = v2(input->mouse_x, input->mouse_y);
      Vec2 cursor = viewport_world(input->width, input->height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, pixel);
      controls.room.aim = v2_sub(cursor, game->room.player);
    }
    controls.room.fire = (input->mouse_inside && !game->wait_for_release && (fire->held || fire->pressed)) ||
                         (!game->wait_for_trigger && (trigger->held || trigger->pressed));
  }
  update(game, &controls, audio, trace);
}

int game_trace_format(const Game *game, uint32_t *seed) {
  (void)game;
  *seed = 0;
  return 1010; // Fixed room with analog movement.
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  (void)dt;
  // A game tag prevents even all-zero controls from being read as a flight.
  int analog = !strncmp(line, "D10 ", 4);
  if (!analog && strncmp(line, "D1 ", 3))
    return 0;
  line += analog ? 4 : 3;
  DungeonInput input = {0};
  char *end;
  float move[2];
  for (int i = 0; i < 2; i++) {
    errno = 0;
    move[i] = analog ? strtof(line, &end) : (float)strtol(line, &end, 10);
    if (end == line || errno || *end != ' ' || !(fabsf(move[i]) <= 1))
      return 0;
    line = end + 1;
  }
  int *fields[] = {&input.room.fire, &input.pause, &input.room.restart, &input.focus_lost};
  for (size_t i = 0; i < sizeof(fields)/sizeof(fields[0]); i++) {
    long value = strtol(line, &end, 10);
    if (end == line || *end != ' ' || value < 0 || value > 1)
      return 0;
    *fields[i] = (int)value;
    line = end + 1;
  }
  float aim[2];
  for (int i = 0; i < 2; i++) {
    errno = 0;
    aim[i] = strtof(line, &end);
    // Even a one-pixel-high drawable with INT_MAX width fits within 2^36.
    if (end == line || errno || !(fabsf(aim[i]) <= 0x1p36f) || *end != (i ? '\0' : ' '))
      return 0;
    line = end + 1;
  }
  input.room.move = v2(move[0], move[1]);
  input.room.aim = v2(aim[0], aim[1]);
  update(game, &input, NULL, trace);
  return 1;
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer, int pad_hints) {
  dungeon_draw(&game->room, width, height, game->paused, pad_hints);
  if (game->paused || game->room.phase != ROOM_FIGHT)
    return CURSOR_SYSTEM;
  if (game->pad_aim) {
    // Shorten the sight line near a wall so the marker stays off the HUD.
    Vec2 p = game->room.player, aim = game->room.aim;
    float reach = 3;
    if (aim.x)
      reach = fminf(reach, (copysignf(ROOM_X + 0.5f, aim.x) - p.x) / aim.x);
    if (aim.y)
      reach = fminf(reach, (copysignf(ROOM_Y + 0.5f, aim.y) - p.y) / aim.y);
    dungeon_crosshair(v2_add_scaled(p, aim, reach));
    return CURSOR_DRAWN;
  }
  if (!pointer)
    return CURSOR_SYSTEM;
  Vec2 target = viewport_world(width, height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, *pointer);
  dungeon_crosshair(target);
  return CURSOR_DRAWN;
}
