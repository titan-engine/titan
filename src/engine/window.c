#include "window.h"
#include "input_state.h"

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
  const WindowHint *hint;
  void *content;
  SDL_GLContext context;
  Uint64 last;
  double accumulator;
  TitanInput input;
  int unfocused;
  SDL_AudioDeviceID device;
  AudioMixer *mixer;
  int muted;
#ifndef NDEBUG
  Game *checkpoint;
#endif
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
  const TitanAllocator allocator = {malloc, free};
#ifndef NDEBUG
  if (window->checkpoint)
    game_destroy(window->checkpoint, &allocator);
#endif
  if (window->device) {
    SDL_CloseAudioDevice(window->device);
    audio_destroy(window->mixer, &allocator);
  }
  if (window->context)
    SDL_GL_DeleteContext(window->context);
  if (window->content)
    window->hint->detach(window->content);
  if (window->handle)
    SDL_DestroyWindow(window->handle);
  SDL_Quit();
  free(window);
}

Window *window_open(const WindowHint *hint) {
  Window *window = calloc(1, sizeof(*window));
  if (!window)
    return NULL;
  if (SDL_Init(SDL_INIT_VIDEO) < 0)
    goto fail;
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
  if (hint->attach && !SDL_strcmp(SDL_GetCurrentVideoDriver(), "wayland"))
    flags |= SDL_WINDOW_HIDDEN;
  window->handle = SDL_CreateWindow(game_title(), SDL_WINDOWPOS_CENTERED,
                                    SDL_WINDOWPOS_CENTERED, 1280, 800, flags);
  if (!window->handle)
    goto fail;
  if (flags & SDL_WINDOW_HIDDEN) {
    window->hint = hint;
    window->content = hint->attach(window->handle);
    SDL_ShowWindow(window->handle);
  }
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

void window_refresh_title(Window *window) {
  const char *title = game_title();
  if (SDL_strcmp(SDL_GetWindowTitle(window->handle), title))
    SDL_SetWindowTitle(window->handle, title);
}

static enum TitanKey key_position(SDL_Scancode code) {
  if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
    return TK_A + (code - SDL_SCANCODE_A);
  if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9)
    return TK_1 + (code - SDL_SCANCODE_1);
  if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_9)
    return TK_KP_1 + (code - SDL_SCANCODE_KP_1);
  switch (code) {
  case SDL_SCANCODE_0: return TK_0;
  case SDL_SCANCODE_KP_0: return TK_KP_0;
  case SDL_SCANCODE_LEFT: return TK_LEFT;
  case SDL_SCANCODE_RIGHT: return TK_RIGHT;
  case SDL_SCANCODE_UP: return TK_UP;
  case SDL_SCANCODE_DOWN: return TK_DOWN;
  case SDL_SCANCODE_SPACE: return TK_SPACE;
  case SDL_SCANCODE_ESCAPE: return TK_ESCAPE;
  case SDL_SCANCODE_RETURN: return TK_ENTER;
  case SDL_SCANCODE_KP_ENTER: return TK_KP_ENTER;
  case SDL_SCANCODE_TAB: return TK_TAB;
  case SDL_SCANCODE_BACKSPACE: return TK_BACKSPACE;
  case SDL_SCANCODE_LSHIFT: return TK_LSHIFT;
  case SDL_SCANCODE_RSHIFT: return TK_RSHIFT;
  case SDL_SCANCODE_LCTRL: return TK_LCTRL;
  case SDL_SCANCODE_RCTRL: return TK_RCTRL;
  case SDL_SCANCODE_LALT: return TK_LALT;
  case SDL_SCANCODE_RALT: return TK_RALT;
  default: return TK_NONE;
  }
}

static enum TitanKey key_symbol(SDL_Keycode code) {
  if (code >= SDLK_a && code <= SDLK_z)
    return TK_A + (code - SDLK_a);
  if (code >= SDLK_0 && code <= SDLK_9)
    return TK_0 + (code - SDLK_0);
  if (code & SDLK_SCANCODE_MASK)
    return key_position(code & ~SDLK_SCANCODE_MASK);
  switch (code) {
  case SDLK_SPACE: return TK_SPACE;
  case SDLK_ESCAPE: return TK_ESCAPE;
  case SDLK_RETURN: return TK_ENTER;
  case SDLK_TAB: return TK_TAB;
  case SDLK_BACKSPACE: return TK_BACKSPACE;
  default: return TK_NONE;
  }
}

static void reset_audio(Window *window, Profile *profile) {
  if (!window->device)
    return;
  SDL_ClearQueuedAudio(window->device);
  audio_reset(window->mixer);
#ifndef NDEBUG
  profile->primed = 0;
#else
  (void)profile;
#endif
}

#ifndef NDEBUG
// A second, independently owned instance follows the same hot-reload
// compatibility checks as the live game. Allocate only on the first save.
static void save_checkpoint(Window *window, const Game *game) {
  if (!window->checkpoint) {
    const TitanAllocator allocator = {malloc, free};
    window->checkpoint = game_create(&allocator, 0);
    if (!window->checkpoint) {
      fprintf(stderr, "Checkpoint allocation failed.\n");
      return;
    }
  }
  game_copy_state(window->checkpoint, game);
  fprintf(stderr, "Checkpoint saved.\n");
}
#endif

