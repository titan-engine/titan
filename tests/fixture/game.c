// Headless build fixture: a distinct counter with no physics dependency.
#include "src/game/migration.h"

#define COUNTER_V1 0xF001
#define COUNTER_V2 0xF002

struct Game {
#if TITAN_GAME_STATE_VERSION != COUNTER_V1
  uint64_t stride;
#endif
  uint64_t ticks;
};

const char *game_title(void) {
  return "Counter";
}

Game *game_create(const TitanAllocator *allocator, uint32_t seed) {
  (void)seed;
  Game *game = allocator->allocate(sizeof(*game));
  if (game) {
    game->ticks = 0;
#if TITAN_GAME_STATE_VERSION != COUNTER_V1
    game->stride = 11;
#endif
  }
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
#ifdef TITAN_HOT
  fprintf(stderr, "Destroy counter %x at %llu.\n", (unsigned)TITAN_GAME_STATE_VERSION,
          (unsigned long long)game->ticks);
#endif
  allocator->release(game);
}

#ifdef TITAN_HOT
#if TITAN_GAME_STATE_VERSION == COUNTER_V1
static int save_counter(const Game *game, void *snapshot) {
  *(uint64_t *)snapshot = game->ticks;
  return 1;
}
#else
#ifdef FIXTURE_FAIL_ALLOC
static void *fail_allocate(size_t size) {
  (void)size;
  return NULL;
}
#endif

static Game *restore_counter(const void *snapshot, const TitanAllocator *allocator) {
  TitanAllocator local = *allocator;
#ifdef FIXTURE_FAIL_ALLOC
  local.allocate = fail_allocate;
#endif
  Game *game = game_create(&local, 0);
  if (game)
    game->ticks = *(const uint64_t *)snapshot;
  return game;
}

#endif

int titan_game_get_migration_v1(size_t size, GameMigrationV1 *out) {
  if (size != sizeof(*out) || !out)
    return 0;
  out->snapshot_size = sizeof(uint64_t);
  out->from = COUNTER_V1;
#ifdef FIXTURE_WRONG_PAIR
  out->from = 0xF000;
#endif
#if TITAN_GAME_STATE_VERSION == COUNTER_V1
  out->to = COUNTER_V2;
  out->save = save_counter;
#else
  out->to = TITAN_GAME_STATE_VERSION;
  out->restore = restore_counter;
#endif
  return 1;
}
#endif

uint64_t game_tick(Game *game, uint64_t step) {
#if TITAN_GAME_STATE_VERSION != COUNTER_V1
  game->ticks += game->stride * step;
#else
  game->ticks += 7 * step;
#endif
  return game->ticks;
}

void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)game;
  (void)input;
  (void)dt;
  (void)trace;
  if (audio)
    audio_reset(audio);
}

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
  (void)game;
  (void)width;
  (void)height;
  (void)pointer;
  return CURSOR_SYSTEM;
}
