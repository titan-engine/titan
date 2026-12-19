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
  Game *game = allocator->allocate(sizeof(*game));
  if (!game)
    return NULL;
  // Titan gives live play a nonzero seed. Unseeded replay is the original single room.
  *game = (Game){.route = seed ? ROUTE_VAULT : ROUTE_CLASSIC};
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
  int pause, focus_lost, choice;
} DungeonInput;

static void record(GameTrace *trace, const DungeonInput *input, const Game *game, int was_paused,
                   enum Route before, RoomEvents e) {
  static const char phases[][sizeof("fight")] = {"fight", "clear", "won", "lost"};
  // ARM64 TinyCC misrelocates static string pointers in shared libraries.
  static const char routes[][sizeof("wellspring")] = {
    [ROUTE_CLASSIC] = "classic", [ROUTE_VAULT] = "vault", [ROUTE_FORK] = "fork",
    [ROUTE_SPRING] = "wellspring", [ROUTE_TREASURE] = "treasury",
  };
  FILE *out = trace->file;
  const RoomInput *c = &input->room;
  const Room *r = &game->room;
  // Nine significant digits round-trip the unnormalized binary32 aim vector.
  fprintf(out, "{\"tick\":%" PRIu64 ",\"input\":{\"move_x\":%d,\"move_y\":%d,\"fire\":%d,\"pause\":%d,"
               "\"restart\":%d,\"focus_lost\":%d,",
          trace->tick, (int)c->move.x, (int)c->move.y, c->fire, input->pause, c->restart, input->focus_lost);
  if (game->route != ROUTE_CLASSIC)
    fprintf(out, "\"choice\":%d,", input->choice);
  fprintf(out, "\"aim_x\":%.8e,\"aim_y\":%.8e},", c->aim.x, c->aim.y);
  if (game->route != ROUTE_CLASSIC) {
    int gems = r->phase == ROOM_WON ? route_reward(game->route) : 0;
    fprintf(out, "\"route\":\"%s\",\"gems\":%d,", routes[game->route], gems);
  }
  const char *phase = game->route == ROUTE_FORK ? "choice" : phases[r->phase];
  fprintf(out, "\"phase\":\"%s\",\"room_tick\":%u,\"hp\":%d,\"x\":%.9g,\"y\":%.9g,\"aim\":[%.9g,%.9g],\"events\":[",
          game->paused ? "paused" : phase, r->tick, r->hp, r->player.x, r->player.y, r->aim.x, r->aim.y);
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
    {e.hurt, "hurt"}, {e.opened, "opened"}, {before != game->route && !e.restarted, routes[game->route]},
    {e.won, "won"}, {e.lost, "lost"}, {e.restarted, "restart"},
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
  enum Route before = game->route;
  RoomEvents events = {0};
  // Focus loss wins even if a click or shortcut arrived on refocus in this tick.
  if (input->focus_lost || (input->pause && !input->room.restart)) {
    game->paused = input->focus_lost || !game->paused;
    if (game->paused && audio)
      audio_reset(audio);
  } else if (!game->paused || input->room.restart) {
    game->paused = 0;
    events = route_step(&game->route, &game->room, &input->room, input->choice);
    if (audio) {
      if (events.restarted)
        audio_reset(audio);
      dungeon_sound(audio, &game->room, events);
    }
  }
  if (trace && trace->file)
    record(trace, input, game, was_paused, before, events);
}

void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)dt;
  DungeonInput controls = {.focus_lost = input->focus_lost};
  for (int i = 0; i < input->symbol_count; i++) {
    switch (input->symbols[i]) {
    case TK_ESCAPE: case TK_P: controls.pause = 1; break;
    case TK_R: controls.room.restart = 1; break;
    case TK_1: case TK_KP_1: controls.choice = CHOOSE_SPRING; break;
    case TK_2: case TK_KP_2: controls.choice = CHOOSE_TREASURE; break;
    }
  }

  // Release gating belongs to the live device. Record the resulting fire control.
  const TitanButton *fire = &input->mouse[MOUSE_LEFT];
  if (!fire->held || fire->released)
    game->wait_for_release = 0;
  if (controls.focus_lost || controls.pause || controls.room.restart || game->route == ROUTE_FORK) {
    game->wait_for_release = fire->held;
  } else if (!game->paused) {
    const TitanButton *keys = input->keys;
    controls.room.move = v2(keys[TK_D].held - keys[TK_A].held, keys[TK_W].held - keys[TK_S].held);
    if (input->mouse_inside) {
      Vec2 pixel = v2(input->mouse_x, input->mouse_y);
      Vec2 cursor = viewport_world(input->width, input->height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, pixel);
      controls.room.aim = v2_sub(cursor, game->room.player);
      controls.room.fire = !game->wait_for_release && (fire->held || fire->pressed);
    }
  }
  update(game, &controls, audio, trace);
}

int game_trace_format(const Game *game, uint32_t *seed) {
  *seed = 0; // Both layouts are fixed.
  return game->route == ROUTE_CLASSIC ? 1001 : 1009;
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  (void)dt;
  // A game tag prevents even all-zero controls from being read as a flight.
  int classic = game->route == ROUTE_CLASSIC;
  if (strncmp(line, classic ? "D1 " : "D9 ", 3))
    return 0;
  line += 3;
  DungeonInput input = {0};
  int x, y;
  int *fields[] = {&x, &y, &input.room.fire, &input.pause, &input.room.restart, &input.focus_lost, &input.choice};
  // Classic controls end before the choice field. Both formats finish with two floats.
  size_t count = sizeof(fields)/sizeof(fields[0]) - classic;
  char *end;
  for (size_t i = 0; i < count; i++) {
    long value = strtol(line, &end, 10);
    long max = fields[i] == &input.choice ? CHOOSE_TREASURE : 1;
    if (end == line || *end != ' ' || value < (i < 2 ? -1 : 0) || value > max)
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
  input.room.move = v2(x, y);
  input.room.aim = v2(aim[0], aim[1]);
  update(game, &input, NULL, trace);
  return 1;
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer) {
  dungeon_draw(&game->room, game->route, width, height, game->paused);
  if (!pointer || game->paused || game->room.phase != ROOM_FIGHT)
    return CURSOR_SYSTEM;
  Vec2 target = viewport_world(width, height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, *pointer);
  dungeon_crosshair(target);
  return CURSOR_DRAWN;
}
