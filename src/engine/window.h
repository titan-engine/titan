#ifndef TITAN_WINDOW_H
#define TITAN_WINDOW_H

#include "engine.h"
#include "src/game/game.h"
#include "profile.h"

// Owned by EngineState, including across replacements of the engine image.
typedef struct Window Window;
Window *window_open(const WindowHint *hint);
void window_refresh_title(Window *window);
int window_frame(Window *window, Game *game, GameTrace *trace, Profile *profile);
void window_close(Window *window);

#endif
