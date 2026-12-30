//! Browser backend for the Titan game engine.
//!
//! [`run`] adds a canvas to the page and runs a game in it.
//!
//! These features change how games are drawn:
//!
//! - `gpu` is enabled by default, and uses WebGPU. Without it, there is only
//!   [`run_in_software`].
//! - `webgl` also uses the GPU in browsers without WebGPU, but makes pages over 1 MB larger to
//!   download. Without it, games are drawn in software there.

#[cfg(feature = "gpu")]
mod gpu;
mod keyboard;
mod page;
mod software;
mod speaker;

use std::{cell::RefCell, error::Error, panic, rc::Rc, time::Duration};

#[cfg(feature = "gpu")]
use gpu::Gpu;
use software::Software;
use speaker::Speaker;
use titan_core::{Audio, Clock, Config, Draw, Frame, Game, Key, Runner};
use wasm_bindgen::{JsCast, JsValue, convert::FromWasmAbi, prelude::Closure};
use web_sys::{Event, KeyboardEvent, Performance, Window, console};

/// Adds a canvas to the page and runs `game` in it.
///
/// The game is drawn on the GPU, or like in [`run_in_software`] if there is no usable one. Games
/// that draw on any [`Canvas`](titan_core::Canvas) support both.
///
/// It's drawn once per screen refresh, and updated in steps of [`Game::STEP`]. The canvas always
/// has the size given in `config`, and is scaled to the page as described in
/// [`Viewport::fit`](titan_core::Viewport::fit).
///
/// This returns immediately, and the game starts once the GPU is ready. Errors and panics are
/// also written to the browser's console, including those that happen later.
///
/// # Errors
///
/// Returns an error if the page doesn't provide what every game needs, such as a clock.
#[cfg(feature = "gpu")]
pub fn run<G>(config: Config<'_>, game: G) -> Result<(), Box<dyn Error>>
where
    G: Game + Draw<titan_wgpu::WgpuCanvas> + for<'a> Draw<Frame<'a>> + 'static,
{
    let page = Page::new(config).map_err(report)?;
    wasm_bindgen_futures::spawn_local(async move {
        let result = match Gpu::new(page.window.clone(), page.resolution).await {
            Ok(gpu) => page.start(game, gpu),
            Err(_) => page.start_in_software(game),
        };
        // It's too late to return the error, but it still gets written to the console.
        let _ = result.map_err(report);
    });
    Ok(())
}

/// Adds a canvas to the page and runs `game` in it, without using the GPU.
///
/// This is for games that need a [`Frame`], for example to change single pixels, and for very
/// small pages. Apart from that, it's the same as `run`, but the game starts immediately.
///
/// # Errors
///
/// Returns an error if the page doesn't provide what the game needs, such as a canvas.
pub fn run_in_software<G>(config: Config<'_>, game: G) -> Result<(), Box<dyn Error>>
where
    G: Game + for<'a> Draw<Frame<'a>> + 'static,
{
    Page::new(config)
        .and_then(|page| page.start_in_software(game))
        .map_err(report)
}

/// Writes an error to the console, and converts it to one that can be returned.
fn report(error: JsValue) -> Box<dyn Error> {
    console::error_1(&error);
    format!("{error:?}").into()
}

/// Shows a game on the page.
trait Renderer<G> {
    /// Updates the game and shows its next frame.
    fn render(
        &mut self,
        runner: &mut Runner<G, WebClock>,
        audio: &mut dyn Audio,
    ) -> Result<(), JsValue>;
}

/// What a game needs from the page, apart from a canvas.
struct Page {
    window: Window,
    clock: WebClock,
    resolution: (u32, u32),
}

impl Page {
    /// Prepares the page for running a game.
    fn new(config: Config<'_>) -> Result<Self, JsValue> {
        panic::set_hook(Box::new(|info| {
            console::error_1(&info.to_string().into());
        }));
        let window = web_sys::window().ok_or("there is no window")?;
        let performance = window.performance().ok_or("there is no clock")?;
        let document = window.document().ok_or("there is no document")?;
        document.set_title(config.title);
        Ok(Self {
            window,
            clock: WebClock(performance),
            resolution: (config.width, config.height),
        })
    }

    fn start_in_software<G>(self, game: G) -> Result<(), JsValue>
    where
        G: Game + for<'a> Draw<Frame<'a>> + 'static,
    {
        let software = Software::new(&self.window, self.resolution)?;
        self.start(game, software)
    }

    /// Starts running `game`, which goes on for as long as the page is open.
    fn start<G: Game + 'static>(
        self,
        game: G,
        mut renderer: impl Renderer<G> + 'static,
    ) -> Result<(), JsValue> {
        let app = Rc::new(RefCell::new(App {
            runner: Runner::new(game, self.clock),
            speaker: Speaker::new(),
        }));
        listen_to_keys(&self.window, &app)?;
        run_every_frame(self.window, move || {
            let App { runner, speaker } = &mut *app.borrow_mut();
            renderer.render(runner, speaker)
        })
    }
}

/// Everything that events and frames both need.
struct App<G> {
    runner: Runner<G, WebClock>,
    speaker: Speaker,
}

/// Passes key events on to the game.
fn listen_to_keys<G: Game + 'static>(
    window: &Window,
    app: &Rc<RefCell<App<G>>>,
) -> Result<(), JsValue> {
    let state = app.clone();
    listen(window, "keydown", move |event: KeyboardEvent| {
        let Some(key) = keyboard::convert(&event.code()) else {
            return;
        };
        // While Command is held, macOS doesn't report when other keys are released, so they
        // would get stuck.
        if event.meta_key() && !matches!(key, Key::SuperLeft | Key::SuperRight) {
            return;
        }
        if keyboard::has_browser_action(key) && !event.ctrl_key() && !event.alt_key() {
            event.prevent_default();
        }
        let App { runner, speaker } = &mut *state.borrow_mut();
        speaker.allow();
        runner.input_mut().press(key);
    })?;
    let state = app.clone();
    listen(window, "keyup", move |event: KeyboardEvent| {
        if let Some(key) = keyboard::convert(&event.code()) {
            state.borrow_mut().runner.input_mut().release(key);
        }
    })?;
    let state = app.clone();
    listen(window, "blur", move |_: Event| {
        state.borrow_mut().runner.input_mut().release_all();
    })
}

