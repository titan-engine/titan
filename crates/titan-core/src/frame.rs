use core::ops::Range;

use crate::{Canvas, Sprite, math::Vec2, sprite::blend};

/// An opaque color, stored as `0x00RRGGBB`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct Color(u32);

impl Color {
    /// Black.
    pub const BLACK: Self = Self::rgb(0, 0, 0);
    /// White.
    pub const WHITE: Self = Self::rgb(255, 255, 255);

    /// Creates a color from its red, green and blue components.
    pub const fn rgb(r: u8, g: u8, b: u8) -> Self {
        Self(u32::from_be_bytes([0, r, g, b]))
    }

    /// Returns the red, green and blue components.
    pub const fn to_rgb(self) -> [u8; 3] {
        let [_, r, g, b] = self.0.to_be_bytes();
        [r, g, b]
    }
}

/// A software-rendered [`Canvas`], borrowing its pixels from the backend.
#[derive(Debug)]
pub struct Frame<'a> {
    pixels: &'a mut [u32],
    width: u32,
    height: u32,
}

impl<'a> Frame<'a> {
    /// Creates a frame from `0x00RRGGBB` pixels, stored row by row from the top.
    ///
    /// # Panics
    ///
    /// Panics if the number of pixels isn't `width * height`.
    pub fn new(pixels: &'a mut [u32], width: u32, height: u32) -> Self {
        assert_eq!(
            pixels.len() as u64,
            u64::from(width) * u64::from(height),
            "pixel count must match the frame size"
        );
        Self {
            pixels,
            width,
            height,
        }
    }

    /// Returns the columns and rows inside the frame that a rectangle covers.
    pub(crate) fn clip(
        &self,
        x: Range<i32>,
        y: Range<i32>,
    ) -> Option<(Range<usize>, Range<usize>)> {
        let limit = |range: Range<i32>, limit: u32| {
            let inside = |edge: i32| i64::from(edge).clamp(0, limit.into()) as usize;
            let range = inside(range.start)..inside(range.end);
            (!range.is_empty()).then_some(range)
        };
        Some((limit(x, self.width)?, limit(y, self.height)?))
    }

    /// Returns the pixels of a row, which must be inside the frame.
    pub(crate) fn row_mut(&mut self, row: usize) -> &mut [u32] {
        let width = self.width as usize;
        &mut self.pixels[row * width..][..width]
    }
}

/// A pixel is filled if its center is inside a shape, which is also how GPUs decide this.
impl Canvas for Frame<'_> {
    fn size(&self) -> Vec2 {
        Vec2::new(self.width as f32, self.height as f32)
    }

    fn clear(&mut self, color: Color) {
        self.pixels.fill(color.0);
    }

    fn fill_rect(&mut self, position: Vec2, size: Vec2, color: Color) {
        // With `f32`, rounding could move the end to another pixel, and change the size.
        let range = |start: f32, length: f32| {
            let start = f64::from(start);
            first_pixel(start)..first_pixel(start + f64::from(length))
        };
        let (x, y) = (range(position.x, size.x), range(position.y, size.y));
        if let Some((columns, rows)) = self.clip(x, y) {
            for row in rows {
                self.row_mut(row)[columns.clone()].fill(color.0);
            }
        }
    }

    fn draw_sprite(&mut self, position: Vec2, sprite: Sprite) {
        if position.is_nan() {
            return;
        }
        let (x, y) = (
            first_pixel(position.x.into()),
            first_pixel(position.y.into()),
        );
        let columns = x..x.saturating_add_unsigned(sprite.width());
        let rows = y..y.saturating_add_unsigned(sprite.height());
        let Some((columns, rows)) = self.clip(columns, rows) else {
            return;
        };
        // The first visible column and row of the sprite.
        let left = (columns.start as i64 - i64::from(x)) as usize;
        let top = (rows.start as i64 - i64::from(y)) as usize;

        for (sprite_row, row) in (top..).zip(rows) {
            let source = &sprite.pixels()[sprite_row * sprite.width() as usize + left..];
            for (pixel, &color) in self.row_mut(row)[columns.clone()].iter_mut().zip(source) {
                *pixel = blend(*pixel, color);
            }
        }
    }
}

