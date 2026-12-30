use crate::{Frame, frame::first_pixel, math::Vec2};

/// A small image that can be drawn on a [`Frame`].
#[derive(Debug, Clone, Copy)]
pub struct Sprite<'a> {
    pixels: &'a [u32],
    width: u32,
    height: u32,
}

impl<'a> Sprite<'a> {
    /// Creates a sprite from `0xAARRGGBB` pixels, stored row by row from the top.
    ///
    /// `AA` is the opacity, from `00` for invisible to `FF` for opaque. The colors must not be
    /// premultiplied by it.
    ///
    /// # Panics
    ///
    /// Panics if the number of pixels isn't `width * height`. For a `const` or `static`, that
    /// is an error at compile time.
    pub const fn new(pixels: &'a [u32], width: u32, height: u32) -> Self {
        assert!(
            pixels.len() as u64 == width as u64 * height as u64,
            "pixel count must match the sprite size"
        );
        Self {
            pixels,
            width,
            height,
        }
    }

    /// The width in pixels.
    pub const fn width(&self) -> u32 {
        self.width
    }

    /// The height in pixels.
    pub const fn height(&self) -> u32 {
        self.height
    }
}

impl Frame<'_> {
    /// Draws `sprite` with its top-left corner at `position`, rounded to whole pixels.
    ///
    /// Parts outside the frame are ignored.
    pub fn draw_sprite(&mut self, position: Vec2, sprite: &Sprite<'_>) {
        let (x, y) = (
            first_pixel(position.x.into()),
            first_pixel(position.y.into()),
        );
        let columns = x..x.saturating_add_unsigned(sprite.width);
        let rows = y..y.saturating_add_unsigned(sprite.height);
        let Some((columns, rows)) = self.clip(columns, rows) else {
            return;
        };
        // The first visible column and row of the sprite.
        let left = (columns.start as i64 - i64::from(x)) as usize;
        let top = (rows.start as i64 - i64::from(y)) as usize;

        for (sprite_row, row) in (top..).zip(rows) {
            let source = &sprite.pixels[sprite_row * sprite.width as usize + left..];
            for (pixel, &color) in self.row_mut(row)[columns.clone()].iter_mut().zip(source) {
                *pixel = blend(*pixel, color);
            }
        }
    }
}

/// Puts an `0xAARRGGBB` color over an opaque one.
fn blend(under: u32, over: u32) -> u32 {
    let [alpha, over @ ..] = over.to_be_bytes();
    let [_, under @ ..] = under.to_be_bytes();
    let channel = |i: usize| {
        let [over, under, alpha] = [over[i], under[i], alpha].map(u32::from);
        let sum = over * alpha + under * (255 - alpha);
        ((sum + 127) / 255) as u8
    };
    u32::from_be_bytes([0, channel(0), channel(1), channel(2)])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[rustfmt::skip]
    const SPRITE: Sprite = Sprite::new(
        &[
            0xFF00_0001, 0xFF00_0002, 0xFF00_0003,
            0xFF00_0004, 0x0012_3456, 0xFF00_0006,
        ],
        3,
        2,
    );

    /// Draws the sprite on a 4x3 frame filled with nines.
    fn draw(x: f32, y: f32) -> [u32; 12] {
        let mut pixels = [9; 12];
        Frame::new(&mut pixels, 4, 3).draw_sprite(Vec2::new(x, y), &SPRITE);
        pixels
    }

    #[test]
    #[rustfmt::skip]
    fn keeps_what_is_behind_transparent_pixels() {
        assert_eq!(draw(1.0, 1.0), [
            9, 9, 9, 9,
            9, 1, 2, 3,
            9, 4, 9, 6,
        ]);
    }

    #[test]
    #[rustfmt::skip]
    fn clips_at_the_edges() {
        assert_eq!(draw(-2.0, -1.0), [
            6, 9, 9, 9,
            9, 9, 9, 9,
            9, 9, 9, 9,
        ]);
        assert_eq!(draw(2.0, 2.0), [
            9, 9, 9, 9,
            9, 9, 9, 9,
            9, 9, 1, 2,
        ]);
    }

    #[test]
    fn handles_positions_outside_the_frame() {
        // Just outside each edge, and further away.
        for x in [f32::MIN, -4.0, -3.0, 4.0, 5.0, f32::MAX] {
            assert_eq!(draw(x, 0.0), [9; 12]);
        }
        for y in [f32::MIN, -3.0, -2.0, 3.0, 4.0, f32::MAX] {
            assert_eq!(draw(0.0, y), [9; 12]);
        }
    }

    #[test]
    fn blends_partly_transparent_pixels() {
        assert_eq!(blend(0x0012_3456, 0x00FF_FFFF), 0x0012_3456);
        assert_eq!(blend(0x0012_3456, 0xFFAB_CDEF), 0x00AB_CDEF);
        assert_eq!(blend(0x0000_00FF, 0x80FF_0000), 0x0080_007F);
        assert_eq!(blend(0x00FF_FFFF, 0x80FF_FFFF), 0x00FF_FFFF);
    }

    #[test]
    #[should_panic(expected = "pixel count must match the sprite size")]
    fn rejects_wrong_pixel_count() {
        Sprite::new(&[0; 5], 2, 3);
    }
}
