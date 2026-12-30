use core::time::Duration;

use crate::{Clock, Draw, Game, Input};

/// The longest time step passed to a game.
///
/// Without a limit, objects would jump after a pause, such as a browser tab being hidden.
const MAX_STEP: Duration = Duration::from_millis(100);

/// Runs a [`Game`] one frame at a time.
///
/// It never loops by itself, because some platforms, such as browsers, own the main loop.
/// For each frame, a backend reports input through [`input_mut`](Self::input_mut), then
/// calls [`update`](Self::update) and [`draw`](Self::draw).
#[derive(Debug)]
pub struct Runner<G, C> {
    game: G,
    clock: C,
    input: Input,
    last_update: Duration,
}

impl<G: Game, C: Clock> Runner<G, C> {
    /// Creates a runner. The first update measures its time step from this call.
    pub fn new(game: G, clock: C) -> Self {
        let last_update = clock.now();
        Self {
            game,
            clock,
            input: Input::default(),
            last_update,
        }
    }

    /// The input for the next update.
    pub fn input_mut(&mut self) -> &mut Input {
        &mut self.input
    }

    /// Advances the game by the time since the previous update, up to 100 ms.
    pub fn update(&mut self) {
        let now = self.clock.now();
        let dt = now.saturating_sub(self.last_update).min(MAX_STEP);
        self.last_update = now;

        self.game.update(&self.input, dt);
        self.input.end_update();
    }

    /// Draws the game with `renderer`.
    pub fn draw<R: ?Sized>(&self, renderer: &mut R)
    where
        G: Draw<R>,
    {
        self.game.draw(renderer);
    }
}
