// The Ember Vault. Layer the floor, carved reliefs and luminous details in
// painter's order. Only the reliefs need height; the aiming plane stays flat.
#include "presentation.h"
#include "src/draw.h"

#define INK    0x0b0c1c
#define IVORY  0xfff3cf
#define BRASS  0xd69550
#define FLAME  0xff6a30
#define ICE    0x59f6ff
#define MINT   0x6affbb
#define GOLD   0xffc64a
#define FUSE   0xff5135
#define ROSE   0xff61c8

static void rect(float x, float y, float w, float h, unsigned color) {
  draw_tint(color, 1);
  draw_rect(x, y, w, h);
}

static void diamond(float x, float y, float w, float h, unsigned color) {
  draw_tint(color, 1);
  glBegin(GL_QUADS);
  draw_diamond_quad(x, y, w, h);
  glEnd();
}

static void ring(float x, float y, float radius, float width, unsigned color, float alpha) {
  draw_tint(color, alpha);
  glBegin(GL_QUAD_STRIP);
  for (int i = 0; i <= 64; i++) {
    Vec2 d = v2_dir(i * (TITAN_TAU / 64));
    glVertex2f(x + d.x*radius, y + d.y*radius);
    glVertex2f(x + d.x*(radius-width), y + d.y*(radius-width));
  }
  glEnd();
}

// A faceted stone with a raised peak. Offsetting the peak along X makes
// directional forms (snouts, ears, folds of cloth) from the same cut.
static void stone(float x, float y, float rx, float ry, float peak, float height,
                  int sides, unsigned color) {
  DrawPoint tip = {x + peak, y, height}, last = {x + rx, y, 0};
  glEnable(GL_LIGHTING);
  glBegin(GL_TRIANGLES);
  for (int i = 1; i <= sides; i++) {
    Vec2 d = v2_dir(i * (TITAN_TAU / sides));
    DrawPoint next = {x + rx*d.x, y + ry*d.y, 0};
    draw_triangle(last, next, tip, color);
    last = next;
  }
  glEnd();
  glDisable(GL_LIGHTING);
}

static void compass(float radius, unsigned bright, unsigned dark) {
  glPushMatrix();
  for (int i = 0; i < 8; i++) {
    float length = i%2 ? radius*0.68f : radius;
    glBegin(GL_TRIANGLES);
    for (int side = -1; side <= 1; side += 2) {
      draw_tint(side > 0 ? bright : dark, 1);
      glVertex2f(0, 0); glVertex2f(length, 0);
      glVertex2f(radius*0.24f, side*radius*0.10f);
    }
    glEnd();
    glRotatef(45, 0, 0, 1);
  }
  glPopMatrix();
}

static void floor_tiles(void) {
  static const unsigned slate[] = {0x292a40, 0x2d2e47, 0x302e46, 0x2b2c43, 0x2c3049};
  rect(-ROOM_X, -ROOM_Y, 2*ROOM_X, 2*ROOM_Y, 0x1d1b32);
  glBegin(GL_QUADS);
  for (int y = -7; y < 7; y++) {
    for (int x = -12; x < 12; x++) {
      unsigned tile = (unsigned)(x*117 + y*331 + x*y*47);
      draw_tint(slate[tile%5], 1);
      draw_quad(x+0.023f, y+0.023f, 0.954f, 0.954f);
      draw_tint(0xa2a9ce, 0.08f);
      draw_quad(x+0.023f, y+0.94f, 0.954f, 0.037f);
    }
  }
  glEnd();
  draw_glow(0, 0, 8, 0x575599, 0.17f);
  // Inlaid brass border with a stepped corner on each end.
  for (int s = -1; s <= 1; s += 2) {
    for (int i = 0; i < 2; i++) {
      float inset = 0.46f + i*0.12f;
      rect(-11, s*(ROOM_Y-inset), 22, s*0.032f, 0x73605a);
      rect(s*(ROOM_X-inset), -6, s*0.032f, 12, 0x73605a);
    }
    for (int t = -1; t <= 1; t += 2) {
      rect(s*10.94f, t*5.96f, s*0.10f, t*0.62f, 0x73605a);
      rect(s*10.94f, t*5.96f, s*0.62f, t*0.10f, 0x73605a);
      diamond(s*11.4f, t*6.4f, 0.26f, 0.26f, 0x73605a);
    }
  }
  ring(0, 0, 2.45f, 0.045f, 0x967458, 0.55f);
  ring(0, 0, 2.27f, 0.025f, 0x967458, 0.55f);
  ring(0, 0, 1.36f, 0.06f, 0x967458, 0.35f);
  compass(2.64f, 0x615059, 0x423a4e);
  stone(0, 0, 0.34f, 0.34f, 0, 0.1f, 8, 0x796062);
  diamond(0, 0, 0.17f, 0.17f, 0x393348);
}

