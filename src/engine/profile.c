#include "profile.h"

#ifndef NDEBUG
#include "src/audio/audio.h"
#include "src/draw.h"
#include <SDL2/SDL_timer.h>
#include <ctype.h>
#include <stdio.h>

double profile_ms(void) {
  return (double)SDL_GetPerformanceCounter() * 1000 / SDL_GetPerformanceFrequency();
}

// The start-to-start interval belongs to the previous frame, including swap,
// recording flushes, delays and reloads. Never average in a partial frame.
void profile_frame(Profile *p, double elapsed, double accepted) {
  if (p->running) {
    p->current.elapsed = elapsed * 1000;
    p->history[p->next] = p->current;
    p->next = (p->next + 1) % PROFILE_FRAMES;
    if (p->count < PROFILE_FRAMES)
      p->count++;
  }
  p->current = (FrameTiming){0};
  p->running = 1;
  p->dropped_ms += (elapsed - accepted) * 1000;
  p->steps = 0;
}

enum { WHITE = 0xe7f4ff, DIM = 0x9bb7ce, CYAN = 0x5de9f4, GOLD = 0xffc460, RED = 0xff726e };

// Coordinates in drawable pixels at 1280x800. Keep columns stable as values change.
static void right(int x, int y, unsigned color, const char *text) {
  draw_text(x - draw_text_width(2, text), -y, 2, color, text);
}

static void metric(int x, int y, const char *label, double value, const char *format) {
  char text[24];
  snprintf(text, sizeof(text), format, value);
  draw_text(x, -y, 2, DIM, label);
  right(x+166, y, WHITE, text);
}

#ifdef TITAN_HOT
static void rejection(const ReloadError *error) {
  static const struct { const char *reason; int restart; } details[] = {
    [RELOAD_OPEN]     = {"OPEN FAILED", 0},
    [RELOAD_STAT]     = {"FILE CHECK FAILED", 0},
    [RELOAD_STALE]    = {"STALE MANIFEST", 0},
    [RELOAD_LOAD]     = {"LOAD FAILED", 0},
    [RELOAD_QUERY]    = {"MISSING API", 0},
    [RELOAD_API]      = {"API MISMATCH", 1},
    [RELOAD_STATE]    = {"STATE MISMATCH", 1},
    [RELOAD_IMPORTS]  = {"IMPORT MISMATCH", 1},
    [RELOAD_REGISTRY] = {"REGISTRY MISMATCH", 1},
  };
  char text[48];
  unsigned code = error->reason;
  // A newer candidate may have reported a reason this engine doesn't know.
  if (code >= sizeof(details)/sizeof(details[0]))
    code = RELOAD_LOAD;
  snprintf(text, sizeof(text), "%s - %s", error->module, details[code].reason);
  for (char *c = text; *c; c++)
    *c = toupper((unsigned char)*c);
  draw_tint(0x274159, 1);
  draw_rect(16, -342, 360, 2);
  draw_text(16, -352, 2, RED, text);
  draw_text(16, -378, 2, GOLD, details[code].restart ? "RESTART TITAN" : "REBUILD TO RETRY");
}
#endif

