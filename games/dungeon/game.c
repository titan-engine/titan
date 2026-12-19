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
  *game = (Game){0};
  room_start(&game->room, seed);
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
  static const char phases[][sizeof("reward")] = {"fight", "reward", "clear", "won", "lost"};
  // ARM64 TinyCC misrelocates static string pointers in shared builds.
  static const char rewards[][sizeof("multishot")] = {"none", "piercing", "multishot", "lifesteal"};
  FILE *out = trace->file;
  const RoomInput *c = &input->room;
  const Room *r = &game->room;
  // Nine significant digits round-trip the unnormalized binary32 aim vector.
  fprintf(out, "{\"tick\":%" PRIu64 ",\"input\":{\"move_x\":%d,\"move_y\":%d,\"fire\":%d,\"pause\":%d,"
               "\"restart\":%d,\"focus_lost\":%d,",
          trace->tick, (int)c->move.x, (int)c->move.y, c->fire, input->pause, c->restart, input->focus_lost);
  if (r->seed)
    fprintf(out, "\"reward\":%d,", c->reward);
  fprintf(out, "\"aim_x\":%.8e,\"aim_y\":%.8e},", c->aim.x, c->aim.y);
  if (r->seed)
    fprintf(out, "\"encounter\":%d,\"reward\":\"%s\",", r->encounter, rewards[r->reward]);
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
  if (e.picked) {
    fprintf(out, "%s{\"kind\":\"picked\",\"reward\":\"%s\"}", sep, rewards[r->reward]);
    sep = ",";
  }
  const struct { int occurred; const char *kind; } events[] = {
    {e.healed, "healed"}, {e.offered, "offered"}, {e.advanced, "advanced"},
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
  DungeonInput controls = {.focus_lost = input->focus_lost};
  for (int i = 0; i < input->symbol_count; i++) {
    int key = input->symbols[i];
    switch (key) {
    case TK_1: case TK_2: case TK_3: controls.room.reward = key - TK_1 + 1; break;
    case TK_KP_1: case TK_KP_2: case TK_KP_3: controls.room.reward = key - TK_KP_1 + 1; break;
    case TK_ESCAPE: case TK_P: controls.pause = 1; break;
    case TK_R: controls.room.restart = 1; break;
    }
  }

  // Release gating belongs to the live device. Record the resulting fire control.
  const TitanButton *fire = &input->mouse[MOUSE_LEFT];
  if (!fire->held || fire->released)
    game->wait_for_release = 0;
  if (controls.focus_lost || controls.pause || controls.room.restart || game->room.phase == ROOM_REWARD) {
    game->wait_for_release = fire->held;
  } else if (!game->paused) {
    const TitanButton *keys = input->keys;
    controls.room.move = v2(keys[TK_D].held - keys[TK_A].held, keys[TK_W].held - keys[TK_S].held);
    if (game->room.phase != ROOM_FIGHT) {
      game->wait_for_release = fire->held;
    } else if (input->mouse_inside) {
      Vec2 pixel = v2(input->mouse_x, input->mouse_y);
      Vec2 cursor = viewport_world(input->width, input->height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, pixel);
      controls.room.aim = v2_sub(cursor, game->room.player);
      controls.room.fire = !game->wait_for_release && (fire->held || fire->pressed);
    }
  }
  update(game, &controls, audio, trace);
}

int game_trace_format(const Game *game, uint32_t *seed) {
  *seed = game->room.seed;
  return *seed ? 1008 : 1001;
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  (void)dt;
  // A game tag prevents even all-zero controls from being read as a flight.
  if (strncmp(line, game->room.seed ? "D8 " : "D1 ", 3))
    return 0;
  line += 3;
  DungeonInput input = {0};
  int x, y;
  int *fields[] = {&x, &y, &input.room.fire, &input.pause, &input.room.restart, &input.focus_lost, &input.room.reward};
  size_t count = sizeof(fields)/sizeof(fields[0]) - !game->room.seed; // D1 has no reward key.
  char *end;
  for (size_t i = 0; i < count; i++) {
    long value = strtol(line, &end, 10);
    int max = fields[i] == &input.room.reward ? ROOM_LIFESTEAL : 1;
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
  dungeon_draw(&game->room, width, height, game->paused);
  if (!pointer || game->paused || game->room.phase != ROOM_FIGHT)
    return CURSOR_SYSTEM;
  Vec2 target = viewport_world(width, height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, *pointer);
  dungeon_crosshair(target);
  return CURSOR_DRAWN;
}
