#include "window.h"

// SDL's umbrella header otherwise includes GCC's x86 intrinsic headers,
// which TinyCC doesn't ship. We don't use SDL's SIMD intrinsics.
#ifdef __TINYC__
#define SDL_DISABLE_IMMINTRIN_H
#define SDL_DISABLE_MMINTRIN_H
#define SDL_DISABLE_XMMINTRIN_H
#define SDL_DISABLE_EMMINTRIN_H
#define SDL_DISABLE_PMMINTRIN_H
#endif
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>

struct Window {
  SDL_Window *handle;
  SDL_GLContext context;
  Uint64 last;
  double accumulator;
  GameInput input;
  SDL_AudioDeviceID device;
  AudioMixer *mixer;
  int muted;
};

static void open_audio(Window *window) {
  const TitanAllocator allocator = {malloc, free};
  SDL_AudioSpec format = {0};
  format.freq = AUDIO_RATE;
  format.channels = AUDIO_CHANNELS;
  format.format = AUDIO_F32SYS;
  format.samples = 512;
  // No callback: the SDL thread consumes copies of samples, never Titan code.
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
    window->device = SDL_OpenAudioDevice(NULL, 0, &format, NULL, 0);
  if (!window->device) {
    fprintf(stderr, "Audio unavailable; continuing silently: %s\n", SDL_GetError());
    return;
  }
  window->mixer = audio_create(&allocator);
  if (!window->mixer) {
    fprintf(stderr, "Audio mixer allocation failed; continuing silently.\n");
    SDL_CloseAudioDevice(window->device);
    window->device = 0;
    return;
  }
  SDL_PauseAudioDevice(window->device, 0);
}

static void queue_audio(Window *window, Uint32 queued) {
  // Refill to about 43 ms, not one block per frame. Never chase the audio
  // thread in a loop if a frame takes longer than the buffered sound.
  enum { TARGET = 2048 };
  float samples[TARGET * AUDIO_CHANNELS];
  if (queued >= TARGET)
    return;
  Uint32 frames = TARGET - queued;
  audio_mix(window->mixer, samples, frames);
  if (SDL_QueueAudio(window->device, samples, frames * sizeof(float) * AUDIO_CHANNELS) < 0) {
    fprintf(stderr, "Audio output failed: %s\n", SDL_GetError());
    window->muted = 1;
  }
}

void window_close(Window *window) {
  if (window->device) {
    const TitanAllocator allocator = {malloc, free};
    SDL_CloseAudioDevice(window->device);
    audio_destroy(window->mixer, &allocator);
  }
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
  open_audio(window);
  window->last = SDL_GetPerformanceCounter();
  return window;
fail:
  fprintf(stderr, "Window startup failed: %s\n", SDL_GetError());
  window_close(window);
  return NULL;
}

int window_frame(Window *window, Game *game, GameTrace *trace, Profile *profile) {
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
#ifndef NDEBUG
      case SDLK_F1: profile->visible = !profile->visible; break;
#endif
      case SDLK_m:
        if (window->device) {
          window->muted = !window->muted;
          SDL_PauseAudioDevice(window->device, window->muted);
          SDL_ClearQueuedAudio(window->device);
#ifndef NDEBUG
          profile->primed = 0;
#endif
          audio_reset(window->mixer);
        }
        break;
      case SDLK_ESCAPE: case SDLK_p: input->pause = 1; break;
      case SDLK_r: input->restart = 1; break;
      case SDLK_n: input->new_run = 1; break;
      case SDLK_RETURN: case SDLK_KP_ENTER: input->advance = 1; break;
      case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4:
        input->upgrade = event.key.keysym.sym - SDLK_1 + 1; break;
      case SDLK_KP_1: case SDLK_KP_2: case SDLK_KP_3: case SDLK_KP_4:
        input->upgrade = event.key.keysym.sym - SDLK_KP_1 + 1; break;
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
  double accepted = elapsed < 0.1 ? elapsed : 0.1;
  window->accumulator += accepted;
#ifndef NDEBUG
  profile_frame(profile, elapsed, accepted);
#endif
  PROFILE_START(profile);
  while (window->accumulator >= step) {
    game_update(game, input, (float)step, window->muted ? NULL : window->mixer, trace);
    input->restart = input->pause = input->focus_lost = 0;
    input->new_run = input->advance = input->upgrade = 0;
    input->fire = keys[SDL_SCANCODE_SPACE];
    window->accumulator -= step;
#ifndef NDEBUG
    profile->steps++;
#endif
  }
  PROFILE_STOP(profile, update);
  if (window->device && !window->muted) {
    Uint32 queued = SDL_GetQueuedAudioSize(window->device) / (sizeof(float) * AUDIO_CHANNELS);
#ifndef NDEBUG
    profile->queued = queued;
    if (profile->primed && !queued)
      profile->empty++;
    profile->primed = 1;
#endif
    PROFILE_START(profile);
    queue_audio(window, queued);
    PROFILE_STOP(profile, mix);
  }
  int w, h;
  SDL_GL_GetDrawableSize(window->handle, &w, &h);
  if (w > 0 && h > 0) {
    PROFILE_START(profile);
    game_draw(game, w, h);
    PROFILE_STOP(profile, draw);
#ifndef NDEBUG
    if (profile->visible)
      profile_draw(profile, w, h, window->device != 0, window->muted);
#endif
    PROFILE_START(profile);
    SDL_GL_SwapWindow(window->handle);
    PROFILE_STOP(profile, swap);
  }
  if (SDL_GetWindowFlags(window->handle) & SDL_WINDOW_MINIMIZED)
    SDL_Delay(50);
  else if (SDL_GL_GetSwapInterval() == 0)
    SDL_Delay(5);
  return 1;
}
