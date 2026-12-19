#ifndef TITAN_GAME_MIGRATION_H
#define TITAN_GAME_MIGRATION_H

#include "game.h"

// Optional hot-only export, separate from the required game API. Both images
// must advertise the same ordered pair and agree on a pointer-free snapshot.
// Bump the symbol suffix for changes to this contract.
typedef struct {
  uint64_t from, to;
  size_t snapshot_size;
  // Live image: read only. Return zero to reject.
  int (*save)(const Game *game, void *snapshot);
  // Candidate: build a fully independent owner, or clean up and return NULL.
  // Neither hook may retain borrowed data, call imports or change live resources.
  Game *(*restore)(const void *snapshot, const TitanAllocator *allocator);
} GameMigrationV1;

// Fill a caller-owned table at runtime, like the generated module queries.
// Avoid static function-pointer relocations in shared images on TinyCC/ARM64.
typedef int GameMigrationQueryV1(size_t size, GameMigrationV1 *out);
extern GameMigrationQueryV1 titan_game_get_migration_v1;

#endif
