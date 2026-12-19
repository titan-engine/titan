#include "src/game/game.h"
#include "flight.h"

#include <stdlib.h>
#include <string.h>

#ifndef GAME_SPEED
#define GAME_SPEED 1
#endif

struct Game {
  PhysicsWorld *world;
  Flight flight;
  Binding bindings[FLIGHT_ACTIONS];
};

const Binding flight_defaults[FLIGHT_ACTIONS] = {
  [TURN_LEFT]  = {"turn_left", TK_A, TK_LEFT},
  [TURN_RIGHT] = {"turn_right", TK_D, TK_RIGHT},
  [THRUST]     = {"thrust", TK_W, TK_UP},
  [BRAKE]      = {"brake", TK_S, TK_DOWN},
  [FIRE]       = {"fire", TK_SPACE, TK_NONE},
  [PAUSE]      = {"pause", TK_ESCAPE, TK_P},
  [RETRY]      = {"retry", TK_R, TK_NONE},
  [NEW_RUN]    = {"new_run", TK_N, TK_NONE},
  [ADVANCE]    = {"advance", TK_ENTER, TK_KP_ENTER},
  [UPGRADE_1]  = {"upgrade_1", TK_1, TK_KP_1},
  [UPGRADE_2]  = {"upgrade_2", TK_2, TK_KP_2},
  [UPGRADE_3]  = {"upgrade_3", TK_3, TK_KP_3},
  [UPGRADE_4]  = {"upgrade_4", TK_4, TK_KP_4},
};

int game_load_bindings(Game *game, const char *path) {
  return bindings_load(game->bindings, flight_defaults, FLIGHT_ACTIONS, path);
}

int game_uses_position(const Game *game, int key) {
  return bindings_use_position(game->bindings, PAUSE, key);
}

const char *game_title(void) {
  return "Drift Salvage";
}

Game *game_create(const TitanAllocator *allocator, uint32_t seed) {
  Game *game = allocator->allocate(sizeof(*game));
  if (!game)
    return NULL;
  game->world = physics_create(allocator);
  if (!game->world) {
    allocator->release(game);
    return NULL;
  }
  memcpy(game->bindings, flight_defaults, sizeof(game->bindings));
  flight_start(&game->flight, seed, 1);
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
  physics_destroy(game->world, allocator);
  allocator->release(game);
}

uint64_t game_tick(Game *game, uint64_t step) {
  return physics_step(game->world, step * GAME_SPEED);
}

GameInput flight_controls(const TitanInput *input, const Binding *b) {
  BindingState fire = binding_state(input, b[FIRE]);
  GameInput controls = {
    .turn = binding_held(input, b[TURN_LEFT]) - binding_held(input, b[TURN_RIGHT]),
    .thrust = binding_held(input, b[THRUST]),
    .brake = binding_held(input, b[BRAKE]),
    .fire = fire.held || fire.pressed,
    .focus_lost = input->focus_lost,
    .pause = !!binding_press(input, b[PAUSE]),
    .restart = !!binding_press(input, b[RETRY]),
    .new_run = !!binding_press(input, b[NEW_RUN]),
    .advance = !!binding_press(input, b[ADVANCE]),
  };
  int latest = 0;
  for (int id = ARMOR; id < UPGRADE_COUNT; id++) {
    int rank = binding_press(input, b[UPGRADE_1 + id - 1]);
    if (rank > latest) {
      latest = rank;
      controls.upgrade = id;
    }
  }
  return controls;
}

static void game_update(Game *game, const GameInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  enum Phase before = game->flight.phase;
  FlightEvents events = flight_update(&game->flight, input, dt);
  if (audio) {
    if (input->restart || input->new_run || (game->flight.phase == READY && before != READY) ||
        (game->flight.phase == PAUSED && before != PAUSED))
      audio_reset(audio);
    flight_sound(audio, &game->flight, events);
  }
  if (trace && trace->file)
    flight_record(trace, input, &game->flight, events);
}

void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  GameInput controls = flight_controls(input, game->bindings);
  game_update(game, &controls, dt, audio, trace);
}

int game_trace_format(const Game *game, uint32_t *seed) {
  *seed = game->flight.seed;
  return *seed ? 3 : 1;
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  GameInput input = {0};
  int *fields[] = {&input.turn, &input.thrust, &input.brake, &input.fire, &input.pause,
                   &input.restart, &input.focus_lost, &input.new_run, &input.advance, &input.upgrade};
  // V1 uses the original field. Seeded V2 rows omit V3's final upgrade key.
  int count = game->flight.seed ? 10 : 7;
  const char *space = " \t\r\v\f";
  line += strspn(line, space);
  for (int i = 0; i < count; i++) {
    int *field = fields[i];
    if (!*line && field == &input.upgrade)
      break;
    char *end;
    long value = strtol(line, &end, 10);
    if (end == line || (*end && !strchr(space, *end)) ||
        value < (field == &input.turn ? -1 : 0) || value > (field == &input.upgrade ? JETS : 1))
      return 0;
    *field = (int)value;
    line = end + strspn(end, space);
  }
  if (*line)
    return 0;
  game_update(game, &input, dt, NULL, trace);
  return 1;
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer) {
  (void)pointer;
  flight_draw(&game->flight, game->bindings, width, height);
  return CURSOR_SYSTEM;
}
