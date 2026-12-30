//! Desktop backend for the Titan game engine, for Linux, macOS and Windows.
//!
//! [`run`] opens a window and runs a game in it.
//!
//! These features are enabled by default, and leaving them out means less to compile:
//!
//! - `audio` plays the game's sounds. Without it, games are silent.
//! - `gpu` draws games on the GPU. Without it, there is only [`run_in_software`].

#[cfg(feature = "gpu")]
mod gpu;
mod keyboard;
mod scale;
mod software;
#[cfg(feature = "audio")]
mod speaker;

use std::{
    error::Error,
    sync::Arc,
    time::{Duration, Instant},
};

#[cfg(feature = "gpu")]
use gpu::Gpu;
use software::Software;
use titan_core::{Audio, Config, Draw, Frame, Game, Runner, Viewport};
use titan_std::StdClock;
use winit::{
    application::ApplicationHandler,
    dpi::LogicalSize,
    event::{ElementState, KeyEvent, WindowEvent},
    event_loop::{ActiveEventLoop, ControlFlow, EventLoop, OwnedDisplayHandle},
    raw_window_handle::{HasWindowHandle, RawWindowHandle},
    window::{Window, WindowId},
};

/// The space that a new window may take up, in logical pixels.
const DEFAULT_WINDOW_SIZE: (u32, u32) = (1280, 720);

/// Opens a window and runs `game` until the window is closed.
///
/// The game is drawn on the GPU, or like in [`run_in_software`] if there is no usable one. Games
/// that draw on any [`Canvas`](titan_core::Canvas) support both.
///
/// It's drawn once per screen refresh, and updated in steps of [`Game::STEP`]. The canvas always
/// has the size given in `config`, and is scaled to the window as described in
/// [`Viewport::fit`].
///
/// This must be called on the main thread, and only once per program.
///
/// # Errors
///
/// Returns an error if the window can't be created or drawn to.
#[cfg(feature = "gpu")]
pub fn run<G>(config: Config<'_>, game: G) -> Result<(), Box<dyn Error>>
where
    G: Game + Draw<titan_wgpu::WgpuCanvas> + for<'a> Draw<Frame<'a>> + 'static,
{
    run_with(config, game, |window, display, config| {
        if let Ok(gpu) = Gpu::new(window.clone(), display.clone(), config) {
            return Ok(Box::new(gpu));
        }
        Ok(Box::new(Software::new(window, display, config)?))
    })
}

/// Opens a window and runs `game` until the window is closed, without using the GPU.
///
/// This is for games that need a [`Frame`], for example to change single pixels. Apart from
/// that, it's the same as `run`.
///
/// # Errors
///
/// Returns an error if the window can't be created or drawn to.
pub fn run_in_software<G>(config: Config<'_>, game: G) -> Result<(), Box<dyn Error>>
where
    G: Game + for<'a> Draw<Frame<'a>> + 'static,
{
    run_with(config, game, |window, display, config| {
        Ok(Box::new(Software::new(window, display, config)?))
    })
}

/// Shows a game in a window.
trait Renderer<G> {
    /// Updates the game and shows its next frame.
    fn render(
        &mut self,
        runner: &mut Runner<G, StdClock>,
        audio: &mut dyn Audio,
    ) -> Result<Shown, Box<dyn Error>>;
}

/// When a frame appears on the screen.
#[derive(Clone, Copy, PartialEq)]
enum Shown {
    /// The frame was skipped.
    Nothing,
    Immediately,
    /// The renderer waits for the screen if it gets too many frames.
    #[cfg_attr(not(feature = "gpu"), expect(dead_code))]
    AtNextRefresh,
}

type CreateRenderer<G> =
    fn(Arc<Window>, OwnedDisplayHandle, Config<'_>) -> Result<Box<dyn Renderer<G>>, Box<dyn Error>>;

fn run_with<G: Game>(
    config: Config<'_>,
    game: G,
    create_renderer: CreateRenderer<G>,
) -> Result<(), Box<dyn Error>> {
    let mut app = App {
        config,
        create_renderer,
        audio: open_audio(),
        runner: Runner::new(game, StdClock::new()),
        view: None,
        result: Ok(()),
    };
    EventLoop::new()?.run_app(&mut app)?;
    app.result
}

fn open_audio() -> Box<dyn Audio> {
    #[cfg(feature = "audio")]
    return Box::new(speaker::Speaker::default());
    #[cfg(not(feature = "audio"))]
    Box::new(titan_core::Silence)
}

struct App<'a, G> {
    config: Config<'a>,
    create_renderer: CreateRenderer<G>,
    audio: Box<dyn Audio>,
    runner: Runner<G, StdClock>,
    /// Created once the event loop is running.
    view: Option<View<G>>,
    /// Why the event loop was stopped.
    result: Result<(), Box<dyn Error>>,
}

impl<G> App<'_, G> {
    /// Stops the event loop if `result` is an error, so that [`run`] can return it.
    fn check(&mut self, event_loop: &ActiveEventLoop, result: Result<(), Box<dyn Error>>) {
        if result.is_err() {
            self.result = result;
            event_loop.exit();
        }
    }
}

impl<G: Game> ApplicationHandler for App<'_, G> {
    fn resumed(&mut self, event_loop: &ActiveEventLoop) {
        if self.view.is_none() {
            let result = View::new(event_loop, self.create_renderer, self.config)
                .map(|view| self.view = Some(view));
            self.check(event_loop, result);
        }
    }

    fn window_event(&mut self, event_loop: &ActiveEventLoop, _: WindowId, event: WindowEvent) {
        match event {
            WindowEvent::CloseRequested => event_loop.exit(),
            WindowEvent::KeyboardInput {
                event:
                    KeyEvent {
                        physical_key,
                        state,
                        ..
                    },
                is_synthetic,
                ..
            } => {
                let Some(key) = keyboard::convert(physical_key) else {
                    return;
                };
                match state {
                    // Synthetic presses are for keys that were already held when the window
                    // got focus, such as Tab after switching windows.
                    ElementState::Pressed if is_synthetic => {}
                    ElementState::Pressed => self.runner.input_mut().press(key),
                    ElementState::Released => self.runner.input_mut().release(key),
                }
            }
            WindowEvent::Focused(false) => self.runner.input_mut().release_all(),
            WindowEvent::RedrawRequested => {
                if let Some(view) = &mut self.view {
                    let result = view.render(&mut self.runner, &mut *self.audio);
                    self.check(event_loop, result);
                }
            }
            _ => {}
        }
    }

    fn about_to_wait(&mut self, event_loop: &ActiveEventLoop) {
        if let Some(view) = &mut self.view {
            event_loop.set_control_flow(view.request_due_frame());
        }
    }
}

