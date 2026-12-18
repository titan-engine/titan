#define _DEFAULT_SOURCE
#include "memory.h"

#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

static size_t whole_pages(size_t size, size_t page) {
  return (size + (page - 1)) & ~(page - 1);
}

int vm_reserve(VirtualMemory *memory, size_t size) {
  long page = sysconf(_SC_PAGESIZE);
  if (memory->base || !size || page <= 0 || size > SIZE_MAX - (page - 1))
    return 0;
  size_t reserved = whole_pages(size, page);
  void *base = mmap(NULL, reserved, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (base == MAP_FAILED)
    return 0;
  if (!base) {
    munmap(base, reserved);
    return 0;
  }
  *memory = (VirtualMemory){base, reserved, 0, page};
  return 1;
}

int vm_commit(VirtualMemory *memory, size_t size) {
  if (!memory->base || size > memory->reserved)
    return 0;
  if (size <= memory->committed)
    return 1;
  size_t end = whole_pages(size, memory->page_size);
  if (mprotect(memory->base + memory->committed, end - memory->committed, PROT_READ | PROT_WRITE))
    return 0;
  memory->committed = end;
  return 1;
}

int vm_release(VirtualMemory *memory) {
  if (memory->base && munmap(memory->base, memory->reserved))
    return 0;
  *memory = (VirtualMemory){0};
  return 1;
}

int arena_init(Arena *arena, size_t capacity) {
  if (!vm_reserve(&arena->memory, capacity))
    return 0;
  arena->capacity = capacity;
  return 1;
}

int arena_release(Arena *arena) {
  if (!vm_release(&arena->memory))
    return 0;
  arena->used = arena->capacity = 0;
  return 1;
}

void *arena_alloc(Arena *arena, size_t count, size_t size, size_t alignment) {
  if (!count || !size || !alignment || (alignment & (alignment - 1)))
    return NULL;
  size_t available = arena->capacity - arena->used;
  if (count > available / size)
    return NULL;
  // Align the address, not just the offset: alignment may exceed a page.
  unsigned char *next = arena->memory.base + arena->used;
  size_t padding = -(uintptr_t)next & (alignment - 1);
  size_t bytes = count * size;
  if (padding > available - bytes)
    return NULL;
  size_t end = arena->used + padding + bytes;
  if (!vm_commit(&arena->memory, end))
    return NULL;
  arena->used = end;
  return next + padding;
}

ArenaMark arena_mark(Arena *arena) {
  return (ArenaMark){arena, arena->used};
}

int arena_rewind(Arena *arena, ArenaMark mark) {
  if (mark.arena != arena || mark.used > arena->used)
    return 0;
  arena->used = mark.used;
  return 1;
}

void arena_reset(Arena *arena) {
  arena->used = 0;
}
