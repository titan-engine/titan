#include "src/engine/engine.h"

#ifndef TITAN_HOT

int main(void) {
  void *root = 0;
  return engine_run(&root, 0);
}

#else

#include "engine_api.h"
#include "src/hot/image.h"
#include <stdio.h>

static int load(Image *live, titan_engine_api *slot, const void *root) {
  Image next;
  titan_engine_api api = {0};
  enum ImageResult result = image_open(&next, live, "engine", TITAN_ENGINE_ABI,
                                       sizeof(api), &api);
  if (result == IMAGE_FAILED)
    return 0;
  if (result == IMAGE_UNCHANGED) {
    fprintf(stderr, "Engine unchanged.\n");
    return 1;
  }
  if (!titan_engine_valid(&api) || (root && !api.fn_engine_can_resume(root))) {
    fprintf(stderr, "Incompatible engine state.\n");
    image_close(&next);
    return 0;
  }
  *slot = api;
  image_commit(live, next);
  if (root)
    fprintf(stderr, "Engine reloaded.\n");
  return 1;
}

int main(void) {
  void *root = NULL;
  Image live = {0};
  titan_engine_api slot;
  if (!load(&live, &slot, root))
    return ENGINE_ERROR;

  if (!titan_engine_bind(TITAN_ENGINE_ABI, &slot)) {
    image_close(&live);
    return ENGINE_ERROR;
  }
  int result;
  while ((result = engine_run(&root, 1)) == ENGINE_RELOAD) {
    if (!load(&live, &slot, root))
      fprintf(stderr, "Reload rejected; continuing with the previous engine.\n");
  }
  image_close(&live);
  return result;
}

#endif