/// A window and what draws in it.
struct View<G> {
    window: Arc<Window>,
    renderer: Box<dyn Renderer<G>>,
    /// When to request the next frame, if that hasn't happened yet.
    next_frame: Option<Instant>,
}

impl<G> View<G> {
    fn new(
        event_loop: &ActiveEventLoop,
        create_renderer: CreateRenderer<G>,
        config: Config<'_>,
    ) -> Result<Self, Box<dyn Error>> {
        let size = (config.width, config.height);
        let initial = Viewport::fit(size, DEFAULT_WINDOW_SIZE);
        let attributes = Window::default_attributes()
            .with_title(config.title)
            .with_inner_size(LogicalSize::new(
                initial.width.max(1),
                initial.height.max(1),
            ));
        let window = Arc::new(event_loop.create_window(attributes)?);
        let renderer = create_renderer(window.clone(), event_loop.owned_display_handle(), config)?;
        window.request_redraw();
        Ok(Self {
            window,
            renderer,
            next_frame: None,
        })
    }

    /// Shows a frame, and plans the one after it.
    fn render(
        &mut self,
        runner: &mut Runner<G, StdClock>,
        audio: &mut dyn Audio,
    ) -> Result<(), Box<dyn Error>> {
        let start = Instant::now();
        let shown = self.renderer.render(runner, audio)?;
        self.next_frame = Some(start + self.frame_interval(shown));
        Ok(())
    }

    /// Requests the next frame if it's due, and returns how long to wait for events.
    fn request_due_frame(&mut self) -> ControlFlow {
        match self.next_frame {
            Some(time) if time > Instant::now() => ControlFlow::WaitUntil(time),
            Some(_) => {
                self.next_frame = None;
                self.window.request_redraw();
                ControlFlow::Wait
            }
            None => ControlFlow::Wait,
        }
    }

    /// The minimum time between the starts of two frames, if the first one was shown like this.
    fn frame_interval(&self, shown: Shown) -> Duration {
        // On Wayland, winit already holds back redraws until the compositor wants a new
        // frame. A timer on top of that would only make some frames miss their slot.
        if shown != Shown::Nothing
            && let Ok(handle) = self.window.window_handle()
            && let RawWindowHandle::Wayland(_) = handle.as_raw()
        {
            return Duration::ZERO;
        }
        let millihertz = self
            .window
            .current_monitor()
            .and_then(|monitor| monitor.refresh_rate_millihertz())
            .filter(|&rate| rate > 0)
            .unwrap_or(60_000);
        let refresh = Duration::from_secs(1000) / millihertz;
        match shown {
            // Nothing else limits the frame rate, so match the monitor.
            Shown::Nothing | Shown::Immediately => refresh,
            // The renderer matches the monitor. This is only for drivers that never wait, and
            // short enough to not miss a refresh.
            Shown::AtNextRefresh => refresh / 2,
        }
    }
}
