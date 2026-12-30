//! GPU renderer for the Titan game engine, based on [`wgpu`].
//!
//! Games don't use this crate directly. They draw on any [`Canvas`](titan_core::Canvas), and
//! a backend uses a [`Screen`] to show the result.

mod atlas;
mod canvas;
mod pages;
mod screen;

pub use canvas::WgpuCanvas;
pub use screen::{Lost, Screen};
pub use wgpu;

use std::mem;

use canvas::Quad;
use pages::Pages;
use titan_core::Viewport;
use wgpu::{
    BindGroupLayoutDescriptor, BindGroupLayoutEntry, BindingType, BlendState, Buffer,
    BufferDescriptor, BufferUsages, Color, ColorTargetState, ColorWrites, CommandEncoderDescriptor,
    Device, FragmentState, LoadOp, MultisampleState, Operations, PipelineCompilationOptions,
    PipelineLayoutDescriptor, PrimitiveState, PrimitiveTopology, Queue, RenderPassColorAttachment,
    RenderPassDescriptor, RenderPipeline, RenderPipelineDescriptor, ShaderStages, StoreOp,
    TextureFormat, TextureSampleType, TextureView, TextureViewDimension, VertexBufferLayout,
    VertexState, VertexStepMode, include_wgsl, vertex_attr_array,
};

/// Draws games on a GPU, to any texture.
#[derive(Debug)]
pub struct Renderer {
    device: Device,
    queue: Queue,
    pipeline: RenderPipeline,
    /// Holds the quads of the current frame, and grows when there are more.
    buffer: Buffer,
    pages: Pages,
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

        let shader = device.create_shader_module(include_wgsl!("quad.wgsl"));
        let page_layout = device.create_bind_group_layout(&BindGroupLayoutDescriptor {
            label: Some("page"),
            entries: &[BindGroupLayoutEntry {
                binding: 0,
                visibility: ShaderStages::FRAGMENT,
                ty: BindingType::Texture {
                    sample_type: TextureSampleType::Float { filterable: false },
                    view_dimension: TextureViewDimension::D2,
                    multisampled: false,
                },
                count: None,
            }],
        });
        let layout = device.create_pipeline_layout(&PipelineLayoutDescriptor {
            bind_group_layouts: &[Some(&page_layout)],
            ..PipelineLayoutDescriptor::default()
        });
        let pipeline = device.create_render_pipeline(&RenderPipelineDescriptor {
            label: Some("quads"),
            layout: Some(&layout),
            vertex: VertexState {
                module: &shader,
                entry_point: Some("vertex"),
                compilation_options: PipelineCompilationOptions::default(),
                buffers: &[Some(VertexBufferLayout {
                    array_stride: mem::size_of::<Quad>() as u64,
                    step_mode: VertexStepMode::Instance,
                    attributes: &vertex_attr_array![
                        0 => Float32x2, 1 => Float32x2, 2 => Uint16x4, 3 => Unorm8x4
                    ],
                })],
            },
            fragment: Some(FragmentState {
                module: &shader,
                entry_point: Some("fragment"),
                compilation_options: PipelineCompilationOptions::default(),
                targets: &[Some(ColorTargetState {
                    format,
                    blend: Some(BlendState::ALPHA_BLENDING),
                    write_mask: ColorWrites::ALL,
                })],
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
            pages: Pages::new(page_layout),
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
        self.canvas.reset();
        draw(&mut self.canvas);

        self.pages
            .update(&mut self.canvas.atlas, &self.device, &self.queue);
        let WgpuCanvas { quads, batches, .. } = &self.canvas;
        if self.buffer.size() < mem::size_of_val(&quads[..]) as u64 {
            self.buffer = create_buffer(&self.device, quads.len().next_power_of_two());
        }
        self.queue
            .write_buffer(&self.buffer, 0, bytemuck::cast_slice(quads));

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
        if viewport.width > 0 && !quads.is_empty() {
            pass.set_viewport(
                viewport.x as f32,
                viewport.y as f32,
                viewport.width as f32,
                viewport.height as f32,
                0.0,
                1.0,
            );
            pass.set_pipeline(&self.pipeline);
            let ends = batches.iter().skip(1).map(|next| next.start);
            for (batch, end) in batches.iter().zip(ends.chain([quads.len()])) {
                pass.set_bind_group(0, self.pages.bind_group(batch.page), &[]);
                // WebGL can't start at a later instance, but at a later part of the buffer.
                let start = batch.start * mem::size_of::<Quad>();
                pass.set_vertex_buffer(0, self.buffer.slice(start as u64..));
                pass.draw(0..4, 0..(end - batch.start) as u32);
            }
        }
        drop(pass);
        self.queue.submit([encoder.finish()]);
    }
}

fn create_buffer(device: &Device, quads: usize) -> Buffer {
    device.create_buffer(&BufferDescriptor {
        label: Some("quads"),
        size: (quads * mem::size_of::<Quad>()) as u64,
        usage: BufferUsages::VERTEX | BufferUsages::COPY_DST,
        mapped_at_creation: false,
    })
}
