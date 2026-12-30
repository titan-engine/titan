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
/// #[derive(Default)]
/// struct Player {
///     x: f32,
///     previous_x: f32,
/// }
///
/// impl Game for Player {
///     fn update(&mut self, input: &Input, dt: Duration) {
///         self.previous_x = self.x;
///         if input.is_down(Key::ArrowRight) {
///             self.x += 100.0 * dt.as_secs_f32();
///         }
///     }
/// }
///
/// impl Draw<Frame<'_>> for Player {
///     fn draw(&self, frame: &mut Frame<'_>, interpolation: f32) {
///         let x = self.previous_x + (self.x - self.previous_x) * interpolation;
///         frame.clear(Color::BLACK);
///         frame.fill_rect(x as i32, 10, 16, 16, Color::WHITE);
///     }
/// }
/// ```
pub trait Game {
    /// The time that each update advances the game by.
    ///
    /// This is 1/120 of a second by default. Shorter steps are more precise, but take more
    /// computing power.
    const STEP: Duration = Duration::from_nanos(1_000_000_000 / 120);

    /// Advances the game by `dt`, which is always [`STEP`](Self::STEP).
    ///
    /// Because the time step never varies, the game behaves the same at every frame rate.
    /// There can be several updates between two frames, or none.
    fn update(&mut self, input: &Input, dt: Duration);
}

/// Draws a game using the renderer `R`.
///
/// This is separate from [`Game`] so that game logic isn't tied to a renderer. A game can
/// support several, such as the software-rendered [`Frame`](crate::Frame) and a GPU, by
/// implementing this once for each.
pub trait Draw<R: ?Sized> {
    /// Draws the game at a moment between the previous update and the latest one.
    ///
    /// Frames rarely line up with updates, so drawing only the latest state would make
    /// movement look uneven. `interpolation` says how far to go from the previous state, at 0,
    /// to the latest one, at 1. Things that don't move smoothly can ignore it.
    ///
    /// For vectors, use [`Vec2::lerp_monotonic`](crate::math::Vec2::lerp_monotonic) or its 3D
    /// version. With the plain `lerp`, rounding can make things that stand still flicker.
    fn draw(&self, renderer: &mut R, interpolation: f32);
}
