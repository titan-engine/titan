#include "src/memory.h"

#include <stdint.h>
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "memory:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

int main(void) {
#ifdef _WIN32
  SYSTEM_INFO info;
  GetSystemInfo(&info);
  long page_size = info.dwPageSize;
#else
  long page_size = sysconf(_SC_PAGESIZE);
#endif
  CHECK(page_size > 0);
  size_t page = page_size;
  VirtualMemory vm = {0};
  CHECK(!vm_reserve(&vm, 0) && !vm_reserve(&vm, SIZE_MAX));
  CHECK(vm_reserve(&vm, 2 * page + 1));
  CHECK(vm.base && (uintptr_t)vm.base % page == 0);
  CHECK(vm.page_size == page && vm.reserved == 3 * page && !vm.committed);
  CHECK(!vm_reserve(&vm, page));
  CHECK(vm_commit(&vm, 0) && !vm.committed);
  CHECK(vm_commit(&vm, 1) && vm.committed == page);
  vm.base[page - 1] = 42;
  CHECK(vm_commit(&vm, page) && vm.committed == page);
  CHECK(vm_commit(&vm, page + 1) && vm.committed == 2 * page);
  vm.base[page] = 7;
  CHECK(vm_commit(&vm, 1) && vm.committed == 2 * page);
  CHECK(!vm_commit(&vm, vm.reserved + 1) && !vm_commit(&vm, SIZE_MAX));
  CHECK(vm.committed == 2 * page && vm.base[page - 1] == 42 && vm.base[page] == 7);
  CHECK(vm_commit(&vm, vm.reserved) && vm.committed == vm.reserved);
  CHECK(vm_release(&vm) && !vm.base && !vm.reserved && !vm.committed);
  CHECK(!vm_commit(&vm, 1) && vm_release(&vm));

  Arena a = {0}, b = {0};
  CHECK(!arena_init(&a, SIZE_MAX) && arena_init(&a, 3 * page));
  CHECK(!a.used && !a.memory.committed && !arena_init(&a, page));
  unsigned char *first = arena_alloc(&a, 1, 1, 1);
  CHECK(first && a.used == 1 && a.memory.committed == page);
  *first = 19;
  ArenaMark outer = arena_mark(&a);
  uint32_t *values = arena_alloc(&a, 3, sizeof(*values), _Alignof(uint32_t));
  CHECK(values && (uintptr_t)values % _Alignof(uint32_t) == 0);
  values[2] = 123;
  ArenaMark inner = arena_mark(&a);
  unsigned char *block = arena_alloc(&a, page, 1, 2 * page);
  CHECK(block && (uintptr_t)block % (2 * page) == 0);
  block[page - 1] = 77;
  size_t committed = a.memory.committed;
  CHECK(committed == a.used && committed >= 2 * page);
  CHECK(arena_rewind(&a, inner) && values[2] == 123);
  CHECK(arena_alloc(&a, page, 1, 2 * page) == block);
  CHECK(arena_rewind(&a, outer) && !arena_rewind(&a, inner));
  CHECK(a.used == 1 && *first == 19 && a.memory.committed == committed);

  CHECK(arena_init(&b, 17));
  CHECK(arena_alloc(&b, 1, 1, 1));
  CHECK(!arena_rewind(&a, arena_mark(&b)));
  CHECK(!arena_alloc(&b, 0, 1, 1) && !arena_alloc(&b, 1, 0, 1));
  CHECK(!arena_alloc(&b, 1, 1, 0) && !arena_alloc(&b, 1, 1, 3));
  CHECK(!arena_alloc(&b, SIZE_MAX / 2 + 1, 2, 1));
  CHECK(!arena_alloc(&b, 1, SIZE_MAX, 1));
  CHECK(!arena_alloc(&b, 1, 16, 2)); // Fits only without padding.
  CHECK(b.used == 1 && arena_alloc(&b, 1, 16, 1));
  CHECK(b.used == 17 && !arena_alloc(&b, 1, 1, 1));
  CHECK(arena_release(&b) && !b.used && !b.capacity && !b.memory.base);
  CHECK(!arena_alloc(&b, 1, 1, 1) && *first == 19);
  arena_reset(&a);
  CHECK(!a.used && a.memory.committed == committed);
  CHECK(arena_alloc(&a, 1, a.capacity, 1) == first);
  CHECK(arena_release(&a) && arena_release(&a));
  return 0;
}
