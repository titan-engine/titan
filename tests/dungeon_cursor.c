// Preload only in the private Dungeon process started by misc/check_window.py.
#define _GNU_SOURCE
#include "games/dungeon/presentation.h"
#include "src/viewport.h"
#include <GL/gl.h>
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

#define NEXT(fn) ((__typeof__(&fn))dlsym(RTLD_NEXT, #fn))

static SDL_AudioDeviceID output;
static SDL_GLContext context;
static int frame, audible, restore_frame, lost_focus;
enum { FIRE_FRAME = 6, STAGE_FRAMES = 8 };

static void check(int ok, const char *message) {
  if (!ok) {
    fprintf(stderr, "Dungeon frame %d: %s\n", frame, message);
    exit(1);
  }
}

static void push(SDL_Event event) {
  check(SDL_PushEvent(&event) == 1, "could not inject input");
}

static void press(SDL_Scancode code, SDL_Keycode symbol) {
  push((SDL_Event){.key = {.type = SDL_KEYDOWN, .state = SDL_PRESSED,
                          .keysym = {.scancode = code, .sym = symbol}}});
}

// Move the pointer while W is held, on a frame without a simulation step.
Uint64 SDL_GetPerformanceCounter(void) {
  return (frame == 2 ? 1 : frame) * SDL_GetPerformanceFrequency() / 60;
}

SDL_Window *SDL_GetMouseFocus(void) {
  return frame == 5 ? NULL : SDL_GL_GetCurrentWindow();
}

Uint32 SDL_GetMouseState(int *x, int *y) {
  int w, h;
  SDL_GetWindowSize(SDL_GL_GetCurrentWindow(), &w, &h);
  if (x) *x = frame < 2 ? w/4 : 3*w/4;
  if (y) *y = h/3;
  return 0;
}

int SDL_QueueAudio(SDL_AudioDeviceID device, const void *data, Uint32 bytes) {
  if (!output)
    output = device;
  check(device && device == output && bytes % sizeof(float) == 0, "invalid audio queue");
  const float *samples = data;
  for (size_t i = 0; i < bytes / sizeof(float); i++) {
    check(fabsf(samples[i]) <= 1, "invalid audio sample");
    audible |= fabsf(samples[i]) > 0.001f;
  }
  int result = NEXT(SDL_QueueAudio)(device, data, bytes);
  check(result == 0, SDL_GetError());
  return result;
}

// Follow the lower edge of the player's blue halo along the center column.
// A reset or lost W press would put it back at spawn or stop its advance.
static float player_height(int w, int h, float scale) {
  int rows = 6 * scale;
  unsigned char pixels[rows][4];
  glReadPixels(w/2, h/2 - rows, 1, rows, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  int y = 0;
  while (y < rows && (pixels[y][1] < 140 || pixels[y][2] < 170))
    y++;
  check(y < rows, "player halo not found");
  return (y - rows) / scale;
}

void SDL_GL_SwapWindow(SDL_Window *window) {
  if (!context)
    context = SDL_GL_GetCurrentContext();
  check(context && SDL_GL_GetCurrentContext() == context, "lost or replaced GL context");
  int x, y, w, h, dw, dh;
  SDL_GetMouseState(&x, &y);
  SDL_GetWindowSize(window, &w, &h);
  SDL_GL_GetDrawableSize(window, &dw, &dh);
  float scale = viewport_scale(dw, dh, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT);
  check(w > 0 && h > 0 && scale >= 1, "invalid window or drawable size");
  // Check for the cyan ring around the current pointer, not the player.
  int side = (int)scale;
  unsigned char pixels[side*side*4];
  glReadPixels(x*dw/w - side/2, dh - y*dh/h - side/2, side, side, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  int cyan = 0;
  for (size_t i = 0; i < sizeof(pixels); i += 4)
    cyan += pixels[i] < 120 && pixels[i+1] > 225 && pixels[i+2] > 235;
  // SDL visibility changes after the swap, so it reflects the previous frame.
  static int previous_drawn;
  int drawn = frame != 3 && frame != 5 && !lost_focus;
  check((cyan > 12) == drawn && (!frame || SDL_ShowCursor(SDL_QUERY) == !previous_drawn),
        "crosshair or system cursor mismatch");
  previous_drawn = drawn;

  // Eight frames of held fire cover a full shot cooldown. If the real dummy
  // device hasn't drained yet, keep drawing without advancing the clock.
  int checkpoint = !lost_focus && frame > FIRE_FRAME && (frame - FIRE_FRAME) % STAGE_FRAMES == 0;
  static float previous = -6, saved;
  if (frame == FIRE_FRAME)
    saved = player_height(dw, dh, scale);
  if (checkpoint && audible) {
    float height = player_height(dw, dh, scale);
    check(height > previous + 0.3f, "player not advancing with W held");
    previous = height;
  }
  if (restore_frame && !lost_focus) {
    check(player_height(dw, dh, scale) == saved, "wrong restored position or stale movement");
    check(!audible, "audio or held fire survived restore");
  }
  check(glGetError() == GL_NO_ERROR, "OpenGL error drawing frame");
  NEXT(SDL_GL_SwapWindow)(window);
  check(glGetError() == GL_NO_ERROR, "OpenGL error swapping buffers");
  if (!frame) {
    press(SDL_SCANCODE_W, SDLK_w);
    press(SDL_SCANCODE_F10, SDLK_F10); // Empty slot must not clear W.
  } else if (frame == 2 || frame == 3) {
    press(SDL_SCANCODE_P, SDLK_p);
    push((SDL_Event){.key = {.type = SDL_KEYUP, .state = SDL_RELEASED,
                            .keysym = {.scancode = SDL_SCANCODE_P, .sym = SDLK_p}}});
  } else if (frame == FIRE_FRAME) {
    press(SDL_SCANCODE_F9, SDLK_F9);
    push((SDL_Event){.button = {.type = SDL_MOUSEBUTTONDOWN, .button = SDL_BUTTON_LEFT, .state = SDL_PRESSED}});
  } else if (checkpoint) {
    if (!audible)
      return;
    audible = 0;
    putchar('>');
    fflush(stdout);
    int command = getchar();
    check(command == 'r' || command == 'q', "missing test command");
    if (command == 'q') {
      // Restore across all swaps, with a pending pause and movement/fire held.
      restore_frame = frame;
      press(SDL_SCANCODE_P, SDLK_p);
      press(SDL_SCANCODE_F10, SDLK_F10);
    }
  } else if (restore_frame && frame == restore_frame + 2) {
    lost_focus = frame;
    push((SDL_Event){.window = {.type = SDL_WINDOWEVENT, .event = SDL_WINDOWEVENT_FOCUS_LOST}});
  } else if (lost_focus && frame == lost_focus + 2) {
    push((SDL_Event){.quit = {.type = SDL_QUIT}});
  }
  frame++;
}

void SDL_CloseAudioDevice(SDL_AudioDeviceID device) {
  check(lost_focus && device == output, "unexpected audio shutdown");
  NEXT(SDL_CloseAudioDevice)(device);
  putchar('A');
}

void SDL_GL_DeleteContext(SDL_GLContext handle) {
  check(lost_focus && handle == context, "unexpected GL shutdown");
  NEXT(SDL_GL_DeleteContext)(handle);
  putchar('G');
}
