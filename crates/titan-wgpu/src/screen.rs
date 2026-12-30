use std::{
    error::Error,
    sync::{
        Arc,
        atomic::{AtomicBool, Ordering},
    },
};

use wgpu::{
    CurrentSurfaceTexture, Device, DeviceDescriptor, DeviceType, Instance, Limits, PresentMode,
    Queue, RequestAdapterOptions, Surface, SurfaceConfiguration, SurfaceTarget, SurfaceTexture,
    TextureFormat, TextureViewDescriptor,
};

use crate::{Renderer, WgpuCanvas};

/// Shows games in a window or on a web page.
#[derive(Debug)]
pub struct Screen {
    surface: Surface<'static>,
    /// The size is zero until the surface is configured for the first time.
    config: SurfaceConfiguration,
    device: Device,
    queue: Queue,
    renderer: Renderer,
    is_lost: Arc<AtomicBool>,
}

/// The connection to the GPU was lost, for example because its driver was updated.
///
/// The [`Screen`] can't be used anymore, but a new one can replace it.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Lost;

impl Screen {
    /// Connects to a GPU that can draw to `target`, for a game with the given resolution.
    ///
    /// # Errors
    ///
    /// Returns an error if there is no usable GPU. Emulated ones don't count, because drawing
    /// in software directly is faster.
    pub async fn new(
        instance: &Instance,
        target: impl Into<SurfaceTarget<'static>>,
        resolution: (u32, u32),
    ) -> Result<Self, Box<dyn Error>> {
        let surface = instance.create_surface(target)?;
        let adapter = instance
            .request_adapter(&RequestAdapterOptions {
                compatible_surface: Some(&surface),
                ..RequestAdapterOptions::default()
            })
            .await?;
        if adapter.get_info().device_type == DeviceType::Cpu {
            return Err("the only GPU is emulated".into());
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
                .ok_or("the GPU can't draw to this target")?
        };

        let (device, queue) = adapter
            .request_device(&DeviceDescriptor {
                required_limits: Limits::downlevel_webgl2_defaults()
                    // Windows can be larger than what the limits would allow.
                    .using_resolution(adapter.limits()),
                ..DeviceDescriptor::default()
            })
            .await?;
        let is_lost = Arc::new(AtomicBool::new(false));
        device.set_device_lost_callback({
            let is_lost = is_lost.clone();
            move |_, _| is_lost.store(true, Ordering::Relaxed)
        });

        let renderer = Renderer::new(device.clone(), queue.clone(), format, resolution);
        Ok(Self {
            surface,
            config,
            device,
            queue,
            renderer,
            is_lost,
        })
    }

    /// Returns what to draw the next frame on, for a target that is `size` pixels large.
    ///
    /// This waits for the display if there have been too many frames already. It returns `None`
    /// if nothing can be shown right now, for example because the window is minimized.
    ///
    /// # Errors
    ///
    /// Returns an error if the screen has to be replaced.
    pub fn next_frame(&mut self, size: (u32, u32)) -> Result<Option<SurfaceTexture>, Lost> {
        if self.is_lost.load(Ordering::Relaxed) {
            return Err(Lost);
        }
        if size.0 == 0 || size.1 == 0 {
            return Ok(None);
        }
        if (self.config.width, self.config.height) != size {
            (self.config.width, self.config.height) = size;
            self.surface.configure(&self.device, &self.config);
        }

        let mut next = self.surface.get_current_texture();
        if let CurrentSurfaceTexture::Outdated = next {
            self.surface.configure(&self.device, &self.config);
            next = self.surface.get_current_texture();
        }
        match next {
            CurrentSurfaceTexture::Success(frame) | CurrentSurfaceTexture::Suboptimal(frame) => {
                Ok(Some(frame))
            }
            CurrentSurfaceTexture::Lost => Err(Lost),
            CurrentSurfaceTexture::Timeout
            | CurrentSurfaceTexture::Occluded
            | CurrentSurfaceTexture::Outdated
            | CurrentSurfaceTexture::Validation => Ok(None),
        }
    }

    /// Shows what `draw` puts on the canvas in a frame from [`next_frame`](Self::next_frame).
    pub fn show(&mut self, frame: SurfaceTexture, draw: impl FnOnce(&mut WgpuCanvas)) {
        let view = frame.texture.create_view(&TextureViewDescriptor::default());
        let size = (frame.texture.width(), frame.texture.height());
        self.renderer.render(&view, size, draw);
        self.queue.present(frame);
    }
}
