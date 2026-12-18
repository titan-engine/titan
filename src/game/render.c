// Prototype art for Drift Salvage. The meshes are generated in model space;
// no GPU resources or addresses inside this image outlive a draw call.
#include "flight.h"

#include <GL/gl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define TAU 6.283185307f
#define ICE 0x7afff4
#define GOLD 0xffbd56
#define WHITE 0xe9f7ff

typedef struct { float x, y, z; } Point;

static void tint(unsigned rgb, float alpha) {
  glColor4f((rgb >> 16) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha);
}

static void rect(float x, float y, float w, float h) {
  glBegin(GL_QUADS);
  glVertex2f(x, y); glVertex2f(x+w, y);
  glVertex2f(x+w, y+h); glVertex2f(x, y+h);
  glEnd();
}

static void glow(float x, float y, float r, unsigned color, float intensity) {
  glBegin(GL_TRIANGLE_FAN);
  tint(color, intensity);
  glVertex2f(x, y);
  tint(color, 0);
  for (int i = 0; i <= 48; i++) {
    float a = i * (TAU / 48);
    glVertex2f(x + r*cosf(a), y + r*sinf(a));
  }
  glEnd();
}

static unsigned hash(unsigned v) {
  v ^= v >> 16;
  v *= 0x7feb352du;
  v ^= v >> 15;
  return v;
}

// A distant banded planet, dark on the underside with a sunlit limb.
static void planet(void) {
  glPushMatrix();
  glTranslatef(14, 11, 0);
  glRotatef(28, 0, 0, 1);
  glow(0, 0, 12, 0x3972bc, 0.6f);
  for (int i = 0; i < 180; i++) {
    glBegin(GL_TRIANGLE_STRIP);
    for (int j = 0; j <= 56; j++) {
      float a = j * (TAU / 112);
      for (int k = 0; k < 2; k++) {
        float b = (i+k-90) * (TAU / 360);
        float x = cosf(b)*cosf(a), y = sinf(b), z = cosf(b)*sinf(a);
        float light = fmaxf(0, -0.84f*x - 0.53f*y - 0.58f*z);
        float bands = 0.62f + 0.11f*sinf(y*38 + x*3) + 0.05f*sinf(b*106) + 0.12f*sinf(b*13);
        float rim = powf(1-z, 7) * light;
        glColor3f(0.026f + 0.13f*light*bands + 0.24f*rim,
                  0.048f + 0.26f*light*bands + 0.48f*rim,
                  0.106f + 0.44f*light*bands + 0.64f*rim);
        glVertex2f(8*x, 8*y);
      }
    }
    glEnd();
  }
  glPopMatrix();
}

static void space(float time) {
  glow(-9, -5, 15, 0x573274, 0.42f);
  glow(1, 1, 13, 0x183f59, 0.32f);
  glBegin(GL_QUADS);
  for (unsigned i = 0; i < 1650; i++) {
    float x = (hash(2*i) % 40000) * 0.001f - 20;
    float y = (hash(2*i+1) % 24000) * 0.001f - 12;
    float r = i % 23 == 0 ? 0.027f : 0.012f;
    tint(i % 3 ? 0xb3dbff : 0xffdaca, 0.44f + 0.28f*sinf(i + time));
    glVertex2f(x-r, y); glVertex2f(x, y+r); glVertex2f(x+r, y); glVertex2f(x, y-r);
  }
  glEnd();
  planet();
  tint(0x71bdd6, 0.27f);
  glBegin(GL_LINE_LOOP);
  glVertex2f(-FIELD_X,-FIELD_Y); glVertex2f(FIELD_X,-FIELD_Y);
  glVertex2f(FIELD_X,FIELD_Y); glVertex2f(-FIELD_X,FIELD_Y);
  glEnd();
  for (int side = -1; side <= 1; side += 2) {
    for (int i = -15; i <= 15; i++)
      rect(i, side*FIELD_Y, 0.025f, -side*(i%5 ? 0.07f : 0.18f));
    for (int i = -8; i <= 8; i++)
      rect(side*FIELD_X, i, -side*(i%5 ? 0.07f : 0.18f), 0.025f);
  }
}

// Use one normal per triangle for a faceted surface.
static void triangle(Point a, Point b, Point c, unsigned color) {
  float ux = b.x-a.x, uy = b.y-a.y, uz = b.z-a.z;
  float vx = c.x-a.x, vy = c.y-a.y, vz = c.z-a.z;
  glNormal3f(uy*vz-uz*vy, uz*vx-ux*vz, ux*vy-uy*vx);
  tint(color, 1);
  glVertex3f(a.x, a.y, a.z);
  glVertex3f(b.x, b.y, b.z);
  glVertex3f(c.x, c.y, c.z);
}

