#include "physics.h"
#include "src/titan_math.h"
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
    float normal = copysignf(1.0f, *p);
    *p = normal * limit;
    if (*v * normal > 0) {
      *v *= -0.85f;
      return normal < 0 ? low : high;
    }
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
  Vec2 delta = v2(b->x - a->x, b->y - a->y);
  float distance = v2_len(delta), reach = a->radius + b->radius;
  if (distance >= reach)
    return 0;
  Vec2 n = distance > 0 ? v2(delta.x / distance, delta.y / distance) : v2(1, 0);
  float ma = a->radius * a->radius, mb = b->radius * b->radius;
  float wa = mb / (ma + mb), wb = 1 - wa;
  float overlap = reach - distance;
  a->x -= n.x * overlap * wa;
  a->y -= n.y * overlap * wa;
  b->x += n.x * overlap * wb;
  b->y += n.y * overlap * wb;
  Vec2 relative = v2(a->vx - b->vx, a->vy - b->vy);
  float impulse = 1.8f * fmaxf(0, v2_dot(relative, n));
  a->vx -= n.x * impulse * wa;
  a->vy -= n.y * impulse * wa;
  b->vx += n.x * impulse * wb;
  b->vy += n.y * impulse * wb;
  return 1;
}
