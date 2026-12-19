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
  room_start(&game->room, 0);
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

static void record_player(FILE *out, const RoomPlayer *p) {
  fprintf(out, "\"hp\":%d,\"x\":%.9g,\"y\":%.9g,\"aim\":[%.9g,%.9g]", p->hp, p->pos.x, p->pos.y, p->aim.x, p->aim.y);
}

static void player_events(FILE *out, const char **sep, unsigned mask, const char *kind) {
  for (int i = 0; i < 2; i++) {
    if (mask & (1u << i)) {
      fprintf(out, "%s{\"kind\":\"%s\"%s}", *sep, kind, i ? ",\"player\":2" : "");
      *sep = ",";
    }
  }
}

static void record(GameTrace *trace, const DungeonInput *input, const Game *game, int was_paused, RoomEvents e) {
  static const char phases[][sizeof("fight")] = {"fight", "clear", "won", "lost"};
  FILE *out = trace->file;
  const PlayerInput *c = input->room.players;
  const Room *r = &game->room;
  // Nine significant digits round-trip the unnormalized binary32 aim vector.
  fprintf(out, "{\"tick\":%" PRIu64 ",\"input\":{\"move_x\":%d,\"move_y\":%d,\"fire\":%d,\"pause\":%d,"
               "\"restart\":%d,\"focus_lost\":%d,\"aim_x\":%.8e,\"aim_y\":%.8e,",
          trace->tick, (int)c[0].move.x, (int)c[0].move.y, c[0].fire, input->pause, input->room.restart,
          input->focus_lost, c[0].aim.x, c[0].aim.y);
  fprintf(out, "\"toggle_coop\":%d,\"p2_move_x\":%d,\"p2_move_y\":%d,\"p2_aim_x\":%d,\"p2_aim_y\":%d,\"p2_fire\":%d},",
          input->room.toggle_coop, (int)c[1].move.x, (int)c[1].move.y, (int)c[1].aim.x, (int)c[1].aim.y, c[1].fire);
  fprintf(out, "\"phase\":\"%s\",\"room_tick\":%u,", game->paused ? "paused" : phases[r->phase], r->tick);
  record_player(out, &r->players[0]);
  if (r->player_count == 2) {
    fputs(",\"p2\":{", out);
    record_player(out, &r->players[1]);
    fputs("}", out);
  }
  fputs(",\"events\":[", out);
  const char *sep = "";
  if (game->paused != was_paused && !e.restarted) {
    fprintf(out, "{\"kind\":\"%s\"}", game->paused ? "pause" : "resume");
    sep = ",";
  }
  player_events(out, &sep, e.fired, "fire");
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
  player_events(out, &sep, e.hurt, "hurt");
  const struct { int occurred; const char *kind; } events[] = {
    {e.opened, "opened"}, {e.won, "won"}, {e.lost, "lost"}, {e.restarted, "restart"},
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
  int restart = input->room.restart || input->room.toggle_coop;
  RoomEvents events = {0};
  // Focus loss wins even if a click or shortcut arrived on refocus in this tick.
  if (input->focus_lost || (input->pause && !restart)) {
    game->paused = input->focus_lost || !game->paused;
    if (game->paused && audio)
      audio_reset(audio);
  } else if (!game->paused || restart) {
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
    switch (input->symbols[i]) {
    case TK_ESCAPE: case TK_P: controls.pause = 1; break;
    case TK_R: controls.room.restart = 1; break;
    case TK_C: controls.room.toggle_coop = 1; break;
    }
  }

  // Release gating belongs to the live device. Record the resulting fire controls.
  const TitanButton *keys = input->keys;
  const TitanButton *fire[] = {&input->mouse[MOUSE_LEFT], &keys[TK_SPACE]};
  int gate = controls.focus_lost || controls.pause || controls.room.restart || controls.room.toggle_coop;
  for (int i = 0; i < 2; i++) {
    if (!fire[i]->held || fire[i]->released)
      game->wait_for_release[i] = 0;
    if (gate)
      game->wait_for_release[i] = fire[i]->held;
    if (gate || game->paused || i >= game->room.player_count)
      continue;
    PlayerInput *c = &controls.room.players[i];
    if (i == 0) {
      c->move = v2(keys[TK_D].held - keys[TK_A].held, keys[TK_W].held - keys[TK_S].held);
      if (!input->mouse_inside)
        continue;
      Vec2 pixel = v2(input->mouse_x, input->mouse_y);
      Vec2 cursor = viewport_world(input->width, input->height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, pixel);
      c->aim = v2_sub(cursor, game->room.players[0].pos);
    } else {
      c->move = v2(keys[TK_L].held - keys[TK_J].held, keys[TK_I].held - keys[TK_K].held);
      c->aim = v2(keys[TK_RIGHT].held - keys[TK_LEFT].held, keys[TK_UP].held - keys[TK_DOWN].held);
    }
    c->fire = !game->wait_for_release[i] && (fire[i]->held || fire[i]->pressed);
  }
  update(game, &controls, audio, trace);
}

int game_trace_format(const Game *game, uint32_t *seed) {
  (void)game;
  *seed = 0;
  return 1011; // Fixed room, including mode switches and P2 controls.
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  (void)dt;
  // D1 has two signed axes and four separate flags. D11 has six axes and
  // six adjacent flags, keeping even two negative float aims under 62 bytes.
  int legacy = !strncmp(line, "D1 ", 3);
  if (!legacy && strncmp(line, "D11 ", 4))
    return 0;
  line += legacy ? 3 : 4;
  DungeonInput input = {0};
  PlayerInput *p = input.room.players;
  int axes[6] = {0};
  char *end;
  for (int i = 0; i < (legacy ? 2 : 6); i++) {
    long value = strtol(line, &end, 10);
    if (end == line || *end != ' ' || value < -1 || value > 1)
      return 0;
    axes[i] = (int)value;
    line = end + 1;
  }
  int *flags[] = {&p[0].fire, &input.pause, &input.room.restart, &input.focus_lost, &input.room.toggle_coop, &p[1].fire};
  for (int i = 0; i < (legacy ? 4 : 6); i++) {
    if (*line != '0' && *line != '1')
      return 0;
    *flags[i] = *line++ - '0';
    if ((legacy || i == 5) && *line++ != ' ')
      return 0;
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
  p[0].move = v2(axes[0], axes[1]);
  p[0].aim = v2(aim[0], aim[1]);
  p[1].move = v2(axes[2], axes[3]);
  p[1].aim = v2(axes[4], axes[5]);
  update(game, &input, NULL, trace);
  return 1;
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer) {
  dungeon_draw(&game->room, width, height, game->paused);
  if (!pointer || game->paused || game->room.phase != ROOM_FIGHT || !game->room.players[0].hp)
    return CURSOR_SYSTEM;
  Vec2 target = viewport_world(width, height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, *pointer);
  dungeon_crosshair(target);
  return CURSOR_DRAWN;
}
