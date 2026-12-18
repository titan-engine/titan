#define _POSIX_C_SOURCE 200809L
#include "image.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void image_close(Image *image) {
  if (image->handle) {
    dlclose(image->handle);
    close(image->fd);
    *image = (Image){0};
  }
}

void image_commit(Image *live, Image next) {
  Image old = *live;
  *live = next;
  image_close(&old);
}

static int open_library(const char *name) {
  char path[PATH_MAX];
  ssize_t len = readlink("/proc/self/exe", path, sizeof(path));
  if (len < 0 || len == sizeof(path)) {
    fprintf(stderr, "Cannot locate the Titan executable.\n");
    return -1;
  }
  path[len] = '\0';
  char *file = strrchr(path, '/') + 1;
  size_t space = sizeof(path) - (file - path);
  if ((size_t)snprintf(file, space, "libtitan_%s.so", name) >= space) {
    fprintf(stderr, "Module path too long: %s\n", name);
    return -1;
  }
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    perror(path);
  return fd;
}

enum ImageResult image_open(Image *next, const Image *live, const char *name,
                            uint64_t abi, size_t size, void *table) {
  // Ninja publishes by rename. Pin the exact inode before checking it.
  int fd = open_library(name);
  if (fd < 0)
    return IMAGE_FAILED;
  if (live->handle) {
    // Don't let dlopen cache a second path as an alias of the live image.
    struct stat a, b;
    if (fstat(live->fd, &a) || fstat(fd, &b)) {
      perror("module stat");
      close(fd);
      return IMAGE_FAILED;
    }
    if (a.st_dev == b.st_dev && a.st_ino == b.st_ino) {
      close(fd);
      return IMAGE_UNCHANGED;
    }
  }

  char generation[64];
  snprintf(generation, sizeof(generation), "/proc/self/fd/%d", fd);
  void *handle = dlopen(generation, RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    fprintf(stderr, "%s load failed: %s\n", name, dlerror());
    close(fd);
    return IMAGE_FAILED;
  }
  *next = (Image){fd, handle};
  typedef int (*Query)(uint64_t, size_t, void *);
  char symbol[PATH_MAX];
  snprintf(symbol, sizeof(symbol), "titan_%s_get_api", name);
  Query query = (Query)dlsym(handle, symbol);
  if (query && query(abi, size, table))
    return IMAGE_READY;
  fprintf(stderr, "%s: %s\n", name, query ? "incompatible API" : dlerror());
  image_close(next);
  return IMAGE_FAILED;
}
