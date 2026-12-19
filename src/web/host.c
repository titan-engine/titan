#include "src/engine/input_state.h"
#include "src/game/game.h"

#include <GL/Regal.h>
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <stdlib.h>
#include <string.h>

static const TitanAllocator allocator = {malloc, free};
static Game *game;
static AudioMixer *mixer;
static TitanInput input;
static double accumulator;

EMSCRIPTEN_KEEPALIVE const char *web_init(void) {
  EmscriptenWebGLContextAttributes attrs;
  emscripten_webgl_init_context_attributes(&attrs);
  attrs.alpha = false;
  attrs.depth = true;
  EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = emscripten_webgl_create_context("#canvas", &attrs);
  if (!context || emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS)
    return NULL;
  RegalMakeCurrent((void *)context);
  mixer = audio_create(&allocator);
  return game_title();
}

EMSCRIPTEN_KEEPALIVE int web_reset(uint32_t seed) {
  if (game)
    game_destroy(game, &allocator);
  input = (TitanInput){0};
  accumulator = 0;
  game = game_create(&allocator, seed);
  return game != NULL;
}

// KeyboardEvent.code names physical positions; key follows the user's layout.
static enum TitanKey position(const char *code) {
  if (!strncmp(code, "Key", 3) && code[3] >= 'A' && code[3] <= 'Z')
    return TK_A + code[3] - 'A';
  if (!strncmp(code, "Digit", 5) && code[5] >= '0' && code[5] <= '9')
    return TK_0 + code[5] - '0';
  if (!strncmp(code, "Numpad", 6) && code[6] >= '0' && code[6] <= '9')
    return TK_KP_0 + code[6] - '0';
  if (!strcmp(code, "ArrowLeft")) return TK_LEFT;
  if (!strcmp(code, "ArrowRight")) return TK_RIGHT;
  if (!strcmp(code, "ArrowUp")) return TK_UP;
  if (!strcmp(code, "ArrowDown")) return TK_DOWN;
  if (!strcmp(code, "Space")) return TK_SPACE;
  if (!strcmp(code, "Escape")) return TK_ESCAPE;
  if (!strcmp(code, "Enter")) return TK_ENTER;
  if (!strcmp(code, "NumpadEnter")) return TK_KP_ENTER;
  return TK_NONE;
}

EMSCRIPTEN_KEEPALIVE int web_key(const char *code, const char *key, int down) {
  enum TitanKey physical = position(code);
  enum TitanKey symbol = physical;
  if (*key >= 'a' && *key <= 'z' && !key[1])
    symbol = TK_A + *key - 'a';
  else if (*key >= '0' && *key <= '9' && !key[1] && physical < TK_KP_0)
    symbol = TK_0 + *key - '0';
  else if (physical >= TK_A && physical <= TK_9)
    symbol = TK_NONE;
  input_key(&input, physical, symbol, down);
  return physical != TK_NONE || symbol != TK_NONE;
}

EMSCRIPTEN_KEEPALIVE void web_fire(int down) {
  input_button(&input.mouse[MOUSE_LEFT], down);
}

EMSCRIPTEN_KEEPALIVE void web_blur(void) {
  // A hidden tab may not get another animation frame until after the next
  // key press. Deliver focus loss separately so it can't swallow resume.
  input_focus_lost(&input);
  game_update_live(game, &input, 1.0f / GAME_HZ, NULL, NULL);
  input_consumed(&input);
  accumulator = 0;
}

EMSCRIPTEN_KEEPALIVE void web_silence(void) {
  if (mixer)
    audio_reset(mixer);
}

EMSCRIPTEN_KEEPALIVE int web_audio_rate(void) {
  return AUDIO_RATE;
}

EMSCRIPTEN_KEEPALIVE const float *web_mix(int frames) {
  enum { CAPACITY = AUDIO_RATE / 5 };
  static float samples[CAPACITY * AUDIO_CHANNELS];
  if (!mixer || frames < 1 || frames > CAPACITY)
    return NULL;
  audio_mix(mixer, samples, frames);
  return samples;
}

EMSCRIPTEN_KEEPALIVE int web_frame(double elapsed, int width, int height, int x, int y, int sound) {
  input_pointer(&input, x, y, width, height, width, height, 1);
  const double step = 1.0 / GAME_HZ;
  accumulator += fmin(elapsed, 0.1);
  while (accumulator >= step) {
    game_update_live(game, &input, (float)step, sound ? mixer : NULL, NULL);
    input_consumed(&input);
    accumulator -= step;
  }
  Vec2 pixel = v2(input.mouse_x, input.mouse_y);
  const Vec2 *pointer = input.mouse_inside ? &pixel : NULL;
  return game_draw(game, width, height, pointer) == CURSOR_DRAWN;
}
