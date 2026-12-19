#ifndef TITAN_INPUT_STATE_H
#define TITAN_INPUT_STATE_H

#include "src/input.h"

static inline void input_button(TitanButton *button, int down) {
  if (down && !button->held)
    button->pressed = 1;
  if (!down && button->held)
    button->released = 1;
  button->held = down;
}

static inline void input_key(TitanInput *input, enum TitanKey key, enum TitanKey symbol, int down) {
  if (key != TK_NONE) {
    if (down && input->keys[key].held)
      return;
    input_button(&input->keys[key], down);
  }
  if (!down || symbol == TK_NONE)
    return;
  // Coalesce repeated taps without losing the order of competing shortcuts.
  int i = 0;
  while (i < input->symbol_count && input->symbols[i] != symbol)
    i++;
  if (i == input->symbol_count)
    input->symbol_count++;
  for (; i + 1 < input->symbol_count; i++)
    input->symbols[i] = input->symbols[i + 1];
  input->symbols[i] = symbol;
}

static inline void input_pointer(TitanInput *input, int x, int y, int window_w, int window_h,
                                 int drawable_w, int drawable_h, int mouse_focus) {
  input->width = window_w > 0 ? drawable_w : 0;
  input->height = window_h > 0 ? drawable_h : 0;
  input->mouse_x = window_w > 0 ? (float)x * drawable_w / window_w : 0;
  input->mouse_y = window_h > 0 ? (float)y * drawable_h / window_h : 0;
  input->mouse_inside = mouse_focus && drawable_w > 0 && drawable_h > 0 &&
                        x >= 0 && x < window_w && y >= 0 && y < window_h;
}

static inline void input_cancel_pad(TitanGamepad *pad) {
  pad->left_x = pad->left_y = pad->right_x = pad->right_y = pad->lt = pad->rt = 0;
  for (int i = 0; i < PAD_COUNT; i++) {
    input_button(&pad->buttons[i], 0);
    pad->buttons[i].pressed = 0;
  }
}

static inline void input_focus_lost(TitanInput *input) {
  input_cancel_pad(&input->pad);
  input->mouse_moved = 0;
  input->focus_lost = 1;
  input->symbol_count = 0;
  for (int i = 0; i < TK_COUNT; i++) {
    input_button(&input->keys[i], 0);
    input->keys[i].pressed = 0;
  }
  for (int i = 0; i < MOUSE_COUNT; i++) {
    input_button(&input->mouse[i], 0);
    input->mouse[i].pressed = 0;
  }
}

static inline void input_consumed(TitanInput *input) {
  input->focus_lost = 0;
  input->mouse_moved = 0;
  for (int i = 0; i < PAD_COUNT; i++)
    input->pad.buttons[i].pressed = input->pad.buttons[i].released = 0;
  input->symbol_count = 0;
  for (int i = 0; i < TK_COUNT; i++)
    input->keys[i].pressed = input->keys[i].released = 0;
  for (int i = 0; i < MOUSE_COUNT; i++)
    input->mouse[i].pressed = input->mouse[i].released = 0;
}

#endif
