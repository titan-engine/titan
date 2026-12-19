#ifndef TITAN_GAMEPAD_H
#define TITAN_GAMEPAD_H

#include "src/input.h"
#include <SDL2/SDL_events.h>

// Owned by Window, not by a reloadable image or a game.
typedef struct {
  SDL_GameController *handle;
  SDL_JoystickID id;
  int scan, armed;
} Gamepad;

void gamepad_close(Gamepad *device);
void gamepad_event(Gamepad *device, TitanInput *input, const SDL_Event *event);
void gamepad_sample(Gamepad *device, TitanInput *input, int focused);

#endif
