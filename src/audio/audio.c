#include "audio.h"

#include <math.h>
#include <stdint.h>

#define TAU 6.283185307f

typedef struct {
  float phase, filtered;
} Oscillator;

typedef struct {
  Oscillator osc;
  AudioTone tone;
  int sample, length, release;
} Voice;

enum { VOICES = 24, RELEASE = AUDIO_RATE / 100 };

typedef struct {
  Voice voices[VOICES];
  unsigned next;
  uint32_t seed;
  int remaining; // Upper bound on frames until this bank is idle.
} Bank;

struct AudioMixer {
  Bank effects, music;
  Oscillator drone;
  float hz, gain, target_hz, target_gain, noise;
};

AudioMixer *audio_create(const TitanAllocator *allocator) {
  AudioMixer *m = allocator->allocate(sizeof(*m));
  if (m)
    audio_reset(m);
  return m;
}

void audio_destroy(AudioMixer *m, const TitanAllocator *allocator) {
  allocator->release(m);
}

void audio_reset(AudioMixer *m) {
  *m = (AudioMixer){.effects={.seed=42}, .music={.seed=73}};
}

// Positive range checks also reject NaN before it can enter oscillator state.
static int valid_hz(float hz) {
  return hz >= 0 && hz <= AUDIO_RATE / 2;
}

static int valid_levels(float gain, float noise) {
  return gain >= 0 && gain <= 1 && noise >= 0 && noise <= 1;
}

static void play(Bank *m, const AudioTone *tone) {
  if (!(valid_hz(tone->start_hz) && valid_hz(tone->end_hz) &&
        valid_levels(tone->gain, tone->noise) && tone->pan >= -1 && tone->pan <= 1 &&
        tone->duration >= 1.0f / AUDIO_RATE && tone->duration <= 10 &&
        tone->delay >= 0 && tone->delay <= 10))
    return;
  // Reuse idle slots first, then steal round-robin when the pool is full.
  for (int i = 0; i < VOICES; i++) {
    unsigned slot = (m->next + i) % VOICES;
    if (m->voices[slot].sample >= m->voices[slot].length) {
      m->next = slot;
      break;
    }
  }
  Voice *v = &m->voices[m->next];
  m->next = (m->next + 1) % VOICES;
  *v = (Voice){.tone = *tone, .sample = -(int)(tone->delay * AUDIO_RATE),
               .length = (int)(tone->duration * AUDIO_RATE)};
  if (v->length - v->sample > m->remaining)
    m->remaining = v->length - v->sample;
}

void audio_play(AudioMixer *m, const AudioTone *tone) {
  play(&m->effects, tone);
}

void audio_play_music(AudioMixer *m, const AudioTone *tone) {
  play(&m->music, tone);
}

void audio_stop_music(AudioMixer *m) {
  for (int i = 0; i < VOICES; i++) {
    Voice *v = &m->music.voices[i];
    if (v->sample <= 0)
      v->sample = v->length;
    else if (v->sample < v->length && !v->release)
      v->release = RELEASE;
  }
  if (m->music.remaining > RELEASE)
    m->music.remaining = RELEASE;
}

void audio_drone(AudioMixer *m, float hz, float gain, float noise) {
  if (!valid_hz(hz) || !valid_levels(gain, noise))
    return;
  m->target_hz = hz;
  m->target_gain = gain;
  m->noise = noise;
}

static float synth(Bank *m, Oscillator *osc, float hz, float noise) {
  osc->phase += hz / AUDIO_RATE;
  osc->phase -= floorf(osc->phase);
  m->seed = 1664525u * m->seed + 1013904223u;
  float white = (m->seed >> 8) / 8388608.0f - 1;
  float filter = fminf(1, (fabsf(hz) + 35) * 0.00055f);
  osc->filtered += filter * (white - osc->filtered);
  return (1-noise) * sinf(TAU * osc->phase) + noise * 2 * osc->filtered;
}

// Interpolate between random knots rather than filtering white noise with a
// long high-frequency tail. Wrap on the same boundary as the sustained phase.
static float knot(unsigned index, unsigned scale) {
  uint32_t v = index % (1024 * scale) + scale * 7919u;
  v ^= v >> 16;
  v *= 0x7feb352du;
  v ^= v >> 15;
  v *= 0x846ca68bu;
  v ^= v >> 16;
  return (v >> 8) / 8388608.0f - 1;
}

static float smooth_noise(float phase, unsigned scale) {
  float t = phase * scale;
  unsigned i = (unsigned)t;
  float u = t - i;
  u = u*u*(3 - 2*u);
  return (1-u)*knot(i, scale) + u*knot(i+1, scale);
}

static float sustain(AudioMixer *m) {
  m->gain += (m->target_gain - m->gain) * 0.002f;
  m->hz += (m->target_hz - m->hz) * 0.002f;
  float phase = m->drone.phase + fabsf(m->hz) / AUDIO_RATE;
  if (phase >= 1024)
    phase = fmodf(phase, 1024);
  m->drone.phase = phase;
  float texture = 0.60f*smooth_noise(phase, 5) + 0.28f*smooth_noise(phase, 10)
                + 0.12f*smooth_noise(phase, 23);
  // Remove subsonic drift (~30 Hz) so it doesn't eat the mixer's headroom.
  m->drone.filtered += 0.004f * (texture - m->drone.filtered);
  texture -= m->drone.filtered;
  if (m->noise == 1)
    return m->gain * texture;
  float tone = sinf(TAU * (phase - floorf(phase)));
  return m->gain * ((1-m->noise)*tone + m->noise*texture);
}

static float limit(float sample) {
  return sample / (1 + fabsf(sample));
}

static void mix_bank(Bank *m, float *left, float *right) {
  if (!m->remaining)
    return;
  m->remaining--;
  for (int j = 0; j < VOICES; j++) {
    Voice *v = &m->voices[j];
    if (v->sample >= v->length)
      continue;
    int n = v->sample++;
    if (n < 0)
      continue;
    const AudioTone *tone = &v->tone;
    float remaining = 1 - (float)n / v->length;
    float envelope = remaining * remaining;
    float hz = tone->end_hz + (tone->start_hz - tone->end_hz) * envelope;
    float attack = fminf(1, n / 96.0f);
    float value = tone->gain * attack * envelope * synth(m, &v->osc, hz, tone->noise);
    if (v->release) {
      value *= (float)v->release / RELEASE;
      if (!--v->release)
        v->sample = v->length;
    }
    *left += value * (1 - tone->pan);
    *right += value * (1 + tone->pan);
  }
}

void audio_mix(AudioMixer *m, float *output, size_t frames) {
  for (size_t i = 0; i < frames; i++) {
    float left = sustain(m);
    float right = left;
    mix_bank(&m->effects, &left, &right);
    mix_bank(&m->music, &left, &right);
    *output++ = limit(left);
    *output++ = limit(right);
  }
}
