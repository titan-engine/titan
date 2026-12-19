#ifndef TITAN_DUNGEON_PRESENTATION_H
#define TITAN_DUNGEON_PRESENTATION_H

#include "room.h"
#include "src/audio/audio.h"
#include "src/particles.h"
#include <stdint.h>

// Use the same fit for the camera and for viewport_world on mouse input.
#define DUNGEON_VIEW_WIDTH 28.0f
#define DUNGEON_VIEW_HEIGHT 18.0f

static const Vec2 braziers[] = {
  {-6, -7.4f}, {6, 7.4f}, {12.4f, -3}, {-12.4f, 3},
  {6, -7.4f}, {-6, 7.4f}, {-12.4f, -3}, {12.4f, 3},
};
enum { BRAZIERS = sizeof(braziers)/sizeof(braziers[0]), EMBERS = 72 };

typedef struct {
  Particle slots[EMBERS];
  int next;
  uint32_t rng;
} Embers;

void dungeon_draw(const Room *room, const Embers *embers, int width, int height, int paused);
void dungeon_crosshair(Vec2 target);
void dungeon_sound(AudioMixer *audio, const Room *room, RoomEvents events);

#endif
