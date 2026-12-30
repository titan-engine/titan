//! Pong for two players: W and S move the left paddle, the arrow keys the right one.

#![no_std]

extern crate alloc;

use alloc::string::ToString;
use core::time::Duration;

use titan_core::{Audio, Canvas, Color, Config, Draw, Game, Input, Key, Sound, math::Vec2};

/// How the game is shown.
pub const CONFIG: Config = Config {
    title: "Pong",
    width: WIDTH as u32,
    height: HEIGHT as u32,
};

// Lengths are in pixels, and speeds in pixels per second.
const WIDTH: f32 = 320.0;
const HEIGHT: f32 = 180.0;

const PADDLE_SIZE: Vec2 = Vec2::new(4.0, 32.0);
const PADDLE_SPEED: f32 = 180.0;
/// The space between a paddle and the edge behind it.
const PADDLE_MARGIN: f32 = 12.0;

const BALL_SIZE: Vec2 = Vec2::splat(4.0);
const BALL_START: Vec2 = Vec2::new((WIDTH - BALL_SIZE.x) / 2.0, (HEIGHT - BALL_SIZE.y) / 2.0);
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

const PADDLE_HIT: Sound = sound(&beep::<700>(480));
const WALL_HIT: Sound = sound(&beep::<500>(240));
const POINT: Sound = sound(&beep::<3200>(160));

/// The number of samples per second of all sounds.
const SAMPLE_RATE: u32 = 8000;

const fn sound(samples: &'static [f32]) -> Sound {
    Sound::new(samples, SAMPLE_RATE).with_volume(0.2)
}

/// Generates a square wave with this frequency, which fades out to end without a click.
///
/// It fades in 16 steps, like on old game consoles. Smooth fades hardly compress, which would
/// make the web version larger to download.
const fn beep<const LENGTH: usize>(frequency: usize) -> [f32; LENGTH] {
    let mut samples = [0.0; LENGTH];
    let mut i = 0;
    while i < LENGTH {
        let is_high = (i * frequency * 2 / SAMPLE_RATE as usize).is_multiple_of(2);
        let volume = ((LENGTH - i) * 16 / LENGTH) as f32 / 16.0;
        samples[i] = if is_high { volume } else { -volume };
        i += 1;
    }
    samples
}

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

    fn paddle_start(self) -> Vec2 {
        let x = match self {
            Self::Left => PADDLE_MARGIN,
            Self::Right => WIDTH - PADDLE_MARGIN - PADDLE_SIZE.x,
        };
        Vec2::new(x, (HEIGHT - PADDLE_SIZE.y) / 2.0)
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
    /// The left and the right paddle.
    paddles: [Vec2; 2],
    ball: Vec2,
}

/// The state of the game.
#[derive(Debug)]
pub struct Pong {
    phase: Phase,
    scores: [u32; 2],
    velocity: Vec2,
    current: Positions,
    /// The positions before the latest update, for smooth drawing.
    previous: Positions,
}

impl Pong {
    /// Creates a game that waits for the players to start.
    pub fn new() -> Self {
        let start = Positions {
            paddles: [Side::Left.paddle_start(), Side::Right.paddle_start()],
            ball: BALL_START,
        };
        Self {
            phase: Phase::Menu { winner: None },
            scores: [0; 2],
            velocity: Vec2::ZERO,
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
        self.velocity = Vec2::new(to.direction(), vertical) * SERVE_SPEED;
        self.phase = Phase::Rally;
    }

    fn score(&mut self, side: Side, audio: &mut dyn Audio) {
        audio.play(POINT);
        self.scores[side as usize] += 1;
        if self.scores[side as usize] == WINNING_SCORE {
            self.phase = Phase::Menu { winner: Some(side) };
        } else {
            self.prepare_serve(side.other());
        }
    }

    fn move_paddles(&mut self, input: &Input, seconds: f32) {
        let keys = [(Key::KeyW, Key::KeyS), (Key::ArrowUp, Key::ArrowDown)];
        for (paddle, (up, down)) in self.current.paddles.iter_mut().zip(keys) {
            let y = paddle.y + input.axis(&[up], &[down]) * PADDLE_SPEED * seconds;
            paddle.y = y.clamp(0.0, HEIGHT - PADDLE_SIZE.y);
        }
    }

    fn move_ball(&mut self, seconds: f32, audio: &mut dyn Audio) {
        let ball = &mut self.current.ball;
        *ball += self.velocity * seconds;

        // Bounce off the top and bottom.
        let bottom = HEIGHT - BALL_SIZE.y;
        if ball.y < 0.0 {
            ball.y = -ball.y;
            self.velocity.y = self.velocity.y.abs();
            audio.play(WALL_HIT);
        } else if ball.y > bottom {
            ball.y = 2.0 * bottom - ball.y;
            self.velocity.y = -self.velocity.y.abs();
            audio.play(WALL_HIT);
        }

        let side = if self.velocity.x < 0.0 {
            Side::Left
        } else {
            Side::Right
        };
        self.bounce_off_paddle(side, audio);

        let x = self.current.ball.x;
        if x < -BALL_SIZE.x || x > WIDTH {
            self.score(side.other(), audio);
        }
    }

    fn bounce_off_paddle(&mut self, side: Side, audio: &mut dyn Audio) {
        let paddle = self.current.paddles[side as usize];
        let ball = &mut self.current.ball;
        let hit = ball.cmplt(paddle + PADDLE_SIZE) & (*ball + BALL_SIZE).cmpgt(paddle);
        if !hit.all() {
            return;
        }
        audio.play(PADDLE_HIT);

        // Where the ball hit, from -1 at the top of the paddle to 1 at the bottom.
        let distance = ball.y + BALL_SIZE.y / 2.0 - paddle.y - PADDLE_SIZE.y / 2.0;
        let offset = distance / ((PADDLE_SIZE.y + BALL_SIZE.y) / 2.0);
        let speed = (self.velocity.x.abs() + SPEED_PER_HIT).min(MAX_SPEED);
        self.velocity = Vec2::new(-side.direction(), offset) * speed;

        // Put the ball in front of the paddle, so that it can't hit it twice.
        ball.x = match side {
            Side::Left => paddle.x + PADDLE_SIZE.x,
            Side::Right => paddle.x - BALL_SIZE.x,
        };
    }
}

impl Default for Pong {
    fn default() -> Self {
        Self::new()
    }
}

impl Game for Pong {
    fn update(&mut self, input: &Input, audio: &mut dyn Audio, dt: Duration) {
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
            Phase::Rally => self.move_ball(dt.as_secs_f32(), audio),
        }
    }
}

