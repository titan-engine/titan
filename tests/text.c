// Offscreen only, not part of headless ninja check. Link the same test to each game.
#include "src/engine/text.h"
#include "src/game/game.h"
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_timer.h>
#include <SDL2/SDL_video.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 1280, HEIGHT = 800 };
static unsigned char reference[WIDTH * HEIGHT * 4], pixels[sizeof(reference)];

static void check(int ok, const char *what) {
  if (!ok) {
    fprintf(stderr, "%s: %s\n", game_title(), what);
    exit(1);
  }
}

static void compare(Game *game, TextBatch batch, int w, int h) {
  game_draw(game, w, h, NULL, NULL);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, reference);
  memset(batch.vertices, 0, batch.capacity * sizeof(Vec2));
  game_draw(game, w, h, NULL, &batch);
  check(batch.vertices[0].x || batch.vertices[0].y, "HUD did not use the buffer");
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  GLint program, buffer, enabled;
  glGetIntegerv(GL_CURRENT_PROGRAM, &program);
  glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
  PFNGLGETVERTEXATTRIBIVPROC get = SDL_GL_GetProcAddress("glGetVertexAttribiv");
  check(get != NULL, "missing glGetVertexAttribiv");
  get(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
  check(!program && !buffer && !enabled, "leaked GL state");
  check(glGetError() == GL_NO_ERROR, "GL error");
  check(!memcmp(reference, pixels, w * h * 4), "immediate and buffered frames differ");
  printf("%s: %dx%d RGBA equal\n", game_title(), w, h);
}

static void measure(Game *game, const TextBatch *batch) {
  enum { FRAMES = 100 };
  for (int i = 0; i < 10; i++)
    game_draw(game, WIDTH, HEIGHT, NULL, batch);
  glFinish();
  Uint64 start = SDL_GetPerformanceCounter();
  for (int i = 0; i < FRAMES; i++)
    game_draw(game, WIDTH, HEIGHT, NULL, batch);
  glFinish();
  double seconds = (double)(SDL_GetPerformanceCounter() - start) / SDL_GetPerformanceFrequency();
  printf("%s: %s %.3f ms/frame\n", game_title(), batch ? "buffered" : "immediate", seconds * 1000 / FRAMES);
}

int main(int argc, char **argv) {
  if (SDL_VideoInit(NULL) < 0)
    check(0, SDL_GetError());
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_Window *window = SDL_CreateWindow("text", 0, 0, WIDTH, HEIGHT, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  check(window != NULL, SDL_GetError());
  SDL_GLContext context = SDL_GL_CreateContext(window);
  check(context != NULL, SDL_GetError());
  // SDL2-compat may query GL_MAJOR_VERSION on pre-3.0 contexts.
  GLenum startup = glGetError();
  check(startup == GL_NO_ERROR || startup == GL_INVALID_ENUM, "unexpected SDL startup GL error");
  const TitanAllocator allocator = {malloc, free};
  Game *game = game_create(&allocator, 42);
  TextBuffer *buffer = text_buffer_create();
  check(game && buffer, "could not initialize game and buffered text");
  TextBatch batch = text_batch(buffer);
  compare(game, batch, WIDTH, HEIGHT);
  TextBatch small = batch;
  small.capacity = 6 * 17; // Force submits inside words and glyphs.
  compare(game, small, 961, 541);
  if (argc == 2 && !strcmp(argv[1], "--bench")) {
    printf("%s / %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    for (int i = 0; i < 6; i++) {
      measure(game, i % 2 ? &batch : NULL);
      measure(game, i % 2 ? NULL : &batch);
    }
  }
  game_destroy(game, &allocator);
  text_buffer_destroy(buffer);
  check(glGetError() == GL_NO_ERROR, "GL error at shutdown");
  SDL_GL_DeleteContext(context);
  SDL_DestroyWindow(window);
  SDL_VideoQuit();
  return 0;
}
