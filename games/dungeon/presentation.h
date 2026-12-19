#ifndef TITAN_DUNGEON_PRESENTATION_H
#define TITAN_DUNGEON_PRESENTATION_H

#include "room.h"
#include "src/audio/audio.h"

// Use the same fit for the camera and for viewport_world on mouse input.
#define DUNGEON_VIEW_WIDTH 28.0f
#define DUNGEON_VIEW_HEIGHT 18.0f

enum BurstKind { ICE_SPARKS, FIRE_SPARKS, STRIKE, HOUND_DEATH, SENTRY_DEATH, HURT, FALL };
typedef struct {
  Vec2 pos, direction;
  enum BurstKind kind;
  int age, duration; // Fixed steps, not rendered frames.
} DungeonBurst;

typedef struct {
  DungeonBurst bursts[24];
  int count;
} DungeonEffects;

void dungeon_draw(const Room *room, const DungeonEffects *effects, int width, int height, int paused, int shake);
void dungeon_crosshair(Vec2 target);
void dungeon_sound(AudioMixer *audio, const Room *room, RoomEvents events);

#endif