static void pillar(Vec2 p) {
  glPushMatrix();
  glTranslatef(p.x, p.y, 0);
  draw_glow(0.35f, -0.55f, 2.55f, 0x030314, 1);
  float r = ROOM_PILLAR_RADIUS;
  ring(0, -0.13f, r+0.09f, r+0.09f, INK, 1);
  stone(0, 0, r, r, 0, 1.4f, 12, 0x67637e);
  stone(0, 0, r-0.18f, r-0.18f, 0, 0.95f, 12, BRASS);
  stone(0, 0, r-0.25f, r-0.25f, 0, 1.6f, 12, 0x34304c);
  stone(0, 0.14f, 1.14f, 1.14f, 0, 1.1f, 12, 0x86809c);
  ring(0, 0.14f, 0.93f, 0.93f, 0x242139, 1);
  ring(0, 0.14f, 0.80f, 0.035f, BRASS, 0.65f);
  glTranslatef(0, 0.14f, 0);
  compass(0.92f, 0xefbd76, 0x98603f);
  stone(0, 0, 0.26f, 0.26f, 0, 0.22f, 4, 0xffcb74);
  glPopMatrix();
}

static void brazier(float x, float y, float time) {
  float flicker = 0.08f*sinf(time*17+x*y) + 0.06f*sinf(time*29+x);
  stone(x, y, 0.52f, 0.52f, 0, 0.45f, 8, 0x99533c);
  ring(x, y, 0.35f, 0.35f, 0x4c1c2a, 1);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  draw_glow(x, y, 3.2f+flicker, 0xff6123, 0.28f);
  draw_glow(x, y, 1.12f+flicker, FLAME, 0.90f);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  diamond(x, y+0.1f, 0.21f, 0.38f+flicker, 0xffbf39);
  diamond(x, y, 0.13f, 0.26f, IVORY);
  for (int i = 0; i < 4; i++) {
    float h = fmodf(time*0.9f + i*0.25f + fabsf(x+y), 1);
    diamond(x+0.21f*sinf(i*13+time*5), y+h, 0.03f, 0.055f, h > 0.7f ? FLAME : IVORY);
  }
}

static void gate(int open, float time) {
  float w = ROOM_DOOR_X, y = ROOM_Y;
  rect(-w, y, 2*w, 0.79f, INK);
  for (int side = -1; side <= 1; side += 2) {
    stone(side*w, y+0.32f, 0.35f, 0.48f, 0, 0.42f, 6, BRASS);
    diamond(side*w, y+0.32f, 0.12f, 0.21f, open ? MINT : IVORY);
  }
  if (open) {
    draw_glow(0, y, 2.5f, 0x17f7ad, 0.65f);
    rect(-w, y, 2*w, 0.10f, MINT);
    for (int i = 0; i < 3; i++) {
      float top = y+0.5f-i*0.51f+0.10f*sinf(time*6);
      for (int s = -1; s <= 1; s += 2) {
        draw_tint(MINT, 1.0f-0.2f*i);
        glBegin(GL_QUADS);
        glVertex2f(0, top); glVertex2f(s*0.45f, top-0.29f);
        glVertex2f(s*0.45f, top-0.43f); glVertex2f(0, top-0.14f);
        glEnd();
      }
    }
  } else {
    for (int i = -4; i <= 4; i++)
      rect(i*0.29f-0.06f, y, 0.12f, 0.76f, 0x876052);
    rect(-w, y+0.27f, 2*w, 0.15f, BRASS);
    diamond(0, y+0.35f, 0.59f, 0.50f, INK);
    diamond(0, y+0.35f, 0.45f, 0.39f, BRASS);
    ring(0, y+0.43f, 0.11f, 0.11f, INK, 1);
    rect(-0.06f, y+0.14f, 0.12f, 0.26f, INK);
  }
}

