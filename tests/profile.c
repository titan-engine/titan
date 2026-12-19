#include "src/engine/profile.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  Profile p = {0};
  profile_frame(&p, 0.003, 0.003);
  assert(!p.count && !profile_stats(&p).samples);

  // A reload between frames belongs to the interval about to close. The
  // simulation cap must not clip the graph, percentiles or spike context.
  p.current.reload = 160;
  profile_frame(&p, 0.250, 0.100);
  FrameStats stats = profile_stats(&p);
  assert(stats.samples == 1 && stats.p50 == 250 && stats.p95 == 250 && stats.p99 == 250);
  assert(stats.max == 250 && stats.age == 0 && p.dropped_ms == 150);
  assert(!strcmp(stats.phase, "RELOAD") && stats.phase_ms == 160);
  assert(!p.current.reload);

  for (int i = 1; i < PROFILE_FRAMES; i++) {
    p.current.draw = i;
    double seconds = i / 1000.0;
    profile_frame(&p, seconds, seconds < 0.1 ? seconds : 0.1);
  }
  p.current.swap = 110; // The unfinished frame must not enter the statistics.
  stats = profile_stats(&p);
  assert(stats.samples == 30 && fabs(stats.mean.draw - 104.5) < 1e-8 && !stats.mean.swap);
  assert(stats.p50 == 60 && stats.p95 == 114 && stats.p99 == 119);
  assert(stats.age == 119 && stats.max == 250 && !strcmp(stats.phase, "RELOAD"));

  // Overwrite the outlier with a tie for the new maximum. Prefer the newer
  // frame, and don't let sorting disturb the following ring eviction.
  profile_frame(&p, 0.119, 0.100);
  stats = profile_stats(&p);
  assert(stats.age == 0 && stats.max == 119);
  assert(!strcmp(stats.phase, "SWAP") && stats.phase_ms == 110);
  assert(stats.p50 == 60 && stats.p95 == 114 && stats.p99 == 119);
  p.current.update = 5;
  profile_frame(&p, 0.200, 0.100);
  stats = profile_stats(&p);
  assert(stats.p50 == 61 && stats.p95 == 115 && stats.p99 == 119);
  assert(!strcmp(stats.phase, "OTHER") && stats.phase_ms == 195);
  puts("frame percentiles, spike attribution and history wrap: OK");
}
