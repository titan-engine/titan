//! Sprites that bounce around. Hold space to add more, and press backspace to start over.

#![no_std]

extern crate alloc;

use alloc::{format, vec::Vec};
use core::time::Duration;

use titan_core::{Audio, Canvas, Color, Config, Draw, Game, Input, Key, Sprite, math::Vec2};

/// How the game is shown.
pub const CONFIG: Config = Config {
    title: "Sprites",
    width: SIZE.x as u32,
    height: SIZE.y as u32,
};

const SIZE: Vec2 = Vec2::new(320.0, 180.0);

const SPRITES: [Sprite; 3] = [
    Sprite::new(&ALIEN, 11, 8),
    Sprite::new(&GHOST, 10, 9),
    Sprite::new(&GEM, 7, 7),
];

static ALIEN: [u32; 11 * 8] = paint(
    [
        b"..#.....#..",
        b"...#...#...",
        b"..#######..",
        b".##.###.##.",
        b"###########",
        b"#.#######.#",
        b"#.#.....#.#",
        b"...##.##...",
    ],
    0xFF52_C4A1,
);

/// This one is translucent.
static GHOST: [u32; 10 * 9] = paint(
    [
        b"...####...",
        b".########.",
        b".########.",
        b"##..##..##",
        b"##..##..##",
        b"##########",
        b"##########",
        b"##########",
        b"#.##..##.#",
    ],
    0x90EC_EEF6,
);

static GEM: [u32; 7 * 7] = paint(
    [
        b"...#...", b"..###..", b".#####.", b"#######", b".#####.", b"..###..", b"...#...",
    ],
    0xFFFF_B03B,
);

/// Turns every `#` into a pixel of this color.
const fn paint<const WIDTH: usize, const HEIGHT: usize, const LENGTH: usize>(
    rows: [&[u8; WIDTH]; HEIGHT],
    color: u32,
) -> [u32; LENGTH] {
    let mut pixels = [0; LENGTH];
    let mut i = 0;
    while i < LENGTH {
        if rows[i / WIDTH][i % WIDTH] == b'#' {
            pixels[i] = color;
        }
        i += 1;
    }
    pixels
}

struct Actor {
    sprite: Sprite,
    position: Vec2,
    /// The position before the latest update.
    previous: Vec2,
    /// In pixels per second.
    velocity: Vec2,
}

/// The state of the game.
pub struct Sprites {
    actors: Vec<Actor>,
    random_state: u32,
}

impl Sprites {
    /// Starts with a few sprites.
    pub fn new() -> Self {
        let mut game = Self {
            actors: Vec::new(),
            random_state: 1,
        };
        game.start_over();
        game
    }

    fn start_over(&mut self) {
        self.actors.clear();
        for _ in 0..30 {
            self.add_actor();
        }
    }

    fn add_actor(&mut self) {
        let sprite = SPRITES[self.actors.len() % SPRITES.len()];
        let position = Vec2::new(self.random(), self.random()) * room_for(sprite);
        let direction = Vec2::new(self.random(), self.random()) * 2.0 - 1.0;
        self.actors.push(Actor {
            sprite,
            position,
            previous: position,
            velocity: direction * 80.0,
        });
    }

    /// Returns a number between 0 and 1.
    fn random(&mut self) -> f32 {
        // A linear congruential generator, whose high bits are the most random ones.
        self.random_state = self
            .random_state
            .wrapping_mul(1_664_525)
            .wrapping_add(1_013_904_223);
        (self.random_state >> 16) as f32 / 65_536.0
    }
}

/// Returns the highest position where `sprite` is still completely visible.
fn room_for(sprite: Sprite) -> Vec2 {
    SIZE - Vec2::new(sprite.width() as f32, sprite.height() as f32)
}

impl Default for Sprites {
    fn default() -> Self {
        Self::new()
    }
}

impl Game for Sprites {
    fn update(&mut self, input: &Input, _: &mut dyn Audio, dt: Duration) {
        if input.just_pressed(Key::Backspace) {
            self.start_over();
        }
        if input.is_down(Key::Space) {
            for _ in 0..10 {
                self.add_actor();
            }
        }

        for actor in &mut self.actors {
            actor.previous = actor.position;
            actor.position += actor.velocity * dt.as_secs_f32();
            // Turn around at the edges.
            let room = room_for(actor.sprite);
            let speed = actor.velocity.abs();
            if actor.position.x < 0.0 {
                actor.velocity.x = speed.x;
            } else if actor.position.x > room.x {
                actor.velocity.x = -speed.x;
            }
            if actor.position.y < 0.0 {
                actor.velocity.y = speed.y;
            } else if actor.position.y > room.y {
                actor.velocity.y = -speed.y;
            }
        }
    }
}

impl<C: Canvas> Draw<C> for Sprites {
    fn draw(&self, canvas: &mut C, interpolation: f32) {
        canvas.clear(Color::rgb(24, 26, 38));
        for actor in &self.actors {
            let position = actor.previous.lerp_monotonic(actor.position, interpolation);
            canvas.draw_sprite(position, actor.sprite);
        }
        let text = format!("{} sprites\nHold space for more", self.actors.len());
        canvas.draw_text(Vec2::splat(4.0), &text, 1, Color::WHITE);
    }
}
