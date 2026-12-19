#ifndef TITAN_INPUT_H
#define TITAN_INPUT_H

#include <stdint.h>

// Physical key positions named for a US keyboard. Not platform key codes.
enum TitanKey {
  TK_NONE,
  TK_A, TK_B, TK_C, TK_D, TK_E, TK_F, TK_G, TK_H, TK_I, TK_J, TK_K, TK_L, TK_M,
  TK_N, TK_O, TK_P, TK_Q, TK_R, TK_S, TK_T, TK_U, TK_V, TK_W, TK_X, TK_Y, TK_Z,
  TK_0, TK_1, TK_2, TK_3, TK_4, TK_5, TK_6, TK_7, TK_8, TK_9,
  TK_KP_0, TK_KP_1, TK_KP_2, TK_KP_3, TK_KP_4, TK_KP_5, TK_KP_6, TK_KP_7, TK_KP_8, TK_KP_9,
  TK_LEFT, TK_RIGHT, TK_UP, TK_DOWN, TK_SPACE, TK_ESCAPE, TK_ENTER, TK_KP_ENTER, TK_TAB,
  TK_BACKSPACE, TK_LSHIFT, TK_RSHIFT, TK_LCTRL, TK_RCTRL, TK_LALT, TK_RALT,
  TK_COUNT
};

enum TitanMouseButton { MOUSE_LEFT, MOUSE_MIDDLE, MOUSE_RIGHT, MOUSE_COUNT };

// Ordered shortcuts share one namespace across keyboard symbols and mouse.
enum {
  TB_LEFT = TK_COUNT + MOUSE_LEFT, TB_MIDDLE = TK_COUNT + MOUSE_MIDDLE,
  TB_RIGHT = TK_COUNT + MOUSE_RIGHT, TB_COUNT = TK_COUNT + MOUSE_COUNT
};

// Edges accumulate until the next tick. A tap can set both with held == 0.
typedef struct {
  uint8_t held, pressed, released;
} TitanButton;

// Borrowed for one live simulation tick. No pointers into the window/backend.
// Incompatible changes require versioning both the engine state and game API.
typedef struct {
  TitanButton keys[TK_COUNT], mouse[MOUSE_COUNT];
  // Layout-aware shortcuts, distinct symbols/buttons in order of last press.
  // Unlike physical positions these follow the user's keyboard layout.
  uint8_t symbols[TB_COUNT];
  int symbol_count;
  // Latest position, not the location of each edge. Same full drawable in
  // pixels as game_draw, origin top left, +Y down. Coordinates are unclamped;
  // use mouse_inside for hover (false outside or without a valid viewport).
  int width, height;
  float mouse_x, mouse_y;
  int mouse_inside;
  // Focus loss cancels pending presses and releases held buttons and keys.
  int focus_lost;
} TitanInput;

#endif
