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
                            uint64_t abi, size_t size, void *table, int manifest);
void image_commit(Image *live, Image next);
void image_close(Image *image);

#endif
