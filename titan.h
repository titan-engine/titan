#ifndef TITAN_H
#define TITAN_H

#include <stddef.h>

// Borrowed for one call. Use the same allocation domain for create/destroy;
// never retain callbacks into a reloadable image in an instance.
typedef struct {
  void *(*allocate)(size_t size);
  void (*release)(void *ptr);
} TitanAllocator;

// Marks a public function for the hot-build binding generator.
#define TITAN_API

#endif
