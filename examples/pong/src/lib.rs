//! Pong for two players: W and S move the left paddle, the arrow keys the right one.

#![no_std]

extern crate alloc;

use alloc::string::ToString;
use core::time::Duration;

use titan_core::{Color, Config, Draw, Frame, Game, Input, Key, text_size};

/// How the game is shown.
pub const CONFIG: Config = Config {
    title: "Pong",
    width: WIDTH as u32,
    height: HEIGHT as u32,
};

// Lengths are in pixels, and speeds in pixels per second.
const WIDTH: f32 = 320.0;
const HEIGHT: f32 = 180.0;

const PADDLE_WIDTH: f32 = 4.0;
const PADDLE_HEIGHT: f32 = 32.0;
const PADDLE_SPEED: f32 = 180.0;
/// The space between a paddle and the edge behind it.
const PADDLE_MARGIN: f32 = 12.0;

const BALL_SIZE: f32 = 4.0;
const BALL_START: (f32, f32) = ((WIDTH - BALL_SIZE) / 2.0, (HEIGHT - BALL_SIZE) / 2.0);
/// The horizontal speed of the ball, which grows with every hit.
const SERVE_SPEED: f32 = 130.0;
const SPEED_PER_HIT: f32 = 12.0;
/// At this speed, the ball still moves less than its own size per update, so it can't skip
/// through a paddle.
const MAX_SPEED: f32 = 400.0;

const WINNING_SCORE: u32 = 5;
const SERVE_DELAY: Duration = Duration::from_millis(800);

const BACKGROUND: Color = Color::rgb(24, 26, 38);
const FOREGROUND: Color = Color::rgb(236, 238, 246);
const DIMMED: Color = Color::rgb(78, 84, 112);
const ACCENT: Color = Color::rgb(255, 176, 59);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Side {
    Left,
    Right,
}

impl Side {
    fn other(self) -> Self {
        match self {
            Self::Left => Self::Right,
            Self::Right => Self::Left,
        }
    }

    /// The horizontal direction towards this side.
    fn direction(self) -> f32 {
        match self {
            Self::Left => -1.0,
            Self::Right => 1.0,
        }
    }

