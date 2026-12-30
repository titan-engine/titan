use titan_core::Sprite;
use wgpu::{
    BindGroup, BindGroupDescriptor, BindGroupEntry, BindGroupLayout, BindingResource, Device,
    Extent3d, Origin3d, Queue, TexelCopyBufferLayout, TexelCopyTextureInfo, Texture, TextureAspect,
    TextureDescriptor, TextureDimension, TextureFormat, TextureUsages, TextureViewDescriptor,
};

use crate::atlas::{Atlas, Place};

/// The textures that an [`Atlas`] describes.
#[derive(Debug)]
pub struct Pages {
    layout: BindGroupLayout,
    pages: Vec<(Texture, BindGroup)>,
}

impl Pages {
    /// `layout` has to contain only a texture.
    pub fn new(layout: BindGroupLayout) -> Self {
        Self {
            layout,
            pages: Vec::new(),
        }
    }

    /// Creates new pages, and copies new sprites to them.
    pub fn update(&mut self, atlas: &mut Atlas, device: &Device, queue: &Queue) {
        for size in atlas.page_sizes().skip(self.pages.len()) {
            let texture = device.create_texture(&TextureDescriptor {
                label: Some("sprites"),
                size: extent(size),
                mip_level_count: 1,
                sample_count: 1,
                dimension: TextureDimension::D2,
                format: TextureFormat::Rgba8Unorm,
                usage: TextureUsages::TEXTURE_BINDING | TextureUsages::COPY_DST,
                view_formats: &[],
                texture_binding_view_dimension: None,
            });
            write(queue, &texture, (0, 0), (1, 1), &[255; 4]);
            let view = texture.create_view(&TextureViewDescriptor::default());
            let bind_group = device.create_bind_group(&BindGroupDescriptor {
                label: Some("sprites"),
                layout: &self.layout,
                entries: &[BindGroupEntry {
                    binding: 0,
                    resource: BindingResource::TextureView(&view),
                }],
            });
            self.pages.push((texture, bind_group));
        }
        for (sprite, Place { page, x, y }) in atlas.uploads.drain(..) {
            let size = (sprite.width(), sprite.height());
            write(queue, &self.pages[page].0, (x, y), size, &rgba(sprite));
        }
    }

    pub fn bind_group(&self, page: usize) -> &BindGroup {
        &self.pages[page].1
    }
}

fn extent((width, height): (u32, u32)) -> Extent3d {
    Extent3d {
        width,
        height,
        depth_or_array_layers: 1,
    }
}

fn rgba(sprite: Sprite) -> Vec<u8> {
    let pixels = sprite.pixels().iter();
    pixels
        .flat_map(|pixel| {
            let [a, r, g, b] = pixel.to_be_bytes();
            [r, g, b, a]
        })
        .collect()
}

fn write(queue: &Queue, page: &Texture, (x, y): (u32, u32), size: (u32, u32), rgba: &[u8]) {
    queue.write_texture(
        TexelCopyTextureInfo {
            texture: page,
            mip_level: 0,
            origin: Origin3d { x, y, z: 0 },
            aspect: TextureAspect::All,
        },
        rgba,
        TexelCopyBufferLayout {
            offset: 0,
            bytes_per_row: Some(size.0 * 4),
            rows_per_image: None,
        },
        extent(size),
    );
}