impl<C: Canvas> Draw<C> for Pong {
    fn draw(&self, canvas: &mut C, interpolation: f32) {
        const CENTER: f32 = WIDTH / 2.0;

        canvas.clear(BACKGROUND);
        for (score, x) in self.scores.iter().zip([WIDTH / 4.0, WIDTH * 3.0 / 4.0]) {
            canvas.draw_text_centered(Vec2::new(x, 12.0), &score.to_string(), 4, DIMMED);
        }
        for (previous, current) in self.previous.paddles.iter().zip(self.current.paddles) {
            let paddle = previous.lerp_monotonic(current, interpolation);
            canvas.fill_rect(paddle, PADDLE_SIZE, FOREGROUND);
        }

        if let Phase::Menu { winner } = self.phase {
            let (title, hint) = match winner {
                None => ("PONG", "Press space to start"),
                Some(Side::Left) => ("Left wins!", "Press space to play again"),
                Some(Side::Right) => ("Right wins!", "Press space to play again"),
            };
            let keys = "Left: W and S\nRight: Up and Down";
            canvas.draw_text_centered(Vec2::new(CENTER, 64.0), title, 3, ACCENT);
            canvas.draw_text_centered(Vec2::new(CENTER, 100.0), hint, 1, FOREGROUND);
            canvas.draw_text_centered(Vec2::new(CENTER, 150.0), keys, 1, DIMMED);
            return;
        }

        for y in (4..HEIGHT as i32).step_by(12) {
            let dash = Vec2::new(CENTER - 1.0, y as f32);
            canvas.fill_rect(dash, Vec2::new(2.0, 6.0), DIMMED);
        }
        let ball = self
            .previous
            .ball
            .lerp_monotonic(self.current.ball, interpolation);
        canvas.fill_rect(ball, BALL_SIZE, ACCENT);
    }
}

#[cfg(test)]
mod tests {
    use alloc::{vec, vec::Vec};

    use titan_core::Silence;

    use super::*;

    /// Remembers which sounds were played.
    #[derive(Default)]
    struct Recorder(Vec<Sound>);

    impl Audio for Recorder {
        fn play(&mut self, sound: Sound) {
            self.0.push(sound);
        }

        fn stop(&mut self, _: u32) {}
    }

    /// Updates the game a number of times while `keys` are pressed.
    fn step(game: &mut Pong, keys: &[Key], times: u32) {
        let mut input = Input::default();
        for &key in keys {
            input.press(key);
        }
        for _ in 0..times {
            game.update(&input, &mut Silence, Pong::STEP);
        }
    }

    /// A game with the ball in motion.
    fn rally(ball: Vec2, velocity: Vec2) -> Pong {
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
        assert!(game.current.ball.x > BALL_START.x);
    }

    #[test]
    fn paddles_move_separately_and_stay_on_screen() {
        let mut game = Pong::new();
        let [_, right] = game.current.paddles;
        step(&mut game, &[Key::KeyW], 10);
        assert!(game.current.paddles[0].y < right.y);
        assert_eq!(game.current.paddles[1], right);

        step(&mut game, &[Key::KeyW, Key::ArrowDown], 500);
        let [left, right] = game.current.paddles;
        assert_eq!((left.y, right.y), (0.0, HEIGHT - PADDLE_SIZE.y));
        step(&mut game, &[Key::KeyW, Key::KeyS], 10);
        assert_eq!(game.current.paddles[0].y, 0.0);
    }