static void vault(const Room *room, float time) {
  rect(-12.82f, -7.88f, 25.64f, 15.72f, 0x18152b);
  floor_tiles();
  for (int side = -1; side <= 1; side += 2) {
    for (int i = -12; i < 12; i++) {
      rect(i+0.02f, side*ROOM_Y, 0.96f, side*0.70f, i%3 ? 0x45415c : 0x524f68);
      rect(i+0.02f, side*ROOM_Y, 0.96f, side*0.16f, 0x252238);
      rect(i+0.02f, side*(ROOM_Y+0.16f), 0.96f, side*0.06f, 0x8b7b86);
    }
    for (int i = -7; i < 7; i++) {
      rect(side*ROOM_X, i+0.02f, side*0.7f, 0.96f, i%3 ? 0x45415c : 0x524f68);
      rect(side*ROOM_X, i+0.02f, side*0.12f, 0.96f, 0x252238);
      rect(side*(ROOM_X+0.12f), i+0.02f, side*0.06f, 0.96f, 0x8b7b86);
    }
  }
  for (int side = -1; side <= 1; side += 2) {
    for (int t = -1; t <= 1; t += 2) {
      stone(side*12.32f, t*7.32f, 0.7f, 0.7f, 0, 0.7f, 8, 0x726079);
      stone(side*12.32f, t*7.32f, 0.40f, 0.4f, 0, 0.5f, 4, BRASS);
      brazier(side*6, t*7.4f, time);
      brazier(side*12.4f, t*3, time);
    }
  }
  gate(room->phase == ROOM_CLEAR || room->phase == ROOM_WON, time);
  for (int i = 0; i < ROOM_PILLARS; i++)
    pillar(room_pillars[i]);
}

static void rush_lane(const RoomEnemy *e) {
  float length = room_rush_ticks(e) * ROOM_RUSH_STRIDE;
  float width = ROOM_BRUTE_RADIUS + ROOM_PLAYER_RADIUS;
  float t = 1 - (float)e->cooldown / ROOM_BRACE_TICKS;
  draw_push_facing(e->pos, e->aim);
  draw_tint(GOLD, 0.09f + t*0.15f);
  draw_rect(0, -width, length, 2*width);
  ring(length, 0, width, 0.045f, GOLD, 0.75f);
  for (int side = -1; side <= 1; side += 2) {
    draw_tint(GOLD, 0.8f);
    draw_rect(0, side*width, length, -side*0.045f);
    glBegin(GL_QUADS);
    for (float x = 0.8f; x < length; x += 1.25f) {
      draw_tint(x < length*t ? IVORY : GOLD, 0.77f);
      glVertex2f(x, 0); glVertex2f(x-0.36f, side*0.42f);
      glVertex2f(x-0.53f, side*0.42f); glVertex2f(x-0.17f, 0);
    }
    glEnd();
  }
  glPopMatrix();
}

static void fuse(const RoomEnemy *e) {
  float r = ROOM_BLAST_RADIUS, x = e->pos.x, y = e->pos.y;
  if (e->action == ROOM_BLAST) {
    float fade = (float)e->cooldown / ROOM_BLAST_TICKS;
    draw_glow(x, y, r*1.35f, FLAME, fade);
    ring(x, y, r, 0.52f*fade, GOLD, fade);
    ring(x, y, r*(1-0.55f*fade), 0.24f*fade, IVORY, fade);
    return;
  }
  float t = 1 - (float)e->cooldown / ROOM_FUSE_TICKS;
  ring(x, y, r, r, FUSE, 0.12f+0.20f*t);
  ring(x, y, r, 0.075f, FUSE, 1);
  ring(x, y, r*(1-t)+0.48f*t, 0.065f, IVORY, 0.85f);
  for (int i = 0; i < 12; i++) {
    Vec2 p = v2_add_scaled(e->pos, v2_dir(i*TITAN_TAU/12), r);
    diamond(p.x, p.y, 0.095f, 0.095f, GOLD);
  }
}

