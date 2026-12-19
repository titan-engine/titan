#define _POSIX_C_SOURCE 200809L
#include "engine.h"
#include "window.h"
#include "src/game/game.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifdef TITAN_HOT
#include "src/game/migration.h"
#include "src/hot/image.h"
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <sys/stat.h>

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
#define ENGINE_STATE_VERSION 12 // 10 is reserved for the incompatible test image.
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
  GameTrace trace;
#ifndef NDEBUG
  Profile profile;
#endif
#ifdef TITAN_HOT
  int live_engine_fd;
  uint64_t registry_abi;
  Modules modules;
  int manifest;
  char input[63];
  size_t used;
#endif
} EngineState;

#ifdef TITAN_HOT
static int migration_offer(const Image *image, uint64_t from, uint64_t to, GameMigrationV1 *out) {
  GameMigrationQueryV1 *query = (GameMigrationQueryV1 *)dlsym(image->handle, "titan_game_get_migration_v1");
  return query && query(sizeof(*out), out) && out->from == from && out->to == to;
}

static int migrate_game(EngineState *state, const Modules *pending) {
  const Modules *live = &state->modules;
  uint64_t from = live->game.state_version, to = pending->game.state_version;
  GameMigrationV1 old = {0}, next = {0};
  if (!from || !to || !migration_offer(&live->game_image, from, to, &old) ||
      !migration_offer(&pending->game_image, from, to, &next) || !old.save || !next.restore ||
      !old.snapshot_size || old.snapshot_size != next.snapshot_size) {
    fprintf(stderr, "game: incompatible state version (%" PRIu64 " -> %" PRIu64 ").\n", from, to);
    return 0;
  }

  const TitanAllocator allocator = {malloc, free};
  void *snapshot = allocator.allocate(old.snapshot_size);
  Game *replacement = NULL;
  if (snapshot && old.save(state->game, snapshot))
    replacement = next.restore(snapshot, &allocator);
  allocator.release(snapshot);
  if (!replacement) {
    fprintf(stderr, "game: migration failed.\n");
    return 0;
  }

  // Point of no return. Retire the old owner while its code AND imports
  // are still live. Only infallible slot and image swaps follow.
  live->game.fn_game_destroy(state->game, &allocator);
  state->game = replacement;
  return 1;
}

static enum ImageResult reload_modules(EngineState *state, const char *name, int manifest) {
  Modules pending = {0};
  Modules *live = &state->modules;
  enum ImageResult result = modules_stage(live, &pending, name, manifest);
  if (result == IMAGE_READY && pending.game_image.handle &&
      pending.game.state_version != live->game.state_version && !migrate_game(state, &pending))
    result = IMAGE_FAILED;
  if (result == IMAGE_FAILED)
    modules_close(&pending);
  else if (result == IMAGE_READY)
    modules_commit(live, &pending);
  return result;
}
#endif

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
  return manifest < 0 || reload_modules(state, NULL, manifest) != IMAGE_FAILED;
#else
  (void)manifest;
  return 1;
#endif
}

static void trace_begin(GameTrace *trace, FILE *file, const char *source, int version, uint32_t seed) {
#ifdef TITAN_HOT
  const char *mode = "hot";
#elif defined(TITAN_DYNAMIC)
  const char *mode = "dynamic";
#else
  const char *mode = "static";
#endif
  trace->file = file;
  fprintf(file, "{\"trace\":%d,", version);
  if (seed)
    fprintf(file, "\"seed\":%" PRIu32 ",", seed);
  fprintf(file, "\"hz\":%d,\"source\":\"%s\",\"mode\":\"%s\"}\n", GAME_HZ, source, mode);
}

