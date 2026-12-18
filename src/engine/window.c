#include "window.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>

struct Window {
  SDL_Window *handle;
  SDL_GLContext context;
  Uint64 last;
  double accumulator;
  GameInput input;
};

void window_close(Window *window) {
  if (window->context)
    SDL_GL_DeleteContext(window->context);
  if (window->handle)
    SDL_DestroyWindow(window->handle);
  SDL_Quit();
  free(window);
}

Window *window_open(void) {
  Window *window = calloc(1, sizeof(*window));
  if (!window)
    return NULL;
  if (SDL_Init(SDL_INIT_VIDEO) < 0)
    goto fail;
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  window->handle = SDL_CreateWindow("Titan / Drift Salvage", SDL_WINDOWPOS_CENTERED,
                                    SDL_WINDOWPOS_CENTERED, 1280, 800,
                                    SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!window->handle)
    goto fail;
  window->context = SDL_GL_CreateContext(window->handle);
  if (!window->context)
    goto fail;
  SDL_GL_SetSwapInterval(1);
  window->last = SDL_GetPerformanceCounter();
  return window;
fail:
  fprintf(stderr, "Window startup failed: %s\n", SDL_GetError());
  window_close(window);
  return NULL;
}

int window_frame(Window *window, Game *game, GameTrace *trace) {
  GameInput *input = &window->input;
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_QUIT)
      return 0;
    if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
      input->focus_lost = 1;
    if (event.type == SDL_KEYDOWN && !event.key.repeat) {
      switch (event.key.keysym.sym) {
      case SDLK_q: return 0;
      case SDLK_ESCAPE: case SDLK_p: input->pause = 1; break;
      case SDLK_r: input->restart = 1; break;
      case SDLK_SPACE: input->fire = 1; break;
      }
    }
  }
  const Uint8 *keys = SDL_GetKeyboardState(NULL);
  input->turn = (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]) -
                (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]);
  input->thrust = keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP];
  input->brake = keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN];
  input->fire |= keys[SDL_SCANCODE_SPACE];

  // Bound catch-up after a debugger stop or a slow reload. Edge-triggered
  // input stays pending until the first simulation step that consumes it.
  const double step = 1.0 / GAME_HZ;
  Uint64 now = SDL_GetPerformanceCounter();
  double elapsed = (double)(now - window->last) / SDL_GetPerformanceFrequency();
  window->last = now;
  window->accumulator += elapsed < 0.1 ? elapsed : 0.1;
  while (window->accumulator >= step) {
    game_update(game, input, (float)step, trace);
    input->restart = input->pause = input->focus_lost = 0;
    input->fire = keys[SDL_SCANCODE_SPACE];
    window->accumulator -= step;
  }
  int w, h;
  SDL_GL_GetDrawableSize(window->handle, &w, &h);
  if (w > 0 && h > 0) {
    game_draw(game, w, h);
    SDL_GL_SwapWindow(window->handle);
  }
  if (SDL_GetWindowFlags(window->handle) & SDL_WINDOW_MINIMIZED)
    SDL_Delay(50);
  else if (SDL_GL_GetSwapInterval() == 0)
    SDL_Delay(5);
  return 1;
}
