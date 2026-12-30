//! Runs a small game through the public API, without a window.

use std::{cell::Cell, time::Duration};

use titan_core::{Clock, Color, Draw, Frame, Game, Input, Key, Runner};

/// A clock that only moves when told to.
#[derive(Default)]
struct ManualClock(Cell<Duration>);

impl ManualClock {
    fn advance(&self, ms: u64) {
        self.0.set(self.0.get() + Duration::from_millis(ms));
    }
}

impl Clock for &ManualClock {
    fn now(&self) -> Duration {
        self.0.get()
    }
}

/// A pixel that moves right at 100 pixels per second, and down one row per press of space.
#[derive(Default)]
struct Dot {
    x: f32,
    y: i32,
}

impl Game for Dot {
    fn update(&mut self, input: &Input, dt: Duration) {
        if input.is_down(Key::ArrowRight) {
            self.x += 100.0 * dt.as_secs_f32();
        }
        if input.just_pressed(Key::Space) {
            self.y += 1;
        }
    }
}

impl Draw<Frame<'_>> for Dot {
    fn draw(&self, frame: &mut Frame<'_>) {
        frame.clear(Color::BLACK);
        frame.fill_rect(self.x.round() as i32, self.y, 1, 1, Color::WHITE);
    }
}

/// A second renderer, standing in for one that isn't based on pixels.
struct Positions(Vec<(f32, i32)>);

impl Draw<Positions> for Dot {
    fn draw(&self, positions: &mut Positions) {
        positions.0.push((self.x, self.y));
    }
}

/// Draws a 16x4 frame and returns where the dot is.
fn dot_position(runner: &Runner<Dot, &ManualClock>) -> (usize, usize) {
    // Start with garbage, to check that the game clears it.
    let mut pixels = [0xFF_FF_FF; 16 * 4];
    runner.draw(&mut Frame::new(&mut pixels, 16, 4));

    let lit: Vec<_> = (0..pixels.len()).filter(|&i| pixels[i] != 0).collect();
    assert_eq!(lit.len(), 1, "expected exactly one lit pixel");
    (lit[0] % 16, lit[0] / 16)
}

#[test]
fn input_and_time_move_the_dot() {
    let clock = ManualClock::default();
    let mut runner = Runner::new(Dot::default(), &clock);
    assert_eq!(dot_position(&runner), (0, 0));

    runner.input_mut().press(Key::ArrowRight);
    runner.input_mut().press(Key::Space);
    clock.advance(20);
    runner.update();
    assert_eq!(dot_position(&runner), (2, 1));

    // Both keys are still held: moving continues, but space only counts once.
    clock.advance(30);
    runner.update();
    assert_eq!(dot_position(&runner), (5, 1));

    runner.input_mut().release(Key::ArrowRight);
    clock.advance(50);
    runner.update();
    assert_eq!(dot_position(&runner), (5, 1));
}

#[test]
fn long_pauses_are_capped() {
    let clock = ManualClock::default();
    let mut runner = Runner::new(Dot::default(), &clock);
    runner.input_mut().press(Key::ArrowRight);

    clock.advance(60_000);
    runner.update();
    assert_eq!(dot_position(&runner), (10, 0));

    // The rest of the pause isn't carried over.
    clock.advance(10);
    runner.update();
    assert_eq!(dot_position(&runner), (11, 0));
}

#[test]
fn a_game_can_support_several_renderers() {
    let clock = ManualClock::default();
    let runner = Runner::new(Dot::default(), &clock);

    let mut positions = Positions(Vec::new());
    runner.draw(&mut positions);
    assert_eq!(positions.0, [(0.0, 0)]);
    assert_eq!(dot_position(&runner), (0, 0));
}
