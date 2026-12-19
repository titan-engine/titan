#include "presentation.h"

// A struck bell and its short, slightly sharp upper partial.
static void bell(AudioMixer *m, float hz, float delay) {
  audio_play(m, &(AudioTone){hz, hz, 0.88f, .gain=0.13f, .delay=delay});
  audio_play(m, &(AudioTone){hz*2.03f, hz*2, 0.27f, .gain=0.05f, .delay=delay});
}

void dungeon_sound(AudioMixer *audio, const Room *room, RoomEvents events) {
  if (events.fired) {
    float pan = 0.5f * room->player.x / ROOM_X;
    audio_play(audio, &(AudioTone){820, 320, 0.10f, .gain=0.10f, .noise=0.14f, .pan=pan});
    audio_play(audio, &(AudioTone){290, 120, 0.13f, .gain=0.11f, .pan=pan});
  }

  // Track the nearest discharge instead of scheduling a long warning tone:
  // killing a sentry in mid-windup cuts the sound as well as the beams.
  float charge = 0;
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    const RoomEnemy *enemy = &room->enemies[i];
    unsigned bit = 1u << i;
    float pan = 0.72f * enemy->pos.x / ROOM_X;
    if (room->phase == ROOM_FIGHT && enemy->hp && enemy->kind == ROOM_SENTRY &&
        enemy->cooldown <= ROOM_WINDUP_TICKS) {
      charge = fmaxf(charge, 1 - (float)enemy->cooldown / ROOM_WINDUP_TICKS);
      if (enemy->cooldown == ROOM_WINDUP_TICKS)
        audio_play(audio, &(AudioTone){220, 440, 0.12f, .gain=0.12f, .pan=pan});
    }
    if (events.volleys & bit) {
      audio_play(audio, &(AudioTone){165, 42, 0.40f, .gain=0.24f, .noise=0.27f, .pan=pan});
      audio_play(audio, &(AudioTone){530, 90, 0.31f, .gain=0.15f, .noise=0.75f, .pan=pan});
    }
    if (events.hits & bit)
      audio_play(audio, &(AudioTone){1300, 170, 0.08f, .gain=0.17f, .noise=0.72f, .pan=pan});
    if (events.kills & bit) {
      audio_play(audio, &(AudioTone){210, 45, 0.34f, .gain=0.22f, .noise=0.46f, .pan=pan});
      audio_play(audio, &(AudioTone){1175, 880, 0.29f, .gain=0.08f, .pan=pan, .delay=0.05f});
    }
  }
  const RoomEnemy *boss = &room->enemies[0];
  if (boss->kind == ROOM_CROWN) {
    CrownPattern p = crown_pattern(boss->hp);
    if (room->phase == ROOM_FIGHT && boss->cooldown <= p.windup)
      charge = 1 - (float)boss->cooldown / p.windup;
    if (events.locked) {
      audio_play(audio, &(AudioTone){110, 220*p.phase, 0.21f, .gain=0.19f});
      if (p.brands)
        audio_play(audio, &(AudioTone){1175, 880, 0.16f, .gain=0.13f, .delay=0.11f});
    }
    if (p.brands && events.volleys)
      audio_play(audio, &(AudioTone){94, 37, 0.64f, .gain=0.32f, .noise=0.3f});
    if (events.shattered) {
      audio_play(audio, &(AudioTone){148, 32, 0.65f, .gain=0.28f, .noise=0.52f});
      bell(audio, 740, 0.06f);
      bell(audio, 1175, 0.18f);
      if (events.opened) {
        bell(audio, 1480, 0.33f);
        bell(audio, 1760, 0.50f);
      }
    }
  }
  audio_drone(audio, 220 + 440*charge*charge, 0.09f*charge, 0.12f);

  if (events.hurt) {
    audio_play(audio, &(AudioTone){360, 65, 0.24f, .gain=0.32f, .noise=0.55f});
    audio_play(audio, &(AudioTone){103, 38, 0.45f, .gain=0.28f, .delay=0.08f});
  }
  if (events.opened) {
    bell(audio, 587, 0);
    bell(audio, 880, 0.15f);
  }
  if (events.won) {
    bell(audio, 440, 0);
    bell(audio, 587, 0.12f);
    bell(audio, 740, 0.24f);
    bell(audio, 1175, 0.42f);
  }
  if (events.lost) {
    bell(audio, 294, 0);
    bell(audio, 220, 0.22f);
    bell(audio, 147, 0.46f);
  }
}