void profile_draw(const Profile *p, int width, int height, int audio, int muted) {
#ifdef TITAN_HOT
  const char *mode = "HOT";
  int rejected = p->error.reason != RELOAD_OK;
  unsigned accent = rejected ? RED : p->attempts ? 0x54f3b4 : CYAN;
  int height_px = rejected ? 406 : 338;
#else
#ifdef TITAN_DYNAMIC
  const char *mode = "DYNAMIC";
#else
  const char *mode = "STATIC";
#endif
  unsigned accent = CYAN;
  int height_px = 252;
#endif
  glPushAttrib(GL_ENABLE_BIT | GL_TRANSFORM_BIT | GL_VIEWPORT_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT);
  glDisable(GL_LIGHTING);
  glDisable(GL_DEPTH_TEST);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glViewport(0, 0, width, height);
  glMatrixMode(GL_PROJECTION);
  glPushMatrix();
  glLoadIdentity();
  float scale = width/1280.0f < height/800.0f ? width/1280.0f : height/800.0f;
  if (scale < 1 && width >= 820 && height >= height_px + 82)
    scale = 1;
  glOrtho(0, width/scale, -height/scale, 0, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glPushMatrix();
  glLoadIdentity();
  glTranslatef(width/scale-408, -76, 0);
  draw_tint(0x06121f, 0.94f);
  draw_rect(0, 0, 392, -height_px);
  draw_tint(accent, 1);
  draw_rect(0, 0, 392, -4);
  draw_text(16, -18, 2, accent, "TITAN");
  draw_text(100, -18, 2, DIM, mode);
  right(376, 18, DIM, "F1");

  // Show every interval, but smooth numeric readings over the last 30 frames.
  FrameTiming sum = {0};
  int n = p->count < 30 ? p->count : 30;
  if (!n)
    n = 1;
  draw_tint(0x132738, 1);
  draw_rect(16, -74, 360, -60);
  glBegin(GL_QUADS);
  for (int i = 0; i < p->count; i++) {
    const FrameTiming *f = &p->history[(p->next + PROFILE_FRAMES - 1 - i) % PROFILE_FRAMES];
    if (i < n) {
      sum.elapsed += f->elapsed;
      sum.update += f->update;
      sum.mix += f->mix;
      sum.draw += f->draw;
      sum.swap += f->swap;
    }
    draw_tint(f->elapsed > 33.4 ? RED : f->elapsed > 16.8 ? GOLD : CYAN, 1);
    draw_quad(373 - 3*i, -134, 2, f->elapsed > 40 ? 60 : 1.5f*f->elapsed);
  }
  glEnd();
  draw_tint(WHITE, 0.45f);
  draw_rect(16, -109, 360, 1);
  char text[64];
  snprintf(text, sizeof(text), "%.0f FPS", sum.elapsed > 0 ? 1000*n/sum.elapsed : 0);
  draw_text(16, -46, 2, WHITE, text);
  snprintf(text, sizeof(text), "%.2f MS", sum.elapsed/n);
  right(376, 46, WHITE, text);
  metric(16, 150, "UPDATE", sum.update/n, "%.2f");
  metric(210, 150, "DRAW", sum.draw/n, "%.2f");
  metric(16, 176, "MIX", sum.mix/n, "%.2f");
  metric(210, 176, "SWAP", sum.swap/n, "%.2f");
  metric(16, 202, "STEPS", p->steps, "%.0f");
  if (p->dropped_ms < 1000)
    metric(210, 202, "DROP", p->dropped_ms, "%.0f MS");
  else
    metric(210, 202, "DROP", p->dropped_ms/1000, "%.1f S");
  if (audio && !muted)
    metric(16, 228, "QUEUE", 1000.0*p->queued/AUDIO_RATE, "%.0f MS");
  else
    draw_text(16, -228, 2, DIM, audio ? "MUTED" : "NO AUDIO");
  metric(210, 228, "EMPTY", p->empty, "%.0f");
#ifdef TITAN_HOT
  draw_tint(0x274159, 1);
  draw_rect(16, -254, 360, 2);
  metric(16, 264, "ENGINE", p->generation[0], "%.0f");
  metric(210, 264, "GAME", p->generation[1], "%.0f");
  metric(16, 290, "PHYSICS", p->generation[2], "%.0f");
  metric(210, 290, "AUDIO", p->generation[3], "%.0f");
  snprintf(text, sizeof(text), "%s %.2f MS", rejected ? "FAILED" : "RELOAD", p->reload_ms);
  draw_text(16, -316, 2, accent, p->attempts ? text : "NO RELOAD");
  snprintf(text, sizeof(text), "REJECT %u", p->failures);
  right(376, 316, p->failures ? RED : DIM, text);
  if (rejected)
    rejection(&p->error);
#endif
  glPopMatrix();
  glMatrixMode(GL_PROJECTION);
  glPopMatrix();
  glPopAttrib();
}
#endif
