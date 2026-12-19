#include "src/game/game.h"
#include "flight.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#ifndef GAME_SPEED
#define GAME_SPEED 1
#endif

struct Game {
  PhysicsWorld *world;
  Flight flight;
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

// Translate relative navigation into the same absolute toggle as a number
// key. Only the consumed choice goes on disk, never a device or menu cursor.
static int shipyard_choice(const Flight *f, const TitanButton *buttons) {
  if (f->phase != RECOVERED || f->sector == SECTORS || f->dock_time < DOCK_RESULTS)
    return NONE;
  if (buttons[PAD_B].pressed)
    return f->selected;
  int direction = buttons[PAD_DOWN].pressed - buttons[PAD_UP].pressed;
  if (!direction)
    return NONE;
  int id = f->selected;
  do {
    id = (id + direction + UPGRADE_COUNT) % UPGRADE_COUNT;
    if (id == NONE)
      return f->selected; // Cycle through launch without a purchase.
  } while (!can_buy(f, id));
  return id;
}

GameInput flight_controls(const TitanInput *input, const Flight *flight) {
  if (input->focus_lost)
    return (GameInput){.focus_lost = 1};
  const TitanButton *keys = input->keys, *pad = input->pad.buttons;
  int left = keys[TK_A].held || keys[TK_LEFT].held;
  int right = keys[TK_D].held || keys[TK_RIGHT].held;
  GameInput controls = {
    .turn = left || right ? left - right : 0.f - input->pad.left_x,
    .thrust = keys[TK_W].held || keys[TK_UP].held ? 1 : input->pad.rt,
    .brake = keys[TK_S].held || keys[TK_DOWN].held ? 1 : input->pad.lt,
    .fire = keys[TK_SPACE].held || keys[TK_SPACE].pressed || pad[PAD_RB].held || pad[PAD_RB].pressed,
    .pause = pad[PAD_START].pressed, .restart = pad[PAD_X].pressed,
    .new_run = pad[PAD_Y].pressed, .advance = pad[PAD_A].pressed,
    .upgrade = shipyard_choice(flight, pad),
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
  GameInput controls = flight_controls(input, &game->flight);
  game_update(game, &controls, dt, audio, trace);
}

int game_trace_format(const Game *game, uint32_t *seed) {
  *seed = game->flight.seed;
  return *seed ? 10 : 1;
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  GameInput input = {0};
  int analog = game->flight.seed && !strncmp(line, "F10 ", 4);
  if (analog)
    line += 4;
  const char *space = " \t\r\v\f";
  line += strspn(line, space);
  float *axes[] = {&input.turn, &input.thrust, &input.brake};
  char *end;
  for (int i = 0; i < 3; i++) {
    errno = 0;
    float value = analog ? strtof(line, &end) : (float)strtol(line, &end, 10);
    if (end == line || errno || !*end || !strchr(space, *end) || !(value >= (i ? 0 : -1) && value <= 1))
      return 0;
    *axes[i] = value;
    line = end + strspn(end, space);
  }
  int *fields[] = {&input.fire, &input.pause, &input.restart, &input.focus_lost,
                   &input.new_run, &input.advance, &input.upgrade};
  // V1 uses the original field. Seeded V2 rows omit V3's final upgrade key.
  int count = game->flight.seed ? 7 : 4;
  for (int i = 0; i < count; i++) {
    int *field = fields[i];
    if (!analog && !*line && field == &input.upgrade)
      break;
    long value = strtol(line, &end, 10);
    if (end == line || (*end && !strchr(space, *end)) ||
        value < 0 || value > (field == &input.upgrade ? JETS : 1))
      return 0;
    *field = (int)value;
    line = end + strspn(end, space);
  }
  if (*line)
    return 0;
  game_update(game, &input, dt, NULL, trace);
  return 1;
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer, int pad_hints) {
  (void)pointer;
  flight_draw(&game->flight, width, height, pad_hints);
  return CURSOR_SYSTEM;
}
