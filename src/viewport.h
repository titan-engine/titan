#ifndef TITAN_VIEWPORT_H
#define TITAN_VIEWPORT_H

#include "titan_math.h"

// Pixels per world unit, fitting the whole rectangle without stretching it.
static inline float viewport_scale(int width, int height, float world_width, float world_height) {
  if (width <= 0 || height <= 0 || !(world_width > 0 && world_height > 0))
    return 0;
  return fminf(width / world_width, height / world_height);
}

// Drawable pixels from top left to centered, Y-up world coordinates. A
// minimized drawable has no inverse projection; fall back to the origin.
static inline Vec2 viewport_world(int width, int height, float world_width, float world_height, Vec2 pixel) {
  float scale = viewport_scale(width, height, world_width, world_height);
  if (!scale)
    return v2(0, 0);
  return v2((pixel.x - width*0.5f) / scale, (height*0.5f - pixel.y) / scale);
}

// The top-right drawable corner gives both half-extents of the centered
// projection, including any extra space beyond the fitted rectangle.
static inline Vec2 viewport_half_extents(int width, int height, float world_width, float world_height) {
  return viewport_world(width, height, world_width, world_height, v2(width, 0));
}

#endif
