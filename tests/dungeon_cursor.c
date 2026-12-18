// Preload only in the private Dungeon process started by misc/check_window.py.
#define _GNU_SOURCE
#include <GL/gl.h>
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

static int frame;

// Move the pointer while W is held, on a frame without a simulation step.
Uint64 SDL_GetPerformanceCounter(void) {
  return (frame == 2 ? 1 : frame) * SDL_GetPerformanceFrequency() / 60;
}

SDL_Window *SDL_GetMouseFocus(void) {
  return frame == 5 ? NULL : SDL_GL_GetCurrentWindow();
}

Uint32 SDL_GetMouseState(int *x, int *y) {
  if (x) *x = frame < 2 ? 315 : 905;
  if (y) *y = 270;
  return 0;
}

void SDL_GL_SwapWindow(SDL_Window *window) {
  int x, y, w, h, dw, dh;
  SDL_GetMouseState(&x, &y);
  SDL_GetWindowSize(window, &w, &h);
  SDL_GL_GetDrawableSize(window, &dw, &dh);
  // Check for the cyan ring around the current pointer, not the player.
  unsigned char pixels[48*48*4];
  glReadPixels(x*dw/w - 24, dh - y*dh/h - 24, 48, 48, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  int cyan = 0;
  for (size_t i = 0; i < sizeof(pixels); i += 4)
    cyan += pixels[i] < 120 && pixels[i+1] > 225 && pixels[i+2] > 235;
  // SDL visibility changes after the swap, so it reflects the previous frame.
  static int previous_drawn;
  int paused = frame == 3 || frame >= 7;
  int drawn = !paused && frame != 5;
  if (glGetError() != GL_NO_ERROR || (cyan > 12) != drawn ||
      (frame && SDL_ShowCursor(SDL_QUERY) != !previous_drawn)) {
    fprintf(stderr, "Dungeon pointer mismatch at frame %d (cyan pixels: %d)\n", frame, cyan);
    exit(1);
  }
  previous_drawn = drawn;
  ((void (*)(SDL_Window *))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow"))(window);
  if (frame == 0 || frame == 2 || frame == 3) {
    SDL_Event key = {.type = SDL_KEYDOWN};
    key.key.keysym.scancode = frame ? SDL_SCANCODE_P : SDL_SCANCODE_W;
    key.key.keysym.sym = frame ? SDLK_p : SDLK_w;
    SDL_PushEvent(&key);
    if (frame) {
      key.type = SDL_KEYUP;
      SDL_PushEvent(&key);
    }
  } else if (frame == 6) {
    SDL_Event lost = {.type = SDL_WINDOWEVENT};
    lost.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
    SDL_PushEvent(&lost);
  } else if (frame == 8) {
    SDL_Event quit = {.type = SDL_QUIT};
    SDL_PushEvent(&quit);
  }
  frame++;
}
