//! Move a rectangle with the arrow keys or WASD, and press space to change its color.

#![no_std]

use core::time::Duration;

use titan_core::{Color, Config, Draw, Frame, Game, Input, Key};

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
    x: f32,
    y: f32,
    /// The position before the latest update.
    previous: (f32, f32),
    color: usize,
}

impl Rectangle {
    /// Starts with the rectangle in the center.
    pub fn new() -> Self {
        Self {
            x: 144.0,
            y: 80.0,
            previous: (144.0, 80.0),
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
        self.previous = (self.x, self.y);

        let axis = |negative: [Key; 2], positive: [Key; 2]| {
            let held = |keys: [Key; 2]| f32::from(keys.iter().any(|&key| input.is_down(key)));
            held(positive) - held(negative)
        };
        let distance = SPEED * dt.as_secs_f32();
        self.x += distance * axis([Key::ArrowLeft, Key::KeyA], [Key::ArrowRight, Key::KeyD]);
        self.y += distance * axis([Key::ArrowUp, Key::KeyW], [Key::ArrowDown, Key::KeyS]);

        if input.just_pressed(Key::Space) {
            self.color = (self.color + 1) % COLORS.len();
        }
    }
}

impl Draw<Frame<'_>> for Rectangle {
    fn draw(&self, frame: &mut Frame<'_>, interpolation: f32) {
        let x = self.previous.0 + (self.x - self.previous.0) * interpolation;
        let y = self.previous.1 + (self.y - self.previous.1) * interpolation;
        frame.clear(Color::rgb(24, 26, 38));
        frame.fill_rect(x as i32, y as i32, 32, 20, COLORS[self.color]);
    }
}
