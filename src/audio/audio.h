#ifndef TITAN_AUDIO_H
#define TITAN_AUDIO_H

#include "titan.h"

#ifndef TITAN_AUDIO_STATE_VERSION
#define TITAN_AUDIO_STATE_VERSION 2
#endif

typedef struct AudioMixer AudioMixer;

enum { AUDIO_RATE = 48000, AUDIO_CHANNELS = 2 };

// audio_play, audio_play_music and audio_drone ignore the entire command
// if any parameter is non-finite or out of range. Frequencies are 0 to
// AUDIO_RATE/2 Hz; gain and noise are 0 to 1. All endpoints are included.
//
// A decaying pitch sweep blended with low-pass noise. Duration is one sample
// to 10 seconds, delay is 0 to 10 seconds, pan is -1 (left) to 1 (right).
// Copied on submission.
typedef struct {
  float start_hz, end_hz, duration;
  float gain, noise, pan, delay;
} AudioTone;

TITAN_API AudioMixer *audio_create(const TitanAllocator *allocator);
TITAN_API void audio_destroy(AudioMixer *mixer, const TitanAllocator *allocator);
TITAN_API void audio_reset(AudioMixer *mixer);
TITAN_API void audio_play(AudioMixer *mixer, const AudioTone *tone);
// A separate pool with the same tone format. Music never steals effect
// voices or changes their noise sequence. Stop cancels delayed notes and
// releases sounding notes over 10 ms without affecting later submissions.
TITAN_API void audio_play_music(AudioMixer *mixer, const AudioTone *tone);
TITAN_API void audio_stop_music(AudioMixer *mixer);
// One sustained voice. Pitch and gain ramp without restarting it. Noise
// blends from a sine (0) to layered turbulence (1), with hz setting its rate.
TITAN_API void audio_drone(AudioMixer *mixer, float hz, float gain, float noise);
// Interleaved float stereo. The caller owns the output buffer and device.
TITAN_API void audio_mix(AudioMixer *mixer, float *output, size_t frames);

#endif
