#ifndef TITAN_TEXT_H
#define TITAN_TEXT_H

#include "titan_math.h"

// Borrowed for game_draw only. Scratch space holds a multiple of six vertices.
// Submit consumes the triangles immediately, with the current transform and tint.
typedef struct {
  Vec2 *vertices;
  int capacity;
  void *context;
  void (*submit)(void *context, int count);
} TextBatch;

#endif
