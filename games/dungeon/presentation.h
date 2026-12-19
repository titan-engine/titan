#ifndef TITAN_DUNGEON_PRESENTATION_H
#define TITAN_DUNGEON_PRESENTATION_H

#include "room.h"
#include "src/audio/audio.h"

// Use the same fit for the camera and for viewport_world on mouse input.
#define DUNGEON_VIEW_WIDTH 28.0f
#define DUNGEON_VIEW_HEIGHT 18.0f

void dungeon_draw(const Room *room, int width, int height, int paused);
void dungeon_crosshair(Vec2 target);
void dungeon_sound(AudioMixer *audio, const Room *room, RoomEvents events);
void dungeon_music(AudioMixer *audio, const Room *room, RoomEvents events);

#endif
