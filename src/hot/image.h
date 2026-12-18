#ifndef TITAN_IMAGE_H
#define TITAN_IMAGE_H

#include <stddef.h>
#include <stdint.h>

// Hot builds only. The bootstrap and the engine compile their own copies.
typedef struct {
  int fd;
  void *handle;
} Image;

enum ImageResult { IMAGE_FAILED, IMAGE_UNCHANGED, IMAGE_READY };

// A ready candidate belongs to the caller until either closed or committed.
enum ImageResult image_open(Image *next, const Image *live, const char *name,
                            uint64_t abi, size_t size, void *table);
void image_commit(Image *live, Image next);
void image_close(Image *image);

#endif
