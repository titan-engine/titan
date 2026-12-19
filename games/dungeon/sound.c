#include "presentation.h"

// Ash Steps: eight bars in D minor. Positions in each bar count eighths.
// Read danger on the pulse so the layers can enter and leave in time.
static int danger(const Room *room) {
  if (room->invulnerable)
    return 2;
  for (int i = 0; i < ROOM_SHOTS; i++) {
    const RoomShot *s = &room->shots[i];
    if (s->life && s->hostile && v2_in_circle(room->player, s->pos, 4))
      return 2;
  }
  int active = room->cooldown > 0;
  for (int i = 0; i < ROOM_ENEMIES; i++) {
    const RoomEnemy *e = &room->enemies[i];
    if (!e->hp)
      continue;
    if (v2_in_circle(room->player, e->pos, 3.5f))
      return 2;
    if (v2_in_circle(room->player, e->pos, 6) ||
        (e->kind == ROOM_SENTRY && e->cooldown <= ROOM_WINDUP_TICKS))
      active = 1;
  }
  return active;
}

static float pitch(int semitones) {
  return 73.4162f * exp2f(semitones / 12.0f); // D2
}

void dungeon_music(AudioMixer *audio, const Room *room, RoomEvents events) {
  if (events.opened || events.lost || events.won)
    audio_stop_music(audio); // Leave the cadence to the door and result bells.
  if (room->phase != ROOM_FIGHT || !room->tick)
    return;

  // 100 bpm. The room clock freezes on pause and resets on retry. Never
  // enqueue missed notes on unmute or keep a timer in the reloadable image.
  enum { EIGHTH = ROOM_HZ * 30 / 100 };
  unsigned tick = room->tick - 1;
  if (tick % EIGHTH)
    return;
  unsigned step = tick / EIGHTH;
  int beat = step % 8;
  int level = danger(room);
  static const int roots[] = {0, -4, 3, -2, 0, 5, -4, -5};
  static const int thirds[] = {3, 4, 4, 4, 3, 3, 4, 5};
  unsigned bar = step / 8 % 8;
  int root = roots[bar];
  if (beat == 0 || beat == 4) {
    float bass = pitch(root);
    audio_play_music(audio, &(AudioTone){bass, bass, 1.55f, .gain=0.052f});
    audio_play_music(audio, &(AudioTone){bass*2, bass*2, 0.83f, .gain=0.024f});
  }

  // A glass mallet answered by a quieter echo on the opposite side.
  // Fill the rests with a lower counterline when the player engages.
  const int chord[] = {0, thirds[bar], 7, 12, 12 + thirds[bar]};
  static const int pattern[2][8] = {
    {2, 0, 1, 3, 2, 1, 4, 3},
    {3, 2, 1, 2, 0, 1, 2, 0},
  };
  int accent = beat == 0 || beat == 3 || beat == 6;
  if (accent || level) {
    int note = chord[pattern[bar % 2][beat]];
    float hz = pitch(root + note + (accent ? 24 : 12));
    float pan = beat % 2 ? -0.28f : 0.28f;
    float gain = accent ? 0.032f : 0.025f;
    audio_play_music(audio, &(AudioTone){hz, hz, 0.77f, .gain=gain, .pan=pan});
    audio_play_music(audio, &(AudioTone){hz*3.01f, hz*3, 0.13f, .gain=gain*0.32f, .pan=pan});
    if (accent)
      audio_play_music(audio, &(AudioTone){hz, hz, 0.58f, .gain=0.011f, .pan=-pan, .delay=0.45f});
  }

  // Low drum and syncopated brushed sixteenths under close threats.
  if (level == 2) {
    if (beat == 0 || beat == 3 || beat == 4 || beat == 7)
      audio_play_music(audio, &(AudioTone){128, 47, 0.29f, .gain=0.068f, .noise=0.04f});
    float gain = beat % 2 ? 0.014f : 0.007f;
    audio_play_music(audio, &(AudioTone){2700, 1350, 0.08f, .gain=gain, .noise=1, .delay=0.15f});
  }
}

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
