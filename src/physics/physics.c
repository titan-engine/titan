#include "physics.h"
#include <math.h>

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

static int advance(float *p, float *v, float dt, float limit, int low, int high) {
  *p += *v * dt;
  if (fabsf(*p) > limit) {
    *p = copysignf(limit, *p);
    *v = -copysignf(fabsf(*v) * 0.85f, *p);
    return *p < 0 ? low : high;
  }
  return 0;
}

int physics_move(Body2D *body, float dt, float half_width, float half_height) {
  int x = advance(&body->x, &body->vx, dt, half_width - body->radius, WALL_LEFT, WALL_RIGHT);
  int y = advance(&body->y, &body->vy, dt, half_height - body->radius, WALL_BOTTOM, WALL_TOP);
  return x | y;
}

// Separate overlapping circles and apply a normal impulse. Mass scales with area.
int physics_contact(Body2D *a, Body2D *b) {
  float x = b->x - a->x, y = b->y - a->y;
  float distance = sqrtf(x*x + y*y), reach = a->radius + b->radius;
  if (distance >= reach)
    return 0;
  x = distance > 0 ? x / distance : 1;
  y = distance > 0 ? y / distance : 0;
  float ma = a->radius * a->radius, mb = b->radius * b->radius;
  float wa = mb / (ma + mb), wb = 1 - wa;
  float overlap = reach - distance;
  a->x -= x * overlap * wa;
  a->y -= y * overlap * wa;
  b->x += x * overlap * wb;
  b->y += y * overlap * wb;
  float impulse = 1.8f * fmaxf(0, (a->vx - b->vx)*x + (a->vy - b->vy)*y);
  a->vx -= x * impulse * wa;
  a->vy -= y * impulse * wa;
  b->vx += x * impulse * wb;
  b->vy += y * impulse * wb;
  return 1;
}
