#ifndef TITAN_WINDOW_H
#define TITAN_WINDOW_H

#include "engine.h"
#include "src/game/game.h"
#include "profile.h"

enum { MIN_QUEUE_FRAMES = 512, MAX_QUEUE_FRAMES = 8192 };
enum { MIN_CATCH_UP_MS = 10, MAX_CATCH_UP_MS = 250 };

// Owned by EngineState, including across replacements of the engine image.
typedef struct Window Window;
Window *window_open(const WindowHint *hint, uint32_t audio_queue_frames, uint32_t catch_up_ms);
void window_refresh_title(Window *window);
int window_frame(Window *window, Game *game, GameTrace *trace, Profile *profile);
void window_close(Window *window);

#endif
