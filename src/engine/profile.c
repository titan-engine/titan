#include "profile.h"

#ifndef NDEBUG
#include "src/audio/audio.h"
#include "src/draw.h"
#include <SDL2/SDL_timer.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif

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

static const FrameTiming *recent(const Profile *p, int age) {
  return &p->history[(p->next + PROFILE_FRAMES - 1 - age) % PROFILE_FRAMES];
}

static int compare_ms(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

// Only while visible. Sort a copy: the graph and spike attribution need chronology.
FrameStats profile_stats(const Profile *p) {
  FrameStats stats = {0};
  if (!p->count)
    return stats;
  double times[PROFILE_FRAMES];
  stats.samples = p->count < 30 ? p->count : 30;
  for (int i = 0; i < p->count; i++) {
    const FrameTiming *f = recent(p, i);
    times[i] = f->elapsed;
    if (times[i] > stats.max) { // Most recent wins ties.
      stats.max = times[i];
      stats.age = i;
    }
    if (i < stats.samples) {
      stats.mean.elapsed += f->elapsed;
      stats.mean.update += f->update;
      stats.mean.mix += f->mix;
      stats.mean.draw += f->draw;
      stats.mean.swap += f->swap;
    }
  }
  stats.mean.elapsed /= stats.samples;
  stats.mean.update /= stats.samples;
  stats.mean.mix /= stats.samples;
  stats.mean.draw /= stats.samples;
  stats.mean.swap /= stats.samples;
  qsort(times, p->count, sizeof(times[0]), compare_ms);
  // Nearest rank: ceil(percent * count / 100) - 1.
  stats.p50 = times[(50 * p->count - 1) / 100];
  stats.p95 = times[(95 * p->count - 1) / 100];
  stats.p99 = times[(99 * p->count - 1) / 100];

  const FrameTiming *f = recent(p, stats.age);
  double other = f->elapsed - f->update - f->mix - f->draw - f->swap - f->reload;
  const struct { const char *name; double ms; } phases[] = {
    {"UPDATE", f->update}, {"MIX", f->mix}, {"DRAW", f->draw},
    {"SWAP", f->swap}, {"RELOAD", f->reload}, {"OTHER", other},
  };
  for (size_t i = 0; i < sizeof(phases)/sizeof(phases[0]); i++) {
    if (phases[i].ms > stats.phase_ms) {
      stats.phase = phases[i].name;
      stats.phase_ms = phases[i].ms;
    }
  }
  return stats;
}

// Process-wide resident set, not just Titan allocations. Zero means unavailable;
// don't display an old sample on failure.
static void sample_memory(Profile *p) {
  double now = profile_ms();
  if (now < p->next_memory_ms)
    return;
  p->next_memory_ms = now + 1000;
  p->rss_mib = p->peak_mib = 0;
#ifdef __APPLE__
  mach_task_basic_info_data_t info;
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info, &count) == KERN_SUCCESS) {
    p->rss_mib = info.resident_size / 1048576.0;
    p->peak_mib = info.resident_size_max / 1048576.0;
  }
#else
  FILE *status = fopen("/proc/self/status", "r");
  if (!status)
    return;
  char line[128];
  while (fgets(line, sizeof(line), status)) {
    unsigned long kib;
    if (sscanf(line, "VmHWM: %lu", &kib) == 1)
      p->peak_mib = kib / 1024.0;
    if (sscanf(line, "VmRSS: %lu", &kib) == 1)
      p->rss_mib = kib / 1024.0;
  }
  fclose(status);
#endif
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

static void timing(int x, int y, const char *label, double ms) {
  metric(x, y, label, ms, ms < 1000 ? "%.2f" : "%.0f");
}

