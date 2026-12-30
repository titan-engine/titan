use core::time::Duration;

use crate::{Audio, Input};

/// A game's state and logic, independent of platform and renderer.
///
/// To put something on screen, also implement [`Draw`].
///
/// ```
/// use std::time::Duration;
/// use titan_core::{Audio, Canvas, Color, Draw, Game, Input, Key, math::Vec2};
///
/// #[derive(Default)]
/// struct Player {
///     position: Vec2,
///     previous: Vec2,
/// }
///
/// impl Game for Player {
///     fn update(&mut self, input: &Input, _: &mut dyn Audio, dt: Duration) {
///         self.previous = self.position;
///         let direction = input.axis(&[Key::ArrowLeft], &[Key::ArrowRight]);
///         self.position.x += direction * 100.0 * dt.as_secs_f32();
///     }
/// }
///
/// impl<C: Canvas> Draw<C> for Player {
///     fn draw(&self, canvas: &mut C, interpolation: f32) {
///         let position = self.previous.lerp_monotonic(self.position, interpolation);
///         canvas.clear(Color::BLACK);
///         canvas.fill_rect(position, Vec2::splat(16.0), Color::WHITE);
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
    fn update(&mut self, input: &Input, audio: &mut dyn Audio, dt: Duration);
}

/// Draws a game using the renderer `R`.
///
/// This is separate from [`Game`] so that game logic isn't tied to a renderer. 2D games should
/// implement it for every [`Canvas`](crate::Canvas), to support all 2D renderers at once.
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
