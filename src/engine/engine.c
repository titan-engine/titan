#include "engine.h"
#include "src/game/game.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef TITAN_HOT
#include "src/hot/image.h"
#include <dlfcn.h>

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
#define ENGINE_STATE_VERSION 2
#endif

// This prefix stays readable across all engine state versions.
typedef struct {
  uint32_t version;
  uint32_t size;
} StateHeader;

typedef struct {
  StateHeader header;
  Game *game;
#ifdef TITAN_HOT
  uint64_t registry_abi;
  Modules modules;
#endif
} EngineState;

int engine_can_resume(const void *root) {
  const StateHeader *header = root;
  if (!header || header->version != ENGINE_STATE_VERSION || header->size != sizeof(EngineState))
    return 0;
#ifdef TITAN_HOT
  const EngineState *state = root;
  // Only bind this candidate's imports. The game and physics images stay live.
  return state->registry_abi == TITAN_REGISTRY_ABI && modules_bind(&state->modules);
#else
  return 1;
#endif
}

static void shutdown_engine(EngineState *state) {
  const TitanAllocator allocator = {malloc, free};
  if (state->game)
    game_destroy(state->game, &allocator);
#ifdef TITAN_HOT
  modules_close(&state->modules);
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

int engine_run(void **root, int can_reload) {
  EngineState *state = *root;
  if (!state) {
    state = start_engine();
    if (!state) {
      fprintf(stderr, "Engine startup failed.\n");
      return ENGINE_ERROR;
    }
    *root = state;
    if (isatty(STDIN_FILENO))
      fprintf(stderr, "Titan | Enter: tick%s | q: quit\n",
              can_reload ? " | r [engine|game|physics]: reload" : "");
  }

  // One command per frame keeps this first headless loop deterministic.
  char command[64];
  while (fgets(command, sizeof(command), stdin)) {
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
    if (!can_reload) {
      fprintf(stderr, "Reload requires a hot build.\n");
      continue;
    }
    if (!target || !strcmp(target, "engine"))
      return ENGINE_RELOAD;
#ifdef TITAN_HOT
    enum ImageResult result = modules_reload(&state->modules, target);
    if (result == IMAGE_FAILED)
      fprintf(stderr, "Reload rejected: %s.\n", target);
    else
      fprintf(stderr, "%s %s.\n", target, result == IMAGE_READY ? "reloaded" : "unchanged");
#endif
  }

  shutdown_engine(state);
  *root = NULL;
  return ferror(stdin) ? ENGINE_ERROR : ENGINE_EXIT;
}
