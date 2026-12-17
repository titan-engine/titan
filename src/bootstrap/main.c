#define _POSIX_C_SOURCE 200809L
#include "src/engine/engine.h"

#ifndef TITAN_HOT

int main(void) {
  void *root = 0;
  return engine_run(&root, 0);
}

#else

#include "engine_api.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define ENGINE_FILE "libtitan_engine.so"

typedef struct {
  int fd;
  void *handle;
  titan_engine_api api;
} Image;

static void unload(Image *image) {
  if (image->handle)
    dlclose(image->handle);
  close(image->fd);
}

static int validate(Image *image, const void *root) {
  titan_engine_query query = (titan_engine_query)dlsym(image->handle, "titan_engine_get_api");
  if (!query) {
    fprintf(stderr, "Missing engine entry: %s\n", dlerror());
    return 0;
  }
  if (!query(TITAN_ENGINE_ABI, sizeof(image->api), &image->api) ||
      !image->api.fn_engine_run || !image->api.fn_engine_can_resume) {
    fprintf(stderr, "Incompatible engine API.\n");
    return 0;
  }
  if (root && !image->api.fn_engine_can_resume(root)) {
    fprintf(stderr, "Incompatible engine state.\n");
    return 0;
  }
  return 1;
}

static int load(Image *live, const char *path, const void *root) {
  // Ninja publishes by rename. Pin the exact inode before checking it.
  Image next = {.fd = open(path, O_RDONLY | O_CLOEXEC)};
  if (next.fd < 0) {
    perror(path);
    return 0;
  }
  if (live->handle) {
    // dlopen can remember a second pathname for the same inode. Don't let
    // it cache the next descriptor's path as an alias of the live image.
    struct stat a, b;
    if (fstat(live->fd, &a) || fstat(next.fd, &b)) {
      perror("engine stat");
      close(next.fd);
      return 0;
    }
    if (a.st_dev == b.st_dev && a.st_ino == b.st_ino) {
      close(next.fd);
      fprintf(stderr, "Engine unchanged.\n");
      return 1;
    }
  }

  // Keep the descriptor open until dlclose, so live and candidate paths differ.
  char generation[64];
  snprintf(generation, sizeof(generation), "/proc/self/fd/%d", next.fd);
  next.handle = dlopen(generation, RTLD_NOW | RTLD_LOCAL);
  if (!next.handle) {
    fprintf(stderr, "Engine load failed: %s\n", dlerror());
    close(next.fd);
    return 0;
  }
  if (!validate(&next, root)) {
    unload(&next);
    return 0;
  }

  Image old = *live;
  *live = next;
  if (old.handle) {
    unload(&old);
    fprintf(stderr, "Engine reloaded.\n");
  }
  return 1;
}

int main(void) {
  char path[PATH_MAX + sizeof(ENGINE_FILE)];
  ssize_t len = readlink("/proc/self/exe", path, PATH_MAX);
  if (len < 0 || len == PATH_MAX) {
    fprintf(stderr, "Cannot locate the Titan executable.\n");
    return ENGINE_ERROR;
  }
  path[len] = '\0';
  strcpy(strrchr(path, '/') + 1, ENGINE_FILE);

  void *root = NULL;
  Image live = {0};
  if (!load(&live, path, root))
    return ENGINE_ERROR;

  // Bind once: replacing the image updates the slot at the same address.
  titan_engine_bind(&live.api);
  int result;
  while ((result = engine_run(&root, 1)) == ENGINE_RELOAD) {
    if (!load(&live, path, root))
      fprintf(stderr, "Reload rejected; continuing with the previous engine.\n");
  }
  unload(&live);
  return result;
}

#endif
