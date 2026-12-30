use crate::{Color, Sprite, math::Vec2, text};

/// Something that 2D graphics can be drawn on.
///
/// Every 2D renderer implements this, so a game that draws on any canvas runs on all of them:
///
/// ```
/// use titan_core::{Canvas, Color, Draw, math::Vec2};
///
/// struct Player {
///     position: Vec2,
/// }
///
/// impl<C: Canvas> Draw<C> for Player {
///     fn draw(&self, canvas: &mut C, _interpolation: f32) {
///         canvas.clear(Color::BLACK);
///         canvas.fill_rect(self.position, Vec2::splat(16.0), Color::WHITE);
///         canvas.draw_text(Vec2::new(8.0, 8.0), "Score: 3", 1, Color::WHITE);
///     }
/// }
/// ```
///
/// Positions are in pixels of the resolution in the game's [`Config`](crate::Config). The
/// origin is the top-left corner, with y pointing down. Positions can lie between two pixels,
/// which renderers with a higher resolution can make use of. Anything outside the canvas is
/// ignored.
///
/// What a canvas contains at the start of a frame depends on the renderer, so games should
/// begin with [`clear`](Self::clear).
pub trait Canvas {
    /// The size of the canvas.
    fn size(&self) -> Vec2;

    /// Fills the whole canvas with `color`.
    fn clear(&mut self, color: Color);

    /// Fills a rectangle whose top-left corner is at `position`.
    ///
    /// Nothing is drawn if the width or height isn't positive.
    fn fill_rect(&mut self, position: Vec2, size: Vec2, color: Color);

    /// Draws `sprite` with its top-left corner at `position`.
    ///
    /// Each pixel of the sprite is as large as one of the canvas. Sprites don't have to be
    /// loaded first. Renderers that use a GPU do that when a sprite is drawn for the first time.
    /// Some GPUs don't support sprites that are wider or taller than about 2000 pixels.
    fn draw_sprite(&mut self, position: Vec2, sprite: Sprite);

    /// Draws `text` in a built-in pixel font, with its top-left corner at `position`.
    ///
    /// Each pixel of the font becomes a square with sides of length `scale`. The font covers
    /// ASCII, and other characters are shown as a box. `\n` starts a new line.
    ///
    /// Use [`draw_text_centered`](Self::draw_text_centered) or [`text_size`](crate::text_size)
    /// to align text.
    fn draw_text(&mut self, position: Vec2, text: &str, scale: u32, color: Color) {
        for (line, offset) in text::lines(text, scale) {
            text::draw_line(self, position + offset, line, scale, color);
        }
    }

    /// Like [`draw_text`](Self::draw_text), but with the middle of every line at `position.x`.
    ///
    /// `position.y` is still the top edge.
    fn draw_text_centered(&mut self, position: Vec2, text: &str, scale: u32, color: Color) {
        for (line, offset) in text::lines(text, scale) {
            // Rounding keeps the text sharp if its width is odd.
            let left = Vec2::new(text::text_size(line, scale).x / 2.0, 0.0).floor();
            text::draw_line(self, position + offset - left, line, scale, color);
        }
    }
}