static void scope(const RoomEnemy *e) {
  float t = 1 - (float)e->cooldown / ROOM_SCOPE_TICKS;
  float length = 0;
  Vec2 p = e->pos, velocity = v2_scale(e->aim, ROOM_SNIPER_SPEED);
  while (length < 2*(ROOM_X+ROOM_Y)) {
    p = v2_add_scaled(p, velocity, 1.0f/ROOM_HZ);
    if (room_blocked(p, ROOM_SHOT_RADIUS)) break;
    length += ROOM_SNIPER_SPEED/ROOM_HZ;
  }
  draw_push_facing(e->pos, e->aim);
  draw_tint(ROSE, 0.26f+0.35f*t);
  draw_rect(0, -0.10f, length, 0.20f);
  rect(0, -0.028f, length, 0.056f, t > 0.75f ? IVORY : ROSE);
  ring(0, 0, 1.4f-0.8f*t, 0.055f, ROSE, 1);
  glPopMatrix();
}

// The three locked directions match volley() in room.c. Trace dashes in
// shot-radius increments so the warning stops at cover.
static void warning(const RoomEnemy *e) {
  float charge = 1 - (float)e->cooldown / ROOM_WINDUP_TICKS;
  ring(e->pos.x, e->pos.y, 1.05f-0.40f*charge, 0.06f, FLAME, 0.9f);
  Vec2 side = v2(-e->aim.y, e->aim.x);
  for (int j = -1; j <= 1; j++) {
    Vec2 dir = v2_add_scaled(e->aim, side, j*0.24f);
    draw_push_facing(e->pos, dir);
    dir = v2_scale(dir, 1 / v2_len(dir));
    draw_tint(0xff834a, 0.36f+0.57f*charge);
    glBegin(GL_QUADS);
    for (int k = 6; k*ROOM_SHOT_RADIUS < 2*(ROOM_X+ROOM_Y); k++) {
      float d = k*ROOM_SHOT_RADIUS;
      if (room_blocked(v2_add_scaled(e->pos, dir, d), ROOM_SHOT_RADIUS))
        break;
      if (k%4 < 2)
        draw_quad(d, -0.022f, ROOM_SHOT_RADIUS, 0.044f);
    }
    glEnd();
    glPopMatrix();
  }
}

static void brute(const RoomEnemy *e) {
  int stunned = e->action == ROOM_STUNNED;
  unsigned armor = e->flash ? IVORY : stunned ? 0x826380 : 0xe87529;
  if (e->action == ROOM_RUSHING) {
    for (int s = -1; s <= 1; s += 2) {
      draw_glow(-0.74f, s*0.45f, 1.15f, FLAME, 0.75f);
      diamond(-1.07f, s*0.45f, 0.98f, 0.11f, GOLD);
    }
  }
  stone(-0.14f, 0, 0.65f, 0.66f, -0.25f, 0.56f, 8, armor);
  for (int s = -1; s <= 1; s += 2) {
    stone(0, s*0.52f, 0.57f, 0.34f, 0.11f, 0.38f, 6, armor);
    stone(0.39f, s*0.52f, 0.55f, 0.165f, -0.24f, 0.24f, 4, stunned ? BRASS : IVORY);
  }
  stone(0.19f, 0, 0.51f, 0.45f, 0.18f, 0.43f, 6, stunned ? BRASS : GOLD);
  diamond(0.35f, 0, 0.26f, 0.39f, INK);
  if (stunned) {
    for (int i = 0; i < 3; i++) {
      Vec2 p = v2_dir(e->cooldown*0.065f + i*TITAN_TAU/3);
      diamond(p.x, p.y, 0.105f, 0.14f, GOLD);
    }
  } else {
    if (e->action == ROOM_BRACED) draw_glow(0.35f, 0, 0.95f, FLAME, 1);
    diamond(0.35f, 0, 0.095f, 0.27f, IVORY);
  }
}

