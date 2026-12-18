#include "flight.h"

#include <math.h>

// Sound design belongs to the game. The mixer only sees numeric parameters,
// never a reference to a rock, a ship, or a function in this module.
void flight_sound(AudioMixer *m, const Flight *f, FlightEvents events) {
  // Throttle changes the pressure of the burn, not a motor's pitch. Small
  // maneuvering jets vent a brighter puff, especially with the main drive off.
  float drive = f->thrust;
  float jets = fminf(1, fabsf(f->yaw_jet) + fabsf(f->brake_right) + fabsf(f->brake_forward));
  float gain = f->phase == FLYING ? 0.11f*drive + 0.05f*jets : 0;
  audio_drone(m, 48 + 115*jets*(1-drive), gain, 1);
  if (events.ignited)
    audio_play(m, &(AudioTone){126, 40, 0.16f, .gain=0.15f, .noise=0.42f});

  if (events.fired)
    audio_play(m, &(AudioTone){960, 125, 0.13f, .gain=0.15f, .noise=0.12f});
  if (events.damage) {
    audio_play(m, &(AudioTone){170, 34, 0.42f, .gain=0.40f, .noise=0.45f});
    audio_play(m, &(AudioTone){2100, 110, 0.13f, .gain=0.15f, .noise=0.96f});
  }
  for (int i = 0; i < f->rock_count; i++) {
    unsigned bit = 1u << i;
    if (!((events.hits | events.destroyed) & bit))
      continue;
    float pan = 0.65f * f->rocks[i].body.x / FIELD_X;
    if (events.hits & bit)
      audio_play(m, &(AudioTone){540, 95, 0.09f, .gain=0.18f, .noise=0.76f, .pan=pan});
    if (events.destroyed & bit) {
      audio_play(m, &(AudioTone){115, 32, 0.58f, .gain=0.32f, .noise=0.55f, .pan=pan});
      audio_play(m, &(AudioTone){830, 65, 0.38f, .gain=0.24f, .noise=1, .pan=pan});
    }
  }
  if (events.pickups) {
    audio_play(m, &(AudioTone){660, 660, 0.19f, .gain=0.15f});
    audio_play(m, &(AudioTone){990, 990, 0.26f, .gain=0.13f, .delay=0.08f});
    if (events.bay_opened || f->phase == RECOVERED)
      audio_play(m, &(AudioTone){1320, 1320, 0.5f, .gain=0.12f, .delay=0.18f});
  }
  if (events.too_fast)
    audio_play(m, &(AudioTone){340, 175, 0.22f, .gain=0.12f});
  if (events.docked) {
    audio_play(m, &(AudioTone){440, 440, 0.5f, .gain=0.12f, .delay=0.08f});
    audio_play(m, &(AudioTone){660, 660, 0.5f, .gain=0.12f, .delay=0.18f});
    audio_play(m, &(AudioTone){130, 40, 0.24f, .gain=0.24f, .noise=0.38f, .delay=DOCK_LOCK});
    audio_play(m, &(AudioTone){880, 880, 0.5f, .gain=0.12f, .delay=DOCK_LOCK+0.05f});
  }
}