int window_frame(Window *window, Game *game, GameTrace *trace, Profile *profile) {
#ifndef NDEBUG
  int restored = 0;
#endif
  TitanInput *input = &window->input;
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_QUIT)
      return 0;
    if (event.type == SDL_WINDOWEVENT) {
      if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        window->unfocused = 1;
        input_focus_lost(input);
      } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
        window->unfocused = 0;
      } else if (event.window.event == SDL_WINDOWEVENT_LEAVE) {
        for (int i = 0; i < MOUSE_COUNT; i++)
          input_button(&input->mouse[i], 0);
      }
    }
    if (window->unfocused)
      continue;
    if (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) {
      int down = event.type == SDL_MOUSEBUTTONDOWN;
      switch (event.button.button) {
      case SDL_BUTTON_LEFT: input_button(&input->mouse[MOUSE_LEFT], down); break;
      case SDL_BUTTON_MIDDLE: input_button(&input->mouse[MOUSE_MIDDLE], down); break;
      case SDL_BUTTON_RIGHT: input_button(&input->mouse[MOUSE_RIGHT], down); break;
      }
    }
    if (event.type == SDL_KEYUP) {
      input_key(input, key_position(event.key.keysym.scancode), TK_NONE, 0);
    } else if (event.type == SDL_KEYDOWN && !event.key.repeat) {
      switch (event.key.keysym.sym) {
      case SDLK_q: return 0;
#ifndef NDEBUG
      case SDLK_F1: profile->visible = !profile->visible; continue;
      case SDLK_F9:
      case SDLK_F10:
        if (trace && trace->file) {
          fprintf(stderr, "Checkpoints disabled while recording.\n");
        } else if (event.key.keysym.sym == SDLK_F9) {
          save_checkpoint(window, game);
        } else if (!window->checkpoint) {
          fprintf(stderr, "No checkpoint saved.\n");
        } else {
          game_copy_state(game, window->checkpoint);
          *input = (TitanInput){0};
          reset_audio(window, profile);
          restored = 1;
          fprintf(stderr, "Checkpoint restored.\n");
        }
        continue;
#endif
      case SDLK_m:
        if (window->device) {
          window->muted = !window->muted;
          SDL_PauseAudioDevice(window->device, window->muted);
          reset_audio(window, profile);
        }
        continue;
      }
      input_key(input, key_position(event.key.keysym.scancode), key_symbol(event.key.keysym.sym), 1);
    }
  }
  int x, y, window_w, window_h, w, h;
  SDL_GetMouseState(&x, &y);
  SDL_GetWindowSize(window->handle, &window_w, &window_h);
  SDL_GL_GetDrawableSize(window->handle, &w, &h);
  input_pointer(input, x, y, window_w, window_h, w, h, SDL_GetMouseFocus() == window->handle);

  // Bound catch-up after a debugger stop or a slow reload. Edge-triggered
  // input stays pending until the first simulation step that consumes it.
  const double step = 1.0 / GAME_HZ;
  Uint64 now = SDL_GetPerformanceCounter();
  double elapsed = (double)(now - window->last) / SDL_GetPerformanceFrequency();
  window->last = now;
  double accepted = elapsed < 0.1 ? elapsed : 0.1;
#ifndef NDEBUG
  // Draw the restored tick once before accepting any more simulation time.
  if (restored) {
    window->accumulator = 0;
    accepted = 0;
  }
  profile_frame(profile, elapsed, accepted);
#endif
  window->accumulator += accepted;
  PROFILE_START(profile);
  while (window->accumulator >= step) {
    if (trace && trace->file)
      trace->tick++;
    game_update_live(game, input, (float)step, window->muted ? NULL : window->mixer, trace);
    input_consumed(input);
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
  int cursor = SDL_ENABLE;
  if (w > 0 && h > 0) {
    PROFILE_START(profile);
    Vec2 pixel = v2(input->mouse_x, input->mouse_y);
    const Vec2 *pointer = input->mouse_inside && !window->unfocused ? &pixel : NULL;
    if (game_draw(game, w, h, pointer) == CURSOR_DRAWN && pointer)
      cursor = SDL_DISABLE;
    PROFILE_STOP(profile, draw);
#ifndef NDEBUG
    if (profile->visible)
      profile_draw(profile, w, h, window->device != 0, window->muted);
#endif
    PROFILE_START(profile);
    SDL_GL_SwapWindow(window->handle);
    PROFILE_STOP(profile, swap);
  }
  if (SDL_ShowCursor(SDL_QUERY) != cursor)
    SDL_ShowCursor(cursor);
  if (SDL_GetWindowFlags(window->handle) & SDL_WINDOW_MINIMIZED)
    SDL_Delay(50);
  else if (SDL_GL_GetSwapInterval() == 0)
    SDL_Delay(5);
  return 1;
}
