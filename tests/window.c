// Preload only in the private --play process started by misc/check_window.py.
#define _GNU_SOURCE
#include <GL/gl.h>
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
  return frame * SDL_GetPerformanceFrequency() / 60;
}

const Uint8 *SDL_GetKeyboardState(int *count) {
  static Uint8 keys[SDL_NUM_SCANCODES];
  if (count)
    *count = SDL_NUM_SCANCODES;
  keys[SDL_SCANCODE_W] = 1;
  keys[SDL_SCANCODE_SPACE] = stage % 2;
  return keys;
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

void SDL_GL_SwapWindow(SDL_Window *window) {
  if (!context)
    context = SDL_GL_GetCurrentContext();
  check(context && SDL_GL_GetCurrentContext() == context && SDL_GL_GetCurrentWindow() == window,
        "lost or replaced GL context");
  // Resolve through SDL so the probe doesn't keep the game's GL library loaded.
  GLenum (*get_error)(void) = SDL_GL_GetProcAddress("glGetError");
  check(get_error && get_error() == GL_NO_ERROR, "OpenGL error drawing frame");
  NEXT(SDL_GL_SwapWindow)(window);
  check(get_error() == GL_NO_ERROR, "OpenGL error swapping buffers");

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
