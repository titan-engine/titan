#include "game.h"
#include "src/physics/physics.h"

#ifndef GAME_SPEED
#define GAME_SPEED 1
#endif

struct Game {
  PhysicsWorld *world;
};

Game *game_create(const TitanAllocator *allocator) {
  Game *game = allocator->allocate(sizeof(*game));
  if (!game)
    return NULL;
  game->world = physics_create(allocator);
  if (!game->world) {
    allocator->release(game);
    return NULL;
  }
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
  physics_destroy(game->world, allocator);
  allocator->release(game);
}

uint64_t game_tick(Game *game, uint64_t step) {
  return physics_step(game->world, step * GAME_SPEED);
}