static void crawler(const RoomEnemy *e) {
  int lit = e->action == ROOM_FUSED;
  for (int s = -1; s <= 1; s += 2) {
    for (int i = -1; i <= 1; i++) {
      stone(i*0.31f, s*0.33f, 0.11f, 0.25f, -0.07f, 0.13f, 4, 0xf78355);
    }
  }
  stone(0, 0, 0.48f, 0.42f, -0.10f, 0.32f, 8, e->flash ? IVORY : 0xb32048);
  ring(-0.07f, 0, 0.33f, 0.33f, INK, 1);
  draw_glow(-0.07f, 0, lit ? 0.73f : 0.36f, FUSE, 1);
  ring(-0.07f, 0, 0.24f, 0.07f, lit ? IVORY : GOLD, 1);
  diamond(-0.07f, 0, 0.13f, 0.13f, lit && e->cooldown%18 < 9 ? IVORY : FUSE);
}

static void enemy(const RoomEnemy *e) {
  if (!e->hp && !e->flash)
    return;
  draw_push_facing(e->pos, e->aim);
  float flash = e->flash / 10.0f;
  if (e->hp) {
    draw_glow(0, 0, 0.92f, INK, 1);
    unsigned red = e->flash ? IVORY : 0xff403b;
    if (e->kind == ROOM_HOUND) {
      for (int s = -1; s <= 1; s += 2) {
        stone(-0.21f, s*0.30f, 0.39f, 0.16f, 0.21f, 0.24f, 4, red);
        stone(-0.32f, s*0.32f, 0.16f, 0.075f, 0, 0.06f, 4, 0xffae51);
      }
      stone(0, 0, 0.52f, 0.36f, 0.17f, 0.30f, 6, red);
      diamond(0.14f, 0, 0.28f, 0.32f, 0x50142b);
      for (int s = -1; s <= 1; s += 2)
        diamond(0.13f, s*0.155f, 0.09f, 0.105f, IVORY);
      stone(0.33f, 0, 0.23f, 0.14f, 0, 0.1f, 4, 0xff7943);
    } else if (e->kind == ROOM_BRUTE) {
      brute(e);
    } else if (e->kind == ROOM_CRAWLER) {
      crawler(e);
    } else if (e->kind == ROOM_SNIPER) {
      stone(-0.22f, 0, 0.39f, 0.68f, -0.14f, 0.42f, 4, e->flash ? IVORY : 0xd840b7);
      stone(0, 0, 0.55f, 0.35f, 0.22f, 0.31f, 6, 0x702d76);
      for (int s = -1; s <= 1; s += 2)
        stone(0.50f, s*0.12f, 0.51f, 0.075f, 0, 0.09f, 4, ROSE);
      draw_glow(0, 0, e->cooldown <= ROOM_SCOPE_TICKS ? 0.87f : 0.39f, ROSE, 1);
      diamond(0, 0, 0.21f, 0.13f, IVORY);
    } else {
      int lock = e->cooldown <= ROOM_WINDUP_TICKS;
      stone(0, 0, 0.60f, 0.60f, 0, 0.52f, 8, red);
      for (int s = -1; s <= 1; s += 2)
        stone(0, s*0.46f, 0.49f, 0.19f, -0.14f, 0.21f, 4, 0xffba57);
      ring(0, 0, 0.36f, 0.36f, INK, 1);
      draw_glow(0.1f, 0, lock ? 1.2f : 0.45f, FLAME, 0.96f);
      diamond(0.06f, 0, 0.22f, 0.31f, lock ? IVORY : 0xffb33e);
      diamond(0.12f, 0, 0.07f, 0.16f, lock ? FLAME : INK);
    }
  }
  if (flash > 0) {
    draw_glow(0, 0, 1.5f, 0xff9a4f, flash);
    for (int i = 0; i < 8; i++) {
      glRotatef(45, 0, 0, 1);
      diamond((e->hp ? 0.65f : 1.27f) * (1-flash*0.6f), 0, flash*0.26f, flash*0.09f, IVORY);
    }
  }
  glPopMatrix();
}

