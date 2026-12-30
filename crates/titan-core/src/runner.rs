use core::time::Duration;

use crate::{Audio, Clock, Draw, Game, Input};

/// The longest time that a game catches up on in one frame.
///
/// Without a limit, a game would skip ahead after a pause, such as a browser tab being hidden.
/// If updates are too slow for the device, it would also fall further behind with every frame.
const MAX_CATCH_UP: Duration = Duration::from_millis(100);

/// Runs a [`Game`] one frame at a time.
///
/// It never loops by itself, because some platforms, such as browsers, own the main loop.
/// For each frame, a backend reports input through [`input_mut`](Self::input_mut), then
/// calls [`update`](Self::update) and [`draw`](Self::draw). The game itself is updated in
/// steps of [`Game::STEP`], however long the frames take.
#[derive(Debug)]
pub struct Runner<G, C> {
    game: G,
    clock: C,
    input: Input,
    last_update: Duration,
    /// The time that has passed, but is too short for another step.
    remaining: Duration,
}

impl<G: Game, C: Clock> Runner<G, C> {
    /// Creates a runner. The game's time starts with this call.
    pub fn new(game: G, clock: C) -> Self {
        const { assert!(!G::STEP.is_zero(), "`Game::STEP` must not be zero") };
        let last_update = clock.now();
        Self {
            game,
            clock,
            input: Input::default(),
            last_update,
            remaining: Duration::ZERO,
        }
    }

    /// The input for the next step.
    ///
    /// Key presses are kept until a step has seen them, even if that takes several frames.
    pub fn input_mut(&mut self) -> &mut Input {
        &mut self.input
    }

    /// Advances the game by as many steps as fit in the time since the previous call.
    ///
    /// Time that is left over counts towards the next call. After a pause of more than 100 ms,
    /// the game continues as if only 100 ms had passed. The game's sounds are played with
    /// `audio`.
    pub fn update(&mut self, audio: &mut dyn Audio) {
        let now = self.clock.now();
        self.remaining += now.saturating_sub(self.last_update).min(MAX_CATCH_UP);
        self.last_update = now;

        while self.remaining >= G::STEP {
            self.remaining -= G::STEP;
            self.game.update(&self.input, audio, G::STEP);
            self.input.end_update();
        }
    }

    /// Draws the game with `renderer`.
    pub fn draw<R: ?Sized>(&self, renderer: &mut R)
    where
        G: Draw<R>,
    {
        let interpolation = self.remaining.div_duration_f32(G::STEP);
        self.game.draw(renderer, interpolation);
    }
}
