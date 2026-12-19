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

// Optional process-lifetime hooks for a native game surface hint. Attach before
// first show; detach a non-null result before destroying the SDL window.
struct SDL_Window;
typedef struct {
  void *(*attach)(struct SDL_Window *window);
  void (*detach)(void *handle);
} WindowHint;

// Hot only: engine_fd identifies the running image. On automatic reload,
// the bootstrap carries the borrowed manifest out and any rejection back.
typedef struct EngineReload EngineReload;
TITAN_API int engine_run(void **root, int engine_fd, EngineReload *reload, int argc, char **argv, const WindowHint *hint);
// The last fallible step before commit. Failure leaves all live slots intact.
TITAN_API int engine_resume(void *root, EngineReload *reload);

#endif
