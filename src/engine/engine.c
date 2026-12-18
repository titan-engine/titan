#include "engine.h"
#include "window.h"
#include "src/game/game.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef TITAN_HOT
#include "src/hot/image.h"
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>

static int bind_import(const Image *image, const char *symbol, uint64_t abi, const void *slot) {
  typedef int (*Bind)(uint64_t, const void *);
  Bind bind = (Bind)dlsym(image->handle, symbol);
  return bind && bind(abi, slot);
}

#include "registry.h"
#endif

#ifndef ENGINE_STEP
#define ENGINE_STEP 1
#endif

// Bump for incompatible changes, even when sizeof(EngineState) is unchanged.
#ifndef ENGINE_STATE_VERSION
#define ENGINE_STATE_VERSION 5
#endif

// This prefix stays readable across all engine state versions.
typedef struct {
  uint32_t version;
  uint32_t size;
} StateHeader;

typedef struct {
  StateHeader header;
  Game *game;
  Window *window;
#ifdef TITAN_HOT
  uint64_t registry_abi;
  Modules modules;
  int manifest;
  char input[63];
  size_t used;
#endif
} EngineState;

int engine_resume(void *root, int manifest) {
  const StateHeader *header = root;
  if (!header || header->version != ENGINE_STATE_VERSION || header->size != sizeof(EngineState)) {
    fprintf(stderr, "Incompatible engine state.\n");
    return 0;
  }
#ifdef TITAN_HOT
  EngineState *state = root;
  if (state->registry_abi != TITAN_REGISTRY_ABI || !modules_bind(&state->modules)) {
    fprintf(stderr, "Incompatible engine registry.\n");
    return 0;
  }
  // The bootstrap has validated this engine. Check the rest of the same
  // publication before committing anything. Manual engine swaps skip this.
  return manifest < 0 || modules_reload(&state->modules, NULL, manifest) != IMAGE_FAILED;
#else
  (void)manifest;
  return 1;
#endif
}

static void shutdown_engine(EngineState *state) {
  const TitanAllocator allocator = {malloc, free};
  if (state->game)
    game_destroy(state->game, &allocator);
  if (state->window)
    window_close(state->window);
#ifdef TITAN_HOT
  modules_close(&state->modules);
  if (state->manifest >= 0)
    close(state->manifest);
#endif
  free(state);
}

static EngineState *start_engine(void) {
  EngineState *state = calloc(1, sizeof(*state));
  if (!state)
    return NULL;
  state->header.version = ENGINE_STATE_VERSION;
  state->header.size = sizeof(*state);
#ifdef TITAN_HOT
  state->manifest = -1;
  build_poll(&state->manifest);
  state->registry_abi = TITAN_REGISTRY_ABI;
  if (!modules_open(&state->modules) || !modules_bind(&state->modules)) {
    shutdown_engine(state);
    return NULL;
  }
#endif
  const TitanAllocator allocator = {malloc, free};
  state->game = game_create(&allocator);
  if (!state->game) {
    shutdown_engine(state);
    return NULL;
  }
  return state;
}

#ifdef TITAN_HOT
// Don't block inside fgets while idle or partway through a piped command.
// Keep unread bytes in the root so even an engine swap preserves them.
static int wait_for_input(EngineState *state) {
  struct pollfd input = {STDIN_FILENO, POLLIN, 0};
  int ready = poll(&input, 1, 100);
  if (ready <= 0)
    return ready == 0 || errno == EINTR ? 1 : -1;
  ssize_t n = read(STDIN_FILENO, state->input + state->used, sizeof(state->input) - state->used);
  if (n <= 0)
    return n < 0 && errno == EINTR ? 1 : (int)n;
  state->used += n;
  return 1;
}
#endif

int engine_run(void **root, int engine_fd, int *manifest, int argc, char **argv) {
  EngineState *state = *root;
  if (!state) {
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "--play"))) {
      fprintf(stderr, "Usage: %s [--play]\n", argv[0]);
      return ENGINE_ERROR;
    }
    state = start_engine();
    if (!state) {
      fprintf(stderr, "Engine startup failed.\n");
      return ENGINE_ERROR;
    }
    if (argc == 2) {
      state->window = window_open();
      if (!state->window) {
        shutdown_engine(state);
        return ENGINE_ERROR;
      }
    }
    *root = state;
    if (!state->window && isatty(STDIN_FILENO))
      fprintf(stderr, "Titan | Enter: tick%s | q: quit\n",
              engine_fd >= 0 ? " | auto reload on | r [engine|game|physics|audio]: retry" : "");
  }

  char command[64];
  int result = ENGINE_EXIT;
  for (;;) {
#ifdef TITAN_HOT
    if (build_poll(&state->manifest)) {
      if (!build_matches(state->manifest, "engine", engine_fd)) {
        *manifest = state->manifest;
        return ENGINE_RELOAD;
      }
      enum ImageResult update = modules_reload(&state->modules, NULL, state->manifest);
      if (update == IMAGE_FAILED)
        fprintf(stderr, "Reload rejected; continuing with the previous build.\n");
      else if (update == IMAGE_READY)
        fprintf(stderr, "Modules reloaded.\n");
    }
#endif
    if (state->window) {
      if (!window_frame(state->window, state->game))
        break;
      continue;
    }
#ifdef TITAN_HOT
    char *end = memchr(state->input, '\n', state->used);
    if (!end && state->used < sizeof(state->input)) {
      int status = wait_for_input(state);
      if (status > 0)
        continue; // Check the marker again before the next tick.
      if (status < 0 || !state->used) {
        result = status < 0 ? ENGINE_ERROR : ENGINE_EXIT;
        break;
      }
    }
    size_t len = end ? (size_t)(end - state->input) + 1 : state->used;
    memcpy(command, state->input, len);
    command[len] = '\0';
    state->used -= len;
    memmove(state->input, state->input + len, state->used);
#else
    (void)manifest;
    if (!fgets(command, sizeof(command), stdin)) {
      result = ferror(stdin) ? ENGINE_ERROR : ENGINE_EXIT;
      break;
    }
#endif
    command[strcspn(command, "\r\n")] = '\0';
    if (!*command || !strcmp(command, "tick")) {
      printf("%" PRIu64 "\n", game_tick(state->game, ENGINE_STEP));
      fflush(stdout);
      continue;
    }
    if (!strcmp(command, "q") || !strcmp(command, "quit"))
      break;

    char *target = strchr(command, ' ');
    if (target)
      *target++ = '\0';
    if (strcmp(command, "r") && strcmp(command, "reload")) {
      fprintf(stderr, "Unknown command: %s\n", command);
      continue;
    }
    if (engine_fd < 0) {
      fprintf(stderr, "Reload requires a hot build.\n");
      continue;
    }
    if (!target || !strcmp(target, "engine")) {
      *manifest = -1;
      return ENGINE_RELOAD;
    }
#ifdef TITAN_HOT
    enum ImageResult reload = modules_reload(&state->modules, target, -1);
    if (reload == IMAGE_FAILED)
      fprintf(stderr, "Reload rejected: %s.\n", target);
    else
      fprintf(stderr, "%s %s.\n", target, reload == IMAGE_READY ? "reloaded" : "unchanged");
#endif
  }

  shutdown_engine(state);
  *root = NULL;
  return result;
}
