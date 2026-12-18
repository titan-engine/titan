#ifndef TITAN_MEMORY_H
#define TITAN_MEMORY_H

#include <stddef.h>

// Zero-initialize each owner, never copy it while live, and release it explicitly.
// Sizes are bytes. Reserve rounds up to whole pages, initially inaccessible.
typedef struct {
  unsigned char *base;
  size_t reserved, committed, page_size;
} VirtualMemory;

int vm_reserve(VirtualMemory *memory, size_t size);
// Make at least the first `size` bytes writable, growing only by whole pages.
// Linux can still defer physical allocation until first touch.
int vm_commit(VirtualMemory *memory, size_t size);
int vm_release(VirtualMemory *memory);

typedef struct {
  VirtualMemory memory;
  size_t capacity, used;
} Arena;

typedef struct {
  Arena *arena;
  size_t used;
} ArenaMark;

// Capacity is exact, excluding any page rounding at the end of the mapping.
int arena_init(Arena *arena, size_t capacity);
int arena_release(Arena *arena);
// Allocate count * size uninitialized bytes. Both must be positive, alignment
// a power of two. Returns NULL without advancing the arena on failure.
void *arena_alloc(Arena *arena, size_t count, size_t size, size_t alignment);

// Rewind and reset retain committed pages. Discard pointers and marks in the
// reclaimed range; use marks only within the same arena lifetime, innermost first.
ArenaMark arena_mark(Arena *arena);
int arena_rewind(Arena *arena, ArenaMark mark);
void arena_reset(Arena *arena);

#endif