#ifdef TITAN_HOT
// Both diagnostics use live images, never the latest files on disk. A new
// image is pinned before its predecessor closes, so the two fds must differ.
static void observe_build(EngineState *state, int engine_fd, int accepted) {
  const struct { const char *name; int fd; } images[] = {
    {"engine", engine_fd}, {"game", state->modules.game_image.fd},
    {"physics", state->modules.physics_image.fd}, {"audio", state->modules.audio_image.fd},
  };
#ifndef NDEBUG
  if (state->window) {
    Profile *p = &state->profile;
    _Static_assert(sizeof(images)/sizeof(images[0]) == sizeof(p->generation)/sizeof(p->generation[0]),
                   "Update the profiler's module list");
    if (state->live_engine_fd >= 0) {
      p->reload_ms = profile_ms() - p->started_ms;
      p->attempts++;
      p->rejected = !accepted;
      p->failures += p->rejected;
    }
    for (size_t i = 0; i < sizeof(images)/sizeof(images[0]); i++) {
      if (!p->generation[i] || p->fd[i] != images[i].fd) {
        p->generation[i]++;
        p->fd[i] = images[i].fd;
      }
    }
  }
#endif
  if (accepted && state->window && state->live_engine_fd >= 0)
    window_refresh_title(state->window);
  state->live_engine_fd = engine_fd;
  FILE *out = state->trace.file;
  if (!out || !accepted)
    return;
  fprintf(out, "{\"tick\":%" PRIu64 ",\"build\":{", state->trace.tick);
  for (size_t i = 0; i < sizeof(images)/sizeof(images[0]); i++) {
    struct stat s = {0};
    fstat(images[i].fd, &s);
    struct timespec modified = image_mtime(&s);
    fprintf(out, "%s\"%s\":\"%ju:%ju:%jd.%09ld\"", i ? "," : "", images[i].name,
            (uintmax_t)s.st_dev, (uintmax_t)s.st_ino, (intmax_t)modified.tv_sec, modified.tv_nsec);
  }
  fputs("}}\n", out);
}
#endif

