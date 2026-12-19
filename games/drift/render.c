// Prototype art for Drift Salvage. The meshes are generated in model space;
// no GPU resources or addresses inside this image outlive a draw call.
#include "flight.h"
#include "mothership.h"
#include "src/draw.h"

#include <math.h>
#include <stdio.h>

#define ICE 0x7afff4
#define GOLD 0xffbd56
#define VIOLET 0xe58aff
#define WHITE 0xe9f7ff
#define SCARLET 0xff5066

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
  const Vec3 sun = {-0.84f, -0.53f, -0.58f};
  draw_glow(0, 0, 12, 0x3972bc, 0.6f);
  for (int i = 0; i < 180; i++) {
    glBegin(GL_TRIANGLE_STRIP);
    for (int j = 0; j <= 56; j++) {
      float a = j * (TITAN_TAU / 112);
      for (int k = 0; k < 2; k++) {
        float b = (i+k-90) * (TITAN_TAU / 360);
        float x = cosf(b)*cosf(a), y = sinf(b), z = cosf(b)*sinf(a);
        float light = fmaxf(0, v3_dot(sun, (Vec3){x,y,z}));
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
  draw_glow(-9, -5, 15, 0x573274, 0.42f);
  draw_glow(1, 1, 13, 0x183f59, 0.32f);
  glBegin(GL_QUADS);
  for (unsigned i = 0; i < 1650; i++) {
    float x = (hash(2*i) % 40000) * 0.001f - 20;
    float y = (hash(2*i+1) % 24000) * 0.001f - 12;
    float r = i % 23 == 0 ? 0.027f : 0.012f;
    draw_tint(i % 3 ? 0xb3dbff : 0xffdaca, 0.44f + 0.28f*sinf(i + time));
    draw_diamond_quad(x, y, r, r);
  }
  glEnd();
  planet();
  draw_tint(0x71bdd6, 0.27f);
  glBegin(GL_LINE_LOOP);
  glVertex2f(-FIELD_X,-FIELD_Y); glVertex2f(FIELD_X,-FIELD_Y);
  glVertex2f(FIELD_X,FIELD_Y); glVertex2f(-FIELD_X,FIELD_Y);
  glEnd();
  for (int side = -1; side <= 1; side += 2) {
    for (int i = -15; i <= 15; i++)
      draw_rect(i, side*FIELD_Y, 0.025f, -side*(i%5 ? 0.07f : 0.18f));
    for (int i = -8; i <= 8; i++)
      draw_rect(side*FIELD_X, i, -side*(i%5 ? 0.07f : 0.18f), 0.025f);
  }
}

// Longitudinal diamond cross sections form hull, canopy, booms and exhausts.
static void hull(float x, float nose, float tail, float z, float front, float back,
                 float height, unsigned color) {
  DrawPoint a[4] = {{x+front,nose,z}, {x,nose,z+height}, {x-front,nose,z}, {x,nose,z-height}};
  DrawPoint b[4] = {{x+back,tail,z}, {x,tail,z+height}, {x-back,tail,z}, {x,tail,z-height}};
  glBegin(GL_TRIANGLES);
  for (int i = 0; i < 4; i++) {
    int j = (i+1)%4;
    draw_triangle(a[i], b[j], b[i], color);
    draw_triangle(a[i], a[j], b[j], color);
  }
  draw_triangle(a[0], a[2], a[1], color);
  draw_triangle(a[0], a[3], a[2], color);
  draw_triangle(b[0], b[1], b[2], color);
  draw_triangle(b[0], b[2], b[3], color);
  glEnd();
}

static void jet(float x, float y, float dx, float dy, float power) {
  if (power < 0.02f)
    return;
  float length = 0.52f * power;
  draw_glow(x, y, 0.34f, 0x4bdfff, 0.75f * power);
  glBegin(GL_TRIANGLES);
  draw_tint(WHITE, power);
  glVertex2f(x - dy*0.075f, y + dx*0.075f);
  glVertex2f(x + dy*0.075f, y - dx*0.075f);
  draw_tint(ICE, 0);
  glVertex2f(x + dx*length, y + dy*length);
  glEnd();
}

static void ship(const Flight *f) {
  // Draw from the actual capture pose, leaving the recorded contact intact.
  float align = smooth01(f->dock_time / DOCK_ALIGN);
  float x = lerpf(f->ship.x, DOCK_X, align), y = f->ship.y*(1-align);
  float turn = align > 0 ? remainderf(TITAN_TAU/2 - f->heading, TITAN_TAU) : 0;
  unsigned paint = f->phase != RECOVERED && f->shield > 0 && sinf(26*f->shield) > 0 ? 0xff6655 : WHITE;
  glPushMatrix();
  // Keep the pilot visible when crossing the skiff's flight path.
  float layer = f->scavenger.hp && f->phase != RECOVERED ? 3 : 0;
  glTranslatef(x, y, layer - 1.4f*align);
  glRotatef((f->heading + turn*align) * (360 / TITAN_TAU) - 90, 0, 0, 1);
  glScalef(1 - 0.1f*align, 1 - 0.1f*align, 1);
  glRotatef(-f->bank * 28, 0, 1, 0);
  glDisable(GL_LIGHTING);
  glDepthMask(GL_FALSE);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  for (int side = -1; side <= 1 && align < 1; side += 2) {
    float x = side*0.43f;
    // Matched side jets translate the hull, opposing pairs turn it.
    jet(side*0.21f, 0.46f, side, 0, fminf(1, side*(f->brake_right + f->yaw_jet)));
    jet(side*0.76f, -0.46f, side, 0, fminf(1, side*(f->brake_right - f->yaw_jet)));
    jet(x, 0.26f, 0, 1, f->brake_forward);
    float drive = f->thrust + fmaxf(0, -f->brake_forward);
    float plume = (1-align)*(0.08f + drive * (1.05f + 0.14f*sinf(f->time*80)));
    draw_glow(x, -0.78f, 0.33f + plume*0.35f, 0x1defff, (1-align)*(0.28f + drive*0.45f));
    hull(x, -0.68f, -0.68f-plume, 0.08f, 0.13f, 0.005f, 0.01f, ICE);
  }
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDepthMask(GL_TRUE);
  glEnable(GL_LIGHTING);
  for (int side = -1; side <= 1; side += 2) {
    float x = side*0.43f;
    glBegin(GL_TRIANGLES);
    DrawPoint nose = {0, 0.75f, 0.08f}, tip = {side*0.83f, -0.62f, -0.08f};
    DrawPoint root = {0, -0.44f, 0.08f}, ridge = {x, -0.21f, 0.19f};
    if (side > 0) {
      draw_triangle(nose, root, ridge, paint);
      draw_triangle(nose, ridge, tip, 0x9cadbd);
      draw_triangle(tip, ridge, root, 0x51637a);
    } else {
      draw_triangle(nose, ridge, root, paint);
      draw_triangle(nose, tip, ridge, 0x9cadbd);
      draw_triangle(tip, root, ridge, 0x51637a);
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

static DrawPoint vertex(int row, int col, unsigned seed) {
  if (row == 0 || row == 5)
    return (DrawPoint){0, 0, row ? 1 : -1};
  unsigned noise = hash(seed + row*10 + col%10);
  float angle = (col + 0.5f*(row%2)) * (TITAN_TAU/10);
  float lat = (row - 2.5f) * (TITAN_TAU/10);
  float r = 0.85f + 0.32f*(noise%256)/255;
  return (DrawPoint){r*cosf(lat)*cosf(angle), r*cosf(lat)*sinf(angle), r*sinf(lat)};
}

// Follow mesh edges from pole to pole. Depth testing hides the far side;
// a thin hot center inside the colored seam keeps it readable in shadow.
static void seams(unsigned seed, int rich) {
  glDisable(GL_LIGHTING);
  for (int pass = 0; pass < 2; pass++) {
    draw_tint(pass ? 0xfff0d9 : rich ? 0xcb48ff : 0xff641b, 1);
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i < 10; i += 2) {
      for (int j = 0; j <= 5; j++) {
        int row = i%4 ? 5-j : j;
        DrawPoint p = vertex(row, i, seed);
        float a = (i + 0.5f*(row%2)) * (TITAN_TAU/10);
        float width = (pass ? 0.018f : 0.060f) * sinf(row*TITAN_TAU/10);
        float scale = pass ? 1.035f : 1.025f;
        for (int side = -1; side <= 1; side += 2)
          glVertex3f(p.x*scale - side*width*sinf(a), p.y*scale + side*width*cosf(a), p.z*scale);
      }
    }
    glEnd();
  }
  glEnable(GL_LIGHTING);
}

static void fragment(const Rock *rock) {
  const Body2D *b = &rock->body;
  glDisable(GL_LIGHTING);
  glDepthMask(GL_FALSE);
  draw_glow(0,0,0.78f,0xff3d17,0.65f);
  glPushMatrix();
  glRotatef(atan2f(b->vy,b->vx)*(360/TITAN_TAU), 0,0,1);
  glBegin(GL_TRIANGLES);
  draw_tint(0xff5b26,0.8f);
  glVertex2f(0,0.20f); glVertex2f(0,-0.20f);
  draw_tint(0xff391e,0);
  glVertex2f(-1.05f,0);
  glEnd();
  glPopMatrix();
  glDepthMask(GL_TRUE);

  // A fresh fracture cools from yellow to red as it becomes dangerous.
  const DrawPoint rim[] = {{-0.39f,-0.22f,0}, {0.15f,-0.31f,0}, {0.40f,-0.05f,0},
                           {0.05f,0.40f,0}, {-0.21f,0.21f,0}};
  const unsigned colors[] = {0xff4928, 0xa12722, 0xff7443, 0xffc073, 0xd3381b};
  glRotatef(rock->spin,0,0,1);
  glBegin(GL_TRIANGLES);
  for (int i = 0; i < 5; i++) {
    unsigned color = rock->grace > 0 && i%2 == 0 ? 0xffdb94 : colors[i];
    draw_triangle(rim[i], rim[(i+1)%5], (DrawPoint){-0.10f,-0.06f,0.23f}, color);
  }
  glEnd();
  glEnable(GL_LIGHTING);
}

static void asteroid(const Rock *rock, unsigned seed) {
  const Body2D *b = &rock->body;
  glPushMatrix();
  glTranslatef(b->x, b->y, 0);
  if (rock->kind == FRAGMENT) {
    fragment(rock);
    glPopMatrix();
    return;
  }
  glScalef(b->radius, b->radius, b->radius);
  glRotatef(rock->spin, 1, 0.4f, 0.7f);
  static const unsigned stone[] = {0x92899a,0x64667a,0x918796,0xa99ca2,0x736c7c,0x776b77};
  glBegin(GL_TRIANGLES);
  for (int row = 0; row < 5; row++) {
    for (int i = 0; i < 10; i++) {
      DrawPoint a = vertex(row, i, seed), b0 = vertex(row, i+1, seed);
      DrawPoint c = vertex(row+1, i, seed), d = vertex(row+1, i+1, seed);
      unsigned h = hash(seed + row*10+i);
      unsigned color = h%8 ? stone[h%6] : rock->kind == RICH ? VIOLET : 0xff9f3c;
      if (row)
        draw_triangle(a, b0, c, rock->flash > 0 ? WHITE : color);
      if (row < 4)
        draw_triangle(c, b0, d, rock->flash > 0 ? WHITE : stone[(h>>8)%6]);
    }
  }
  glEnd();
  if (fragment_count(rock->kind))
    seams(seed, rock->kind == RICH);
  glPopMatrix();
}

static void core(const Flight *f, const Rock *rock) {
  const Body2D *b = &rock->body;
  int rich = rock->kind == RICH;
  unsigned color = rich ? VIOLET : GOLD;
  Vec2 pull = v2_sub(body_pos(&f->ship), body_pos(b));
  if (tractor_reaches(f, v2_len_sq(pull))) {
    draw_tint(ICE, 0.9f);
    glBegin(GL_LINES);
    glVertex2f(b->x,b->y); glVertex2f(f->ship.x,f->ship.y);
    glEnd();
  }
  draw_glow(b->x, b->y, 0.92f+0.12f*sinf(f->time*6), color, 0.55f);
  glPushMatrix();
  glTranslatef(b->x, b->y, 0);
  glRotatef(f->time * 120, 0, 1, 0);
  glBegin(GL_TRIANGLES);
  for (int i = 0; i < 4; i++) {
    float a = i * TITAN_TAU/4;
    DrawPoint l = {0.32f*cosf(a),0,0.32f*sinf(a)}, r = {-l.z,0,l.x};
    draw_triangle(l, (DrawPoint){0,0.45f,0}, r, i%2 ? WHITE : color);
    draw_triangle(l, r, (DrawPoint){0,-0.45f,0}, i%2 ? (rich ? 0xad35ef : 0xf68b32) : color);
  }
  glEnd();
  glPopMatrix();
}

// A segmented sight closes around the prize. The dotted intercept course
// becomes a solid tow beam during the final, interruptible snare.
static void snare(const Flight *f) {
  const Scavenger *s = &f->scavenger;
  Vec2 p = body_pos(&f->rocks[s->target].body);
  Vec2 delta = v2_sub(p, s->pos);
  float distance = v2_len(delta);
  draw_push_facing(s->pos, delta);
  draw_tint(SCARLET, 0.88f);
  if (s->lock > 0) {
    for (int i = -1; i <= 1; i += 2)
      draw_rect(0, i*0.13f, distance, 0.042f);
  } else {
    for (float x = 1; x < distance-0.8f; x += 0.52f)
      draw_rect(x, -0.024f, 0.24f, 0.048f);
  }
  glPopMatrix();
  glPushMatrix();
  glTranslatef(p.x, p.y, 0);
  for (int i = 0; i < 24; i++) {
    int filled = i < 24 * s->lock / SNARE_TIME;
    draw_tint(filled ? WHITE : SCARLET, filled || i%6 < 4 ? 1 : 0.25f);
    draw_rect(-0.066f, 0.57f, 0.132f, filled ? 0.16f : 0.09f);
    glRotatef(-15, 0, 0, 1);
  }
  glPopMatrix();
}

static void scavenger(const Flight *f) {
  const Scavenger *s = &f->scavenger;
  int loaded = s->cargo >= 0;
  unsigned armor = s->stun > 0 ? 0x85788b : 0xff263c;
  glDisable(GL_LIGHTING);
  glPushMatrix();
  glTranslatef(0, 0, 2);
  glDepthMask(GL_FALSE);
  if (s->target >= 0)
    snare(f);
  glTranslatef(s->pos.x, s->pos.y, 0);
  glPushMatrix();
  glRotatef(s->heading * (360/TITAN_TAU) - 90, 0, 0, 1);
  draw_glow(0, 0, 1.36f, SCARLET, 0.32f);
  // Hinged harvesting claws close over the cargo well.
  for (int side = -1; side <= 1; side += 2) {
    float x = side*0.49f;
    if (!s->stun) {
      draw_glow(x, -0.59f, 0.45f, SCARLET, 0.96f);
      hull(x, -0.49f, -0.98f-0.09f*sinf(f->time*52), 0, 0.11f, 0.01f, 0.02f, 0xffc096);
    }
    glDepthMask(GL_TRUE);
    glEnable(GL_LIGHTING);
    hull(x, 0.22f, -0.62f, 0.08f, 0.31f, 0.14f, 0.17f, 0x523e62);
    glPushMatrix();
    glTranslatef(x, -0.25f, 0.14f);
    glRotatef(-side*(loaded ? 7 : 20 - 13*s->lock/SNARE_TIME), 0, 0, 1);
    hull(0, 0.65f, -0.2f, 0, 0.18f, 0.25f, 0.18f, armor);
    glTranslatef(0, 0.6f, 0);
    glRotatef(side*32, 0, 0, 1);
    hull(0, 0.64f, -0.11f, 0, 0.01f, 0.19f, 0.12f, armor);
    glPopMatrix();
    glDisable(GL_LIGHTING);
    glDepthMask(GL_FALSE);
  }
  glDepthMask(GL_TRUE);
  glEnable(GL_LIGHTING);
  hull(0, 0.28f, -0.55f, 0.12f, 0.37f, 0.58f, 0.21f, 0x38334d);
  hull(0, 0, -0.47f, 0.26f, 0.46f, 0.23f, 0.15f, armor);
  glDisable(GL_LIGHTING);
  glDepthMask(GL_FALSE);
  glTranslatef(0, 0, 0.45f);
  draw_tint(s->stun > 0 ? 0x523e62 : WHITE, 1);
  draw_rect(-0.21f, -0.18f, 0.42f, 0.08f);
  if (loaded) {
    unsigned color = f->rocks[s->cargo].kind == RICH ? VIOLET : GOLD;
    draw_glow(0, 0.47f, 0.75f, color, 0.9f);
    glBegin(GL_QUADS);
    draw_tint(color, 1);
    draw_diamond_quad(0, 0.47f, 0.27f, 0.35f);
    draw_tint(WHITE, 1);
    draw_diamond_quad(0, 0.47f, 0.10f, 0.23f);
    glEnd();
  }
  glPopMatrix();
  glTranslatef(0, s->pos.y > 7 ? -1.3f : 1.22f, 0.6f);
  for (int i = 0; i < 2; i++) {
    draw_tint(i < s->hp ? SCARLET : 0x65394f, 1);
    draw_rect(-0.43f+i*0.46f, 0, 0.4f, 0.10f);
  }
  glPopMatrix();
  glDepthMask(GL_TRUE);
  glEnable(GL_LIGHTING);
}

static void effects(const Flight *f) {
  glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  for (int i = 0; i < SHOTS; i++) {
    const Particle *p = &f->shots[i];
    if (p->life <= 0)
      continue;
    draw_glow(p->x, p->y, 0.36f, ICE, 0.9f);
    draw_push_facing(v2(p->x, p->y), v2(p->vx, p->vy));
    draw_tint(ICE, 1);
    draw_rect(-0.49f,-0.045f,0.55f,0.09f);
    glPopMatrix();
  }
  glBegin(GL_LINES);
  for (int i = 0; i < SPARKS; i++) {
    const Particle *p = &f->sparks[i];
    if (p->life <= 0)
      continue;
    draw_tint(i%3 ? GOLD : WHITE, fminf(1, 6*p->life));
    glVertex2f(p->x,p->y);
    glVertex2f(p->x-p->vx*0.05f,p->y-p->vy*0.05f);
  }
  glEnd();
  if (f->phase != RECOVERED && (f->shield > 0 || f->pickup > 0))
    draw_glow(f->ship.x, f->ship.y, 1.7f, f->shield > 0 ? 0xff3434 : f->mineral_flash > 0.5f ? VIOLET : GOLD,
              f->pickup + 0.3f*f->shield);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

static void approach(const Flight *f) {
  float speed = hypotf(f->ship.vx, f->ship.vy);
  int fast = speed > DOCK_SPEED;
  unsigned mint = 0x47ffc5, color = fast ? 0xff9254 : mint;
  draw_text(-15.45f,-8.99f,0.06f,mint,"DOCK IN GREEN RING");
  draw_text(-6.42f,-8.99f,0.06f,color,fast ? "HOLD S TO BRAKE" : "SPEED OK");
  char label[40];
  snprintf(label,sizeof(label),"SPEED %.1f / %.1f",ceilf(speed*10)/10,DOCK_SPEED);
  draw_text(0.65f,-8.99f,0.06f,color,label);
  if (f->scavenger.hp && f->scavenger.cargo >= 0)
    draw_text(8.65f,-9.02f,0.052f,SCARLET,"SHOOT TO RECOVER");
  else {
    snprintf(label,sizeof(label),"EXTRA CORE  %d PTS",EXTRA_POINTS);
    draw_text(8.65f,-9.02f,0.052f,GOLD,label);
  }
}

// Keep text inline: older ARM64 TinyCC misrelocates static string pointers.
static const char equipment[UPGRADE_COUNT][20] = {
  "", "REINFORCED HULL", "IMPROVED TRACTOR", "RAPID CANNON", "MANEUVERING JETS"
};

static void shipyard(const Flight *f) {
  static const char benefit[UPGRADE_COUNT][20] = {
    "", "+1 HULL POINT", "RANGE 3.6 TO 4.3", "20% LESS COOLDOWN", "20% MORE BRAKING"
  };
  int bank = flight_score(f);
  char text[64];
  draw_tint(0x07111f,0.96f);
  draw_rect(-11.6f,-6.12f,23.2f,12.24f);
  draw_text(-10.53f,5.25f,0.124f,ICE,"CARGO SECURED");
  snprintf(text,sizeof(text),"BANK  %d",bank);
  draw_text(10.5f-draw_text_width(0.081f,text),5.08f,0.081f,GOLD,text);
  snprintf(text,sizeof(text),"%d BASE  /  %d BONUS",QUOTA*CORE_POINTS,flight_haul(f)-QUOTA*CORE_POINTS);
  draw_text(-10.5f,3.8f,0.056f,WHITE,text);
  draw_text(-10.5f,2.52f,0.052f,0x93afc7,"SHIPYARD  /  1-4 TO SELECT ONE UPGRADE");
  draw_text(9.07f,2.52f,0.052f,0x93afc7,"COST");
  for (int id = ARMOR; id < UPGRADE_COUNT; id++) {
    float y = 1.16f - (id-1)*1.24f;
    int cost = upgrade_price(id), owned = installed(f, id), selected = f->selected == id;
    int available = can_buy(f, id);
    unsigned color = selected ? ICE : available ? WHITE : 0x8295a9;
    draw_tint(selected ? 0x164248 : 0x101f31,1);
    draw_rect(-10.85f,y-0.79f,21.7f,1.08f);
    snprintf(text,sizeof(text),"%d",id);
    draw_text(-10.45f,y,0.068f,available ? ICE : color,text);
    draw_text(-9.45f,y,0.064f,color,equipment[id]);
    draw_text(-1.22f,y-0.04f,0.055f,color,benefit[id]);
    if (owned)
      snprintf(text,sizeof(text),"FITTED");
    else
      snprintf(text,sizeof(text),"%d",cost);
    draw_text(10.42f-draw_text_width(0.064f,text),y,0.064f,available ? GOLD : color,text);
  }
  if (f->selected) {
    snprintf(text,sizeof(text),"ENTER BUY AND LAUNCH   /   %d UNDO   /   BANK LEFT %d",
             f->selected,bank-upgrade_price(f->selected));
  } else {
    snprintf(text,sizeof(text),"ENTER  LAUNCH WITHOUT PURCHASE");
  }
  draw_text_centered(0,-4.45f,0.052f,ICE,text);
}

static void hud(const Flight *f) {
  draw_tint(0x07111f, 0.9f);
  draw_rect(-16,8.48f,32,1.52f);
  draw_rect(-16,-10,32,1.52f);
  draw_text(-15.45f,9.52f,0.075f,WHITE,"DRIFT");
  draw_text(-12.42f,9.52f,0.075f,ICE,"SALVAGE");
  char sector[32];
  snprintf(sector, sizeof(sector), "SECTOR %d / %d", f->sector, SECTORS);
  draw_text(-7.8f,9.5f,0.049f,0xa0b9cf,sector);
  snprintf(sector, sizeof(sector), "SEED %u", (unsigned)f->seed);
  draw_text(-7.8f,9.0f,0.038f,0xa0b9cf,sector);
  draw_text(-2.75f,9.45f,0.052f,0xa0b9cf,"HULL");
  float pitch = 3.8f/hull_capacity(f);
  for (int i = 0; i < hull_capacity(f); i++) {
    draw_tint(i < f->hull ? (f->hull == 1 ? 0xff5955 : ICE) : 0x283949, 1);
    draw_rect(-0.8f+i*pitch,9,pitch-0.14f,0.49f);
  }
  char goal[64];
  snprintf(goal,sizeof(goal),"BANK  %d",flight_score(f));
  draw_text(4.05f,9.50f,0.049f,ICE,goal);
  snprintf(goal,sizeof(goal),"HAUL  %d",flight_haul(f));
  draw_text(4.05f,9.0f,0.049f,GOLD,goal);
  if (f->mineral_flash > 0 && f->phase == FLYING) {
    snprintf(goal,sizeof(goal),"+%d",RICH_BONUS);
    draw_text(7.7f,9.0f,0.049f,VIOLET,goal);
  }
  snprintf(goal,sizeof(goal),"CORES %d / %d", f->cargo, QUOTA);
  draw_text(9.3f,9.52f,0.073f,f->cargo >= QUOTA ? 0x47ffc5 : GOLD,goal);
  if (f->phase == RECOVERED && f->seed && f->dock_time < DOCK_RESULTS) {
    int locked = f->dock_time >= DOCK_LOCK;
    draw_text_centered(0,-8.97f,0.07f,ICE,locked ? "CLAMPS ENGAGED" : "DOCKING");
    if (locked) {
      float pulse = (f->dock_time-DOCK_LOCK)/(DOCK_RESULTS-DOCK_LOCK);
      for (int side = -1; side <= 1; side += 2)
        draw_glow(DOCK_X+0.55f,side*0.72f,1.05f,0x68ffd1,0.72f*(1-pulse));
    }
    return;
  }
  if (f->phase == FLYING && f->cargo >= QUOTA)
    approach(f);
  else if (f->scavenger.hp && (f->phase == READY || f->phase == FLYING)) {
    const Scavenger *s = &f->scavenger;
    draw_text(-15.45f,-8.99f,0.06f,s->stun ? ICE : SCARLET,
              s->stun ? "STUNNED" : s->cargo >= 0 ? "CORE STOLEN" :
              s->lock ? "SNARE ACTIVE" : s->target >= 0 ? "CORE TARGETED" : "SCAVENGER");
    draw_text(-8.65f,-8.99f,0.06f,WHITE,
              s->stun ? "ONE MORE HIT TO DESTROY" :
              s->cargo >= 0 ? "SHOOT THE SCAVENGER TO RELEASE THE CORE" :
              s->target >= 0 ? "FLY NEAR THE CORE OR SHOOT THE SCAVENGER" :
              "SHOOT THE RED SHIP TO PROTECT CORES");
    draw_text(10.65f,-9.02f,0.052f,ICE,"SPACE  FIRE");
  } else if (f->phase == RECOVERED)
    draw_text_centered(0,-9.01f,0.055f,0xb6ccda,"R  RETRY SECTOR     N  NEW RUN     Q  QUIT");
  else
    draw_text_centered(0,-9.01f,0.05f,0xb6ccda,
                       "A D TURN   W THRUST   S BRAKE   SPACE FIRE   R RETRY   N NEW RUN   ESC PAUSE   Q QUIT");
  if (f->phase == READY) {
    draw_tint(0x07111f,0.88f);
    draw_rect(-5.3f,-4.85f,10.6f,2.17f);
    draw_text_centered(0,-2.97f,0.05f,GOLD,"BREAK ROCKS / FLY NEAR CORES");
    snprintf(goal,sizeof(goal),"COLLECT %d THEN DOCK ON LEFT",QUOTA);
    draw_text_centered(0,-3.59f,0.05f,ICE,goal);
    snprintf(goal,sizeof(goal),"VIOLET CORE  %d BONUS PTS",RICH_BONUS);
    draw_text_centered(0,-4.21f,0.05f,VIOLET,goal);
  } else if (f->phase != FLYING) {
    draw_tint(0x040918, 0.6f);
    draw_rect(-16,-8.4f,32,16.8f);
    // Leave the latched ship visible beside the results.
    glPushMatrix();
    if (f->phase == RECOVERED)
      glTranslatef(2.6f,0,0);
    if (f->phase == RECOVERED && f->sector < SECTORS) {
      shipyard(f);
      glPopMatrix();
      return;
    }
    draw_tint(0x07111f,0.87f);
    draw_rect(-11.6f,-2.36f,23.2f,4.72f);
    const char *title = "HULL LOST", *action = "R  RETRY SECTOR    N  NEW RUN";
    if (f->phase == PAUSED) {
      title = "PAUSED";
      action = "ESC  RESUME    R  RETRY SECTOR    N  NEW RUN";
    } else if (f->phase == RECOVERED) {
      title = "ALL SECTORS CLEARED";
    }
    draw_text_centered(0,1.65f,0.16f, f->phase == LOST ? 0xff7954 : ICE, title);
    if (f->phase == RECOVERED) {
      snprintf(goal,sizeof(goal),"%d BASE   /   %d BONUS   /   BANK %d",
               QUOTA*CORE_POINTS, flight_haul(f)-QUOTA*CORE_POINTS, flight_score(f));
    } else {
      snprintf(goal,sizeof(goal),"%d PTS %s   /   BANK %d",flight_haul(f),
               f->phase == LOST ? "LOST" : "ON BOARD",flight_score(f));
    }
    draw_text_centered(0,-0.08f,0.062f,GOLD,goal);
    draw_text_centered(0,-1.28f,0.07f,WHITE,action);
    if (f->phase == PAUSED && f->upgrades) {
      float y = -2.75f;
      for (int id = ARMOR; id < UPGRADE_COUNT; id++) {
        if (installed(f, id)) {
          draw_text_centered(0,y,0.052f,ICE,equipment[id]);
          y -= 0.65f;
        }
      }
    }
    glPopMatrix();
  }
}

void flight_draw(const Flight *f, int width, int height) {
  // Fit the entire sector on any display. Tilt only the models, never the
  // simulation or aiming plane. Positive Z is closer to the camera.
  if (!draw_ortho(width, height, 32, 20, -16, 16))
    return;
  glClearColor(0.018f,0.034f,0.078f,1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  space(f->time);

  const GLfloat sun[] = {-0.6f,0.8f,0.5f,0}, fill[] = {0.26f,0.32f,0.46f,1};
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_NORMALIZE);
  glEnable(GL_LIGHTING);
  glEnable(GL_LIGHT0);
  glEnable(GL_COLOR_MATERIAL);
  glLightfv(GL_LIGHT0, GL_POSITION, sun);
  glLightModelfv(GL_LIGHT_MODEL_AMBIENT, fill);
  if (f->seed) {
    float closure = smooth01((f->dock_time - DOCK_ALIGN)/(DOCK_LOCK - DOCK_ALIGN));
    mothership_draw(DOCK_X, 0, f->time, f->cargo >= QUOTA, closure);
  }
  // Loose cores and tractor lines pass above the deck, below the ship.
  glDisable(GL_LIGHTING);
  glDepthMask(GL_FALSE);
  for (int i = 0; i < f->rock_count; i++)
    if (f->rocks[i].hp == 0)
      core(f, &f->rocks[i]);
  glDepthMask(GL_TRUE);
  glEnable(GL_LIGHTING);
  for (int i = 0; i < f->rock_count; i++)
    if (f->rocks[i].hp > 0)
      asteroid(&f->rocks[i], 100*i);
  if (f->scavenger.hp)
    scavenger(f);
  if (f->phase != LOST)
    ship(f);
  glDisable(GL_LIGHTING);
  glDisable(GL_DEPTH_TEST);
  effects(f);
  hud(f);
}
