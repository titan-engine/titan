// Preload only in the private --play process started by misc/check_window.py.
#define _GNU_SOURCE
#include "window_probe.h"
#include <stdlib.h>

static unsigned frame, stage;
static int quitting;

static void check(int ok, const char *message) {
  if (!ok) {
    fprintf(stderr, "window probe (stage %u): %s\n", stage, message);
    exit(1);
  }
}

// Advance the simulation clock by frame, not by the cost of software rendering.
// The real SDL dummy audio thread still runs on wall time.
HOOK(Uint64, SDL_GetPerformanceCounter)(void) {
  // Frame 1 receives a tap but takes no steps. Frame 2 catches up.
  return frame == 1 ? 0 : frame * SDL_GetPerformanceFrequency() / 60;
}

static void key(SDL_Scancode code, SDL_Keycode symbol, int down) {
  SDL_Event event = {.key = {.type = down ? SDL_KEYDOWN : SDL_KEYUP,
                             .state = down ? SDL_PRESSED : SDL_RELEASED,
                             .keysym = {.scancode = code, .sym = symbol}}};
  check(SDL_PushEvent(&event) == 1, SDL_GetError());
}

// The overlay's solid status stripe is cyan at startup, green after a swap
// and red on rollback. Check real pixels without comparing font rasterization.
static void check_profile(SDL_Window *window) {
  if (frame == 1 || frame == 29)
    key(SDL_SCANCODE_F1, SDLK_F1, 1);
  if (frame != stage * 8 + 4 && frame != 31)
    return;
  int w, h;
  SDL_GL_GetDrawableSize(window, &w, &h);
  float scale = fminf(w/1280.0f, h/800.0f);
  if (scale < 1 && w >= 820 && h >= 420)
    scale = 1;  // Match the profiler on smaller desktops.
  void (*read_pixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) =
      SDL_GL_GetProcAddress("glReadPixels");
  unsigned char pixel[4];
  check(read_pixels != NULL, "glReadPixels unavailable");
  read_pixels(w - 200*scale, h - 78*scale, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
  int green = pixel[0] < 120 && pixel[1] > 210 && pixel[2] > 150 && pixel[2] < 210;
  if (frame == 31)
    check(!green, "F1 did not hide the profiler");
  else if (stage == 0)
    check(pixel[0] < 120 && pixel[1] > 210 && pixel[2] > 220, "F1 did not open the profiler");
  else if (stage == 2)
    check(pixel[0] > 220 && pixel[1] < 150, "profiler missed a rejected reload");
  else
    check(green, "profiler missed an accepted reload");
}

HOOK(void, SDL_GL_SwapWindow)(SDL_Window *window) {
  // Simulate a stale title. It should survive ordinary frames but not the full reload.
  const char *expected = frame && !stage ? "Old title" : "Drift Salvage";
  check(!SDL_strcmp(SDL_GetWindowTitle(window), expected), "unexpected window title");
  if (!frame)
    SDL_SetWindowTitle(window, "Old title");
  check_context(window);
  // Resolve through SDL so the probe doesn't keep the game's GL library loaded.
  GLenum (*get_error)(void) = SDL_GL_GetProcAddress("glGetError");
  check_profile(window);
  check(get_error && get_error() == GL_NO_ERROR, "OpenGL error drawing frame");
  NEXT(SDL_GL_SwapWindow)(window);
  check(get_error() == GL_NO_ERROR, "OpenGL error swapping buffers");

  if (!frame) {
    key(SDL_SCANCODE_W, SDLK_w, 1);
    key(SDL_SCANCODE_SPACE, SDLK_SPACE, 1);
    key(SDL_SCANCODE_SPACE, SDLK_SPACE, 0);
    key(SDL_SCANCODE_4, SDLK_4, 1);
    key(SDL_SCANCODE_KP_2, SDLK_KP_2, 1);
  }
  // Hold the clock at each checkpoint until real non-silent samples were queued.
  // Block here while the parent publishes, before Titan polls the next marker.
  if (frame < (stage + 1) * 8) {
    frame++;
  } else if (audible) {
    putchar('>');
    fflush(stdout);
    int command = getchar();
    check(command == 'r' || command == 'q', "missing test command");
    if (command == 'q') {
      SDL_Event event = {.type = SDL_QUIT};
      quitting = 1;
      check(SDL_PushEvent(&event) == 1, SDL_GetError());
    }
    stage++;
    if (!quitting)
      key(SDL_SCANCODE_SPACE, SDLK_SPACE, stage % 2);
    audible = 0;
  }
}

HOOK(void, SDL_CloseAudioDevice)(SDL_AudioDeviceID device) {
  check(quitting && device == output, "audio device changed before quit");
  NEXT(SDL_CloseAudioDevice)(device);
  putchar('A');
}

HOOK(void, SDL_GL_DeleteContext)(SDL_GLContext handle) {
  check(quitting && handle == context, "GL context changed before quit");
  NEXT(SDL_GL_DeleteContext)(handle);
  putchar('G');
}
