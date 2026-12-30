use bytemuck::{Pod, Zeroable};
use titan_core::{Canvas, Color, Sprite, math::Vec2};

use crate::atlas::{Atlas, Place};

/// A [`Canvas`] that collects what a game draws, to render it on the GPU all at once.
#[derive(Debug)]
pub struct WgpuCanvas {
    size: Vec2,
    /// In the order they were drawn in, so later ones cover earlier ones.
    pub(crate) quads: Vec<Quad>,
    /// Consecutive quads that use the same page of the atlas. There is always at least one.
    pub(crate) batches: Vec<Batch>,
    pub(crate) atlas: Atlas,
}

/// A rectangle or sprite in the format that the shader reads.
///
/// The corners are in the coordinates of the GPU, which go from -1 to 1 with y pointing up.
#[derive(Debug, Clone, Copy, PartialEq, Pod, Zeroable)]
#[repr(C)]
pub(crate) struct Quad {
    top_left: [f32; 2],
    bottom_right: [f32; 2],
    /// The position and size on the page.
    texels: [u16; 4],
    /// This is multiplied with the texels.
    color: [u8; 4],
}

/// Ends where the next batch starts.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) struct Batch {
    pub page: usize,
    pub start: usize,
}

/// Every page has a white pixel here, which is used for rectangles.
const WHITE: [u16; 4] = [0, 0, 1, 1];

impl WgpuCanvas {
    pub(crate) fn new((width, height): (u32, u32)) -> Self {
        Self {
            size: Vec2::new(width as f32, height as f32),
            quads: Vec::new(),
            batches: vec![Batch { page: 0, start: 0 }],
            atlas: Atlas::new(),
        }
    }

    /// Forgets everything that was drawn.
    pub(crate) fn reset(&mut self) {
        self.quads.clear();
        self.batches.clear();
        self.batches.push(Batch { page: 0, start: 0 });
    }

    /// Converts a position to the coordinates of the GPU.
    fn to_gpu(&self, position: Vec2) -> [f32; 2] {
        let Vec2 { x, y } = position / self.size * 2.0 - 1.0;
        [x, -y]
    }
}

impl Canvas for WgpuCanvas {
    fn size(&self) -> Vec2 {
        self.size
    }

    fn clear(&mut self, color: Color) {
        // Nothing that was drawn before is visible anymore.
        self.reset();
        self.fill_rect(Vec2::ZERO, self.size, color);
    }

    fn fill_rect(&mut self, position: Vec2, size: Vec2, color: Color) {
        let end = position + size;
        if end.is_nan() {
            return;
        }
        // Only keep what is on the canvas, so that extreme values never reach the GPU.
        let top_left = position.max(Vec2::ZERO);
        let bottom_right = end.min(self.size);
        if !top_left.cmplt(bottom_right).all() {
            return;
        }

        let [r, g, b] = color.to_rgb();
        self.quads.push(Quad {
            top_left: self.to_gpu(top_left),
            bottom_right: self.to_gpu(bottom_right),
            texels: WHITE,
            color: [r, g, b, 255],
        });
    }

