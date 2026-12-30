use bytemuck::{Pod, Zeroable};
use titan_core::{Canvas, Color, math::Vec2};

/// A [`Canvas`] that collects what a game draws, to render it on the GPU all at once.
#[derive(Debug)]
pub struct WgpuCanvas {
    size: Vec2,
    /// In the order they were drawn in, so later ones cover earlier ones.
    pub(crate) rects: Vec<Rect>,
}

/// A rectangle in the format that the shader reads.
///
/// The corners are in the coordinates of the GPU, which go from -1 to 1 with y pointing up.
#[derive(Debug, Clone, Copy, PartialEq, Pod, Zeroable)]
#[repr(C)]
pub(crate) struct Rect {
    top_left: [f32; 2],
    bottom_right: [f32; 2],
    color: [u8; 4],
}

impl WgpuCanvas {
    pub(crate) fn new((width, height): (u32, u32)) -> Self {
        Self {
            size: Vec2::new(width as f32, height as f32),
            rects: Vec::new(),
        }
    }
}

impl Canvas for WgpuCanvas {
    fn size(&self) -> Vec2 {
        self.size
    }

    fn clear(&mut self, color: Color) {
        // Nothing that was drawn before is visible anymore.
        self.rects.clear();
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

        let to_gpu = |corner: Vec2| {
            let Vec2 { x, y } = corner / self.size * 2.0 - 1.0;
            [x, -y]
        };
        let [r, g, b] = color.to_rgb();
        self.rects.push(Rect {
            top_left: to_gpu(top_left),
            bottom_right: to_gpu(bottom_right),
            color: [r, g, b, 255],
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rects(draw: impl FnOnce(&mut WgpuCanvas)) -> Vec<Rect> {
        let mut canvas = WgpuCanvas::new((4, 2));
        draw(&mut canvas);
        canvas.rects
    }

    #[test]
    fn converts_and_clips_rects() {
        let color = Color::rgb(1, 2, 3);
        let rects = rects(|canvas| {
            canvas.fill_rect(Vec2::new(1.0, 0.0), Vec2::new(1.0, 1.0), color);
            canvas.fill_rect(Vec2::new(-9.0, 1.5), Vec2::new(99.0, 99.0), color);
        });
        let rect = |top_left, bottom_right| Rect {
            top_left,
            bottom_right,
            color: [1, 2, 3, 255],
        };
        assert_eq!(
            rects,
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
            let rects = rects(|canvas| canvas.fill_rect(position, size, Color::WHITE));
            assert!(rects.is_empty(), "{position} {size}");
        }
    }

    #[test]
    fn clearing_forgets_what_is_covered() {
        let rects = rects(|canvas| {
            canvas.draw_text(Vec2::ZERO, "Hi", 1, Color::WHITE);
            canvas.clear(Color::BLACK);
        });
        assert_eq!(rects.len(), 1);
    }
}
