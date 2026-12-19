#define _POSIX_C_SOURCE 200809L
#include "window.h"
#include "display.h"
#include "src/draw.h"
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
  DisplaySettings display;
  char preferences[PATH_MAX];
  int changed;
  Uint64 notice_until;
  Uint64 last;
  double accumulator;
  TitanInput input;
  int unfocused;
  SDL_AudioDeviceID device;
  AudioMixer *mixer;
  int muted;
};

static SDL_Rect usable_bounds(int screen) {
  SDL_Rect bounds;
  if (SDL_GetDisplayUsableBounds(screen, &bounds) < 0 || bounds.w <= 0 || bounds.h <= 0)
    return (SDL_Rect){0, 0, 1280, 800};
  return bounds;
}

static void load_display(Window *window) {
  char *dir = SDL_GetPrefPath("Titan", TITAN_GAME_ID);
  int length = dir ? snprintf(window->preferences, sizeof(window->preferences), "%sdisplay.cfg", dir) : -1;
  SDL_free(dir);
  if (length < 0 || (size_t)length >= sizeof(window->preferences) || window->preferences[0] != '/')
    window->preferences[0] = 0;
  if (!display_load(&window->display, window->preferences)) {
    fprintf(stderr, "Display preferences invalid or unavailable; using defaults without saving. %s\n",
            window->preferences);
    window->preferences[0] = 0;
  }
  SDL_Rect bounds = usable_bounds(0);
  display_fit(&window->display, bounds.w, bounds.h);
}

static int set_vsync(int enabled) {
  if (SDL_GL_SetSwapInterval(enabled) < 0) {
    fprintf(stderr, "Cannot set VSync: %s\n", SDL_GetError());
    return 0;
  }
  return 1;
}

// Keep the GL context and desktop mode. In particular, never feed a fullscreen
// resize event back into the dimensions used to restore the window.
static int set_fullscreen(Window *window, int enabled) {
  if (SDL_SetWindowFullscreen(window->handle, enabled ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) < 0) {
    fprintf(stderr, "Cannot change fullscreen: %s\n", SDL_GetError());
    return 0;
  }
  window->display.fullscreen = enabled;
  if (!enabled)
    SDL_SetWindowSize(window->handle, window->display.width, window->display.height);
  set_vsync(window->display.vsync);
  return 1;
}

static void remember_size(Window *window) {
  if (window->display.fullscreen || (SDL_GetWindowFlags(window->handle) &
      (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)))
    return;
  int w, h;
  SDL_GetWindowSize(window->handle, &w, &h);
  DisplaySettings *s = &window->display;
  if (display_size_valid(w, h) && (w != s->width || h != s->height)) {
    s->width = w;
    s->height = h;
    window->changed = 1;
  }
}

static void display_key(Window *window, SDL_Keycode key) {
  DisplaySettings *s = &window->display;
  if (key == SDLK_F9) {
    SDL_Rect bounds = usable_bounds(SDL_GetWindowDisplayIndex(window->handle));
    display_next_size(s, bounds.w, bounds.h);
    if (!s->fullscreen) {
      SDL_RestoreWindow(window->handle);
      SDL_SetWindowSize(window->handle, s->width, s->height);
    }
    window->changed = 1;
  } else if (key == SDLK_F10) {
    int enabled = !SDL_GL_GetSwapInterval();
    if (set_vsync(enabled)) {
      s->vsync = enabled;
      window->changed = 1;
    }
  } else {
    remember_size(window);
    if (set_fullscreen(window, !s->fullscreen))
      window->changed = 1;
  }
  window->notice_until = SDL_GetPerformanceCounter() + 3 * SDL_GetPerformanceFrequency();
}