    fn draw_sprite(&mut self, position: Vec2, sprite: Sprite) {
        let size = Vec2::new(sprite.width() as f32, sprite.height() as f32);
        let end = position + size;
        // This is also false for sprites without pixels, and for NaN.
        let is_visible = position.cmplt(end) & position.cmplt(self.size) & end.cmpgt(Vec2::ZERO);
        if !is_visible.all() {
            return;
        }

        let Place { page, x, y } = self.atlas.place(sprite);
        match self.batches.last_mut() {
            Some(batch) if batch.page == page => {}
            // Rectangles work with any page, so one that only has them can still change.
            Some(batch)
                if self.quads[batch.start..]
                    .iter()
                    .all(|quad| quad.texels == WHITE) =>
            {
                batch.page = page;
            }
            _ => self.batches.push(Batch {
                page,
                start: self.quads.len(),
            }),
        }
        // The GPU cuts off what is outside the canvas.
        self.quads.push(Quad {
            top_left: self.to_gpu(position),
            bottom_right: self.to_gpu(end),
            texels: [x, y, sprite.width(), sprite.height()].map(|length| length as u16),
            color: [255; 4],
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn quads(draw: impl FnOnce(&mut WgpuCanvas)) -> Vec<Quad> {
        let mut canvas = WgpuCanvas::new((4, 2));
        draw(&mut canvas);
        canvas.quads
    }

    #[test]
    fn converts_and_clips_rects() {
        let color = Color::rgb(1, 2, 3);
        let quads = quads(|canvas| {
            canvas.fill_rect(Vec2::new(1.0, 0.0), Vec2::new(1.0, 1.0), color);
            canvas.fill_rect(Vec2::new(-9.0, 1.5), Vec2::new(99.0, 99.0), color);
        });
        let rect = |top_left, bottom_right| Quad {
            top_left,
            bottom_right,
            texels: WHITE,
            color: [1, 2, 3, 255],
        };
        assert_eq!(
            quads,
            [
                rect([-0.5, 1.0], [0.0, 0.0]),
                rect([-1.0, -0.5], [1.0, -1.0]),
            ]
        );
    }

    #[test]
    fn skips_invisible_rects() {
        let (zero, one) = (Vec2::ZERO, Vec2::ONE);
        for (position, size) in [
            (zero, zero),
            (one, -one),
            (Vec2::new(4.0, 0.0), one),
            (Vec2::new(0.0, -1.0), one),
            (Vec2::INFINITY, one),
            (Vec2::NAN, one),
            (zero, Vec2::NAN),
            (Vec2::NEG_INFINITY, Vec2::INFINITY),
        ] {
            let quads = quads(|canvas| canvas.fill_rect(position, size, Color::WHITE));
            assert!(quads.is_empty(), "{position} {size}");
        }
    }

    #[test]
    fn skips_invisible_sprites() {
        let sprite = Sprite::new(&[0; 2], 2, 1);
        for (x, y) in [
            (-2.0, 0.0),
            (4.0, 0.0),
            (0.0, -1.0),
            (0.0, 2.0),
            (f32::NAN, 0.0),
            (f32::MAX, 0.0),
            (0.0, f32::NEG_INFINITY),
        ] {
            let quads = quads(|canvas| canvas.draw_sprite(Vec2::new(x, y), sprite));
            assert!(quads.is_empty(), "{x} {y}");
        }
        let empty = Sprite::new(&[], 0, 5);
        assert!(quads(|canvas| canvas.draw_sprite(Vec2::ONE, empty)).is_empty());
    }

    #[test]
    fn starts_batches_only_when_the_page_changes() {
        // Two of these don't fit on the same page.
        let large = || Sprite::new(vec![0; 600 * 600].leak(), 600, 600);
        let (a, b) = (large(), large());
        let mut canvas = WgpuCanvas::new((4, 2));
        let batch = |page, start| Batch { page, start };
        canvas.draw_sprite(Vec2::ZERO, a);
        canvas.fill_rect(Vec2::ZERO, Vec2::ONE, Color::WHITE);
        canvas.draw_sprite(Vec2::ZERO, a);
        assert_eq!(canvas.batches, [batch(0, 0)]);
        canvas.draw_sprite(Vec2::ZERO, b);
        canvas.fill_rect(Vec2::ZERO, Vec2::ONE, Color::WHITE);
        canvas.draw_sprite(Vec2::ZERO, a);
        assert_eq!(canvas.batches, [batch(0, 0), batch(1, 3), batch(0, 5)]);

        // Rectangles at the start don't need a batch of their own.
        canvas.clear(Color::BLACK);
        canvas.draw_sprite(Vec2::ZERO, b);
        assert_eq!(canvas.batches, [batch(1, 0)]);
    }

    #[test]
    fn clearing_forgets_what_is_covered() {
        let quads = quads(|canvas| {
            canvas.draw_text(Vec2::ZERO, "Hi", 1, Color::WHITE);
            canvas.clear(Color::BLACK);
        });
        assert_eq!(quads.len(), 1);
    }
}
