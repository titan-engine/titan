/// The most sounds that a [`Mixer`] plays at once.
const VOICES: usize = 32;

/// A mono sound, and how it should be played.
///
/// Sounds can be generated at compile time, such as this short beep:
///
/// ```
/// use titan_core::Sound;
///
/// const BEEP: Sound = Sound::new(&SAMPLES, 8000).with_volume(0.5);
///
/// /// A square wave of 400 Hz, for a tenth of a second.
/// const SAMPLES: [f32; 800] = {
///     let mut samples = [1.0; 800];
///     let mut i = 0;
///     while i < samples.len() {
///         if i % 20 >= 10 {
///             samples[i] = -1.0;
///         }
///         i += 1;
///     }
///     samples
/// };
/// ```
#[derive(Debug, Clone, Copy)]
pub struct Sound<'a> {
    samples: &'a [f32],
    sample_rate: u32,
    volume: f32,
    looping: bool,
}

impl<'a> Sound<'a> {
    /// Creates a sound from samples between -1 and 1, with `sample_rate` of them per second.
    ///
    /// It plays once, at full volume.
    ///
    /// # Panics
    ///
    /// Panics if the sample rate is 0. For a `const` or `static`, that is an error at compile
    /// time.
    pub const fn new(samples: &'a [f32], sample_rate: u32) -> Self {
        assert!(sample_rate > 0, "the sample rate must not be 0");
        Self {
            samples,
            sample_rate,
            volume: 1.0,
            looping: false,
        }
    }

    /// Returns the sound with a different volume, from 0 for silent to 1 for full volume.
    ///
    /// Volumes outside that range are clamped to it, and NaN is silent.
    pub const fn with_volume(mut self, volume: f32) -> Self {
        // Unlike `clamp`, this also turns NaN into 0.
        self.volume = if volume > 0.0 { volume.min(1.0) } else { 0.0 };
        self
    }

    /// Returns the sound, but repeating without a gap until it's stopped.
    pub const fn looping(mut self) -> Self {
        self.looping = true;
        self
    }
}

/// Plays sounds by mixing them into buffers that the backend provides.
///
/// It never allocates, locks or waits, so it can be used in a real-time audio callback.
#[derive(Debug)]
pub struct Mixer<'a> {
    voices: [Option<Voice<'a>>; VOICES],
    sample_rate: u32,
    channels: usize,
}

impl<'a> Mixer<'a> {
    /// Creates a mixer for an output with this many samples per second and channel.
    ///
    /// # Panics
    ///
    /// Panics if the sample rate or the number of channels is 0.
    pub const fn new(sample_rate: u32, channels: usize) -> Self {
        assert!(sample_rate > 0, "the sample rate must not be 0");
        assert!(channels > 0, "there must be at least one channel");
        Self {
            voices: [None; VOICES],
            sample_rate,
            channels,
        }
    }

    /// Starts playing `sound`, along with everything that is already playing.
    ///
    /// `group` is any number that [`stop`](Self::stop) can later be called with. Sounds that
    /// are never stopped separately can share one.
    ///
    /// Up to 32 sounds can play at once. Any more are ignored.
    pub fn play(&mut self, group: u32, sound: Sound<'a>) {
        if sound.samples.is_empty() {
            return;
        }
        if let Some(slot) = self.voices.iter_mut().find(|slot| slot.is_none()) {
            *slot = Some(Voice {
                group,
                sound,
                index: 0,
                fraction: 0,
            });
        }
    }

    /// Stops all sounds that were played with this `group`.
    pub fn stop(&mut self, group: u32) {
        for slot in &mut self.voices {
            if slot.as_ref().is_some_and(|voice| voice.group == group) {
                *slot = None;
            }
        }
    }

    /// Fills `buffer` with the next samples, continuing where the previous call ended.
    ///
    /// The samples are between -1 and 1. The channels are interleaved, starting with the first
    /// one, and all play the same. The buffer should have room for a sample in each of them.
    pub fn fill(&mut self, buffer: &mut [f32]) {
        for frame in buffer.chunks_mut(self.channels) {
            let mut mixed = 0.0;
            for slot in &mut self.voices {
                if let Some(voice) = slot {
                    mixed += voice.sample(self.sample_rate);
                    if !voice.advance(self.sample_rate) {
                        *slot = None;
                    }
                }
            }
            // Sounds can contain any floats, and `clamp` would keep NaN.
            let safe = if mixed.is_nan() { 0.0 } else { mixed };
            frame.fill(safe.clamp(-1.0, 1.0));
        }
    }
}

/// A sound that is being played.
#[derive(Debug, Clone, Copy)]
struct Voice<'a> {
    group: u32,
    sound: Sound<'a>,
    /// The current sample, which is always inside the sound.
    index: usize,
    /// How far to go towards the next sample, as a multiple of `1 / output_rate`.
    ///
    /// Whole numbers keep the position exact, however long the sound plays.
    fraction: u32,
}