static void player(const Room *room, float time) {
  draw_push_facing(room->player, room->aim);
  float cast = (float)room->cooldown / ROOM_FIRE_TICKS;
  int hurt = room->invulnerable > ROOM_INVULNERABLE_TICKS-16;
  draw_glow(0, 0, 1.52f, hurt ? FLAME : 0x17bbea, 0.52f);
  ring(0, 0, 0.58f, 0.032f, ICE, 0.65f);
  if (room->invulnerable)
    ring(0, 0, 0.72f, 0.07f, hurt ? FLAME : IVORY, 0.68f+0.31f*sinf(time*36));
  // Windblown mantle, ivory hood and visor, then the wand and aim marker.
  for (int s = -1; s <= 1; s += 2)
    stone(-0.26f, s*0.19f, 0.49f, 0.22f, 0.20f, 0.21f, 4, 0x21c8fe);
  stone(0, 0, 0.46f, 0.43f, -0.20f, 0.32f, 8, hurt ? 0xff7752 : 0xe9ffff);
  stone(0.17f, 0, 0.24f, 0.31f, 0, 0.16f, 6, INK);
  for (int s = -1; s <= 1; s += 2)
    diamond(0.24f, s*0.12f, 0.07f, 0.058f, ICE);
  rect(0.40f, -0.055f, 0.39f, 0.11f, BRASS);
  float tip = 0.80f - cast*0.13f;
  draw_glow(tip, 0, 0.41f+cast*0.34f, ICE, 0.85f);
  diamond(tip, 0, 0.16f, 0.12f, 0xffffff);
  if (room->phase == ROOM_FIGHT) {
    for (int i = 0; i < 4; i++) {
      float d = 1.10f + i*0.30f;
      if (room_blocked(v2_add_scaled(room->player, room->aim, d), ROOM_SHOT_RADIUS))
        break;
      if (i < 3) {
        diamond(d, 0, 0.055f, 0.042f, ICE);
      } else {
        diamond(d, 0, 0.22f, 0.13f, ICE);
        diamond(d-0.08f, 0, 0.11f, 0.065f, INK);
      }
    }
  }
  glPopMatrix();
}

// Draw over the scene so the aim point survives desktop cursor auto-hide.
void dungeon_crosshair(Vec2 target) {
  glPushMatrix();
  glTranslatef(target.x, target.y, 0);
  ring(0, 0, 0.26f, 0.105f, INK, 1);
  ring(0, 0, 0.23f, 0.046f, ICE, 1);
  for (int i = 0; i < 4; i++) {
    rect(0.13f, -0.053f, 0.24f, 0.106f, INK);
    rect(0.16f, -0.023f, 0.18f, 0.046f, IVORY);
    glRotatef(90, 0, 0, 1);
  }
  glPopMatrix();
}

static void shot(const RoomShot *s) {
  draw_push_facing(s->pos, s->velocity);
  if (s->kind == ROOM_SNIPER_BOLT) {
    draw_glow(0, 0, 0.86f, ROSE, 1);
    diamond(-0.39f, 0, 0.64f, 0.15f, ROSE);
    diamond(-0.1f, 0, 0.30f, 0.09f, IVORY);
  } else if (s->kind == ROOM_SENTRY_BOLT) {
    draw_glow(0, 0, 0.75f, 0xff2b10, 0.88f);
    ring(0, 0, 0.21f, 0.21f, 0xff4623, 1);
    ring(0, 0, ROOM_SHOT_RADIUS, ROOM_SHOT_RADIUS, IVORY, 1);
  } else {
    draw_glow(0, 0, 0.53f, ICE, 0.83f);
    diamond(-0.17f, 0, 0.39f, ROOM_SHOT_RADIUS, ICE);
    diamond(0, 0, 0.19f, 0.07f, 0xffffff);
  }
  glPopMatrix();
}