/// Calls `handler` for every event called `name`, for as long as the page is open.
fn listen<E: FromWasmAbi + 'static>(
    window: &Window,
    name: &str,
    handler: impl FnMut(E) + 'static,
) -> Result<(), JsValue> {
    let closure = Closure::<dyn FnMut(E)>::new(handler);
    window.add_event_listener_with_callback(name, closure.as_ref().unchecked_ref())?;
    closure.forget();
    Ok(())
}

/// Calls `frame` before every screen refresh, until it fails.
fn run_every_frame(
    window: Window,
    mut frame: impl FnMut() -> Result<(), JsValue> + 'static,
) -> Result<(), JsValue> {
    // The callback has to request itself again, so it needs access to its own closure.
    let callback = Rc::new(RefCell::new(None::<Closure<dyn FnMut()>>));
    let request = {
        let callback = callback.clone();
        move || match &*callback.borrow() {
            Some(closure) => window
                .request_animation_frame(closure.as_ref().unchecked_ref())
                .map(|_| ()),
            None => Ok(()),
        }
    };
    let request_next = request.clone();
    *callback.borrow_mut() = Some(Closure::new(move || {
        if let Err(error) = frame().and_then(|()| request_next()) {
            console::error_1(&error);
        }
    }));
    request()
}

/// A clock backed by the browser's `performance.now()`.
struct WebClock(Performance);

impl Clock for WebClock {
    fn now(&self) -> Duration {
        Duration::from_secs_f64(self.0.now() / 1000.0)
    }
}
