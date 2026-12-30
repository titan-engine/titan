//! Move a rectangle with the arrow keys or WASD, and press space to change its color.

use std::{error::Error, time::Duration};

use titan_core::{Color, Config, Draw, Frame, Game, Input, Key};

const CONFIG: Config = Config {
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

struct Rectangle {
    x: f32,
    y: f32,
    color: usize,
}

impl Game for Rectangle {
    fn update(&mut self, input: &Input, dt: Duration) {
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
    fn draw(&self, frame: &mut Frame<'_>) {
        frame.clear(Color::rgb(24, 26, 38));
        frame.fill_rect(self.x as i32, self.y as i32, 32, 20, COLORS[self.color]);
    }
}

fn main() -> Result<(), Box<dyn Error>> {
    let game = Rectangle {
        x: 144.0,
        y: 80.0,
        color: 0,
    };
    titan_desktop::run(CONFIG, game)
}
