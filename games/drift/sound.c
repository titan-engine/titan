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
  if (events.purchased) {
    audio_play(m, &(AudioTone){270, 110, 0.12f, .gain=0.16f, .noise=0.32f});
    audio_play(m, &(AudioTone){660, 990, 0.22f, .gain=0.12f, .delay=0.08f});
  } else if (events.selection_changed) {
    audio_play(m, &(AudioTone){540, f->selected ? 810 : 360, 0.08f, .gain=0.09f});
  }
  if (events.ignited)
    audio_play(m, &(AudioTone){126, 40, 0.16f, .gain=0.15f, .noise=0.42f});

  if (events.switched) {
    float pitch = 320 + 90*f->weapon;
    audio_play(m, &(AudioTone){pitch, pitch*1.5f, 0.09f, .gain=0.09f});
  }
  // Short ascending pulses stop naturally if the pilot cancels the charge.
  if (events.charged) {
    audio_play(m, &(AudioTone){1320, 1320, 0.24f, .gain=0.11f});
    audio_play(m, &(AudioTone){1980, 1980, 0.19f, .gain=0.06f});
  } else if (events.charging) {
    float pitch = 160 + 550*f->charge;
    audio_play(m, &(AudioTone){pitch, pitch*1.4f, 0.15f, .gain=0.09f});
  }
  if (events.fired) {
    switch (f->weapon) {
    case SCATTER:
      audio_play(m, &(AudioTone){190, 43, 0.32f, .gain=0.26f, .noise=0.46f});
      audio_play(m, &(AudioTone){2000, 160, 0.14f, .gain=0.19f, .noise=0.96f});
      break;
    case LASER:
      audio_play(m, &(AudioTone){340, 310, 0.21f, .gain=0.09f});
      audio_play(m, &(AudioTone){680, 630, 0.16f, .gain=0.05f, .noise=0.2f});
      break;
    case RAIL:
      audio_play(m, &(AudioTone){2600, 140, 0.18f, .gain=0.19f, .noise=0.22f});
      audio_play(m, &(AudioTone){132, 28, 0.53f, .gain=0.32f, .noise=0.25f});
      audio_play(m, &(AudioTone){850, 90, 0.36f, .gain=0.08f, .delay=0.08f});
      break;
    default:
      audio_play(m, &(AudioTone){960, 125, 0.13f, .gain=0.15f, .noise=0.12f});
    }
  }
  if (events.damage) {
    audio_play(m, &(AudioTone){170, 34, 0.42f, .gain=0.40f, .noise=0.45f});
    audio_play(m, &(AudioTone){2100, 110, 0.13f, .gain=0.15f, .noise=0.96f});
  }
  for (int i = 0; i < f->rock_count; i++) {
    uint64_t bit = UINT64_C(1) << i;
    if (!((events.hits | events.destroyed | events.pickups) & bit))
      continue;
    float pan = 0.65f * f->rocks[i].body.x / FIELD_X;
    enum RockKind kind = f->rocks[i].kind;
    if ((events.pickups & bit) && kind == RICH)
      audio_play(m, &(AudioTone){1650, 1980, 0.4f, .gain=0.11f, .delay=0.23f});
    if (events.hits & bit)
      audio_play(m, &(AudioTone){540, 95, 0.09f, .gain=0.18f, .noise=0.76f, .pan=pan});
    if (events.destroyed & bit) {
      if (kind == FRAGMENT) {
        audio_play(m, &(AudioTone){880, 230, 0.12f, .gain=0.15f, .noise=0.62f, .pan=pan});
        continue;
      }
      for (int j = 0; j < fragment_count(kind); j++)
        audio_play(m, &(AudioTone){720 + 180*j, 120, 0.17f, .gain=0.11f, .noise=0.46f,
                                   .pan=pan, .delay=0.07f*(j+1)});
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
