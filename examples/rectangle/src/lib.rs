//! Move a rectangle with the arrow keys or WASD, and press space to change its color.

#![no_std]

use core::time::Duration;

use titan_core::{Color, Config, Draw, Frame, Game, Input, Key, math::Vec2};

/// How the game is shown.
pub const CONFIG: Config = Config {
    title: "Rectangle",
    width: 320,
    height: 180,
};

/// Pixels per second.
const SPEED: f32 = 100.0;

const COLORS: [Color; 3] = [
    Color::rgb(255, 176, 59),
    Color::rgb(82, 196, 161),
    Color::rgb(226, 92, 112),
];

/// The state of the game.
pub struct Rectangle {
    position: Vec2,
    /// The position before the latest update.
    previous: Vec2,
    color: usize,
}

impl Rectangle {
    /// Starts with the rectangle in the center.
    pub fn new() -> Self {
        let position = Vec2::new(144.0, 80.0);
        Self {
            position,
            previous: position,
            color: 0,
        }
    }
}

impl Default for Rectangle {
    fn default() -> Self {
        Self::new()
    }
}

impl Game for Rectangle {
    fn update(&mut self, input: &Input, dt: Duration) {
        self.previous = self.position;
        let direction = Vec2::new(
            input.axis(&[Key::ArrowLeft, Key::KeyA], &[Key::ArrowRight, Key::KeyD]),
            input.axis(&[Key::ArrowUp, Key::KeyW], &[Key::ArrowDown, Key::KeyS]),
        );
        // Moving diagonally shouldn't be faster.
        self.position += direction.normalize_or_zero() * SPEED * dt.as_secs_f32();

        if input.just_pressed(Key::Space) {
            self.color = (self.color + 1) % COLORS.len();
        }
    }
}

impl Draw<Frame<'_>> for Rectangle {
    fn draw(&self, frame: &mut Frame<'_>, interpolation: f32) {
        let position = self.previous.lerp_monotonic(self.position, interpolation);
        frame.clear(Color::rgb(24, 26, 38));
        frame.fill_rect(
            position.x as i32,
            position.y as i32,
            32,
            20,
            COLORS[self.color],
        );
    }
}