// replay.py decodes the trace. Run only its inputs, without SDL, wall time or
// polling for new publications halfway through the comparison.
static int replay(EngineState *state) {
  char line[64];
  while (fgets(line, sizeof(line), stdin)) {
    char *end = strchr(line, '\n');
    if (end)
      *end = '\0';
    GameTrace step = {state->trace.file, state->trace.tick + 1};
    if (!end || !game_replay_step(state->game, line, (float)(1.0 / GAME_HZ), &step)) {
      fprintf(stderr, "Invalid replay input at tick %" PRIu64 "\n", state->trace.tick);
      return ENGINE_ERROR;
    }
    state->trace.tick++;
  }
  return ferror(stdin) || ferror(stdout) || fflush(stdout) ? ENGINE_ERROR : ENGINE_EXIT;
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

static EngineState *start_engine(uint32_t seed, int engine_fd) {
  EngineState *state = calloc(1, sizeof(*state));
  if (!state)
    return NULL;
  state->header.version = ENGINE_STATE_VERSION;
  state->header.size = sizeof(*state);
#ifdef TITAN_HOT
  state->live_engine_fd = -1;
  state->registry_abi = TITAN_REGISTRY_ABI;
  if (!build_start(&state->manifest, engine_fd) ||
      !modules_open(&state->modules, state->manifest) || !modules_bind(&state->modules)) {
    shutdown_engine(state);
    return NULL;
  }
#else
  (void)engine_fd;
#endif
  const TitanAllocator allocator = {malloc, free};
  state->game = game_create(&allocator, seed);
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

int engine_run(void **root, int engine_fd, int *manifest, int argc, char **argv, const WindowHint *hint) {
  EngineState *state = *root;
  if (!state) {
    int play = argc >= 2 && !strcmp(argv[1], "--play");
    int simulate = argc >= 2 && !strcmp(argv[1], "--replay");
    const char *record = NULL;
    uint32_t seed = 0;
    int arg = play || simulate ? 2 : 1;
    while (arg + 1 < argc) {
      const char *option = argv[arg], *value = argv[arg+1];
      if (play && !record && !strcmp(option, "--record")) {
        record = value;
      } else if ((play || simulate) && !seed && !strcmp(option, "--seed")) {
        unsigned long long parsed = strtoull(value, NULL, 10);
        if (!parsed || parsed > UINT32_MAX || value[strspn(value, "0123456789")])
          break;
        seed = (uint32_t)parsed;
      } else {
        break;
      }
      arg += 2;
    }
    if (arg != argc) {
      fprintf(stderr, "Usage: %s [--play [--record FILE] [--seed 1..4294967295] | --replay [--seed N]]\n", argv[0]);
      return ENGINE_ERROR;
    }
    // Supply a fresh seed only for live play. Games interpret zero on replay.
    if (play && !seed) {
      struct timespec now = {0};
      clock_gettime(CLOCK_REALTIME, &now);
      seed = (uint32_t)now.tv_sec ^ (uint32_t)now.tv_nsec;
      if (!seed)
        seed = 1;
    }
    state = start_engine(seed, engine_fd);
    if (!state) {
      fprintf(stderr, "Engine startup failed.\n");
      return ENGINE_ERROR;
    }
    int version = 0;
    uint32_t trace_seed = 0;
    if (simulate || record) {
      version = game_trace_format(state->game, &trace_seed);
      if (version <= 0) {
        fprintf(stderr, "This game does not support recording or replay.\n");
        shutdown_engine(state);
        return ENGINE_ERROR;
      }
    }
    if (simulate) {
      trace_begin(&state->trace, stdout, "replay", version, trace_seed);
#ifdef TITAN_HOT
      observe_build(state, engine_fd, 1);
#endif
      int result = replay(state);
      shutdown_engine(state);
      return result;
    }
    if (play) {
      state->window = window_open(hint);
      if (!state->window) {
        shutdown_engine(state);
        return ENGINE_ERROR;
      }
    }
    if (record) {
      FILE *file = fopen(record, "wx");
      if (!file) {
        perror(record);
        shutdown_engine(state);
        return ENGINE_ERROR;
      }
      trace_begin(&state->trace, file, "observed", version, trace_seed);
    }
    *root = state;
    if (!state->window && isatty(STDIN_FILENO))
      fprintf(stderr, "Titan | Enter: tick%s | q: quit\n",
              engine_fd >= 0 ? " | auto reload on | r [engine|game|physics|audio]: retry" : "");
  }

  Profile *profile = NULL;
#ifndef NDEBUG
  profile = &state->profile;
#endif
#ifdef TITAN_HOT
  // On a rejected engine swap we resume with exactly the same pinned fd.
  observe_build(state, engine_fd, state->live_engine_fd != engine_fd);
#endif
  char command[64];
  int result = ENGINE_EXIT;
  for (;;) {
#ifdef TITAN_HOT
    if (build_poll(&state->manifest)) {
#ifndef NDEBUG
      if (state->window)
        profile->started_ms = profile_ms();
#endif
      if (!build_matches(state->manifest, "engine", engine_fd)) {
        *manifest = state->manifest;
        return ENGINE_RELOAD;
      }
      enum ImageResult update = reload_modules(state, NULL, state->manifest);
      if (update != IMAGE_UNCHANGED)
        observe_build(state, engine_fd, update == IMAGE_READY);
      if (update == IMAGE_FAILED)
        fprintf(stderr, "Reload rejected; continuing with the previous build.\n");
      else if (update == IMAGE_READY)
        fprintf(stderr, "Modules reloaded.\n");
    }
#endif
    if (state->window) {
      if (!window_frame(state->window, state->game, &state->trace, profile))
        break;
      FILE *file = state->trace.file;
      if (file && (ferror(file) || fflush(file))) {
        fprintf(stderr, "Recording failed.\n");
        result = ENGINE_ERROR;
        break;
      }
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
    enum ImageResult reload = reload_modules(state, target, -1);
    if (reload == IMAGE_FAILED)
      fprintf(stderr, "Reload rejected: %s.\n", target);
    else
      fprintf(stderr, "%s %s.\n", target, reload == IMAGE_READY ? "reloaded" : "unchanged");
#endif
  }

  if (state->trace.file && fclose(state->trace.file)) {
    perror("Recording");
    result = ENGINE_ERROR;
  }
  shutdown_engine(state);
  *root = NULL;
  return result;
}
