#define _POSIX_C_SOURCE 200809L
#include "image.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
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

static int open_sibling(const char *file_name) {
  char path[PATH_MAX];
  ssize_t len = readlink("/proc/self/exe", path, sizeof(path));
  if (len < 0 || len == sizeof(path)) {
    fprintf(stderr, "Cannot locate the Titan executable.\n");
    return -1;
  }
  path[len] = '\0';
  char *file = strrchr(path, '/') + 1;
  size_t space = sizeof(path) - (file - path);
  if ((size_t)snprintf(file, space, "%s", file_name) >= space) {
    fprintf(stderr, "Path too long: %s\n", file_name);
    return -1;
  }
  return open(path, O_RDONLY | O_CLOEXEC);
}

static int same_file(int first, int second) {
  struct stat a, b;
  if (fstat(first, &a) || fstat(second, &b))
    return -1;
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

int build_poll(int *manifest) {
  int fd = open_sibling("titan.ready");
  if (fd < 0)
    return 0;
  if (*manifest >= 0) {
    if (same_file(*manifest, fd) != 0) {
      close(fd);
      return 0;
    }
    close(*manifest);
  }
  // Pin the marker even on rejection. A later rename cannot reuse its inode.
  *manifest = fd;
  return 1;
}

int build_matches(int manifest, const char *name, int fd) {
  struct stat info;
  if (fstat(fd, &info))
    return 0;
  int copy = dup(manifest);
  if (copy < 0)
    return 0;
  FILE *file = fdopen(copy, "r");
  if (!file) {
    close(copy);
    return 0;
  }
  rewind(file);
  // Match a complete record from misc/publish.py, not just the file name.
  uint64_t mtime = (uint64_t)info.st_mtim.tv_sec * 1000000000 + info.st_mtim.tv_nsec;
  char expected[512], line[512];
  snprintf(expected, sizeof(expected), "libtitan_%s.so %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
           name, (uint64_t)info.st_dev, (uint64_t)info.st_ino, mtime);
  int matches = 0;
  while (fgets(line, sizeof(line), file)) {
    if (!strcmp(line, expected)) {
      matches = 1;
      break;
    }
  }
  fclose(file);
  return matches;
}

static int check_publication(int manifest, const char *name, int fd) {
  if (manifest < 0 || build_matches(manifest, name, fd))
    return 1;
  fprintf(stderr, "%s: not from the published build.\n", name);
  return 0;
}

int build_start(int *manifest, int engine_fd) {
  *manifest = open_sibling("titan.ready");
  if (*manifest < 0 && errno != ENOENT) {
    perror("titan.ready");
    return 0;
  }
  return check_publication(*manifest, "engine", engine_fd);
}

enum ImageResult image_open(Image *next, const Image *live, const char *name,
                            uint64_t abi, size_t size, void *table, int manifest) {
  // Pin the exact inode before checking it. A later link may already have
  // replaced a sibling, even if the next build hasn't published a marker.
  char filename[PATH_MAX];
  snprintf(filename, sizeof(filename), "libtitan_%s.so", name);
  int fd = open_sibling(filename);
  if (fd < 0) {
    perror(filename);
    return IMAGE_FAILED;
  }
  if (!check_publication(manifest, name, fd)) {
    close(fd);
    return IMAGE_FAILED;
  }
  if (live->handle) {
    // Don't let dlopen cache a second path as an alias of the live image.
    int same = same_file(live->fd, fd);
    if (same != 0) {
      close(fd);
      return same > 0 ? IMAGE_UNCHANGED : IMAGE_FAILED;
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
