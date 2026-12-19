#ifndef TITAN_GAME_H
#define TITAN_GAME_H

#include "titan.h"
#include "src/audio/audio.h"
#include "src/input.h"
#include "src/titan_math.h"
#include <stdint.h>
#include <stdio.h>

#define GAME_HZ 120

typedef struct Game Game;

// Borrowed for one update. The engine owns the stream and supplies the
// one-based tick of the row to write. A null file means no recording.
typedef struct {
  FILE *file;
  uint64_t tick;
} GameTrace;

// Non-empty UTF-8 window title, borrowed until the game module unloads.
TITAN_API const char *game_title(void);
TITAN_API Game *game_create(const TitanAllocator *allocator, uint32_t seed);
TITAN_API void game_destroy(Game *game, const TitanAllocator *allocator);
// Optional live overrides, once before opening the window. Zero rejects startup.
TITAN_API int game_load_bindings(Game *game, const char *path);
// Bound physical positions take precedence over layout shortcuts.
TITAN_API int game_uses_position(const Game *game, int key);
TITAN_API uint64_t game_tick(Game *game, uint64_t step);
// Live play maps the borrowed snapshot to the same controls replay consumes.
// Both outputs are optional and borrowed for this step only.
TITAN_API void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace);
// Latest drawable pixel position (top left), or NULL outside the focused window.
// Return CURSOR_DRAWN only when the game drew its own pointer this frame.
typedef enum { CURSOR_SYSTEM, CURSOR_DRAWN } GameCursor;
TITAN_API GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer);

// Called before the first step. Return a positive output version and set *seed
// (zero omits it from the header), or return zero to disable both modes.
TITAN_API int game_trace_format(const Game *game, uint32_t *seed);
// One borrowed, NUL-terminated input line without LF. Return one after
// simulating and writing one row, or zero without stepping on invalid input.
TITAN_API int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace);

#endif
