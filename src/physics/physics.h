#ifndef TITAN_PHYSICS_H
#define TITAN_PHYSICS_H

#include "titan.h"
#include <stdint.h>

// Bump whenever a new implementation cannot use existing PhysicsWorlds.
#ifndef TITAN_PHYSICS_STATE_VERSION
#define TITAN_PHYSICS_STATE_VERSION 1
#endif

typedef struct PhysicsWorld PhysicsWorld;

typedef struct {
  float x, y, vx, vy, radius;
} Body2D;

TITAN_API void physics_move(Body2D *body, float dt, float half_width, float half_height);
TITAN_API int physics_contact(Body2D *a, Body2D *b);

TITAN_API PhysicsWorld *physics_create(const TitanAllocator *allocator);
TITAN_API void physics_destroy(PhysicsWorld *world, const TitanAllocator *allocator);
TITAN_API uint64_t physics_step(PhysicsWorld *world, uint64_t step);

#endif
