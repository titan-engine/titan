#ifndef TITAN_IMAGE_H
#define TITAN_IMAGE_H

#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

// Hot builds only. The bootstrap and the engine compile their own copies.
typedef struct {
  int fd;
  void *handle;
} Image;

enum ImageResult { IMAGE_FAILED, IMAGE_UNCHANGED, IMAGE_READY };

// Passed between the bootstrap, candidate and live engine. No image-owned
// pointers: the candidate may already be unloaded when the error is displayed.
enum ReloadReason {
  RELOAD_OK, RELOAD_OPEN, RELOAD_STAT, RELOAD_STALE, RELOAD_LOAD, RELOAD_QUERY,
  RELOAD_API, RELOAD_STATE, RELOAD_IMPORTS, RELOAD_REGISTRY,
};

typedef struct {
  char module[16];
  enum ReloadReason reason;
} ReloadError;

struct EngineReload {
  int manifest;
  ReloadError error;
};

void reload_error(ReloadError *error, const char *name, enum ReloadReason reason);

// Pin the startup publication and check the already loaded engine against it.
// Only a missing marker permits a manual launch (*manifest = -1).
int build_start(int *manifest, int engine_fd);
// Observe each published manifest once, even when a build is rejected.
int build_poll(int *manifest);
int build_matches(int manifest, const char *name, int fd);
struct timespec image_mtime(const struct stat *info);

// A ready candidate belongs to the caller until either closed or committed.
// A negative manifest selects a manual load without a publication check.
enum ImageResult image_open(Image *next, const Image *live, const char *name,
                            uint64_t abi, size_t size, void *table, int manifest, ReloadError *error);
void image_commit(Image *live, Image next);
void image_close(Image *image);

#endif
