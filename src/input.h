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

// Edges accumulate until the next tick. A tap can set both with held == 0.
typedef struct {
  uint8_t held, pressed, released;
} TitanButton;

// One mapped gamepad. Sticks are radial, +X right, +Y up, length <= 1.
// Triggers are 0..1 and also supply latched digital edges (LT/RT).
enum TitanPadButton {
  PAD_A, PAD_B, PAD_X, PAD_Y, PAD_START, PAD_BACK, PAD_LB, PAD_RB,
  PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_LT, PAD_RT, PAD_COUNT
};

typedef struct {
  TitanButton buttons[PAD_COUNT];
  float left_x, left_y, right_x, right_y, lt, rt;
  int connected, active; // Last input device, for prompts.
} TitanGamepad;

// Borrowed for one live simulation tick. No pointers into the window/backend.
// Incompatible changes require versioning both the engine state and game API.
typedef struct {
  TitanButton keys[TK_COUNT], mouse[MOUSE_COUNT];
  // Layout-aware shortcuts, distinct key symbols in order of last press.
  // Unlike physical positions these follow the user's keyboard layout.
  uint8_t symbols[TK_COUNT];
  int symbol_count;
  // Latest position, not the location of each edge. Same full drawable in
  // pixels as game_draw, origin top left, +Y down. Coordinates are unclamped;
  // use mouse_inside for hover (false outside or without a valid viewport).
  int width, height;
  float mouse_x, mouse_y;
  int mouse_inside, mouse_moved;
  TitanGamepad pad;
  // Focus loss cancels pending presses and releases held buttons and keys.
  int focus_lost;
} TitanInput;

#endif
