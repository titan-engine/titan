use std::{error::Error, num::NonZeroU32, sync::Arc};

use softbuffer::{Context, Surface};
use titan_core::{Audio, Config, Draw, Frame, Game, Runner};
use titan_std::StdClock;
use winit::{event_loop::OwnedDisplayHandle, window::Window};

use crate::{Renderer, Shown, scale::scale};

/// Draws games on the CPU.
pub struct Software {
    window: Arc<Window>,
    surface: Surface<OwnedDisplayHandle, Arc<Window>>,
    /// The game's frame, before scaling.
    pixels: Vec<u32>,
    size: (u32, u32),
}

impl Software {
    pub fn new(
        window: Arc<Window>,
        display: OwnedDisplayHandle,
        config: Config<'_>,
    ) -> Result<Self, Box<dyn Error>> {
        let surface = Surface::new(&Context::new(display)?, window.clone())?;
        Ok(Self {
            window,
            surface,
            pixels: vec![0; config.width as usize * config.height as usize],
            size: (config.width, config.height),
        })
    }
}

impl<G> Renderer<G> for Software
where
    G: Game + for<'a> Draw<Frame<'a>>,
{
    fn render(
        &mut self,
        runner: &mut Runner<G, StdClock>,
        audio: &mut dyn Audio,
    ) -> Result<Shown, Box<dyn Error>> {
        runner.update(audio);

        let size = self.window.inner_size();
        let (Some(width), Some(height)) =
            (NonZeroU32::new(size.width), NonZeroU32::new(size.height))
        else {
            // There's nothing to draw to, for example because the window is minimized.
            return Ok(Shown::Nothing);
        };

        self.surface.resize(width, height)?;
        let mut buffer = self.surface.buffer_mut()?;
        runner.draw(&mut Frame::new(&mut self.pixels, self.size.0, self.size.1));
        scale(&self.pixels, self.size, &mut buffer, size.width);
        self.window.pre_present_notify();
        buffer.present()?;
        Ok(Shown::Immediately)
    }
}
