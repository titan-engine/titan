// Preload only in the private --play process started by misc/check_window.py.
#define _GNU_SOURCE
#include "src/draw.h"
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define NEXT(fn) ((__typeof__(&fn))dlsym(RTLD_NEXT, #fn))

static SDL_AudioDeviceID output;
static SDL_GLContext context;
static unsigned frame, stage;
static int audible, quitting;

static void check(int ok, const char *message) {
  if (!ok) {
    fprintf(stderr, "window probe (stage %u): %s\n", stage, message);
    exit(1);
  }
}

// Advance the simulation clock by frame, not by the cost of software rendering.
// The real SDL dummy audio thread still runs on wall time.
Uint64 SDL_GetPerformanceCounter(void) {
  // Frame 1 receives a tap but takes no steps. Frame 2 catches up.
  return frame == 1 ? 0 : frame * SDL_GetPerformanceFrequency() / 60;
}

static void key(SDL_Scancode code, SDL_Keycode symbol, int down) {
  SDL_Event event = {.key = {.type = down ? SDL_KEYDOWN : SDL_KEYUP,
                             .state = down ? SDL_PRESSED : SDL_RELEASED,
                             .keysym = {.scancode = code, .sym = symbol}}};
  check(SDL_PushEvent(&event) == 1, SDL_GetError());
}

SDL_AudioDeviceID SDL_OpenAudioDevice(const char *name, int capture, const SDL_AudioSpec *want,
                                      SDL_AudioSpec *got, int flags) {
  check(!output && !capture && want->format == AUDIO_F32SYS && !flags, "expected one float output");
  output = NEXT(SDL_OpenAudioDevice)(name, capture, want, got, flags);
  check(output != 0, SDL_GetError());
  return output;
}

int SDL_QueueAudio(SDL_AudioDeviceID device, const void *data, Uint32 bytes) {
  check(device && device == output && bytes % sizeof(float) == 0, "invalid audio queue");
  const float *samples = data;
  for (size_t i = 0; i < bytes / sizeof(float); i++) {
    check(isfinite(samples[i]) && fabsf(samples[i]) <= 1, "invalid audio sample");
    audible |= fabsf(samples[i]) > 0.001f;
  }
  int result = NEXT(SDL_QueueAudio)(device, data, bytes);
  check(result == 0, SDL_GetError());
  return result;
}

typedef void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);

// Read one row of the overlay. Compare glyph centers, not just the status
// color: a rejected candidate engine must report its child, not itself.
static void check_line(ReadPixels read_pixels, int w, int h, float scale, int y,
                       const char *expected, int green) {
  check(scale >= 1 && (!expected || draw_text_width(2, expected) <= 360), "invalid diagnostic bounds");
  int rows = 14*scale, cols = 360*scale;
  unsigned char pixels[rows][cols][4];
  read_pixels(w - 392*scale, h - (76+y)*scale - rows, cols, rows, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  const char *line = expected ? expected : "     ";
  for (int i = 0; line[i]; i++) {
    const unsigned char *glyph = draw_glyph(line[i]);
    for (int x = 0; x < DRAW_GLYPH_WIDTH; x++) {
      int col = (2*(DRAW_GLYPH_ADVANCE*i + x) + 1)*scale;
      for (int bit = 0; bit < 7; bit++) {
        int row = rows - 1 - (int)((2*bit + 1)*scale);
        const unsigned char *p = pixels[row][col];
        int ink = p[0] > 250 && abs(p[1] - green) < 3;
        check(ink == ((glyph[x] >> bit) & 1), expected ? expected : "stale diagnostic after recovery");
      }
    }
  }
}

static void check_profile(SDL_Window *window) {
  // Hide during engine rejection, reopen after the candidate has unloaded.
  if (frame == 1 || frame == 31 || frame == 34 || frame == 61)
    key(SDL_SCANCODE_F1, SDLK_F1, 1);
  if (frame != stage * 8 + 4 && frame != 63)
    return;
  int w, h;
  SDL_GL_GetDrawableSize(window, &w, &h);
  float scale = fminf(w/1280.0f, h/800.0f);
  ReadPixels read_pixels = SDL_GL_GetProcAddress("glReadPixels");
  unsigned char pixel[4];
  check(read_pixels != NULL, "glReadPixels unavailable");
  read_pixels(w - 200*scale, h - 78*scale, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
  int green = pixel[0] < 120 && pixel[1] > 210 && pixel[2] > 150 && pixel[2] < 210;
  if (frame == 63) {
    check(!green, "F1 did not hide the profiler");
  } else if (stage == 0) {
    check(pixel[0] < 120 && pixel[1] > 210 && pixel[2] > 220, "F1 did not open the profiler");
  } else if (stage == 2 || (stage >= 4 && stage <= 6)) {
    check(pixel[0] > 220 && pixel[1] < 150, "profiler missed a rejected reload");
    const char *reason = stage == 4 ? "ENGINE - STATE MISMATCH" :
                         stage == 5 ? "ENGINE - STALE MANIFEST" : "AUDIO - STATE MISMATCH";
    check_line(read_pixels, w, h, scale, 352, reason, 0x72);
    check_line(read_pixels, w, h, scale, 378, stage == 5 ? "REBUILD TO RETRY" : "RESTART TITAN", 0xc4);
  } else {
    check(green, "profiler missed an accepted reload");
    check_line(read_pixels, w, h, scale, 352, NULL, 0x72);
    check_line(read_pixels, w, h, scale, 378, NULL, 0xc4);
  }
}

void SDL_GL_SwapWindow(SDL_Window *window) {
  // Simulate a stale title. It should survive ordinary frames but not the full reload.
  const char *expected = frame && !stage ? "Old title" : "Drift Salvage";
  check(!SDL_strcmp(SDL_GetWindowTitle(window), expected), "unexpected window title");
  if (!frame)
    SDL_SetWindowTitle(window, "Old title");
  if (!context)
    context = SDL_GL_GetCurrentContext();
  check(context && SDL_GL_GetCurrentContext() == context && SDL_GL_GetCurrentWindow() == window,
        "lost or replaced GL context");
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

void SDL_CloseAudioDevice(SDL_AudioDeviceID device) {
  check(quitting && device == output, "audio device changed before quit");
  NEXT(SDL_CloseAudioDevice)(device);
  putchar('A');
}

void SDL_GL_DeleteContext(SDL_GLContext handle) {
  check(quitting && handle == context, "GL context changed before quit");
  NEXT(SDL_GL_DeleteContext)(handle);
  putchar('G');
}
