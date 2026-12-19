#ifndef TITAN_PARTICLES_H
#define TITAN_PARTICLES_H

// Keep the array and write cursor in the game instance. Zero initializes
// an empty pool; no allocations or references into a reloadable image.
typedef struct {
  float x, y, vx, vy, life; // World units, units/second and seconds remaining.
} Particle;

// Constant work per emission, even at saturation. Replace in emission order
// rather than searching for dead slots. Use only for expendable effects.
static inline void particles_emit(Particle *slots, int capacity, int *next, Particle p) {
  if (capacity <= 0)
    return;
  slots[*next] = p;
  *next = (*next + 1) % capacity;
}

static inline void particle_step(Particle *p, float dt) {
  p->x += p->vx * dt;
  p->y += p->vy * dt;
  p->life -= dt;
}

// Advance once per active fixed step. Render only slots with life > 0.
static inline void particles_step(Particle *slots, int capacity, float dt) {
  for (int i = 0; i < capacity; i++)
    if (slots[i].life > 0)
      particle_step(&slots[i], dt);
}

#endif
