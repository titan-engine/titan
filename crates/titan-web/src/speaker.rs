use titan_core::{Audio, Sound};
use wasm_bindgen::JsValue;
use web_sys::{AudioBuffer, AudioBufferSourceNode, AudioContext, AudioContextState, console};

/// Plays sounds with the browser's own mixer, which runs in a separate thread.
///
/// If the browser doesn't support that, it stays silent.
pub struct Speaker {
    context: Option<AudioContext>,
    /// Whether a key was pressed yet. Browsers don't allow any sound before that.
    is_allowed: bool,
    /// Sounds that were played before, converted for the browser.
    buffers: Vec<(Sound, AudioBuffer)>,
    playing: Vec<Playing>,
}

struct Playing {
    source: AudioBufferSourceNode,
    group: u32,
    /// When the sound ends, in the time of the context.
    end: f64,
}

impl Speaker {
    pub fn new() -> Self {
        Self {
            context: AudioContext::new().ok(),
            is_allowed: false,
            buffers: Vec::new(),
            playing: Vec::new(),
        }
    }

    /// Asks the browser to allow sounds. This only works while handling a key press.
    pub fn allow(&mut self) {
        self.is_allowed = true;
        if let Some(context) = &self.context
            && context.state() == AudioContextState::Suspended
        {
            // The sound starts whenever the browser is ready, so there's nothing to wait for.
            let _ = context.resume();
        }
    }

    fn try_play(&mut self, sound: Sound) -> Result<(), JsValue> {
        let Some(context) = &self.context else {
            return Ok(());
        };
        // Without this, everything that was played too early would be heard at once later.
        // Music can still start later though.
        if sound.samples().is_empty() || !(self.is_allowed || sound.is_looping()) {
            return Ok(());
        }

        let is_same = |other: &Sound| {
            std::ptr::eq(other.samples(), sound.samples())
                && other.sample_rate() == sound.sample_rate()
        };
        let buffer = match self.buffers.iter().find(|(other, _)| is_same(other)) {
            Some((_, buffer)) => buffer.clone(),
            None => {
                let (length, rate) = (sound.samples().len() as u32, sound.sample_rate() as f32);
                let buffer = context.create_buffer(1, length, rate)?;
                buffer.copy_to_channel(sound.samples(), 0)?;
                self.buffers.push((sound, buffer.clone()));
                buffer
            }
        };

        let volume = context.create_gain()?;
        volume.gain().set_value(sound.volume());
        volume.connect_with_audio_node(&context.destination())?;
        let source = context.create_buffer_source()?;
        source.set_buffer(Some(&buffer));
        source.set_loop(sound.is_looping());
        source.connect_with_audio_node(&volume)?;
        source.start()?;

        let now = context.current_time();
        self.playing.retain(|playing| playing.end > now);
        self.playing.push(Playing {
            source,
            group: sound.group(),
            end: if sound.is_looping() {
                f64::INFINITY
            } else {
                now + buffer.duration()
            },
        });
        Ok(())
    }
}

impl Audio for Speaker {
    fn play(&mut self, sound: Sound) {
        // A missing sound is no reason to stop the game.
        if let Err(error) = self.try_play(sound) {
            console::error_1(&error);
        }
    }

    fn stop(&mut self, group: u32) {
        self.playing.retain(|playing| {
            if playing.group != group {
                return true;
            }
            // This does nothing if the sound has already ended.
            #[expect(deprecated, reason = "the suggested replacement doesn't exist")]
            let _ = playing.source.stop();
            false
        });
    }
}
