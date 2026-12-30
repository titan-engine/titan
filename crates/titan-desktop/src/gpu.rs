use std::{error::Error, sync::Arc};

use pollster::block_on;
use titan_core::{Audio, Config, Draw, Game, Runner};
use titan_std::StdClock;
use titan_wgpu::{
    Lost, Screen, WgpuCanvas,
    wgpu::{Instance, InstanceDescriptor},
};
use winit::{event_loop::OwnedDisplayHandle, window::Window};

use crate::{Renderer, Shown};

/// Draws games on the GPU.
pub struct Gpu {
    window: Arc<Window>,
    display: OwnedDisplayHandle,
    resolution: (u32, u32),
    /// Only `None` while it's being replaced, or if that failed.
    screen: Option<Screen>,
}

impl Gpu {
    /// Returns an error if there is no usable GPU. The window can still be drawn to in another
    /// way then.
    pub fn new(
        window: Arc<Window>,
        display: OwnedDisplayHandle,
        config: Config<'_>,
    ) -> Result<Self, Box<dyn Error>> {
        let mut gpu = Self {
            window,
            display,
            resolution: (config.width, config.height),
            screen: None,
        };
        gpu.connect()?;
        Ok(gpu)
    }

    fn connect(&mut self) -> Result<(), Box<dyn Error>> {
        // A window can only have one surface at a time, so drop the old one first.
        self.screen = None;
        let instance = Instance::new(InstanceDescriptor::new_with_display_handle_from_env(
            Box::new(self.display.clone()),
        ));
        let screen = Screen::new(&instance, self.window.clone(), self.resolution);
        self.screen = Some(block_on(screen)?);
        Ok(())
    }
}

impl<G> Renderer<G> for Gpu
where
    G: Game + Draw<WgpuCanvas>,
{
    fn render(
        &mut self,
        runner: &mut Runner<G, StdClock>,
        audio: &mut dyn Audio,
    ) -> Result<Shown, Box<dyn Error>> {
        let Some(screen) = &mut self.screen else {
            return Err("there is no GPU anymore".into());
        };
        let next = screen.next_frame(self.window.inner_size().into());
        // Getting the frame can take a while, so update the game after it to show the latest
        // state.
        runner.update(audio);
        match next {
            Ok(Some(frame)) => {
                self.window.pre_present_notify();
                screen.show(frame, |canvas| runner.draw(canvas));
                Ok(Shown::AtNextRefresh)
            }
            Ok(None) => Ok(Shown::Nothing),
            Err(Lost) => {
                self.connect()?;
                Ok(Shown::Nothing)
            }
        }
    }
}
