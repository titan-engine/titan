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
  Ghost *ghost;
};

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
  game->ghost = NULL;
  flight_start(&game->flight, seed, 1);
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
  if (game->ghost)
    allocator->release(game->ghost);
  physics_destroy(game->world, allocator);
  allocator->release(game);
}

uint64_t game_tick(Game *game, uint64_t step) {
  return physics_step(game->world, step * GAME_SPEED);
}

GameInput flight_controls(const TitanInput *input) {
  const TitanButton *keys = input->keys;
  GameInput controls = {
    .turn = (keys[TK_A].held || keys[TK_LEFT].held) - (keys[TK_D].held || keys[TK_RIGHT].held),
    .thrust = keys[TK_W].held || keys[TK_UP].held,
    .brake = keys[TK_S].held || keys[TK_DOWN].held,
    .fire = keys[TK_SPACE].held || keys[TK_SPACE].pressed,
    .focus_lost = input->focus_lost,
  };
  for (int i = 0; i < input->symbol_count; i++) {
    int key = input->symbols[i];
    switch (key) {
    case TK_ESCAPE: case TK_P: controls.pause = 1; break;
    case TK_R: controls.restart = 1; break;
    case TK_N: controls.new_run = 1; break;
    case TK_ENTER: case TK_KP_ENTER: controls.advance = 1; break;
    case TK_1: case TK_2: case TK_3: case TK_4: controls.upgrade = key - TK_1 + 1; break;
    case TK_KP_1: case TK_KP_2: case TK_KP_3: case TK_KP_4: controls.upgrade = key - TK_KP_1 + 1; break;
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
  GameInput controls = flight_controls(input);
  enum Phase before = game->flight.phase;
  game_update(game, &controls, dt, audio, trace);
  ghost_step(game->ghost, &game->flight, before);
}

int game_load_ghost(Game *game, const TitanAllocator *allocator, FILE *file) {
  if (game->ghost)
    return 0;
  game->ghost = ghost_load(file, game->flight.seed, allocator);
  return game->ghost != NULL;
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
  const Ghost *ghost = ghost_matches(game->ghost, &game->flight) ? game->ghost : NULL;
  flight_draw(&game->flight, ghost, width, height);
  return CURSOR_SYSTEM;
}
