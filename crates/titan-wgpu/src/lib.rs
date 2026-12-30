//! GPU renderer for the Titan game engine, based on [`wgpu`].
//!
//! Games don't use this crate directly. They draw on any [`Canvas`](titan_core::Canvas), and
//! a backend uses a [`Screen`] to show the result.

mod canvas;
mod screen;

pub use canvas::WgpuCanvas;
pub use screen::{Lost, Screen};
pub use wgpu;

use std::mem;

use canvas::Rect;
use titan_core::Viewport;
use wgpu::{
    Buffer, BufferDescriptor, BufferUsages, Color, CommandEncoderDescriptor, Device, FragmentState,
    LoadOp, MultisampleState, Operations, PipelineCompilationOptions, PipelineLayoutDescriptor,
    PrimitiveState, PrimitiveTopology, Queue, RenderPassColorAttachment, RenderPassDescriptor,
    RenderPipeline, RenderPipelineDescriptor, StoreOp, TextureFormat, TextureView,
    VertexBufferLayout, VertexState, VertexStepMode, include_wgsl, vertex_attr_array,
};

/// Draws games on a GPU, to any texture.
#[derive(Debug)]
pub struct Renderer {
    device: Device,
    queue: Queue,
    pipeline: RenderPipeline,
    /// Holds the rectangles of the current frame, and grows when there are more.
    buffer: Buffer,
    canvas: WgpuCanvas,
    resolution: (u32, u32),
}

impl Renderer {
    /// Creates a renderer for a game with the given resolution.
    ///
    /// `format` is the format of the textures that will be rendered to.
    ///
    /// # Panics
    ///
    /// Panics if `format` is an sRGB format. The colors of games are already in sRGB, so
    /// converting them again would make them too bright.
    pub fn new(
        device: Device,
        queue: Queue,
        format: TextureFormat,
        resolution: (u32, u32),
    ) -> Self {
        assert!(!format.has_srgb_suffix(), "the format must not be sRGB");

        let shader = device.create_shader_module(include_wgsl!("rect.wgsl"));
        let layout = device.create_pipeline_layout(&PipelineLayoutDescriptor::default());
        let pipeline = device.create_render_pipeline(&RenderPipelineDescriptor {
            label: Some("rectangles"),
            layout: Some(&layout),
            vertex: VertexState {
                module: &shader,
                entry_point: Some("vertex"),
                compilation_options: PipelineCompilationOptions::default(),
                buffers: &[Some(VertexBufferLayout {
                    array_stride: mem::size_of::<Rect>() as u64,
                    step_mode: VertexStepMode::Instance,
                    attributes: &vertex_attr_array![0 => Float32x2, 1 => Float32x2, 2 => Unorm8x4],
                })],
            },
            fragment: Some(FragmentState {
                module: &shader,
                entry_point: Some("fragment"),
                compilation_options: PipelineCompilationOptions::default(),
                targets: &[Some(format.into())],
            }),
            primitive: PrimitiveState {
                topology: PrimitiveTopology::TriangleStrip,
                ..PrimitiveState::default()
            },
            depth_stencil: None,
            multisample: MultisampleState::default(),
            multiview_mask: None,
            cache: None,
        });
        let buffer = create_buffer(&device, 256);

        Self {
            device,
            queue,
            pipeline,
            buffer,
            canvas: WgpuCanvas::new(resolution),
            resolution,
        }
    }

    /// Shows what `draw` puts on the canvas in `target`, which is `size` pixels large.
    ///
    /// The canvas is scaled to the target as described in [`Viewport::fit`], with black
    /// around it.
    pub fn render(
        &mut self,
        target: &TextureView,
        size: (u32, u32),
        draw: impl FnOnce(&mut WgpuCanvas),
    ) {
        self.canvas.rects.clear();
        draw(&mut self.canvas);

        let rects = &self.canvas.rects;
        if self.buffer.size() < mem::size_of_val(&rects[..]) as u64 {
            self.buffer = create_buffer(&self.device, rects.len().next_power_of_two());
        }
        self.queue
            .write_buffer(&self.buffer, 0, bytemuck::cast_slice(rects));

        let mut encoder = self
            .device
            .create_command_encoder(&CommandEncoderDescriptor::default());
        let mut pass = encoder.begin_render_pass(&RenderPassDescriptor {
            label: Some("canvas"),
            color_attachments: &[Some(RenderPassColorAttachment {
                view: target,
                depth_slice: None,
                resolve_target: None,
                ops: Operations {
                    load: LoadOp::Clear(Color::BLACK),
                    store: StoreOp::Store,
                },
            })],
            ..RenderPassDescriptor::default()
        });
        let viewport = Viewport::fit(self.resolution, size);
        if viewport.width > 0 && !rects.is_empty() {
            pass.set_viewport(
                viewport.x as f32,
                viewport.y as f32,
                viewport.width as f32,
                viewport.height as f32,
                0.0,
                1.0,
            );
            pass.set_pipeline(&self.pipeline);
            pass.set_vertex_buffer(0, self.buffer.slice(..));
            pass.draw(0..4, 0..rects.len() as u32);
        }
        drop(pass);
        self.queue.submit([encoder.finish()]);
    }
}

fn create_buffer(device: &Device, rects: usize) -> Buffer {
    device.create_buffer(&BufferDescriptor {
        label: Some("rectangles"),
        size: (rects * mem::size_of::<Rect>()) as u64,
        usage: BufferUsages::VERTEX | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    })
}
