use std::sync::{
    Arc,
    atomic::{AtomicBool, Ordering},
    mpsc::{Receiver, SyncSender, sync_channel},
};

use cpal::{
    Device, Error, ErrorKind, FromSample, SampleFormat, SizedSample, Stream, StreamConfig,
    traits::{DeviceTrait, HostTrait, StreamTrait},
};
use titan_core::{Audio, Mixer, Sound};

/// The most commands that can wait for the audio thread, which handles them every few
/// milliseconds.
const MAX_COMMANDS: usize = 256;

/// Plays sounds on the default output device. If there is none, it stays silent.
pub struct Speaker {
    output: Option<Output>,
}

/// A connection to an output device, which has a thread for mixing sounds.
struct Output {
    commands: SyncSender<Command>,
    is_lost: Arc<AtomicBool>,
    /// Closes the connection when it's dropped.
    _stream: Stream,
}

enum Command {
    Play(Sound),
    Stop(u32),
}

impl Default for Speaker {
    fn default() -> Self {
        Self {
            output: Output::new().ok(),
        }
    }
}

impl Speaker {
    fn send(&mut self, command: Command) {
        let is_lost = |output: &Output| output.is_lost.load(Ordering::Relaxed);
        if self.output.as_ref().is_some_and(is_lost) {
            // The device may have been unplugged, so continue with the new default one.
            *self = Self::default();
        }
        if let Some(output) = &self.output {
            // The queue is only full if the audio thread is stuck, and waiting for it would
            // make the game stuck as well.
            let _ = output.commands.try_send(command);
        }
    }
}

impl Audio for Speaker {
    fn play(&mut self, sound: Sound) {
        self.send(Command::Play(sound));
    }

    fn stop(&mut self, group: u32) {
        self.send(Command::Stop(group));
    }
}

impl Output {
    fn new() -> Result<Self, Error> {
        let device = cpal::default_host()
            .default_output_device()
            .ok_or(ErrorKind::DeviceNotAvailable)?;
        let config = device.default_output_config()?;
        let format = config.sample_format();
        let config = config.config();

        let (commands, receiver) = sync_channel(MAX_COMMANDS);
        let is_lost = Arc::new(AtomicBool::new(false));
        let on_error = {
            let is_lost = is_lost.clone();
            move |error: Error| match error.kind() {
                // The sound goes on after these.
                ErrorKind::DeviceChanged | ErrorKind::RealtimeDenied | ErrorKind::Xrun => {}
                _ => is_lost.store(true, Ordering::Relaxed),
            }
        };
        let stream = match format {
            SampleFormat::F32 => open::<f32>(&device, config, receiver, on_error),
            SampleFormat::I16 => open::<i16>(&device, config, receiver, on_error),
            SampleFormat::I32 => open::<i32>(&device, config, receiver, on_error),
            _ => Err(ErrorKind::UnsupportedConfig.into()),
        }?;
        stream.play()?;
        Ok(Self {
            commands,
            is_lost,
            _stream: stream,
        })
    }
}

fn open<T: SizedSample + FromSample<f32>>(
    device: &Device,
    config: StreamConfig,
    commands: Receiver<Command>,
    on_error: impl FnMut(Error) + Send + 'static,
) -> Result<Stream, Error> {
    let mut fill = callback::<T>(config, commands);
    device.build_output_stream(config, move |output, _| fill(output), on_error, None)
}

/// Returns a function that the audio thread calls whenever it needs more samples.
fn callback<T: SizedSample + FromSample<f32>>(
    config: StreamConfig,
    commands: Receiver<Command>,
) -> impl FnMut(&mut [T]) + Send + 'static {
    let channels = usize::from(config.channels);
    let mut mixer = Mixer::new(config.sample_rate, channels);
    // Allocating here is fine, but not in the callback, because that could cause dropouts.
    let mut mixed = vec![0.0; 256 * channels];
    move |output| {
        for command in commands.try_iter() {
            match command {
                Command::Play(sound) => mixer.play(sound),
                Command::Stop(group) => mixer.stop(group),
            }
        }
        for output in output.chunks_mut(mixed.len()) {
            let mixed = &mut mixed[..output.len()];
            mixer.fill(mixed);
            for (output, &sample) in output.iter_mut().zip(&*mixed) {
                *output = T::from_sample(sample);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn callback_plays_and_stops_sounds() {
        let config = StreamConfig {
            channels: 2,
            sample_rate: 8000,
            buffer_size: cpal::BufferSize::Default,
        };
        let (sender, receiver) = sync_channel(MAX_COMMANDS);
        let mut callback = callback::<i16>(config, receiver);
        let mut play = |frames: usize| {
            // More than fits in the callback's own buffer, and not a multiple of it.
            let mut output = vec![9; frames * 2];
            callback(&mut output);
            output
        };
        assert_eq!(play(3), [0; 6]);

        let sound = Sound::new(&[0.5], 8000).looping().with_group(7);
        sender.send(Command::Play(sound)).unwrap();
        assert_eq!(play(1000), [i16::MAX / 2 + 1; 2000]);

        sender.send(Command::Stop(7)).unwrap();
        assert_eq!(play(1000), [0; 2000]);
    }
}
