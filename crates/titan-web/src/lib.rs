//! Browser backend for the Titan game engine.
//!
//! [`run`] adds a canvas to the page and runs a game in it.

mod keyboard;

use std::{cell::RefCell, error::Error, panic, rc::Rc, time::Duration};

use titan_core::{Clock, Config, Draw, Frame, Game, Key, Runner, Viewport};
use wasm_bindgen::{Clamped, JsCast, JsValue, convert::FromWasmAbi, prelude::Closure};
use web_sys::{
    CanvasRenderingContext2d, Event, HtmlCanvasElement, ImageData, KeyboardEvent, Performance,
    Window, console,
};

/// Adds a canvas to the page and starts running `game` in it.
///
/// The game is drawn once per screen refresh, and updated in steps of [`Game::STEP`]. Its
/// [`Frame`] always has the size given in `config`, and is scaled to the page as described in
/// [`Viewport::fit`].
///
/// This returns once the game has started, and the game keeps running after that. Errors and
/// panics are also written to the browser's console.
///
/// # Errors
///
/// Returns an error if the page doesn't provide what the game needs, such as a canvas.
pub fn run<G>(config: Config<'_>, game: G) -> Result<(), Box<dyn Error>>
where
    G: Game + for<'a> Draw<Frame<'a>> + 'static,
{
    panic::set_hook(Box::new(|info| {
        console::error_1(&info.to_string().into());
    }));
    start(config, game).map_err(|error| {
        console::error_1(&error);
        format!("{error:?}").into()
    })
}

fn start<G>(config: Config<'_>, game: G) -> Result<(), JsValue>
where
    G: Game + for<'a> Draw<Frame<'a>> + 'static,
{
    let window = web_sys::window().ok_or("there is no window")?;
    let performance = window.performance().ok_or("there is no clock")?;
    let app = Rc::new(RefCell::new(App {
        runner: Runner::new(game, WebClock(performance)),
        view: View::new(window.clone(), config)?,
    }));

    let state = app.clone();
    listen(&window, "keydown", move |event: KeyboardEvent| {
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
        state.borrow_mut().runner.input_mut().press(key);
    })?;
    let state = app.clone();
    listen(&window, "keyup", move |event: KeyboardEvent| {
        if let Some(key) = keyboard::convert(&event.code()) {
            state.borrow_mut().runner.input_mut().release(key);
        }
    })?;
    let state = app.clone();
    listen(&window, "blur", move |_: Event| {
        state.borrow_mut().runner.input_mut().release_all();
    })?;

    run_every_frame(window, move || app.borrow_mut().frame())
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

struct App<G> {
    runner: Runner<G, WebClock>,
    view: View,
}

impl<G> App<G>
where
    G: Game + for<'a> Draw<Frame<'a>>,
{
    fn frame(&mut self) -> Result<(), JsValue> {
        self.runner.update();
        self.view.present(|frame| self.runner.draw(frame))
    }
}

/// A canvas and the pixels shown in it.
///
/// The canvas has the size of the game's frame, and the browser scales it.
struct View {
    window: Window,
    canvas: HtmlCanvasElement,
    context: CanvasRenderingContext2d,
    size: (u32, u32),
    pixels: Vec<u32>,
    /// The same pixels in the format that browsers use.
    rgba: Vec<u8>,
    /// Where the canvas is on the page, and the pixel ratio used for that.
    placement: Option<(Viewport, f64)>,
}

impl View {
    fn new(window: Window, config: Config<'_>) -> Result<Self, JsValue> {
        let document = window.document().ok_or("there is no document")?;
        document.set_title(config.title);

        let canvas: HtmlCanvasElement = document.create_element("canvas")?.dyn_into()?;
        canvas.set_width(config.width);
        canvas.set_height(config.height);
        canvas.style().set_property("position", "fixed")?;
        canvas
            .style()
            .set_property("image-rendering", "pixelated")?;
        document
            .body()
            .ok_or("the page has no body")?
            .append_child(&canvas)?;

        let context = canvas
            .get_context("2d")?
            .ok_or("the canvas has no 2d context")?
            .dyn_into()?;
        let pixel_count = config.width as usize * config.height as usize;
        Ok(Self {
            window,
            canvas,
            context,
            size: (config.width, config.height),
            pixels: vec![0; pixel_count],
            rgba: vec![0; pixel_count * 4],
            placement: None,
        })
    }

    /// Shows what `draw` puts in the frame.
    fn present(&mut self, draw: impl FnOnce(&mut Frame<'_>)) -> Result<(), JsValue> {
        self.place()?;

        let (width, height) = self.size;
        draw(&mut Frame::new(&mut self.pixels, width, height));
        for (rgba, pixel) in self.rgba.as_chunks_mut().0.iter_mut().zip(&self.pixels) {
            let [_, r, g, b] = pixel.to_be_bytes();
            *rgba = [r, g, b, 255];
        }
        let image =
            ImageData::new_with_u8_clamped_array_and_sh(Clamped(&self.rgba), width, height)?;
        self.context.put_image_data(&image, 0.0, 0.0)
    }

    /// Moves and scales the canvas if the size of the page has changed.
    fn place(&mut self) -> Result<(), JsValue> {
        // The page is measured in CSS pixels, which can each cover several physical ones.
        let ratio = self.window.device_pixel_ratio();
        let physical = |length: JsValue| (length.as_f64().unwrap_or(0.0) * ratio).round() as u32;
        let page = (
            physical(self.window.inner_width()?),
            physical(self.window.inner_height()?),
        );
        let viewport = Viewport::fit(self.size, page);
        if self.placement == Some((viewport, ratio)) {
            return Ok(());
        }
        self.placement = Some((viewport, ratio));

        let style = self.canvas.style();
        for (property, length) in [
            ("left", viewport.x),
            ("top", viewport.y),
            ("width", viewport.width),
            ("height", viewport.height),
        ] {
            style.set_property(property, &format!("{}px", f64::from(length) / ratio))?;
        }
        Ok(())
    }
}