// Longitudinal diamond cross sections form hull, canopy, booms and exhausts.
static void hull(float x, float nose, float tail, float z, float front, float back,
                 float height, unsigned color) {
  Point a[4] = {{x+front,nose,z}, {x,nose,z+height}, {x-front,nose,z}, {x,nose,z-height}};
  Point b[4] = {{x+back,tail,z}, {x,tail,z+height}, {x-back,tail,z}, {x,tail,z-height}};
  glBegin(GL_TRIANGLES);
  for (int i = 0; i < 4; i++) {
    int j = (i+1)%4;
    triangle(a[i], b[j], b[i], color);
    triangle(a[i], a[j], b[j], color);
  }
  triangle(a[0], a[2], a[1], color);
  triangle(a[0], a[3], a[2], color);
  triangle(b[0], b[1], b[2], color);
  triangle(b[0], b[2], b[3], color);
  glEnd();
}

static void jet(float x, float y, float dx, float dy, float power) {
  if (power < 0.02f)
    return;
  float length = 0.52f * power;
  glow(x, y, 0.34f, 0x4bdfff, 0.75f * power);
  glBegin(GL_TRIANGLES);
  tint(WHITE, power);
  glVertex2f(x - dy*0.075f, y + dx*0.075f);
  glVertex2f(x + dy*0.075f, y - dx*0.075f);
  tint(ICE, 0);
  glVertex2f(x + dx*length, y + dy*length);
  glEnd();
}

static void ship(const Flight *f) {
  unsigned paint = f->shield > 0 && sinf(26*f->shield) > 0 ? 0xff6655 : WHITE;
  glPushMatrix();
  glTranslatef(f->ship.x, f->ship.y, 0);
  glRotatef(f->heading * (360 / TAU) - 90, 0, 0, 1);
  glRotatef(-f->bank * 28, 0, 1, 0);
  glDisable(GL_LIGHTING);
  glDepthMask(GL_FALSE);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  for (int side = -1; side <= 1; side += 2) {
    float x = side*0.43f;
    // Matched side jets translate the hull, opposing pairs turn it.
    jet(side*0.21f, 0.46f, side, 0, fminf(1, side*(f->brake_right + f->yaw_jet)));
    jet(side*0.76f, -0.46f, side, 0, fminf(1, side*(f->brake_right - f->yaw_jet)));
    jet(x, 0.26f, 0, 1, f->brake_forward);
    float drive = f->thrust + fmaxf(0, -f->brake_forward);
    float plume = 0.08f + drive * (1.05f + 0.14f*sinf(f->time*80));
    glow(x, -0.78f, 0.33f + plume*0.35f, 0x1defff, 0.28f + drive*0.45f);
    hull(x, -0.68f, -0.68f-plume, 0.08f, 0.13f, 0.005f, 0.01f, ICE);
  }
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDepthMask(GL_TRUE);
  glEnable(GL_LIGHTING);
  for (int side = -1; side <= 1; side += 2) {
    float x = side*0.43f;
    glBegin(GL_TRIANGLES);
    Point nose = {0, 0.75f, 0.08f}, tip = {side*0.83f, -0.62f, -0.08f};
    Point root = {0, -0.44f, 0.08f}, ridge = {x, -0.21f, 0.19f};
    if (side > 0) {
      triangle(nose, root, ridge, paint);
      triangle(nose, ridge, tip, 0x9cadbd);
      triangle(tip, ridge, root, 0x51637a);
    } else {
      triangle(nose, ridge, root, paint);
      triangle(nose, tip, ridge, 0x9cadbd);
      triangle(tip, root, ridge, 0x51637a);
    }
    glEnd();
    hull(x, 0.26f, -0.54f, 0.11f, 0.055f, 0.18f, 0.16f, 0xff6929);
    hull(x, -0.54f, -0.72f, 0.11f, 0.18f, 0.14f, 0.14f, 0x697b91);
    hull(x, -0.18f, -0.27f, 0.13f, 0.14f, 0.145f, 0.17f, paint);
  }
  hull(0, 1.13f, -0.55f, 0.13f, 0.035f, 0.33f, 0.19f, paint);
  hull(0, 0.59f, -0.22f, 0.32f, 0.035f, 0.18f, 0.13f, 0x143756);
  hull(0, 0.50f, 0.02f, 0.36f, 0.02f, 0.11f, 0.115f, 0x37dafd);
  glPopMatrix();
}

