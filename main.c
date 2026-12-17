#ifdef TITAN_HOT
#include <dlfcn.h>
#include <stdio.h>
#else
#include "hello.h"
#endif

// Build smoke test: load one generation, without implementing reload yet.
int main(void) {
#ifdef TITAN_HOT
  void *module = dlopen("libtitan_hello.so", RTLD_NOW | RTLD_LOCAL);
  if (!module) {
    fprintf(stderr, "%s\n", dlerror());
    return 1;
  }
  void (*hello)(void) = (void (*)(void))dlsym(module, "titan_hello");
  if (!hello) {
    fprintf(stderr, "%s\n", dlerror());
    dlclose(module);
    return 1;
  }
  hello();
  dlclose(module);
#else
  titan_hello();
#endif
  return 0;
}
