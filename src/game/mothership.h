#ifndef TITAN_MOTHERSHIP_H
#define TITAN_MOTHERSHIP_H

#include "src/draw.h"

#include <math.h>
#include <string.h>

// A chamfered armor plate, seen from +Z. Emit into the lit triangle batch.
static inline void carrier_plate(float left, float right, float y, float half, float z,
                                 float bevel, unsigned paint) {
  float b = bevel, bottom = y-half, top = y+half;
  DrawPoint rim[] = {
    {left+2*b,bottom,z-b}, {right-2*b,bottom,z-b}, {right,bottom+2*b,z-b}, {right,top-2*b,z-b},
    {right-2*b,top,z-b}, {left+2*b,top,z-b}, {left,top-2*b,z-b}, {left,bottom+2*b,z-b},
  };
  DrawPoint cap[] = {
    {left+2*b,bottom+b,z}, {right-2*b,bottom+b,z}, {right-b,bottom+2*b,z}, {right-b,top-2*b,z},
    {right-2*b,top-b,z}, {left+2*b,top-b,z}, {left+b,top-2*b,z}, {left+b,bottom+2*b,z},
  };
  for (int i = 0; i < 8; i++) {
    int j = (i+1)%8;
    draw_triangle(rim[i], rim[j], cap[j], paint);
    draw_triangle(rim[i], cap[j], cap[i], paint);
    if (i > 0 && i < 7)
      draw_triangle(cap[0], cap[i], cap[j], paint);
  }
}

#define CARRIER_DRIVE_Y 1.84f

// Sweep a shallow, ridged fairing along each drive. Each station sets
// the finish of the panel between it and the preceding station.
static inline void carrier_drive(int side) {
  static const struct { float x, y, radius, z; unsigned paint; } sections[] = {
    {-3.67f,CARRIER_DRIVE_Y,0.38f,0.25f,0},
    {-3.54f,1.84f,0.49f,0.37f,0x54637b},
    {-3.40f,1.84f,0.49f,0.37f,0x344256},
    {-3.19f,1.84f,0.41f,0.30f,0x798897},
    {-3.08f,1.84f,0.59f,0.48f,0x364862},
    {-2.83f,1.89f,0.76f,0.65f,0xff8822},
    {-1.85f,1.97f,0.93f,0.82f,0xeb6d1d},
    {-1.72f,1.97f,0.93f,0.82f,0x192940},
    {-1.56f,1.97f,0.93f,0.82f,0xe6e1ce},
    {-1.47f,1.97f,0.93f,0.82f,0x38435b},
    {-0.63f,1.89f,0.68f,0.60f,0xe6e1ce},
    {-0.22f,1.84f,0.44f,0.39f,0x667796},
  };
  DrawPoint last[5];
  for (unsigned i = 0; i < sizeof(sections)/sizeof(sections[0]); i++) {
    float x = sections[i].x, y = side*sections[i].y, r = sections[i].radius, z = sections[i].z;
    DrawPoint row[] = {{x,y-r,z-0.48f}, {x,y-0.62f*r,z-0.12f}, {x,y,z},
                       {x,y+0.62f*r,z-0.12f}, {x,y+r,z-0.48f}};
    if (i) {
      for (int j = 0; j < 4; j++) {
        draw_triangle(last[j],row[j],row[j+1],sections[i].paint);
        draw_triangle(last[j],row[j+1],last[j+1],sections[i].paint);
      }
    }
    memcpy(last, row, sizeof(row));
  }
  // Cooling fins belong to the fixed drive, not the sliding clamp.
  for (int i = 0; i < 4; i++) {
    float x = -2.74f + 0.20f*i;
    carrier_plate(x,x+0.12f,side*CARRIER_DRIVE_Y,0.33f,0.74f+0.04f*i,0.025f,0x22334b);
  }
}

static inline float carrier_arm(int side, float closure) {
  return side*(CARRIER_DRIVE_Y - 0.66f*closure);
}

static inline void carrier_hull(float closure) {
  const unsigned steel = 0x536889, iron = 0x22334b, paint = 0xff8a26, bone = 0xe6e1ce;
  glBegin(GL_TRIANGLES);
  // Recessed flight deck and transverse spine.
  carrier_plate(-1.78f,1.67f,0,1.43f,0,0.18f,steel);
  carrier_plate(-1.56f,1.52f,0,1.24f,0.05f,0.10f,0x18283c);
  carrier_plate(-3.11f,-1.23f,0,2.25f,0.22f,0.33f,iron);
  for (int side = -1; side <= 1; side += 2) {
    carrier_drive(side);
    // The striped jaws slide on fixed rails attached to the drives.
    carrier_plate(-0.58f,1.42f,side*CARRIER_DRIVE_Y,0.46f,0.27f,0.13f,iron);
    carrier_plate(-0.47f,1.21f,side*CARRIER_DRIVE_Y,0.19f,0.45f,0.08f,steel);
    carrier_plate(0.27f,0.65f,side*1.53f,0.62f,0.23f,0.06f,steel);
    carrier_plate(0.36f,0.56f,side*1.53f,0.57f,0.28f,0.04f,bone);
    float y = carrier_arm(side, closure);
    carrier_plate(0.13f,1.74f,y,0.62f,0.56f,0.21f,paint);
    carrier_plate(1.34f,1.89f,y,0.47f,0.64f,0.10f,bone);
    // Slim guides along the inner walls and recessed deck tracks.
    carrier_plate(-1.40f,1.63f,side*1.17f,0.11f,0.50f,0.05f,iron);
    carrier_plate(0.74f,1.55f,side*0.79f,0.09f,0.09f,0.04f,steel);
    carrier_plate(-2.88f,-0.85f,side*2.71f,0.18f,0.36f,0.08f,iron);
  }
  // Raised wheelhouse with a wraparound observation slit.
  carrier_plate(-3.27f,-0.98f,0,1.21f,0.64f,0.34f,steel);
  carrier_plate(-3.53f,-2.91f,-0.24f,0.46f,0.73f,0.13f,iron);
  carrier_plate(-3.37f,-3.15f,-0.24f,0.34f,0.80f,0.05f,steel);
  carrier_plate(-2.85f,-1.17f,0,0.85f,0.91f,0.21f,iron);
  carrier_plate(-3.04f,-1.66f,0,0.75f,1.06f,0.20f,bone);
  carrier_plate(-3.74f,-2.60f,0.56f,0.07f,0.89f,0.03f,steel);
  carrier_plate(-3.32f,-2.73f,0.56f,0.19f,1.12f,0.07f,paint);
  glEnd();
}

