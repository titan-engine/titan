#ifndef TITAN_DEBUG_DRAW_H
#define TITAN_DEBUG_DRAW_H

#ifndef NDEBUG
#include "draw.h"

// Draw on the caller's XY plane, between the scene and HUD. No camera,
// persistent GL objects or queued commands to invalidate on a hot swap.
enum {
  DEBUG_BODY = 0x64ff83, DEBUG_VELOCITY = 0x22edff, DEBUG_ZONE = 0xffdf38,
  DEBUG_TARGET = 0xff69e4, DEBUG_PATH = 0xffffff, DEBUG_HOSTILE = 0xff7846,
};

static inline void debug_begin(void) {
  glPushAttrib(GL_ENABLE_BIT | GL_LINE_BIT | GL_CURRENT_BIT | GL_LIGHTING_BIT);
  glDisable(GL_LIGHTING);
  glDisable(GL_COLOR_MATERIAL);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_BLEND);
  glLineWidth(2);
}

static inline void debug_end(void) {
  glPopAttrib();
}

static inline void debug_line(Vec2 a, Vec2 b, unsigned color) {
  draw_tint(color, 1);
  glBegin(GL_LINES);
  glVertex2f(a.x, a.y);
  glVertex2f(b.x, b.y);
  glEnd();
}

static inline void debug_box(float left, float bottom, float right, float top, unsigned color) {
  draw_tint(color, 1);
  glBegin(GL_LINE_LOOP);
  draw_quad(left, bottom, right-left, top-bottom);
  glEnd();
}

static inline void debug_circle(Vec2 center, float radius, unsigned color) {
  draw_tint(color, 1);
  glBegin(GL_LINE_LOOP);
  for (int i = 0; i < 64; i++) {
    Vec2 p = v2_add_scaled(center, v2_dir(i * (TITAN_TAU / 64)), radius);
    glVertex2f(p.x, p.y);
  }
  glEnd();
}

static inline void debug_arrow(Vec2 start, Vec2 tip, unsigned color) {
  Vec2 delta = v2_sub(tip, start);
  float length = v2_len(delta);
  if (!length)
    return;
  Vec2 head = v2_scale(delta, fminf(0.5f, 0.18f / length));
  Vec2 base = v2_sub(tip, head), side = v2(-head.y, head.x);
  debug_line(start, tip, color);
  debug_line(tip, v2_add_scaled(base, side, 0.6f), color);
  debug_line(tip, v2_add_scaled(base, side, -0.6f), color);
}

static inline void debug_velocity(Vec2 pos, Vec2 velocity) {
  debug_arrow(pos, v2_add_scaled(pos, velocity, 0.5f), DEBUG_VELOCITY);
}
#endif
#endif