static void display_notice(const DisplaySettings *s, int w, int h) {
  glPushAttrib(GL_ENABLE_BIT | GL_TRANSFORM_BIT | GL_VIEWPORT_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT);
  glDisable(GL_LIGHTING);
  glDisable(GL_DEPTH_TEST);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glMatrixMode(GL_PROJECTION);
  glPushMatrix();
  glMatrixMode(GL_MODELVIEW);
  glPushMatrix();
  draw_ortho(w, h, 1280, 800, -1, 1);
  glTranslatef(0, -h / (2 * viewport_scale(w, h, 1280, 800)) + 110, 0);

  char size[32], pixels[32];
  snprintf(size, sizeof(size), "%d X %d", s->width, s->height);
  snprintf(pixels, sizeof(pixels), "%d X %d PX", w, h);
  draw_tint(0x06121f, 0.96f);
  draw_rect(-350, -32, 700, 64);
  draw_tint(0x5de9f4, 1);
  draw_rect(-350, -32, 4, 64);
  draw_text(-322, 20, 2, 0x5de9f4, "F9 WINDOW");
  draw_text(-322, -6, 2, 0xe7f4ff, size);
  draw_text(-96, 20, 2, 0x5de9f4, "F10 VSYNC");
  draw_text(-96, -6, 2, 0xe7f4ff, SDL_GL_GetSwapInterval() ? "ON" : "OFF");
  draw_text(96, 20, 2, 0x5de9f4, s->fullscreen ? "F11 FULLSCREEN" : "F11 WINDOWED");
  draw_text(96, -6, 2, 0xe7f4ff, pixels);

  glPopMatrix();
  glMatrixMode(GL_PROJECTION);
  glPopMatrix();
  glPopAttrib();
}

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
  if (window->changed && window->preferences[0] && !display_save(&window->display, window->preferences))
    fprintf(stderr, "Cannot save display preferences: %s\n", window->preferences);
  if (window->device) {
    const TitanAllocator allocator = {malloc, free};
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

static SDL_Window *create_window(const DisplaySettings *s, Uint32 flags) {
  // Request the initial mode at creation: Cocoa may undo a switch between
  // showing a new window and its first present.
  if (s->fullscreen)
    flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
  return SDL_CreateWindow(game_title(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                          s->width, s->height, flags);
}

Window *window_open(const WindowHint *hint) {
  Window *window = calloc(1, sizeof(*window));
  if (!window)
    return NULL;
  if (SDL_Init(SDL_INIT_VIDEO) < 0)
    goto fail;
  load_display(window);
#ifdef __APPLE__
  SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");
#endif
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
  if (hint->attach && !SDL_strcmp(SDL_GetCurrentVideoDriver(), "wayland"))
    flags |= SDL_WINDOW_HIDDEN;
  window->handle = create_window(&window->display, flags);
  if (!window->handle && window->display.fullscreen) {
    fprintf(stderr, "Cannot start fullscreen, trying windowed: %s\n", SDL_GetError());
    window->display.fullscreen = 0;
    window->handle = create_window(&window->display, flags);
  }
  if (!window->handle)
    goto fail;
  SDL_SetWindowMinimumSize(window->handle, 320, 200);
  if (flags & SDL_WINDOW_HIDDEN) {
    window->hint = hint;
    window->content = hint->attach(window->handle);
    SDL_ShowWindow(window->handle);
  }
  window->context = SDL_GL_CreateContext(window->handle);
  if (!window->context)
    goto fail;
  set_vsync(window->display.vsync);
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

int window_frame(Window *window, Game *game, GameTrace *trace, Profile *profile) {
  TitanInput *input = &window->input;
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_QUIT)
      return 0;
    if (event.type == SDL_WINDOWEVENT) {
      if (event.window.event == SDL_WINDOWEVENT_RESIZED) {
        remember_size(window);
      } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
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
      case SDLK_F9:
      case SDLK_F10:
      case SDLK_F11:
        display_key(window, event.key.keysym.sym);
        continue;
#ifndef NDEBUG
      case SDLK_F1: profile->visible = !profile->visible; continue;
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
  window->accumulator += accepted;
#ifndef NDEBUG
  profile_frame(profile, elapsed, accepted);
#endif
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
    if (now < window->notice_until)
      display_notice(&window->display, w, h);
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