static inline void carrier_markings(float time, int docking_ready, float closure) {
  draw_text_centered(-2.35f,0.18f,0.052f,0x243147,"07");
  draw_glow(-3.73f,0.56f,0.18f,0xff6345,0.65f);
  draw_tint(0xff9984,1);
  draw_rect(-3.78f,0.51f,0.10f,0.10f);
  int locked = closure >= 1;
  unsigned signal = locked ? 0xbeffeb : docking_ready ? 0x47ffc5 : 0xff6042;
  for (int side = -1; side <= 1; side += 2) {
    draw_glow(-3.61f,side*CARRIER_DRIVE_Y,0.64f,0x4ab4ff,0.55f);
    draw_tint(0x85e2ff, 1);
    draw_rect(-3.67f,side*CARRIER_DRIVE_Y-0.28f,0.08f,0.56f);
    float arm = carrier_arm(side, closure);
    // Hazard stripes on the two grab arms.
    draw_tint(0x1b2537, 1);
    glBegin(GL_QUADS);
    for (int i = 0; i < 3; i++) {
      float u = 0.46f + i*0.24f;
      glVertex2f(u,arm-side*0.33f); glVertex2f(u+0.13f,arm-side*0.33f);
      glVertex2f(u+0.41f,arm+side*0.33f); glVertex2f(u+0.28f,arm+side*0.33f);
    }
    glEnd();
    draw_tint(0x122334,1);
    draw_rect(1.53f,arm-0.27f,0.26f,0.54f);
    draw_glow(1.66f,arm,0.64f,signal,0.55f);
    draw_tint(signal, 1);
    draw_rect(1.58f,arm-0.22f,0.16f,0.44f);
    for (int i = 0; i < 5; i++) {
      float light = docking_ready ? 0.68f + 0.32f*sinf(time*6+i*1.3f) : 0.33f;
      draw_tint(signal, light*(1-closure));
      draw_rect(-1.09f+0.55f*i,side*1.17f-0.041f,0.40f,0.082f);
    }
  }
  draw_tint(0x8be4ff,1);
  for (int i = -3; i <= 3; i++)
    draw_rect(-1.63f-(i*i)*0.024f,i*0.19f-0.07f,0.15f,0.14f);

  // Broken pad ring. A stop cross becomes two inward-running chevrons.
  draw_glow(0,0,1.26f,signal,docking_ready ? 0.26f : 0.09f);
  draw_tint(signal,docking_ready ? 1-closure : 0.40f);
  glBegin(GL_QUADS);
  for (int i = 0; i < 32; i++) {
    if (i%8 == 0 || i%8 == 7)
      continue;
    float a = i*(6.283185307f/32), b = (i+1)*(6.283185307f/32);
    glVertex2f(0.80f*cosf(a),0.80f*sinf(a)); glVertex2f(0.90f*cosf(a),0.90f*sinf(a));
    glVertex2f(0.90f*cosf(b),0.90f*sinf(b)); glVertex2f(0.80f*cosf(b),0.80f*sinf(b));
  }
  for (int side = -1; side <= 1; side += 2) {
    if (docking_ready) {
      for (int i = 0; i < 2; i++) {
        float u = 1.15f + i*0.46f;
        draw_tint(signal,(1-closure)*(0.78f+0.22f*sinf(time*6+i*1.3f)));
        glVertex2f(u,0); glVertex2f(u+0.18f,0);
        glVertex2f(u+0.50f,side*0.38f); glVertex2f(u+0.32f,side*0.38f);
      }
    } else {
      draw_tint(signal,0.94f);
      glVertex2f(-0.43f,side*0.32f); glVertex2f(-0.32f,side*0.43f);
      glVertex2f(0.43f,-side*0.32f); glVertex2f(0.32f,-side*0.43f);
    }
  }
  glEnd();
}

// Draw in the lit, depth-tested model pass. (x,y) is the landing target;
// the hull spans [-3.78,1.89] x [-2.9,2.9] around it, open toward +X.
static inline void mothership_draw(float x, float y, float time, int docking_ready, float closure) {
  glPushMatrix();
  glTranslatef(x, y, -3.2f);
  carrier_hull(closure);
  // Keep even the light cues below ships crossing the deck.
  glDisable(GL_LIGHTING);
  glDepthMask(GL_FALSE);
  glTranslatef(0,0,1.2f);
  carrier_markings(time, docking_ready, closure);
  glDepthMask(GL_TRUE);
  glEnable(GL_LIGHTING);
  glPopMatrix();
}

#endif
