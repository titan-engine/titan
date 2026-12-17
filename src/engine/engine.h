#ifndef TITAN_ENGINE_H
#define TITAN_ENGINE_H

#include "titan.h"

// The engine owns *root from first entry through shutdown. Only return
// ENGINE_RELOAD at a safe point, with no outstanding calls into this image.
enum EngineResult {
  ENGINE_EXIT = 0,
  ENGINE_ERROR = 1,
  ENGINE_RELOAD = 2,
};

TITAN_API int engine_run(void **root, int can_reload);
// A candidate must not mutate the running generation's state.
TITAN_API int engine_can_resume(const void *root);

#endif
