#include "src/engine/engine.h"

#ifdef TITAN_WAYLAND
extern const WindowHint game_hint;
#else
static const WindowHint game_hint = {0};
#endif

#ifndef TITAN_HOT

int main(int argc, char **argv) {
  void *root = 0;
  return engine_run(&root, -1, 0, argc, argv, &game_hint);
}

#else

#include "engine_api.h"
#include "src/hot/image.h"
#include <stdio.h>

static int load(Image *live, titan_engine_api *slot, void *root, int manifest) {
  Image next;
  titan_engine_api api = {0};
  enum ImageResult result = image_open(&next, live, "engine", TITAN_ENGINE_ABI,
                                       sizeof(api), &api, manifest);
  if (result == IMAGE_FAILED)
    return 0;
  if (result == IMAGE_UNCHANGED) {
    fprintf(stderr, "Engine unchanged.\n");
    return 1;
  }
  // Once resume accepts the build, all fallible work is complete.
  if (!titan_engine_valid(&api) || (root && !api.fn_engine_resume(root, manifest))) {
    image_close(&next);
    return 0;
  }
  *slot = api;
  image_commit(live, next);
  if (root)
    fprintf(stderr, "Engine reloaded.\n");
  return 1;
}

int main(int argc, char **argv) {
  void *root = NULL;
  Image live = {0};
  titan_engine_api slot;
  if (!load(&live, &slot, root, -1))
    return ENGINE_ERROR;

  if (!titan_engine_bind(TITAN_ENGINE_ABI, &slot)) {
    image_close(&live);
    return ENGINE_ERROR;
  }
  int result, manifest;
  while ((result = engine_run(&root, live.fd, &manifest, argc, argv, &game_hint)) == ENGINE_RELOAD) {
    if (!load(&live, &slot, root, manifest))
      fprintf(stderr, "Reload rejected; continuing with the previous engine.\n");
  }
  image_close(&live);
  return result;
}

#endif