    #[test]
    fn ball_bounces_off_the_top_and_bottom() {
        let mut game = rally(Vec2::new(160.0, 0.5), Vec2::new(0.0, -120.0));
        step(&mut game, &[], 1);
        assert!(game.current.ball.y >= 0.0 && game.velocity.y == 120.0);

        let mut game = rally(
            Vec2::new(160.0, HEIGHT - BALL_SIZE.y - 0.5),
            Vec2::new(0.0, 120.0),
        );
        step(&mut game, &[], 1);
        assert!(game.current.ball.y <= HEIGHT - BALL_SIZE.y && game.velocity.y == -120.0);
    }

    #[test]
    fn paddles_return_the_ball_faster_and_aim_it() {
        let hit = |y_offset: f32| {
            let mut game = rally(
                Vec2::new(20.0, BALL_START.y + y_offset),
                Vec2::new(-SERVE_SPEED, 0.0),
            );
            step(&mut game, &[], 10);
            assert_eq!(game.velocity.x, SERVE_SPEED + SPEED_PER_HIT);
            game.velocity.y
        };
        assert_eq!(hit(0.0), 0.0);
        assert!(hit(-15.0) < hit(-5.0) && hit(-5.0) < 0.0);
        assert!(hit(15.0) > hit(5.0) && hit(5.0) > 0.0);
    }

    #[test]
    fn missing_the_ball_gives_the_other_side_a_point() {
        let mut game = rally(Vec2::new(20.0, 5.0), Vec2::new(-200.0, 0.0));
        finish_rally(&mut game);
        assert_eq!(game.scores, [0, 1]);
        assert!(matches!(game.phase, Phase::Serve { to: Side::Left, .. }));
        // The ball must not be drawn between the edge and the center.
        assert_eq!(game.previous.ball, BALL_START);
    }

    #[test]
    fn hits_and_points_have_different_sounds() {
        let played = |ball: Vec2, velocity: Vec2| {
            let mut game = rally(ball, velocity);
            let mut recorder = Recorder::default();
            for _ in 0..20 {
                game.update(&Input::default(), &mut recorder, Pong::STEP);
            }
            recorder.0.iter().map(Sound::samples).collect::<Vec<_>>()
        };
        let left = Vec2::new(-200.0, 0.0);
        assert_eq!(played(BALL_START, left), Vec::<&[f32]>::new());
        let on_paddle = Vec2::new(20.0, BALL_START.y);
        assert_eq!(played(on_paddle, left), vec![PADDLE_HIT.samples()]);
        let near_top = Vec2::new(160.0, 5.0);
        let up = Vec2::new(0.0, -100.0);
        assert_eq!(played(near_top, up), vec![WALL_HIT.samples()]);
        let past_paddle = Vec2::new(5.0, 20.0);
        assert_eq!(played(past_paddle, left), vec![POINT.samples()]);
    }

    #[test]
    fn five_points_win_and_space_restarts() {
        let mut game = Pong::new();
        for points in 1..=WINNING_SCORE {
            game.phase = Phase::Rally;
            game.current.ball = Vec2::new(300.0, 5.0);
            game.velocity = Vec2::new(200.0, 0.0);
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
            let mut game = rally(Vec2::new(start, BALL_START.y), Vec2::new(-MAX_SPEED, 0.0));
            step(&mut game, &[], 20);
            assert!(game.velocity.x > 0.0, "missed when starting at {start}");

            let mut game = rally(
                Vec2::new(WIDTH - start, BALL_START.y),
                Vec2::new(MAX_SPEED, 0.0),
            );
            step(&mut game, &[], 20);
            assert!(game.velocity.x < 0.0, "missed when starting at {start}");
        }
    }

    #[test]
    fn long_rallies_stay_on_screen() {
        let mut game = rally(BALL_START, Vec2::new(SERVE_SPEED, 60.0));
        for i in 0..20_000 {
            // Keep the ball on the paddles, but hit it with a different part each time.
            let y = game.current.ball.y - (i / 97 % 30) as f32;
            for paddle in &mut game.current.paddles {
                paddle.y = y.clamp(0.0, HEIGHT - PADDLE_SIZE.y);
            }
            step(&mut game, &[], 1);
            let Vec2 { x, y } = game.current.ball;
            assert!((0.0..=WIDTH - BALL_SIZE.x).contains(&x), "x is {x}");
            assert!((0.0..=HEIGHT - BALL_SIZE.y).contains(&y), "y is {y}");
        }
        assert_eq!(game.scores, [0, 0]);
        assert_eq!(game.velocity.x.abs(), MAX_SPEED);
    }
}
