use core::ops::Range;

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
}

/// A software-rendered image, borrowing its pixels from the backend.
///
/// The origin is the top-left corner, with y pointing down.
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

    /// The width in pixels.
    pub fn width(&self) -> u32 {
        self.width
    }

    /// The height in pixels.
    pub fn height(&self) -> u32 {
        self.height
    }

    /// Fills the whole frame with `color`.
    pub fn clear(&mut self, color: Color) {
        self.pixels.fill(color.0);
    }

    /// Fills a rectangle whose top-left corner is at (`x`, `y`).
    ///
    /// Parts outside the frame are ignored.
    pub fn fill_rect(&mut self, x: i32, y: i32, width: u32, height: u32, color: Color) {
        let (columns, rows) = self.clip_rect(x, y, width, height);
        for row in rows {
            self.row_mut(row)[columns.clone()].fill(color.0);
        }
    }

    /// Returns the columns and rows of a rectangle that are inside the frame.
    pub(crate) fn clip_rect(
        &self,
        x: i32,
        y: i32,
        width: u32,
        height: u32,
    ) -> (Range<usize>, Range<usize>) {
        (clip(x, width, self.width), clip(y, height, self.height))
    }

    /// Returns the pixels of a row, which must be inside the frame.
    pub(crate) fn row_mut(&mut self, row: usize) -> &mut [u32] {
        let width = self.width as usize;
        &mut self.pixels[row * width..][..width]
    }
}

/// Limits the span of `len` pixels from `start` to `0..limit`.
fn clip(start: i32, len: u32, limit: u32) -> Range<usize> {
    let limit = i64::from(limit);
    let end = i64::from(start) + i64::from(len);
    i64::from(start).clamp(0, limit) as usize..end.clamp(0, limit) as usize
}

#[cfg(test)]
mod tests {
    use super::*;

    const W: u32 = 0xFF_FF_FF;

    fn fill(x: i32, y: i32, width: u32, height: u32) -> [u32; 12] {
        let mut pixels = [0; 12];
        Frame::new(&mut pixels, 4, 3).fill_rect(x, y, width, height, Color::WHITE);
        pixels
    }

    #[test]
    fn color_layout() {
        assert_eq!(Color::rgb(0x12, 0x34, 0x56).0, 0x0012_3456);
    }

    #[test]
    #[rustfmt::skip]
    fn fills_only_the_rect() {
        assert_eq!(fill(1, 1, 2, 1), [
            0, 0, 0, 0,
            0, W, W, 0,
            0, 0, 0, 0,
        ]);
    }

    #[test]
    #[rustfmt::skip]
    fn clips_at_the_edges() {
        assert_eq!(fill(-1, -1, 2, 2), [
            W, 0, 0, 0,
            0, 0, 0, 0,
            0, 0, 0, 0,
        ]);
        assert_eq!(fill(3, 2, 5, 5), [
            0, 0, 0, 0,
            0, 0, 0, 0,
            0, 0, 0, W,
        ]);
    }

    #[test]
    fn handles_extreme_rects() {
        assert_eq!(fill(4, 0, 1, 1), [0; 12]);
        assert_eq!(fill(0, -5, 4, 5), [0; 12]);
        assert_eq!(fill(i32::MAX, i32::MAX, u32::MAX, u32::MAX), [0; 12]);
        assert_eq!(fill(i32::MIN, i32::MIN, u32::MAX, u32::MAX), [W; 12]);
        Frame::new(&mut [], 0, 0).fill_rect(0, 0, 1, 1, Color::WHITE);
    }

    #[test]
    #[should_panic(expected = "pixel count must match the frame size")]
    fn rejects_wrong_pixel_count() {
        Frame::new(&mut [0; 5], 2, 3);
    }
}
