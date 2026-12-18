#include "game.h"
#include "flight.h"

#ifndef GAME_SPEED
#define GAME_SPEED 1
#endif

struct Game {
  PhysicsWorld *world;
  Flight flight;
};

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

void game_update(Game *game, const GameInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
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

void game_draw(const Game *game, int width, int height) {
  flight_draw(&game->flight, width, height);
}
