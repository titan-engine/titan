// Process-local SDL hooks for the private --play builds in misc/check_window.py.
#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>

static void check(int ok, const char *message);

#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>

// dyld redirects calls from other images, including hot-loaded engines, but
// calls from this image still reach the real SDL function.
#define HOOK(result, fn) \
  static __typeof__(fn) probe_##fn; \
  __attribute__((used, section("__DATA,__interpose"))) \
  static const struct { __typeof__(&fn) replacement, original; } hook_##fn = {probe_##fn, fn}; \
  static result probe_##fn
#define NEXT(fn) fn

HOOK(SDL_Window *, SDL_CreateWindow)(const char *title, int x, int y, int w, int h, Uint32 flags) {
  return SDL_CreateWindow(title, x, y, w, h, flags | SDL_WINDOW_HIDDEN);
}
#else
#include <GL/gl.h>
#include <dlfcn.h>
#define HOOK(result, fn) result fn
#define NEXT(fn) ((__typeof__(&fn))dlsym(RTLD_NEXT, #fn))
#endif

static SDL_GLContext context;
static SDL_AudioDeviceID output;
static int audible;

static void check_context(SDL_Window *window) {
  if (!context)
    context = SDL_GL_GetCurrentContext();
  check(context && SDL_GL_GetCurrentContext() == context && SDL_GL_GetCurrentWindow() == window,
        "lost or replaced GL context");
#ifdef __APPLE__
  check((SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) && !SDL_strcmp(SDL_GetCurrentVideoDriver(), "cocoa"),
        "expected a hidden Cocoa window");
#endif
}

HOOK(SDL_AudioDeviceID, SDL_OpenAudioDevice)(const char *name, int capture, const SDL_AudioSpec *want,
                                            SDL_AudioSpec *got, int flags) {
  const char *driver = SDL_GetCurrentAudioDriver();
  check(driver && !SDL_strcmp(driver, "dummy"), "expected SDL dummy audio");
  check(!output && !capture && want->format == AUDIO_F32SYS && !flags, "expected one float output");
  output = NEXT(SDL_OpenAudioDevice)(name, capture, want, got, flags);
  check(output != 0, SDL_GetError());
  return output;
}

HOOK(int, SDL_QueueAudio)(SDL_AudioDeviceID device, const void *data, Uint32 bytes) {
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