static Point vertex(int row, int col, unsigned seed) {
  if (row == 0 || row == 5)
    return (Point){0, 0, row ? 1 : -1};
  unsigned noise = hash(seed + row*10 + col%10);
  float angle = (col + 0.5f*(row%2)) * (TAU/10);
  float lat = (row - 2.5f) * (TAU/10);
  float r = 0.85f + 0.32f*(noise%256)/255;
  return (Point){r*cosf(lat)*cosf(angle), r*cosf(lat)*sinf(angle), r*sinf(lat)};
}

static void asteroid(const Rock *rock, unsigned seed) {
  const Body2D *b = &rock->body;
  glPushMatrix();
  glTranslatef(b->x, b->y, 0);
  glScalef(b->radius, b->radius, b->radius);
  glRotatef(rock->spin, 1, 0.4f, 0.7f);
  static const unsigned stone[] = {0x92899a,0x64667a,0x918796,0xa99ca2,0x736c7c,0x776b77};
  glBegin(GL_TRIANGLES);
  for (int row = 0; row < 5; row++) {
    for (int i = 0; i < 10; i++) {
      Point a = vertex(row, i, seed), b0 = vertex(row, i+1, seed);
      Point c = vertex(row+1, i, seed), d = vertex(row+1, i+1, seed);
      unsigned h = hash(seed + row*10+i);
      unsigned color = h%8 ? stone[h%6] : 0xff9f3c;
      if (row)
        triangle(a, b0, c, rock->flash > 0 ? WHITE : color);
      if (row < 4)
        triangle(c, b0, d, rock->flash > 0 ? WHITE : stone[(h>>8)%6]);
    }
  }
  glEnd();
  glPopMatrix();
}

static void core(const Flight *f, const Body2D *b) {
  float x = f->ship.x - b->x, y = f->ship.y - b->y;
  if (x*x + y*y < TRACTOR_RANGE*TRACTOR_RANGE) {
    tint(ICE, 0.9f);
    glBegin(GL_LINES);
    glVertex2f(b->x,b->y); glVertex2f(f->ship.x,f->ship.y);
    glEnd();
  }
  glow(b->x, b->y, 0.92f+0.12f*sinf(f->time*6), GOLD, 0.55f);
  glPushMatrix();
  glTranslatef(b->x, b->y, 0);
  glRotatef(f->time * 120, 0, 1, 0);
  glBegin(GL_TRIANGLES);
  for (int i = 0; i < 4; i++) {
    float a = i * TAU/4;
    Point l = {0.32f*cosf(a),0,0.32f*sinf(a)}, r = {-l.z,0,l.x};
    triangle(l, (Point){0,0.45f,0}, r, i%2 ? 0xfff5aa : GOLD);
    triangle(l, r, (Point){0,-0.45f,0}, i%2 ? 0xf68b32 : GOLD);
  }
  glEnd();
  glPopMatrix();
}

