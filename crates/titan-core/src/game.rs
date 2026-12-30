use core::time::Duration;

use crate::Input;

/// A game's state and logic, independent of platform and renderer.
///
/// To put something on screen, also implement [`Draw`].
///
/// ```
/// use std::time::Duration;
/// use titan_core::{Color, Draw, Frame, Game, Input, Key};
///
/// struct Player {
///     x: f32,
/// }
///
/// impl Game for Player {
///     fn update(&mut self, input: &Input, dt: Duration) {
///         if input.is_down(Key::ArrowRight) {
///             self.x += 100.0 * dt.as_secs_f32();
///         }
///     }
/// }
///
/// impl Draw<Frame<'_>> for Player {
///     fn draw(&self, frame: &mut Frame<'_>) {
///         frame.clear(Color::BLACK);
///         frame.fill_rect(self.x as i32, 10, 16, 16, Color::WHITE);
///     }
/// }
/// ```
pub trait Game {
    /// Advances the game by `dt`, the time since the previous update.
    fn update(&mut self, input: &Input, dt: Duration);
}

/// Draws a game using the renderer `R`.
///
/// This is separate from [`Game`] so that game logic isn't tied to a renderer. A game can
/// support several, such as the software-rendered [`Frame`](crate::Frame) and a GPU, by
/// implementing this once for each.
pub trait Draw<R: ?Sized> {
    /// Draws the current state.
    fn draw(&self, renderer: &mut R);
}
