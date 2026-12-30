use std::{error::Error, sync::Arc};

use pollster::block_on;
use titan_core::{Config, Draw, Game, Runner};
use titan_std::StdClock;
use titan_wgpu::{
    WgpuCanvas,
    wgpu::{
        CurrentSurfaceTexture, Device, DeviceDescriptor, DeviceType, Instance, InstanceDescriptor,
        Limits, PresentMode, Queue, RequestAdapterOptions, Surface, SurfaceConfiguration,
        SurfaceTexture, TextureFormat, TextureViewDescriptor,
    },
};
use winit::{event_loop::OwnedDisplayHandle, window::Window};

use crate::{Renderer, Shown};

/// Draws games on the GPU.
pub struct Gpu {
    window: Arc<Window>,
    display: OwnedDisplayHandle,
    resolution: (u32, u32),
    /// Only `None` if replacing a lost connection failed.
    connection: Option<Connection>,
}

/// Everything that has to be created again if the GPU is lost, for example because its driver
/// was updated.
struct Connection {
    surface: Surface<'static>,
    /// The size is zero until the surface is configured for the first time.
    config: SurfaceConfiguration,
    device: Device,
    queue: Queue,
    renderer: titan_wgpu::Renderer,
}

impl Gpu {
    /// Returns an error if there is no usable GPU. The window can still be drawn to in another
    /// way then.
    pub fn new(
        window: Arc<Window>,
        display: OwnedDisplayHandle,
        config: Config<'_>,
    ) -> Result<Self, Box<dyn Error>> {
        let resolution = (config.width, config.height);
        let connection = Connection::new(window.clone(), display.clone(), resolution)?;
        Ok(Self {
            window,
            display,
            resolution,
            connection: Some(connection),
        })
    }
}

impl<G> Renderer<G> for Gpu
where
    G: Game + Draw<WgpuCanvas>,
{
    fn render(&mut self, runner: &mut Runner<G, StdClock>) -> Result<Shown, Box<dyn Error>> {
        let size = self.window.inner_size().into();
        // This can wait for the screen, so update the game after it to show the latest state.
        let next = match &mut self.connection {
            Some(connection) => connection.next_texture(size),
            None => Next::Lost,
        };
        runner.update();

        match (next, &mut self.connection) {
            (Next::Texture(texture), Some(connection)) => {
                let view = texture
                    .texture
                    .create_view(&TextureViewDescriptor::default());
                connection
                    .renderer
                    .render(&view, size, |canvas| runner.draw(canvas));
                self.window.pre_present_notify();
                connection.queue.present(texture);
                Ok(Shown::AtNextRefresh)
            }
            (Next::Lost, _) => {
                // A window can only have one surface at a time, so drop the old one first.
                self.connection = None;
                self.connection = Some(Connection::new(
                    self.window.clone(),
                    self.display.clone(),
                    self.resolution,
                )?);
                Ok(Shown::Nothing)
            }
            _ => Ok(Shown::Nothing),
        }
    }
}

enum Next {
    Texture(SurfaceTexture),
    /// Nothing can be shown right now, for example because the window is minimized.
    Unavailable,
    Lost,
}

impl Connection {
    fn new(
        window: Arc<Window>,
        display: OwnedDisplayHandle,
        resolution: (u32, u32),
    ) -> Result<Self, Box<dyn Error>> {
        let instance = Instance::new(InstanceDescriptor::new_with_display_handle_from_env(
            Box::new(display),
        ));
        let surface = instance.create_surface(window)?;
        let adapter = block_on(instance.request_adapter(&RequestAdapterOptions {
            compatible_surface: Some(&surface),
            ..RequestAdapterOptions::default()
        }))?;
        if adapter.get_info().device_type == DeviceType::Cpu {
            return Err("the only GPU is emulated, which is slower than not using it".into());
        }

        // The colors of games are already in sRGB, so they must not be converted.
        let format = surface
            .get_capabilities(&adapter)
            .formats
            .into_iter()
            .find(|format| {
                matches!(
                    format,
                    TextureFormat::Bgra8Unorm | TextureFormat::Rgba8Unorm
                )
            })
            .ok_or("the GPU doesn't support a suitable format")?;
        let config = SurfaceConfiguration {
            format,
            present_mode: PresentMode::Fifo,
            ..surface
                .get_default_config(&adapter, 0, 0)
                .ok_or("the GPU can't draw to the window")?
        };
        let (device, queue) = block_on(
            adapter.request_device(&DeviceDescriptor {
                required_limits: Limits::downlevel_webgl2_defaults()
                    // Windows can be larger than what the limits would allow.
                    .using_resolution(adapter.limits()),
                ..DeviceDescriptor::default()
            }),
        )?;
        let renderer = titan_wgpu::Renderer::new(device.clone(), queue.clone(), format, resolution);
        Ok(Self {
            surface,
            config,
            device,
            queue,
            renderer,
        })
    }

    /// Returns what to draw the next frame on, for a window of the given size.
    fn next_texture(&mut self, (width, height): (u32, u32)) -> Next {
        if width == 0 || height == 0 {
            return Next::Unavailable;
        }
        if (self.config.width, self.config.height) != (width, height) {
            (self.config.width, self.config.height) = (width, height);
            self.surface.configure(&self.device, &self.config);
        }

        let mut result = self.surface.get_current_texture();
        if let CurrentSurfaceTexture::Outdated = result {
            self.surface.configure(&self.device, &self.config);
            result = self.surface.get_current_texture();
        }
        match result {
            CurrentSurfaceTexture::Success(texture)
            | CurrentSurfaceTexture::Suboptimal(texture) => Next::Texture(texture),
            CurrentSurfaceTexture::Lost => Next::Lost,
            CurrentSurfaceTexture::Timeout
            | CurrentSurfaceTexture::Occluded
            | CurrentSurfaceTexture::Outdated
            | CurrentSurfaceTexture::Validation => Next::Unavailable,
        }
    }
}
