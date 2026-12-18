#ifndef TITAN_RANDOM_H
#define TITAN_RANDOM_H

#include <stdint.h>

// Explicit, independent streams. Integer arithmetic makes the sequence the
// same across compilers and avoids process-global state across hot swaps.
static inline uint32_t random_u32(uint32_t *state) {
  *state = *state * 1664525u + 1013904223u;
  return *state;
}

// Map to [0, limit) using the high bits, without floating-point rounding.
static inline uint32_t random_below(uint32_t *state, uint32_t limit) {
  return (uint32_t)(((uint64_t)random_u32(state) * limit) >> 32);
}

static inline float random_unit(uint32_t *state) {
  return (random_u32(state) >> 8) / 16777216.0f;
}

#endif
