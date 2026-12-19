#include "flight.h"

#include <math.h>
#include <string.h>

// replay.py sends a bounded, native-endian stream once, before SDL starts.
// Read the entire track or reject it; no file or code pointer survives reload.
Ghost *ghost_load(FILE *file, uint32_t seed, const TitanAllocator *allocator) {
  _Static_assert(sizeof(float) == 4 && sizeof(GhostPose) == 16, "expected =fffI ghost poses");
  char magic[4];
  uint32_t header[4];
  if (fread(magic, 1, 4, file) != 4 || memcmp(magic, "DSG1", 4) ||
      fread(header, sizeof(uint32_t), 4, file) != 4)
    return NULL;
  uint32_t sector = header[1], count = header[2], result = header[3];
  if (!seed || header[0] != seed || !sector || sector > SECTORS || !count ||
      count > GAME_HZ * 60 * 15 || result > GHOST_DOCKED)
    return NULL;
  Ghost *g = allocator->allocate(sizeof(*g) + count * sizeof(GhostPose));
  if (!g)
    return NULL;
  memset(g, 0, sizeof(*g));
  g->seed = seed;
  g->sector = sector;
  g->count = count;
  g->result = result;
  if (fread(g->poses, sizeof(GhostPose), count, file) != count || fgetc(file) != EOF || ferror(file))
    goto invalid;
  uint32_t cargo = 0;
  for (uint32_t i = 0; i < count; i++) {
    const GhostPose *p = &g->poses[i];
    if (!(fabsf(p->x) <= 18 && fabsf(p->y) <= 11 && fabsf(p->heading) <= 100000) ||
        p->cargo < cargo || p->cargo > ROCKS)
      goto invalid;
    while (cargo < p->cargo) {
      if (cargo < QUOTA)
        g->splits[cargo] = i + 1;
      cargo++;
    }
  }
  if (result == GHOST_DOCKED && cargo < QUOTA)
    goto invalid;
  return g;
invalid:
  allocator->release(g);
  return NULL;
}

int ghost_matches(const Ghost *g, const Flight *f) {
  return g && g->seed == f->seed && g->sector == (uint32_t)f->sector;
}

void ghost_step(Ghost *g, const Flight *f, enum Phase before) {
  if (!g)
    return;
  if (!ghost_matches(g, f) || f->phase == READY) {
    g->elapsed = g->split_tick = g->split = 0;
    return;
  }
  // Phases are post-step: resume and the first terminal tick both count.
  if (f->phase == PAUSED || before == LOST || before == RECOVERED)
    return;
  g->elapsed++;
  while (g->split < f->cargo && g->split < QUOTA && g->splits[g->split]) {
    g->split++;
    g->split_tick = g->elapsed;
  }
}

const GhostPose *ghost_pose(const Ghost *g) {
  return g->elapsed && g->elapsed <= g->count ? &g->poses[g->elapsed - 1] : NULL;
}