static void effects(const Flight *f) {
  glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  for (int i = 0; i < SHOTS; i++) {
    const Particle *p = &f->shots[i];
    if (p->life <= 0)
      continue;
    glow(p->x, p->y, 0.36f, ICE, 0.9f);
    glPushMatrix();
    glTranslatef(p->x, p->y, 0);
    glRotatef(atan2f(p->vy,p->vx) * (360/TAU), 0, 0, 1);
    tint(ICE, 1);
    rect(-0.49f,-0.045f,0.55f,0.09f);
    glPopMatrix();
  }
  glBegin(GL_LINES);
  for (int i = 0; i < SPARKS; i++) {
    const Particle *p = &f->sparks[i];
    if (p->life <= 0)
      continue;
    tint(i%3 ? GOLD : WHITE, fminf(1, 6*p->life));
    glVertex2f(p->x,p->y);
    glVertex2f(p->x-p->vx*0.05f,p->y-p->vy*0.05f);
  }
  glEnd();
  if (f->shield > 0 || f->pickup > 0)
    glow(f->ship.x, f->ship.y, 1.7f, f->shield > 0 ? 0xff3434 : GOLD,
         f->pickup + 0.3f*f->shield);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

// Five columns per glyph, low bit at the top. No font files or texture cache.
static void text(float x, float y, float size, unsigned color, const char *s) {
  static const unsigned char glyphs[][5] = {
    {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
    {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
    {65,65,127,65,65},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
    {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
    {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
    {63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},
    {3,4,120,4,3},{97,81,73,69,67},
    {62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{34,65,73,73,54},
    {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,48},{1,113,9,5,3},
    {54,73,73,73,54},{6,73,73,73,62},{64,32,8,2,1},{8,8,8,8,8},
  };
  tint(color, 1);
  glBegin(GL_QUADS);
  for (; *s; s++, x += size*7) {
    if (*s == ' ')
      continue;
    int glyph = *s == '/' ? 36 : *s == '-' ? 37 : *s >= 'A' ? *s-'A' : *s-'0'+26;
    for (int i = 0; i < 5; i++) {
      for (int j = 0; j < 7; j++) {
        if (!(glyphs[glyph][i] & (1 << j)))
          continue;
        float left = x + size*i, top = y - size*j;
        glVertex2f(left,top); glVertex2f(left+size,top);
        glVertex2f(left+size,top-size); glVertex2f(left,top-size);
      }
    }
  }
  glEnd();
}

static void center(float y, float size, unsigned color, const char *label) {
  text(-0.5f*(strlen(label)*7-2)*size, y, size, color, label);
}

static void hud(const Flight *f) {
  tint(0x07111f, 0.9f);
  rect(-16,8.48f,32,1.52f);
  rect(-16,-10,32,1.52f);
  text(-15.45f,9.52f,0.075f,WHITE,"DRIFT");
  text(-12.42f,9.52f,0.075f,ICE,"SALVAGE");
  text(-2.75f,9.45f,0.052f,0xa0b9cf,"HULL");
  for (int i = 0; i < HULL; i++) {
    tint(i < f->hull ? (f->hull == 1 ? 0xff5955 : ICE) : 0x283949, 1);
    rect(-0.8f+i*0.95f,9,0.81f,0.49f);
  }
  char goal[24];
  snprintf(goal,sizeof(goal),"CORES  %d / %d", f->cargo, QUOTA);
  text(9.3f,9.52f,0.073f,GOLD,goal);
  center(-9.01f,0.055f,0xb6ccda,"A D  TURN     W  THRUST     S  BRAKE     SPACE  FIRE     ESC  PAUSE     Q  QUIT");
  if (f->phase == READY) {
    tint(0x07111f,0.88f);
    rect(-5.3f,-3.74f,10.6f,1.0f);
    center(-3.06f,0.05f,GOLD,"BREAK ROCKS / FLY NEAR CORES");
  } else if (f->phase != FLYING) {
    tint(0x040918, 0.6f);
    rect(-16,-8.4f,32,16.8f);
    const char *title = f->phase == PAUSED ? "PAUSED" : f->phase == LOST ? "HULL LOST" : "CARGO SECURED";
    center(1.0f,0.16f, f->phase == LOST ? 0xff7954 : ICE, title);
    center(-0.72f,0.07f,WHITE, f->phase == PAUSED ? "ESC  RESUME    R  RESTART" : "R  FLY AGAIN");
  }
}

void flight_draw(const Flight *f, int width, int height) {
  // Fit the entire sector on any display. Tilt only the models, never the
  // simulation or aiming plane. Positive Z is closer to the camera.
  float unit = fminf(width/32.0f, height/20.0f);
  glViewport(0, 0, width, height);
  glClearColor(0.018f,0.034f,0.078f,1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrtho(-width/(2*unit), width/(2*unit), -height/(2*unit), height/(2*unit), -16, 16);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  space(f->time);
  for (int i = 0; i < ROCKS; i++)
    if (f->rocks[i].hp == 0)
      core(f, &f->rocks[i].body);

  const GLfloat sun[] = {-0.6f,0.8f,0.5f,0}, fill[] = {0.26f,0.32f,0.46f,1};
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_NORMALIZE);
  glEnable(GL_LIGHTING);
  glEnable(GL_LIGHT0);
  glEnable(GL_COLOR_MATERIAL);
  glLightfv(GL_LIGHT0, GL_POSITION, sun);
  glLightModelfv(GL_LIGHT_MODEL_AMBIENT, fill);
  for (int i = 0; i < ROCKS; i++)
    if (f->rocks[i].hp > 0)
      asteroid(&f->rocks[i], 100*i);
  if (f->phase != LOST)
    ship(f);
  glDisable(GL_LIGHTING);
  glDisable(GL_DEPTH_TEST);
  effects(f);
  hud(f);
}
