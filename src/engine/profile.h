#ifndef TITAN_PROFILE_H
#define TITAN_PROFILE_H

typedef struct Profile Profile;

#ifndef NDEBUG
#include <stdint.h>

enum { PROFILE_FRAMES = 120 };

typedef struct {
  double elapsed, update, mix, draw, swap;
} FrameTiming;

// Owned by the engine root. Only values survive a reload, never code or labels.
struct Profile {
  FrameTiming history[PROFILE_FRAMES], current;
  int visible, next, count, steps, running;
  int frozen, slow;
  double start_ms;
  double dropped_ms;
  unsigned queued, empty;
  int primed;
#ifdef TITAN_HOT
  int rejected;
  double started_ms, reload_ms;
  unsigned attempts, failures;
  int fd[4];
  unsigned generation[4];
#endif
};

double profile_ms(void);
void profile_frame(Profile *p, double elapsed, double dropped);
void profile_draw(const Profile *p, int width, int height, int audio, int muted, uint64_t tick);

// Sequential main-thread timings at module boundaries, not nested scopes.
#define PROFILE_START(p) ((p)->start_ms = profile_ms())
#define PROFILE_STOP(p, phase) ((p)->current.phase = profile_ms() - (p)->start_ms)
#else
#define PROFILE_START(p) ((void)(p))
#define PROFILE_STOP(p, phase) ((void)0)
#endif
#endif
