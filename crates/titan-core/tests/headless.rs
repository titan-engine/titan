//! Runs a small game through the public API, without a window.

use std::{cell::Cell, time::Duration};

use titan_core::{
    Audio, Canvas, Clock, Color, Draw, Frame, Game, Input, Key, Mixer, Runner, Silence, Sound,
    math::Vec2,
};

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

const BEEP: Sound = Sound::new(&[0.5, -0.5], 1000);

/// A pixel that moves right at 100 pixels per second, and down one row per press of space, with
/// a beep.
#[derive(Default)]
struct Dot {
    x: f32,
    y: i32,
}

impl Game for Dot {
    // The dot moves by one pixel per step.
    const STEP: Duration = Duration::from_millis(10);

    fn update(&mut self, input: &Input, audio: &mut dyn Audio, dt: Duration) {
        if input.is_down(Key::ArrowRight) {
            self.x += 100.0 * dt.as_secs_f32();
        }
        if input.just_pressed(Key::Space) {
            self.y += 1;
            audio.play(BEEP);
        }
    }
}

impl<C: Canvas> Draw<C> for Dot {
    fn draw(&self, canvas: &mut C, _: f32) {
        canvas.clear(Color::BLACK);
        canvas.fill_rect(Vec2::new(self.x, self.y as f32), Vec2::ONE, Color::WHITE);
    }
}

/// A second renderer, standing in for one that isn't a canvas.
#[derive(Default)]
struct Positions(Vec<(f32, i32, f32)>);

impl Draw<Positions> for Dot {
    fn draw(&self, positions: &mut Positions, interpolation: f32) {
        positions.0.push((self.x, self.y, interpolation));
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
    runner.update(&mut Silence);
    assert_eq!(dot_position(&runner), (2, 1));

    // Both keys are still held: moving continues, but space only counts once.
    clock.advance(30);
    runner.update(&mut Silence);
    assert_eq!(dot_position(&runner), (5, 1));

    runner.input_mut().release(Key::ArrowRight);
    clock.advance(50);
    runner.update(&mut Silence);
    assert_eq!(dot_position(&runner), (5, 1));
}

#[test]
fn long_pauses_are_capped() {
    let clock = ManualClock::default();
    let mut runner = Runner::new(Dot::default(), &clock);
    runner.input_mut().press(Key::ArrowRight);

    clock.advance(60_000);
    runner.update(&mut Silence);
    assert_eq!(dot_position(&runner), (10, 0));

    // The rest of the pause isn't carried over.
    clock.advance(10);
    runner.update(&mut Silence);
    assert_eq!(dot_position(&runner), (11, 0));
}

#[test]
fn a_game_can_support_several_renderers() {
    let clock = ManualClock::default();
    let runner = Runner::new(Dot::default(), &clock);

    let mut positions = Positions::default();
    runner.draw(&mut positions);
    assert_eq!(positions.0, [(0.0, 0, 0.0)]);
    assert_eq!(dot_position(&runner), (0, 0));
}

#[test]
fn frame_rate_does_not_change_the_result() {
    let run = |frame_times: &[u64]| {
        let clock = ManualClock::default();
        let mut runner = Runner::new(Dot::default(), &clock);
        runner.input_mut().press(Key::ArrowRight);
        for &ms in frame_times {
            clock.advance(ms);
            runner.update(&mut Silence);
        }
        let mut positions = Positions::default();
        runner.draw(&mut positions);
        positions.0
    };

    // The same 90 ms, in frames that are shorter, longer and more uneven than a step.
    let expected = run(&[10; 9]);
    assert_eq!(run(&[3; 30]), expected);
    assert_eq!(run(&[90]), expected);
    assert_eq!(run(&[1, 47, 0, 4, 38]), expected);
}

#[test]
fn presses_wait_for_the_next_step() {
    let clock = ManualClock::default();
    let mut runner = Runner::new(Dot::default(), &clock);

    // A tap during a frame that is too short for a step.
    runner.input_mut().press(Key::Space);
    runner.input_mut().release(Key::Space);
    clock.advance(4);
    runner.update(&mut Silence);
    assert_eq!(dot_position(&runner), (0, 0));

    // The next frame has two steps, but only the first one sees the press.
    clock.advance(16);
    runner.update(&mut Silence);
    assert_eq!(dot_position(&runner), (0, 1));
}

#[test]
fn draws_between_steps() {
    let clock = ManualClock::default();
    let mut runner = Runner::new(Dot::default(), &clock);
    let mut positions = Positions::default();
    for _ in 0..3 {
        clock.advance(15);
        runner.update(&mut Silence);
        runner.draw(&mut positions);
    }
    assert_eq!(
        positions.0.iter().map(|p| p.2).collect::<Vec<_>>(),
        [0.5, 0.0, 0.5]
    );
}

#[test]
fn games_can_be_heard_without_a_device() {
    let clock = ManualClock::default();
    let mut runner = Runner::new(Dot::default(), &clock);
    let mut mixer = Mixer::new(1000, 1);
    runner.input_mut().press(Key::Space);
    clock.advance(20);
    runner.update(&mut mixer);

    let mut samples = [9.0; 4];
    mixer.fill(&mut samples);
    assert_eq!(samples, [0.5, -0.5, 0.0, 0.0]);
}
