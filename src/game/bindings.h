#ifndef TITAN_GAME_BINDINGS_H
#define TITAN_GAME_BINDINGS_H

#include "src/input.h"

// Inline data only: each game's copy survives unloading its code image.
typedef struct {
  char action[16];
  uint8_t primary, alternate;
} Binding;

int bindings_load(Binding *out, const Binding *defaults, int count, const char *path);
const char *binding_label(const Binding *binding);

// Games group continuous actions first. Only these claim physical positions;
// one-shot actions match layout symbols in the ordered press list instead.
static inline int bindings_use_position(const Binding *bindings, int continuous, int key) {
  if (key <= TK_NONE || key >= TK_COUNT)
    return 0;
  for (int i = 0; i < continuous; i++)
    if (bindings[i].primary == key || bindings[i].alternate == key)
      return 1;
  return 0;
}

static inline const TitanButton *binding_button(const TitanInput *input, int code) {
  return code < TK_COUNT ? &input->keys[code] : &input->mouse[code - TK_COUNT];
}

static inline int binding_held(const TitanInput *input, Binding b) {
  return binding_button(input, b.primary)->held || binding_button(input, b.alternate)->held;
}

// One bit per source, so releasing an alternate cannot re-arm a button
// held through pause. A tap can set both pressed and released in one step.
typedef struct {
  int held, pressed, released;
} BindingState;

static inline BindingState binding_state(const TitanInput *input, Binding b) {
  const TitanButton *first = binding_button(input, b.primary);
  const TitanButton *second = binding_button(input, b.alternate);
  return (BindingState){
    first->held | (second->held << 1),
    first->pressed | (second->pressed << 1),
    first->released | (second->released << 1),
  };
}

// One-based rank lets competing choices use the latest press across devices.
static inline int binding_press(const TitanInput *input, Binding b) {
  for (int i = input->symbol_count - 1; i >= 0; i--)
    if (input->symbols[i] == b.primary || input->symbols[i] == b.alternate)
      return i + 1;
  return 0;
}

#endif
