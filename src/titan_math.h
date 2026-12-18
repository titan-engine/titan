#ifndef TITAN_MATH_H
#define TITAN_MATH_H

#include <math.h>

#define TITAN_TAU 6.283185307f

typedef struct { float x, y; } Vec2;
typedef struct { float x, y, z; } Vec3;

static inline float clampf(float x, float lo, float hi) {
  return fminf(hi, fmaxf(lo, x));
}

static inline float lerpf(float a, float b, float t) {
  return a + (b - a)*t;
}

static inline float smooth01(float t) {
  t = clampf(t, 0, 1);
  return t*t*(3 - 2*t);
}

static inline Vec2 v2(float x, float y) {
  return (Vec2){x, y};
}

static inline Vec2 v2_dir(float radians) {
  return v2(cosf(radians), sinf(radians));
}

static inline Vec2 v2_sub(Vec2 a, Vec2 b) {
  return v2(a.x - b.x, a.y - b.y);
}

static inline Vec2 v2_scale(Vec2 v, float s) {
  return v2(v.x*s, v.y*s);
}

static inline Vec2 v2_add_scaled(Vec2 p, Vec2 v, float s) {
  return v2(p.x + v.x*s, p.y + v.y*s);
}

static inline float v2_dot(Vec2 a, Vec2 b) {
  return a.x*b.x + a.y*b.y;
}

static inline float v2_cross(Vec2 a, Vec2 b) {
  return a.x*b.y - a.y*b.x;
}

static inline float v2_len_sq(Vec2 v) {
  return v2_dot(v, v);
}

static inline float v2_len(Vec2 v) {
  return sqrtf(v2_len_sq(v));
}

// Includes the rim. Use a strict squared-distance test for open ranges.
static inline int v2_in_circle(Vec2 point, Vec2 center, float radius) {
  return v2_len_sq(v2_sub(point, center)) <= radius*radius;
}

// Delta points from a to b. Overlap is positive inside the combined radii,
// zero at tangency and negative apart. Callers choose how to normalize delta.
typedef struct { Vec2 delta; float distance, overlap; } CircleContact;

static inline CircleContact v2_circle_contact(Vec2 a, Vec2 b, float reach) {
  Vec2 delta = v2_sub(b, a);
  float distance = v2_len(delta);
  return (CircleContact){delta, distance, reach - distance};
}

static inline Vec3 v3_sub(Vec3 a, Vec3 b) {
  return (Vec3){a.x - b.x, a.y - b.y, a.z - b.z};
}

static inline float v3_dot(Vec3 a, Vec3 b) {
  return a.x*b.x + a.y*b.y + a.z*b.z;
}

static inline Vec3 v3_cross(Vec3 a, Vec3 b) {
  return (Vec3){a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}

#endif
