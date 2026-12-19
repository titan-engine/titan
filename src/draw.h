#ifndef TITAN_DRAW_H
#define TITAN_DRAW_H

// OpenGL helpers compiled into the caller. The caller owns
// lighting, depth testing and blending. Colors are 0xRRGGBB.
#include "viewport.h"
#include "text.h"
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif
#include <limits.h>
#include <string.h>

typedef Vec3 DrawPoint;

// Fit a centered, Y-up world to the drawable and reset the modelview.
// Return zero without touching GL when there is no drawable projection.
static inline int draw_ortho(int width, int height, float world_width, float world_height,
                             float near_z, float far_z) {
  Vec2 half = viewport_half_extents(width, height, world_width, world_height);
  if (!half.x || !half.y)
    return 0;
  glViewport(0, 0, width, height);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrtho(-half.x, half.x, -half.y, half.y, near_z, far_z);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  return 1;
}

// Put the local origin at p and point +X along dir. Pair with glPopMatrix().
static inline void draw_push_facing(Vec2 p, Vec2 dir) {
  glPushMatrix();
  glTranslatef(p.x, p.y, 0);
  glRotatef(atan2f(dir.y, dir.x) * (360 / TITAN_TAU), 0, 0, 1);
}

static inline void draw_tint(unsigned rgb, float alpha) {
  glColor4f((rgb >> 16) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha);
}

// Emit into an open GL_QUADS batch, using the current tint.
static inline void draw_quad(float x, float y, float w, float h) {
  glVertex2f(x, y); glVertex2f(x+w, y);
  glVertex2f(x+w, y+h); glVertex2f(x, y+h);
}

// Center and half-extents, also emitted into an open GL_QUADS batch.
static inline void draw_diamond_quad(float x, float y, float rx, float ry) {
  glVertex2f(x-rx, y); glVertex2f(x, y+ry);
  glVertex2f(x+rx, y); glVertex2f(x, y-ry);
}

static inline void draw_rect(float x, float y, float w, float h) {
  glBegin(GL_QUADS);
  draw_quad(x, y, w, h);
  glEnd();
}

static inline void draw_glow(float x, float y, float r, unsigned color, float intensity) {
  glBegin(GL_TRIANGLE_FAN);
  draw_tint(color, intensity);
  glVertex2f(x, y);
  draw_tint(color, 0);
  Vec2 center = v2(x, y);
  for (int i = 0; i <= 48; i++) {
    Vec2 p = v2_add_scaled(center, v2_dir(i * (TITAN_TAU / 48)), r);
    glVertex2f(p.x, p.y);
  }
  glEnd();
}

// Emit into an open GL_TRIANGLES batch. Enable GL_NORMALIZE for lighting.
static inline void draw_triangle(DrawPoint a, DrawPoint b, DrawPoint c, unsigned color) {
  Vec3 n = v3_cross(v3_sub(b, a), v3_sub(c, a));
  glNormal3f(n.x, n.y, n.z);
  draw_tint(color, 1);
  glVertex3f(a.x, a.y, a.z);
  glVertex3f(b.x, b.y, b.z);
  glVertex3f(c.x, c.y, c.z);
}

enum { DRAW_GLYPH_WIDTH = 5, DRAW_GLYPH_ADVANCE = 7 };

static inline float draw_text_width(float size, const char *s) {
  size_t n = strlen(s);
  return n ? ((n-1)*DRAW_GLYPH_ADVANCE + DRAW_GLYPH_WIDTH) * size : 0;
}

// Top-left origin, Y up, size per pixel. Each byte gets one cell; spaces
// and unsupported bytes have blank glyphs. Low bit is the top of a column.
static inline void draw_text(const TextBatch *batch, float x, float y, float size, unsigned color, const char *s) {
  static const unsigned char glyphs[UCHAR_MAX+1][DRAW_GLYPH_WIDTH] = {
    ['A'] = {126,9,9,9,126},    ['B'] = {127,73,73,73,54},  ['C'] = {62,65,65,65,34},
    ['D'] = {127,65,65,34,28},  ['E'] = {127,73,73,73,65},  ['F'] = {127,9,9,9,1},
    ['G'] = {62,65,73,73,122},  ['H'] = {127,8,8,8,127},    ['I'] = {65,65,127,65,65},
    ['J'] = {32,64,65,63,1},    ['K'] = {127,8,20,34,65},   ['L'] = {127,64,64,64,64},
    ['M'] = {127,2,12,2,127},   ['N'] = {127,4,8,16,127},   ['O'] = {62,65,65,65,62},
    ['P'] = {127,9,9,9,6},      ['Q'] = {62,65,81,33,94},   ['R'] = {127,9,25,41,70},
    ['S'] = {38,73,73,73,50},   ['T'] = {1,1,127,1,1},      ['U'] = {63,64,64,64,63},
    ['V'] = {31,32,64,32,31},   ['W'] = {127,32,24,32,127}, ['X'] = {99,20,8,20,99},
    ['Y'] = {3,4,120,4,3},      ['Z'] = {97,81,73,69,67},
    ['0'] = {62,81,73,69,62},   ['1'] = {0,66,127,64,0},    ['2'] = {66,97,81,73,70},
    ['3'] = {34,65,73,73,54},   ['4'] = {24,20,18,127,16},  ['5'] = {39,69,69,69,57},
    ['6'] = {62,73,73,73,48},   ['7'] = {1,113,9,5,3},      ['8'] = {54,73,73,73,54},
    ['9'] = {6,73,73,73,62},    ['/'] = {64,32,8,2,1},      ['-'] = {8,8,8,8,8},
    ['.'] = {0,0,96,96,0},      ['+'] = {8,8,62,8,8},        ['%'] = {67,35,8,98,97},
  };
  draw_tint(color, 1);
  int count = 0;
  if (!batch)
    glBegin(GL_QUADS);
  for (; *s; s++, x += size*DRAW_GLYPH_ADVANCE) {
    const unsigned char *glyph = glyphs[(unsigned char)*s];
    for (int i = 0; i < DRAW_GLYPH_WIDTH; i++) {
      for (int j = 0; j < 7; j++) {
        if (!(glyph[i] & (1 << j)))
          continue;
        float left = x + size*i, top = y - size*j;
        if (!batch) {
          draw_quad(left, top, size, -size);
          continue;
        }
        Vec2 *v = batch->vertices + count;
        v[0] = v2(left, top);
        v[1] = v2(left + size, top);
        v[2] = v2(left + size, top - size);
        v[3] = v[0];
        v[4] = v[2];
        v[5] = v2(left, top - size);
        count += 6;
        if (count == batch->capacity) {
          batch->submit(batch->context, count);
          count = 0;
        }
      }
    }
  }
  if (!batch)
    glEnd();
  else if (count)
    batch->submit(batch->context, count);
}

static inline void draw_text_centered(const TextBatch *batch, float x, float y, float size, unsigned color, const char *s) {
  draw_text(batch, x - 0.5f*draw_text_width(size, s), y, size, color, s);
}

#endif