/// Returns the first pixel whose center isn't before `edge`.
pub(crate) fn first_pixel(edge: f64) -> i32 {
    // This rounds up, which floats can't do without std.
    let exact = edge - 0.5;
    let rounded = exact as i32;
    if f64::from(rounded) < exact {
        rounded.saturating_add(1)
    } else {
        rounded
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const W: u32 = 0xFF_FF_FF;

    fn fill(x: f32, y: f32, width: f32, height: f32) -> [u32; 12] {
        let mut pixels = [0; 12];
        Frame::new(&mut pixels, 4, 3).fill_rect(
            Vec2::new(x, y),
            Vec2::new(width, height),
            Color::WHITE,
        );
        pixels
    }

    #[test]
    fn color_layout() {
        let color = Color::rgb(0x12, 0x34, 0x56);
        assert_eq!(color.0, 0x0012_3456);
        assert_eq!(color.to_rgb(), [0x12, 0x34, 0x56]);
    }

    #[test]
    #[rustfmt::skip]
    fn fills_only_the_rect() {
        assert_eq!(fill(1.0, 1.0, 2.0, 1.0), [
            0, 0, 0, 0,
            0, W, W, 0,
            0, 0, 0, 0,
        ]);
    }

    #[test]
    #[rustfmt::skip]
    fn clips_at_the_edges() {
        assert_eq!(fill(-1.0, -1.0, 2.0, 2.0), [
            W, 0, 0, 0,
            0, 0, 0, 0,
            0, 0, 0, 0,
        ]);
        assert_eq!(fill(3.0, 2.0, 5.0, 5.0), [
            0, 0, 0, 0,
            0, 0, 0, 0,
            0, 0, 0, W,
        ]);
    }

    #[test]
    #[rustfmt::skip]
    fn fills_pixels_whose_center_is_covered() {
        // The left and top edges just reach a center, and the others just miss one.
        assert_eq!(fill(0.5, 0.5, 2.0, 1.0), [
            W, W, 0, 0,
            0, 0, 0, 0,
            0, 0, 0, 0,
        ]);
        assert_eq!(fill(0.51, 0.51, 2.0, 1.0), [
            0, 0, 0, 0,
            0, W, W, 0,
            0, 0, 0, 0,
        ]);
        // Rectangles that touch leave no gap and don't overlap.
        for i in 0..100 {
            let edge = i as f32 * 0.04;
            let left = fill(0.0, 0.0, edge, 3.0);
            let right = fill(edge, 0.0, 4.0 - edge, 3.0);
            assert!(left.iter().zip(right).all(|(left, right)| left ^ right == W));
        }
    }

    #[test]
    fn rects_keep_their_size_wherever_they_are() {
        for center in [0.5_f32, 1.5, 7.5] {
            // Every possible position close to the center of a pixel.
            for bits in center.to_bits() - 8..=center.to_bits() + 8 {
                let mut pixels = [0; 64];
                let position = Vec2::new(0.0, f32::from_bits(bits));
                let size = Vec2::new(1.0, 32.0);
                Frame::new(&mut pixels, 1, 64).fill_rect(position, size, Color::WHITE);
                assert_eq!(pixels.iter().filter(|&&pixel| pixel == W).count(), 32);
            }
        }
    }

    #[test]
    fn rounds_the_same_way_on_both_sides_of_zero() {
        let pixels = [-1.51, -1.5, -0.51, -0.5, 0.0, 0.5, 0.51, 1.5].map(first_pixel);
        assert_eq!(pixels, [-2, -2, -1, -1, 0, 0, 1, 1]);
    }

    #[test]
    fn handles_extreme_rects() {
        assert_eq!(fill(4.0, 0.0, 1.0, 1.0), [0; 12]);
        assert_eq!(fill(0.0, -5.0, 4.0, 5.0), [0; 12]);
        assert_eq!(fill(2.0, 1.0, -2.0, 1.0), [0; 12]);
        assert_eq!(fill(2.0, 1.0, 0.0, 1.0), [0; 12]);
        assert_eq!(fill(f32::MAX, f32::MAX, f32::MAX, f32::MAX), [0; 12]);
        assert_eq!(fill(-1e30, -1e30, 2e30, 2e30), [W; 12]);
        assert_eq!(fill(f32::NAN, f32::NAN, f32::NAN, f32::NAN), [0; 12]);
        Frame::new(&mut [], 0, 0).fill_rect(Vec2::ZERO, Vec2::ONE, Color::WHITE);
    }

    #[test]
    #[should_panic(expected = "pixel count must match the frame size")]
    fn rejects_wrong_pixel_count() {
        Frame::new(&mut [0; 5], 2, 3);
    }
}