void profile_draw(Profile *p, int width, int height, int audio, int muted) {
  sample_memory(p);
  FrameStats stats = profile_stats(p);
#ifdef TITAN_HOT
  const char *mode = "HOT";
  unsigned accent = p->rejected ? RED : p->attempts ? 0x54f3b4 : CYAN;
  int height_px = 518;
#else
#ifdef TITAN_DYNAMIC
  const char *mode = "DYNAMIC";
#else
  const char *mode = "STATIC";
#endif
  unsigned accent = CYAN;
  int height_px = 432;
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
  if (scale < 1 && width >= 820 && height >= height_px + 92)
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

  draw_tint(0x132738, 1);
  draw_rect(16, -74, 360, -60);
  glBegin(GL_QUADS);
  for (int i = 0; i < p->count; i++) {
    const FrameTiming *f = recent(p, i);
    draw_tint(f->elapsed > 33.4 ? RED : f->elapsed > 16.8 ? GOLD : CYAN, 1);
    draw_quad(373 - 3*i, -134, 2, f->elapsed > 40 ? 60 : 1.5f*f->elapsed);
  }
  glEnd();
  draw_tint(WHITE, 0.45f);
  draw_rect(16, -109, 360, 1);
  char text[64];
  if (p->count) {
    snprintf(text, sizeof(text), "%.0f FPS", stats.mean.elapsed > 0 ? 1000/stats.mean.elapsed : 0);
    draw_text(16, -46, 2, WHITE, text);
    snprintf(text, sizeof(text), "AVG %.2f MS", stats.mean.elapsed);
    right(376, 46, WHITE, text);
    draw_tint(GOLD, 1);
    draw_rect(372 - 3*stats.age, -138, 4, 3);
    draw_text(16, -150, 2, CYAN, "FRAME MS");
    snprintf(text, sizeof(text), "LAST %d", p->count);
    right(376, 150, DIM, text);
    timing(16, 176, "P50", stats.p50);
    timing(210, 176, "P95", stats.p95);
    timing(16, 202, "P99", stats.p99);
    timing(210, 202, "MAX", stats.max);
    snprintf(text, sizeof(text), "%dF AGO", stats.age);
    draw_text(16, -228, 2, GOLD, text);
    if (stats.phase) {
      snprintf(text, sizeof(text), "%s %.2f MS", stats.phase, stats.phase_ms);
      right(376, 228, GOLD, text);
    }
    draw_text(16, -264, 2, CYAN, "MAIN MS");
    snprintf(text, sizeof(text), "AVG %d", stats.samples);
    right(376, 264, DIM, text);
    timing(16, 290, "UPDATE", stats.mean.update);
    timing(210, 290, "DRAW", stats.mean.draw);
    timing(16, 316, "MIX", stats.mean.mix);
    timing(210, 316, "SWAP", stats.mean.swap);
  } else {
    draw_text(16, -46, 2, DIM, "WAITING FOR FRAME");
  }
  metric(16, 352, "STEPS", p->steps, "%.0f");
  if (p->dropped_ms < 1000)
    metric(210, 352, "DROP", p->dropped_ms, "%.0f MS");
  else
    metric(210, 352, "DROP", p->dropped_ms/1000, "%.1f S");
  if (audio && !muted)
    metric(16, 378, "QUEUE", 1000.0*p->queued/AUDIO_RATE, "%.0f MS");
  else
    draw_text(16, -378, 2, DIM, audio ? "MUTED" : "NO AUDIO");
  metric(210, 378, "EMPTY", p->empty, "%.0f");
  metric(16, 404, "RSS", p->rss_mib, p->rss_mib ? "%.0f MIB" : "N/A");
  metric(210, 404, "PEAK", p->peak_mib, p->peak_mib ? "%.0f MIB" : "N/A");
#ifdef TITAN_HOT
  draw_tint(0x274159, 1);
  draw_rect(16, -434, 360, 2);
  metric(16, 444, "ENGINE", p->generation[0], "%.0f");
  metric(210, 444, "GAME", p->generation[1], "%.0f");
  metric(16, 470, "PHYSICS", p->generation[2], "%.0f");
  metric(210, 470, "AUDIO", p->generation[3], "%.0f");
  snprintf(text, sizeof(text), "%s %.2f MS", p->rejected ? "FAILED" : "RELOAD", p->reload_ms);
  draw_text(16, -496, 2, accent, p->attempts ? text : "NO RELOAD");
  snprintf(text, sizeof(text), "REJECT %u", p->failures);
  right(376, 496, p->failures ? RED : DIM, text);
#endif
  glPopMatrix();
  glMatrixMode(GL_PROJECTION);
  glPopMatrix();
  glPopAttrib();
}
#endif