static void hud(const Room *room, int paused) {
  // Dim torch spill behind the lettering, not the playable floor.
  draw_tint(INK, 0.65f);
  draw_rect(-13, 7.96f, 26, 1.04f);
  draw_rect(-13, -9, 26, 1.04f);
  draw_text(-12.48f, 8.53f, 0.061f, IVORY, "HEALTH");
  for (int i = 0; i < ROOM_HEALTH; i++) {
    float x = -9.34f + i*0.72f;
    diamond(x, 8.32f, 0.34f, 0.36f, 0x56516b);
    if (i < room->hp)
      stone(x, 8.32f, 0.30f, 0.32f, 0, 0.22f, 4, room->hp == 1 ? FLAME : ICE);
  }
  int alive = 0;
  for (int i = 0; i < ROOM_ENEMIES; i++)
    alive += room->enemies[i].hp > 0;
  draw_text(7.23f, 8.53f, 0.061f, IVORY, "FOES");
  for (int i = 0; i < ROOM_ENEMIES; i++)
    diamond(9.38f + i*0.57f, 8.32f, 0.19f, 0.27f, i < alive ? FLAME : 0x373149);
  int clear = room->phase == ROOM_CLEAR;
  draw_text_centered(0, 8.59f, 0.076f, clear ? MINT : 0xffc880, clear ? "EXIT NORTH" : room->foundry ? "THE FOUNDRY" : "EMBER VAULT");
  draw_text_centered(0, -8.13f, 0.054f, 0xcac9e4,
                     "WASD MOVE   MOUSE AIM   LEFT CLICK FIRE   ESC/P PAUSE   R RETRY");
  if (!paused && room->phase != ROOM_WON && room->phase != ROOM_LOST)
    return;
  int won = room->phase == ROOM_WON;
  unsigned accent = paused ? ICE : won ? MINT : 0xff7952;
  draw_tint(INK, 0.56f);
  draw_rect(-13.25f, -7.96f, 26.5f, 15.92f);
  rect(-6.5f, -1.72f, 13, 3.44f, INK);
  for (int side = -1; side <= 1; side += 2) {
    rect(-6.5f, side*1.72f, 13, 0.04f, BRASS);
    diamond(0, side*1.72f, 0.33f, 0.19f, accent);
  }
  draw_text_centered(0, 1.0f, 0.14f, accent, paused ? "PAUSED" : won ? "YOU ESCAPED" : "YOU FELL");
  draw_text_centered(0, -0.53f, 0.068f, IVORY, paused ? "ESC/P RESUME   R RETRY" : "R RETRY");
}

void dungeon_draw(const Room *room, int width, int height, int paused) {
  if (!draw_ortho(width, height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, -4, 4))
    return;
  glClearColor(0.033f, 0.030f, 0.078f, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_LIGHTING);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glEnable(GL_NORMALIZE);
  glEnable(GL_LIGHT0);
  glEnable(GL_COLOR_MATERIAL);
  const GLfloat sun[] = {-0.42f, 0.75f, 0.60f, 0}, fill[] = {0.39f, 0.36f, 0.49f, 1};
  glLightfv(GL_LIGHT0, GL_POSITION, sun);
  glLightModelfv(GL_LIGHT_MODEL_AMBIENT, fill);

  float time = (float)room->tick / ROOM_HZ;
  vault(room, time);
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    const RoomEnemy *e = &room->enemies[i];
    if (e->action == ROOM_BLAST && e->cooldown) fuse(e);
    if (!e->hp) continue;
    if (e->action == ROOM_BRACED) rush_lane(e);
    if (e->action == ROOM_FUSED) fuse(e);
    if (e->kind == ROOM_SNIPER && e->cooldown <= ROOM_SCOPE_TICKS) scope(e);
    if (e->kind == ROOM_SENTRY && e->cooldown <= ROOM_WINDUP_TICKS) warning(e);
  }
  if (room->phase == ROOM_FIGHT || room->phase == ROOM_LOST) {
    for (int i = 0; i < ROOM_ENEMIES; i++)
      enemy(&room->enemies[i]);
  }
  player(room, time);
  for (int i = 0; i < ROOM_SHOTS; i++)
    if (room->shots[i].life)
      shot(&room->shots[i]);
  hud(room, paused);
}
