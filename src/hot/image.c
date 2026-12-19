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

#ifdef __APPLE__
#include <copyfile.h>
#include <mach-o/dyld.h>
#include <stdlib.h>
#define LIBRARY "libtitan_%s.dylib"
#else
#define LIBRARY "libtitan_%s.so"
#endif

struct timespec image_mtime(const struct stat *info) {
#ifdef __APPLE__
  return info->st_mtimespec;
#else
  return info->st_mtim;
#endif
}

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
#ifdef __APPLE__
  char executable[PATH_MAX];
  uint32_t size = sizeof(executable);
  if (_NSGetExecutablePath(executable, &size) || !realpath(executable, path)) {
    fprintf(stderr, "Cannot locate the Titan executable.\n");
    return -1;
  }
#else
  ssize_t len = readlink("/proc/self/exe", path, sizeof(path));
  if (len < 0 || len == sizeof(path)) {
    fprintf(stderr, "Cannot locate the Titan executable.\n");
    return -1;
  }
  path[len] = '\0';
#endif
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
  struct timespec modified = image_mtime(&info);
  uint64_t mtime = (uint64_t)modified.tv_sec * 1000000000 + modified.tv_nsec;
  char expected[512], line[512];
  snprintf(expected, sizeof(expected), LIBRARY " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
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

static void *load_generation(const char *name, int fd) {
#ifdef __APPLE__
  // dyld caches paths. Give each load its own inode and path, copying the
  // signed bytes from the pinned fd, never by reopening the published name.
  char generation[PATH_MAX];
  size_t len = confstr(_CS_DARWIN_USER_TEMP_DIR, generation, sizeof(generation));
  if (!len || len + sizeof("/titan.XXXXXX") > sizeof(generation)) {
    fprintf(stderr, "%s: cannot locate user temporary directory.\n", name);
    return NULL;
  }
  strcat(generation, "/titan.XXXXXX");
  int copy = mkstemp(generation);
  if (copy < 0) {
    perror("mkstemp");
    return NULL;
  }
  int result = fcopyfile(fd, copy, NULL, COPYFILE_DATA);
  if (result)
    perror("fcopyfile");
  if (close(copy) || result) {
    unlink(generation);
    return NULL;
  }
#else
  char generation[64];
  snprintf(generation, sizeof(generation), "/proc/self/fd/%d", fd);
#endif
  void *handle = dlopen(generation, RTLD_NOW | RTLD_LOCAL);
  if (!handle)
    fprintf(stderr, "%s load failed: %s\n", name, dlerror());
#ifdef __APPLE__
  unlink(generation);
#endif
  return handle;
}

void reload_error(ReloadError *error, const char *name, enum ReloadReason reason) {
  if (error) {
    snprintf(error->module, sizeof(error->module), "%s", name);
    error->reason = reason;
  }
}

enum ImageResult image_open(Image *next, const Image *live, const char *name,
                            uint64_t abi, size_t size, void *table, int manifest, ReloadError *error) {
  // Pin the exact inode before checking it. A later link may already have
  // replaced a sibling, even if the next build hasn't published a marker.
  char filename[PATH_MAX];
  snprintf(filename, sizeof(filename), LIBRARY, name);
  int fd = open_sibling(filename);
  if (fd < 0) {
    perror(filename);
    reload_error(error, name, RELOAD_OPEN);
    return IMAGE_FAILED;
  }
  if (!check_publication(manifest, name, fd)) {
    reload_error(error, name, RELOAD_STALE);
    close(fd);
    return IMAGE_FAILED;
  }
  if (live->handle) {
    // Don't let dlopen cache a second path as an alias of the live image.
    int same = same_file(live->fd, fd);
    if (same != 0) {
      if (same < 0)
        reload_error(error, name, RELOAD_STAT);
      close(fd);
      return same > 0 ? IMAGE_UNCHANGED : IMAGE_FAILED;
    }
  }

  void *handle = load_generation(name, fd);
  if (!handle) {
    reload_error(error, name, RELOAD_LOAD);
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
  reload_error(error, name, query ? RELOAD_API : RELOAD_QUERY);
  image_close(next);
  return IMAGE_FAILED;
}