    fn paddle_x(self) -> f32 {
        match self {
            Self::Left => PADDLE_MARGIN,
            Self::Right => WIDTH - PADDLE_MARGIN - PADDLE_WIDTH,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Phase {
    /// Waiting for space to be pressed, before the first match or after one.
    Menu { winner: Option<Side> },
    /// The ball is about to be served.
    Serve { to: Side, wait: Duration },
    /// The ball is moving.
    Rally,
}

/// The top-left corners of everything that moves.
#[derive(Debug, Clone, Copy, PartialEq)]
struct Positions {
    /// The y coordinates of the left and right paddle.
    paddles: [f32; 2],
    ball: (f32, f32),
}

/// The state of the game.
#[derive(Debug)]
pub struct Pong {
    phase: Phase,
    scores: [u32; 2],
    velocity: (f32, f32),
    current: Positions,
    /// The positions before the latest update, for smooth drawing.
    previous: Positions,
}

impl Pong {
    /// Creates a game that waits for the players to start.
    pub fn new() -> Self {
        let start = Positions {
            paddles: [(HEIGHT - PADDLE_HEIGHT) / 2.0; 2],
            ball: BALL_START,
        };
        Self {
            phase: Phase::Menu { winner: None },
            scores: [0; 2],
            velocity: (0.0, 0.0),
            current: start,
            previous: start,
        }
    }

    fn prepare_serve(&mut self, to: Side) {
        self.phase = Phase::Serve {
            to,
            wait: SERVE_DELAY,
        };
        self.current.ball = BALL_START;
        // The ball jumps to the center, so don't draw it on the way there.
        self.previous.ball = BALL_START;
    }

    fn serve(&mut self, to: Side) {
        // Alternate between up and down, so that not every serve is the same.
        let points: u32 = self.scores.iter().sum();
        let vertical = if points.is_multiple_of(2) { 0.4 } else { -0.4 };
        self.velocity = (to.direction() * SERVE_SPEED, vertical * SERVE_SPEED);
        self.phase = Phase::Rally;
    }

    fn score(&mut self, side: Side) {
        self.scores[side as usize] += 1;
        if self.scores[side as usize] == WINNING_SCORE {
            self.phase = Phase::Menu { winner: Some(side) };
        } else {
            self.prepare_serve(side.other());
        }
    }

    fn move_paddles(&mut self, input: &Input, seconds: f32) {
        let keys = [(Key::KeyW, Key::KeyS), (Key::ArrowUp, Key::ArrowDown)];
        for (y, (up, down)) in self.current.paddles.iter_mut().zip(keys) {
            let direction = f32::from(input.is_down(down)) - f32::from(input.is_down(up));
            *y = (*y + direction * PADDLE_SPEED * seconds).clamp(0.0, HEIGHT - PADDLE_HEIGHT);
        }
    }

    fn move_ball(&mut self, seconds: f32) {
        let (x, y) = &mut self.current.ball;
        *x += self.velocity.0 * seconds;
        *y += self.velocity.1 * seconds;

        // Bounce off the top and bottom.
        if *y < 0.0 {
            *y = -*y;
            self.velocity.1 = self.velocity.1.abs();
        } else if *y > HEIGHT - BALL_SIZE {
            *y = 2.0 * (HEIGHT - BALL_SIZE) - *y;
            self.velocity.1 = -self.velocity.1.abs();
        }

        let side = if self.velocity.0 < 0.0 {
            Side::Left
        } else {
            Side::Right
        };
        self.bounce_off_paddle(side);

        let (x, _) = self.current.ball;
        if x < -BALL_SIZE || x > WIDTH {
            self.score(side.other());
        }
    }

    fn bounce_off_paddle(&mut self, side: Side) {
        let (x, y) = self.current.ball;
        let paddle_x = side.paddle_x();
        let paddle_y = self.current.paddles[side as usize];
        let hit = x < paddle_x + PADDLE_WIDTH
            && x + BALL_SIZE > paddle_x
            && y < paddle_y + PADDLE_HEIGHT
            && y + BALL_SIZE > paddle_y;
        if !hit {
            return;
        }

        // Where the ball hit, from -1 at the top of the paddle to 1 at the bottom.
        let reach = (PADDLE_HEIGHT + BALL_SIZE) / 2.0;
        let offset = (y + BALL_SIZE / 2.0 - paddle_y - PADDLE_HEIGHT / 2.0) / reach;
        let speed = (self.velocity.0.abs() + SPEED_PER_HIT).min(MAX_SPEED);
        self.velocity = (-side.direction() * speed, offset * speed);

        // Put the ball in front of the paddle, so that it can't hit it twice.
        self.current.ball.0 = match side {
            Side::Left => paddle_x + PADDLE_WIDTH,
            Side::Right => paddle_x - BALL_SIZE,
        };
    }
}

impl Default for Pong {
    fn default() -> Self {
        Self::new()
    }
}

impl Game for Pong {
    fn update(&mut self, input: &Input, dt: Duration) {
        self.previous = self.current;
        self.move_paddles(input, dt.as_secs_f32());

        match self.phase {
            Phase::Menu { .. } => {
                if input.just_pressed(Key::Space) {
                    self.scores = [0; 2];
                    self.prepare_serve(Side::Right);
                }
            }
            Phase::Serve { to, wait } => match wait.checked_sub(dt) {
                Some(wait) => self.phase = Phase::Serve { to, wait },
                None => self.serve(to),
            },
            Phase::Rally => self.move_ball(dt.as_secs_f32()),
        }
    }
}

impl Draw<Frame<'_>> for Pong {
    fn draw(&self, frame: &mut Frame<'_>, interpolation: f32) {
        frame.clear(BACKGROUND);
        for (side, x) in [(Side::Left, WIDTH / 4.0), (Side::Right, WIDTH * 3.0 / 4.0)] {
            let score = self.scores[side as usize].to_string();
            draw_centered(frame, x, 12, &score, 4, DIMMED);
        }

        let blend = |from: f32, to: f32| from + (to - from) * interpolation;
        for side in [Side::Left, Side::Right] {
            let y = blend(
                self.previous.paddles[side as usize],
                self.current.paddles[side as usize],
            );
            fill(
                frame,
                side.paddle_x(),
                y,
                PADDLE_WIDTH,
                PADDLE_HEIGHT,
                FOREGROUND,
            );
        }

        if let Phase::Menu { winner } = self.phase {
            let (title, hint) = match winner {
                None => ("PONG", "Press space to start"),
                Some(Side::Left) => ("Left wins!", "Press space to play again"),
                Some(Side::Right) => ("Right wins!", "Press space to play again"),
            };
            draw_centered(frame, WIDTH / 2.0, 64, title, 3, ACCENT);
            draw_centered(frame, WIDTH / 2.0, 100, hint, 1, FOREGROUND);
            let keys = "Left: W and S\nRight: Up and Down";
            draw_centered(frame, WIDTH / 2.0, 150, keys, 1, DIMMED);
            return;
        }

        for y in (4..HEIGHT as i32).step_by(12) {
            frame.fill_rect(WIDTH as i32 / 2 - 1, y, 2, 6, DIMMED);
        }
        let x = blend(self.previous.ball.0, self.current.ball.0);
        let y = blend(self.previous.ball.1, self.current.ball.1);
        fill(frame, x, y, BALL_SIZE, BALL_SIZE, ACCENT);
    }
}

fn fill(frame: &mut Frame<'_>, x: f32, y: f32, width: f32, height: f32, color: Color) {
    frame.fill_rect(x as i32, y as i32, width as u32, height as u32, color);
}

/// Draws text with every line centered around `x`.
fn draw_centered(frame: &mut Frame<'_>, x: f32, y: i32, text: &str, scale: u32, color: Color) {
    let mut y = y;
    for line in text.split('\n') {
        let (width, height) = text_size(line, scale);
        frame.draw_text(x as i32 - width as i32 / 2, y, line, scale, color);
        y += (height + scale) as i32;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Updates the game a number of times while `keys` are pressed.
    fn step(game: &mut Pong, keys: &[Key], times: u32) {
        let mut input = Input::default();
        for &key in keys {
            input.press(key);
        }
        for _ in 0..times {
            game.update(&input, Pong::STEP);
        }
    }

    /// A game with the ball in motion.
    fn rally(ball: (f32, f32), velocity: (f32, f32)) -> Pong {
        let mut game = Pong::new();
        game.phase = Phase::Rally;
        game.current.ball = ball;
        game.velocity = velocity;
        game
    }

    /// Updates the game until the ball is no longer in play.
    fn finish_rally(game: &mut Pong) {
        for _ in 0..10_000 {
            if game.phase != Phase::Rally {
                return;
            }
            step(game, &[], 1);
        }
        panic!("the rally doesn't end");
    }

    #[test]
    fn space_starts_the_match_and_the_ball_is_served_after_a_delay() {
        let mut game = Pong::new();
        step(&mut game, &[], 500);
        assert_eq!(game.phase, Phase::Menu { winner: None });

        step(&mut game, &[Key::Space], 1);
        step(&mut game, &[], 90);
        assert!(matches!(
            game.phase,
            Phase::Serve {
                to: Side::Right,
                ..
            }
        ));
        assert_eq!(game.current.ball, BALL_START);

        step(&mut game, &[], 20);
        assert_eq!(game.phase, Phase::Rally);
        assert!(game.current.ball.0 > BALL_START.0);
    }

    #[test]
    fn paddles_move_separately_and_stay_on_screen() {
        let mut game = Pong::new();
        let [_, right] = game.current.paddles;
        step(&mut game, &[Key::KeyW], 10);
        assert!(game.current.paddles[0] < right);
        assert_eq!(game.current.paddles[1], right);

        step(&mut game, &[Key::KeyW, Key::ArrowDown], 500);
        assert_eq!(game.current.paddles, [0.0, HEIGHT - PADDLE_HEIGHT]);
        step(&mut game, &[Key::KeyW, Key::KeyS], 10);
        assert_eq!(game.current.paddles[0], 0.0);
    }

    #[test]
    fn ball_bounces_off_the_top_and_bottom() {
        let mut game = rally((160.0, 0.5), (0.0, -120.0));
        step(&mut game, &[], 1);
        assert!(game.current.ball.1 >= 0.0 && game.velocity.1 == 120.0);

        let mut game = rally((160.0, HEIGHT - BALL_SIZE - 0.5), (0.0, 120.0));
        step(&mut game, &[], 1);
        assert!(game.current.ball.1 <= HEIGHT - BALL_SIZE && game.velocity.1 == -120.0);
    }

    #[test]
    fn paddles_return_the_ball_faster_and_aim_it() {
        let hit = |y_offset: f32| {
            let mut game = rally((20.0, BALL_START.1 + y_offset), (-SERVE_SPEED, 0.0));
            step(&mut game, &[], 10);
            assert_eq!(game.velocity.0, SERVE_SPEED + SPEED_PER_HIT);
            game.velocity.1
        };
        assert_eq!(hit(0.0), 0.0);
        assert!(hit(-15.0) < hit(-5.0) && hit(-5.0) < 0.0);
        assert!(hit(15.0) > hit(5.0) && hit(5.0) > 0.0);
    }

    #[test]
    fn missing_the_ball_gives_the_other_side_a_point() {
        let mut game = rally((20.0, 5.0), (-200.0, 0.0));
        finish_rally(&mut game);
        assert_eq!(game.scores, [0, 1]);
        assert!(matches!(game.phase, Phase::Serve { to: Side::Left, .. }));
        // The ball must not be drawn between the edge and the center.
        assert_eq!(game.previous.ball, BALL_START);
    }

    #[test]
    fn five_points_win_and_space_restarts() {
        let mut game = Pong::new();
        for points in 1..=WINNING_SCORE {
            game.phase = Phase::Rally;
            game.current.ball = (300.0, 5.0);
            game.velocity = (200.0, 0.0);
            finish_rally(&mut game);
            assert_eq!(game.scores, [points, 0]);
        }
        let winner = Some(Side::Left);
        assert_eq!(game.phase, Phase::Menu { winner });

        step(&mut game, &[Key::Space], 1);
        assert_eq!(game.scores, [0, 0]);
        assert!(matches!(game.phase, Phase::Serve { .. }));
    }

    #[test]
    fn fast_balls_never_skip_through_a_paddle() {
        // Try many starting points, so that updates land everywhere around the paddle.
        for i in 0..200 {
            let start = 40.0 + i as f32 * 0.05;
            let mut game = rally((start, BALL_START.1), (-MAX_SPEED, 0.0));
            step(&mut game, &[], 20);
            assert!(game.velocity.0 > 0.0, "missed when starting at {start}");

            let mut game = rally((WIDTH - start, BALL_START.1), (MAX_SPEED, 0.0));
            step(&mut game, &[], 20);
            assert!(game.velocity.0 < 0.0, "missed when starting at {start}");
        }
    }

    #[test]
    fn long_rallies_stay_on_screen() {
        let mut game = rally(BALL_START, (SERVE_SPEED, 60.0));
        for i in 0..20_000 {
            // Keep the ball on the paddles, but hit it with a different part each time.
            let y = game.current.ball.1 - (i / 97 % 30) as f32;
            game.current.paddles = [y.clamp(0.0, HEIGHT - PADDLE_HEIGHT); 2];
            step(&mut game, &[], 1);
            let (x, y) = game.current.ball;
            assert!((0.0..=WIDTH - BALL_SIZE).contains(&x), "x is {x}");
            assert!((0.0..=HEIGHT - BALL_SIZE).contains(&y), "y is {y}");
        }
        assert_eq!(game.scores, [0, 0]);
        assert_eq!(game.velocity.0.abs(), MAX_SPEED);
    }
}
