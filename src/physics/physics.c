#include "physics.h"

#ifndef PHYSICS_SCALE
#define PHYSICS_SCALE 1
#endif

struct PhysicsWorld {
  uint64_t counter;
};

PhysicsWorld *physics_create(const TitanAllocator *allocator) {
  PhysicsWorld *world = allocator->allocate(sizeof(*world));
  if (world)
    world->counter = 0;
  return world;
}

void physics_destroy(PhysicsWorld *world, const TitanAllocator *allocator) {
  allocator->release(world);
}

uint64_t physics_step(PhysicsWorld *world, uint64_t step) {
  world->counter += step * PHYSICS_SCALE;
  return world->counter;
}