impl Voice<'_> {
    /// Returns the value at the current position, blending the two samples around it.
    fn sample(&self, output_rate: u32) -> f32 {
        let samples = self.sound.samples;
        let current = samples[self.index];
        let next = match samples.get(self.index + 1) {
            Some(&next) => next,
            None if self.sound.looping => samples[0],
            None => 0.0,
        };
        let fraction = self.fraction as f32 / output_rate as f32;
        (current + (next - current) * fraction) * self.sound.volume
    }

    /// Moves on by one output sample. Returns whether there is anything left to play.
    fn advance(&mut self, output_rate: u32) -> bool {
        let rate = self.sound.sample_rate;
        self.index = self.index.saturating_add((rate / output_rate) as usize);
        // Adding first could overflow.
        let until_next = output_rate - self.fraction;
        let step = rate % output_rate;
        if step >= until_next {
            self.fraction = step - until_next;
            self.index = self.index.saturating_add(1);
        } else {
            self.fraction += step;
        }

        let length = self.sound.samples.len();
        if self.sound.looping {
            self.index %= length;
        }
        self.index < length
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Plays sounds on a new mono output and returns its first `N` samples.
    fn play<const N: usize>(sample_rate: u32, sounds: &[Sound<'_>]) -> [f32; N] {
        let mut mixer = Mixer::new(sample_rate, 1);
        for &sound in sounds {
            mixer.play(0, sound);
        }
        fill(&mut mixer)
    }

    fn fill<const N: usize>(mixer: &mut Mixer<'_>) -> [f32; N] {
        // The mixer has to overwrite whatever is in the buffer.
        let mut buffer = [9.0; N];
        mixer.fill(&mut buffer);
        buffer
    }

    #[test]
    fn mixes_sounds_that_end_at_different_times() {
        let long = Sound::new(&[0.5, 0.25, -0.5], 10);
        let short = Sound::new(&[0.25], 10);
        assert_eq!(play(10, &[long, short]), [0.75, 0.25, -0.5, 0.0, 0.0]);
        assert_eq!(play(10, &[]), [0.0; 5]);
    }

    #[test]
    fn plays_the_same_on_every_channel() {
        let mut mixer = Mixer::new(10, 2);
        mixer.play(0, Sound::new(&[0.5, -0.5], 10));
        assert_eq!(fill(&mut mixer), [0.5, 0.5, -0.5, -0.5, 0.0, 0.0]);
    }

    #[test]
    fn converts_sample_rates() {
        let sound = Sound::new(&[0.5, 1.0, -1.0], 10);
        // Going up blends neighbors, and fades out at the end.
        let up = [0.5, 0.75, 1.0, 0.0, -1.0, -0.5, 0.0, 0.0];
        assert_eq!(play(20, &[sound]), up);
        assert_eq!(play(5, &[sound]), [0.5, -1.0, 0.0]);
        // 1.5 samples per step.
        let sound = Sound::new(&[0.0, 0.25, 0.75, 1.0], 15);
        assert_eq!(play(10, &[sound]), [0.0, 0.5, 1.0, 0.0]);
    }

    #[test]
    fn loops_without_a_gap() {
        let sound = Sound::new(&[0.5, 1.0, 0.0], 10).looping();
        assert_eq!(play(10, &[sound]), [0.5, 1.0, 0.0, 0.5, 1.0, 0.0, 0.5]);
        // Between the last sample and the first one, the sound is halfway to the start.
        let up = [0.5, 0.75, 1.0, 0.5, 0.0, 0.25, 0.5, 0.75];
        assert_eq!(play(20, &[sound]), up);
        // The sound is shorter than a step.
        assert_eq!(play(2, &[sound]), [0.5, 0.0, 1.0, 0.5]);
    }

    #[test]
    fn buffer_sizes_make_no_difference() {
        let samples: Vec<f32> = (0..500).map(|i| (i as f32 * 0.3).sin()).collect();
        let sounds = [
            Sound::new(&samples, 44_100).with_volume(0.3),
            Sound::new(&samples, 8_000).with_volume(0.7),
            Sound::new(&samples[..77], 22_050).looping(),
            Sound::new(&samples[..10], 96_000).looping(),
        ];
        let start = || {
            let mut mixer = Mixer::new(48_000, 2);
            for sound in sounds {
                mixer.play(0, sound);
            }
            mixer
        };
        let expected: [f32; 6000] = fill(&mut start());
        for frames in [1, 2, 3, 64, 441, 2999] {
            let mut mixer = start();
            let mut buffer = [9.0; 6000];
            for part in buffer.chunks_mut(frames * 2) {
                mixer.fill(part);
            }
            assert!(buffer == expected, "{frames} frames per buffer");
        }
    }

    #[test]
    fn long_loops_do_not_drift() {
        let samples: Vec<f32> = (0..100).map(|i| i as f32 / 100.0).collect();
        let mut mixer = Mixer::new(48_000, 1);
        mixer.play(0, Sound::new(&samples, 44_100).looping());
        // One round takes 108.84 output samples, and 441 of them exactly a second.
        let first: [f32; 48_000] = fill(&mut mixer);
        for _ in 0..100 {
            assert!(fill(&mut mixer) == first);
        }
    }

    #[test]
    fn stops_only_the_given_group() {
        let sound = Sound::new(&[0.25], 10).looping();
        let mut mixer = Mixer::new(10, 1);
        mixer.play(1, sound);
        mixer.play(1, sound);
        mixer.play(2, sound);
        assert_eq!(fill(&mut mixer), [0.75; 2]);
        mixer.stop(1);
        assert_eq!(fill(&mut mixer), [0.25; 2]);
        mixer.stop(3);
        assert_eq!(fill(&mut mixer), [0.25; 2]);
        mixer.stop(2);
        assert_eq!(fill(&mut mixer), [0.0; 2]);
    }

    #[test]
    fn ignores_more_sounds_than_it_has_voices() {
        let volume = 1.0 / 64.0;
        let mut mixer = Mixer::new(10, 1);
        for _ in 0..VOICES {
            mixer.play(0, Sound::new(&[1.0; 2], 10).with_volume(volume));
        }
        let extra = Sound::new(&[1.0], 10).looping();
        mixer.play(0, extra);
        assert_eq!(fill(&mut mixer), [0.5, 0.5, 0.0]);
        // Sounds that ended make room for new ones.
        mixer.play(0, extra);
        assert_eq!(fill(&mut mixer), [1.0; 2]);
    }

    #[test]
    fn empty_sounds_are_silent() {
        let empty = Sound::new(&[], 10);
        assert_eq!(play(10, &[empty, empty.looping()]), [0.0; 3]);
        // They don't take up voices either.
        let mut sounds = [empty.looping(); VOICES + 1];
        sounds[VOICES] = Sound::new(&[0.5], 10);
        assert_eq!(play(10, &sounds), [0.5, 0.0]);
    }

    #[test]
    fn limits_volumes() {
        let sound = Sound::new(&[0.5], 10);
        let at = |volume| play::<1>(10, &[sound.with_volume(volume)])[0];
        assert_eq!([0.0, 0.5, 1.0].map(at), [0.0, 0.25, 0.5]);
        assert_eq!([-1.0, f32::NEG_INFINITY, f32::NAN].map(at), [0.0; 3]);
        assert_eq!([1.5, f32::INFINITY].map(at), [0.5; 2]);
        // Other sounds aren't affected.
        assert_eq!(play(10, &[sound, sound.with_volume(f32::NAN)]), [0.5, 0.0]);
    }

    #[test]
    fn output_stays_in_range() {
        let loud = Sound::new(&[1.0, -1.0], 10);
        assert_eq!(play(10, &[loud; 3]), [1.0, -1.0, 0.0]);
        let broken = [f32::NAN, f32::INFINITY, f32::NEG_INFINITY, f32::MAX];
        for rate in [7, 10, 20] {
            let output: [f32; 16] = play(rate, &[Sound::new(&broken, 10).looping(); 2]);
            assert!(output.iter().all(|sample| sample.abs() <= 1.0));
        }
    }

    #[test]
    fn handles_extreme_sample_rates() {
        let samples = [0.5; 3];
        for (from, to) in [(u32::MAX, 1), (1, u32::MAX), (u32::MAX - 1, u32::MAX)] {
            let sound = Sound::new(&samples, from);
            assert_eq!(play::<2>(to, &[sound])[0], 0.5);
            assert_eq!(play(to, &[sound.looping()]), [0.5; 100]);
        }
        // The fraction gets close to the largest `u32`.
        let sound = Sound::new(&[0.0, 0.5, 1.0], u32::MAX - 1);
        assert_eq!(play(u32::MAX, &[sound]), [0.0, 0.5, 1.0, 0.0]);
    }

    #[test]
    fn works_on_another_thread() {
        // Commands only need plain values, so the sender never has to wait for the mixer.
        let (sender, receiver) = std::sync::mpsc::channel();
        let mut mixer = Mixer::new(10, 1);
        let audio = std::thread::spawn(move || {
            for (group, sound) in receiver {
                mixer.play(group, sound);
            }
            fill::<2>(&mut mixer)
        });
        sender.send((0, Sound::new(&[0.5], 10))).unwrap();
        drop(sender);
        assert_eq!(audio.join().unwrap(), [0.5, 0.0]);
    }

    #[test]
    #[should_panic(expected = "the sample rate must not be 0")]
    fn rejects_a_sample_rate_of_zero() {
        Sound::new(&[], 0);
    }
}
