#include "game.h"
#include "presentation.h"
#include "src/viewport.h"

_Static_assert(GAME_HZ == ROOM_HZ, "one room step per engine tick");

const char *game_title(void) {
  return "Ember Vault";
}

Game *game_create(const TitanAllocator *allocator, uint32_t seed) {
  (void)seed;
  Game *game = allocator->allocate(sizeof(*game));
  if (!game)
    return NULL;
  *game = (Game){0};
  room_start(&game->room);
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
  allocator->release(game);
}

uint64_t game_tick(Game *game, uint64_t step) {
  game->ticks += step;
  return game->ticks;
}

void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)dt;
  (void)trace;
  int pause = 0, retry = 0;
  for (int i = 0; i < input->symbol_count; i++) {
    switch (input->symbols[i]) {
    case TK_ESCAPE: case TK_P: pause = 1; break;
    case TK_R: retry = 1; break;
    }
  }

  const TitanButton *fire = &input->mouse[MOUSE_LEFT];
  if (!fire->held || fire->released)
    game->wait_for_release = 0;
  // Focus loss wins even if a click or shortcut arrived on refocus in this tick.
  if (input->focus_lost || (pause && !retry)) {
    game->paused = input->focus_lost || !game->paused;
    game->wait_for_release = fire->held;
    if (game->paused && audio)
      audio_reset(audio);
    return;
  }
  if (retry) {
    game->paused = 0;
    game->wait_for_release = fire->held;
  }
  if (game->paused)
    return;

  const TitanButton *keys = input->keys;
  RoomInput controls = {
    .move = {keys[TK_D].held - keys[TK_A].held, keys[TK_W].held - keys[TK_S].held},
    .restart = retry,
  };
  if (input->mouse_inside) {
    Vec2 pixel = v2(input->mouse_x, input->mouse_y);
    Vec2 cursor = viewport_world(input->width, input->height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, pixel);
    controls.aim = v2_sub(cursor, game->room.player);
    controls.fire = !game->wait_for_release && (fire->held || fire->pressed);
  }
  RoomEvents events = room_step(&game->room, &controls);
  if (audio) {
    if (events.restarted)
      audio_reset(audio);
    dungeon_sound(audio, &game->room, events);
  }
}

// Dungeon does not yet support recording or replay.
int game_trace_format(const Game *game, uint32_t *seed) {
  (void)game;
  (void)seed;
  return 0;
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  (void)game;
  (void)line;
  (void)dt;
  (void)trace;
  return 0;
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer) {
  dungeon_draw(&game->room, width, height, game->paused);
  if (!pointer || game->paused || game->room.phase != ROOM_FIGHT)
    return CURSOR_SYSTEM;
  Vec2 target = viewport_world(width, height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT, *pointer);
  dungeon_crosshair(target);
  return CURSOR_DRAWN;
}
