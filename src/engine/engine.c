#include "engine.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef ENGINE_STEP
#define ENGINE_STEP 1
#endif

// Bump for incompatible changes, even when sizeof(EngineState) is unchanged.
#ifndef ENGINE_STATE_VERSION
#define ENGINE_STATE_VERSION 1
#endif

// This prefix stays readable across all engine state versions.
typedef struct {
  uint32_t version;
  uint32_t size;
} StateHeader;

typedef struct {
  StateHeader header;
  uint64_t counter;
} EngineState;

int engine_can_resume(const void *root) {
  const StateHeader *header = root;
  return header && header->version == ENGINE_STATE_VERSION &&
         header->size == sizeof(EngineState);
}

static void tick(EngineState *state) {
  state->counter += ENGINE_STEP;
  printf("%" PRIu64 "\n", state->counter);
  fflush(stdout);
}

int engine_run(void **root, int can_reload) {
  EngineState *state = *root;
  if (!state) {
    state = calloc(1, sizeof(*state));
    if (!state) {
      perror("engine state");
      return ENGINE_ERROR;
    }
    state->header.version = ENGINE_STATE_VERSION;
    state->header.size = sizeof(*state);
    *root = state;
    if (isatty(STDIN_FILENO))
      fprintf(stderr, "Titan | Enter: tick%s | q: quit\n", can_reload ? " | r: reload" : "");
  }

  // One command per frame keeps this first headless loop deterministic.
  char command[64];
  while (fgets(command, sizeof(command), stdin)) {
    command[strcspn(command, "\r\n")] = '\0';
    if (!*command || !strcmp(command, "tick")) {
      tick(state);
    } else if (!strcmp(command, "r") || !strcmp(command, "reload")) {
      if (can_reload)
        return ENGINE_RELOAD;
      fprintf(stderr, "Reload requires a hot build.\n");
    } else if (!strcmp(command, "q") || !strcmp(command, "quit")) {
      break;
    } else {
      fprintf(stderr, "Unknown command: %s\n", command);
    }
  }

  free(state);
  *root = NULL;
  return ferror(stdin) ? ENGINE_ERROR : ENGINE_EXIT;
}
